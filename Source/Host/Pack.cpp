#include "Host/Pack.h"
#include "Core/Os.h"
#include <set>

namespace lb
{
namespace
{
constexpr juce::int64 kMaxEntry = 1024LL * 1024 * 1024, kMaxTotal = 4 * kMaxEntry;
constexpr int kMaxEntries = 5000;

juce::String safeName (const juce::String& s)
{
    auto n = juce::File::createLegalFileName (s).trim().trimCharactersAtEnd (".").substring (0, 80);
    return n.isEmpty() ? juce::String ("Untitled") : n;
}

// Only plain relative paths, one of the folders a pack is made of, and no name Windows treats specially.
bool allowed (const juce::String& path)
{
    if (path.isEmpty() || path.length() > 300 || path.containsAnyOf (":*?\"<>|\\") || path.startsWithChar ('/')) return false;
    const auto parts = juce::StringArray::fromTokens (path, "/", "");
    for (auto& p : parts)
    {
        if (p.isEmpty() || p == "." || p == ".." || p.endsWithChar ('.') || p.endsWithChar (' ')) return false;
        const auto stem = p.upToFirstOccurrenceOf (".", false, false).toUpperCase();
        if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" || (stem.length() == 4 && (stem.startsWith ("COM") || stem.startsWith ("LPT")))) return false;
        for (auto c : p)
            if (c < 32) return false;
    }
    if (parts.size() == 1) return path == "manifest.json" || path == "project.loopblade";
    const auto ext = path.fromLastOccurrenceOf (".", false, false).toLowerCase();
    static const juce::StringArray audio { "wav", "flac", "mp3", "ogg", "aif", "aiff", "wma" };
    if (parts[0] == "Audio" || parts[0] == "Stems") return parts.size() == 2 && audio.contains (ext);
    return parts[0] == "Plugins" && parts.size() >= 2 && parts.size() <= 8 && parts[1].endsWithIgnoreCase (".vst3");
}

// Every path in the project, visited once each.
template <typename F>
void eachAudioPath (Project& p, F&& f)
{
    p.forEachDevice (
        [&] (DeviceModel& d)
        {
            if (d.sample.isNotEmpty()) f (d.sample);
        });
    for (auto& t : p.tracks)
        if (t.frozen.on()) f (t.frozen.file);
    for (auto& l : p.lanes)
    {
        for (auto& c : l.clips)
            if (c.type == ClipType::audio && c.audio.file.isNotEmpty()) f (c.audio.file);
        for (auto& s : l.slots)
            if (s && s->type == ClipType::audio && s->audio.file.isNotEmpty()) f (s->audio.file);
    }
}

void addTree (juce::ZipFile::Builder& zip, const juce::File& f, const juce::String& name)
{
    if (f.isDirectory())
    {
        for (auto& c : f.findChildFiles (juce::File::findFilesAndDirectories, false)) addTree (zip, c, name + "/" + c.getFileName());
    }
    else if (! f.getFileName().contains (".old"))      // what installers leave behind when they update
        zip.addFile (f, 6, name);
}
}

std::vector<PackPlugin> pluginsOf (const Project& p, const PluginLibrary& lib)
{
    std::vector<PackPlugin> out;
    p.forEachDevice (
        [&] (const DeviceModel& d)
        {
            if (d.kind != DeviceKind::plugin) return;
            if (std::any_of (out.begin(), out.end(), [&] (auto& x) { return x.ref.uid == d.plugin.uid && x.ref.name == d.plugin.name; })) return;
            PackPlugin pp { d.plugin, {}, {} };
            if (auto* e = lib.find (d.plugin)) pp.version = e->desc.version;
            out.push_back (pp);
        });
    return out;
}

juce::Result writePack (const Project& source, const PluginLibrary& lib, const PackOptions& o)
{
    Project p = source;
    juce::ZipFile::Builder zip;
    std::map<juce::String, juce::String> names;
    std::set<juce::String> used;
    juce::StringArray lost;
    eachAudioPath (p,
                   [&] (juce::String& path)
                   {
                       if (auto it = names.find (path); it != names.end())
                       {
                           path = it->second;
                           return;
                       }
                       const auto original = path;
                       if (! juce::File::isAbsolutePath (path) || ! juce::File (path).existsAsFile())
                       {
                           lost.addIfNotAlreadyThere (juce::File::createFileWithoutCheckingPath (path).getFileName());
                           return;
                       }
                       const juce::File f (path);
                       auto name = safeName (f.getFileNameWithoutExtension()) + f.getFileExtension().toLowerCase();
                       for (int k = 2; ! used.insert (name.toLowerCase()).second; ++k)
                           name = safeName (f.getFileNameWithoutExtension()) + " " + juce::String (k) + f.getFileExtension().toLowerCase();
                       const auto inside = "Audio/" + name;
                       if (! allowed (inside)) return;
                       zip.addFile (f, 0, inside);      // audio does not shrink
                       names[original] = inside;
                       path = inside;
                   });
    if (! lost.isEmpty()) return juce::Result::fail ("These samples cannot be found, so the pack would be incomplete: " + lost.joinIntoString (", "));

    auto plugins = pluginsOf (p, lib);
    juce::Array<juce::var> list;
    for (auto& pl : plugins)
    {
        auto* e = lib.find (pl.ref);
        if (e != nullptr && o.ownVendors.contains (e->desc.manufacturerName, true))
        {
            const juce::File f (e->desc.fileOrIdentifier);
            const auto inside = "Plugins/" + safeName (f.getFileNameWithoutExtension()) + ".vst3";
            if (f.exists() && f.hasFileExtension ("vst3") && allowed (inside))
            {
                if (used.insert (inside.toLowerCase()).second) addTree (zip, f, inside);
                pl.bundled = inside;
            }
        }
        auto* d = new juce::DynamicObject();
        d->setProperty ("name", pl.ref.name);
        d->setProperty ("vendor", pl.ref.vendor);
        d->setProperty ("identifier", pl.ref.identifier);
        d->setProperty ("uid", pl.ref.uid);
        d->setProperty ("instrument", pl.ref.instrument);
        d->setProperty ("version", pl.version);
        d->setProperty ("bundled", pl.bundled);
        list.add (juce::var (d));
    }
    if (o.renders.isDirectory())
        for (auto& f : o.renders.findChildFiles (juce::File::findFiles, false, "*.flac;*.wav"))
            if (const auto inside = "Stems/" + safeName (f.getFileNameWithoutExtension()) + f.getFileExtension(); allowed (inside)) zip.addFile (f, 0, inside);

    auto* m = new juce::DynamicObject();
    m->setProperty ("format", 1);
    m->setProperty ("title", p.title);
    m->setProperty ("note", o.note.substring (0, 2000));
    m->setProperty ("bpm", p.bpm);
    m->setProperty ("plugins", list);
    const auto manifest = juce::JSON::toString (juce::var (m));
    zip.addEntry (new juce::MemoryInputStream (manifest.toRawUTF8(), manifest.getNumBytesAsUTF8(), true), 6, "manifest.json", juce::Time::getCurrentTime());
    const auto text = toText (p);
    zip.addEntry (new juce::MemoryInputStream (text.toRawUTF8(), text.getNumBytesAsUTF8(), true), 6, "project.loopblade", juce::Time::getCurrentTime());

    if (auto r = o.out.getParentDirectory().createDirectory(); r.failed()) return r;
    juce::TemporaryFile temp (o.out);
    {
        juce::FileOutputStream out (temp.getFile());
        if (! out.openedOk() || ! zip.writeToStream (out, nullptr)) return juce::Result::fail ("The pack could not be written.");
    }
    return temp.overwriteTargetFileWithTemporary() ? juce::Result::ok() : juce::Result::fail ("The pack could not be replaced.");
}

juce::Result openPack (const juce::File& pack, const juce::File& dest, PackInfo& info)
{
    juce::ZipFile zip (pack);
    const int n = zip.getNumEntries();
    if (n == 0) return juce::Result::fail ("This is not a Loopblade pack, or it is damaged.");
    if (n > kMaxEntries) return juce::Result::fail ("The pack contains too many files.");
    juce::int64 total = 0;
    bool hasProject = false;
    for (int i = 0; i < n; ++i)
    {
        const auto* e = zip.getEntry (i);
        if (e->isSymbolicLink || ! allowed (e->filename))
            return juce::Result::fail ("The pack contains a file that does not belong in one, so it was not opened: " + e->filename.substring (0, 80));
        if (e->uncompressedSize < 0 || e->uncompressedSize > kMaxEntry) return juce::Result::fail ("The pack contains a file that is too large.");
        total += e->uncompressedSize;
        hasProject = hasProject || e->filename == "project.loopblade";
    }
    if (total > kMaxTotal) return juce::Result::fail ("The pack is too large.");
    if (! hasProject) return juce::Result::fail ("The pack has no song in it.");

    const auto folder = dest.getNonexistentChildFile (safeName (pack.getFileNameWithoutExtension()), "", true);
    if (auto r = folder.createDirectory(); r.failed()) return r;
    auto fail = [&folder] (const juce::String& why)
    {
        folder.deleteRecursively();
        return juce::Result::fail (why);
    };
    juce::int64 written = 0;
    for (int i = 0; i < n; ++i)
    {
        const auto* e = zip.getEntry (i);
        const auto target = folder.getChildFile (e->filename);
        if (! target.isAChildOf (folder)) return fail ("The pack is damaged.");
        std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
        if (! in || target.getParentDirectory().createDirectory().failed()) return fail ("The pack could not be extracted.");
        juce::FileOutputStream out (target);
        if (! out.openedOk()) return fail ("The pack could not be extracted.");
        // sizes in a zip can lie, so what really comes out is counted
        char buffer[65536];
        juce::int64 size = 0;
        for (;;)
        {
            const int got = in->read (buffer, (int) sizeof (buffer));
            if (got <= 0) break;
            size += got;
            written += got;
            if (size > kMaxEntry || written > kMaxTotal) return fail ("The pack is too large.");
            if (! out.write (buffer, (size_t) got)) return fail ("The disk is full.");
        }
    }

    info = {};
    info.folder = folder;
    info.project = folder.getChildFile ("project.loopblade");
    const auto loaded = loadProject (info.project);
    if (! loaded.ok) return fail (loaded.error);
    info.title = loaded.project.title;
    info.bpm = loaded.project.bpm;
    info.stems = folder.getChildFile ("Stems").findChildFiles (juce::File::findFiles, false);
    info.stems.sort();

    // the list of plug-ins comes from the song itself; the manifest only adds versions and what is included
    juce::var m;
    const auto mf = folder.getChildFile ("manifest.json");
    if (mf.getSize() < 1024 * 1024)
    {
        juce::MemoryBlock raw;
        mf.loadFileAsData (raw);
        if (raw.getSize() > 0 && juce::CharPointer_UTF8::isValidString (static_cast<const char*> (raw.getData()), (int) raw.getSize())) m = juce::JSON::parse (raw.toString());
    }
    if (m.getDynamicObject() != nullptr && m["note"].isString()) info.note = m["note"].toString().substring (0, 2000);
    loaded.project.forEachDevice (
        [&] (const DeviceModel& d)
        {
            if (d.kind != DeviceKind::plugin ||
                std::any_of (info.plugins.begin(), info.plugins.end(), [&] (auto& x) { return x.ref.uid == d.plugin.uid && x.ref.name == d.plugin.name; }))
                return;
            PackPlugin p { d.plugin, {}, {} };
            if (m.getDynamicObject() != nullptr)
                if (auto* a = m["plugins"].getArray())
                    for (auto& x : *a)
                        if (x.getDynamicObject() != nullptr && x["name"].toString() == d.plugin.name && (int) x["uid"] == d.plugin.uid)
                        {
                            p.version = x["version"].toString().substring (0, 40);
                            const auto inside = x["bundled"].toString();
                            if (inside.startsWith ("Plugins/") && allowed (inside) && folder.getChildFile (inside).exists()) p.bundled = inside;
                        }
            info.plugins.push_back (p);
        });
    return juce::Result::ok();
}

juce::File userVst3Folder()
{
    // Windows' per-user VST3 folder: needs no administrator
    return os::userPlugins ("VST3");
}

juce::Result installBundled (const PackInfo& info, const PackPlugin& p, const juce::File& to)
{
    if (p.bundled.isEmpty() || ! allowed (p.bundled)) return juce::Result::fail ("The pack does not contain this plug-in.");
    const auto from = info.folder.getChildFile (p.bundled);
    const auto target = to.getChildFile (from.getFileName());
    if (target.exists()) return juce::Result::fail (from.getFileName() + " is already in your plug-in folder, and was left alone.");
    if (auto r = to.createDirectory(); r.failed()) return r;
    const bool ok = from.isDirectory() ? from.copyDirectoryTo (target) : from.copyFileTo (target);
    return ok ? juce::Result::ok() : juce::Result::fail ("The plug-in could not be copied.");
}

void useRenders (Project& p, const PackInfo& info, const std::function<double (const juce::File&)>& secondsOf)
{
    for (auto& c : p.channels) c.mute = true;
    for (auto& l : p.lanes) l.mute = true;
    for (auto& f : info.stems)
    {
        // a full mix beside the tracks would double everything
        if (f.getFileNameWithoutExtension().equalsIgnoreCase ("mix")) continue;
        const double seconds = secondsOf (f);
        if (seconds <= 0) continue;
        auto& l = p.addLane (f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("mix - ", false, true).isNotEmpty()
                                 ? f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("mix - ", false, true)
                                 : f.getFileNameWithoutExtension());
        Clip c;
        c.id = p.newId();
        c.type = ClipType::audio;
        c.name = l.name;
        c.audio.file = f.getFullPathName();
        c.audio.warp = false;
        c.length = std::max<Tick> (kPpq, (Tick) std::llround (seconds * p.bpm / 60 * kPpq));
        l.clips.push_back (c);
    }
    validate (p);
}

juce::URL makerPage (const PluginRef& r)
{
    static const std::pair<const char*, const char*> known[] = {
        { "vital", "https://vital.audio" },
        { "matt tytel", "https://vital.audio" },
        { "xfer", "https://xferrecords.com" },
        { "splice", "https://splice.com" },
        { "loopcloud", "https://www.loopcloud.com" },
        { "loopmasters", "https://www.loopcloud.com" },
        { "arturia", "https://www.arturia.com" },
        { "serato", "https://serato.com" },
        { "native instruments", "https://www.native-instruments.com" },
        { "fabfilter", "https://www.fabfilter.com" },
        { "izotope", "https://www.izotope.com" },
        { "valhalla", "https://valhalladsp.com" },
        { "u-he", "https://u-he.com" },
        { "soundtoys", "https://www.soundtoys.com" },
        { "kilohearts", "https://kilohearts.com" },
        { "waves", "https://www.waves.com" },
        { "output", "https://output.com" },
        { "spectrasonics", "https://www.spectrasonics.net" },
        { "tone2", "https://tone2.com" },
        { "reveal sound", "https://www.reveal-sound.com" },
        { "lennardigital", "https://www.lennardigital.com" },
    };
    const auto hay = (r.vendor + " " + r.name).toLowerCase();
    for (auto& [k, url] : known)
        if (hay.contains (k)) return juce::URL (url);
    return juce::URL ("https://duckduckgo.com/").withParameter ("q", (r.vendor + " " + r.name + " VST3 download").substring (0, 120));
}
}
