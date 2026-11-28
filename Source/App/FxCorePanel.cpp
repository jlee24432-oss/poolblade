// FX CORE: six effects side by side, one big knob each. Fine-tune shows what else there is.
#include "App/Pages.h"
#include "Engine/FxCore.h"

namespace lb
{
namespace
{
juce::Colour groupColour (int g)
{
    static const juce::uint32 c[] = { 0xff5a7088, 0xffff4d2e, 0xffffc400, 0xff00ffa3, 0xff00b8ff, 0xff8f6bff, 0xffff2e97 };
    return col::themed (c[juce::jlimit (0, 6, g)]);
}

class CorePanel final : public juce::Component
{
public:
    CorePanel (Studio& s, Id d) : studio (s), id (d)
    {
        for (int i = kCoreDial; i < kCoreDial + 7; ++i) makeKnob (i);
        for (int q = 0; q < kCoreSlots; ++q)
        {
            auto& c = cards[(size_t) q];
            for (int k = 1; k < kCorePerSlot; ++k) makeKnob (q * kCorePerSlot + k);
            for (auto* b : { &c.name, &c.before, &c.after, &c.on }) addAndMakeVisible (b);
            c.name.onClick = [this, q] { slotMenu (q); };
            c.before.setButtonText ("<");
            c.after.setButtonText (">");
            c.before.setTooltip ("The effect before in the list");
            c.after.setTooltip ("The next effect in the list");
            c.before.setTitle ("Slot " + juce::String (q + 1) + ": effect before");
            c.after.setTitle ("Slot " + juce::String (q + 1) + ": next effect");
            c.before.onClick = [this, q] { choose (q, (type (q) + kCoreEffects - 1) % kCoreEffects); };
            c.after.onClick = [this, q] { choose (q, (type (q) + 1) % kCoreEffects); };
            c.on.onClick = [this, q]
            {
                if (held (q)) return;
                if (type (q) == 0) return slotMenu (q);
                const int i = q * kCorePerSlot + 1;
                const float v = value (i);
                if (v > 0.005f) cards[(size_t) q].last = v;
                set (i, v > 0.005f ? 0.0f : cards[(size_t) q].last);
                studio.doc.endJoin();
                follow();
                repaint();
            };
            c.on.onStateChange = [this, q]
            {
                auto& x = cards[(size_t) q];
                const bool down = x.on.isDown();
                if (down == x.down) return;
                x.down = down;
                if (! held (q)) return;
                set (q * kCorePerSlot + 1, down ? 1.0f : 0.0f);
                if (! down) studio.doc.endJoin();
            };
        }
        for (auto* b : { &rig, &rigBefore, &rigAfter, &fine }) addAndMakeVisible (b);
        rig.setTooltip ("Twenty ready-made sounds. Choosing one fills the six slots");
        rig.onClick = [this] { rigMenu(); };
        rigBefore.setTooltip ("The sound before");
        rigAfter.setTooltip ("The next sound");
        rigBefore.setTitle ("Sound before");
        rigAfter.setTitle ("Next sound");
        rigBefore.onClick = [this] { stepRig (-1); };
        rigAfter.onClick = [this] { stepRig (1); };
        fine.setClickingTogglesState (true);
        fine.setToggleState (fineOn, juce::dontSendNotification);
        fine.setTooltip ("Two more knobs for each effect, and the output knobs");
        fine.onClick = [this]
        {
            fineOn = fine.getToggleState();
            resized();
            repaint();
        };
        follow();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 4);
        auto top = r.removeFromTop (28);
        top.removeFromLeft (120);
        rigBefore.setBounds (top.removeFromLeft (28).reduced (1));
        rig.setBounds (top.removeFromLeft (190).reduced (1));
        rigAfter.setBounds (top.removeFromLeft (28).reduced (1));
        fine.setBounds (top.removeFromRight (100).reduced (1));
        r.removeFromBottom (28);      // where the mixer has its own buttons
        r.removeFromTop (2);
        knob (kCoreDial).area = r.removeFromLeft (112).reduced (6, 2);
        const auto side = r.removeFromRight (fineOn ? 174 : 74);
        for (int i = 1; i < 7; ++i)
        {
            auto& k = knob (kCoreDial + i);
            const bool shown = fineOn || i >= 5;
            k.knob.setVisible (shown);
            if (! shown) continue;
            const int cols = fineOn ? 3 : 1, n = fineOn ? i - 1 : i - 5;
            const int w = side.getWidth() / cols, h = side.getHeight() / 2;
            k.area = { side.getX() + n % cols * w, side.getY() + n / cols * h, w, h };
        }
        const int w = r.getWidth() / kCoreSlots;
        for (int q = 0; q < kCoreSlots; ++q)
        {
            auto& c = cards[(size_t) q];
            c.area = juce::Rectangle<int> (r.getX() + q * w, r.getY(), w, r.getHeight()).reduced (2, 0);
            auto a = c.area.reduced (3, 3);
            auto h = a.removeFromTop (24);
            c.before.setBounds (h.removeFromLeft (20));
            c.after.setBounds (h.removeFromRight (20));
            c.name.setBounds (h.reduced (1, 0));
            c.on.setBounds (a.removeFromBottom (24).reduced (4, 1));
            auto& amount = knob (q * kCorePerSlot + 1);
            auto &ka = knob (q * kCorePerSlot + 2), &kb = knob (q * kCorePerSlot + 3);
            ka.knob.setVisible (fineOn);
            kb.knob.setVisible (fineOn);
            c.about = {};
            if (! fineOn)
            {
                if (a.getHeight() >= 100) c.about = a.removeFromBottom (44).reduced (3, 0);
                amount.area = a;
            }
            else if (a.getHeight() >= 120)
            {
                amount.area = a.removeFromTop (a.getHeight() / 2);
                ka.area = a.removeFromLeft (a.getWidth() / 2);
                kb.area = a;
            }
            else
            {
                const int third = a.getWidth() / 3;
                amount.area = a.removeFromLeft (third);
                ka.area = a.removeFromLeft (third);
                kb.area = a;
            }
        }
        for (auto& k : knobs)
        {
            auto a = k->area;
            a.removeFromBottom (kWords);
            const int s = std::max (16, std::min ({ a.getWidth(), a.getHeight(), 96 }));
            k->knob.setBounds (a.withSizeKeepingCentre (s, s));
        }
        follow();
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 8);
        const auto* m = model();
        if (m == nullptr) return;
        follow();
        g.setColour (col::text);
        g.setFont (uiFont (15, true));
        g.drawFittedText (juce::String ("FX CORE") + (m->bypass ? " (off)" : ""), 14, 8, 108, 20, juce::Justification::centredLeft, 1, 0.75f);
        for (int q = 0; q < kCoreSlots; ++q)
        {
            const auto& c = cards[(size_t) q];
            const int t = type (q);
            const bool on = value (q * kCorePerSlot + 1) > 0.005f && t != 0;
            const auto colour = groupColour (coreGroupIndex (t));
            const auto p = cutCorners (c.area.toFloat(), 7);
            g.setColour (colour.withAlpha (on ? 0.14f : 0.04f));
            g.fillPath (p);
            g.setColour (colour.withAlpha (on ? 0.9f : 0.35f));
            g.strokePath (p, juce::PathStrokeType (1.2f));
            if (! c.about.isEmpty())
            {
                g.setColour (on ? col::text : col::textSoft);
                g.setFont (uiFont (12));
                g.drawFittedText (coreAbout (t), c.about, juce::Justification::centred, 3, 0.8f);
            }
        }
        for (auto& k : knobs)
        {
            if (! k->knob.isVisible()) continue;
            auto a = k->area;
            auto t = a.removeFromBottom (kWords);
            g.setColour (col::text);
            g.setFont (uiFont (12, true));
            g.drawFittedText (k->param >= kCoreDial ? juce::String (kindInfo (DeviceKind::core).params[(size_t) k->param].name)
                                                    : coreKnob (type (k->param / kCorePerSlot), k->param % kCorePerSlot),
                              t.removeFromTop (14), juce::Justification::centred, 1, 0.6f);
            g.setColour (col::textSoft);
            g.setFont (uiFont (11));
            g.drawFittedText (coreParamValue (*m, k->param), t, juce::Justification::centred, 1, 0.6f);
        }
    }

private:
    static constexpr int kWords = 27;
    struct Item
    {
        int param;
        Knob knob;
        juce::Rectangle<int> area;
        Item (int p, float def) : param (p), knob ("Knob", 0, 1, def) {}
    };
    struct Card
    {
        juce::TextButton name, before, after, on;
        juce::Rectangle<int> area, about;
        float last = 0.5f;
        bool down = false;
    };
    const DeviceModel* model() const
    {
        const auto* m = studio.doc.get().device (id);
        return m != nullptr && m->kind == DeviceKind::core ? m : nullptr;
    }
    float value (int i) const
    {
        const auto* m = model();
        return m != nullptr ? m->params[(size_t) i] : 0;
    }
    int type (int q) const { return juce::jlimit (0, kCoreEffects - 1, (int) value (q * kCorePerSlot)); }
    bool held (int q) const { return type (q) == kCoreStutter || type (q) == kCorePowerCut; }
    Item& knob (int param)
    {
        for (auto& k : knobs)
            if (k->param == param) return *k;
        jassertfalse;
        return *knobs.front();
    }
    void set (int i, float v) { studio.setTarget ({ Target::Kind::device, id, i }, v, true); }
    void makeKnob (int i)
    {
        auto k = std::make_unique<Item> (i, kindInfo (DeviceKind::core).params[(size_t) i].def);
        auto* raw = k.get();
        k->knob.onValueChange = [this, raw]
        {
            studio.lastTouch = { id, raw->param, studio.targetName ({ Target::Kind::device, id, raw->param }) };
            set (raw->param, (float) raw->knob.getValue());
            repaint();
        };
        k->knob.onDragEnd = [this] { studio.doc.endJoin(); };
        k->knob.setPopupMenuEnabled (false);
        k->knob.addMouseListener (this, false);
        addAndMakeVisible (k->knob);
        knobs.push_back (std::move (k));
    }
    // the words on everything, for the effects that are in now
    void follow()
    {
        const auto* m = model();
        if (m == nullptr) return;
        for (auto& k : knobs)
        {
            if (! k->knob.isMouseButtonDown()) k->knob.setValue (studio.targetValue ({ Target::Kind::device, id, k->param }), juce::dontSendNotification);
            const auto name = coreParamName (*m, k->param), help = coreParamHelp (*m, k->param);
            if (k->knob.getTitle() != name) k->knob.setTitle (name);
            if (k->knob.getTooltip() != help) k->knob.setTooltip (help);
            if (k->param < kCoreDial) k->knob.setEnabled (type (k->param / kCorePerSlot) != 0);
        }
        for (int q = 0; q < kCoreSlots; ++q)
        {
            auto& c = cards[(size_t) q];
            const int t = type (q);
            const bool on = value (q * kCorePerSlot + 1) > 0.005f;
            c.name.setButtonText (t == 0 ? juce::String ("+ Add") : coreEffect (t));
            const auto title = "Slot " + juce::String (q + 1) + ": " + (t == 0 ? juce::String ("empty") : coreEffect (t));
            if (c.name.getTitle() != title) c.name.setTitle (title);
            const auto tip = coreAbout (t) + (t == 0 ? "" : " Click to change it, move it or take it out");
            if (c.name.getTooltip() != tip) c.name.setTooltip (tip);
            c.on.setEnabled (t != 0);
            c.on.setButtonText (t == 0 ? "Empty" : held (q) ? "Hold" : on ? "On" : "Off");
            c.on.setToggleState (t != 0 && on, juce::dontSendNotification);
            const juce::String what (held (q) ? "Hold it down to play it. Let go to stop" : "Turns this effect on or off. Its amount is kept");
            if (c.on.getTooltip() != what) c.on.setTooltip (what);
            c.on.setColour (juce::TextButton::buttonOnColourId, groupColour (coreGroupIndex (t)));
        }
        const int r = findCoreRig (*m);
        rig.setButtonText (r >= 0 ? coreRigName (r) : juce::String ("Your own sound"));
    }
    void choose (int q, int t)
    {
        studio.doc.edit ("Effect",
                         [this, q, t] (Project& p)
                         {
                             auto* d = p.device (id);
                             if (d == nullptr) return;
                             auto* v = d->params.data() + q * kCorePerSlot;
                             v[0] = (float) t;
                             // begins at a setting that is heard; the held ones wait
                             if (t == kCoreStutter || t == kCorePowerCut || t == 0)
                                 v[1] = 0;
                             else if (v[1] <= 0.005f)
                                 v[1] = 0.4f;
                             v[2] = v[3] = 0.5f;
                         });
        follow();
        repaint();
    }
    void move (int q, int by)
    {
        studio.doc.edit ("Move effect",
                         [this, q, by] (Project& p)
                         {
                             if (auto* d = p.device (id))
                                 std::swap_ranges (d->params.begin() + q * kCorePerSlot, d->params.begin() + (q + 1) * kCorePerSlot, d->params.begin() + (q + by) * kCorePerSlot);
                         });
        follow();
        repaint();
    }
    void slotMenu (int q)
    {
        juce::PopupMenu m;
        const int now = type (q);
        if (now != 0)
        {
            m.addItem (1, "Take " + coreEffect (now) + " out");
            m.addItem (2, "Move left", q > 0);
            m.addItem (3, "Move right", q + 1 < kCoreSlots);
            m.addSeparator();
        }
        for (int g = 1; g <= 6; ++g)
        {
            juce::PopupMenu sub;
            juce::String name;
            for (int t = 1; t < kCoreEffects; ++t)
                if (coreGroupIndex (t) == g)
                {
                    sub.addItem (100 + t, coreEffect (t) + "  -  " + coreAbout (t), true, t == now);
                    name = coreGroup (t);
                }
            m.addSubMenu (name, sub);
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (cards[(size_t) q].name),
                         [safe = juce::Component::SafePointer<CorePanel> (this), q] (int r)
                         {
                             if (safe == nullptr) return;
                             if (r >= 100) safe->choose (q, r - 100);
                             if (r == 1) safe->choose (q, 0);
                             if (r == 2) safe->move (q, -1);
                             if (r == 3) safe->move (q, 1);
                         });
    }
    void useRig (int r)
    {
        studio.doc.edit ("FX CORE sound",
                         [this, r] (Project& p)
                         {
                             if (auto* d = p.device (id)) setCoreRig (*d, r);
                         });
        follow();
        repaint();
    }
    void stepRig (int by)
    {
        const auto* m = model();
        if (m == nullptr) return;
        const int r = findCoreRig (*m);
        useRig (r < 0 ? (by > 0 ? 0 : kCoreRigs - 1) : (r + by + kCoreRigs) % kCoreRigs);
    }
    void rigMenu()
    {
        const auto* d = model();
        if (d == nullptr) return;
        juce::PopupMenu m;
        const int now = findCoreRig (*d);
        for (int r = 0; r < kCoreRigs; ++r)
        {
            DeviceModel x;
            x.params = d->params;
            setCoreRig (x, r);
            juce::StringArray in;
            for (int q = 0; q < kCoreSlots; ++q)
                if (const int t = (int) x.params[(size_t) (q * kCorePerSlot)]; t != 0) in.add (coreEffect (t));
            m.addItem (r + 1, coreRigName (r) + "  -  " + (in.isEmpty() ? juce::String ("all six empty") : in.joinIntoString (", ")), true, r == now);
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (rig),
                         [safe = juce::Component::SafePointer<CorePanel> (this)] (int r)
                         {
                             if (safe != nullptr && r > 0) safe->useRig (r - 1);
                         });
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isRightButtonDown()) return;
        for (auto& k : knobs)
            if (e.eventComponent == &k->knob)
            {
                juce::PopupMenu m;
                m.addSectionHeader (k->knob.getTitle());
                m.addItem (1, "Automate");
                m.addItem (2, "Learn from a MIDI knob");
                addModulateMenu (m, studio, 100);
                const Target t { Target::Kind::device, id, k->param };
                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (k->knob),
                                 [s = &studio, t] (int r)
                                 {
                                     if (r == 1) s->automate (t);
                                     if (r == 2) s->learn (t);
                                     chooseModulate (*s, t, r, 100);
                                 });
            }
    }
    static inline bool fineOn = false;
    Studio& studio;
    const Id id;
    std::array<Card, kCoreSlots> cards;
    std::vector<std::unique_ptr<Item>> knobs;
    juce::TextButton rig, rigBefore { "<" }, rigAfter { ">" }, fine { "Fine-tune" };
};

// ================================================================ the effects of a track, from anywhere
constexpr int kItem = 800;      // the entries do their own work; this only has to mean nothing to the menus they are in

void act (juce::PopupMenu& m, const juce::String& text, bool enabled, std::function<void()> f)
{
    juce::PopupMenu::Item i (text);
    i.itemID = kItem;
    i.isEnabled = enabled;
    i.action = std::move (f);
    m.addItem (std::move (i));
}

void fill (juce::PopupMenu& m, Studio& s, Shell& sh, Id track, Id id)
{
    const auto* t = s.doc.get().track (track);
    const auto* d = s.doc.get().device (id);
    if (t == nullptr || d == nullptr) return;
    int at = 0;
    while (at < (int) t->fx.size() && t->fx[(size_t) at].id != id) ++at;
    act (m, "Remove " + d->label(), true, [&s, id] { removeEffect (s, id); });
    act (m, d->bypass ? "Switch on" : "Switch off", true,
         [&s, id]
         {
             s.doc.edit ("Bypass",
                         [id] (Project& p)
                         {
                             if (auto* x = p.device (id)) x->bypass = ! x->bypass;
                         });
         });
    act (m, "Open", true,
         [&s, &sh, track, id]
         {
             const auto* x = s.doc.get().device (id);
             if (x == nullptr) return;
             s.selectTrack (track);
             if (x->kind == DeviceKind::plugin)
                 s.openEditor (id);
             else
                 sh.showPage ("Mixer");
         });
    const auto shift = [&s, id] (int by)
    {
        s.doc.edit ("Move device",
                    [=] (Project& p)
                    {
                        for (auto& x : p.tracks)
                            for (int i = 0; i < (int) x.fx.size(); ++i)
                                if (x.fx[(size_t) i].id == id)
                                {
                                    if (const int j = i + by; j >= 0 && j < (int) x.fx.size()) std::swap (x.fx[(size_t) i], x.fx[(size_t) j]);
                                    return;
                                }
                    });
    };
    act (m, "Move earlier", at > 0, [shift] { shift (-1); });
    act (m, "Move later", at + 1 < (int) t->fx.size(), [shift] { shift (1); });
}
}

std::unique_ptr<juce::Component> makeCorePanel (Studio& s, Id d)
{
    return std::make_unique<CorePanel> (s, d);
}

void removeEffect (Studio& s, Id id)
{
    const auto* d = s.doc.get().device (id);
    if (d == nullptr) return;
    const auto name = d->label();
    s.removeDevice (id);
    s.toast (name + " removed. Ctrl+Z brings it back");
}

void effectMenu (juce::PopupMenu& m, Studio& s, Shell& sh, Id track, Id device)
{
    if (const auto* d = s.doc.get().device (device)) m.addSectionHeader (d->label());
    fill (m, s, sh, track, device);
}

void addEffectsMenu (juce::PopupMenu& m, Studio& s, Shell& sh, Id track, juce::Component& near_, bool removals)
{
    const auto* t = s.doc.get().track (track);
    if (t == nullptr) return;
    juce::PopupMenu list;
    for (auto& d : t->fx)
    {
        juce::PopupMenu one;
        fill (one, s, sh, track, d.id);
        list.addSubMenu (d.label() + (d.bypass ? " (off)" : ""), one);
    }
    if (! t->fx.empty()) list.addSeparator();
    act (list, "Add effect...", t->fx.size() < (size_t) kMaxFx,
         [&s, track, safe = juce::Component::SafePointer<juce::Component> (&near_)]
         {
             if (safe == nullptr) return;
             s.selectTrack (track);
             showDeviceMenu (s, *safe, false, [&s, track] (const PluginRef& r) { s.addEffect (track, r); }, [&s, track] (DeviceKind k) { s.addEffect (track, k); });
         });
    m.addSubMenu ("Effects (" + juce::String ((int) t->fx.size()) + ")", list);
    if (removals)
        for (auto& d : t->fx) act (m, "Remove " + d.label(), true, [&s, id = d.id] { removeEffect (s, id); });
    m.addSeparator();
}
}
