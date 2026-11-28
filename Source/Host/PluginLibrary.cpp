#include "Host/PluginLibrary.h"
#include "Host/Clap.h"
#include "Host/FactoryScan.h"
#include "Core/Os.h"
#include <set>

namespace lb
{
namespace
{
constexpr int kScanTimeoutMs = 60000;
constexpr int kWatchMs = 4000;
}

PluginRef PluginEntry::ref() const
{
    return { desc.createIdentifierString(), desc.name, desc.manufacturerName, desc.fileOrIdentifier, desc.uniqueId, desc.isInstrument };
}

PluginLibrary::PluginLibrary (juce::File data, juce::File scan)
    : juce::Thread ("Plug-in scanner"), folder (std::move (data)), scanner (std::move (scan)), marker (folder.getChildFile ("opening.txt"))
{
    formats.addFormat (new juce::VST3PluginFormat());
    formats.addFormat (new ClapFormat());
    folder.createDirectory();
}

PluginLibrary::~PluginLibrary()
{
    cancelPendingUpdate();
    stopThread (15000);
    if (loaded) save();
}

juce::StringArray PluginLibrary::defaultFolders()
{
    juce::StringArray out;
    juce::VST3PluginFormat f;
    const auto path = f.getDefaultLocationsToSearch();
    for (int i = 0; i < path.getNumPaths(); ++i) out.addIfNotAlreadyThere (path[i].getFullPathName());
    for (auto& shared : os::sharedPlugins ("VST3")) out.addIfNotAlreadyThere (shared);
    const auto claps = ClapFormat().getDefaultLocationsToSearch();
    for (int i = 0; i < claps.getNumPaths(); ++i) out.addIfNotAlreadyThere (claps[i].getFullPathName());
    for (auto& shared : os::sharedPlugins ("CLAP")) out.addIfNotAlreadyThere (shared);
    return out;
}

void PluginLibrary::start (const juce::StringArray& f)
{
    load();
    {
        const juce::ScopedLock sl (lock);
        folders = f;
        known = seen;
    }
    sortOutCopies();
    // if the marker is still there, opening that plug-in ended the last run
    if (marker.existsAsFile())
    {
        const auto id = marker.loadFileAsString().trim();
        for (auto& e : list)
            if (e.desc.createIdentifierString() == id)
            {
                e.quarantined = true;
                crashedName = e.desc.name;
            }
        marker.deleteFile();
        save();
    }
    triggerAsyncUpdate();      // pages built before this are told what is known
    startThread (juce::Thread::Priority::low);
}

void PluginLibrary::setFolders (const juce::StringArray& f)
{
    const juce::ScopedLock sl (lock);
    folders = f;
    notify();
}

void PluginLibrary::rescan (bool everything)
{
    if (everything) rescanAll = true;
    notify();
}

juce::String PluginLibrary::scanningName() const
{
    const juce::ScopedLock sl (lock);
    return current;
}

const PluginEntry* PluginLibrary::find (const PluginRef& r) const
{
    for (auto& e : list)
        if (! e.hidden && e.desc.createIdentifierString() == r.identifier) return &e;
    // the copy that is listed stands for the others
    for (auto& e : list)
        if (! e.hidden && e.desc.uniqueId == r.uid && e.desc.name == r.name) return &e;
    for (auto& e : list)
        if (e.desc.createIdentifierString() == r.identifier) return &e;
    // the file may have moved, or been updated with a new hash
    for (auto& e : list)
        if (e.desc.uniqueId == r.uid && e.desc.name == r.name) return &e;
    for (auto& e : list)
        if (r.name.isNotEmpty() && e.desc.name == r.name && e.desc.manufacturerName == r.vendor && e.desc.isInstrument == r.instrument) return &e;
    return nullptr;
}

namespace
{
// 1.2.10 is after 1.2.9
int compareVersions (const juce::String& a, const juce::String& b)
{
    const auto x = juce::StringArray::fromTokens (a, ".", ""), y = juce::StringArray::fromTokens (b, ".", "");
    for (int i = 0; i < std::max (x.size(), y.size()); ++i)
        if (const int d = x[i].getIntValue() - y[i].getIntValue(); d != 0) return d;
    return 0;
}
}

// A plug-in that came with the program and is also installed is listed once: the newer, or the built-in one.
void PluginLibrary::sortOutCopies()
{
    const auto tools = toolsFolder();
    for (auto& e : list)
    {
        e.permanent = juce::File::isAbsolutePath (e.desc.fileOrIdentifier) && juce::File (e.desc.fileOrIdentifier).isAChildOf (tools);
        // what a part of the program stands in for is not listed; songs that have it still find it
        e.hidden = e.desc.name == "Serato Hex FX";
    }
    for (auto& a : list)
        for (auto& b : list)
        {
            if (&a == &b || ! a.permanent || b.permanent || a.desc.uniqueId != b.desc.uniqueId || a.desc.name != b.desc.name) continue;
            const bool newer = compareVersions (b.desc.version, a.desc.version) > 0;
            a.hidden = newer;
            b.hidden = ! newer;
            a.favourite = b.favourite = a.favourite || b.favourite;
        }
}

void PluginLibrary::setFavourite (const PluginRef& r, bool on)
{
    if (auto* e = const_cast<PluginEntry*> (find (r)))
    {
        e->favourite = on;
        save();
        listeners.call (&Listener::pluginsChanged);
    }
}

void PluginLibrary::setQuarantined (const PluginRef& r, bool on)
{
    if (auto* e = const_cast<PluginEntry*> (find (r)))
    {
        e->quarantined = on;
        save();
        listeners.call (&Listener::pluginsChanged);
    }
}

void PluginLibrary::setSandbox (const PluginRef& r, Sandbox s)
{
    if (auto* e = const_cast<PluginEntry*> (find (r)))
    {
        e->sandbox = s;
        save();
        listeners.call (&Listener::pluginsChanged);
    }
}

void PluginLibrary::setHiddenByUser (const PluginRef& r, bool on)
{
    if (auto* e = const_cast<PluginEntry*> (find (r)))
    {
        e->hiddenByUser = on;
        save();
        listeners.call (&Listener::pluginsChanged);
    }
}

void PluginLibrary::setTags (const PluginRef& r, const juce::StringArray& tags)
{
    if (auto* e = const_cast<PluginEntry*> (find (r)))
    {
        juce::StringArray clean;
        for (auto t : tags)
        {
            t = t.trim().replaceCharacters ("\r\n\t,", "    ").substring (0, 40).trim();
            if (t.isNotEmpty() && ! clean.contains (t, true)) clean.add (t);
        }
        e->tags = clean;
        save();
        listeners.call (&Listener::pluginsChanged);
    }
}

juce::StringArray PluginLibrary::allTags() const
{
    juce::StringArray out;
    for (auto& e : list)
        for (auto& t : e.tags) out.addIfNotAlreadyThere (t, true);
    out.sortNatural();
    return out;
}

std::shared_ptr<PluginDevice> PluginLibrary::open (const PluginRef& r, const Blob& state, juce::String& error)
{
    auto* e = const_cast<PluginEntry*> (find (r));
    if (e == nullptr)
    {
        error = r.name + " is not installed, or has not been scanned yet";
        return {};
    }
    if (e->quarantined)
    {
        error = r.name + " closed the program when it was last opened, so it is switched off. Allow it again in the Arsenal";
        return {};
    }
    if (runsApart (*e) && RemoteInstance::canRunApart())
    {
        // a process of its own, or the shared one: whatever happens in there stays out of Loopblade
        auto remote = RemoteInstance::open (scanner, e->desc, presetFolders (e->ref()), 48000, error, placeOf (*e) == Sandbox::shared);
        if (! remote) return {};
        auto device = std::make_shared<PluginDevice> (std::move (remote));
        if (state) device->setState (*state);
        if (device->remote()->isDead())
        {
            error = r.name + " " + device->remote()->whyDead() + " while opening. Loopblade is not affected";
            return {};
        }
        ++e->uses;
        e->lastUsed = juce::Time::currentTimeMillis();
        return device;
    }
    // known to end the program when it is closed, or when a second copy is opened
    const bool alone = PluginDevice::cannotClose (e->desc.name);
    if (alone && lone.contains (e->desc.name))
    {
        error = e->desc.name + " can only be opened once until Loopblade is restarted, so this copy was left out. Its settings are kept";
        return {};
    }
    marker.replaceWithText (e->desc.createIdentifierString());
    std::unique_ptr<juce::AudioPluginInstance> instance;
    std::shared_ptr<PluginDevice> device;
    const bool ok = guarded (
        [&]
        {
            instance = formats.createPluginInstance (e->desc, 48000, kMaxBlock, error);
            if (instance) device = std::make_shared<PluginDevice> (std::move (instance));
            if (device && state) device->setState (*state);
        });
    marker.deleteFile();
    if (! ok || ! device)
    {
        if (! ok) error = r.name + " crashed while opening";
        if (error.isEmpty()) error = r.name + " could not be opened";
        return {};
    }
    if (alone)
    {
        lone.insert (e->desc.name);
        device->keepOpen = true;
    }
    ++e->uses;
    e->lastUsed = juce::Time::currentTimeMillis();
    return device;
}

juce::StringArray PluginLibrary::presetFolders (const PluginRef& r) const
{
    juce::StringArray out;
    using F = juce::File;
    const F roots[] = { F::getSpecialLocation (F::userDocumentsDirectory).getChildFile ("VST3 Presets"),
                        F::getSpecialLocation (F::userApplicationDataDirectory).getChildFile ("VST3 Presets"),
                        F::getSpecialLocation (F::commonApplicationDataDirectory).getChildFile ("VST3 Presets"), folder.getChildFile ("Presets") };
    const auto vendor = F::createLegalFileName (r.vendor), name = F::createLegalFileName (r.name);
    for (auto& root : roots) out.add (root.getChildFile (vendor).getChildFile (name).getFullPathName());
    return out;
}

std::vector<juce::File> PluginLibrary::presetsFor (const PluginRef& r) const
{
    std::vector<juce::File> out;
    for (auto& folder_ : presetFolders (r))
        for (auto& f : juce::File (folder_).findChildFiles (juce::File::findFiles, true, "*.vstpreset"))
        {
            out.push_back (f);
            if (out.size() > 2000) return out;
        }
    return out;
}

// ================================================================ storage
bool PluginLibrary::validXml (const juce::File& f)
{
    juce::MemoryBlock b;
    return f.getSize() < 64 * 1024 * 1024 && f.loadFileAsData (b) && b.getSize() > 0 &&
           juce::CharPointer_UTF8::isValidString (static_cast<const char*> (b.getData()), (int) b.getSize()) && memchr (b.getData(), 0, b.getSize()) == nullptr;
}

void PluginLibrary::load()
{
    loaded = true;
    const auto f = folder.getChildFile ("plugins.xml");
    if (! validXml (f)) return;
    const auto xml = juce::parseXML (f);
    if (! xml || ! xml->hasTagName ("PLUGINS")) return;
    for (auto* e : xml->getChildIterator())
    {
        if (e->hasTagName ("SEEN"))
            seen[e->getStringAttribute ("file")] = e->getStringAttribute ("stamp").getLargeIntValue();
        else if (e->hasTagName ("FAILED"))
            failed.push_back ({ e->getStringAttribute ("file"), e->getStringAttribute ("reason") });
        else if (e->hasTagName ("ENTRY") && e->getFirstChildElement() != nullptr)
        {
            PluginEntry p;
            if (! p.desc.loadFromXml (*e->getFirstChildElement())) continue;
            p.favourite = e->getBoolAttribute ("favourite");
            p.quarantined = e->getBoolAttribute ("quarantined");
            // older files said only whether it ran inside
            p.sandbox = (Sandbox) juce::jlimit (0, 3, e->getIntAttribute ("sandbox", e->getBoolAttribute ("inside") ? (int) Sandbox::inside : (int) Sandbox::usual));
            p.hiddenByUser = e->getBoolAttribute ("hiddenByUser");
            for (auto& t : juce::StringArray::fromLines (e->getStringAttribute ("tags")))
                if (t.trim().isNotEmpty() && p.tags.size() < 200) p.tags.add (t.trim().substring (0, 40));
            p.uses = e->getIntAttribute ("uses");
            p.lastUsed = e->getStringAttribute ("lastUsed").getLargeIntValue();
            p.firstSeen = e->getStringAttribute ("firstSeen").getLargeIntValue();
            list.push_back (std::move (p));
        }
    }
}

void PluginLibrary::save()
{
    juce::XmlElement xml ("PLUGINS");
    for (auto& [file, when] : seen)
    {
        auto* e = xml.createNewChildElement ("SEEN");
        e->setAttribute ("file", file);
        e->setAttribute ("stamp", juce::String (when));
    }
    for (auto& f : failed)
    {
        auto* e = xml.createNewChildElement ("FAILED");
        e->setAttribute ("file", f.file);
        e->setAttribute ("reason", f.reason);
    }
    for (auto& p : list)
    {
        auto* e = xml.createNewChildElement ("ENTRY");
        e->setAttribute ("favourite", p.favourite);
        e->setAttribute ("quarantined", p.quarantined);
        e->setAttribute ("sandbox", (int) p.sandbox);
        e->setAttribute ("inside", p.sandbox == Sandbox::inside);      // for an older Loopblade reading this file
        if (p.hiddenByUser) e->setAttribute ("hiddenByUser", true);
        if (! p.tags.isEmpty()) e->setAttribute ("tags", p.tags.joinIntoString ("\n"));
        e->setAttribute ("uses", p.uses);
        e->setAttribute ("lastUsed", juce::String (p.lastUsed));
        e->setAttribute ("firstSeen", juce::String (p.firstSeen));
        e->addChildElement (p.desc.createXml().release());
    }
    xml.writeTo (folder.getChildFile ("plugins.xml"));
}

// ================================================================ scanning
juce::int64 PluginLibrary::stamp (const juce::File& f)
{
    // a bundle's folder date does not change when the binary inside is replaced
    if (f.isDirectory())
    {
        juce::int64 newest = f.getLastModificationTime().toMilliseconds();
        auto inside = f.getChildFile ("Contents").findChildFiles (juce::File::findFiles, true, "*.vst3");
        // a Mac's bundle keeps its binary in Contents/MacOS, under the plug-in's bare name
        if (inside.isEmpty()) inside = f.getChildFile ("Contents").getChildFile ("MacOS").findChildFiles (juce::File::findFiles, false);
        for (auto& inner : inside) newest = std::max (newest, inner.getLastModificationTime().toMilliseconds() ^ inner.getSize());
        return newest;
    }
    return f.getLastModificationTime().toMilliseconds() ^ f.getSize();
}

juce::Array<juce::File> PluginLibrary::listPlugins (const juce::StringArray& folders)
{
    juce::Array<juce::File> out;
    std::function<void (const juce::File&, int)> walk = [&] (const juce::File& dir, int depth)
    {
        for (auto& f : dir.findChildFiles (juce::File::findFilesAndDirectories, false))
            if (f.hasFileExtension ("vst3") || (f.hasFileExtension ("clap") && f.existsAsFile()))
                out.addIfNotAlreadyThere (f);
            else if (f.isDirectory() && depth < 6 && ! f.isSymbolicLink())
                walk (f, depth + 1);
    };
    for (auto& f : folders)
        if (juce::File::isAbsolutePath (f)) walk (juce::File (f), 0);
    return out;
}

PluginLibrary::ScanResult PluginLibrary::scanFile (const juce::File& f)
{
    ScanResult r;
    r.file = f.getFullPathName();
    r.modified = stamp (f);
    scanWith ("--scan", r);
    if (r.found.empty() && r.reason.contains ("crashed") && ! threadShouldExit())
    {
        scanWith ("--scan-lite", r);
        if (! r.found.empty()) r.reason.clear();
    }
    return r;
}

void PluginLibrary::scanWith (const char* how, ScanResult& r)
{
    const auto out = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("loopblade-scan", ".xml");
    juce::ChildProcess child;
    if (! child.start ({ scanner.getFullPathName(), how, r.file, out.getFullPathName() }, 0))
    {
        r.reason = "The scanner could not be started";
        return;
    }
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) kScanTimeoutMs;
    while (child.isRunning() && ! threadShouldExit() && juce::Time::getMillisecondCounter() < until) wait (20);
    if (child.isRunning())
    {
        child.kill();
        r.reason = "It did not answer within a minute";
        out.deleteFile();
        return;
    }
    const auto code = child.getExitCode();
    if (validXml (out))
        if (const auto xml = juce::parseXML (out))
            for (auto* e : xml->getChildIterator())
            {
                juce::PluginDescription d;
                if (d.loadFromXml (*e)) r.found.push_back (d);
            }
    out.deleteFile();
    if (r.found.empty()) r.reason = code != 0 ? "It crashed while being checked" : "It contains no plug-in that can be used";
}
void PluginLibrary::run()
{
    while (! threadShouldExit())
    {
        juce::StringArray where;
        std::map<juce::String, juce::int64> have;
        {
            const juce::ScopedLock sl (lock);
            where = folders;
            where.addIfNotAlreadyThere (toolsFolder().getFullPathName());      // the plug-ins that are part of the program
            have = known;
        }
        const bool all = rescanAll.exchange (false);
        const auto files = listPlugins (where);
        juce::Array<juce::File> todo;
        for (auto& f : files)
            if (auto it = have.find (f.getFullPathName()); all || it == have.end() || it->second != stamp (f)) todo.add (f);
        juce::StringArray gone;
        for (auto& [file, when] : have)
            if (! juce::File (file).exists()) gone.add (file);
        if (! gone.isEmpty())
        {
            const juce::ScopedLock sl (lock);
            goneFiles.addArray (gone);
            for (auto& g : gone) known.erase (g);
            triggerAsyncUpdate();
        }
        if (! todo.isEmpty())
        {
            scanning = true;
            scanProgress = 0;
            triggerAsyncUpdate();
            for (int i = 0; i < todo.size() && ! threadShouldExit(); ++i)
            {
                // an installer may still be writing it
                for (int tries = 0; tries < 10 && ! threadShouldExit(); ++tries)
                {
                    const auto before = stamp (todo[i]);
                    if (juce::Time::currentTimeMillis() - todo[i].getLastModificationTime().toMilliseconds() > 2000) break;
                    wait (500);
                    if (stamp (todo[i]) == before) break;
                }
                {
                    const juce::ScopedLock sl (lock);
                    current = todo[i].getFileNameWithoutExtension();
                }
                auto r = scanFile (todo[i]);
                if (threadShouldExit()) return;
                {
                    const juce::ScopedLock sl (lock);
                    known[r.file] = r.modified;
                    results.push_back (std::move (r));
                }
                scanProgress = (float) (i + 1) / (float) todo.size();
                triggerAsyncUpdate();
            }
            scanning = false;
            triggerAsyncUpdate();
        }
        wait (kWatchMs);
    }
}

void PluginLibrary::handleAsyncUpdate()
{
    std::vector<ScanResult> got;
    juce::StringArray gone;
    {
        const juce::ScopedLock sl (lock);
        got.swap (results);
        gone.swapWith (goneFiles);
    }
    juce::StringArray arrived;
    if (list.empty() && seen.empty()) firstScan = true;      // meeting everything at once is not news
    const bool firstRun = firstScan;
    for (auto& g : gone)
    {
        std::erase_if (list, [&] (auto& e) { return e.desc.fileOrIdentifier == g; });
        std::erase_if (failed, [&] (auto& f) { return f.file == g; });
        seen.erase (g);
    }
    for (auto& r : got)
    {
        std::vector<PluginEntry> old;
        for (auto& e : list)
            if (e.desc.fileOrIdentifier == r.file) old.push_back (e);
        std::erase_if (list, [&] (auto& e) { return e.desc.fileOrIdentifier == r.file; });
        std::erase_if (failed, [&] (auto& f) { return f.file == r.file; });
        for (auto& d : r.found)
        {
            PluginEntry e;
            e.desc = d;
            e.firstSeen = juce::Time::currentTimeMillis();
            bool known_ = false;
            for (auto& o : old)
                if (o.desc.uniqueId == d.uniqueId)
                {
                    e.favourite = o.favourite;
                    e.sandbox = o.sandbox;
                    e.hiddenByUser = o.hiddenByUser;
                    e.tags = o.tags;
                    e.uses = o.uses;
                    e.lastUsed = o.lastUsed;
                    e.firstSeen = o.firstSeen;
                    known_ = true;      // an update clears any quarantine
                }
            if (! known_ && ! firstRun) arrived.add (d.name);
            list.push_back (std::move (e));
        }
        if (r.reason.isNotEmpty()) failed.push_back ({ r.file, r.reason });
        seen[r.file] = r.modified;
    }
    if (firstScan && ! scanning && ! got.empty()) firstScan = false;
    unsaved = unsaved || ! got.empty() || ! gone.isEmpty();
    arrivedSoFar.addArray (arrived);
    // while a long scan runs, the list is written and the pages told at most twice a second, so a thousand plug-ins never
    // hold up the window; once more when it ends
    const auto now = juce::Time::getMillisecondCounter();
    if (scanning && now - lastTold < 500)
    {
        if (! got.empty() || ! gone.isEmpty()) toldAll = false;
        return;
    }
    lastTold = now;
    if (unsaved) save();
    unsaved = false;
    sortOutCopies();
    listeners.call (&Listener::pluginsChanged);
    if (! arrivedSoFar.isEmpty()) listeners.call (&Listener::pluginsArrived, arrivedSoFar);
    arrivedSoFar.clear();
    toldAll = true;
}

bool PluginLibrary::runScanIfAsked (const juce::StringArray& args, int& exitCode)
{
    const bool lite = args.contains ("--scan-lite");
    const int at = args.indexOf (lite ? "--scan-lite" : "--scan");
    if (at < 0 || at + 2 >= args.size()) return false;
    const auto file = args[at + 1].unquoted(), out = args[at + 2].unquoted();
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    exitCode = 0;
    const auto work = [&]
    {
        if (file.endsWithIgnoreCase (".clap"))
        {
            ClapFormat().findAllTypesForFile (found, file);
            return;
        }
        if (! lite || ! canOpenVst3Factory()) return format.findAllTypesForFile (found, file);
        for (auto& d : readFactory (juce::File (file))) found.add (new juce::PluginDescription (d));
    };
    if (! guarded (work))
    {
        exitCode = 3;
        return true;
    }
    juce::XmlElement xml ("FOUND");
    for (auto* d : found) xml.addChildElement (d->createXml().release());
    xml.writeTo (juce::File (out));
    if (lite) os::endNow (0);      // nothing that was loaded needs to be unloaded
    return true;
}
}
