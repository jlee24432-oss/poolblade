// The Mixer's Check tab: how loud, how wide and how balanced the song is, against a song that sounds as it should.
#include "App/DeckBooth.h"
#include "App/Pages.h"
#include "Engine/Loudness.h"
#include <thread>

namespace lb
{
std::function<void (const juce::File&)> onReference;

namespace
{
class CheckPanel final : public juce::Component, public DropHints, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget, private juce::Timer
{
public:
    explicit CheckPanel (Studio& s) : studio (s)
    {
        const auto button = [this] (juce::TextButton& b, const juce::String& tip, std::function<void()> f)
        {
            b.setTooltip (tip);
            b.onClick = std::move (f);
            addAndMakeVisible (b);
        };
        button (choose, "A finished song that sounds as yours should. Drop one here, or send one from CD Blade", [this] { pick(); });
        button (hear, "Switches between your song and the reference, at the same loudness", [this] { swap(); });
        button (again, "Forgets what was measured and begins anew", [this] { meter.reset(); });
        button (none, "Takes the reference away",
                [this]
                {
                    stopReference();
                    reference = nullptr;
                    name = {};
                });
        onReference = [safe = juce::Component::SafePointer<CheckPanel> (this)] (const juce::File& f)
        {
            if (safe != nullptr) safe->load (f);
        };
        setTitle ("Check my mix");
        startTimerHz (20);
    }
    ~CheckPanel() override
    {
        stopTimer();
        onReference = nullptr;
        studio.audio.mixTap.stop();
        if (playing) studio.audio.preview (nullptr, 0);
        if (worker.joinable()) worker.join();
    }
    void visibilityChanged() override
    {
        if (isVisible() && ! studio.audio.mixTap.isOn())
        {
            studio.audio.mixTap.start();
            taken = 0;
        }
        if (! isVisible())
        {
            studio.audio.mixTap.stop();
            stopReference();
        }
    }
    void load (const juce::File& f)
    {
        if (busy)
        {
            studio.toast ("Still listening to " + name);
            return;
        }
        if (worker.joinable()) worker.join();
        stopReference();
        reference = nullptr;
        name = f.getFileNameWithoutExtension();
        busy = true;
        const double rate = studio.engine.getRate();
        worker = std::thread (
            [this, f, rate]
            {
                juce::AudioFormatManager fm;
                fm.registerBasicFormats();
                const auto a = AssetPool::decode (fm, f, rate, (juce::int64) (rate * 60 * 15));
                freshSound = nullptr;
                fresh = {};
                if (a != nullptr && ! a->stream && a->audio.getNumSamples() > rate)
                {
                    fresh = hearMix (*a);
                    // its loudest half minute, to compare with
                    auto part = std::make_shared<AudioAsset>();
                    part->file = a->file;
                    part->rate = rate;
                    const int from = (int) (fresh.loudest * rate), n = std::min ((int) (rate * 30), a->audio.getNumSamples() - from);
                    part->audio.setSize (2, n);
                    for (int c = 0; c < 2; ++c) part->audio.copyFrom (c, 0, a->audio, c, from, n);
                    freshSound = part;
                }
                done = true;
            });
        repaint();
    }
    bool isBusy() const { return busy; }
    bool hasReference() const { return reference != nullptr; }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        auto top = r.removeFromTop (34);
        fitRow (top, { { &choose, 140 }, { &hear, 150 }, { &none, 70 } }, { { &again, 110 } });
        words = r.removeFromRight (r.getWidth() * 42 / 100).reduced (8, 4);
        numbers = r.removeFromLeft (std::min (220, r.getWidth() * 2 / 5));
        graph = r.reduced (8, 4);
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 8);
        const std::pair<const char*, juce::String> n[] = { { "Now", lufs (meter.momentary()) },
                                                           { "Last 3 seconds", lufs (meter.shortTerm()) },
                                                           { "Whole", lufs (meter.integrated()) },
                                                           { "Peak", meter.seconds() > 0.2 ? juce::String (meter.peakDb(), 1) + " dB" : juce::String ("-") },
                                                           { "Width",
                                                             meter.seconds() > 0.2 ? juce::String (juce::roundToInt ((1 - meter.correlation()) * 100)) + "%" : juce::String ("-") },
                                                           { "Reference", reference != nullptr ? lufs (reference->lufs) : juce::String ("-") } };
        auto r = numbers;
        const int h = std::min (28, r.getHeight() / 6);
        for (auto& [k, v] : n)
        {
            auto line = r.removeFromTop (h);
            g.setColour (col::textSoft);
            g.setFont (uiFont (13));
            g.drawFittedText (k, line.removeFromLeft (line.getWidth() / 2), juce::Justification::centredLeft, 1, 0.7f);
            g.setColour (col::text);
            g.setFont (uiFont (17, true));
            g.drawFittedText (v, line, juce::Justification::centredLeft, 1, 0.7f);
        }
        // where the sound is
        g.setColour (col::themed (0xff05080d));
        g.fillRect (graph);
        const auto mine = meter.bands();
        const bool heard = meter.seconds() > 1 && meter.integrated() > -60;
        const float w = (float) graph.getWidth() / kMixBands;
        for (int i = 0; i < kMixBands; ++i)
        {
            auto c = juce::Rectangle<float> ((float) graph.getX() + w * (float) i, (float) graph.getY(), w, (float) graph.getHeight()).reduced (3, 2);
            const auto label = c.removeFromBottom (15);
            g.setColour (col::textSoft);
            g.setFont (uiFont (11));
            g.drawFittedText (mixBandName (i), label.toNearestInt(), juce::Justification::centred, 1, 0.5f);
            const auto bar = [&] (float db, juce::Colour colour, float from, float to)
            {
                const float f = juce::jlimit (0.0f, 1.0f, (db + 40) / 40);
                g.setColour (colour);
                g.fillRect (c.getX() + c.getWidth() * from, c.getBottom() - c.getHeight() * f, c.getWidth() * (to - from), c.getHeight() * f);
            };
            if (heard) bar (mine[(size_t) i], col::greenLight, 0, reference != nullptr ? 0.5f : 1.0f);
            if (reference != nullptr) bar (reference->bands[(size_t) i], col::themed (0xffff5ac8).withAlpha (0.8f), 0.52f, 1);
        }
        g.setColour (col::text);
        g.setFont (uiFont (14, true));
        auto t = words;
        g.drawFittedText (busy                   ? "Listening to " + name + "..."
                          : playing              ? "You hear: " + name
                          : reference != nullptr ? "Against " + name
                                                 : juce::String ("What stands out"),
                          t.removeFromTop (22), juce::Justification::centredLeft, 1, 0.7f);
        g.setFont (uiFont (14));
        for (auto& line : advice)
        {
            if (t.getHeight() < 20) break;
            g.setColour (col::greenLight);
            g.fillEllipse ((float) t.getX(), (float) t.getY() + 8, 6, 6);
            g.setColour (col::text);
            const int rows = juce::jlimit (1, 3, 1 + (int) (juce::GlyphArrangement::getStringWidth (uiFont (14), line) / (float) std::max (60, t.getWidth() - 16)));
            g.drawFittedText (line, t.removeFromTop (rows * 19 + 3).withTrimmedLeft (14), juce::Justification::topLeft, rows, 0.8f);
        }
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override { return f.size() == 1 && isSoundFile (f[0]); }
    void filesDropped (const juce::StringArray& f, int, int) override { load (juce::File (f[0])); }
    bool isInterestedInDragSource (const SourceDetails& d) override { return isDrop (d.description, "file clip slot"); }
    void itemDropped (const SourceDetails& d) override
    {
        const auto f = readDrop (studio, d.description).files;
        if (! f.isEmpty()) load (juce::File (f[0]));
    }
    juce::String dropHint (const juce::String& what, juce::Point<int>) override
    {
        return readDrop (studio, what).files.isEmpty() ? juce::String() : juce::String ("Compare my mix with it");
    }
    LoudnessMeter meter;      // for tests

private:
    static juce::String lufs (double v) { return v > -70 ? juce::String (v, 1) + " LUFS" : juce::String ("-"); }
    void pick()
    {
        juce::PopupMenu m;
        m.addItem (1, "A file...");
        for (int d = 0; d < kDecks; ++d)
            if (studio.booth->decks.track (d) != nullptr) m.addItem (2 + d, "The song on deck " + juce::String (d == 0 ? "A" : "B") + ": " + studio.booth->on (d).name());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (choose).withDeletionCheck (*this),
                         [this] (int r)
                         {
                             if (r == 2 || r == 3) load (juce::File (studio.booth->on (r - 2).path));
                             if (r != 1) return;
                             chooser = std::make_unique<juce::FileChooser> ("A finished song to compare with", juce::File(), "*.wav;*.mp3;*.flac;*.aif;*.aiff;*.m4a;*.ogg");
                             chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                                   [safe = juce::Component::SafePointer<CheckPanel> (this)] (const juce::FileChooser& c)
                                                   {
                                                       if (safe != nullptr && c.getResult().existsAsFile()) safe->load (c.getResult());
                                                   });
                         });
    }
    void stopReference()
    {
        if (! playing) return;
        playing = false;
        studio.audio.preview (nullptr, 0);
    }
    void swap()
    {
        if (reference == nullptr || sound == nullptr) return;
        if (playing)
        {
            stopReference();
            if (wasPlaying && ! studio.engine.isPlaying()) studio.togglePlay();
            return;
        }
        if (studio.isRecording())
        {
            studio.toast ("Something is being recorded. Stop that first");
            return;
        }
        wasPlaying = studio.engine.isPlaying();
        if (wasPlaying) studio.stop();
        // as loud as your song; never louder than it is
        const double mine = meter.integrated();
        const double gain = mine > -60 ? juce::jlimit (-30.0, 0.0, mine - reference->lufs) : -9.0;
        studio.audio.preview (sound, (float) std::pow (10.0, gain / 20));
        playing = true;
        until = juce::Time::getMillisecondCounter() + (juce::uint32) (sound->seconds() * 1000);
    }
    void timerCallback() override
    {
        if (done.exchange (false))
        {
            if (worker.joinable()) worker.join();
            busy = false;
            sound = freshSound;
            reference = sound != nullptr ? std::make_unique<MixFactsHeard> (fresh) : nullptr;
            if (sound == nullptr) studio.toast (name + " could not be read", true);
        }
        if (playing && juce::Time::getMillisecondCounter() > until) stopReference();
        const double rate = studio.engine.getRate();
        if (rate != metered)
        {
            metered = rate;
            meter.prepare (rate);
        }
        auto& tap = studio.audio.mixTap;
        if (tap.isOn() && isVisible())
        {
            const auto end = tap.heard();
            if (end < taken) taken = 0;
            // only while the song plays: silence says nothing
            const auto n = (int) std::min<juce::int64> (end - taken, (juce::int64) (rate * 2));
            if (n > 0 && studio.engine.isPlaying() && ! playing)
            {
                const auto x = tap.last (n);
                if (x.getNumSamples() > 0) meter.add (x.getReadPointer (0), x.getReadPointer (1), x.getNumSamples());
            }
            taken = end;
        }
        hear.setEnabled (reference != nullptr);
        none.setEnabled (reference != nullptr);
        hear.setButtonText (playing ? "Back to my song" : "Hear the reference");
        hear.setToggleState (playing, juce::dontSendNotification);
        if (! isShowing()) return;
        if (++ticks % 10 == 0)
        {
            MixFactsHeard m;
            m.lufs = meter.seconds() > 3 ? meter.integrated() : -100;
            m.peak = meter.peakDb();
            m.width = meter.correlation();
            m.lowWidth = meter.lowCorrelation();
            m.bands = meter.bands();
            advice = mixAdvice (m, reference.get());
        }
        repaint();
    }
    Studio& studio;
    juce::TextButton choose { "Reference song..." }, hear { "Hear the reference" }, again { "Measure again" }, none { "None" };
    juce::Rectangle<int> numbers, graph, words;
    juce::StringArray advice;
    std::unique_ptr<MixFactsHeard> reference;
    AssetPtr sound, freshSound;
    MixFactsHeard fresh;
    juce::String name;
    std::thread worker;
    std::atomic<bool> done { false };
    bool busy = false, playing = false, wasPlaying = false;
    juce::uint32 until = 0;
    juce::int64 taken = 0;
    double metered = 0;
    int ticks = 0;
    std::unique_ptr<juce::FileChooser> chooser;
};
}

std::unique_ptr<juce::Component> makeCheckPanel (Studio& s)
{
    return std::make_unique<CheckPanel> (s);
}
}
