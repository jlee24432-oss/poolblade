#include "Library.h"
#include <mutex>

namespace p12
{
std::shared_ptr<SampleLibrary> SampleLibrary::getShared()
{
    static std::mutex m;
    static std::weak_ptr<SampleLibrary> weak;
    std::lock_guard<std::mutex> lk (m);
    auto s = weak.lock();
    if (s == nullptr)
    {
        s = std::shared_ptr<SampleLibrary> (new SampleLibrary());
        weak = s;
    }
    return s;
}

SampleLibrary::SampleLibrary() : juce::Thread ("PUNCH-12 library scan")
{
    loadRootsFile();
    startThread (juce::Thread::Priority::low);
}

SampleLibrary::~SampleLibrary() { stopThread (4000); }

const char* SampleLibrary::catName (int c)
{
    static const char* n[kNumCats] = { "KICK", "SNARE", "CLAP", "HAT", "OPEN HAT", "CYMBAL", "TOM", "PERC", "808", "BASS",
                                       "CHORD", "SYNTH", "VOCAL", "FX", "DRUM LOOP", "LOOP", "OTHER" };
    return n[juce::jlimit (0, kNumCats - 1, c)];
}

static int categorizeText (const juce::String& textIn)
{
    const auto text = textIn.toLowerCase();
    juce::StringArray tok;
    tok.addTokens (text.retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789 _-.()[]"), " _-.()[]", "");
    auto has = [&] (const char* s) { return text.contains (s); };
    auto tk = [&] (const char* s) { return tok.contains (s); };

    if (has ("loop"))
        return (has ("drum") || has ("perc") || has ("top") || has ("beat") || has ("break") || has ("hat") || has ("groove")) ? SampleLibrary::catDrumLoop
                                                                                                                                 : SampleLibrary::catLoop;
    if (has ("kick") || tk ("kik") || tk ("bd")) return SampleLibrary::catKick;
    if (has ("snare") || tk ("snr") || tk ("sd")) return SampleLibrary::catSnare;
    if (has ("clap")) return SampleLibrary::catClap;
    if ((has ("open") && (has ("hat") || tk ("hh"))) || tk ("oh") || tk ("ohh") || has ("openhat")) return SampleLibrary::catOpenHat;
    if (has ("hihat") || has ("hi-hat") || has ("hat") || tk ("hh") || tk ("chh")) return SampleLibrary::catHat;
    if (has ("crash") || has ("ride") || has ("cymbal") || tk ("cym") || has ("splash")) return SampleLibrary::catCymbal;
    if (tk ("tom") || tk ("toms") || has ("floor tom")) return SampleLibrary::catTom;
    if (has ("perc") || has ("shaker") || tk ("rim") || has ("rimshot") || has ("cowbell") || has ("conga") || has ("bongo")
        || has ("tamb") || has ("clave") || has ("woodblock") || tk ("snap") || has ("foley") || tk ("click")) return SampleLibrary::catPerc;
    if (tk ("808") || has ("808 ")) return SampleLibrary::cat808;
    if (has ("bass") || tk ("sub") || has ("reese") || has ("wobble") || has ("growl")) return SampleLibrary::catBass;
    if (has ("chord") || has ("stab") || tk ("keys") || tk ("key") || has ("piano") || has ("rhodes") || has ("organ") || tk ("pad") || tk ("pads") || tk ("ep"))
        return SampleLibrary::catChord;
    if (has ("synth") || has ("lead") || has ("pluck") || tk ("arp") || has ("bell") || has ("mallet") || has ("guitar") || has ("string") || has ("brass"))
        return SampleLibrary::catSynth;
    if (has ("vocal") || tk ("vox") || has ("voice") || has ("acapella") || has ("phrase") || tk ("chop") || has ("adlib") || has ("scream") || has ("shout") || tk ("words"))
        return SampleLibrary::catVocal;
    if (tk ("fx") || tk ("sfx") || has ("riser") || has ("sweep") || has ("impact") || has ("downlift") || has ("uplift") || has ("noise")
        || has ("whoosh") || has ("transition") || has ("siren") || has ("laser") || tk ("zap") || has ("glitch") || tk ("boom") || tk ("hit"))
        return SampleLibrary::catFx;
    return -1;
}

int SampleLibrary::categorize (const juce::String& pathOrName)
{
    // file name first, then folders from the innermost outwards
    const auto norm = pathOrName.replaceCharacter ('\\', '/');
    juce::StringArray parts;
    parts.addTokens (norm, "/", "");
    parts.removeEmptyStrings();
    if (parts.isEmpty()) return catOther;
    const auto fileName = parts[parts.size() - 1].upToLastOccurrenceOf (".", false, false);
    int c = categorizeText (fileName.isEmpty() ? parts[parts.size() - 1] : fileName);
    if (c >= 0) return c;
    for (int i = parts.size() - 2; i >= juce::jmax (0, parts.size() - 5); --i)
        if ((c = categorizeText (parts[i])) >= 0) return c;
    return catOther;
}

juce::File SampleLibrary::dataDir() const
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("PUNCH-12");
}

void SampleLibrary::loadRootsFile()
{
    const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    const auto docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    juce::Array<juce::File> r { home.getChildFile ("Documents/Splice"), docs.getChildFile ("Splice"), home.getChildFile ("Splice"),
                                docs.getChildFile ("Ableton/User Library/Samples"), // (Factory Packs are Ableton-encrypted; unreadable)
                                home.getChildFile ("Downloads"), dataDir().getChildFile ("Samples") };
    const auto f = dataDir().getChildFile ("library-folders.txt");
    if (f.existsAsFile())
    {
        juce::StringArray lines;
        f.readLines (lines);
        for (auto& l : lines) if (l.trim().isNotEmpty()) r.addIfNotAlreadyThere (juce::File (l.trim()));
    }
    const juce::ScopedLock sl (cs);
    roots.clear();
    for (auto& d : r) if (d.isDirectory()) roots.addIfNotAlreadyThere (d);
}

void SampleLibrary::saveRootsFile() const
{
    dataDir().createDirectory();
    juce::StringArray lines;
    {
        const juce::ScopedLock sl (cs);
        for (auto& d : roots) lines.add (d.getFullPathName());
    }
    dataDir().getChildFile ("library-folders.txt").replaceWithText (lines.joinIntoString ("\r\n"));
}

juce::Array<juce::File> SampleLibrary::getRoots() const { const juce::ScopedLock sl (cs); return roots; }
int SampleLibrary::size() const { const juce::ScopedLock sl (cs); return (int) entries.size(); }

void SampleLibrary::addRoot (const juce::File& dir)
{
    if (! dir.isDirectory()) return;
    { const juce::ScopedLock sl (cs); roots.addIfNotAlreadyThere (dir); }
    saveRootsFile();
    rescan();
}

void SampleLibrary::rescan()
{
    stopThread (4000);
    ready = false;
    startThread (juce::Thread::Priority::low);
}

void SampleLibrary::run()
{
    std::vector<Entry> found;
    juce::StringArray packs;
    static const juce::StringArray generic { "samples", "packs", "music production", "sample packs", "splice", "one_shots", "one shots",
                                             "loops", "drums", "drum one shots", "wav", "audio" };
    for (auto& root : getRoots())
    {
        for (const auto& it : juce::RangedDirectoryIterator (root, true, "*.wav;*.aif;*.aiff;*.flac;*.mp3", juce::File::findFiles))
        {
            if (threadShouldExit()) return;
            const auto f = it.getFile();
            const auto path = f.getFullPathName();
            const auto low = path.toLowerCase();
            if (f.getFileName().startsWith ("._") || low.contains ("__macosx") || low.contains ("convolution reverb")
                || low.contains ("impulse response") || low.contains ("\\irs\\") || low.contains ("\\project files\\")) continue;
            const auto sz = it.getFileSize();
            if (sz < 2000 || sz > 15 * 1024 * 1024) continue;
            const int cat = categorize (path);
            if (cat <= catOpenHat && sz > 3 * 1024 * 1024) continue; // long "drum hits" are probably loops/songs

            // pack = first non-generic folder under the root
            const auto rel = f.getRelativePathFrom (root).replaceCharacter ('\\', '/');
            juce::StringArray parts; parts.addTokens (rel, "/", ""); parts.removeEmptyStrings();
            juce::String pack = root.getFileName();
            for (int i = 0; i < parts.size() - 1 && i < 4; ++i)
                if (! generic.contains (parts[i].toLowerCase())) { pack = parts[i]; break; }
            int pi = packs.indexOf (pack);
            if (pi < 0) { packs.add (pack); pi = packs.size() - 1; }
            found.push_back ({ path, cat, pi });
        }
    }
    const juce::ScopedLock sl (cs);
    entries = std::move (found);
    packNames = packs;
    for (auto& v : byCat) v.clear();
    for (int i = 0; i < (int) entries.size(); ++i) byCat[entries[(size_t) i].cat].push_back (i);
    ready = true;
}

void SampleLibrary::markUnreadable (const juce::String& path)
{
    const juce::ScopedLock sl (cs);
    for (int i = 0; i < (int) entries.size(); ++i)
        if (entries[(size_t) i].path == path)
        {
            auto& v = byCat[entries[(size_t) i].cat];
            v.erase (std::remove (v.begin(), v.end(), i), v.end());
            entries[(size_t) i].path = {};
            return;
        }
}

int SampleLibrary::packOf (const juce::String& path) const
{
    if (path.isEmpty()) return -1;
    const juce::ScopedLock sl (cs);
    for (auto& e : entries) if (e.path == path) return e.pack;
    return -1;
}

juce::String SampleLibrary::pick (int cat, int preferPack, juce::Random& r, const juce::String& exclude) const
{
    const juce::ScopedLock sl (cs);
    if (entries.empty()) return {};
    static const int fallback[kNumCats] = { catPerc, catClap, catSnare, catPerc, catHat, catOpenHat, catPerc, catHat, catBass, cat808,
                                            catSynth, catChord, catFx, catVocal, catLoop, catDrumLoop, catFx };
    int c = juce::jlimit (0, kNumCats - 1, cat);
    if (byCat[c].empty()) c = fallback[c];
    if (byCat[c].empty()) c = catOther;
    const auto& list = byCat[c];
    if (list.empty()) return {};

    if (preferPack >= 0 && r.nextFloat() < 0.9f)
    {
        std::vector<int> same;
        for (int i : list) if (entries[(size_t) i].pack == preferPack && entries[(size_t) i].path != exclude) same.push_back (i);
        if (! same.empty()) return entries[(size_t) same[(size_t) r.nextInt ((int) same.size())]].path;
    }
    for (int tries = 0; tries < 8; ++tries)
    {
        const auto& e = entries[(size_t) list[(size_t) r.nextInt ((int) list.size())]];
        if (e.path != exclude) return e.path;
    }
    return entries[(size_t) list[0]].path;
}
} // namespace p12
