// The Motion section of the mixer: automation made for you on the selected track. Gestures do a whole musical move in one
// click; a shape moves any one control in time with the song; a morph goes from one sound of a device to another. Every
// press is one step to undo, and what it makes are ordinary automation clips in the playlist, to change by hand.
#include "App/Pages.h"
#include "Core/Motion.h"

namespace lb
{
namespace
{
// how long a cycle or step is, in beats (bars are worked out from the song)
struct RateChoice
{
    const char* name;
    double beats;      // < 0: so many bars
};
const RateChoice kRates[] = { { "1/32", 0.125 },  { "1/16", 0.25 },     { "1/16 triplet", 1.0 / 6 }, { "1/8", 0.5 },  { "1/8 triplet", 1.0 / 3 },
                              { "1/8 dotted", 0.75 }, { "1/4", 1 },     { "1/4 dotted", 1.5 },       { "1/2", 2 },    { "1 bar", -1 },
                              { "2 bars", -2 },   { "4 bars", -4 } };
const char* const kSpans[] = { "The loop", "4 bars from the playhead", "8 bars from the playhead", "16 bars from the playhead" };
int spanBars (int choice)
{
    return choice <= 0 ? 0 : choice == 1 ? 4 : choice == 2 ? 8 : 16;
}

// The shape about to be made, drawn over its span.
class Preview final : public juce::Component
{
public:
    std::function<motion::Settings()> settings;
    std::function<Tick()> bar;
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1);
        g.setColour (col::black.withAlpha (0.45f));
        g.fillRect (r);
        if (! settings) return;
        const auto s = settings();
        const double span = (double) std::max<Tick> (1, s.to - s.from);
        // bar lines
        g.setColour (col::frame.withAlpha (0.8f));
        for (Tick b = bar ? bar() : kPpq * 4; b > 0 && b < s.to - s.from; b += bar ? bar() : kPpq * 4)
            g.fillRect (r.getX() + r.getWidth() * (float) (b / span), r.getY(), 1.0f, r.getHeight());
        const auto pts = motion::shape (s);
        if (pts.empty()) return;
        juce::Path p;
        const auto xOf = [&] (double at) { return r.getX() + r.getWidth() * (float) ((at - (double) s.from) / span); };
        const auto yOf = [&] (float v) { return r.getBottom() - 3 - (r.getHeight() - 6) * v; };
        p.startNewSubPath (xOf ((double) pts.front().at), yOf (pts.front().value));
        // drawn as the engine plays it: the bend of each point too
        for (size_t i = 0; i + 1 < pts.size(); ++i)
        {
            const auto& a = pts[i];
            const auto& b = pts[i + 1];
            const int n = a.bend != 0 ? 8 : 1;
            for (int k = 1; k <= n; ++k)
            {
                const double at = (double) a.at + (double) (b.at - a.at) * k / n;
                p.lineTo (xOf (at), yOf (evaluateAt (pts, at)));
            }
        }
        g.setColour (col::green);
        g.strokePath (p, juce::PathStrokeType (1.6f));
        g.setColour (col::textSoft);
        g.setFont (uiFont (12));
        g.drawText (motion::shapeName (s.shape), r.reduced (6, 2), juce::Justification::topLeft);
    }
};

class MotionPanel final : public juce::Component, private Studio::Watcher
{
public:
    MotionPanel (Studio& s, Shell& sh) : studio (s), shell (sh)
    {
        setTitle ("Motion");
        // ---- gestures
        for (int i = 0; i < (int) motion::Gesture::count; ++i)
        {
            const auto g = (motion::Gesture) i;
            auto tile = std::make_unique<juce::TextButton> (motion::gestureName (g));
            tile->setTitle (juce::String ("Motion: ") + motion::gestureName (g));
            setInfo (*tile, juce::String (motion::gestureBlurb (g)) + ". On the selected track, over the span chosen above. One undo takes it back");
            tile->onClick = [this, g] { doGesture (g); };
            addAndMakeVisible (*tile);
            gestures.push_back (std::move (tile));
        }
        span.addItemList (juce::StringArray (kSpans, 4), 1);
        span.setSelectedItemIndex (s.settings.getIntValue ("motionSpan", 0), juce::dontSendNotification);
        span.onChange = [this] { studio.settings.setValue ("motionSpan", span.getSelectedItemIndex()); preview.repaint(); };
        span.setTitle ("Motion: when");
        setInfo (span, "Where the moves go: the loop of the playlist, or so many bars from the bar the playhead is in");
        amount.setSliderStyle (juce::Slider::LinearHorizontal);
        amount.setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 20);
        amount.setRange (0, 1, 0.01);
        amount.setValue (0.7, juce::dontSendNotification);
        amount.setTitle ("Motion: how much");
        setInfo (amount, "How far the gestures go: a little, or all the way");
        dice.setTitle ("Motion: dice");
        setInfo (dice, "Another throw of the dice: random steps, drifts and mutations come out differently, the same each time for the same number");
        dice.onClick = [this]
        {
            ++seed;
            showSeed();
            preview.repaint();
        };
        showSeed();
        // ---- one control
        target.setTitle ("Motion: the control");
        setInfo (target, "The control a shape moves. What each one does is read from its name");
        shapeBox.setTitle ("Motion: shape");
        for (int i = 0; i < (int) motion::Shape::count; ++i) shapeBox.addItem (motion::shapeName ((motion::Shape) i), i + 1);
        shapeBox.setSelectedItemIndex (3, juce::dontSendNotification);
        rate.setTitle ("Motion: rate");
        for (int i = 0; i < (int) std::size (kRates); ++i) rate.addItem (kRates[i].name, i + 1);
        rate.setSelectedItemIndex (3, juce::dontSendNotification);
        setInfo (shapeBox, "The shape: ramps, LFOs, random steps, a slow drift, a Euclidean gate, a side-chain pump or a bounce");
        setInfo (rate, "How long one cycle or step is, in time with the song");
        for (auto* sl : { &depth, &curve })
        {
            sl->setSliderStyle (juce::Slider::LinearHorizontal);
            sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 20);
            sl->onValueChange = [this] { preview.repaint(); };
        }
        depth.setRange (0, 1, 0.01);
        depth.setValue (0.3, juce::dontSendNotification);
        depth.setTitle ("Motion: depth");
        setInfo (depth, "How far the control moves, of its whole range");
        curve.setRange (-1, 1, 0.01);
        curve.setValue (0, juce::dontSendNotification);
        curve.setTitle ("Motion: curve");
        setInfo (curve, "How ramps and edges bend: late, straight or early");
        grow.setTitle ("Motion: grow");
        setInfo (grow, "From nothing to the whole depth across the span: a build");
        speedUp.setTitle ("Motion: speed up");
        setInfo (speedUp, "Up to four times as fast by the end: tension");
        for (auto* box : { &shapeBox, &rate, &target }) box->onChange = [this] { preview.repaint(); };
        for (auto* toggle : { &grow, &speedUp }) toggle->onClick = [this] { preview.repaint(); };
        apply.setTitle ("Motion: apply the shape");
        setInfo (apply, "Moves the control with this shape over the span. One undo takes it back");
        apply.onClick = [this] { doShape(); };
        preview.settings = [this] { return settingsNow(); };
        preview.bar = [this] { return studio.doc.get().barLength(); };
        // ---- morph
        device.setTitle ("Motion: the sound to morph");
        setInfo (device, "The instrument or effect whose sound is morphed");
        setInfo (takeA, "Remembers how the sound is set now, as A");
        setInfo (takeB, "Remembers how the sound is set now, as B: set it differently after taking A");
        setInfo (morphAB, "Every control that differs goes from A to B over the span. Without a B, to how it is set now");
        setInfo (mutateMorph, "A new sound near this one, made for you, and a morph to it over the span. Press again for another");
        mutation.setSliderStyle (juce::Slider::LinearHorizontal);
        mutation.setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 20);
        mutation.setRange (0, 1, 0.01);
        mutation.setValue (0.35, juce::dontSendNotification);
        mutation.setTitle ("Motion: how far a mutation goes");
        setInfo (mutation, "How far a mutation wanders from the sound: tone and timbre most, pitch least, loudness never");
        device.onChange = [this]
        {
            a.clear();
            b.clear();
            showTaken();
        };
        takeA.onClick = [this]
        {
            a = valuesNow();
            showTaken();
        };
        takeB.onClick = [this]
        {
            b = valuesNow();
            showTaken();
        };
        morphAB.onClick = [this] { doMorph (false); };
        mutateMorph.onClick = [this] { doMorph (true); };
        for (auto* c : std::initializer_list<juce::Component*> { &span, &amount, &dice, &target, &shapeBox, &rate, &depth, &curve, &grow, &speedUp, &apply, &preview, &device,
                                                                 &takeA, &takeB, &mutation, &morphAB, &mutateMorph })
            addAndMakeVisible (c);
        studio.addListener (this);
        studioChanged();
    }
    ~MotionPanel() override { studio.removeListener (this); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (6, 4);
        auto left = r.removeFromLeft (std::max (300, r.getWidth() * 40 / 100));
        r.removeFromLeft (14);
        // gestures: when and how much above, the nine below
        auto top = left.removeFromTop (28);
        span.setBounds (top.removeFromLeft (std::min (210, top.getWidth() / 2)).reduced (0, 2));
        top.removeFromLeft (6);
        dice.setBounds (top.removeFromRight (70).reduced (0, 2));
        top.removeFromRight (6);
        amount.setBounds (top.reduced (0, 2));
        left.removeFromTop (4);
        const int rows = 3, cols = 3, h = left.getHeight() / rows, w = left.getWidth() / cols;
        for (int i = 0; i < (int) gestures.size(); ++i)
            gestures[(size_t) i]->setBounds (left.getX() + (i % cols) * w, left.getY() + (i / cols) * h, w - 4, h - 4);
        // one control
        auto row = r.removeFromTop (28);
        target.setBounds (row.removeFromLeft (row.getWidth() * 45 / 100).reduced (0, 2));
        row.removeFromLeft (6);
        shapeBox.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (0, 2));
        row.removeFromLeft (6);
        rate.setBounds (row.reduced (0, 2));
        row = r.removeFromTop (28);
        apply.setBounds (row.removeFromRight (80).reduced (0, 2));
        row.removeFromRight (6);
        speedUp.setBounds (row.removeFromRight (90));
        grow.setBounds (row.removeFromRight (78));
        depth.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (0, 2));
        curve.setBounds (row.reduced (4, 2));
        // morph at the foot, the preview between
        auto foot = r.removeFromBottom (28);
        device.setBounds (foot.removeFromLeft (foot.getWidth() * 24 / 100).reduced (0, 2));
        foot.removeFromLeft (6);
        for (auto* take : { &takeA, &takeB })
        {
            take->setBounds (foot.removeFromLeft (64).reduced (0, 2));
            foot.removeFromLeft (4);
        }
        mutateMorph.setBounds (foot.removeFromRight (150).reduced (0, 2));
        foot.removeFromRight (4);
        morphAB.setBounds (foot.removeFromRight (110).reduced (0, 2));
        foot.removeFromRight (6);
        mutation.setBounds (foot.reduced (0, 2));
        r.removeFromBottom (4);
        r.removeFromTop (4);
        preview.setBounds (r);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (col::card);
        g.fillRect (getLocalBounds());
    }

private:
    void studioChanged() override
    {
        // the list follows the selected track and what is on it
        juce::String key = juce::String (studio.track);
        const auto all = studio.motionControls (studio.track);
        for (auto& c : all) key << "|" << (int) c.target.kind << ":" << (int) c.target.id << ":" << c.target.param;
        if (key == shown) return;
        shown = key;
        controls = all;
        const auto keep = target.getSelectedId() > 0 && target.getSelectedId() <= (int) controls.size() ? controls[(size_t) target.getSelectedId() - 1].target : Target {};
        target.clear (juce::dontSendNotification);
        juce::String last = "-";
        int first = 0, chosen = 0;
        for (int i = 0; i < (int) controls.size(); ++i)
        {
            const auto& c = controls[(size_t) i];
            if (c.device != last) target.addSectionHeading (c.device);
            last = c.device;
            target.addItem (c.name + (c.role != motion::Role::other ? "  (" + juce::String (motion::roleName (c.role)) + ")" : juce::String()), i + 1);
            if (c.target == keep) chosen = i + 1;
            if (first == 0 && c.role == motion::Role::brightness) first = i + 1;
        }
        target.setSelectedId (chosen != 0 ? chosen : first != 0 ? first : (controls.empty() ? 0 : 1), juce::dontSendNotification);
        // the sounds of the track: its instruments, then its effects
        const auto keepDevice = device.getSelectedId() > 0 && device.getSelectedId() <= (int) devices.size() ? devices[(size_t) device.getSelectedId() - 1] : Id();
        devices.clear();
        device.clear (juce::dontSendNotification);
        const auto& p = studio.doc.get();
        const auto add = [&] (const DeviceModel& d)
        {
            devices.push_back (d.id);
            device.addItem (d.label(), (int) devices.size());
            if (d.id == keepDevice) device.setSelectedId ((int) devices.size(), juce::dontSendNotification);
        };
        for (auto& c : p.channels)
            if (c.track == studio.track) add (c.inst);
        if (const auto* t = p.track (studio.track))
            for (auto& d : t->fx) add (d);
        if (device.getSelectedId() == 0 && ! devices.empty()) device.setSelectedId (1, juce::dontSendNotification);
        if (keepDevice == 0 || std::find (devices.begin(), devices.end(), keepDevice) == devices.end())
        {
            a.clear();
            b.clear();
        }
        showTaken();
        preview.repaint();
    }

    const motion::Control* chosenControl() const
    {
        const int i = target.getSelectedId() - 1;
        return i >= 0 && i < (int) controls.size() ? &controls[(size_t) i] : nullptr;
    }
    std::pair<Tick, Tick> spanNow() const { return studio.motionSpan (spanBars (span.getSelectedItemIndex())); }
    Tick rateNow() const
    {
        const auto& r = kRates[juce::jlimit (0, (int) std::size (kRates) - 1, rate.getSelectedItemIndex())];
        return r.beats < 0 ? studio.doc.get().barLength() * (Tick) -r.beats : (Tick) std::llround (r.beats * kPpq);
    }
    motion::Settings settingsNow() const
    {
        motion::Settings s;
        const auto [from, to] = spanNow();
        s.from = from;
        s.to = to;
        s.shape = (motion::Shape) juce::jlimit (0, (int) motion::Shape::count - 1, shapeBox.getSelectedItemIndex());
        s.rate = rateNow();
        s.centre = chosenControl() != nullptr ? chosenControl()->value : 0.5f;
        s.depth = (float) depth.getValue();
        s.curve = (float) curve.getValue();
        s.grow = grow.getToggleState();
        s.speedUp = speedUp.getToggleState();
        s.seed = seed;
        s.pulses = 5;
        s.stepsPerCycle = 8;
        return s;
    }
    void doGesture (motion::Gesture g)
    {
        const auto [from, to] = spanNow();
        studio.applyMotion (motion::gestureName (g), motion::gesture (g, studio.motionControls (studio.track), from, to, (float) amount.getValue(), seed), from, to);
    }
    void doShape()
    {
        const auto* c = chosenControl();
        if (c == nullptr)
        {
            studio.toast ("Choose a control for the shape first", true);
            return;
        }
        const auto s = settingsNow();
        motion::Move m { c->target, c->name, motion::shape (s), c->value };
        if (c->role == motion::Role::level)
            for (auto& q : m.points) q.value = std::min (q.value, c->value);      // never louder than it was set
        studio.applyMotion (motion::shapeName (s.shape), { m }, s.from, s.to);
    }
    Id deviceNow() const
    {
        const int i = device.getSelectedId() - 1;
        return i >= 0 && i < (int) devices.size() ? devices[(size_t) i] : 0;
    }
    std::vector<float> valuesNow() const
    {
        std::vector<float> v;
        for (auto& c : studio.deviceControls (deviceNow())) v.push_back (c.value);
        return v;
    }
    void doMorph (bool mutate)
    {
        const auto all = studio.deviceControls (deviceNow());
        if (all.empty())
        {
            studio.toast ("Choose an instrument or effect to morph first", true);
            return;
        }
        const auto [from, to] = spanNow();
        auto from_ = a.size() == all.size() && ! mutate ? a : valuesNow();
        auto to_ = mutate ? motion::mutate (all, (float) mutation.getValue(), seed) : b.size() == all.size() ? b : valuesNow();
        if (mutate)
        {
            ++seed;      // the next press is another sound
            showSeed();
        }
        studio.applyMotion (mutate ? "Mutate and morph" : "Morph", motion::morph (all, from_, to_, from, to, 0.3f), from, to);
    }
    void showSeed() { dice.setButtonText ("Dice " + juce::String (seed)); }
    void showTaken()
    {
        takeA.setButtonText (a.empty() ? "Take A" : "A taken");
        takeB.setButtonText (b.empty() ? "Take B" : "B taken");
    }

    Studio& studio;
    [[maybe_unused]] Shell& shell;
    std::vector<std::unique_ptr<juce::TextButton>> gestures;
    juce::ComboBox span, target, shapeBox, rate, device;
    juce::Slider amount, depth, curve, mutation;
    juce::TextButton dice, apply { "Apply" }, takeA { "Take A" }, takeB { "Take B" }, morphAB { "Morph A to B" }, mutateMorph { "Mutate and morph" };
    juce::ToggleButton grow { "Grow" }, speedUp { "Speed up" };
    Preview preview;
    std::vector<motion::Control> controls;
    std::vector<Id> devices;
    std::vector<float> a, b;
    juce::String shown;
    juce::uint32 seed = 1;
};
}

std::unique_ptr<juce::Component> makeMotionPanel (Studio& s, Shell& sh)
{
    return std::make_unique<MotionPanel> (s, sh);
}

void addMotionMenu (juce::PopupMenu& m, Studio& s, Id track)
{
    m.addSectionHeader ("Over the loop when it is on, else 8 bars from the playhead");
    for (int i = 0; i < (int) motion::Gesture::count; ++i)
    {
        const auto g = (motion::Gesture) i;
        m.addItem (motion::gestureName (g),
                   [&s, track, g]
                   {
                       const auto [from, to] = s.motionSpan (-1);
                       s.applyMotion (motion::gestureName (g), motion::gesture (g, s.motionControls (track), from, to, 0.7f, (juce::uint32) juce::Time::currentTimeMillis()), from,
                                      to);
                   });
    }
}
}
