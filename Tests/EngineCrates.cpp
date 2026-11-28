// Libraries, drives, keys by ear, and songs mixed into one another.
#include "Check.h"
#include "Core/DjLibrary.h"
#include "Engine/AutoMix.h"
#include "Engine/KeyEar.h"
#include "Engine/Render.h"
#include <cmath>

using namespace lb;

namespace
{
juce::File folder (const juce::String& name)
{
    const auto f = juce::File::createTempFile (name);
    f.createDirectory();
    return f;
}
juce::AudioBuffer<float> kicks (double bpm, double seconds, float hz, double rate = 44100)
{
    juce::AudioBuffer<float> a (2, (int) (seconds * rate));
    const double beat = 60 / bpm;
    for (int i = 0; i < a.getNumSamples(); ++i)
    {
        const double t = std::fmod (i / rate, beat);
        const auto v = (float) (0.5 * std::sin (6.2832 * 55 * t) * std::exp (-t * 18) + 0.08 * std::sin (6.2832 * hz * i / rate));
        a.setSample (0, i, v);
        a.setSample (1, i, v);
    }
    return a;
}
// A small drive, as a program for CD players would leave it.
struct Maker
{
    std::vector<juce::uint8> d;
    static constexpr size_t kPage = 4096;
    void u16 (size_t at, unsigned v)
    {
        d[at] = (juce::uint8) v;
        d[at + 1] = (juce::uint8) (v >> 8);
    }
    void u32 (size_t at, unsigned v)
    {
        u16 (at, v);
        u16 (at + 2, v >> 16);
    }
    size_t text (size_t at, const juce::String& s)
    {
        bool plain = true;
        for (auto c : s) plain = plain && c < 128;
        if (plain)
        {
            d[at] = (juce::uint8) ((s.length() + 1) * 2 + 1);
            for (int i = 0; i < s.length(); ++i) d[at + 1 + (size_t) i] = (juce::uint8) s[i];
            return (size_t) s.length() + 1;
        }
        const size_t n = (size_t) s.length() * 2 + 4;
        d[at] = 0x90;
        u16 (at + 1, (unsigned) n);
        for (int i = 0; i < s.length(); ++i) u16 (at + 4 + (size_t) i * 2, (unsigned) s[i]);
        return n;
    }
    size_t used = 1;
    int tables = 0;
    Maker() : d (kPage * 12, 0)
    {
        u32 (4, kPage);
        u32 (8, 5);
    }
    void table (unsigned type, const std::vector<std::function<size_t (size_t)>>& rows)
    {
        const size_t page = used++, start = page * kPage;
        const size_t at = 0x1c + (size_t) tables++ * 16;
        u32 (at, type);
        u32 (at + 8, (unsigned) page);
        u32 (at + 12, (unsigned) page);
        u32 (start + 4, (unsigned) page);
        u32 (start + 8, type);
        d[start + 0x18] = (juce::uint8) rows.size();
        d[start + 0x1b] = 0x24;
        size_t heap = 0;
        for (size_t r = 0; r < rows.size(); ++r)
        {
            const size_t base = start + kPage - 36 * (r / 16);
            u16 (base - 4, (unsigned) (d[base - 4] | d[base - 3] << 8) | 1u << (r % 16));
            u16 (base - 6 - 2 * (r % 16), (unsigned) heap);
            heap += (rows[r](start + 0x28 + heap) + 3) / 4 * 4;
        }
    }
};
juce::File makeDrive()
{
    const auto root = folder ("drive");
    Maker m;
    const auto song = [&] (unsigned id, const juce::String& title, const juce::String& path, unsigned bpm)
    {
        return [&m, id, title, path, bpm] (size_t r)
        {
            m.u16 (r, 0x24);
            m.u32 (r + 0x10, 1234);
            m.u32 (r + 0x20, 1);
            m.u32 (r + 0x38, bpm);
            m.u32 (r + 0x44, 7);
            m.u32 (r + 0x48, id);
            m.u16 (r + 0x54, 200);
            size_t at = 0x88;
            m.d[r + at] = 3;      // the empty one
            for (size_t i = 0; i < 21; ++i) m.u16 (r + 0x5e + i * 2, 0x88);
            ++at;
            const std::pair<size_t, juce::String> texts[] = { { 14, "/PIONEER/USBANLZ/P000/A.DAT" }, { 16, "8A - 6" }, { 17, title }, { 20, path } };
            for (auto& [i, t] : texts)
            {
                m.u16 (r + 0x5e + i * 2, (unsigned) at);
                at += m.text (r + at, t);
            }
            return at;
        };
    };
    std::vector<std::function<size_t (size_t)>> songs;
    for (unsigned k = 0; k < 12; ++k)
        songs.push_back (song (100 + k, k == 3 ? juce::String::fromUTF8 ("\xc3\x9c\x62\x65r \xe2\x96\xb6") : "Song " + juce::String (k), "/Contents/S" + juce::String (k) + ".mp3",
                               12400 + k * 100));
    songs.push_back (song (900, "Bad", "/../../Windows/x.mp3", 12000));      // outside of the drive
    m.table (0, songs);
    m.table (2, { [&m] (size_t r)
                  {
                      m.u16 (r, 0x60);
                      m.u32 (r + 4, 7);
                      m.d[r + 8] = 3;
                      m.d[r + 9] = 10;
                      return 10 + m.text (r + 10, "Someone");
                  } });
    m.table (5, { [&m] (size_t r)
                  {
                      m.u32 (r, 1);
                      m.u32 (r + 4, 1);
                      return 8 + m.text (r + 8, "F#m");
                  } });
    const auto node = [&m] (unsigned parent, unsigned order, unsigned id, bool dir, const juce::String& name)
    {
        return [&m, parent, order, id, dir, name] (size_t r)
        {
            m.u32 (r, parent);
            m.u32 (r + 8, order);
            m.u32 (r + 12, id);
            m.u32 (r + 16, dir ? 1 : 0);
            return 20 + m.text (r + 20, name);
        };
    };
    m.table (7, { node (0, 1, 5, true, "Nights"), node (5, 2, 6, false, "Late"), node (5, 1, 8, false, "Early"), node (9, 0, 9, true, "Itself") });
    const auto entry = [&m] (unsigned index, unsigned track, unsigned list)
    {
        return [&m, index, track, list] (size_t r)
        {
            m.u32 (r, index);
            m.u32 (r + 4, track);
            m.u32 (r + 8, list);
            return (size_t) 12;
        };
    };
    m.table (8, { entry (3, 101, 6), entry (1, 105, 6), entry (2, 103, 6), entry (1, 110, 8), entry (1, 4444, 8) });
    const auto pdb = root.getChildFile ("PIONEER").getChildFile ("rekordbox").getChildFile ("export.pdb");
    pdb.getParentDirectory().createDirectory();
    pdb.replaceWithData (m.d.data(), m.d.size());
    // beats and a hot cue
    juce::MemoryOutputStream o;
    const auto tag = [&o] (const char* t, int header, int all)
    {
        o.write (t, 4);
        o.writeIntBigEndian (header);
        o.writeIntBigEndian (all);
    };
    tag ("PMAI", 28, 0);
    for (int i = 0; i < 16; ++i) o.writeByte (0);
    tag ("PQTZ", 24, 24 + 8 * 32);
    o.writeIntBigEndian (0);
    o.writeIntBigEndian (0x80000);
    o.writeIntBigEndian (32);
    for (int k = 0; k < 32; ++k)
    {
        o.writeShortBigEndian ((short) ((k + 2) % 4 + 1));      // begins on the third beat
        o.writeShortBigEndian (12500);
        o.writeIntBigEndian (500 + k * 480);
    }
    tag ("PCOB", 24, 24 + 56);
    o.writeIntBigEndian (1);
    o.writeShortBigEndian (0);
    o.writeShortBigEndian (1);
    o.writeIntBigEndian (0);
    tag ("PCPT", 28, 56);
    o.writeIntBigEndian (3);
    o.writeIntBigEndian (1);
    for (int i = 0; i < 12; ++i) o.writeByte (0);
    o.writeIntBigEndian (9600);
    for (int i = 0; i < 20; ++i) o.writeByte (0);
    const auto a = root.getChildFile ("PIONEER/USBANLZ/P000/A.DAT");
    a.getParentDirectory().createDirectory();
    a.replaceWithData (o.getData(), o.getDataSize());
    return root;
}
}

TEST ("crates: a drive made for CD players is read: songs, artists, keys, playlists in folders, beats and cues")
{
    const auto root = makeDrive();
    auto l = readDrive (root);
    CHECK_EQ ((int) l.songs.size(), 12);      // and not the one that points out of the drive
    CHECK_EQ ((int) l.lists.size(), 2);
    if (l.songs.size() == 12 && l.lists.size() == 2)
    {
        CHECK (l.songs[0].title == "Song 0" && l.songs[0].artist == "Someone" && l.songs[0].key == 6 && l.songs[0].minor);
        CHECK (l.songs[3].title == juce::String::fromUTF8 ("\xc3\x9c\x62\x65r \xe2\x96\xb6"));
        CHECK_NEAR (l.songs[2].bpm, 126, 1e-9);
        CHECK_EQ (l.songs[2].energy, 6);
        CHECK (l.songs[4].path == root.getChildFile ("Contents").getChildFile ("S4.mp3").getFullPathName());
        CHECK (l.lists[0].name == "Nights/Early" && l.lists[1].name == "Nights/Late");
        CHECK (l.lists[1].songs == std::vector<int> ({ 5, 3, 1 }));
        CHECK (l.lists[0].songs == std::vector<int> ({ 10 }));
        auto s = l.songs[0];
        CHECK (readAnalysis (root, s));
        CHECK (s.steady);
        CHECK_NEAR (s.bpm, 125, 1e-9);
        CHECK_NEAR (s.first, 0.5 - 0.96 + 1.92, 1e-6);      // two beats before half a second is in the bar before
        CHECK_NEAR (s.cues[2], 9.6, 1e-9);
        CHECK (s.cues[0] < 0);
    }
    root.deleteRecursively();
}

TEST ("crates: a damaged drive does no harm")
{
    const auto root = makeDrive();
    const auto pdb = root.getChildFile ("PIONEER/rekordbox/export.pdb"), dat = root.getChildFile ("PIONEER/USBANLZ/P000/A.DAT");
    juce::MemoryBlock good, goodDat;
    pdb.loadFileAsData (good);
    dat.loadFileAsData (goodDat);
    juce::Random rnd (11);
    for (int k = 0; k < 250; ++k)
    {
        auto bad = good, badDat = goodDat;
        if (k % 4 == 0) bad.setSize ((size_t) rnd.nextInt ((int) good.getSize()));
        if (k % 4 == 1) badDat.setSize ((size_t) rnd.nextInt ((int) goodDat.getSize()));
        for (int j = 0; j < 1 + k % 40; ++j)
        {
            if (bad.getSize() > 0) bad[rnd.nextInt ((int) std::min<size_t> (bad.getSize(), k % 2 == 0 ? 300 : 30000))] = (char) rnd.nextInt (256);
            if (badDat.getSize() > 0) badDat[rnd.nextInt ((int) badDat.getSize())] = (char) rnd.nextInt (256);
        }
        pdb.replaceWithData (bad.getData(), bad.getSize());
        dat.replaceWithData (badDat.getData(), badDat.getSize());
        auto l = readDrive (root);
        for (auto& p : l.lists)
            for (int i : p.songs) CHECK (i >= 0 && i < (int) l.songs.size());
        for (auto& s : l.songs)
        {
            CHECK (juce::File (s.path).isAChildOf (root));
            CHECK (std::isfinite (s.bpm) && s.key >= -1 && s.key < 12);
        }
        DjSong s;
        s.analysis = "PIONEER\\USBANLZ\\P000\\A.DAT";
        readAnalysis (root, s);
        CHECK (std::isfinite (s.first) && std::isfinite (s.bpm));
    }
    root.deleteRecursively();
    CHECK (readDrive (root).problem.isNotEmpty());
}

TEST ("crates: playlists go to a drive and come back, nothing there is changed, and a full drive is refused")
{
    const auto here = folder ("here"), root = makeDrive();
    const auto before = root.getChildFile ("PIONEER/rekordbox/export.pdb").loadFileAsString();
    std::vector<OutList> lists (2);
    lists[0].name = "One/Night: live?";
    lists[1].name = "One/Night: live?";
    for (int k = 0; k < 4; ++k)
    {
        // two of them have one name, in two folders
        const auto f = here.getChildFile (k == 3 ? "other" : "a")
                           .getChildFile (k == 3   ? "T0.wav"
                                          : k == 1 ? juce::String::fromUTF8 ("T\xc3\xa9 #1 100%.wav")
                                                   : "T" + juce::String (k) + ".wav");
        f.getParentDirectory().createDirectory();
        juce::MemoryBlock block (800000 + (size_t) k * 1000);
        block.fillWith ((juce::uint8) (k + 1));
        f.replaceWithData (block.getData(), block.getSize());
        DjSong s;
        s.path = f.getFullPathName();
        s.title = "Title & <" + juce::String (k) + ">";
        s.artist = "Me";
        s.bpm = 128;
        s.first = 0.25;
        s.key = 9;
        s.minor = true;
        s.seconds = 180;
        s.cues[1] = 12.5;
        lists[0].songs.push_back (s);
        if (k < 2) lists[1].songs.push_back (s);
    }
    DjSong gone;
    gone.path = here.getChildFile ("gone.wav").getFullPathName();
    lists[1].songs.push_back (gone);
    std::atomic<float> at { 0 };
    std::atomic<bool> stop { false };
    CHECK_EQ ((int) bytesToCopy (root, lists), 800000 * 4 + 6000);
    auto r = writeDrive (root, lists, at, stop);
    CHECK (r.problem.isEmpty());
    CHECK_EQ (r.copied, 4);
    CHECK_EQ (r.missing, 1);
    CHECK_EQ (r.lists, 2);
    CHECK (at > 0.99f);
    CHECK_EQ (root.getChildFile ("Loopblade/Music").getNumberOfChildFiles (juce::File::findFiles), 4);
    CHECK_EQ (root.getChildFile ("Loopblade/Music").getNumberOfChildFiles (juce::File::findFiles, "*.part"), 0);
    CHECK (root.getChildFile ("PIONEER/rekordbox/export.pdb").loadFileAsString() == before);
    // the same again copies nothing
    r = writeDrive (root, lists, at, stop);
    CHECK_EQ (r.copied, 0);
    CHECK_EQ (r.already, 4);
    CHECK_EQ ((int) bytesToCopy (root, lists), 0);
    // read back as any drive
    auto l = readDrive (root);
    int found = 0;
    for (auto& p : l.lists)
        if (p.name.startsWith ("One-Night"))
        {
            ++found;
            CHECK (p.songs.size() == 4 || p.songs.size() == 2);
            if (p.songs.size() == 4) CHECK_EQ ((int) juce::File (l.songs[(size_t) p.songs[3]].path).getSize(), 803000);      // and the right one of the two
        }
    CHECK_EQ (found, 2);
    // and by what reads collections
    const auto c = readCollection (root.getChildFile ("Loopblade/For rekordbox.xml"));
    CHECK_EQ ((int) c.lists.size(), 2);
    CHECK_EQ ((int) c.songs.size(), 5);
    if (c.songs.size() == 5)
    {
        CHECK (c.songs[0].path == lists[0].songs[0].path && c.songs[0].title == "Title & <0>" && c.songs[0].key == 9 && c.songs[0].minor && c.songs[0].steady);
        CHECK (c.songs[1].path == lists[0].songs[1].path);
        CHECK_NEAR (c.songs[0].first, 0.25, 1e-6);
        CHECK_NEAR (c.songs[0].cues[1], 12.5, 1e-6);
        CHECK (c.lists[0].songs == std::vector<int> ({ 0, 1, 2, 3 }));
    }
    // stopped, and to where nothing can be written
    stop = true;
    CHECK (writeDrive (folder ("stopped"), lists, at, stop).problem.isNotEmpty());
    stop = false;
#if JUCE_WINDOWS
    const juce::File nowhere ("Q:\\");
#else
    const juce::File nowhere ("/dev/null/drive");
#endif
    CHECK (writeDrive (nowhere, lists, at, stop).problem.isNotEmpty());
    here.deleteRecursively();
    root.deleteRecursively();
}

TEST ("crates: one song after another is mixed on the beat, for as long as was asked, without a gap")
{
    const auto d = folder ("mix");
    std::vector<MixSong> songs;
    const double bpms[] = { 124, 127, 126, 86 };      // the last is too far off: it is faded to
    for (int k = 0; k < 4; ++k)
    {
        const auto f = d.getChildFile (juce::String (k) + ".wav");
        CHECK (writeAudio (kicks (bpms[k], 60, 220 + 30.0f * k), 44100, f, ExportOptions::Format::wav16).wasOk());
        MixSong s;
        s.path = f.getFullPathName();
        s.bpm = bpms[k];
        songs.push_back (s);
        if (k == 1)
        {
            MixSong gone;
            gone.path = d.getChildFile ("gone.wav").getFullPathName();
            songs.push_back (gone);
        }
    }
    const auto out = d.getChildFile ("mix.wav");
    std::atomic<float> at { 0 };
    std::atomic<bool> stop { false };
    const auto r = renderMix (songs, 32, out, at, stop);
    CHECK (r.problem.isEmpty());
    CHECK_EQ (r.skipped, 1);
    CHECK_EQ ((int) r.starts.size(), 4);
    if (r.starts.size() == 4)
    {
        CHECK (r.starts[0].first < 0.1);
        for (int k = 1; k < 4; ++k) CHECK (r.starts[(size_t) k].first > r.starts[(size_t) k - 1].first + 20);
        CHECK (r.starts[1].second.endsWith ("1.wav") && r.starts[2].second.endsWith ("2.wav"));
    }
    // together shorter than apart by what overlaps: sixteen seconds and a bit each, and eight for the last
    CHECK (r.seconds > 180 && r.seconds < 215);
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    const auto a = AssetPool::decode (fm, out, 44100, 44100 * 400);
    CHECK (a != nullptr && ! a->stream);
    if (a != nullptr)
    {
        CHECK (a->audio.getMagnitude (0, a->audio.getNumSamples()) < 1.0f);
        float quietest = 1;
        for (int i = 4410; i + 44100 < a->audio.getNumSamples() - 44100; i += 11025) quietest = std::min (quietest, a->audio.getMagnitude (0, i, 33000));
        CHECK (quietest > 0.05f);
        // while both are heard the kicks fall together: one per beat, no flams
        const double from = r.starts.size() > 1 ? r.starts[1].first + 5 : 0;
        double beat = 60 / 124.0;
        std::vector<double> at_;
        float held = -1, low1 = 0, low2 = 0;
        for (int i = (int) (from * 44100); i < (int) ((from + 6) * 44100); ++i)
        {
            low1 += 0.01f * (a->audio.getSample (0, i) - low1);
            low2 += 0.01f * (low1 - low2);
            const float x = std::abs (low2);
            if (x <= 0.06f) continue;
            if (i / 44100.0 - held > 0.1) at_.push_back (i / 44100.0);
            held = (float) (i / 44100.0);
        }
        CHECK (at_.size() >= 8);
        for (size_t i = 1; i < at_.size(); ++i) CHECK (std::abs ((at_[i] - at_[i - 1]) / beat - std::round ((at_[i] - at_[i - 1]) / beat)) < 0.06);
    }
    // stopped: no half file is left
    stop = true;
    const auto second = d.getChildFile ("second.wav");
    CHECK (renderMix (songs, 32, second, at, stop).problem.isNotEmpty());
    CHECK (! second.exists());
    stop = false;
    CHECK (renderMix (std::vector<MixSong> { songs[2] }, 32, second, at, stop).problem.isNotEmpty());      // only the one that is gone
    d.deleteRecursively();
}

TEST ("crates: where a song goes into the next one")
{
    MixSong s;
    s.bpm = 128;
    s.first = 0.3;
    s.seconds = 300;
    planSong (s, 64);
    CHECK_NEAR (s.in, 0.3, 1e-9);
    CHECK (s.out < 300 - 64 * 60 / 128.0 && s.out > 240);
    const double bars = (s.out - s.in) / (240 / 128.0);
    CHECK_NEAR (bars, std::round (bars), 1e-6);
    CHECK_EQ ((int) std::round (bars) % 8, 0);
    s.seconds = 20;      // short: less of it
    planSong (s, 128);
    CHECK (s.beats < 32 && s.out > 0 && s.out < 20);
    s.bpm = 0;
    planSong (s, 64);
    CHECK_NEAR (s.out, 12, 1e-9);
    double tempo = 0;
    CHECK (canBeat (126, 128, tempo) && std::abs (tempo - 128.0 / 126) < 1e-9);
    CHECK (canBeat (87, 174, tempo) && std::abs (tempo - 1) < 1e-9);
    CHECK (! canBeat (100, 128, tempo));
    CHECK (! canBeat (0, 128, tempo));
}

TEST ("crates: keys of plain chords are heard in every key, and silence has none")
{
    int right = 0;
    for (int root = 0; root < 12; ++root)
    {
        auto a = std::make_shared<AudioAsset>();
        a->rate = 44100;
        a->audio.setSize (2, 44100 * 24);
        a->audio.clear();
        // i, VI, III, VII of a minor key, with a bass
        const int chords[4][3] = { { 0, 3, 7 }, { 8, 12, 15 }, { 3, 7, 10 }, { 10, 14, 17 } };
        for (int i = 0; i < a->audio.getNumSamples(); ++i)
        {
            const double t = i / 44100.0;
            const auto& c = chords[(int) (t / 2) % 4];
            double v = 0.25 * std::sin (6.28318530718 * 55 * std::pow (2.0, (root + c[0] % 12) / 12.0) * t);
            for (int n : c)
                for (int h = 1; h <= 4; ++h) v += 0.08 / h * std::sin (6.28318530718 * 220 * h * std::pow (2.0, (root + n) / 12.0) * t);
            a->audio.setSample (0, i, (float) v);
            a->audio.setSample (1, i, (float) v);
        }
        const auto k = hearKey (*a);
        CHECK (k.key >= 0 && k.sure >= 0 && k.sure <= 1);
        // root 0 is A
        const int want = (9 + root) % 12;
        right += (k.key == want && k.minor) || (k.key == (want + 3) % 12 && ! k.minor);
    }
    CHECK (right >= 11);
    AudioAsset quiet;
    quiet.rate = 44100;
    quiet.audio.setSize (2, 44100 * 5);
    quiet.audio.clear();
    CHECK_EQ (hearKey (quiet).key, -1);
}
