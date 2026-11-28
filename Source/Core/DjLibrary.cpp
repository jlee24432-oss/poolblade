#include "Core/DjLibrary.h"
#include <cmath>
#include <map>
#include <set>

namespace lb
{
namespace
{
using Bytes = juce::MemoryBlock;

// Whatever the bytes are, text comes out.
juce::String safeText (const juce::uint8* d, size_t n)
{
    const auto* c = reinterpret_cast<const char*> (d);
    if (juce::CharPointer_UTF8::isValidString (c, (int) n)) return juce::String::fromUTF8 (c, (int) n).removeCharacters ("\r\n\t");
    juce::String s;
    for (size_t i = 0; i < n; ++i)
        if (d[i] >= 32) s += juce::String::charToString ((juce::juce_wchar) d[i]);
    return s;
}

// Reads outside of the block are nothing, so that a damaged file does no harm.
struct Little
{
    const juce::uint8* d;
    size_t n;
    juce::uint32 u8 (size_t at) const { return at < n ? d[at] : 0; }
    juce::uint32 u16 (size_t at) const { return u8 (at) | u8 (at + 1) << 8; }
    juce::uint32 u32 (size_t at) const { return u16 (at) | u16 (at + 2) << 16; }
    juce::String text (size_t at) const
    {
        const auto kind = u8 (at);
        if (kind == 0x40 || kind == 0x90)
        {
            const size_t len = u16 (at + 1);
            if (len < 4 || at + len > n) return {};
            if (kind == 0x40) return safeText (d + at + 4, len - 4).trimEnd();
            juce::String s;
            for (size_t i = at + 4; i + 1 < at + len; ++i, ++i)
            {
                auto c = (juce::juce_wchar) u16 (i);
                if (c >= 0xd800 && c < 0xdc00 && i + 3 < at + len && u16 (i + 2) >= 0xdc00 && u16 (i + 2) < 0xe000)      // two halves of one
                {
                    c = 0x10000 + ((c - 0xd800) << 10) + (u16 (i + 2) - 0xdc00);
                    i += 2;
                }
                if (c == 0) break;
                if (c < 32 || c > 0x10ffff || (c >= 0xd800 && c < 0xe000)) continue;
                s += juce::String::charToString (c);
            }
            return s;
        }
        const size_t len = kind >> 1;
        if ((kind & 1) == 0 || len < 2 || at + len > n) return {};
        return safeText (d + at + 1, len - 1);
    }
};

struct Big
{
    const juce::uint8* d;
    size_t n;
    juce::uint32 u8 (size_t at) const { return at < n ? d[at] : 0; }
    juce::uint32 u16 (size_t at) const { return u8 (at) << 8 | u8 (at + 1); }
    juce::uint32 u32 (size_t at) const { return u16 (at) << 16 | u16 (at + 2); }
    bool is (size_t at, const char* four) const { return at + 4 <= n && std::memcmp (d + at, four, 4) == 0; }
};

void eachRow (const Little& b, juce::uint32 type, const std::function<void (size_t)>& f)
{
    const size_t page = b.u32 (4), tables = b.u32 (8);
    if (page < 512 || page > 65536 || tables > 64) return;
    for (size_t t = 0; t < tables; ++t)
    {
        const size_t at = 0x1c + t * 16;
        if (b.u32 (at) != type) continue;
        size_t p = b.u32 (at + 8);
        const size_t last = b.u32 (at + 12);
        std::set<size_t> been;
        while (p != 0 && (p + 1) * page <= b.n && been.insert (p).second)
        {
            const size_t start = p * page;
            if (b.u32 (start + 8) != type) break;
            if ((b.u8 (start + 0x1b) & 0x40) == 0)
            {
                const size_t rows = (b.u8 (start + 0x18) | b.u8 (start + 0x19) << 8) & 0x1fff;
                for (size_t r = 0; r < rows; ++r)
                {
                    const size_t group = r / 16, base = start + page - 36 * group;
                    if (36 * (group + 1) > page) break;
                    if ((b.u16 (base - 4) >> (r % 16) & 1) == 0) continue;
                    const size_t row = start + 0x28 + b.u16 (base - 6 - 2 * (r % 16));
                    if (row < start + page) f (row);
                }
            }
            if (p == last) break;
            p = b.u32 (start + 12);
        }
    }
}

bool isSong (const juce::File& f)
{
    return f.hasFileExtension ("wav;mp3;flac;aif;aiff;m4a;ogg");
}

juce::String safeName (const juce::String& s)
{
    const auto t = juce::File::createLegalFileName (s).trim().trimCharactersAtEnd (". ");
    return t.isEmpty() ? juce::String ("Untitled") : t.substring (0, 120);
}

juce::String encoded (const juce::String& path)
{
    juce::String out;
    const auto s = path.replaceCharacter ('\\', '/');
    for (auto* c = s.toRawUTF8(); *c != 0; ++c)
    {
        const auto u = (juce::uint8) *c;
        if (std::isalnum (u) || std::strchr ("/:.-_~()!'", (char) u) != nullptr)
            out += juce::String::charToString ((juce::juce_wchar) u);
        else
            out += "%" + juce::String::toHexString ((int) u).paddedLeft ('0', 2);
    }
    return (out.startsWithChar ('/') ? "file://localhost" : "file://localhost/") + out;      // off Windows a path begins with the slash
}

// a path as either system writes it, in this system's way
juce::String native (const juce::String& s)
{
    return juce::File::getSeparatorChar() == '/' ? s.replaceCharacter ('\\', '/') : s.replaceCharacter ('/', '\\');
}

juce::String keyName (const DjSong& s)
{
    static const char* const n[] = { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return s.key < 0 || s.key > 11 ? juce::String() : juce::String (n[s.key]) + (s.minor ? "m" : "");
}
}

// ================================================================ a drive for CD players
DjLibrary readDrive (const juce::File& root)
{
    DjLibrary out;
    out.root = root;
    out.name = root.getVolumeLabel().isNotEmpty() ? root.getVolumeLabel() : root.getFullPathName();
    const auto pdb = root.getChildFile ("PIONEER").getChildFile ("rekordbox").getChildFile ("export.pdb");
    std::set<juce::String> seen;
    Bytes raw;
    if (pdb.existsAsFile() && pdb.getSize() < 512 * 1024 * 1024 && pdb.loadFileAsData (raw))
    {
        const Little b { static_cast<const juce::uint8*> (raw.getData()), raw.getSize() };
        std::map<juce::uint32, juce::String> artists, keys;
        eachRow (b, 2, [&] (size_t r) { artists[b.u32 (r + 4)] = b.text (r + ((b.u16 (r) & 4) != 0 ? b.u16 (r + 10) : b.u8 (r + 9))); });
        eachRow (b, 5, [&] (size_t r) { keys[b.u32 (r)] = b.text (r + 8); });
        std::map<juce::uint32, int> byId;
        eachRow (b, 0,
                 [&] (size_t r)
                 {
                     const auto text = [&] (size_t i) { return b.text (r + b.u16 (r + 0x5e + 2 * i)); };
                     const auto where = text (20).trimCharactersAtStart ("/\\");
                     if (where.isEmpty() || where.contains ("..") || where.containsChar (':')) return;
                     DjSong s;
                     s.path = root.getChildFile (native (where)).getFullPathName();
                     s.title = text (17);
                     s.artist = artists[b.u32 (r + 0x44)];
                     s.analysis = native (text (14).trimCharactersAtStart ("/\\"));
                     if (s.analysis.contains ("..") || s.analysis.containsChar (':')) s.analysis = {};
                     s.size = b.u32 (r + 0x10);
                     s.seconds = b.u16 (r + 0x54);
                     const double bpm = b.u32 (r + 0x38) / 100.0;
                     if (bpm >= 20 && bpm <= 400) s.bpm = bpm;
                     readKeyName (keys[b.u32 (r + 0x20)], s.key, s.minor);
                     const auto note = text (16).fromLastOccurrenceOf ("-", false, false).trim();
                     if (note.isNotEmpty() && note.length() <= 2 && note.containsOnly ("0123456789") && note.getIntValue() >= 1 && note.getIntValue() <= 10)
                         s.energy = note.getIntValue();
                     byId[b.u32 (r + 0x48)] = (int) out.songs.size();
                     seen.insert (s.path.toLowerCase());
                     out.songs.push_back (std::move (s));
                 });
        struct Node
        {
            juce::uint32 parent, order;
            bool folder;
            juce::String name;
        };
        std::map<juce::uint32, Node> nodes;
        eachRow (b, 7, [&] (size_t r) { nodes[b.u32 (r + 12)] = { b.u32 (r), b.u32 (r + 8), b.u32 (r + 16) != 0, b.text (r + 20) }; });
        std::map<juce::uint32, std::vector<std::pair<juce::uint32, int>>> entries;
        eachRow (b, 8,
                 [&] (size_t r)
                 {
                     if (const auto it = byId.find (b.u32 (r + 4)); it != byId.end()) entries[b.u32 (r + 8)].push_back ({ b.u32 (r), it->second });
                 });
        std::vector<std::pair<std::vector<juce::uint32>, DjList>> sorted;
        for (auto& [id, n] : nodes)
        {
            if (n.folder) continue;
            DjList l;
            std::vector<juce::uint32> order { n.order };
            l.name = n.name;
            auto up = n.parent;
            for (int depth = 0; up != 0 && depth < 16; ++depth)
            {
                const auto it = nodes.find (up);
                if (it == nodes.end()) break;
                l.name = it->second.name + "/" + l.name;
                order.insert (order.begin(), it->second.order);
                up = it->second.parent;
            }
            auto e = entries[id];
            std::stable_sort (e.begin(), e.end(), [] (auto& x, auto& y) { return x.first < y.first; });
            for (auto& x : e) l.songs.push_back (x.second);
            sorted.push_back ({ order, std::move (l) });
        }
        std::stable_sort (sorted.begin(), sorted.end(), [] (auto& x, auto& y) { return x.first < y.first; });
        for (auto& s : sorted) out.lists.push_back (std::move (s.second));
        if (out.songs.empty()) out.problem = "Its rekordbox library could not be read";
    }
    // what is there besides; a hidden folder is not for us
    const std::function<void (const juce::File&, int)> look = [&] (const juce::File& d, int depth)
    {
        if (depth > 8 || out.songs.size() > 40000) return;
        for (auto& f : d.findChildFiles (juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles, false))
        {
            if (f.isDirectory())
            {
                if (! f.getFileName().equalsIgnoreCase ("PIONEER") && ! f.getFileName().startsWithChar ('.')) look (f, depth + 1);
            }
            else if (isSong (f) && f.getSize() > 700000 && seen.insert (f.getFullPathName().toLowerCase()).second)
            {
                DjSong s;
                s.path = f.getFullPathName();
                s.title = f.getFileNameWithoutExtension();
                s.size = f.getSize();
                out.songs.push_back (std::move (s));
            }
        }
    };
    look (root, 0);
    // playlists other programs, and Loopblade, put there
    std::map<juce::String, int> byPath;
    for (size_t i = 0; i < out.songs.size(); ++i) byPath[out.songs[i].path.toLowerCase()] = (int) i;
    for (auto& d : { root, root.getChildFile ("Playlists"), root.getChildFile ("Loopblade").getChildFile ("Playlists") })
        for (auto& f : d.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false, "*.m3u8;*.m3u"))
        {
            DjList l;
            l.name = f.getFileNameWithoutExtension();
            for (auto& p : readM3u (f))
                if (const auto it = byPath.find (p.toLowerCase()); it != byPath.end()) l.songs.push_back (it->second);
            if (! l.songs.empty()) out.lists.push_back (std::move (l));
        }
    if (out.songs.empty() && out.problem.isEmpty()) out.problem = "No songs on it";
    return out;
}

bool readAnalysis (const juce::File& root, DjSong& s)
{
    if (s.analysis.isEmpty()) return false;
    const auto dat = root.getChildFile (s.analysis);
    bool any = false;
    double best = 0;
    for (auto& f : { dat, dat.withFileExtension ("EXT") })
    {
        Bytes raw;
        if (! f.existsAsFile() || f.getSize() > 32 * 1024 * 1024 || ! f.loadFileAsData (raw)) continue;
        const Big b { static_cast<const juce::uint8*> (raw.getData()), raw.getSize() };
        if (! b.is (0, "PMAI")) continue;
        for (size_t at = b.u32 (4); at + 12 <= b.n;)
        {
            const size_t len = b.u32 (at + 8);
            if (len < 12 || at + len > b.n) break;
            if (b.is (at, "PQTZ") && ! any)
            {
                const size_t beats = std::min<size_t> (b.u32 (at + 0x14), (len - std::min<size_t> (len, 0x18)) / 8);
                if (beats >= 8)
                {
                    // all beats at one tempo, or not
                    juce::uint32 lo = 1u << 30, hi = 0;
                    for (size_t k = 0; k < beats; ++k)
                    {
                        const auto t = b.u16 (at + 0x18 + k * 8 + 2);
                        lo = std::min (lo, t);
                        hi = std::max (hi, t);
                    }
                    const double bpm = lo / 100.0, ms0 = b.u32 (at + 0x18 + 4), number = juce::jlimit (1u, 4u, b.u16 (at + 0x18));
                    if (lo >= 2000 && hi <= 40000)
                    {
                        any = true;
                        s.steady = hi - lo <= 1;
                        if (s.steady)
                        {
                            const double beat = 60 / bpm;
                            s.bpm = bpm;
                            s.first = std::fmod (ms0 / 1000 - (number - 1) * beat + 64 * beat, 4 * beat);
                        }
                    }
                }
            }
            const bool ext = b.is (at, "PCO2"), old = b.is (at, "PCOB");
            if ((ext || old) && b.u32 (at + 12) == 1)
            {
                size_t e = at + b.u32 (at + 4);
                const size_t count = ext ? b.u16 (at + 0x10) : b.u16 (at + 0x12);
                for (size_t k = 0; k < count && e + 28 <= at + len; ++k)
                {
                    const size_t size = b.u32 (e + 8);
                    if (! b.is (e, ext ? "PCP2" : "PCPT") || size < 28) break;
                    const auto hot = b.u32 (e + 12);
                    const double ms = b.u32 (e + (ext ? 20 : 32));
                    if (hot >= 1 && hot <= 8 && ms < 1e8) s.cues[hot - 1] = ms / 1000;
                    e += size;
                }
            }
            at += len;
        }
        juce::ignoreUnused (best);
    }
    for (double c : s.cues) any = any || c >= 0;
    return any;
}

// ================================================================ a collection
DjLibrary readCollection (const juce::File& f)
{
    DjLibrary out;
    out.name = "rekordbox";
    out.root = f;
    const auto xml = f.getSize() < 400 * 1024 * 1024 ? juce::parseXML (f) : nullptr;
    if (xml == nullptr || ! xml->hasTagName ("DJ_PLAYLISTS"))
    {
        out.problem = "Not a collection exported from rekordbox";
        return out;
    }
    std::map<juce::String, int> byId, byPath;
    for (auto& s : readRekordbox (f))
    {
        DjSong d;
        static_cast<RekordboxSong&> (d) = s;
        byPath[s.path.toLowerCase()] = (int) out.songs.size();
        out.songs.push_back (std::move (d));
    }
    if (const auto* all = xml->getChildByName ("COLLECTION"))
        for (auto* t : all->getChildWithTagNameIterator ("TRACK"))
        {
            const auto it = byPath.find (rekordboxPath (t->getStringAttribute ("Location")).toLowerCase());
            if (it == byPath.end()) continue;
            byId[t->getStringAttribute ("TrackID")] = it->second;
            auto& s = out.songs[(size_t) it->second];
            s.title = t->getStringAttribute ("Name");
            s.artist = t->getStringAttribute ("Artist");
            s.seconds = t->getIntAttribute ("TotalTime");
            s.size = t->getStringAttribute ("Size").getLargeIntValue();
        }
    const std::function<void (const juce::XmlElement&, const juce::String&, int)> walk = [&] (const juce::XmlElement& n, const juce::String& path, int depth)
    {
        if (depth > 16) return;
        for (auto* c : n.getChildWithTagNameIterator ("NODE"))
        {
            const auto name = c->getStringAttribute ("Name");
            if (c->getIntAttribute ("Type") == 0)
                walk (*c, depth == 0 ? juce::String() : path + name + "/", depth + 1);      // the first is the root
            else
            {
                DjList l;
                l.name = path + name;
                const bool location = c->getIntAttribute ("KeyType") == 1;
                for (auto* t : c->getChildWithTagNameIterator ("TRACK"))
                {
                    const auto key = t->getStringAttribute ("Key");
                    const auto& m = location ? byPath : byId;
                    if (const auto it = m.find (location ? rekordboxPath (key).toLowerCase() : key); it != m.end()) l.songs.push_back (it->second);
                }
                out.lists.push_back (std::move (l));
            }
        }
    };
    if (const auto* lists = xml->getChildByName ("PLAYLISTS")) walk (*lists, {}, 0);
    return out;
}

// ================================================================ writing
std::vector<juce::String> readM3u (const juce::File& f)
{
    std::vector<juce::String> out;
    if (f.getSize() > 8 * 1024 * 1024) return out;
    for (auto line : juce::StringArray::fromLines (f.loadFileAsString()))
    {
        line = line.trim();
        if (line.isEmpty() || line.startsWithChar ('#') || line.contains ("://")) continue;
        out.push_back (f.getParentDirectory().getChildFile (native (line)).getFullPathName());
    }
    return out;
}

bool writeM3u (const juce::File& f, const OutList& l, const std::function<juce::String (const DjSong&)>& place)
{
    juce::String t = "#EXTM3U\n";
    for (auto& s : l.songs)
    {
        const auto p = place (s);
        if (p.isEmpty()) continue;
        const auto shown = (s.artist.isNotEmpty() ? s.artist + " - " : juce::String()) + (s.title.isNotEmpty() ? s.title : juce::File (s.path).getFileNameWithoutExtension());
        t << "#EXTINF:" << (int) s.seconds << "," << shown.replaceCharacters ("\r\n", "  ") << "\n" << p << "\n";
    }
    return f.replaceWithText (t, false, false, "\n");
}

bool writeCollection (const juce::File& f, const std::vector<OutList>& lists)
{
    juce::XmlElement root ("DJ_PLAYLISTS");
    root.setAttribute ("Version", "1.0.0");
    auto* product = root.createNewChildElement ("PRODUCT");
    product->setAttribute ("Name", "Loopblade");
    product->setAttribute ("Version", "1.0");
    product->setAttribute ("Company", "");
    auto* all = root.createNewChildElement ("COLLECTION");
    std::map<juce::String, int> ids;
    for (auto& l : lists)
        for (auto& s : l.songs)
        {
            if (! ids.insert ({ s.path.toLowerCase(), (int) ids.size() + 1 }).second) continue;
            auto* t = all->createNewChildElement ("TRACK");
            const auto two = [] (double v) { return juce::String (v, 2); };
            t->setAttribute ("TrackID", (int) ids.size());
            t->setAttribute ("Name", s.title.isNotEmpty() ? s.title : juce::File (s.path).getFileNameWithoutExtension());
            t->setAttribute ("Artist", s.artist);
            t->setAttribute ("Kind", juce::File (s.path).getFileExtension().substring (1).toUpperCase() + " File");
            t->setAttribute ("Size", juce::String (juce::File (s.path).getSize()));
            t->setAttribute ("TotalTime", (int) s.seconds);
            if (s.bpm > 0) t->setAttribute ("AverageBpm", two (s.bpm));
            t->setAttribute ("Tonality", keyName (s));
            t->setAttribute ("Location", encoded (s.path));
            if (s.bpm > 0)
            {
                auto* g = t->createNewChildElement ("TEMPO");
                g->setAttribute ("Inizio", juce::String (s.first, 3));
                g->setAttribute ("Bpm", two (s.bpm));
                g->setAttribute ("Metro", "4/4");
                g->setAttribute ("Battito", 1);
            }
            for (int c = 0; c < 8; ++c)
                if (s.cues[c] >= 0)
                {
                    auto* m = t->createNewChildElement ("POSITION_MARK");
                    m->setAttribute ("Name", "");
                    m->setAttribute ("Type", 0);
                    m->setAttribute ("Start", juce::String (s.cues[c], 3));
                    m->setAttribute ("Num", c);
                }
        }
    all->setAttribute ("Entries", (int) ids.size());
    auto* top = root.createNewChildElement ("PLAYLISTS")->createNewChildElement ("NODE");
    top->setAttribute ("Type", 0);
    top->setAttribute ("Name", "ROOT");
    top->setAttribute ("Count", (int) lists.size());
    for (auto& l : lists)
    {
        auto* n = top->createNewChildElement ("NODE");
        n->setAttribute ("Name", l.name);
        n->setAttribute ("Type", 1);
        n->setAttribute ("KeyType", 0);
        n->setAttribute ("Entries", (int) l.songs.size());
        for (auto& s : l.songs) n->createNewChildElement ("TRACK")->setAttribute ("Key", ids[s.path.toLowerCase()]);
    }
    return f.getParentDirectory().createDirectory().wasOk() && root.writeTo (f);
}

namespace
{
// where a song of these is on the drive; two with one name get two names
std::map<juce::String, juce::File> places (const juce::File& root, const std::vector<OutList>& lists)
{
    std::map<juce::String, juce::File> out;
    std::set<juce::String> taken;
    const auto music = root.getChildFile ("Loopblade").getChildFile ("Music");
    for (auto& l : lists)
        for (auto& s : l.songs)
        {
            const juce::File from (s.path);
            const auto key = s.path.toLowerCase();
            if (out.count (key) != 0) continue;
            if (from.isAChildOf (root))      // is there already
            {
                out[key] = from;
                continue;
            }
            const auto base = safeName (from.getFileNameWithoutExtension()), ext = from.getFileExtension();
            auto f = music.getChildFile (base + ext);
            for (int k = 2; taken.count (f.getFullPathName().toLowerCase()) != 0 || (f.existsAsFile() && f.getSize() != from.getSize()); ++k)
                f = music.getChildFile (base + " (" + juce::String (k) + ")" + ext);
            taken.insert (f.getFullPathName().toLowerCase());
            out[key] = f;
        }
    return out;
}
}

juce::int64 bytesToCopy (const juce::File& root, const std::vector<OutList>& lists)
{
    juce::int64 n = 0;
    for (auto& [from, to] : places (root, lists))
        if (! to.existsAsFile()) n += juce::File (from).getSize();
    return n;
}

OutResult writeDrive (const juce::File& root, const std::vector<OutList>& lists, std::atomic<float>& progress, const std::atomic<bool>& stop)
{
    OutResult r;
    progress = 0;
    const auto where = places (root, lists);
    const auto need = bytesToCopy (root, lists);
    if (need + 8 * 1024 * 1024 > root.getBytesFreeOnVolume())
    {
        r.problem = "Not enough room: " + juce::File::descriptionOfSizeInBytes (need) + " needed, " + juce::File::descriptionOfSizeInBytes (root.getBytesFreeOnVolume()) + " free";
        return r;
    }
    const auto base = root.getChildFile ("Loopblade"), playlists = base.getChildFile ("Playlists");
    if (! base.getChildFile ("Music").createDirectory().wasOk() || ! playlists.createDirectory().wasOk())
    {
        r.problem = "The drive cannot be written to";
        return r;
    }
    std::set<juce::String> there;
    juce::int64 done = 0;
    for (auto& [key, to] : where)
    {
        if (stop)
        {
            r.problem = "Stopped. What was copied so far stays on the drive";
            return r;
        }
        juce::File from (key);
        if (! from.existsAsFile())
        {
            ++r.missing;
            continue;
        }
        if (to.existsAsFile())
            ++r.already;
        else
        {
            // under another name until it is whole: pulling the drive out leaves no half song
            const auto part = to.getSiblingFile (to.getFileName() + ".part");
            bool ok = false;
            {
                part.deleteFile();      // one of ours, from a copy that was broken off
                juce::FileInputStream in (from);
                juce::FileOutputStream o (part);
                if (in.openedOk() && o.openedOk())
                {
                    juce::HeapBlock<char> block (1 << 20);
                    ok = true;
                    while (ok && ! stop)
                    {
                        const int n = in.read (block, 1 << 20);
                        if (n <= 0) break;
                        ok = o.write (block, (size_t) n);
                        done += n;
                        progress = need > 0 ? (float) ((double) done / (double) need) : 1.0f;
                    }
                    o.flush();
                    ok = ok && o.getStatus().wasOk() && in.getPosition() == in.getTotalLength();
                }
            }
            if (! ok || part.getSize() != from.getSize() || ! part.moveFileTo (to))
            {
                part.deleteFile();
                r.problem = stop ? juce::String ("Stopped. What was copied so far stays on the drive") : "Could not copy " + from.getFileName() + ". Is the drive still there?";
                return r;
            }
            ++r.copied;
            r.bytes += to.getSize();
        }
        there.insert (key);
    }
    std::set<juce::String> names;
    for (auto& l : lists)
    {
        auto name = safeName (l.name.replaceCharacter ('/', '-'));
        for (int k = 2; ! names.insert (name.toLowerCase()).second; ++k) name = safeName (l.name.replaceCharacter ('/', '-')) + " (" + juce::String (k) + ")";
        const auto f = playlists.getChildFile (name + ".m3u8");
        const bool ok = writeM3u (f, l,
                                  [&] (const DjSong& s)
                                  {
                                      const auto key = s.path.toLowerCase();
                                      return there.count (key) != 0 ? where.at (key).getRelativePathFrom (playlists).replaceCharacter ('\\', '/') : juce::String();
                                  });
        if (! ok)
        {
            r.problem = "The playlist " + name + " could not be written";
            return r;
        }
        ++r.lists;
    }
    // with the songs where they are on this computer, so that rekordbox finds them
    if (! writeCollection (base.getChildFile ("For rekordbox.xml"), lists)) r.problem = "The collection for rekordbox could not be written";
    progress = 1;
    return r;
}
}