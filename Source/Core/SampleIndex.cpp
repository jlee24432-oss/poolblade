#include "Core/SampleIndex.h"
#include "Core/Os.h"
#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <unordered_set>

namespace lb
{
namespace
{
constexpr size_t kMost = 400000;
constexpr int kMagic = 0x4c425352;

std::string lower (const juce::String& s)
{
    return s.toLowerCase().toStdString();
}

// Words of letters, and numbers, of a name. "Kick_124BPM-Amin" is kick, 124, bpm, amin.
std::vector<std::string> wordsOf (const std::string& s)
{
    std::vector<std::string> out;
    std::string now;
    int kind = 0;
    for (const char ch : s)
    {
        const auto c = (unsigned char) ch;
        const int k = std::isdigit (c) ? 2 : std::isalpha (c) || c == '#' || c >= 128 ? 1 : 0;
        if (k != kind && ! now.empty())
        {
            out.push_back (now);
            now.clear();
        }
        kind = k;
        if (k != 0) now += (char) std::tolower (c);
    }
    if (! now.empty()) out.push_back (now);
    return out;
}

struct Rule
{
    SampleKind kind;
    std::vector<const char*> words;
};

// In order: the first that fits wins.
const std::vector<Rule>& rules()
{
    using K = SampleKind;
    static const std::vector<Rule> r = {
        { K::wavetable, { "wavetable", "wavetables" } },
        { K::vocal, { "vocal", "vocals", "vox", "voice", "voices", "acapella", "acappella", "choir", "adlib", "adlibs", "shout", "chant", "spoken", "singer" } },
        { K::effect, { "fx",         "sfx",         "riser",   "risers",  "uplifter", "downlifter", "sweep",   "sweeps",   "impact",     "impacts", "whoosh",
                       "transition", "transitions", "noise",   "foley",   "ambience", "atmos",      "texture", "textures", "explosion",  "laser",   "siren",
                       "sirens",     "glitch",      "scratch", "buildup", "reverse",  "uplift",     "downer",  "boom",     "soundscape", "fills",   "drone" } },
        { K::kick, { "kick", "kicks", "bd", "bassdrum", "kik", "kck" } },
        { K::snare, { "snare", "snares", "sd", "rim", "rimshot", "rims", "snr" } },
        { K::clap, { "clap", "claps", "snap", "snaps", "cp" } },
        { K::hat, { "hat", "hats", "hihat", "hihats", "hh", "chh", "ohh", "openhat", "closedhat" } },
        { K::cymbal, { "cymbal", "cymbals", "crash", "ride", "rides", "crashes", "splash" } },
        { K::tom, { "tom", "toms" } },
        { K::percussion, { "perc",  "percs",  "percussion", "percussive", "shaker",   "shakers", "tambourine", "tamb",    "conga",  "congas", "bongo",   "bongos", "cowbell",
                           "clave", "claves", "woodblock",  "block",      "triangle", "cabasa",  "maraca",     "maracas", "djembe", "tabla",  "timbale", "guiro",  "agogo" } },
        { K::drumLoop, { "breakbeat", "break", "breaks", "toploop", "top", "tops", "drumloop", "drumloops", "beat", "beats", "groove", "drums", "drum" } },
        { K::bass, { "bass", "basses", "sub", "subs", "reese", "808", "basslines", "bassline", "wobble", "growl", "growls" } },
        { K::pad, { "pad", "pads", "ambient", "swell", "drones" } },
        { K::guitar, { "guitar", "guitars", "gtr", "acoustic", "strum", "banjo", "ukulele", "mandolin" } },
        { K::strings,
          { "strings", "string", "violin", "cello", "viola", "brass", "horn", "horns", "trumpet", "sax", "saxophone", "trombone", "flute", "orchestral", "orchestra", "woodwind",
            "clarinet", "pizzicato" } },
        { K::keys,
          { "keys", "key", "piano", "pianos", "rhodes", "organ", "chord", "chords", "electric", "epiano", "wurli", "clav", "harp", "bell", "bells", "mallet", "marimba",
            "vibraphone" } },
        { K::lead, { "lead", "leads", "synth", "synths", "arp", "arps", "melody", "melodies", "melodic", "pluck", "plucks", "stab", "stabs", "hook", "acid", "riff", "sequence" } }
    };
    return r;
}

SampleKind kindFrom (const std::vector<std::string>& words)
{
    for (auto& r : rules())
        for (auto* w : r.words)
            if (std::find (words.begin(), words.end(), w) != words.end()) return r.kind;
    return SampleKind::other;
}

// A note name with nothing else in the word: a, a#, bb, am, amin, aminor, cmaj.
bool keyFrom (const std::string& w, int& key, bool& minor, bool& sure)
{
    if (w.empty() || w[0] < 'a' || w[0] > 'g') return false;
    static constexpr int notes[] = { 9, 11, 0, 2, 4, 5, 7 };
    int k = notes[w[0] - 'a'];
    size_t i = 1;
    sure = false;
    if (i < w.size() && w[i] == '#')
    {
        ++k;
        ++i;
        sure = true;
    }
    else if (i < w.size() && w[i] == 'b' && (w.size() == 2 || w.compare (2, 1, "m") == 0))
    {
        --k;
        ++i;
        sure = w.size() > 2;
    }
    const auto rest = w.substr (i);
    if (rest == "m" || rest == "min" || rest == "minor")
        minor = true;
    else if (rest == "maj" || rest == "major")
        minor = false;
    else if (! rest.empty())
        return false;
    if (rest.size() >= 3) sure = true;
    if (rest == "m" && w.size() > 2) sure = true;
    key = (k + 12) % 12;
    minor = minor && ! rest.empty() && rest != "maj" && rest != "major";
    return true;
}

// A string of the kept file, or false where it is cut short or is not sound text. The stream's own readString takes the bytes
// as they are, and a damaged one that promises more bytes than there are makes every later step through it run past its end.
bool readText (juce::MemoryInputStream& in, juce::String& out)
{
    const auto left = (size_t) in.getNumBytesRemaining();
    if (left == 0) return false;
    const auto* at = static_cast<const char*> (in.getData()) + in.getPosition();
    const auto* end = static_cast<const char*> (std::memchr (at, 0, left));
    // no path is longer than this
    if (end == nullptr || end - at > 100000) return false;
    // JUCE's own check does not look at the bytes that follow the first of a letter, so those are checked here
    for (const auto* p = at; p < end;)
    {
        const auto first = (unsigned char) *p++;
        if (first < 0x80) continue;
        const int more = first < 0xc2 ? 0 : first < 0xe0 ? 1 : first < 0xf0 ? 2 : first <= 0xf4 ? 3 : 0;
        if (more == 0 || end - p < more) return false;
        for (int i = 0; i < more; ++i)
            if (((unsigned char) *p++ & 0xc0) != 0x80) return false;
    }
    if (! juce::CharPointer_UTF8::isValidString (at, (int) (end - at))) return false;
    out =juce::String (juce::CharPointer_UTF8 (at), juce::CharPointer_UTF8 (end));
    in.setPosition (in.getPosition() + (end - at) + 1);
    return true;
}
}

juce::String sampleKindName (SampleKind k)
{
    static const char* const names[] = {
        "Other", "Kick",   "Snare",    "Clap", "Hat", "Cymbal", "Tom", "Percussion", "Drum loop", "Bass", "Keys and chords", "Lead and synth", "Pad", "Guitar", "Strings and brass",
        "Vocal", "Effect", "Wavetable"
    };
    return names[std::min ((int) k, (int) SampleKind::count - 1)];
}

juce::String Sample::keyName() const
{
    if (key < 0) return {};
    static const char* const n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (n[key % 12]) + (minor ? "m" : "");
}

void describeSample (Sample& s, const juce::String& underRoot)
{
    const auto rel = underRoot.replaceCharacter ('\\', '/');
    s.name = rel.fromLastOccurrenceOf ("/", false, false).upToLastOccurrenceOf (".", false, false);
    s.hay = lower (rel);
    const auto name = wordsOf (lower (s.name)), folders = wordsOf (lower (rel.upToLastOccurrenceOf ("/", false, false)));
    const auto has = [] (const std::vector<std::string>& w, const char* x) { return std::find (w.begin(), w.end(), x) != w.end(); };
    // ---- tempo: 124bpm, bpm 124, or a likely number on its own between separators
    for (size_t i = 0; i < name.size(); ++i)
    {
        if (! std::isdigit ((unsigned char) name[i][0]) || name[i].size() > 3) continue;
        const int v = std::atoi (name[i].c_str());
        const bool said = (i + 1 < name.size() && name[i + 1] == "bpm") || (i > 0 && name[i - 1] == "bpm");
        if (said && v >= 40 && v <= 240)
        {
            s.bpm = (float) v;
            break;
        }
        // a lone 808 or 909 is a machine, and 01 a number in a series
        if (s.bpm == 0 && v >= 70 && v <= 190 && name[i][0] != '0') s.bpm = (float) v;
    }
    // ---- key
    bool sureKey = false;
    for (auto& w : name)
    {
        int key = -1;
        bool minor = true, sure = false;
        if (! keyFrom (w, key, minor, sure)) continue;
        // a letter on its own is a key only where a tempo says it is that kind of name; "a" and "am" are words
        if (! sure && (s.bpm == 0 || (w.size() == 1 && w[0] == 'a'))) continue;
        if (sure || ! sureKey)
        {
            s.key = key;
            s.minor = minor;
            sureKey = sure;
        }
    }
    const bool loopWord = has (name, "loop") || has (name, "loops") || has (folders, "loops") || has (folders, "loop");
    const bool shotWord = has (name, "oneshot") || has (name, "shot") || has (folders, "oneshots") || has (folders, "shots") || has (folders, "shot") || has (folders, "oneshot");
    s.loop = (loopWord && ! (shotWord && ! has (name, "loop"))) || (s.bpm > 0 && ! shotWord);
    if (! s.loop) s.bpm = 0;      // the number was something else
    s.kind = kindFrom (name);
    if (s.kind == SampleKind::other)
    {
        // the nearest folder first
        auto f = rel.upToLastOccurrenceOf ("/", false, false);
        for (int i = 0; i < 4 && s.kind == SampleKind::other && f.isNotEmpty(); ++i)
        {
            s.kind = kindFrom (wordsOf (lower (f.fromLastOccurrenceOf ("/", false, false))));
            f = f.contains ("/") ? f.upToLastOccurrenceOf ("/", false, false) : juce::String();
        }
    }
    if (s.loop && (s.kind == SampleKind::hat || s.kind == SampleKind::kick || s.kind == SampleKind::snare || s.kind == SampleKind::clap)) s.kind = SampleKind::drumLoop;
    if (has (folders, "wavetables") || has (folders, "tables")) s.kind = SampleKind::wavetable;
}

juce::File reachable (const juce::File& f)
{
#if JUCE_WINDOWS
    const auto p = f.getFullPathName();
    return p.length() < 248 || p.startsWith ("\\\\") ? f : juce::File::createFileWithoutCheckingPath ("\\\\?\\" + p);
#else
    return f;      // only Windows needs a long path said in a special way
#endif
}

bool lockedByAbleton (const juce::File& f)
{
    juce::FileInputStream in (reachable (f));
    if (! in.openedOk()) return false;
    char b[32];
    if (in.read (b, 12) != 12 || std::memcmp (b, "FORM", 4) != 0 || std::memcmp (b + 8, "AIFC", 4) != 0) return false;
    juce::int64 at = 12;
    for (int chunks = 0; chunks < 64 && in.setPosition (at) && in.read (b, 8) == 8; ++chunks)
    {
        const auto size = (juce::int64) juce::ByteOrder::bigEndianInt (b + 4);
        if (std::memcmp (b, "COMM", 4) == 0) return in.read (b, 22) == 22 && std::memcmp (b + 18, "able", 4) == 0;
        at += 8 + size + (size & 1);
    }
    return false;
}

std::vector<SampleFolder> usualSampleFolders()
{
    using F = juce::File;
    std::vector<SampleFolder> out;
    const auto add = [&out] (const juce::String& name, const F& f)
    {
        if (! f.isDirectory()) return;
        // not inside one that is already there
        for (auto& o : out)
            if (f == o.folder || f.isAChildOf (o.folder)) return;
        std::erase_if (out, [&f] (auto& o) { return o.folder.isAChildOf (f); });
        auto label = name;
        for (int n = 2; std::any_of (out.begin(), out.end(), [&] (auto& o) { return o.name == label; }); ++n) label = name + " " + juce::String (n);
        out.push_back ({ label, f });
    };
    const auto home = F::getSpecialLocation (F::userHomeDirectory), docs = F::getSpecialLocation (F::userDocumentsDirectory),
               data = F::getSpecialLocation (F::commonApplicationDataDirectory), pub = F::getSpecialLocation (F::commonDocumentsDirectory),
               roaming = F::getSpecialLocation (F::userApplicationDataDirectory), music = F::getSpecialLocation (F::userMusicDirectory);
    std::vector<F> docFolders { docs };
    for (auto& d : { home.getChildFile ("Documents"), home.getChildFile ("OneDrive/Documents") })
        if (std::find (docFolders.begin(), docFolders.end(), d) == docFolders.end()) docFolders.push_back (d);
    add ("Splice", home.getChildFile ("Splice"));
    for (auto& d : docFolders)
    {
        add ("Splice", d.getChildFile ("Splice/Samples"));
        add ("Ableton user library", d.getChildFile ("Ableton/User Library"));
        add ("Ableton packs", d.getChildFile ("Ableton/Factory Packs"));
        add ("Ableton projects", d.getChildFile ("Ableton"));
        add ("Serum", d.getChildFile ("Xfer"));
        add ("Vital", d.getChildFile ("Vital"));
        add ("Loopmasters", d.getChildFile ("Loopmasters"));
        add ("Image-Line", d.getChildFile ("Image-Line/FL Studio"));
        add ("Native Instruments", d.getChildFile ("Native Instruments"));
        add ("Output", d.getChildFile ("Output"));
        add ("Maschine", d.getChildFile ("Maschine"));
    }
    add ("Loopcloud", home.getChildFile ("Loopcloud"));
    add ("Loopcloud", F ("C:\\Loopcloud"));
    for (auto& f : data.getChildFile ("Ableton").findChildFiles (F::findDirectories, false, "Live *")) add ("Ableton core library", f.getChildFile ("Resources/Core Library"));
    add ("Arturia", data.getChildFile ("Arturia/Samples"));
    add ("Loopmasters", data.getChildFile ("Loopmasters"));
    add ("Native Instruments", pub.getChildFile ("Native Instruments"));
    for (auto& f : roaming.findChildFiles (F::findDirectories, false, "*"))
        if (f.getFileName().containsIgnoreCase ("records") || f.getFileName().containsIgnoreCase ("samples")) add (f.getFileName(), f);
    // folders that say what they are, not too deep
    const auto look = [&add] (auto&& self, const F& f, int depth) -> void
    {
        if (depth > 3) return;
        juce::Array<F> inside;
        f.findChildFiles (inside, F::findDirectories | F::ignoreHiddenFiles, false);
        for (auto& x : inside)
        {
            const auto n = x.getFileName().toLowerCase();
            if (n == "sample packs" || n == "samples" || n == "sample library" || n == "samplepacks" || n == "one shots" || n == "drum kits" || n.endsWith (" sample pack") ||
                n.endsWith (" samples"))
                add (n == "samples" ? x.getParentDirectory().getFileName() + " samples" : x.getFileName(), x);
            else if (! n.startsWithChar ('.') && n != "node_modules" && n != "appdata" && n != "dev")
                self (self, x, depth + 1);
        }
    };
    for (auto& f : { home.getChildFile ("Downloads"), F::getSpecialLocation (F::userDesktopDirectory), music }) look (look, f, 0);
    for (auto& d : docFolders)
        for (auto& f : d.findChildFiles (F::findDirectories | F::ignoreHiddenFiles, false))
            if (f.getFileName().containsIgnoreCase ("sample")) add (f.getFileName(), f);
    juce::Array<F> roots;
    F::findFileSystemRoots (roots);
    for (auto& r : roots)
        if (r.getFullPathName() != "C:\\" && r.isOnHardDisk())
            for (auto& f : r.findChildFiles (F::findDirectories | F::ignoreHiddenFiles, false))
                if (f.getFileName().containsIgnoreCase ("sample") || f.getFileName().equalsIgnoreCase ("splice")) add (f.getFileName(), f);
    return out;
}

SampleIndex::SampleIndex (juce::File f) : cache (std::move (f)) {}

SampleIndex::~SampleIndex()
{
    stop();
}

void SampleIndex::stop()
{
    quit = true;
    if (thread.joinable()) thread.join();
    quit = false;
}

SampleIndex::Ptr SampleIndex::get() const
{
    const std::lock_guard<std::mutex> l (lock);
    return contents;
}

void SampleIndex::publish (std::shared_ptr<Contents> c)
{
    const std::lock_guard<std::mutex> l (lock);
    contents = std::move (c);
    ++changes;
}

void SampleIndex::rescan (std::function<std::vector<SampleFolder>()> where)
{
    stop();
    scanning = true;
    thread = std::thread (
        [this, where = std::move (where)]
        {
            os::paceThisThread (os::Pace::lowest);
            try
            {
                scanNow (where());
            }
            catch (const std::exception&)
            {
                scanning = false;
            }
        });
}

void SampleIndex::scanNow (const std::vector<SampleFolder>& folders)
{
    scanning = true;
    auto c = std::make_shared<Contents>();
    bool whole = false;
    try
    {
        whole = scan (folders, *c);
    }
    catch (const std::exception&)
    {
    }
    if (whole)
    {
        save (*c);
        publish (std::move (c));
    }
    scanning = false;
}

bool SampleIndex::scan (const std::vector<SampleFolder>& folders, Contents& c)
{
    counted = 0;
    c.folders = folders;
    if (c.folders.size() > 250) c.folders.resize (250);
    std::unordered_set<std::string> seen;      // the same name and size: the same sound
    static const juce::StringArray endings { ".wav", ".aif", ".aiff", ".flac", ".mp3", ".ogg", ".m4a" };
    const auto slash = juce::File::getSeparatorString();
    for (size_t source = 0; source < c.folders.size(); ++source)
    {
        const auto root = c.folders[source].folder.getFullPathName();
        std::vector<std::pair<juce::String, int>> todo { { root, 0 } };
        while (! todo.empty())
        {
            if (quit) return false;
            const auto [dir, depth] = todo.back();
            todo.pop_back();
            os::list (dir, endings, [&, &dir = dir, depth = depth] (const os::Entry& e)
            {
                if (e.folder)
                {
                    const bool dots = e.name[0] == '.';
                    if (! dots && ! e.elsewhere && depth < 24 && ! e.name.equalsIgnoreCase ("__MACOSX")) todo.push_back ({ dir + slash + e.name, depth + 1 });
                    return true;
                }
                if (c.samples.size() >= kMost) return false;
                Sample s;
                s.size = e.size;
                if (s.size < 200) return true;
                s.time = e.time;
                s.cloud = e.cloud;
                const juce::String& file = e.name;
                if (! seen.insert (lower (file) + "|" + std::to_string (s.size)).second)
                {
                    ++c.duplicates;
                    return true;
                }
                s.path = dir + slash + file;
                if (! s.cloud && (file.endsWithIgnoreCase (".aif") || file.endsWithIgnoreCase (".aiff")) && lockedByAbleton (juce::File::createFileWithoutCheckingPath (s.path)))
                {
                    ++c.locked;
                    return true;
                }
                s.source = (juce::uint8) source;
                describeSample (s, s.path.substring (root.length() + (root.endsWithChar (slash[0]) ? 0 : 1)));
                c.samples.push_back (std::move (s));
                counted = (int) c.samples.size();
                return true;
            });
        }
    }
    std::sort (c.samples.begin(), c.samples.end(),
               [] (const Sample& a, const Sample& b)
               {
                   const int k = a.name.compareNatural (b.name);
                   return k != 0 ? k < 0 : a.path < b.path;
               });
    return true;
}

void SampleIndex::save (const Contents& c) const
{
    juce::MemoryOutputStream o;
    o.writeInt (kMagic);
    o.writeInt ((int) c.folders.size());
    for (auto& f : c.folders)
    {
        o.writeString (f.name);
        o.writeString (f.folder.getFullPathName());
    }
    o.writeInt (c.duplicates);
    o.writeInt (c.locked);
    o.writeInt ((int) c.samples.size());
    for (auto& s : c.samples)
    {
        o.writeString (s.path);
        o.writeInt64 (s.size);
        o.writeInt64 (s.time);
        o.writeByte ((char) s.source);
        o.writeBool (s.cloud);
    }
    cache.getParentDirectory().createDirectory();
    cache.replaceWithData (o.getData(), o.getDataSize());
}

void SampleIndex::load()
{
    juce::MemoryBlock b;
    if (! cache.existsAsFile() || ! cache.loadFileAsData (b)) return;
    juce::MemoryInputStream in (b, false);
    // nothing is taken from the file on trust: every number and string is checked against what is left of it
    const auto left = [&in] { return in.getNumBytesRemaining(); };
    if (left() < 8 || in.readInt() != kMagic) return;
    auto c = std::make_shared<Contents>();
    const int folders = in.readInt();
    if (folders < 0 || folders > 250) return;
    for (int i = 0; i < folders; ++i)
    {
        juce::String name, path;
        if (! readText (in, name) || ! readText (in, path) || ! juce::File::isAbsolutePath (path)) return;
        c->folders.push_back ({ name, juce::File (path) });
    }
    if (left() < 12) return;
    c->duplicates = std::max (0, in.readInt());
    c->locked = std::max (0, in.readInt());
    const int n = in.readInt();
    if (n < 0 || n > (int) kMost) return;
    for (int i = 0; i < n; ++i)
    {
        // a sample that is cut short or is not sound ends the list: what came before it is kept
        Sample s;
        if (! readText (in, s.path) || left() < 18) break;
        s.size = in.readInt64();
        s.time = in.readInt64();
        s.source = (juce::uint8) in.readByte();
        s.cloud = in.readBool();
        if (s.source >= c->folders.size()) continue;
        const auto root = c->folders[s.source].folder.getFullPathName();
        if (! s.path.startsWith (root) || s.path.length() <= root.length()) continue;
        describeSample (s, s.path.substring (root.length() + (root.endsWithChar ('\\') ? 0 : 1)));
        c->samples.push_back (std::move (s));
    }
    publish (std::move (c));
}

bool keysGoTogether (int key, bool minor, int other, bool otherMinor)
{
    if (key < 0 || other < 0) return false;
    const auto circle = [] (int k, bool m) { return (((m ? k + 3 : k) * 7) % 12 + 12) % 12; };
    int d = std::abs (circle (key, minor) - circle (other, otherMinor));
    d = std::min (d, 12 - d);
    return d == 0 || (d == 1 && minor == otherMinor);
}

bool keyFromText (const juce::String& text, int& key, bool& minor)
{
    const auto t = text.trim().toLowerCase();
    if (t.isEmpty()) return false;
    const int at = juce::String ("c d ef g a b").indexOfChar (t[0]);
    if (at < 0 || t[0] == ' ') return false;
    key = at;
    int used = 1;
    if (t.length() > 1 && (t[1] == '#' || t[1] == 's'))
    {
        key = (key + 1) % 12;
        ++used;
    }
    else if (t.length() > 1 && t[1] == 'b')
    {
        key = (key + 11) % 12;
        ++used;
    }
    const auto rest = t.substring (used).trim();
    minor = rest.startsWith ("m") && ! rest.startsWith ("maj");
    return rest.isEmpty() || rest == "m" || rest.startsWith ("min") || rest.startsWith ("maj");
}

SampleWords readWords (const juce::String& text)
{
    SampleWords w;
    // what people type, and what files are called
    static const std::map<std::string, std::vector<std::string>> same { { "bd", { "kick", "bd", "bassdrum", "bass drum" } },
                                                                        { "kicks", { "kick" } },
                                                                        { "hh", { "hat", "hh" } },
                                                                        { "hihat", { "hat", "hh" } },
                                                                        { "hi-hat", { "hat" } },
                                                                        { "hats", { "hat" } },
                                                                        { "vox", { "vox", "vocal", "voice" } },
                                                                        { "vocals", { "vocal", "vox" } },
                                                                        { "vocal", { "vocal", "vox" } },
                                                                        { "fx", { "fx", "effect", "riser", "impact" } },
                                                                        { "perc", { "perc" } },
                                                                        { "percussion", { "perc" } },
                                                                        { "sd", { "snare", "sd" } },
                                                                        { "snares", { "snare" } },
                                                                        { "claps", { "clap" } },
                                                                        { "synth", { "synth", "lead" } },
                                                                        { "reese", { "reese" } },
                                                                        { "sub", { "sub" } },
                                                                        { "pads", { "pad" } },
                                                                        { "gtr", { "guitar", "gtr" } },
                                                                        { "piano", { "piano", "keys" } },
                                                                        { "strings", { "string" } },
                                                                        { "loops", { "loop" } },
                                                                        { "uplifter", { "uplift", "riser" } } };
    for (auto& token : juce::StringArray::fromTokens (text, " ", "\""))
    {
        auto t = token.trim();
        const bool quoted = t.startsWithChar ('"');
        t = t.unquoted().trim();
        if (t.isEmpty()) continue;
        const auto v = t.fromFirstOccurrenceOf (":", false, false);
        if (! quoted && t.startsWithIgnoreCase ("bpm:"))
        {
            w.bpmFrom = v.upToFirstOccurrenceOf ("-", false, false).getFloatValue();
            w.bpmTo = v.contains ("-") ? v.fromFirstOccurrenceOf ("-", false, false).getFloatValue() : w.bpmFrom;
            if (w.bpmTo < w.bpmFrom) std::swap (w.bpmFrom, w.bpmTo);
            continue;
        }
        if (! quoted && t.startsWithIgnoreCase ("key:"))
        {
            if (! keyFromText (v, w.key, w.minor)) w.key = -1;
            w.minorSaid = w.minor;
            continue;
        }
        if (! quoted && t.startsWithIgnoreCase ("kind:"))
        {
            for (int k = 0; k < (int) SampleKind::count && v.isNotEmpty(); ++k)
                if (sampleKindName ((SampleKind) k).startsWithIgnoreCase (v)) w.kind = k;
            continue;
        }
        if (! quoted && t.startsWithChar ('-') && t.length() > 1)
        {
            w.none.push_back (t.substring (1).toLowerCase().toStdString());
            continue;
        }
        std::vector<std::string> any;
        for (auto& p : juce::StringArray::fromTokens (quoted ? t : t.replaceCharacter ('|', ' '), quoted ? "" : " ", ""))
        {
            const auto s = p.trim().toLowerCase().toStdString();
            if (s.empty()) continue;
            const auto it = quoted ? same.end() : same.find (s);
            if (it != same.end())
                any.insert (any.end(), it->second.begin(), it->second.end());
            else
                any.push_back (s);
        }
        if (! any.empty()) w.all.push_back (any);
    }
    return w;
}

std::vector<int> SampleIndex::find (const Contents& c, const Query& q)
{
    const auto words = readWords (q.words);
    std::vector<int> out, weaker;
    for (size_t i = 0; i < c.samples.size(); ++i)
    {
        const auto& s = c.samples[i];
        if (q.kind >= 0 && (int) s.kind != q.kind) continue;
        if (words.kind >= 0 && (int) s.kind != words.kind) continue;
        if (q.source >= 0 && s.source != q.source) continue;
        if (q.offSources.contains (s.source) && ! q.onlyOff) continue;
        if (q.shape == 1 && s.loop) continue;
        if (q.shape == 2 && ! s.loop) continue;
        if (q.nearBpm > 0)
        {
            if (s.bpm <= 0) continue;
            // half and twice the speed fit too
            bool fits = false;
            for (float f : { 0.5f, 1.0f, 2.0f }) fits = fits || std::abs (s.bpm * f - q.nearBpm) <= q.nearBpm * 0.04f;
            if (! fits) continue;
        }
        if (words.bpmFrom > 0 && ! (s.bpm >= words.bpmFrom - 0.5f && s.bpm <= words.bpmTo + 0.5f)) continue;
        if (q.off != nullptr && q.off->contains (s.path) != q.onlyOff) continue;
        if (q.only != nullptr && ! q.only->contains (s.path)) continue;
        if (q.key >= 0 || q.fitKey >= 0 || words.key >= 0)
        {
            int key = s.key;
            bool minor = s.minor;
            if (key < 0 && q.heard != nullptr)
                if (auto it = q.heard->find (s.path); it != q.heard->end())
                {
                    key = it->second.first;
                    minor = it->second.second;
                }
            if (q.key >= 0 && key != q.key) continue;
            if (words.key >= 0 && (key != words.key || (words.minorSaid && ! minor))) continue;
            if (q.fitKey >= 0)
            {
                if (key < 0)
                {
                    if (! q.keyless) continue;
                }
                // a name that says only a note leaves open which of the two it is
                else if (q.sameKey ? key != q.fitKey || minor != q.fitMinor : key != q.fitKey && ! keysGoTogether (q.fitKey, q.fitMinor, key, minor))
                    continue;
            }
        }
        bool all = true, inName = true;
        const size_t nameAt = s.hay.rfind ('/') == std::string::npos ? 0 : s.hay.rfind ('/') + 1;
        for (auto& any : words.all)
        {
            bool here = false, named = false;
            for (auto& w : any)
            {
                here = here || s.hay.find (w) != std::string::npos;
                named = named || s.hay.find (w, nameAt) != std::string::npos;
            }
            all = all && here;
            inName = inName && named;
            if (! all) break;
        }
        for (auto& w : words.none) all = all && s.hay.find (w) == std::string::npos;
        if (! all) continue;
        (inName ? out : weaker).push_back ((int) i);
    }
    out.insert (out.end(), weaker.begin(), weaker.end());
    return out;
}
}