#include "App/DeckBooth.h"
#include "App/Studio.h"
#include "Core/Rekordbox.h"
#include "Engine/KeyEar.h"
#include "Core/Os.h"

namespace lb
{
namespace
{
juce::var toVar (const SongFacts& s)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("path", s.path);
    o->setProperty ("bpm", s.bpm);
    o->setProperty ("first", s.first);
    o->setProperty ("seconds", s.seconds);
    o->setProperty ("key", s.key);
    o->setProperty ("minor", s.minor);
    o->setProperty ("energy", s.energy);
    o->setProperty ("star", s.star);
    o->setProperty ("off", s.off);
    o->setProperty ("known", s.known);
    o->setProperty ("sure", s.sure);
    o->setProperty ("ear", 2);
    o->setProperty ("keySure", s.keySure);
    o->setProperty ("key2", s.key2);
    o->setProperty ("minor2", s.minor2);
    juce::Array<juce::var> parts, cues;
    for (double p : s.parts) parts.add (p);
    for (double c : s.cues) cues.add (c);
    o->setProperty ("parts", parts);
    o->setProperty ("cues", cues);
    return o;
}
double number (const juce::var& v, double lo, double hi, double other)
{
    const double d = v;
    return std::isfinite (d) && d >= lo && d <= hi ? d : other;
}
SongFacts fromVar (const juce::var& v)
{
    SongFacts s;
    s.path = v["path"].toString();
    s.bpm = number (v["bpm"], 20, 400, 0);
    s.first = number (v["first"], 0, 60, 0);
    s.seconds = number (v["seconds"], 0, 1e6, 0);
    s.key = (int) number (v["key"], 0, 11, -1);
    if (! v.hasProperty ("key")) s.key = -1;
    s.minor = v["minor"];
    s.energy = (int) number (v["energy"], 1, 10, 0);
    s.star = v["star"];
    s.off = v["off"];
    s.known = v["known"];
    s.sure = v["sure"];
    s.keySure = (float) number (v["keySure"], 0, 1, 0);
    s.key2 = v.hasProperty ("key2") ? (int) number (v["key2"], 0, 11, -1) : -1;
    s.minor2 = v["minor2"];
    if (s.known && ! s.sure && (int) v["ear"] < 2)      // heard by an ear that was often wrong
    {
        s.known = false;
        s.key = -1;
    }
    if (s.bpm <= 0) s.known = s.sure = false;      // worth another listen: an earlier version gave up too soon
    if (auto* a = v["parts"].getArray())
        for (int i = 0; i < std::min (32, a->size()); ++i) s.parts.push_back (number ((*a)[i], 0, 1e6, 0));
    if (auto* a = v["cues"].getArray())
        for (int i = 0; i < std::min (kHotCues, a->size()); ++i) s.cues[i] = number ((*a)[i], 0, 1e6, -1);
    return s;
}
// only on this computer: reading one that is in the cloud would fetch it
bool inCloud (const juce::File& f)
{
    return os::inCloud (f.getFullPathName());
}
}

DeckBooth::DeckBooth (Studio& s) : studio (s)
{
    formats.registerBasicFormats();
    readStore();
    readSets();
    musicFolder = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Loopblade").getChildFile ("From drives");
    midi.teach (studio.settings.getValue ("cdTaught"));
    taught = studio.settings.getValue ("cdPort");
    midi.onLoad = [this] (int d) { loadAsked = d + 1; };
    midi.onBrowse = [this] (int by) { browseBy += by; };
    midi.onTaught = [this] { taughtSomething = true; };
    midi.sendOut = [this] (const juce::MidiMessage& m)
    {
        if (out) out->sendMessageNow (m);
    };
    worker = std::thread ([this] { run(); });
}

DeckBooth::~DeckBooth()
{
    record (false);
    quit = true;
    if (worker.joinable()) worker.join();
    if (scanner.joinable()) scanner.join();
    if (importer.joinable()) importer.join();
    endCrates();
    for (int d = 0; d < kDecks; ++d) keepCues (d);
    // the last one is waited for
    if (saver.joinable()) saver.join();
    save();
    if (saver.joinable()) saver.join();
}

// ================================================================ songs
void DeckBooth::readStore()
{
    const auto v = juce::JSON::parse (studio.dataFolder.getChildFile ("cdblade.json"));
    if (auto* a = v.getArray())
        for (auto& x : *a)
        {
            auto s = fromVar (x);
            if (juce::File::isAbsolutePath (s.path)) store[s.path.toLowerCase()] = s;
        }
}

// In the background: a long list takes a moment to write, and the window must not wait for it.
void DeckBooth::save()
{
    if (! dirty || savingNow) return;
    if (saver.joinable()) saver.join();
    dirty = false;
    savingNow = true;
    std::vector<SongFacts> all;
    all.reserve (store.size());
    for (auto& [k, s] : store) all.push_back (s);
    saver = std::thread (
        [this, all = std::move (all), f = studio.dataFolder.getChildFile ("cdblade.json")]
        {
            juce::Array<juce::var> a;
            for (auto& s : all) a.add (toVar (s));
            f.getParentDirectory().createDirectory();
            f.replaceWithText (juce::JSON::toString (juce::var (a), true));
            savingNow = false;
        });
}
SongFacts* DeckBooth::find (const juce::String& path)
{
    const auto it = index.find (path.toLowerCase());
    return it != index.end() ? &list[it->second] : nullptr;
}

juce::StringArray DeckBooth::folders() const
{
    auto a = juce::StringArray::fromLines (studio.settings.getValue ("cdFolders", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getFullPathName()));
    a.removeEmptyStrings();
    return a;
}
void DeckBooth::addFolder (const juce::File& f)
{
    auto a = folders();
    a.addIfNotAlreadyThere (f.getFullPathName(), true);
    studio.settings.setValue ("cdFolders", a.joinIntoString ("\n"));
    rescan();
}
void DeckBooth::removeFolder (const juce::String& f)
{
    auto a = folders();
    a.removeString (f, true);
    studio.settings.setValue ("cdFolders", a.joinIntoString ("\n"));
    rescan();
}

void DeckBooth::rescan()
{
    if (scanning) return;
    if (scanner.joinable()) scanner.join();
    scanning = true;
    scanReady = false;
    scanner = std::thread (
        [this, all = folders(), mixes = mixFolder()]
        {
            std::vector<juce::String> found;
            auto places = all;
            places.addIfNotAlreadyThere (mixes.getFullPathName(), true);
            std::set<juce::String> seen;
            for (auto& p : places)
                for (const auto& e : juce::RangedDirectoryIterator (juce::File (p), true, "*.wav;*.mp3;*.flac;*.aif;*.aiff;*.m4a;*.ogg", juce::File::findFiles))
                {
                    if (quit || found.size() > 40000) break;
                    // songs, not samples
                    if (e.getFileSize() < 700000) continue;
                    if (seen.insert (e.getFile().getFullPathName().toLowerCase()).second) found.push_back (e.getFile().getFullPathName());
                }
            scanned = std::move (found);
            scanReady = true;
            scanning = false;
        });
}

void DeckBooth::setStar (const juce::String& path, bool on)
{
    auto& s = store[path.toLowerCase()];
    s.path = path;
    s.star = on;
    if (auto* x = find (path)) x->star = on;
    for (auto& h : here)
        if (h.path.equalsIgnoreCase (path)) h.star = on;
    dirty = true;
    ++version;
}
void DeckBooth::setOff (const juce::String& path, bool on)
{
    auto& s = store[path.toLowerCase()];
    s.path = path;
    s.off = on;
    if (auto* x = find (path)) x->off = on;
    dirty = true;
    ++version;
}

int DeckBooth::freeDeck() const
{
    if (decks.track (0) == nullptr && ! isLoading (0)) return 0;
    if (decks.track (1) == nullptr && ! isLoading (1)) return 1;
    return decks.view[0].playing ? 1 : 0;
}

void DeckBooth::load (int d, const juce::File& f)
{
    if (! f.existsAsFile())
    {
        loadFailed[d] = true;
        studio.toast (f.getFileName() + " is not there any more", true);
        return;
    }
    keepCues (d);
    loading[d] = f.getFullPathName();
    Job j;
    j.deck = d;
    j.path = f.getFullPathName();
    j.rate = decks.getRate();
    j.facts = facts (j.path);
    if (auto it = inLibrary.find (j.path.toLowerCase()); it != inLibrary.end())
        if (auto l = it->second.first.lock(); l != nullptr && l->root.isDirectory())
        {
            j.root = l->root;
            j.song = l->songs[(size_t) it->second.second];
        }
    loadFailed[d] = false;
    const std::lock_guard l (lock);
    std::erase_if (jobs, [d] (auto& x) { return x.deck == d; });
    jobs.push_front (j);
}

void DeckBooth::eject (int d)
{
    keepCues (d);
    loading[d] = {};
    here[d] = {};
    decks.load (d, nullptr);
    ++version;
}

void DeckBooth::importRekordbox (const juce::File& chosen)
{
    if (importing.exchange (true)) return;
    if (importer.joinable()) importer.join();
    importTold = chosen != juce::File();
    importer = std::thread (
        [this, chosen]
        {
            auto f = chosen;
            if (f == juce::File())
            {
                const auto docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
                f = newestRekordbox ({ docs, docs.getChildFile ("rekordbox") });
            }
            imported.clear();
            newBox = f.existsAsFile() ? std::make_shared<DjLibrary> (readCollection (f)) : nullptr;
            if (newBox != nullptr)
                for (auto& r : newBox->songs)
                {
                    SongFacts s;
                    s.path = r.path;
                    s.bpm = r.bpm;
                    s.first = r.first;
                    s.sure = r.steady && r.bpm > 0;
                    s.key = r.key;
                    s.minor = r.minor;
                    s.energy = r.energy;
                    std::copy (std::begin (r.cues), std::end (r.cues), std::begin (s.cues));
                    imported.push_back (s);
                }
            importedFrom = f;
            importReady = true;
        });
}

juce::File DeckBooth::rekordboxFile() const
{
    return juce::File (studio.settings.getValue ("cdRekordbox"));
}

// What was set here stays as it is; only what is missing is filled in.
void DeckBooth::takeImported()
{
    int n = 0;
    if (newBox != nullptr && ! newBox->songs.empty())
    {
        box = newBox;
        indexLibraries();
    }
    newBox = nullptr;
    for (auto& r : imported)
    {
        auto& s = store[r.path.toLowerCase()];
        if (s.path.isEmpty()) s.path = r.path;
        bool onDeck = false;
        for (int d = 0; d < kDecks; ++d) onDeck = onDeck || loading[d].equalsIgnoreCase (r.path) || here[d].path.equalsIgnoreCase (r.path);
        if (onDeck) continue;
        if (! s.sure && r.bpm > 0 && (r.sure || s.bpm <= 0))
        {
            s.bpm = r.bpm;
            s.first = r.first;
            s.sure = r.sure;
        }
        if (! s.known || s.key < 0)
            if (r.key >= 0)
            {
                s.key = r.key;
                s.minor = r.minor;
            }
        if (s.energy == 0) s.energy = r.energy;
        if (std::all_of (std::begin (s.cues), std::end (s.cues), [] (double c) { return c < 0; })) std::copy (std::begin (r.cues), std::end (r.cues), std::begin (s.cues));
        if (auto* x = find (r.path)) *x = s;
        ++n;
    }
    if (n > 0)
    {
        studio.settings.setValue ("cdRekordbox", importedFrom.getFullPathName());
        dirty = true;
        ++version;
    }
    if (importTold)
        studio.toast (n > 0 ? "Read " + juce::String (n) + " songs from " + importedFrom.getFileName()
                            : juce::String ("No songs found: choose a collection that rekordbox exported as XML"),
                      n == 0);
    imported.clear();
    importing = false;
}

void DeckBooth::analyseAll (bool onlyTempo)
{
    std::vector<Job> more;
    for (auto& s : list)
        if (! s.known && (! onlyTempo || s.bpm <= 0) && ! s.off)
        {
            Job j;
            j.path = s.path;
            j.facts = s;
            j.rate = 44100;
            more.push_back (j);
        }
    const std::lock_guard l (lock);
    std::erase_if (jobs, [] (auto& x) { return x.deck < 0; });
    jobs.insert (jobs.end(), more.begin(), more.end());
}
void DeckBooth::stopAnalysing()
{
    const std::lock_guard l (lock);
    std::erase_if (jobs, [] (auto& x) { return x.deck < 0; });
}
int DeckBooth::toAnalyse() const
{
    auto& me = const_cast<DeckBooth&> (*this);
    const std::lock_guard l (me.lock);
    return (int) std::count_if (jobs.begin(), jobs.end(), [] (auto& x) { return x.deck < 0; });
}

// on the worker thread
void DeckBooth::listen (SongFacts& s, const AudioAsset& a)
{
    s.seconds = a.seconds();
    auto g = BeatGrid { s.bpm, s.first };
    if (! s.sure)
    {
        g = findGrid (a, s.bpm);      // from rekordbox's tempo, if it has one
        if (g.bpm <= 0) g = findGrid (a);
        s.bpm = g.bpm;
        s.first = g.first;
    }
    if (s.key < 0)
    {
        const auto k = hearKey (a);
        s.key = k.key;
        s.minor = k.minor;
        s.keySure = k.sure;
        s.key2 = k.second;
        s.minor2 = k.secondMinor;
    }
    if (s.energy == 0) s.energy = energyOf (a);
    s.parts = findParts (a, g);
    s.known = true;
}

void DeckBooth::run()
{
    juce::Thread::setCurrentThreadName ("CD Blade songs");
    os::paceThisThread (os::Pace::belowNormal);
    while (! quit)
    {
        Job j;
        bool have = false;
        {
            const std::lock_guard l (lock);
            if (! jobs.empty())
            {
                j = jobs.front();
                jobs.pop_front();
                have = true;
            }
        }
        if (! have)
        {
            juce::Thread::sleep (30);
            continue;
        }
        if (j.deck < 0 && inCloud (juce::File (j.path))) continue;
        Done d;
        d.deck = j.deck;
        d.facts = j.facts;
        d.facts.path = j.path;
        d.at = j.at;
        d.rate = j.rate;
        auto asset = AssetPool::decode (formats, juce::File (j.path), j.rate, (juce::int64) (j.rate * 60 * 30));
        d.failed = asset == nullptr || asset->stream != nullptr || asset->audio.getNumSamples() == 0;
        if (! d.failed)
        {
            if (j.root != juce::File() && ! d.facts.sure && readAnalysis (j.root, j.song))
            {
                if (j.song.steady)
                {
                    d.facts.bpm = j.song.bpm;
                    d.facts.first = j.song.first;
                    d.facts.sure = true;
                }
                if (std::all_of (std::begin (d.facts.cues), std::end (d.facts.cues), [] (double c) { return c < 0; }))
                    std::copy (std::begin (j.song.cues), std::end (j.song.cues), std::begin (d.facts.cues));
            }
            if (! d.facts.known) listen (d.facts, *asset);
            d.facts.seconds = asset->seconds();
            if (j.deck >= 0) d.asset = asset;
        }
        const std::lock_guard l (lock);
        done.push_back (std::move (d));
    }
}

void DeckBooth::arrived (Done& d)
{
    const auto key = d.facts.path.toLowerCase();
    if (! d.failed)
    {
        auto& s = store[key];
        // what was set meanwhile stays
        const bool star = s.star || d.facts.star, off = s.off;
        s = d.facts;
        s.star = star;
        s.off = off;
        if (auto* x = find (d.facts.path)) *x = s;
        dirty = true;
        ++heardVersion;
    }
    if (d.deck < 0) return;
    ++version;
    if (loading[d.deck] != d.facts.path) return;      // something else was asked for since
    loading[d.deck] = {};
    if (d.failed)
    {
        loadFailed[d.deck] = true;
        studio.toast (juce::File (d.facts.path).getFileName() + " could not be read", true);
        return;
    }
    if (d.rate != decks.getRate())
    {
        load (d.deck, juce::File (d.facts.path));
        return;
    }
    auto t = std::make_unique<DeckTrack> (d.asset);
    t->bpm = d.facts.bpm;
    t->first = d.facts.first;
    for (int i = 0; i < kHotCues; ++i) t->cues[i] = d.facts.cues[i];
    here[d.deck] = store[key];
    decks.deck[d.deck].shift = 0;
    decks.load (d.deck, std::move (t));
    if (d.at > 0) decks.send (d.deck, DeckAct::seek, d.at);
}

void DeckBooth::keepCues (int d)
{
    const auto* t = decks.track (d);
    if (t == nullptr || here[d].path.isEmpty()) return;
    auto& s = store[here[d].path.toLowerCase()];
    if (s.path.isEmpty()) s = here[d];
    bool different = std::abs (s.first - t->first) > 1e-9 || std::abs (s.bpm - t->bpm) > 1e-9;
    for (int i = 0; i < kHotCues; ++i) different = different || std::abs (s.cues[i] - t->cues[i]) > 1e-9;
    if (! different) return;
    if (std::abs (s.first - t->first) > 1e-9 || std::abs (s.bpm - t->bpm) > 1e-9) s.sure = true;
    s.first = t->first;
    s.bpm = t->bpm;
    for (int i = 0; i < kHotCues; ++i) s.cues[i] = t->cues[i];
    here[d] = s;
    if (auto* x = find (s.path)) *x = s;
    dirty = true;
    ++version;
}

void DeckBooth::autoCues (int d)
{
    auto* t = decks.track (d);
    if (t == nullptr) return;
    if (here[d].parts.empty())
    {
        studio.toast ("No clear parts were found in this one");
        return;
    }
    for (int i = 0; i < kHotCues; ++i) t->cues[i] = i < (int) here[d].parts.size() ? here[d].parts[(size_t) i] : -1.0;
    studio.toast (juce::String ((int) std::min<size_t> (kHotCues, here[d].parts.size())) + (here[d].parts.size() == 1 ? " cue point" : " cue points") +
                  " set where the song changes");
}

void DeckBooth::matchKey (int d)
{
    const auto &me = here[d], &other = here[1 - d];
    if (me.key < 0 || other.key < 0)
    {
        studio.toast ("Both decks need a song with a known key");
        return;
    }
    // the other may be shifted itself
    const int k = ((other.key + (int) std::lround (decks.deck[1 - d].shift.load())) % 12 + 12) % 12;
    const int s = shiftToMatch (k, other.minor, me.key, me.minor);
    decks.deck[d].shift = (float) s;
    studio.toast (s == 0 ? juce::String ("They already go together") : "Shifted " + juce::String (s > 0 ? "+" : "") + juce::String (s) + " to go with the other deck");
}

// ================================================================ recording
juce::File DeckBooth::mixFolder() const
{
    const auto chosen = studio.settings.getValue ("cdMixFolder");
    return chosen.isNotEmpty() ? juce::File (chosen) : juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Loopblade").getChildFile ("CD Blade");
}

juce::String DeckBooth::record (bool on)
{
    if (on == (taping != nullptr)) return {};
    if (on)
    {
        const auto f = mixFolder().getNonexistentChildFile ("Mix " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M"), ".wav");
        if (const auto r = recorder.start (f, decks.getRate(), 2); r.failed()) return r.getErrorMessage();
        taping = &recorder;
        decks.setSink (taping);
        return {};
    }
    decks.setSink (nullptr);
    taping = nullptr;
    const auto take = recorder.finish();
    lastMix = take.file;
    ++version;
    return take.dropped ? juce::String ("The disk was too slow: some of the recording is missing") : juce::String();
}

double DeckBooth::recordedSeconds() const
{
    return taping != nullptr ? (double) recorder.framesSoFar() / decks.getRate() : 0;
}

// ================================================================ the controller
bool DeckBooth::isDjPort (const juce::String& name) const
{
    const juce::ScopedLock sl (portLock);
    return name.containsIgnoreCase ("DDJ") || (taught.isNotEmpty() && name == taught);
}

void DeckBooth::setPort (const juce::String& name)
{
    {
        const juce::ScopedLock sl (portLock);
        taught = name;
    }
    studio.settings.setValue ("cdPort", name);
}

bool DeckBooth::midiIn (const juce::String& name, const juce::MidiMessage& m)
{
    if (! isDjPort (name)) return false;
    midi.setFlx (name.containsIgnoreCase ("DDJ"));
    midi.incoming (m);
    return true;      // a DJ controller never plays instruments
}

void DeckBooth::findController()
{
    juce::String found, id;
    for (auto& d : juce::MidiInput::getAvailableDevices())
        if (isDjPort (d.name) && studio.audio.devices.isMidiInputDeviceEnabled (d.identifier)) found = d.name;
    if (found == port) return;
    port = found;
    out.reset();
    midi.forgetLights();
    if (port.isEmpty())
    {
        studio.toast ("The DJ controller is gone");
        return;
    }
    for (auto& d : juce::MidiOutput::getAvailableDevices())
        if (d.name == port) out = juce::MidiOutput::openDevice (d.identifier);
    studio.toast (port + " is connected to CD Blade");
    ++version;
}

juce::String DeckBooth::controllerText() const
{
    if (port.isNotEmpty()) return port + " connected" + (out ? "" : " (no lights: another program has them)");
    for (auto& d : juce::MidiInput::getAvailableDevices())
        if (isDjPort (d.name)) return d.name + " is in use by another program. Close that program, then press Connect";
    return "No DJ controller found";
}

int DeckBooth::outputs() const
{
    auto* d = studio.audio.devices.getCurrentAudioDevice();
    return d != nullptr ? d->getActiveOutputChannels().countNumberOfSetBits() : 0;
}

juce::String DeckBooth::useSoundCard()
{
    auto& dm = studio.audio.devices;
    const auto before = dm.createStateXml();
    for (auto* type : { "ASIO", "Windows Audio (Low Latency Mode)", "Windows Audio" })
        for (auto* t : dm.getAvailableDeviceTypes())
        {
            if (t->getTypeName() != type) continue;
            t->scanForDevices();
            for (auto& n : t->getDeviceNames (false))
            {
                if (! n.containsIgnoreCase ("DDJ")) continue;
                dm.setCurrentAudioDeviceType (type, true);
                auto setup = dm.getAudioDeviceSetup();
                setup.outputDeviceName = n;
                if (juce::String (type) == "ASIO") setup.inputDeviceName = n;
                setup.useDefaultOutputChannels = false;
                setup.outputChannels.clear();
                setup.outputChannels.setRange (0, 4, true);
                if (dm.setAudioDeviceSetup (setup, true).isEmpty() && dm.getCurrentAudioDevice() != nullptr)
                    return outputs() >= 4 ? "Sound and headphones now come from " + n
                                          : "Sound now comes from " + n + ". Windows gives it only two outputs, so the headphone cue is not apart";
            }
        }
    dm.initialise (0, 2, before.get(), true);
    return "The controller's sound card was not found, or another program has it";
}

// ================================================================ thirty times a second
void DeckBooth::rateChanged (double r)
{
    decks.prepare (r);
    for (int d = 0; d < kDecks; ++d)
        if (decks.track (d) != nullptr && here[d].path.isNotEmpty())
        {
            const double at = decks.view[d].position;
            const auto path = here[d].path;
            decks.load (d, nullptr);
            load (d, juce::File (path));
            const std::lock_guard l (lock);
            for (auto& j : jobs)
                if (j.deck == d) j.at = at;
        }
}

void DeckBooth::tick()
{
    std::vector<Done> got;
    {
        const std::lock_guard l (lock);
        got.swap (done);
    }
    for (auto& d : got) arrived (d);
    if (scanReady.exchange (false))
    {
        list.clear();
        index.clear();
        for (auto& p : scanned)
        {
            SongFacts s;
            if (auto it = store.find (p.toLowerCase()); it != store.end()) s = it->second;
            s.path = p;
            index[p.toLowerCase()] = list.size();
            list.push_back (s);
        }
        ++version;
        tempoWanted = true;
    }
    if (importReady.exchange (false)) takeImported();
    crates();
    // songs without a BPM get one by themselves, once what rekordbox knows has been read
    if (tempoWanted && ! importing)
    {
        tempoWanted = false;
        analyseAll (true);
    }
    decks.collect();
    for (int d = 0; d < kDecks; ++d) keepCues (d);
    if (const int by = browseBy.exchange (0); by != 0 && onBrowse) onBrowse (by);
    if (const int d = loadAsked.exchange (0); d > 0 && onLoadPressed) onLoadPressed (d - 1);
    if (taughtSomething.exchange (false))
    {
        studio.settings.setValue ("cdTaught", midi.taught());
        studio.toast ("Learned");
        ++version;
    }
    midi.lights();
    // a DDJ wants to hear every so often that someone is there; the first time it says where its faders and knobs stand
    if (out && ticks % 6 == 0 && port.containsIgnoreCase ("DDJ"))
    {
        static constexpr juce::uint8 here_[] = { 0x00, 0x40, 0x05, 0x00, 0x00, 0x04, 0x05, 0x00, 0x50, 0x02 };
        out->sendMessageNow (juce::MidiMessage::createSysExMessage (here_, (int) sizeof (here_)));
    }
    if (++ticks % 60 == 0)
    {
        findController();
        if (watchDrives) lookAtDrives();
    }
    if (ticks % 300 == 0) save();
}
}
