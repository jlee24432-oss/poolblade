// Phase 5: sample collections, a loop heard at the song's tempo, and the song's window layout kept with it.
#include "Check.h"
#include "Core/ProjectIO.h"
#include "Core/SampleCollections.h"

using namespace lb;
using namespace lbtest;

TEST ("samples: collections, as many as wanted, a sample in any of them")
{
    SampleCollections s;
    CHECK (s.make ("Kicks") && s.make ("Dark") && ! s.make ("Kicks") && ! s.make ("  "));
    for (int i = 0; i < 50; ++i) CHECK (s.make ("Set " + juce::String (i)));      // not seven, nor any number
    s.add ("Kicks", "C:/a.wav");
    s.add ("Dark", "C:/a.wav");
    s.add ("Dark", "C:/b.wav");
    s.add (SampleCollections::kFavourites, "C:/b.wav");      // made when it is not there
    CHECK (s.has (SampleCollections::kFavourites));
    CHECK ((s.of ("C:/a.wav") == std::vector<juce::String> { "Kicks", "Dark" }));
    CHECK (s.members ("Dark") != nullptr && s.members ("Dark")->size() == 2);
    CHECK (! s.toggle ("Dark", "C:/b.wav") && s.toggle ("Dark", "C:/b.wav"));
    CHECK (s.rename ("Dark", "Darker") && ! s.rename ("Darker", "Kicks") && s.contains ("Darker", "C:/b.wav"));
    // as text and back: the same, names with odd characters made safe
    s.add ("Tab\tin\nname", "C:/c.wav");
    const auto back = SampleCollections::fromText (s.toText());
    CHECK (back.names() == s.names());
    for (auto& n : s.names()) CHECK (*back.members (n) == *s.members (n));
    CHECK (back.has ("Tab in name"));
    CHECK (s.remove ("Kicks") && ! s.has ("Kicks") && s.of ("C:/a.wav") == std::vector<juce::String> { "Darker" });
    CHECK (SampleCollections::fromText ("\tC:/orphan.wav\n\n").names().empty());
}

TEST ("samples: a loop stretched to the song's tempo keeps its pitch")
{
    auto a = std::make_shared<AudioAsset>();
    const int n = 48000 * 4;      // eight beats at 120
    a->audio.setSize (2, n);
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c) a->audio.setSample (c, i, 0.4f * (float) std::sin (i * 440 * 6.283185307 / 48000));
    const AssetPtr asset = a;
    const auto slow = stretchedTo (asset, 120, 90);
    CHECK (slow != nullptr);
    if (slow == nullptr) return;
    CHECK_NEAR ((double) slow->length(), n * 120.0 / 90.0, 2);      // eight beats at 90
    CHECK_NEAR (slow->bpm, 90.0, 0);
    // still 440: count the times it crosses zero going up, in a second from the middle
    int ups = 0;
    const auto* x = slow->audio.getReadPointer (0);
    for (int i = 48000; i < 96000; ++i) ups += x[i - 1] < 0 && x[i] >= 0;
    CHECK (ups >= 436 && ups <= 444);
    CHECK_NEAR (slow->audio.getMagnitude (0, 48000, 48000), 0.4, 0.05);
    CHECK (stretchedTo (asset, 0, 90) == nullptr);
    CHECK (stretchedTo (asset, 120, 90, 2) == nullptr);      // longer than allowed
}

TEST ("layout: where the windows were is kept with the song")
{
    auto p = Project::blank();
    p.layout = { { "Main", "Rack", 10, 20, 1400, 860 }, { "Mixer", {}, 1930, 40, 1200, 700 }, { "Browser", {}, -900, 100, 400, 800 } };
    const auto t = toText (p);
    const auto r = fromText ({ t.toRawUTF8(), t.getNumBytesAsUTF8() });
    CHECK (r.ok && r.project.layout == p.layout);
    auto bad = p;
    for (int i = 0; i < 50; ++i) bad.layout.push_back ({ "X", {}, 0, 0, -5, 999999 });
    validate (bad);
    CHECK (bad.layout.size() == 32 && bad.layout.back().w == 0 && bad.layout.back().h == 100000);
}
