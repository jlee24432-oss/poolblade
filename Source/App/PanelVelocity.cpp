// The velocity section of the rack: a shaper for the instrument, and tools for its notes.
#include "App/Pages.h"
#include "Core/Velocity.h"

namespace lb
{
namespace
{
class VelocityPanel final : public juce::Component, private Studio::Watcher
{
public:
    VelocityPanel (Studio& s, std::function<NoteFilter()> c) : studio (s), chosen (std::move (c))
    {
        on.setTooltip ("Shape how hard this instrument is played, by the keyboard and by patterns");
        on.onClick = [this] { set ("Velocity shaper", [x = on.getToggleState()] (VelocityShape& v) { v.on = x; }, {}); };
        mode.setTitle ("Outside the range");
        mode.setTooltip ("What becomes of notes outside the range: brought into it, left out, or every note the same");
        mode.addItemList ({ "Clip", "Gate", "Fixed" }, 1);
        mode.onChange = [this] { set ("Velocity mode", [m = mode.getSelectedItemIndex()] (VelocityShape& v) { v.mode = juce::jlimit (0, 2, m); }, {}); };
        addAndMakeVisible (on);
        addAndMakeVisible (mode);
        const auto knob = [this] (Knob& k, const char* tip, float VelocityShape::* field)
        {
            k.setTooltip (tip);
            k.onValueChange = [this, &k, field] { set ("Velocity", [v = (float) k.getValue(), field] (VelocityShape& x) { x.*field = v; }, k.getName()); };
            k.onDragEnd = [this] { studio.doc.endJoin(); };
            addAndMakeVisible (k);
        };
        knob (drive, "Bends every velocity louder or softer", &VelocityShape::drive);
        knob (compand, "Towards the two ends, or towards the middle", &VelocityShape::compand);
        knob (outHigh, "The hardest that comes out", &VelocityShape::outHigh);
        knob (outLow, "The softest that comes out", &VelocityShape::outLow);
        knob (lowest, "Where the range it listens to begins", &VelocityShape::lowest);
        knob (range, "How wide the range it listens to is", &VelocityShape::range);
        knob (random, "A little different every time", &VelocityShape::random);
        struct Tool
        {
            const char *name, *tip;
            std::function<void (std::vector<Note>&, const NoteFilter&)> act;
        };
        const std::vector<Tool> tools {
            { "Set", "Give the chosen notes, or all, the value on the slider", [this] (auto& l, auto& f) { velocitySet (l, f, value()); } },
            { "Random", "Change each by up to the value on the slider, either way",
              [this] (auto& l, auto& f) { velocityRandom (l, f, value() * 0.5f, (juce::uint32) juce::Time::getMillisecondCounter()); } },
            { "Ramp up", "From soft to the value on the slider, along time", [this] (auto& l, auto& f) { velocityRamp (l, f, 0.15f, value()); } },
            { "Ramp down", "From the value on the slider to soft, along time", [this] (auto& l, auto& f) { velocityRamp (l, f, value(), 0.15f); } },
            { "Even out", "Nearer to each other", [] (auto& l, auto& f) { velocityScale (l, f, 0.6f); } },
            { "Contrast", "Further from each other", [] (auto& l, auto& f) { velocityScale (l, f, 1.5f); } },
            { "-5", "Softer by 5", [] (auto& l, auto& f) { velocityAdd (l, f, -5.0f / 127); } },
            { "+5", "Harder by 5", [] (auto& l, auto& f) { velocityAdd (l, f, 5.0f / 127); } },
            { "Range", "Each time it is played, up to this much different (the slider). 1 takes it off",
              [this] (auto& l, auto& f)
              {
                  for (auto& n : l)
                      if (f (n)) n.deviation = value() < 0.012f ? 0.0f : value() * 0.5f;
              } },
            { "Chance", "How likely the notes are to be played at all (the slider)",
              [this] (auto& l, auto& f)
              {
                  for (auto& n : l)
                      if (f (n)) n.chance = value();
              } },
            { "Release", "How fast the key is let go (the slider)",
              [this] (auto& l, auto& f)
              {
                  for (auto& n : l)
                      if (f (n)) n.release = value();
              } },
        };
        for (auto& t : tools)
        {
            buttons.push_back (std::make_unique<juce::TextButton> (t.name));
            auto* b = buttons.back().get();
            b->setTooltip (t.tip);
            b->onClick = [this, act = t.act, name = juce::String (t.name)]
            {
                const auto f = chosen();
                studio.doc.edit ("Velocity: " + name,
                                 [&] (Project& p)
                                 {
                                     auto* x = p.editPattern (studio.pattern);
                                     if (x == nullptr) return;
                                     if (auto it = x->notes.find (studio.channel); it != x->notes.end()) act (it->second, f);
                                 });
            };
            addAndMakeVisible (*b);
        }
        amount.setTitle ("Velocity value");
        amount.setTooltip ("The value the buttons use, 1 to 127");
        amount.setSliderStyle (juce::Slider::LinearHorizontal);
        amount.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 24);
        amount.setRange (1, 127, 1);
        amount.setValue (100, juce::dontSendNotification);
        addAndMakeVisible (amount);
        studio.addListener (this);
        studioChanged();
    }
    ~VelocityPanel() override { studio.removeListener (this); }
    void studioChanged() override
    {
        const auto* c = studio.selectedChannel();
        const VelocityShape v = c != nullptr ? c->velocity : VelocityShape();
        on.setToggleState (v.on, juce::dontSendNotification);
        on.setEnabled (c != nullptr);
        mode.setSelectedItemIndex (v.mode, juce::dontSendNotification);
        const std::pair<Knob*, float> all[] = { { &drive, v.drive },   { &compand, v.compand }, { &outHigh, v.outHigh }, { &outLow, v.outLow },
                                                { &lowest, v.lowest }, { &range, v.range },     { &random, v.random } };
        for (auto& [k, x] : all)
        {
            k->setValue (x, juce::dontSendNotification);
            k->setEnabled (v.on);
        }
        mode.setEnabled (v.on);
        repaint();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        auto tools = r.removeFromRight (juce::jlimit (170, 300, r.getWidth() * 34 / 100));
        r.removeFromRight (10);
        toolHead = tools.removeFromTop (18);
        amount.setBounds (tools.removeFromTop (30));
        const int cols = 3, rows = ((int) buttons.size() + cols - 1) / cols, h = juce::jlimit (20, 34, tools.getHeight() / rows);
        for (size_t i = 0; i < buttons.size(); ++i)
            buttons[i]->setBounds (
                juce::Rectangle<int> (tools.getX() + (int) i % cols * (tools.getWidth() / cols), tools.getY() + (int) i / cols * h, tools.getWidth() / cols, h).reduced (2));
        graph = r.removeFromLeft (std::min ({ r.getHeight(), r.getWidth() / 3, 190 })).reduced (2);
        r.removeFromLeft (8);
        auto top = r.removeFromTop (32);
        on.setBounds (top.removeFromLeft (std::min (130, top.getWidth() / 2)));
        mode.setBounds (top.removeFromLeft (std::min (110, top.getWidth())).reduced (2));
        Knob* all[] = { &drive, &compand, &outHigh, &outLow, &lowest, &range, &random };
        const int across = r.getWidth() >= 7 * 56 ? 7 : 4, w = r.getWidth() / across, kh = std::min (78, r.getHeight() / (across == 7 ? 1 : 2));
        const int size = juce::jlimit (22, 44, kh - 34);
        for (int i = 0; i < 7; ++i) all[i]->setBounds (r.getX() + i % across * w + (w - size) / 2, r.getY() + i / across * kh + 17, size, size);
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, graph.toFloat(), 6);
        const auto* c = studio.selectedChannel();
        if (c == nullptr) return;
        const auto& v = c->velocity;
        const auto a = graph.toFloat().reduced (6);
        g.setColour (col::white.withAlpha (0.12f));
        g.drawLine (a.getX(), a.getBottom(), a.getRight(), a.getY());
        juce::Path p;
        bool pen = false;
        for (float x = 0; x <= 1.0001f; x += 1.0f / 100)
        {
            const float y = shapedVelocity (v, std::max (0.008f, x));
            if (y < 0)
            {
                pen = false;
                continue;
            }
            const juce::Point<float> at (a.getX() + x * a.getWidth(), a.getBottom() - y * a.getHeight());
            pen ? p.lineTo (at) : p.startNewSubPath (at);
            pen = true;
        }
        if (v.on && v.random > 0)
        {
            g.setColour (col::greenLight.withAlpha (0.18f));
            g.strokePath (p, juce::PathStrokeType (2 + v.random * 2 * a.getHeight()));
        }
        g.setColour (v.on ? col::greenLight : col::silverDark);
        g.strokePath (p, juce::PathStrokeType (2.5f));
        g.setColour (col::ink);
        const auto word = [&] (Knob& k, const char* name, const juce::String& value)
        {
            g.setColour (k.isEnabled() ? col::ink : col::textSoft);
            g.setFont (uiFont (12, true));
            g.drawText (name, k.getBounds().withY (k.getY() - 16).withHeight (15).expanded (16, 0), juce::Justification::centred);
            g.setFont (uiFont (11));
            g.drawText (value, k.getBounds().withY (k.getBottom()).withHeight (13).expanded (16, 0), juce::Justification::centred);
        };
        const auto n = [] (double x) { return juce::String ((int) std::lround (x * 127)); };
        const auto pc = [] (double x) { return juce::String ((int) std::lround (x * 100)) + "%"; };
        word (drive, "Drive", pc (drive.getValue()));
        word (compand, "Compand", pc (compand.getValue()));
        word (outHigh, "Out hi", n (outHigh.getValue()));
        word (outLow, "Out low", n (outLow.getValue()));
        word (lowest, "Lowest", n (lowest.getValue()));
        word (range, "Range", n (range.getValue()));
        word (random, "Random", n (random.getValue()));
        g.setColour (col::ink);
        g.setFont (uiFont (13, true));
        g.drawFittedText ("Chosen notes, or all", toolHead, juce::Justification::centredLeft, 1, 0.8f);
    }

private:
    float value() const { return (float) amount.getValue() / 127; }
    void set (const juce::String& name, const std::function<void (VelocityShape&)>& f, const juce::String& join)
    {
        studio.doc.edit (
            name,
            [&] (Project& p)
            {
                if (auto* c = p.channel (studio.channel)) f (c->velocity);
            },
            join.isEmpty() ? join : "velocity " + join);
    }
    Studio& studio;
    std::function<NoteFilter()> chosen;
    juce::ToggleButton on { "Shaper" };
    juce::ComboBox mode;
    Knob drive { "Drive", -1, 1, 0 }, compand { "Compand", -1, 1, 0 }, outHigh { "Out hi", 1.0 / 127, 1, 1 }, outLow { "Out low", 1.0 / 127, 1, 1.0 / 127 },
        lowest { "Lowest", 0, 1, 0 }, range { "Range", 0, 1, 1 }, random { "Random", 0, 0.5, 0 };
    std::vector<std::unique_ptr<juce::TextButton>> buttons;
    juce::Slider amount;
    juce::Rectangle<int> graph, toolHead;
};
}

std::unique_ptr<juce::Component> makeVelocityPanel (Studio& s, std::function<std::function<bool (const Note&)>()> chosen)
{
    return std::make_unique<VelocityPanel> (s, std::move (chosen));
}
}
