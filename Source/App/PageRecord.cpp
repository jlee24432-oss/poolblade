// The recording section: real instruments and voices, through the sound card.
#include "App/Pages.h"
#include "Core/InputKind.h"
#include "Engine/Transcribe.h"
#include <deque>

namespace lb
{
namespace
{
// Stereo 1+2 is 0, a single input its number, a pair from input n is -n.
juce::StringArray inputNames (int channels)
{
    juce::StringArray s;
    for (int c = 1; c <= channels; ++c) s.add ("Input " + juce::String (c));
    return s;
}

// One lane that can be recorded on.
class RecordRow final : public juce::Component, public DropHints, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget
{
public:
    RecordRow (Studio& s, Shell& sh, Id l) : id (l), studio (s), shell (sh)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &arm, &name, &input, &monitor, &gain, &sound }) addAndMakeVisible (c);
        arm.setColour (juce::TextButton::buttonOnColourId, col::bad);
        arm.setTooltip ("Record on this one. Several can be armed at once, each with an input of its own");
        arm.onClick = [this] { studio.armLane (id); };
        name.setTooltip ("Choose this lane; again to rename it");
        name.onClick = [this]
        {
            // the first click chooses it
            if (studio.lane != id)
            {
                studio.lane = id;
                if (const auto* x = studio.doc.get().lane (id)) studio.selectTrack (x->track);
                studio.changed();
                return;
            }
            const auto* l = studio.doc.get().lane (id);
            shell.askText ("Name", l != nullptr ? l->name : juce::String(),
                           [this] (juce::String t)
                           {
                               edit ("Rename",
                                     [t] (Project& p, Lane& x)
                                     {
                                         x.name = t;
                                         if (auto* tr = p.track (x.track); tr != nullptr && x.track != 1) tr->name = t;
                                     });
                           });
        };
        input.setTitle ("Input");
        input.setTooltip ("Where its sound comes from");
        input.onChange = [this]
        {
            const int i = input.getSelectedId();
            if (i <= 0) return;
            edit ("Input", [v = i >= 2000 ? -(i - 2000) : i >= 1000 ? i - 1000 : 0] (Project&, Lane& x) { x.input = v; });
        };
        monitor.setTitle ("Hear it");
        monitor.setTooltip ("Hear yourself through the mixer track and its effects. Use headphones, or the microphone hears the speakers and howls");
        monitor.addItemList ({ "Not heard", "If armed", "Heard" }, 1);
        monitor.onChange = [this]
        {
            const int m = juce::jlimit (0, 2, monitor.getSelectedItemIndex());
            edit ("Monitoring", [m] (Project&, Lane& x) { x.monitor = m; });
            if (m > 0) studio.toast ("Use headphones: through speakers a microphone can howl");
        };
        gain.setTooltip ("How much louder or quieter it is recorded. Set the level on the sound card first");
        gain.onValueChange = [this] { edit ("Input gain", [v = (float) gain.getValue()] (Project&, Lane& x) { x.inputGain = v; }, "ig"); };
        gain.onDragEnd = [this] { studio.doc.endJoin(); };
        sound.setTooltip ("Its effects, in the mixer");
        sound.onClick = [this]
        {
            if (const auto* l = studio.doc.get().lane (id)) studio.selectTrack (l->track);
            shell.showPage ("Mixer");
        };
    }
    const Id id;
    bool isInterestedInDragSource (const SourceDetails& d) override { return isDrop (d.description, "file clip slot"); }
    juce::String dropHint (const juce::String& what, juce::Point<int>) override
    {
        const auto* l = studio.doc.get().lane (id);
        return l != nullptr && isDrop (what, "file clip slot") ? "Put on " + l->name + " at the playhead" : juce::String();
    }
    void itemDropped (const SourceDetails& d) override { dropOnLane (studio, readDrop (studio, d.description), id, playheadBar (studio)); }
    bool isInterestedInFileDrag (const juce::StringArray& f) override { return std::any_of (f.begin(), f.end(), [] (auto& x) { return isSoundFile (x); }); }
    void filesDropped (const juce::StringArray& f, int, int) override
    {
        Dropped d;
        for (auto& x : f)
            if (isSoundFile (x)) d.files.add (x);
        dropOnLane (studio, d, id, playheadBar (studio));
    }
    void show()
    {
        const auto* l = studio.doc.get().lane (id);
        if (l == nullptr) return;
        name.setButtonText (l->name);
        name.setToggleState (studio.lane == id, juce::dontSendNotification);
        arm.setToggleState (studio.isArmed (id), juce::dontSendNotification);
        gain.setValue (l->inputGain, juce::dontSendNotification);
        monitor.setSelectedItemIndex (l->monitor, juce::dontSendNotification);
        const int n = std::max ({ 2, studio.audio.inputCount(), std::abs (l->input) + (l->input < 0 ? 1 : 0) });
        if (n != shownInputs)
        {
            shownInputs = n;
            input.clear (juce::dontSendNotification);
            const auto names = inputNames (n);
            for (int c = 0; c < n; ++c) input.addItem (names[c], 1001 + c);
            for (int c = 1; c + 1 <= n; c += 2) input.addItem ("Inputs " + juce::String (c) + " + " + juce::String (c + 1), c == 1 ? 1 : 2000 + c);
        }
        input.setSelectedId (l->input == 0 ? 1 : l->input > 0 ? 1000 + l->input : 2000 - l->input, juce::dontSendNotification);
        repaint();
    }
    void tick()
    {
        const auto* l = studio.doc.get().lane (id);
        if (l == nullptr) return;
        const float g = juce::Decibels::decibelsToGain (l->inputGain);
        const auto peak = [&] (int c) { return studio.audio.channelPeak (c) * g; };
        const float now = l->input > 0 ? peak (l->input - 1) : std::max (peak (std::max (0, -l->input - 1)), peak (std::max (0, -l->input - 1) + 1));
        level = std::max (now, level * 0.86f);
        if (now >= 0.99f) clip = 45;
        if (clip > 0) --clip;
        repaint (meter);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (4, 5);
        arm.setBounds (r.removeFromLeft (40).reduced (1));
        const bool narrow = r.getWidth() < 440;
        if (narrow) meter = r.removeFromBottom (8).reduced (4, 1);
        const int w = r.getWidth();
        name.setBounds (r.removeFromLeft (w * (narrow ? 22 : 24) / 100).reduced (2, 1));
        input.setBounds (r.removeFromLeft (w * (narrow ? 25 : 20) / 100).reduced (2, 3));
        monitor.setBounds (r.removeFromLeft (w * (narrow ? 25 : 22) / 100).reduced (2, 3));
        gain.setBounds (r.removeFromLeft (40).withSizeKeepingCentre (34, 34));
        sound.setBounds (r.removeFromRight (64).reduced (2));
        if (! narrow) meter = r.reduced (6, 8);
    }
    void paint (juce::Graphics& g) override
    {
        const auto* l = studio.doc.get().lane (id);
        if (l == nullptr) return;
        drawGloss (g, getLocalBounds().toFloat().reduced (1), 7, studio.isArmed (id) ? col::bad.withMultipliedBrightness (0.35f) : col::panelLight.withMultipliedBrightness (0.6f),
                   false);
        g.setColour (col::themed (l->colour));
        g.fillRect (1, 8, 3, getHeight() - 16);
        g.setColour (col::black.withAlpha (0.7f));
        g.fillRect (meter);
        const float x = juce::jlimit (0.0f, 1.0f, 1 + juce::Decibels::gainToDecibels (level, -60.0f) / 60);
        juce::ColourGradient grad (col::green, (float) meter.getX(), 0, col::bad, (float) meter.getRight(), 0, false);
        grad.addColour (0.7, col::greenLight);
        grad.addColour (0.88, col::warn);
        g.setGradientFill (grad);
        g.fillRect (meter.toFloat().withWidth ((float) meter.getWidth() * x));
        if (clip > 0)
        {
            g.setColour (col::bad);
            g.fillRect (meter.getRight() - 4, meter.getY(), 4, meter.getHeight());
        }
    }

private:
    void edit (const char* what, const std::function<void (Project&, Lane&)>& f, const juce::String& join = {})
    {
        studio.doc.edit (
            what,
            [&] (Project& p)
            {
                if (auto* l = p.lane (id)) f (p, *l);
            },
            join.isEmpty() ? join : join + juce::String (id));
    }
    Studio& studio;
    Shell& shell;
    juce::TextButton arm { "R" }, name, sound { "Sound" };
    juce::ComboBox input, monitor;
    Knob gain { "Input gain", -24, 24, 0 };
    juce::Rectangle<int> meter;
    float level = 0;
    int clip = 0, shownInputs = 0;
};

class Tuner final : public juce::Component
{
public:
    explicit Tuner (Studio& s) : studio (s)
    {
        setTitle ("Tuner");
        setInfo (*this, "Tuner: play one string. Green is in tune; the number is how many hundredths of a semitone it is off.");
    }
    int channel = 0;
    void tick()
    {
        if (++wait % 3 != 0) return;
        float x[AudioHost::kTunerSize];
        studio.audio.tunerSamples (channel, x);
        const auto p = detectPitch (x, AudioHost::kTunerSize, studio.engine.getRate());
        if (p.key > 0)
        {
            // steady enough to read
            shown = std::abs (p.key - shown) < 0.8f ? shown + 0.4f * (p.key - shown) : p.key;
            hold = 12;
        }
        else if (hold > 0)
            --hold;
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 6);
        auto r = getLocalBounds().reduced (10, 6);
        const bool on = hold > 0;
        const int key = (int) std::lround (shown);
        const float cents = (shown - (float) key) * 100;
        const bool tuned = on && std::abs (cents) < 4;
        g.setColour (on ? (tuned ? col::greenLight : col::text) : col::textSoft);
        g.setFont (uiFont (std::min (38.0f, (float) r.getHeight() * 0.5f), true));
        g.drawText (on ? juce::MidiMessage::getMidiNoteName (key, true, true, 4) : juce::String ("--"), r.removeFromTop (r.getHeight() / 2), juce::Justification::centred);
        const auto scale = r.removeFromTop (18).toFloat();
        for (int c = -50; c <= 50; c += 10)
        {
            g.setColour (c == 0 ? col::greenLight : col::white.withAlpha (0.3f));
            g.fillRect (scale.getCentreX() + (float) c / 50 * scale.getWidth() / 2 - 0.5f, scale.getY() + (c == 0 ? 0.0f : 6.0f), c == 0 ? 2.0f : 1.0f,
                        scale.getHeight() - (c == 0 ? 0.0f : 6.0f));
        }
        if (on)
        {
            g.setColour (tuned ? col::greenLight : col::warn);
            g.fillRect (scale.getCentreX() + cents / 50 * scale.getWidth() / 2 - 2, scale.getY(), 4.0f, scale.getHeight());
        }
        g.setFont (uiFont (13));
        g.setColour (col::textSoft);
        g.drawText (on ? (tuned ? juce::String ("In tune") : juce::String (cents, 0) + (cents > 0 ? " sharp" : " flat"))
                       : juce::String ("Tuner, input " + juce::String (channel + 1)),
                    r, juce::Justification::centred);
    }
    void mouseDown (const juce::MouseEvent&) override
    {
        channel = (channel + 1) % std::max (1, studio.audio.inputCount());
        hold = 0;
        repaint();
    }

private:
    Studio& studio;
    float shown = 0;
    int hold = 0, wait = 0;
};

// The pedals and the amplifier of one lane, in order, with a footswitch each.
class PedalBoard final : public juce::Component
{
public:
    PedalBoard (Studio& s, Shell& sh) : studio (s), shell (sh)
    {
        addAndMakeVisible (add);
        add.setTooltip ("Another pedal, in front of the amplifier");
        add.onClick = [this]
        {
            juce::PopupMenu m;
            for (auto& k : allKinds())
                if (isPedal (k.kind)) m.addItem (1 + (int) k.kind, juce::String (k.name) + "   " + k.blurb);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (add),
                             [safe = juce::Component::SafePointer<PedalBoard> (this)] (int r)
                             {
                                 if (safe != nullptr && r > 0) safe->put ((DeviceKind) (r - 1));
                             });
        };
    }
    void refresh()
    {
        const auto* t = track();
        std::vector<Id> ids;
        if (t != nullptr)
            for (auto& d : t->fx) ids.push_back (d.id);
        if (ids != shown)
        {
            shown = ids;
            boxes.clear();
            for (Id id : ids)
            {
                auto b = std::make_unique<juce::TextButton> ("pedal");
                b->setTooltip ("Press to switch it on or off. Right-click for more; its knobs are below");
                auto* raw = b.get();
                b->onClick = [this, id, raw]
                {
                    if (chosen != id && ! juce::ModifierKeys::currentModifiers.isRightButtonDown())
                    {
                        // the first press shows its knobs, the next ones stamp on it
                        chosen = id;
                        refresh();
                        return;
                    }
                    if (juce::ModifierKeys::currentModifiers.isRightButtonDown())
                    {
                        menu (id, *raw);
                        return;
                    }
                    studio.doc.edit ("Pedal",
                                     [id] (Project& p)
                                     {
                                         if (auto* d = p.device (id)) d->bypass = ! d->bypass;
                                     });
                };
                addAndMakeVisible (*b);
                boxes.push_back (std::move (b));
            }
            if (std::find (ids.begin(), ids.end(), chosen) == ids.end()) chosen = ids.empty() ? 0 : ids.front();
        }
        for (size_t i = 0; i < boxes.size(); ++i)
            if (const auto* d = studio.doc.get().device (shown[i]))
            {
                boxes[i]->setButtonText (d->label());
                boxes[i]->setToggleState (! d->bypass, juce::dontSendNotification);
                boxes[i]->setColour (juce::TextButton::buttonOnColourId, colourOf (d->kind));
            }
        add.setEnabled (t != nullptr);
        if (panelFor != chosen)
        {
            panelFor = chosen;
            panel = chosen != 0 ? makeDevicePanel (studio, shell, chosen) : nullptr;
            if (panel) addAndMakeVisible (*panel);
        }
        resized();
        repaint();
    }
    void resized() override
    {
        auto r = getLocalBounds();
        add.setBounds (r.removeFromTop (32).removeFromLeft (110).reduced (2));
        const int cols = std::max (2, r.getWidth() / 96), w = r.getWidth() / cols, rows = ((int) boxes.size() + cols - 1) / cols,
                  h = juce::jlimit (34, 64, rows > 0 ? r.getHeight() / 2 / rows : 64);
        for (size_t i = 0; i < boxes.size(); ++i) boxes[i]->setBounds (juce::Rectangle<int> (r.getX() + (int) i % cols * w, r.getY() + (int) i / cols * h, w, h).reduced (3));
        r.removeFromTop (rows * h + 4);
        if (panel) panel->setBounds (r);
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (col::ink);
        g.setFont (uiFont (14, true));
        const auto* l = studio.doc.get().lane (studio.lane);
        g.drawFittedText (l != nullptr ? l->name : juce::String(), getLocalBounds().removeFromTop (32).withTrimmedLeft (120), juce::Justification::centredLeft, 1, 0.8f);
        if (! boxes.empty()) return;
        g.setColour (col::textSoft);
        g.setFont (uiFont (14));
        g.drawFittedText (track() != nullptr ? "No pedals yet. They go in front of the amplifier." : "Click the name of a lane that has a mixer track of its own.",
                          getLocalBounds().reduced (16), juce::Justification::centred, 3);
    }
    void put (DeviceKind k)
    {
        const auto* t = track();
        if (t == nullptr) return;
        studio.doc.edit ("Add pedal",
                         [&, id = t->id] (Project& p)
                         {
                             auto d = p.makeDevice (k);
                             chosen = d.id;
                             auto& fx = p.track (id)->fx;
                             // in front of the amplifier, behind the other pedals
                             auto it = std::find_if (fx.begin(), fx.end(), [] (auto& x) { return x.kind == DeviceKind::amp; });
                             if (it == fx.end()) it = std::find_if (fx.begin(), fx.end(), [] (auto& x) { return ! isPedal (x.kind); });
                             fx.insert (it, d);
                         });
        refresh();
    }

private:
    static juce::Colour colourOf (DeviceKind k)
    {
        static const juce::uint32 c[] = { 0xff9dff00, 0xffff6a00, 0xffff2e97, 0xff00b8ff, 0xff8b5cff, 0xff00e0d0, 0xffb14cff, 0xffffb000, 0xff00ffa3, 0xffff3b4e };
        return (isPedal (k) ? col::themed (c[(int) k - (int) DeviceKind::overdrive]) : col::green).withMultipliedBrightness (0.6f);
    }
    // only a track of its own: the master's effects are not a pedalboard
    const MixTrack* track() const
    {
        const auto* l = studio.doc.get().lane (studio.lane);
        return l != nullptr && l->track != 1 ? studio.doc.get().track (l->track) : nullptr;
    }
    void menu (Id id, juce::Component& near_)
    {
        juce::PopupMenu m;
        m.addItem (1, "Earlier");
        m.addItem (2, "Later");
        m.addItem (3, "Remove");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near_),
                         [safe = juce::Component::SafePointer<PedalBoard> (this), id] (int r)
                         {
                             if (safe == nullptr || r == 0) return;
                             if (r == 3)
                             {
                                 safe->studio.removeDevice (id);
                                 return;
                             }
                             safe->studio.doc.edit ("Move pedal",
                                                    [id, by = r == 1 ? -1 : 1] (Project& p)
                                                    {
                                                        for (auto& t : p.tracks)
                                                            for (int i = 0; i < (int) t.fx.size(); ++i)
                                                                if (t.fx[(size_t) i].id == id)
                                                                {
                                                                    if (const int j = i + by; j >= 0 && j < (int) t.fx.size()) std::swap (t.fx[(size_t) i], t.fx[(size_t) j]);
                                                                    return;
                                                                }
                                                    });
                         });
    }
    Studio& studio;
    Shell& shell;
    juce::TextButton add { "+ Pedal" };
    std::vector<std::unique_ptr<juce::TextButton>> boxes;
    std::vector<Id> shown;
    Id chosen = 0, panelFor = 0;
    std::unique_ptr<juce::Component> panel;
};

// How it is plugged in: what there is, what it is good for, and whether it is loud enough.
class ConnectPanel final : public juce::Component, private juce::ListBoxModel
{
public:
    ConnectPanel (Studio& s, Shell& sh, bool v) : studio (s), shell (sh), voice (v)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &list, &again, &use, &check, &quick, &offset }) addAndMakeVisible (c);
        list.setModel (this);
        list.setRowHeight (40);
        list.setTitle ("Inputs");
        list.getProperties().set ("nav", true);
        setInfo (list, "Everything Windows can record from. Green is made for it, orange will do, red is not for recording.");
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        again.setTooltip ("Look again, after something was plugged in");
        again.onClick = [this] { look(); };
        use.setTooltip ("Record through the chosen input");
        use.onClick = [this]
        {
            const int i = list.getSelectedRow();
            if (i < 0 || i >= (int) inputs.size()) return;
            if (const auto e = studio.audio.useInput (inputs[(size_t) i]); e.isNotEmpty())
                studio.toast (e, true);
            else
                studio.toast (inputs[(size_t) i].name + " is in use");
            studio.changed();
            repaint();
        };
        check.setTooltip ("Play or sing as loud as you ever will for five seconds, and see whether the level is right");
        check.onClick = [this]
        {
            checking = juce::Time::getMillisecondCounter() + 5000;
            most = 0;
            verdict.clear();
            repaint();
        };
        quick.setTooltip ("Tries every driver and keeps the one with the least delay. The sound stops for a moment");
        quick.onClick = [this]
        {
            if (studio.engine.isPlaying()) studio.stop();
            studio.toast (studio.audio.useLowestLatency());
            studio.changed();
        };
        offset.setTitle ("Move recordings by");
        offset.setTooltip ("If takes sound early or late although you played in time: move every new one by this many milliseconds. Above zero moves them earlier");
        offset.setSliderStyle (juce::Slider::LinearHorizontal);
        offset.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 22);
        offset.setRange (-100, 200, 1);
        offset.setDoubleClickReturnValue (true, 0);
        offset.setValue (s.settings.getDoubleValue ("recordOffsetMs", 0), juce::dontSendNotification);
        offset.onValueChange = [this] { studio.settings.setValue ("recordOffsetMs", offset.getValue()); };
    }
    void look()
    {
        inputs = studio.audio.everyInput();
        std::stable_sort (inputs.begin(), inputs.end(), [this] (auto& a, auto& b) { return suits (a.name, a.type) > suits (b.name, b.type); });
        list.updateContent();
        looked = true;
        repaint();
    }
    void tick()
    {
        if (! looked && isShowing()) look();
        if (checking == 0) return;
        for (int c = 0; c < studio.audio.inputCount(); ++c) most = std::max (most, studio.audio.channelPeak (c));
        if (juce::Time::getMillisecondCounter() > checking)
        {
            checking = 0;
            verdict = levelWords (judgeLevel (most), inputKind (studio.audio.devices.getAudioDeviceSetup().inputDeviceName));
        }
        repaint();
    }
    void resized() override
    {
        auto r = getLocalBounds();
        offset.setBounds (r.removeFromBottom (30).withTrimmedLeft (std::min (140, r.getWidth() / 2)));
        offsetLabel = offset.getBounds().withX (0).withWidth (offset.getX());
        fitRow (r.removeFromBottom (34), { { &check, 120 }, { &quick, 130 } }, {});
        advice = r.removeFromBottom (std::min (92, r.getHeight() * 38 / 100));
        fitRow (r.removeFromBottom (34), { { &use, 90 }, { &again, 110 } }, {});
        list.setBounds (r);
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, list.getBounds().toFloat(), 6);
        g.setColour (col::ink);
        g.setFont (uiFont (13, true));
        g.drawFittedText ("Move takes by, ms", offsetLabel, juce::Justification::centredLeft, 1, 0.8f);
        const int i = list.getSelectedRow();
        juce::String words;
        if (checking != 0)
            words = juce::String (voice ? "Sing" : "Play") + " as loud as you will... " + juce::String ((int) (checking - juce::Time::getMillisecondCounter()) / 1000 + 1) +
                    "   peak " + juce::String (juce::Decibels::gainToDecibels (most, -60.0f), 1) + " dB";
        else if (verdict.isNotEmpty())
            words = verdict;
        else if (i >= 0 && i < (int) inputs.size() && inputKind (inputs[(size_t) i].name) == InputKind::unknown && inputs[(size_t) i].type == "ASIO")
            words = "The ASIO driver of something that may not be plugged in. If it is, and has inputs, this is the quickest way to it.";
        else if (i >= 0 && i < (int) inputs.size())
            words = adviceFor (kindOf (inputs[(size_t) i]), voice);
        else
            words = voice ? "How is your microphone connected? Best is an audio interface or a USB microphone. Choose it above, press Use, then Level check."
                          : "How is your instrument connected? Best is an audio interface (the INST input) or a USB guitar cable. Choose it above, press Use, then Level check.";
        g.setColour (checking != 0 ? col::warn : col::ink);
        g.setFont (uiFont (14));
        g.drawFittedText (words, advice.reduced (4, 2), juce::Justification::centredLeft, 6, 0.8f);
    }

private:
    InputKind kindOf (const AudioHost::Input& i) const
    {
        const auto k = inputKind (i.name);
        return k == InputKind::unknown && i.type == "ASIO" ? InputKind::interface_ : k;
    }
    int suits (const juce::String& n, const juce::String& type) const
    {
        const auto k = kindOf ({ type, n });
        const int s = voice ? suitsVoice (k) : suitsGuitar (k);
        // a driver whose device is not known may belong to something that is not plugged in
        return inputKind (n) == InputKind::unknown && type == "ASIO" ? 1 : s;
    }
    int getNumRows() override { return (int) inputs.size(); }
    void selectedRowsChanged (int) override
    {
        verdict.clear();
        repaint();
    }
    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { use.triggerClick(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override
    {
        if (row >= (int) inputs.size()) return;
        const auto& i = inputs[(size_t) row];
        if (sel) drawGloss (g, juce::Rectangle<int> (w, h).toFloat().reduced (1), 6, col::green);
        const int s = suits (i.name, i.type);
        g.setColour (s >= 3 ? col::greenLight : s == 2 ? col::themed (0xff9dff00) : s == 1 ? col::warn : col::bad);
        g.fillEllipse (8, (float) h / 2 - 5, 10, 10);
        g.setColour (col::text);
        const bool now = studio.audio.devices.getAudioDeviceSetup().inputDeviceName == i.name;
        g.setFont (uiFont (14, now));
        g.drawFittedText (i.name, 26, 2, w - 30, h / 2, juce::Justification::centredLeft, 1, 0.75f);
        g.setColour (col::textSoft);
        g.setFont (uiFont (12));
        g.drawFittedText (inputKindName (kindOf (i)) + ", " + i.type + (now ? ", in use" : ""), 26, h / 2, w - 30, h / 2 - 2, juce::Justification::centredLeft, 1, 0.75f);
    }
    Studio& studio;
    [[maybe_unused]] Shell& shell;
    const bool voice;
    juce::ListBox list;
    juce::TextButton again { "Look again" }, use { "Use" }, check { "Level check" }, quick { "Quickest driver" };
    juce::Slider offset;
    std::vector<AudioHost::Input> inputs;
    juce::Rectangle<int> advice, offsetLabel;
    juce::uint32 checking = 0;
    float most = 0;
    juce::String verdict;
    bool looked = false;
};

// The pitch of the voice as it goes by, over the notes it might be.
class PitchLine final : public juce::Component
{
public:
    explicit PitchLine (Studio& s) : studio (s)
    {
        setTitle ("Pitch");
        setInfo (*this, "The pitch you are singing, as it goes by. Green is on the note. Click for another input.");
    }
    int channel = 0;
    void tick()
    {
        if (++wait % 2 != 0 || ! isShowing()) return;
        float x[AudioHost::kTunerSize];
        studio.audio.tunerSamples (channel, x);
        const auto p = detectPitch (x, AudioHost::kTunerSize, studio.engine.getRate());
        line.push_back (p.key);
        if (line.size() > 240) line.pop_front();
        if (p.key > 0) middle += 0.05f * (p.key - middle);
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 6);
        const auto r = getLocalBounds().reduced (4).toFloat();
        const float span = 14, top = middle + span / 2;
        const auto y = [&] (float key) { return r.getY() + (top - key) / span * r.getHeight(); };
        for (int k = (int) std::ceil (top - span); k <= (int) top; ++k)
        {
            const bool c = k % 12 == 0;
            g.setColour (col::white.withAlpha (c ? 0.3f : 0.09f));
            g.fillRect (r.getX() + 30, y ((float) k), r.getWidth() - 30, 1.0f);
            if (r.getHeight() / span < 11 && ! c) continue;
            g.setColour (c ? col::text : col::textSoft);
            g.setFont (uiFont (11, c));
            g.drawText (juce::MidiMessage::getMidiNoteName (k, true, true, 3), juce::Rectangle<float> (r.getX(), y ((float) k) - 7, 28, 14), juce::Justification::centredRight);
        }
        const float step = (r.getWidth() - 34) / 240;
        for (size_t i = 0; i < line.size(); ++i)
        {
            if (line[i] <= 0) continue;
            const float off = std::abs (line[i] - std::round (line[i]));
            g.setColour (off < 0.12f ? col::greenLight : off < 0.28f ? col::warn : col::bad);
            g.fillRect (r.getX() + 32 + (float) (240 - line.size() + i) * step, y (line[i]) - 1.5f, std::max (1.5f, step + 0.5f), 3.0f);
        }
        if (! line.empty() && line.back() > 0)
        {
            g.setColour (col::white);
            g.setFont (uiFont (18, true));
            g.drawText (juce::MidiMessage::getMidiNoteName ((int) std::lround (line.back()), true, true, 3), r.reduced (6, 2), juce::Justification::topRight);
        }
    }
    void mouseDown (const juce::MouseEvent&) override
    {
        channel = (channel + 1) % std::max (1, studio.audio.inputCount());
        line.clear();
        repaint();
    }

private:
    Studio& studio;
    std::deque<float> line;
    float middle = 60;
    int wait = 0;
};

class RecordPage final : public Page, private juce::ListBoxModel
{
public:
    RecordPage (Studio& s, Shell& sh, bool v)
        : Page (s, sh, v ? "Vocals" : "Record", v ? Icon::mic : Icon::record, v ? 0xffff5ac8 : 0xffff3b4e),
          voice (v),
          tuner (s),
          pitch (s),
          board (s, sh),
          connect (s, sh, v)
    {
        for (auto* c : parts()) addAndMakeVisible (c);
        view.setViewedComponent (&rows, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        addChildComponent (tuner);
        addChildComponent (pitch);
        tuner.setVisible (! voice);
        pitch.setVisible (voice);
        addChildComponent (connect);
        lyrics.setMultiLine (true);
        lyrics.setReturnKeyStartsNewLine (true);
        lyrics.setTitle ("Lyrics");
        lyrics.setTextToShowWhenEmpty ("Write or paste the words here. They are saved with the song.", col::textSoft);
        setInfo (lyrics, "The words, saved with the song.");
        lyrics.setFont (uiFont (18));
        lyrics.onTextChange = [this] { studio.doc.edit ("Lyrics", [x = lyrics.getText()] (Project& p) { p.lyrics = x; }, "lyrics"); };
        addChildComponent (lyrics);
        chain.setTooltip ("A ready-made sound for the chosen lane's voice. Replaces its effects");
        chain.onClick = [this] { chainMenu(); };
        connectTab.setTooltip ("What your instrument or microphone is plugged into, and whether its level is right");
        addChildComponent (board);
        for (auto* b : { &connectTab, &takesTab, &pedalsTab })
        {
            b->setClickingTogglesState (true);
            b->setRadioGroupId (61);
            b->onClick = [this] { resized(); };
        }
        (s.settings.getBoolValue ("connectSeen") ? takesTab : connectTab).setToggleState (true, juce::dontSendNotification);
        s.settings.setValue ("connectSeen", true);
        pedalsTab.setButtonText (voice ? "Lyrics" : "Pedals");
        takesTab.setTooltip ("Everything that was recorded");
        pedalsTab.setTooltip (voice ? "The words" : "The pedals and the amplifier of the chosen lane");
        device.setTitle ("Input device");
        device.setTooltip ("The microphone, interface or other input that is listened to");
        device.onChange = [this]
        {
            if (const auto e = studio.audio.useInput (device.getText()); e.isNotEmpty()) studio.toast (e, true);
            refresh();
        };
        more.setTooltip ("Driver, buffer size and everything else about the sound card");
        more.onClick = [this] { shell.showPage ("Settings"); };
        struct New
        {
            juce::TextButton* b;
            Studio::Instrument kind;
            const char* tip;
        };
        const std::vector<New> kinds = voice ? std::vector<New> { { &guitar, Studio::Instrument::lead, "A lane for the lead voice, with a natural chain" },
                                                                  { &bass, Studio::Instrument::twin, "A lane to sing the same again, quieter and to one side" },
                                                                  { &acoustic, Studio::Instrument::harmony, "A lane for a harmony, to the other side" },
                                                                  { &other, Studio::Instrument::adlib, "A lane for ad-libs, airy and further away" } }
                                             : std::vector<New> { { &guitar, Studio::Instrument::guitar, "A lane for an electric guitar, with an amplifier" },
                                                                  { &bass, Studio::Instrument::bass, "A lane for a bass, with a bass amplifier and a compressor" },
                                                                  { &acoustic, Studio::Instrument::acoustic, "A lane for an acoustic instrument in front of a microphone" },
                                                                  { &other, Studio::Instrument::other, "A lane for keyboards, drums or anything else, stereo and as it comes" } };
        if (voice)
        {
            guitar.setButtonText ("+ Lead");
            bass.setButtonText ("+ Double");
            acoustic.setButtonText ("+ Harmony");
            other.setButtonText ("+ Ad-lib");
        }
        for (auto& n : kinds)
        {
            n.b->setTooltip (n.tip);
            n.b->onClick = [this, k = n.kind]
            {
                const Id id = studio.addInstrumentLane (k);
                if (! studio.isArmed (id)) studio.armLane (id);
                studio.lane = id;
                view.setViewPosition (0, rows.getHeight());
            };
        }
        record.setColour (juce::TextButton::buttonColourId, col::bad);
        record.setTooltip ("Counts in and records every armed lane. Press again to stop");
        record.getProperties().set ("navFirst", true);
        record.onClick = [this] { toggle(); };
        count.setTooltip ("Bars counted before recording starts");
        count.onClick = [this]
        {
            int i = 0;
            while (i < 3 && Studio::kCounts[i] != studio.getCountIn()) ++i;
            studio.setCountIn (Studio::kCounts[(i + 1) % 4]);
            refresh();
        };
        click.setTooltip ("Metronome while recording");
        click.setClickingTogglesState (true);
        click.onClick = [this] { studio.setMetronome (click.getToggleState()); };
        loop.setTooltip ("Record round and round the loop: every time through is a take of its own");
        loop.setClickingTogglesState (true);
        loop.onClick = [this] { studio.doc.edit ("Loop", [x = loop.getToggleState()] (Project& p) { p.loop = x; }); };
        fromStart.setTooltip ("Go back to where the song, or the loop, starts");
        fromStart.onClick = [this] { studio.engine.seek (studio.doc.get().loop ? (double) studio.doc.get().loopStart / kPpq : 0.0); };
        list.setModel (this);
        list.setRowHeight (38);
        list.setTitle ("Takes");
        setInfo (list, "Every take. Double-click to use one; the one it replaces is kept.");
        list.getProperties().set ("nav", true);
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        hear.setTooltip ("Hear the chosen take on its own");
        hear.onClick = [this] { playTake(); };
        use.setTooltip ("Use the chosen take in the song");
        use.onClick = [this] { useTake(); };
        chop.setTooltip ("Open the chosen take in the Sampler");
        chop.onClick = [this]
        {
            if (const auto* c = taken())
            {
                studio.workFile = c->audio.file;
                shell.showPage ("Sampler");
            }
        };
        notes.setTooltip ("Write the chosen take down as notes");
        notes.onClick = [this]
        {
            if (const auto* c = taken()) studio.toNotes (c->id, Listen::automatic);
        };
        gone.setTooltip ("Remove the chosen take from the song. Its file stays in the Audio folder");
        gone.onClick = [this]
        {
            if (const auto* c = taken())
                studio.doc.edit ("Remove take",
                                 [id = c->id] (Project& p)
                                 {
                                     for (auto& l : p.lanes) std::erase_if (l.clips, [id] (auto& x) { return x.id == id; });
                                 });
        };
        refresh();
    }
    juce::String help() const override
    {
        return voice ? "Connect a microphone, add a lane for the voice, watch the meter, and press Record. Wear headphones."
                     : "Connect the instrument, add a lane for it, watch the meter, and press Record. Headphones stop a microphone hearing the speakers.";
    }
    void refresh() override
    {
        // ---- devices
        juce::StringArray names;
        if (auto* t = studio.audio.devices.getCurrentDeviceTypeObject()) names = t->getDeviceNames (true);
        if (names != deviceNames)
        {
            deviceNames = names;
            device.clear (juce::dontSendNotification);
            device.addItemList (names, 1);
            device.setTextWhenNothingSelected (names.isEmpty() ? "No input device" : "Choose an input");
        }
        device.setSelectedItemIndex (names.indexOf (studio.audio.devices.getAudioDeviceSetup().inputDeviceName), juce::dontSendNotification);
        // ---- lanes
        std::vector<Id> ids;
        for (auto& l : studio.doc.get().lanes)
            if (! l.name.containsWholeWord ("takes") && (voice ? l.role == 2 : l.role == 1 || (l.role == 0 && l.id == studio.lane) || (l.role == 0 && studio.isArmed (l.id))))
                ids.push_back (l.id);
        std::vector<Id> have;
        for (auto& r : lanes) have.push_back (r->id);
        if (ids != have)
        {
            lanes.clear();
            for (Id id : ids)
            {
                lanes.push_back (std::make_unique<RecordRow> (studio, shell, id));
                rows.addAndMakeVisible (*lanes.back());
            }
            layoutRows();
        }
        for (auto& r : lanes) r->show();
        // ---- takes, newest first
        takes.clear();
        for (auto& l : studio.doc.get().lanes)
            for (auto& c : l.clips)
                if (Studio::isTake (c) && (l.role == 2 || isVoiceTakes (l)) == voice) takes.push_back ({ c.id, l.name, c.name, c.mute, c.start, c.length });
        std::stable_sort (takes.begin(), takes.end(), [] (auto& a, auto& b) { return a.id > b.id; });
        list.updateContent();
        list.repaint();
        click.setToggleState (studio.engine.getMetronome(), juce::dontSendNotification);
        loop.setToggleState (studio.doc.get().loop, juce::dontSendNotification);
        const int bars = studio.getCountIn();
        count.setButtonText (bars == 0 ? juce::String ("No count-in") : "Count " + juce::String (bars));
        if (! lyrics.hasKeyboardFocus (true) && lyrics.getText() != studio.doc.get().lyrics) lyrics.setText (studio.doc.get().lyrics, juce::dontSendNotification);
        showTakes();
        if (board.isVisible()) board.refresh();
        repaint();
    }
    void tick() override
    {
        for (auto& r : lanes) r->tick();
        if (voice)
            pitch.tick();
        else
            tuner.tick();
        connect.tick();
        const bool on = studio.isRecording() && (studio.engine.isPlaying() || studio.engine.isCountingIn());
        record.setButtonText (on ? "Stop" : "Record");
        const auto t = statusWords();
        if (t != shownStatus)
        {
            shownStatus = t;
            repaint (status);
        }
        if (on) repaint (clockArea);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 8);
        fitRow (r.removeFromTop (38), { { &device, 260 }, { &more, 110 } }, { { &chain, 80 }, { &other, 74 }, { &acoustic, 90 }, { &bass, 74 }, { &guitar, 84 } });
        status = r.removeFromTop (22);
        auto foot = r.removeFromBottom (52);
        record.setBounds (foot.removeFromLeft (150).reduced (2));
        clockArea = foot.removeFromLeft (std::min (150, foot.getWidth() / 4));
        fitRow (foot.withSizeKeepingCentre (foot.getWidth(), 36), { { &fromStart, 90 }, { &count, 110 }, { &click, 100 }, { &loop, 110 } }, {});
        r.removeFromBottom (6);
        auto side = r.removeFromRight (juce::jlimit (210, 360, r.getWidth() * 34 / 100));
        r.removeFromRight (8);
        const auto upper = side.removeFromTop (std::min (voice ? 170 : 110, side.getHeight() * (voice ? 34 : 27) / 100));
        tuner.setBounds (upper);
        pitch.setBounds (upper);
        side.removeFromTop (6);
        head = side.removeFromTop (34);
        {
            auto h = head;
            const int third = h.getWidth() / 3;
            for (auto* b : { &connectTab, &takesTab, &pedalsTab }) b->setBounds (h.removeFromLeft (third).reduced (1, 2));
        }
        chain.setVisible (voice);
        const bool pedals = pedalsTab.getToggleState(), wires = connectTab.getToggleState();
        board.setVisible (pedals && ! voice);
        lyrics.setVisible (pedals && voice);
        connect.setVisible (wires);
        for (auto* c : std::initializer_list<juce::Component*> { &list, &hear, &use, &chop, &notes, &gone }) c->setVisible (! pedals && ! wires);
        board.setBounds (side);
        lyrics.setBounds (side.reduced (2));
        connect.setBounds (side);
        if (pedals && ! voice) board.refresh();
        auto buttons = side.removeFromBottom (36);
        fitRow (buttons, { { &hear, 56 }, { &use, 56 }, { &chop, 56 }, { &notes, 60 }, { &gone, 70 } }, {});
        list.setBounds (side);
        view.setBounds (r);
        layoutRows();
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (col::ink);
        g.setFont (uiFont (14));
        g.drawFittedText (shownStatus, status, juce::Justification::centredLeft, 1, 0.75f);
        g.setFont (uiFont (14, true));
        if (list.isVisible()) drawInset (g, list.getBounds().toFloat(), 6);
        drawInset (g, view.getBounds().toFloat(), 6);
        const bool counting = studio.engine.isCountingIn();
        const double beat = studio.engine.getBeat();
        const int bpb = studio.doc.get().beatsPerBar;
        g.setColour (counting ? col::warn : studio.isRecording() && studio.engine.isPlaying() ? col::bad : col::ink);
        g.setFont (uiFont (26, true));
        g.drawFittedText (counting ? "in " + juce::String (studio.engine.getCountIn()) : juce::String ((int) (beat / bpb) + 1) + " : " + juce::String ((int) beat % bpb + 1),
                          clockArea, juce::Justification::centred, 1, 0.7f);
        if (lanes.empty())
        {
            g.setColour (col::textSoft);
            g.setFont (uiFont (16));
            g.drawFittedText (voice ? "Add a lane for your voice with + Lead." : "Add a lane for your instrument with a button above.", view.getBounds().reduced (20),
                              juce::Justification::centred, 2);
        }
    }

private:
    struct TakeRow
    {
        Id id;
        juce::String lane, name;
        bool muted;
        Tick start, length;
    };
    std::vector<juce::Component*> parts()
    {
        return { &device,    &more, &guitar, &bass, &chain, &acoustic, &other, &record,     &count,    &click,    &loop,
                 &fromStart, &list, &hear,   &use,  &chop,  &notes,    &gone,  &connectTab, &takesTab, &pedalsTab };
    }
    juce::String statusWords() const
    {
        auto* d = studio.audio.devices.getCurrentAudioDevice();
        if (d == nullptr) return "No sound card is open. Press Sound card.";
        juce::String t = juce::String (d->getCurrentSampleRate() / 1000, 1) + " kHz, " + juce::String (d->getCurrentBufferSizeSamples()) + " samples, " +
                         juce::String (studio.audio.inputCount()) + (studio.audio.inputCount() == 1 ? " input" : " inputs");
        t << ", " << juce::String (studio.audio.getInputLatency() * 1000.0 / d->getCurrentSampleRate(), 1) << " ms there and back (recordings are moved by it)";
        if (studio.audio.inputCount() == 0) t << ". Choose an input device";
        return t;
    }
    // the kept takes of a voice are on a lane that has no role of its own
    bool isVoiceTakes (const Lane& l) const
    {
        for (auto& o : studio.doc.get().lanes)
            if (o.role == 2 && o.id != l.id && l.name.startsWith (o.name + " takes")) return true;
        return false;
    }
    void chainMenu()
    {
        const auto* l = studio.doc.get().lane (studio.lane);
        if (l == nullptr || l->role != 2)
        {
            studio.toast ("Choose a vocal lane first, by its name");
            return;
        }
        juce::PopupMenu m;
        const char* const names[] = { "Natural", "Pop", "Rap", "Airy", "Warm", "Telephone", "None, as it comes" };
        for (int i = 0; i < 7; ++i) m.addItem (i + 1, names[i]);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (chain),
                         [safe = juce::Component::SafePointer<RecordPage> (this), id = l->id] (int r)
                         {
                             if (safe != nullptr && r > 0) safe->studio.setVoiceChain (id, (Studio::VoiceChain) (r - 1));
                         });
    }
    void layoutRows()
    {
        constexpr int h = 54;
        rows.setSize (std::max (100, view.getWidth() - ((int) lanes.size() * h > view.getHeight() ? view.getScrollBarThickness() : 0)), std::max (1, (int) lanes.size() * h));
        int y = 0;
        for (auto& r : lanes)
        {
            r->setBounds (0, y, rows.getWidth(), h);
            y += h;
        }
    }
    void toggle()
    {
        if (studio.isRecording() && (studio.engine.isPlaying() || studio.engine.isCountingIn()))
        {
            studio.stop();
            studio.setRecording (false);
            return;
        }
        if (studio.armedLanes().empty())
        {
            studio.toast ("Arm a lane first: press its R, or add one for your instrument");
            return;
        }
        if (studio.audio.inputCount() == 0)
        {
            studio.toast ("There is no input. Choose a device at the top", true);
            return;
        }
        if (! studio.isSongMode()) studio.setSongMode (true);
        if (studio.engine.isPlaying()) studio.stop();
        if (! studio.isRecording()) studio.setRecording (true);
        studio.togglePlay();
    }
    const Clip* taken() const
    {
        const int row = list.getSelectedRow();
        return row >= 0 && row < (int) takes.size() ? studio.doc.get().clip (takes[(size_t) row].id) : nullptr;
    }
    void showTakes()
    {
        const bool has = taken() != nullptr;
        for (auto* b : { &hear, &use, &chop, &notes, &gone }) b->setEnabled (has);
    }
    void playTake()
    {
        const auto* c = taken();
        if (c == nullptr) return;
        // only what the clip shows of the file
        const auto a = studio.engine.assets.loadNow (c->audio.file, true);
        if (! a) return;
        const double bpm = studio.doc.get().bpm, skip = (c->audio.markers.empty() ? 0.0 : c->audio.markers.front().seconds) + (double) c->offset / kPpq * 60 / bpm;
        const int at = (int) (skip * a->rate), n = std::min (a->length() - at, (int) ((double) c->length / kPpq * 60 / bpm * a->rate));
        if (n < 64) return;
        auto piece = std::make_shared<AudioAsset>();
        piece->rate = a->rate;
        piece->audio.setSize (2, n);
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < n; ++i) piece->audio.setSample (k, i, a->get (k, at + i));
        studio.audio.preview (piece, 0.8f);
    }
    void useTake()
    {
        if (const auto* c = taken()) studio.useTake (c->id);
    }
    juce::var getDragSourceDescription (const juce::SparseSet<int>& picked) override
    {
        const int row = picked[0];
        return row >= 0 && row < (int) takes.size() ? juce::var ("clip:" + juce::String (takes[(size_t) row].id)) : juce::var();
    }
    int getNumRows() override { return (int) takes.size(); }
    void selectedRowsChanged (int) override { showTakes(); }
    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { useTake(); }
    void returnKeyPressed (int) override { useTake(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override
    {
        if (row >= (int) takes.size()) return;
        const auto& t = takes[(size_t) row];
        if (sel) drawGloss (g, juce::Rectangle<int> (w, h).toFloat().reduced (1), 6, col::green);
        g.setColour (t.muted ? col::silverDark : col::greenLight);
        g.fillEllipse (8, (float) h / 2 - 5, 10, 10);
        g.setColour (t.muted ? col::textSoft : col::text);
        g.setFont (uiFont (15, ! t.muted));
        g.drawFittedText (t.name, 26, 2, w - 30, h / 2, juce::Justification::centredLeft, 1, 0.8f);
        g.setColour (col::textSoft);
        g.setFont (uiFont (12));
        const double bar = (double) studio.doc.get().barLength();
        g.drawFittedText ((t.muted ? "Kept" : "In the song") + juce::String (", bar ") + juce::String ((int) ((double) t.start / bar) + 1) + ", " +
                              juce::String ((double) t.length / bar, 1) + " bars",
                          26, h / 2, w - 30, h / 2 - 2, juce::Justification::centredLeft, 1, 0.8f);
    }
    juce::ComboBox device;
    juce::TextButton more { "Sound card" }, guitar { "+ Guitar" }, bass { "+ Bass" }, chain { "Chain..." }, acoustic { "+ Acoustic" }, other { "+ Other" }, record { "Record" },
        count, click { "Click" }, loop { "Loop takes" }, fromStart { "To start" }, hear { "Hear" }, use { "Use" }, chop { "Chop" }, notes { "MIDI" }, gone { "Cut" };
    juce::Viewport view;
    juce::Component rows;
    std::vector<std::unique_ptr<RecordRow>> lanes;
    const bool voice;
    Tuner tuner;
    PitchLine pitch;
    PedalBoard board;
    ConnectPanel connect;
    juce::TextEditor lyrics;
    juce::TextButton connectTab { "Connect" };
    juce::TextButton takesTab { "Takes" }, pedalsTab { "Pedals" };
    juce::ListBox list;
    std::vector<TakeRow> takes;
    juce::StringArray deviceNames;
    juce::Rectangle<int> status, clockArea, head;
    juce::String shownStatus;
};
}

std::unique_ptr<Page> makeRecordPage (Studio& s, Shell& sh)
{
    return std::make_unique<RecordPage> (s, sh, false);
}
std::unique_ptr<Page> makeVocalDetails (Studio& s, Shell& sh)
{
    return std::make_unique<RecordPage> (s, sh, true);
}
}
