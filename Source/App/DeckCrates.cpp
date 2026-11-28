// The rest of CD Blade's booth: set lists, drives, other libraries, and what is known about songs that are not on a deck.
#include "App/DeckBooth.h"
#include "App/Studio.h"
#include "Core/Os.h"

namespace lb
{
namespace
{
bool noCues (const double* c)
{
    return std::all_of (c, c + kHotCues, [] (double x) { return x < 0; });
}
}

// ================================================================ keys, tempos, cues
SongFacts DeckBooth::facts (const juce::String& path) const
{
    return factsFor (path, path.toLowerCase());
}

SongFacts DeckBooth::factsFor (const juce::String& path, const juce::String& key) const
{
    SongFacts s;
    if (const auto it = store.find (key); it != store.end()) s = it->second;
    s.path = path;
    if (const auto it = inLibrary.find (key); it != inLibrary.end())
        if (const auto l = it->second.first.lock())
        {
            const auto& d = l->songs[(size_t) it->second.second];
            s.title = d.title;
            s.artist = d.artist;
            if (s.bpm <= 0 && d.bpm > 0)
            {
                s.bpm = d.bpm;
                s.first = d.first;
                s.sure = d.steady;
            }
            if (s.key < 0)
            {
                s.key = d.key;
                s.minor = d.minor;
            }
            if (s.energy == 0) s.energy = d.energy;
            if (s.seconds <= 0) s.seconds = d.seconds;
            if (noCues (s.cues)) std::copy (std::begin (d.cues), std::end (d.cues), std::begin (s.cues));
        }
    return s;
}

void DeckBooth::put (const SongFacts& f)
{
    store[f.path.toLowerCase()] = f;
    if (auto* x = find (f.path)) *x = f;
    for (auto& h : here)
        if (h.path.equalsIgnoreCase (f.path)) h = f;
    dirty = true;
    ++version;
}

void DeckBooth::analyse (const std::vector<juce::String>& paths, bool again)
{
    std::vector<Job> more;
    for (auto& p : paths)
    {
        Job j;
        j.path = p;
        j.facts = facts (p);
        j.rate = 44100;
        if (! again && j.facts.known) continue;
        if (! os::exists (p)) continue;
        if (again)
        {
            j.facts.known = false;
            j.facts.key = -1;
            j.facts.energy = 0;
            if (! j.facts.sure) j.facts.bpm = 0;
        }
        more.push_back (j);
    }
    const std::lock_guard l (lock);
    jobs.insert (jobs.end(), more.begin(), more.end());
}

void DeckBooth::setKey (const juce::String& path, int key, bool minor)
{
    auto f = facts (path);
    f.key = key;
    f.minor = minor;
    f.keySure = 1;
    f.key2 = -1;
    put (f);
}

void DeckBooth::scaleTempo (const juce::String& path, double by)
{
    auto f = facts (path);
    if (f.bpm <= 0 || f.bpm * by < 40 || f.bpm * by > 260) return;
    f.bpm *= by;
    f.sure = true;
    for (int d = 0; d < kDecks; ++d)
        if (here[d].path.equalsIgnoreCase (path))
            if (auto* t = decks.track (d)) t->bpm = f.bpm;
    put (f);
}

int DeckBooth::cuePoints (const std::vector<juce::String>& paths)
{
    int n = 0;
    for (auto& p : paths)
    {
        auto f = facts (p);
        if (f.parts.empty() || ! noCues (f.cues)) continue;
        for (int i = 0; i < std::min (kHotCues, (int) f.parts.size()); ++i) f.cues[i] = f.parts[(size_t) i];
        for (int d = 0; d < kDecks; ++d)
            if (here[d].path.equalsIgnoreCase (p))
                if (auto* t = decks.track (d))
                    for (int i = 0; i < kHotCues; ++i) t->cues[i] = f.cues[i];
        put (f);
        ++n;
    }
    return n;
}

// ================================================================ set lists
void DeckBooth::readSets()
{
    const auto v = juce::JSON::parse (studio.dataFolder.getChildFile ("sets.json"));
    if (auto* a = v.getArray())
        for (auto& x : *a)
        {
            SetList s;
            s.name = x["name"].toString().substring (0, 200);
            s.beats = juce::jlimit (8, 128, x.hasProperty ("beats") ? (int) x["beats"] : 64);
            if (auto* p = x["songs"].getArray())
                for (auto& y : *p)
                    if (juce::File::isAbsolutePath (y.toString()) && s.paths.size() < 5000) s.paths.push_back (y.toString());
            if (s.name.isNotEmpty()) sets.push_back (s);
        }
}

void DeckBooth::setsChanged()
{
    juce::Array<juce::var> a;
    for (auto& s : sets)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", s.name);
        o->setProperty ("beats", s.beats);
        juce::Array<juce::var> p;
        for (auto& x : s.paths) p.add (x);
        o->setProperty ("songs", p);
        a.add (o);
    }
    const auto f = studio.dataFolder.getChildFile ("sets.json");
    f.getParentDirectory().createDirectory();
    if (! f.replaceWithText (juce::JSON::toString (juce::var (a)))) studio.toast ("The set lists could not be saved", true);
    ++version;
}

juce::String DeckBooth::freeSetName (const juce::String& base) const
{
    auto n = base;
    for (int k = 2; std::any_of (sets.begin(), sets.end(), [&] (auto& s) { return s.name.equalsIgnoreCase (n); }); ++k) n = base + " " + juce::String (k);
    return n;
}

std::vector<juce::String> DeckBooth::bestOrder (std::vector<juce::String> p) const
{
    // from each song to the one that mixes best with it
    std::vector<SongFacts> f;
    for (auto& x : p) f.push_back (facts (x));
    for (size_t i = 0; i + 2 < f.size(); ++i)
    {
        size_t best = i + 1;
        int top = -1;
        for (size_t k = i + 1; k < f.size(); ++k)
            if (const int m = mixMatch (f[i].mix(), f[k].mix()); m > top)
            {
                top = m;
                best = k;
            }
        std::swap (f[i + 1], f[best]);
    }
    p.clear();
    for (auto& x : f) p.push_back (x.path);
    return p;
}

std::vector<MixSong> DeckBooth::mixSongs (const std::vector<juce::String>& paths) const
{
    std::vector<MixSong> found;
    for (auto& p : paths)
    {
        const auto f = facts (p);
        MixSong s;
        s.path = p;
        s.bpm = f.sure || f.known ? f.bpm : 0;      // a tempo without its beats is no use
        s.first = f.first;
        found.push_back (s);
    }
    return found;
}

void DeckBooth::playSet (const std::vector<juce::String>& paths, int beats)
{
    stopSet();
    std::vector<juce::String> there;
    for (auto& p : paths)
        if (juce::File (p).existsAsFile()) there.push_back (p);
    if (there.empty())
    {
        studio.toast ("None of these songs can be found", true);
        return;
    }
    autoPaths = there;
    autoMix = std::make_unique<AutoMix> (decks, mixSongs (there), beats);
    autoMix->load = [this] (int d, int i) { load (d, juce::File (autoPaths[(size_t) i])); };
    autoMix->ready = [this] (int d, int i, MixSong& s)
    {
        const auto* t = decks.track (d);
        if (isLoading (d) || t == nullptr || ! here[d].path.equalsIgnoreCase (autoPaths[(size_t) i])) return false;
        s.bpm = t->bpm;
        s.first = t->first;
        s.seconds = t->seconds();
        return true;
    };
    autoMix->failed = [this] (int d, int) { return loadFailed[d]; };
    autoAt = juce::Time::getMillisecondCounter();
    ++version;
}

void DeckBooth::stopSet()
{
    if (! autoMix) return;
    autoMix->stop();
    autoMix = nullptr;
    ++version;
}

juce::String DeckBooth::setText() const
{
    if (! autoMix) return {};
    return (autoMix->mixing() ? "Mixing into " + juce::String (autoMix->following() + 1) : "Playing " + juce::String (autoMix->song() + 1)) + " of " +
           juce::String (autoMix->songs());
}

void DeckBooth::makeMix (const juce::String& name, const std::vector<juce::String>& paths, int beats)
{
    auto songs = mixSongs (paths);
    std::erase_if (songs, [] (auto& s) { return ! juce::File (s.path).existsAsFile(); });
    if (songs.empty())
    {
        studio.toast ("None of these songs can be found", true);
        return;
    }
    mixFolder().createDirectory();
    auto f = mixFolder().getNonexistentChildFile (juce::File::createLegalFileName (name), ".wav");
    doInBackground ("Making the mix",
                    [this, songs, beats, f]
                    {
                        const auto r = renderMix (songs, beats, f, busyAt, busyStop);
                        juce::String tracks;
                        for (auto& [at, path] : r.starts)
                            tracks << juce::String ((int) at / 60) << ":" << juce::String ((int) at % 60).paddedLeft ('0', 2) << "  "
                                   << juce::File (path).getFileNameWithoutExtension() << "\n";
                        if (r.problem.isEmpty()) f.withFileExtension ("txt").replaceWithText (tracks);
                        return std::function<void()> (
                            [this, r, f]
                            {
                                if (r.problem.isEmpty())
                                {
                                    lastMix = f;
                                    rescan();
                                }
                                studio.toast (r.problem.isEmpty() ? "The mix is ready: " + f.getFileName() +
                                                                        (r.skipped > 0 ? ". " + juce::String (r.skipped) + " songs could not be read" : juce::String())
                                                                  : r.problem,
                                              r.problem.isNotEmpty());
                            });
                    });
}

// ================================================================ drives
juce::Array<juce::File> DeckBooth::drives()
{
    return os::removableDrives();
}

void DeckBooth::lookAtDrives (bool again)
{
    if (reading) return;
    const auto all = drives();
    juce::String names;
    for (auto& d : all) names << d.getFullPathName() << ";";
    if (names == driveNames && ! again) return;
    driveNames = names;
    readLibraries (all);
}

void DeckBooth::readLibraries (const juce::Array<juce::File>& roots)
{
    if (reading.exchange (true)) return;
    if (driveReader.joinable()) driveReader.join();
    driveReader = std::thread (
        [this, roots]
        {
            std::vector<std::shared_ptr<DjLibrary>> got;
            for (auto& d : roots)
                if (! quit && d.isDirectory()) got.push_back (std::make_shared<DjLibrary> (readDrive (d)));
            readLibs = std::move (got);
            readDone = true;
        });
}

void DeckBooth::indexLibraries()
{
    inLibrary.clear();
    auto all = libs;
    if (box) all.insert (all.begin(), box);
    for (auto& l : all)
        for (size_t i = 0; i < l->songs.size(); ++i) inLibrary[l->songs[i].path.toLowerCase()] = { l, (int) i };
}

void DeckBooth::doInBackground (const juce::String& words, std::function<std::function<void()>()> work)
{
    if (busy.exchange (true))
    {
        studio.toast ("Something else is still being done: " + busyText);
        return;
    }
    busyText = words;
    busyStop = false;
    busyAt = 0;
    if (carrier.joinable()) carrier.join();
    carrier = std::thread (
        [this, work = std::move (work)]
        {
            afterwards = work();
            carried = true;
        });
    ++version;
}

// Message thread: whatever the threads have finished.
void DeckBooth::crates()
{
    if (readDone.exchange (false))
    {
        if (driveReader.joinable()) driveReader.join();
        libs = readLibs;
        reading = false;
        indexLibraries();
        ++version;
    }
    if (carried.exchange (false))
    {
        if (carrier.joinable()) carrier.join();
        auto f = std::exchange (afterwards, nullptr);
        busy = false;
        ++version;
        if (f) f();
    }
    if (! autoMix) return;
    const auto now = juce::Time::getMillisecondCounter();
    const double dt = juce::jlimit (0.0, 0.5, (now - autoAt) / 1000.0);
    autoAt = now;
    if (! autoMix->step (dt))
    {
        autoMix = nullptr;
        ++version;
    }
}

void DeckBooth::endCrates()
{
    busyStop = true;
    if (driveReader.joinable()) driveReader.join();
    if (carrier.joinable()) carrier.join();
}

OutList DeckBooth::outList (const juce::String& name, const std::vector<juce::String>& paths) const
{
    OutList o;
    o.name = name;
    for (auto& p : paths)
    {
        const auto f = facts (p);
        DjSong s;
        s.path = p;
        s.title = f.title.isNotEmpty() ? f.title : f.name();
        s.artist = f.artist;
        s.bpm = f.bpm;
        s.first = f.first;
        s.steady = f.sure || f.known;
        s.key = f.key;
        s.minor = f.minor;
        s.energy = f.energy;
        s.seconds = f.seconds;
        std::copy (std::begin (f.cues), std::end (f.cues), std::begin (s.cues));
        o.songs.push_back (s);
    }
    return o;
}

void DeckBooth::exportTo (const juce::File& root, std::vector<OutList> lists)
{
    doInBackground ("Copying to " + root.getFullPathName(),
                    [this, root, lists = std::move (lists)]
                    {
                        const auto r = writeDrive (root, lists, busyAt, busyStop);
                        return std::function<void()> (
                            [this, r]
                            {
                                studio.toast (r.problem.isNotEmpty() ? r.problem
                                                                     : juce::String (r.lists) + (r.lists == 1 ? " playlist, " : " playlists, ") + juce::String (r.copied) +
                                                                           " songs copied, " + juce::String (r.already) + " already there" +
                                                                           (r.missing > 0 ? ", " + juce::String (r.missing) + " not found" : juce::String()),
                                              r.problem.isNotEmpty());
                                if (watchDrives) lookAtDrives (true);
                            });
                    });
}

void DeckBooth::importList (std::shared_ptr<DjLibrary> lib, int which, bool copy)
{
    if (lib == nullptr || which < -1 || which >= (int) lib->lists.size()) return;
    const auto name = which < 0 ? lib->name : lib->lists[(size_t) which].name.fromLastOccurrenceOf ("/", false, false);
    std::vector<DjSong> songs;
    if (which < 0)
        songs = lib->songs;
    else
        for (int i : lib->lists[(size_t) which].songs) songs.push_back (lib->songs[(size_t) i]);
    if (! copy)
    {
        SetList s;
        s.name = freeSetName (name);
        for (auto& x : songs) s.paths.push_back (x.path);
        sets.push_back (s);
        setsChanged();
        studio.toast (s.name + " is now a set list");
        return;
    }
    // the same file may be here already
    std::map<juce::String, std::vector<juce::String>> byName;
    for (auto& s : list) byName[juce::File (s.path).getFileName().toLowerCase()].push_back (s.path);
    const auto folder = musicFolder.getChildFile (juce::File::createLegalFileName (lib->name.removeCharacters (":\\/")));
    doInBackground ("Copying from " + lib->name,
                    [this, songs, byName, folder, name]
                    {
                        std::vector<juce::String> paths;
                        int copied = 0, missing = 0;
                        juce::String problem;
                        if (! folder.createDirectory().wasOk()) problem = "The folder for the songs could not be made";
                        juce::int64 need = 0;
                        for (auto& s : songs) need += std::max<juce::int64> (0, s.size);
                        if (need > folder.getBytesFreeOnVolume()) problem = "Not enough room on this computer";
                        for (size_t i = 0; i < songs.size() && problem.isEmpty() && ! busyStop; ++i)
                        {
                            busyAt = (float) i / (float) songs.size();
                            const juce::File from (songs[i].path);
                            if (! from.existsAsFile())
                            {
                                ++missing;
                                continue;
                            }
                            juce::String found;
                            if (const auto it = byName.find (from.getFileName().toLowerCase()); it != byName.end())
                                for (auto& p : it->second)
                                    if (juce::File (p).getSize() == from.getSize()) found = p;
                            if (found.isEmpty())
                            {
                                auto to = folder.getChildFile (from.getFileName());
                                if (to.existsAsFile() && to.getSize() != from.getSize()) to = to.getNonexistentSibling();
                                if (! to.existsAsFile())
                                {
                                    const auto part = to.getSiblingFile (to.getFileName() + ".part");
                                    if (! from.copyFileTo (part) || ! part.moveFileTo (to))
                                    {
                                        part.deleteFile();
                                        problem = "Could not copy " + from.getFileName();
                                        break;
                                    }
                                    ++copied;
                                }
                                found = to.getFullPathName();
                            }
                            paths.push_back (found);
                        }
                        if (busyStop && problem.isEmpty()) problem = "Stopped. What was copied so far is kept";
                        return std::function<void()> (
                            [this, paths, copied, missing, problem, name]
                            {
                                if (! paths.empty())
                                {
                                    SetList s;
                                    s.name = freeSetName (name);
                                    s.paths = paths;
                                    sets.push_back (s);
                                    setsChanged();
                                }
                                studio.toast (problem.isNotEmpty() ? problem
                                                                   : name + ": " + juce::String (paths.size()) + " songs, " + juce::String (copied) + " copied" +
                                                                         (missing > 0 ? ", " + juce::String (missing) + " not found" : juce::String()),
                                              problem.isNotEmpty());
                                if (copied == 0) return;
                                auto a = folders();
                                if (std::none_of (a.begin(), a.end(), [this] (auto& f) { return musicFolder.isAChildOf (juce::File (f)) || musicFolder == juce::File (f); }))
                                    addFolder (musicFolder);
                                else
                                    rescan();
                            });
                    });
}
}
