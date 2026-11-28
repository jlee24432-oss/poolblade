// The index of every sample on the computer.
#include "Check.h"
#include "Core/SampleIndex.h"

using namespace lb;

namespace
{
Sample told (const char* path)
{
    Sample s;
    describeSample (s, path);
    return s;
}
}

TEST ("samples: what a name says")
{
    auto s = told ("Pack/Loops/TL_HOUSE_124_drum_loop_tops.wav");
    CHECK (s.kind == SampleKind::drumLoop && s.loop);
    CHECK_NEAR (s.bpm, 124, 0);
    s = told ("Splice/bass/Reese_174bpm_F#min.wav");
    CHECK (s.kind == SampleKind::bass && s.key == 6 && s.minor && s.loop);
    s = told ("x/OLIVER_chord_loop_122_Cmaj.wav");
    CHECK (s.kind == SampleKind::keys && s.key == 0 && ! s.minor);
    s = told ("x/melody_140_Am.wav");
    CHECK_EQ (s.key, 9);
    CHECK (s.minor);
    s = told ("x/melody_140_Bbm.wav");
    CHECK_EQ (s.key, 10);
    s = told ("Drums/Kicks/Kick 01.wav");
    CHECK (s.kind == SampleKind::kick && ! s.loop && s.bpm == 0 && s.key < 0);
    s = told ("Kits/One Shots/808 Deep 120.wav");      // a one-shot: its numbers are no tempo
    CHECK (! s.loop && s.bpm == 0);
    CHECK (told ("Drums/HiHats/01.aif").kind == SampleKind::hat);
    CHECK (told ("Vocals/Dry/a b c.wav").kind == SampleKind::vocal);
    CHECK (told ("Vocals/Dry/a b c.wav").key < 0);      // words are not keys
    CHECK (told ("odd.wav").kind == SampleKind::other);
    CHECK (told ("odd.wav").name == "odd");
}

TEST ("samples: scanning, doubles, searching and the kept list")
{
    const auto root = juce::File::createTempFile ("samples"), kept = juce::File::createTempFile ("index");
    root.createDirectory();
    const auto write = [&] (const juce::String& path, int bytes, char what = 1)
    {
        const auto f = root.getChildFile (path);
        f.getParentDirectory().createDirectory();
        juce::MemoryBlock b ((size_t) bytes);
        b.fillWith ((juce::uint8) what);
        f.replaceWithData (b.getData(), b.getSize());
    };
    write ("a/Drums/Kick Punch.wav", 1000);
    write ("a/Drums/Snare Fat.wav", 1001);
    write ("a/Loops/Bass Loop 126 Am.flac", 1002);
    write ("a/copy/Kick Punch.wav", 1000);      // the same again
    write ("a/._Kick Punch.wav", 1000);
    write ("a/__MACOSX/z.wav", 5000);
    write ("a/readme.txt", 5000);
    write ("a/empty.wav", 10);
    write (juce::CharPointer_UTF8 ("b/Voix \xc3\xa9t\xc3\xa9/Chant.mp3"), 2000);
    SampleIndex x (kept);
    const std::vector<SampleFolder> folders { { "A", root.getChildFile ("a") }, { "B", root.getChildFile ("b") }, { "Gone", root.getChildFile ("gone") } };
    x.scanNow (folders);
    auto c = x.get();
    CHECK_EQ ((int) c->samples.size(), 4);
    CHECK_EQ (c->duplicates, 1);
    const auto find = [&] (SampleIndex::Query q) { return (int) SampleIndex::find (*x.get(), q).size(); };
    CHECK_EQ (find ({}), 4);
    CHECK_EQ (find ({ "kick" }), 1);
    CHECK_EQ (find ({ "KICK punch" }), 1);
    // a folder. Which of the two alike is kept depends on the order the system lists folders in
    CHECK (find ({ "drums" }) == 2 || (find ({ "drums" }) == 1 && find ({ "copy" }) == 1));
    CHECK_EQ (find ({ juce::CharPointer_UTF8 ("\xc3\xa9t\xc3\xa9") }), 1);
    CHECK_EQ (find ({ "", (int) SampleKind::bass }), 1);
    CHECK_EQ (find ({ "", -1, 1 }), 1);
    CHECK_EQ (find ({ "", -1, -1, 2 }), 1);
    CHECK_EQ (find ({ "", -1, -1, 1 }), 3);
    CHECK_EQ (find ({ "", -1, -1, 0, 125 }), 1);
    CHECK_EQ (find ({ "", -1, -1, 0, 63 }), 1);
    CHECK_EQ (find ({ "", -1, -1, 0, 90 }), 0);
    CHECK_EQ (find ({ "", -1, -1, 0, 0, 9 }), 1);
    const std::set<juce::String> stars { root.getChildFile ("a/Drums/Snare Fat.wav").getFullPathName() };
    CHECK_EQ (find ({ "", -1, -1, 0, 0, -1, &stars }), 1);
    // a name comes before a folder of that name
    write ("a/Snare/zzz.wav", 3000);
    x.rescan ([folders] { return folders; });
    while (x.isScanning()) juce::Thread::sleep (5);
    const auto hits = SampleIndex::find (*x.get(), { "snare" });
    CHECK_EQ ((int) hits.size(), 2);
    if (hits.size() == 2) CHECK (x.get()->samples[(size_t) hits[0]].name == "Snare Fat");
    // from the kept list
    SampleIndex y (kept);
    y.load();
    CHECK_EQ ((int) y.get()->samples.size(), 5);
    CHECK_EQ ((int) SampleIndex::find (*y.get(), { "bass", (int) SampleKind::bass }).size(), 1);
    // a damaged one is ignored, or read as far as it goes
    juce::MemoryBlock b;
    kept.loadFileAsData (b);
    // every letter of a path as long as its first byte says, so that no step through it runs past its end
    const auto sound = [] (const juce::String& text)
    {
        const auto* p = text.toRawUTF8();
        const auto* end = p + std::strlen (p);
        while (p < end)
        {
            const auto first = (unsigned char) *p++;
            const int more = first < 0x80 ? 0 : first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
            if ((first >= 0x80 && first < 0xc2) || first > 0xf4 || end - p < more) return false;
            for (int i = 0; i < more; ++i)
                if (((unsigned char) *p++ & 0xc0) != 0x80) return false;
        }
        return true;
    };
    const auto reads = [&kept, &sound] (const juce::MemoryBlock& d)
    {
        {
            juce::FileOutputStream o (kept);
            o.setPosition (0);
            o.truncate();
            o.write (d.getData(), d.getSize());
        }
        SampleIndex z (kept);
        z.load();
        const auto got = z.get();
        for (auto& f : got->folders) CHECK (sound (f.name) && sound (f.folder.getFullPathName()));
        for (auto& s : got->samples) CHECK (s.source < got->folders.size() && sound (s.path));
    };
    // by chance. Which bytes are hit depends on the seed and on the temporary folder's name, so more than one seed
    for (const int seed : { 8, 9 })
    {
        juce::Random r (seed);
        for (int i = 0; i < 300; ++i)
        {
            auto d = b;
            for (int k = 0; k < 4; ++k) d[r.nextInt ((int) d.getSize())] = (char) r.nextInt (256);
            if (i % 3 == 0) d.setSize ((size_t) r.nextInt ((int) d.getSize()));
            reads (d);
        }
    }
    // and not by chance. Each byte in turn becomes the first of a letter four bytes long, which the bytes after it are
    // not: stepping through such text once ran past its end and broke the heap. Then the file cut short at every length.
    for (size_t at = 0; at < b.getSize(); ++at)
    {
        auto d = b;
        d[at] = (char) (unsigned char) 0xf0;
        reads (d);
    }
    for (size_t size = 0; size < b.getSize(); ++size)
    {
        auto d = b;
        d.setSize (size);
        reads (d);
    }
    // nothing that was scanned has changed
    CHECK_EQ ((int) root.getChildFile ("a/copy/Kick Punch.wav").getSize(), 1000);
    root.deleteRecursively();
    kept.deleteFile();
}

TEST ("samples: forty thousand are searched at once")
{
    SampleIndex::Contents c;
    for (int i = 0; i < 40000; ++i)
    {
        Sample s;
        describeSample (s, "Pack " + juce::String (i % 50) + "/Drums/One Shots/Kick and snare number " + juce::String (i) + ".wav");
        c.samples.push_back (std::move (s));
    }
    const auto t = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < 10; ++i) CHECK (SampleIndex::find (c, { "snare 39" }).size() > 100);
    const double each = (juce::Time::getMillisecondCounterHiRes() - t) / 10;
    std::printf ("    %.1f ms a search\n", each);
    CHECK (each < 60);
}
