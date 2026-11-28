// The modulation section of the mixer: what moves by itself, and what it moves.
#include "App/Pages.h"
#include "Core/Modulation.h"

namespace lb
{
namespace
{
class ModulationPanel final : public juce::Component, private Studio::Watcher, private juce::Timer
{
public:
    ModulationPanel (Studio& s, Shell& sh) : studio (s), shell (sh)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &which, &add, &remove, &on, &sync, &up, &rate, &shape, &source, &hz, &phase, &smooth, &attack, &release, &route })
            addChildComponent (c);
        for (auto* c : std::initializer_list<juce::Component*> { &which, &add }) c->setVisible (true);
        which.setTitle ("Modulator");
        which.setTooltip ("Which modulator is shown");
        which.setTextWhenNothingSelected ("None yet");
        which.onChange = [this]
        {
            shown = (Id) std::max (0, which.getSelectedId());
            rebuild();
        };
        add.setTooltip ("A new modulator: LFO, random, steps or envelope follower");
        add.onClick = [this]
        {
            juce::PopupMenu m;
            for (int k = 0; k < 4; ++k) m.addItem (k + 1, modKindName ((Modulator::Kind) k));
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (add),
                             [safe = juce::Component::SafePointer<ModulationPanel> (this)] (int r)
                             {
                                 if (safe == nullptr || r == 0) return;
                                 safe->shown = safe->studio.addModulator ((Modulator::Kind) (r - 1));
                                 safe->studioChanged();
                             });
        };
        remove.setTooltip ("Delete this modulator. What it moved goes back to where it was");
        remove.onClick = [this]
        {
            if (const auto* m = now())
                for (auto& r : m->routes) studio.unmodulate (shown, r.target);
            studio.doc.edit ("Delete modulator", [id = shown] (Project& p) { std::erase_if (p.modulators, [id] (auto& m) { return m.id == id; }); });
        };
        on.setTooltip ("Switch it off without losing anything");
        on.onClick = [this] { set ("Modulator", [x = on.getToggleState()] (Modulator& m) { m.on = x; }); };
        sync.setTooltip ("In time with the song, or in times a second");
        sync.onClick = [this] { set ("Modulator sync", [x = sync.getToggleState()] (Modulator& m) { m.sync = x; }); };
        up.setTooltip ("Both ways about where the control is, or only one way from it");
        up.onClick = [this] { set ("Modulator", [x = up.getToggleState()] (Modulator& m) { m.bipolar = x; }); };
        rate.setTitle ("Rate");
        rate.setTooltip ("How long one round takes");
        for (int i = 0; i < kModRates; ++i) rate.addItem (modRateName (i), i + 1);
        rate.onChange = [this] { set ("Modulator rate", [i = rate.getSelectedItemIndex()] (Modulator& m) { m.rate = std::max (0, i); }); };
        shape.setTitle ("Shape");
        shape.setTooltip ("The shape of a round");
        shape.addItemList ({ "Sine", "Triangle", "Rising", "Falling", "Square" }, 1);
        shape.onChange = [this] { set ("Modulator shape", [i = shape.getSelectedItemIndex()] (Modulator& m) { m.shape = std::max (0, i); }); };
        source.setTitle ("Listens to");
        source.setTooltip ("Whose loudness it follows");
        source.onChange = [this] { set ("Follow", [i = (Id) std::max (1, source.getSelectedId())] (Modulator& m) { m.source = i; }); };
        const auto knob = [this] (Knob& k, const char* tip, float Modulator::* field)
        {
            k.setTooltip (tip);
            k.onValueChange = [this, &k, field] { set (k.getName(), [v = (float) k.getValue(), field] (Modulator& m) { m.*field = v; }, k.getName()); };
            k.onDragEnd = [this] { studio.doc.endJoin(); };
        };
        knob (hz, "Rounds a second", &Modulator::hz);
        knob (phase, "Where a round begins", &Modulator::phase);
        knob (smooth, "Rounds off what jumps", &Modulator::smooth);
        knob (attack, "How fast it follows upwards", &Modulator::attack);
        knob (release, "How fast it follows downwards", &Modulator::release);
        hz.setSkewFactor (0.4);
        attack.setSkewFactor (0.4);
        release.setSkewFactor (0.4);
        route.setTooltip ("Make it move the control that was touched last, in a plug-in or here");
        route.onClick = [this]
        {
            if (studio.lastTouch.param < 0)
                studio.toast ("Move the control you want it to move first, then press this");
            else
                studio.modulate (shown, { Target::Kind::device, studio.lastTouch.device, studio.lastTouch.param });
        };
        studio.addListener (this);
        studioChanged();
        startTimerHz (30);
    }
    ~ModulationPanel() override { studio.removeListener (this); }
    void studioChanged() override
    {
        const auto& all = studio.doc.get().modulators;
        if (now() == nullptr) shown = all.empty() ? 0 : all.front().id;
        which.clear (juce::dontSendNotification);
        for (auto& m : all) which.addItem (m.name, (int) m.id);
        which.setSelectedId ((int) shown, juce::dontSendNotification);
        rebuild();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        fitRow (r.removeFromTop (32), { { &which, 170 }, { &add, 70 }, { &on, 70 }, { &sync, 80 }, { &up, 100 } }, { { &remove, 80 }, { &route, 150 } });
        r.removeFromTop (4);
        auto side = r.removeFromRight (juce::jlimit (200, 420, r.getWidth() * 46 / 100));
        r.removeFromRight (8);
        auto controls = r.removeFromBottom (std::min (86, r.getHeight() * 55 / 100));
        graph = r.withTrimmedBottom (4);
        auto boxes = controls.removeFromTop (30);
        for (auto* c : std::initializer_list<juce::ComboBox*> { &rate, &shape, &source })
            if (c->isVisible()) c->setBounds (boxes.removeFromLeft (std::min (120, controls.getWidth() / 2)).reduced (2));
        controls.removeFromTop (14);
        const int size = juce::jlimit (20, 34, controls.getHeight() - 12);
        for (auto* k : { &hz, &phase, &smooth, &attack, &release })
            if (k->isVisible()) k->setBounds (controls.removeFromLeft (64).withSizeKeepingCentre (size, size).withY (controls.getY()));
        routesArea = side;
        int y = side.getY() + 20;
        const int h = 30;
        for (auto& w : routes)
        {
            w->area = { side.getX(), y, side.getWidth(), h };
            w->amount.setBounds (side.getX() + side.getWidth() / 2, y, side.getWidth() / 2 - 34, h);
            w->gone.setBounds (side.getRight() - 32, y + 2, 30, h - 4);
            const bool fits = y + h <= side.getBottom();
            w->amount.setVisible (fits);
            w->gone.setVisible (fits);
            y += h;
        }
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, graph.toFloat(), 6);
        const auto* m = now();
        if (m == nullptr)
        {
            g.setColour (col::textSoft);
            g.setFont (uiFont (15));
            g.drawFittedText ("Press New for something that moves controls by itself. Then right-click any knob or fader and choose Modulate.", getLocalBounds().reduced (30),
                              juce::Justification::centred, 3);
            return;
        }
        const auto a = graph.toFloat().reduced (5);
        g.setColour (col::white.withAlpha (0.12f));
        g.fillRect (a.getX(), a.getCentreY(), a.getWidth(), 1.0f);
        const auto y = [&] (float v) { return m->bipolar ? a.getCentreY() - v * a.getHeight() / 2 : a.getBottom() - v * a.getHeight(); };
        const double round = m->sync ? modRateBeats (m->rate) : 1.0 / std::max (0.01f, m->hz);
        if (m->kind == Modulator::Kind::steps)
        {
            const float w = a.getWidth() / (float) std::max<size_t> (1, m->steps.size());
            for (size_t i = 0; i < m->steps.size(); ++i)
            {
                const auto bar = juce::Rectangle<float> (a.getX() + (float) i * w + 1, a.getBottom() - m->steps[i] * a.getHeight(), w - 2, m->steps[i] * a.getHeight());
                g.setColour (col::green.withAlpha (0.55f));
                g.fillRect (bar);
            }
        }
        if (m->kind != Modulator::Kind::follower)
        {
            juce::Path p;
            const double rounds = m->kind == Modulator::Kind::random ? 8 : 1;
            for (int x = 0; x <= (int) a.getWidth(); ++x)
            {
                const double at = x / a.getWidth() * round * rounds;
                const float v = modValue (*m, m->sync ? at : 0, m->sync ? 0 : at, 0);
                x == 0 ? p.startNewSubPath (a.getX(), y (v)) : p.lineTo (a.getX() + (float) x, y (v));
            }
            g.setColour (col::greenLight);
            g.strokePath (p, juce::PathStrokeType (2));
        }
        // where it is now
        const float v = studio.engine.modLevel (shown);
        g.setColour (col::warn);
        g.fillRect (a.getRight() - 6, std::min (y (0), y (v)), 6.0f, std::abs (y (v) - y (0)) + 1);
        g.setColour (col::ink);
        const auto word = [&] (Knob& k, const char* n)
        {
            if (! k.isVisible()) return;
            g.setFont (uiFont (12, true));
            g.drawText (n, k.getBounds().withY (k.getY() - 15).withHeight (14).expanded (18, 0), juce::Justification::centred);
        };
        word (hz, "Hz");
        word (phase, "Phase");
        word (smooth, "Smooth");
        word (attack, "Attack");
        word (release, "Release");
        g.setFont (uiFont (13, true));
        g.drawText ("Moves", routesArea.withHeight (18), juce::Justification::centredLeft);
        g.setFont (uiFont (13));
        if (routes.empty())
        {
            g.setColour (col::textSoft);
            g.drawFittedText ("Nothing yet. Right-click a knob or fader and choose Modulate, or touch a control and press Move last touched.",
                              routesArea.withTrimmedTop (24).withHeight (60), juce::Justification::topLeft, 3);
        }
        for (auto& w : routes)
            if (w->amount.isVisible()) g.drawFittedText (studio.targetName (w->target), w->area.withWidth (w->area.getWidth() / 2 - 6), juce::Justification::centredLeft, 1, 0.75f);
    }
    void mouseDown (const juce::MouseEvent& e) override { mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto* m = now();
        if (m == nullptr || m->kind != Modulator::Kind::steps || m->steps.empty() || ! graph.contains (e.getMouseDownPosition())) return;
        const auto a = graph.reduced (5);
        const int i = juce::jlimit (0, (int) m->steps.size() - 1, (e.x - a.getX()) * (int) m->steps.size() / std::max (1, a.getWidth()));
        const float v = juce::jlimit (0.0f, 1.0f, (float) (a.getBottom() - e.y) / (float) std::max (1, a.getHeight()));
        set ("Modulator steps", [i, v] (Modulator& x) { x.steps[(size_t) i] = v; }, "steps");
    }
    void mouseUp (const juce::MouseEvent&) override { studio.doc.endJoin(); }

private:
    struct Row
    {
        Target target;
        juce::Slider amount;
        juce::TextButton gone { "x" };
        juce::Rectangle<int> area;
    };
    const Modulator* now() const
    {
        for (auto& m : studio.doc.get().modulators)
            if (m.id == shown) return &m;
        return nullptr;
    }
    void set (const juce::String& name, const std::function<void (Modulator&)>& f, const juce::String& join = {})
    {
        studio.doc.edit (
            name,
            [&] (Project& p)
            {
                for (auto& m : p.modulators)
                    if (m.id == shown) f (m);
            },
            join.isEmpty() ? join : "mod " + join + juce::String (shown));
    }
    void rebuild()
    {
        const auto* m = now();
        const bool has = m != nullptr, follow = has && m->kind == Modulator::Kind::follower;
        for (auto* c : std::initializer_list<juce::Component*> { &remove, &on, &up, &route }) c->setVisible (has);
        sync.setVisible (has && ! follow);
        rate.setVisible (has && ! follow && m->sync);
        hz.setVisible (has && ! follow && ! m->sync);
        shape.setVisible (has && m->kind == Modulator::Kind::lfo);
        source.setVisible (follow);
        phase.setVisible (has && ! follow);
        smooth.setVisible (has && ! follow);
        attack.setVisible (follow);
        release.setVisible (follow);
        if (has)
        {
            on.setToggleState (m->on, juce::dontSendNotification);
            sync.setToggleState (m->sync, juce::dontSendNotification);
            up.setToggleState (m->bipolar, juce::dontSendNotification);
            rate.setSelectedItemIndex (m->rate, juce::dontSendNotification);
            shape.setSelectedItemIndex (m->shape, juce::dontSendNotification);
            const std::pair<Knob*, float> all[] = { { &hz, m->hz }, { &phase, m->phase }, { &smooth, m->smooth }, { &attack, m->attack }, { &release, m->release } };
            for (auto& [k, v] : all) k->setValue (v, juce::dontSendNotification);
            source.clear (juce::dontSendNotification);
            for (auto& t : studio.doc.get().tracks) source.addItem (t.name, (int) t.id);
            source.setSelectedId ((int) m->source, juce::dontSendNotification);
        }
        // rows are kept while their targets are the same, so that a drag is not interrupted
        bool same = has && routes.size() == m->routes.size();
        for (size_t i = 0; same && i < routes.size(); ++i) same = routes[i]->target == m->routes[i].target;
        if (! same)
        {
            routes.clear();
            if (has)
                for (auto& r : m->routes)
                {
                    auto w = std::make_unique<Row>();
                    w->target = r.target;
                    w->amount.setSliderStyle (juce::Slider::LinearHorizontal);
                    w->amount.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 22);
                    w->amount.setRange (-100, 100, 1);
                    w->amount.setDoubleClickReturnValue (true, 0);
                    w->amount.setTitle ("Amount");
                    w->amount.setTooltip ("How far, and which way, it moves " + studio.targetName (r.target));
                    auto* raw = w.get();
                    w->amount.onValueChange = [this, raw]
                    {
                        set (
                            "Modulation amount",
                            [t = raw->target, v = (float) raw->amount.getValue() / 100] (Modulator& x)
                            {
                                for (auto& q : x.routes)
                                    if (q.target == t) q.amount = v;
                            },
                            "amount");
                    };
                    w->amount.onDragEnd = [this] { studio.doc.endJoin(); };
                    w->gone.setTooltip ("Let go of " + studio.targetName (r.target));
                    w->gone.onClick = [this, t = r.target]
                    {
                        juce::MessageManager::callAsync (
                            [safe = juce::Component::SafePointer<ModulationPanel> (this), t]
                            {
                                if (safe != nullptr) safe->studio.unmodulate (safe->shown, t);
                            });
                    };
                    addAndMakeVisible (w->amount);
                    addAndMakeVisible (w->gone);
                    routes.push_back (std::move (w));
                }
        }
        if (has)
            for (size_t i = 0; i < routes.size(); ++i) routes[i]->amount.setValue (std::round (m->routes[i].amount * 100), juce::dontSendNotification);
        resized();
        repaint();
    }
    void timerCallback() override
    {
        if (isShowing() && now() != nullptr) repaint (graph);
    }
    Studio& studio;
    [[maybe_unused]] Shell& shell;
    Id shown = 0;
    juce::ComboBox which, rate, shape, source;
    juce::TextButton add { "New" }, remove { "Delete" }, route { "Move last touched" };
    juce::ToggleButton on { "On" }, sync { "Sync" }, up { "Both ways" };
    Knob hz { "Rate", 0.01, 30, 1 }, phase { "Phase", 0, 1, 0 }, smooth { "Smooth", 0, 1, 0 }, attack { "Attack", 0.1, 500, 5 }, release { "Release", 1, 2000, 120 };
    std::vector<std::unique_ptr<Row>> routes;
    juce::Rectangle<int> graph, routesArea;
};
}

std::unique_ptr<juce::Component> makeModulationPanel (Studio& s, Shell& sh)
{
    return std::make_unique<ModulationPanel> (s, sh);
}

// The part of a right-click menu that has to do with modulation. Ids from first; 40 of them.
void addModulateMenu (juce::PopupMenu& m, const Studio& s, int first)
{
    juce::PopupMenu sub;
    for (int k = 0; k < 4; ++k) sub.addItem (first + k, "New " + modKindName ((Modulator::Kind) k));
    const auto& all = s.doc.get().modulators;
    if (! all.empty()) sub.addSeparator();
    for (size_t i = 0; i < std::min<size_t> (32, all.size()); ++i) sub.addItem (first + 4 + (int) i, all[i].name);
    m.addSubMenu ("Modulate with", sub);
}

bool chooseModulate (Studio& s, const Target& t, int id, int first)
{
    const int k = id - first;
    if (k < 0 || k >= 40) return false;
    const auto& all = s.doc.get().modulators;
    const Id mod = k < 4 ? s.addModulator ((Modulator::Kind) k) : k - 4 < (int) all.size() ? all[(size_t) k - 4].id : 0;
    if (mod != 0) s.modulate (mod, t);
    return true;
}
}
