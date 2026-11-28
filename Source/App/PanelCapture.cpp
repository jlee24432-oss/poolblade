// The Sampler's ear: hears what a browser or any other program plays, and cuts bars out of it.
#include "App/Studio.h"
#include "App/Pages.h"
#include "Engine/Chop.h"
#include "Host/Loopback.h"

namespace lb
{
namespace
{
// Where the sound comes from: other programs, Loopblade itself, or the inputs of the sound card.
class Ear
{
public:
    explicit Ear (Studio& s) : studio (s) {}
    int source = 0;
    bool isOn() const { return source == 0 ? loop.isOn() : on; }
    juce::String start()
    {
        if (source == 0) return loop.start();
        if (source == 2 && studio.audio.inputCount() == 0) return "There is no input. Choose one in Settings or in the Record section";
        tap().start();
        taken = tap().heard();
        on = true;
        return {};
    }
    void stop()
    {
        if (source == 0)
            loop.stop();
        else if (on)
            tap().stop();
        on = false;
    }
    SoundMemory& memory() { return source == 0 ? loop.memory : own; }
    const SoundMemory& memory() const { return source == 0 ? loop.memory : own; }
    // what came since, at the rate the memory keeps
    void pump()
    {
        if (source == 0 || ! on) return;
        const auto end = tap().heard();
        const auto n = (int) std::min<juce::int64> (end - taken, (juce::int64) SoundTap::kSize / 4);
        if (n <= 0) return;
        const auto x = tap().last ((int) (end - taken > n ? n : end - taken));
        taken = end;
        const double from = std::max (8000.0, studio.engine.getRate()), step = from / SoundMemory::kRate;
        std::vector<float> inter;
        for (; place < x.getNumSamples() - 1; place += step)
        {
            const int i = (int) place;
            const auto f = (float) (place - i);
            for (int c = 0; c < 2; ++c) inter.push_back (x.getSample (c, i) + f * (x.getSample (c, i + 1) - x.getSample (c, i)));
        }
        place -= x.getNumSamples() - 1;
        if (! inter.empty()) own.add (inter.data(), (int) inter.size() / 2);
    }
    Loopback loop;

private:
    SoundTap& tap() { return source == 1 ? studio.audio.captureTap : studio.audio.inputTap; }
    Studio& studio;
    SoundMemory own;
    juce::int64 taken = 0;
    double place = 0;
    bool on = false;
};

class CapturePanel final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    CapturePanel (Studio& s, std::function<void (juce::File)> f) : studio (s), onFile (std::move (f)), ear (s)
    {
        source.addItemList ({ "Other programs", "Loopblade itself", "Microphone or input" }, 1);
        source.setSelectedId (1, juce::dontSendNotification);
        source.setTitle ("Sample from");
        source.setTooltip ("Where the sound comes from: a browser or any other program, what Loopblade plays (to resample your own song), or a microphone");
        source.onChange = [this]
        {
            const bool was = ear.isOn();
            if (was)
            {
                finish();
                ear.stop();
            }
            ear.source = source.getSelectedId() - 1;
            if (was)
                if (const auto e = ear.start(); e.isNotEmpty()) studio.toast (e, true);
        };
        addAndMakeVisible (source);
        const auto add = [this] (juce::TextButton& b, const juce::String& tip, std::function<void()> go)
        {
            b.setTooltip (tip);
            b.onClick = std::move (go);
            addAndMakeVisible (b);
        };
        add (listen, "Hears everything this computer plays except Loopblade: YouTube in a browser, a player, a game. Nothing is sent anywhere",
             [this]
             {
                 if (ear.isOn())
                 {
                     finish();
                     ear.stop();
                 }
                 else if (const auto e = ear.start(); e.isNotEmpty())
                     studio.toast (e, true);
             });
        add (record, "Records from now until you press it again", [this] { recording() ? finish() : begin(); });
        add (grab, "Takes the part you dragged over in the picture", [this] { take (selFrom, selTo); });
        add (hear, "Plays the part you dragged over", [this] { hearPart(); });
        add (clear, "Forgets what was heard",
             [this]
             {
                 ear.memory().clear();
                 selFrom = selTo = 0;
             });
        static constexpr int bars[] = { 1, 2, 4, 8, 16 };
        for (int i = 0; i < 5; ++i)
        {
            const int n = bars[i];
            last[i].setButtonText ("Last " + juce::String (n) + (n == 1 ? " bar" : " bars"));
            add (last[i], "Takes the last " + juce::String (n) + (n == 1 ? " bar" : " bars") + " that were heard, at the tempo below", [this, n] { takeBars (n); });
        }
        tempo.setTitle ("Tempo of what is heard");
        tempo.setSliderStyle (juce::Slider::IncDecButtons);
        tempo.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 64, 28);
        tempo.setRange (50, 220, 0.1);
        tempo.setValue (studio.doc.get().bpm, juce::dontSendNotification);
        tempo.setTooltip ("The tempo bars are counted by");
        addAndMakeVisible (tempo);
        add (detect, "Finds the tempo of what was heard in the last twenty seconds", [this] { findTempo(); });
        add (mine, "Uses your song's tempo", [this] { tempo.setValue (studio.doc.get().bpm); });
        byItself.setButtonText ("Record by itself: starts with the sound, stops after two quiet seconds");
        byItself.setTooltip ("Each time something plays, it becomes a recording of its own");
        addAndMakeVisible (byItself);
        toLane.setButtonText ("Also put it in the playlist");
        toLane.setTooltip ("On the selected lane, at the playhead");
        addAndMakeVisible (toLane);
        setTooltip ("What was heard, newest at the right. Drag over a part to choose it");
        startTimerHz (20);
    }
    ~CapturePanel() override { ear.stop(); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 6);
        auto top = r.removeFromTop (34);
        source.setBounds (top.removeFromLeft (170).reduced (1));
        listen.setBounds (top.removeFromLeft (100).reduced (1));
        meter = top.removeFromLeft (110).reduced (6, 9);
        record.setBounds (top.removeFromRight (100).reduced (1));
        clear.setBounds (top.removeFromRight (64).reduced (1));
        words = top;
        auto low = r.removeFromBottom (28);
        byItself.setBounds (low.removeFromLeft (low.getWidth() * 2 / 3));
        toLane.setBounds (low);
        auto b = r.removeFromBottom (32);
        const int w = b.getWidth() / 9;
        for (auto& x : last) x.setBounds (b.removeFromLeft (w).reduced (1));
        hear.setBounds (b.removeFromRight (w * 3 / 4).reduced (1));
        grab.setBounds (b.removeFromRight (w * 3 / 4).reduced (1));
        mine.setBounds (b.removeFromRight (w * 3 / 4).reduced (1));
        detect.setBounds (b.removeFromRight (w * 3 / 4).reduced (1));
        tempo.setBounds (b.reduced (1));
        wave = r.reduced (0, 4);
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 8);
        g.setColour (col::black.withAlpha (0.6f));
        g.fillRect (meter);
        g.setColour (level > 0.98f ? col::bad : col::greenLight);
        g.fillRect (meter.withWidth ((int) ((float) meter.getWidth() * gainToFader (std::min (1.0f, level)))));
        g.setColour (col::text);
        g.setFont (uiFont (14));
        const double kept = (double) (ear.memory().end() - ear.memory().start()) / SoundMemory::kRate;
        juce::String t = ear.isOn() ? (recording() ? "Recording " + juce::String ((double) (ear.memory().end() - from) / SoundMemory::kRate, 1) + " s"
                                                   : juce::String (ear.source == 0   ? "Hearing other programs"
                                                                   : ear.source == 1 ? "Hearing Loopblade"
                                                                                     : "Hearing the input") +
                                                         ". The last " + juce::String (juce::roundToInt (kept)) + " s are kept")
                                    : juce::String ((ear.source == 0   ? "Press Listen, then play something in your browser"
                                                     : ear.source == 1 ? "Press Listen, then play your song: what comes out is kept"
                                                                       : "Press Listen, then play or sing"));
        if (selTo > selFrom)
            t << ".  Chosen: " << juce::String ((double) (selTo - selFrom) / SoundMemory::kRate, 2) << " s, " << juce::String (barsOf (selTo - selFrom), 2) << " bars";
        g.drawFittedText (t, words, juce::Justification::centredLeft, 1, 0.75f);
        g.setColour (col::themed (0xff05080d));
        g.fillRect (wave);
        std::vector<float> p;
        const auto e = ear.memory().end(), s = e - kShown;
        ear.memory().peaks (s, e, p, wave.getWidth());
        for (int x = 0; x < wave.getWidth(); ++x)
        {
            const auto at = s + (juce::int64) x * kShown / std::max (1, wave.getWidth());
            const bool in = at >= selFrom && at < selTo, rec = recording() && at >= from;
            g.setColour (in ? col::white : rec ? col::bad : col::greenLight);
            const float lo = p[(size_t) x * 2], hi = p[(size_t) x * 2 + 1], mid = (float) wave.getCentreY(), h = (float) wave.getHeight() * 0.46f;
            g.fillRect ((float) (wave.getX() + x), mid - hi * h, 1.0f, std::max (1.0f, (hi - lo) * h));
        }
        if (selTo > selFrom)
        {
            g.setColour (col::warn.withAlpha (0.25f));
            g.fillRect (juce::Rectangle<int>::leftTopRightBottom (xOf (selFrom), wave.getY(), xOf (selTo), wave.getBottom()).getIntersection (wave));
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = wave.contains (e.getPosition());
        if (! dragging) return;
        anchor = frameAt (e.x);
        selFrom = selTo = 0;
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging) return;
        const auto now = frameAt (e.x);
        selFrom = std::min (anchor, now);
        selTo = std::max (anchor, now);
        repaint();
    }
    // for tests
    SoundMemory& memory() { return ear.memory(); }

private:
    static constexpr juce::int64 kShown = SoundMemory::kRate * 30;
    double barFrames() const { return studio.doc.get().beatsPerBar * 60.0 / tempo.getValue() * SoundMemory::kRate; }
    double barsOf (juce::int64 n) const { return (double) n / barFrames(); }
    juce::int64 frameAt (int x) const
    {
        const auto e = ear.memory().end();
        return juce::jlimit (ear.memory().start(), e, e - kShown + (juce::int64) (x - wave.getX()) * kShown / std::max (1, wave.getWidth()));
    }
    int xOf (juce::int64 f) const { return wave.getX() + (int) ((f - (ear.memory().end() - kShown)) * wave.getWidth() / kShown); }
    bool recording() const { return from >= 0; }
    void begin()
    {
        if (! ear.isOn())
            if (const auto e = ear.start(); e.isNotEmpty())
            {
                studio.toast (e, true);
                return;
            }
        from = ear.memory().end();
    }
    void finish()
    {
        if (! recording()) return;
        const auto f = std::exchange (from, -1);
        take (f, ear.memory().end());
    }
    void takeBars (int n)
    {
        const auto e = ear.memory().end();
        const auto len = (juce::int64) std::llround (barFrames() * n);
        if (e - ear.memory().start() < len)
        {
            studio.toast ("Not that much has been heard yet");
            return;
        }
        take (e - len, e);
    }
    void take (juce::int64 a, juce::int64 b)
    {
        auto x = ear.memory().get (a, b);
        // silence before the sound is not wanted; bars keep their length
        if (x.getNumSamples() < SoundMemory::kRate / 20 || x.getMagnitude (0, x.getNumSamples()) < 0.0005f)
        {
            studio.toast ("There is nothing to hear in that part");
            return;
        }
        const auto folder = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Loopblade").getChildFile ("Captures");
        folder.createDirectory();
        const int fade = std::min (96, x.getNumSamples() / 4);
        x.applyGainRamp (0, fade, 0, 1);
        x.applyGainRamp (x.getNumSamples() - fade, fade, 1, 0);
        const auto f = folder.getNonexistentChildFile ("Capture " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S"), ".wav");
        if (const auto r = writeAudio (x, SoundMemory::kRate, f, ExportOptions::Format::wav24); r.failed())
        {
            studio.toast (r.getErrorMessage(), true);
            return;
        }
        if (toLane.getToggleState())
        {
            const auto* l = studio.doc.get().lane (studio.lane);
            if (l == nullptr && ! studio.doc.get().lanes.empty()) l = &studio.doc.get().lanes.front();
            if (l != nullptr) studio.addAudioClip (l->id, playheadBar (studio), f);
        }
        studio.toast ("Kept as " + f.getFileNameWithoutExtension());
        if (onFile) onFile (f);
    }
    void hearPart()
    {
        if (selTo <= selFrom)
        {
            studio.toast ("Drag over a part of the picture first");
            return;
        }
        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("loopblade-hear", ".wav");
        if (writeAudio (ear.memory().get (selFrom, selTo), SoundMemory::kRate, f, ExportOptions::Format::wav24).wasOk()) studio.preview (f);
    }
    void findTempo()
    {
        const auto e = ear.memory().end();
        const auto x = ear.memory().get (e - SoundMemory::kRate * 20, e);
        const double b = x.getNumSamples() > SoundMemory::kRate * 5 ? AssetPool::guessBpm (x, SoundMemory::kRate) : 0;
        if (b > 0)
            tempo.setValue (b);
        else
            studio.toast ("No clear beat yet. Let it play for a few more seconds");
    }
    void timerCallback() override
    {
        ear.pump();
        level = std::max (ear.memory().takePeak(), level * 0.85f);
        if (byItself.getToggleState() && ear.isOn())
        {
            const bool sounding = ear.memory().quietFor() < SoundMemory::kRate / 5;
            if (! recording() && sounding) from = std::max (ear.memory().start(), ear.memory().end() - SoundMemory::kRate / 4);
            if (recording() && ear.memory().quietFor() > SoundMemory::kRate * 2)
            {
                const auto f = std::exchange (from, -1);
                take (f, ear.memory().end() - SoundMemory::kRate * 3 / 2);
            }
        }
        // no longer than is kept
        if (recording() && from <= ear.memory().start() + SoundMemory::kRate) finish();
        listen.setButtonText (ear.isOn() ? "Listening" : "Listen");
        listen.setToggleState (ear.isOn(), juce::dontSendNotification);
        record.setButtonText (recording() ? "Stop" : "Record");
        record.setToggleState (recording(), juce::dontSendNotification);
        grab.setEnabled (selTo > selFrom);
        hear.setEnabled (selTo > selFrom);
        if (isShowing()) repaint();
    }
    Studio& studio;
    std::function<void (juce::File)> onFile;
    Ear ear;
    juce::ComboBox source;
    juce::TextButton listen { "Listen" }, record { "Record" }, grab { "Take" }, hear { "Hear" }, clear { "Clear" }, last[5], detect { "Detect" }, mine { "Song" };
    juce::ToggleButton byItself, toLane;
    juce::Slider tempo;
    juce::Rectangle<int> meter, words, wave;
    juce::int64 from = -1, selFrom = 0, selTo = 0, anchor = 0;
    bool dragging = false;
    float level = 0;
};
}

std::unique_ptr<juce::Component> makeCapturePanel (Studio& s, std::function<void (juce::File)> f)
{
    return std::make_unique<CapturePanel> (s, std::move (f));
}
}
