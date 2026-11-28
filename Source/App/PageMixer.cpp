// The mixer, its device chains, and the panel of a built-in device.
#include "App/Pages.h"
#include "Engine/Loopers.h"
#include <set>

namespace lb
{
namespace
{
// ================================================================ device panel
class DevicePanel final : public juce::Component, private juce::Timer
{
public:
    DevicePanel (Studio& s, Shell& sh, Id d) : studio (s), shell (sh), id (d)
    {
        const auto* m = s.doc.get().device (d);
        if (m == nullptr) return;
        isPlugin = m->kind == DeviceKind::plugin;
        if (isPlugin)
        {
            addAndMakeVisible (openButton);
            openButton.setColour (juce::TextButton::buttonColourId, col::green);
            openButton.onClick = [this] { studio.openEditor (id); };
            // the first knobs of the plug-in, the same ones the hardware knobs play
            const auto useful = s.usefulParams (d);
            for (size_t i = 0; i < useful.size() && i < 16; ++i) addKnob (useful[i].second, { Target::Kind::device, d, useful[i].first }, nullptr);
        }
        else
        {
            const auto& info = kindInfo (m->kind).params;
            if (m->kind == DeviceKind::rack)
            {
                // its macros by their names, then a level and a switch for each chain it has
                const auto label = [m] (int i, const juce::String& otherwise) { return (size_t) i < m->labels.size() && m->labels[(size_t) i].isNotEmpty() ? m->labels[(size_t) i] : otherwise; };
                for (int k = 0; k < 8; ++k) addKnob (label (k, info[(size_t) k].name), { Target::Kind::device, d, k }, &info[(size_t) k]);
                for (int c = 0; c < 8; ++c)
                    if ((size_t) (8 + c) < m->labels.size() && m->labels[(size_t) (8 + c)].isNotEmpty())
                    {
                        addKnob (m->labels[(size_t) (8 + c)], { Target::Kind::device, d, 8 + c }, &info[(size_t) (8 + c)]);
                        addKnob (m->labels[(size_t) (8 + c)] + " on", { Target::Kind::device, d, 16 + c }, &info[(size_t) (16 + c)]);
                    }
                return;
            }
            if (m->kind == DeviceKind::looper)
            {
                const std::pair<const char*, const char*> names[] = { { "Record", "Record; again to finish, then overdub or play. The one button for everything" },
                                                                      { "Stop", "Stops at once. The loop stays" },
                                                                      { "Undo", "Takes the last overdub away, or brings it back" },
                                                                      { "Clear", "Empties the looper" },
                                                                      { "To playlist", "Puts the loop in the playlist as an audio clip, so that it is saved with the song" } };
                for (int b = 0; b < 5; ++b)
                {
                    loopButtons.push_back (std::make_unique<juce::TextButton> (names[b].first));
                    auto* x = loopButtons.back().get();
                    x->setTooltip (names[b].second);
                    x->onClick = [this, b]
                    {
                        if (b == 4)
                            studio.looperToClip (id);
                        else if (auto* dev = studio.engine.builder.device (id))
                            dev->pressed |= 1 << b;
                    };
                    addAndMakeVisible (*x);
                }
                startTimerHz (20);
            }
            for (size_t i = 0; i < info.size(); ++i) addKnob (info[i].name, { Target::Kind::device, d, (int) i }, &info[i]);
        }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 6);
        r.removeFromTop (24);
        if (isPlugin) openButton.setBounds (r.removeFromLeft (110).withSizeKeepingCentre (104, 44));
        if (! loopButtons.empty())
        {
            auto row = r.removeFromTop (34);
            ring = row.removeFromLeft (34).reduced (2);
            const int each = std::min (100, row.getWidth() / 5);
            for (auto& b : loopButtons) b->setBounds (row.removeFromLeft (each).reduced (2));
            r.removeFromTop (2);
        }
        if (knobs.empty()) return;
        const int n = (int) knobs.size();
        int cols = juce::jlimit (1, n, r.getWidth() / 74);
        const int rows = (n + cols - 1) / cols;
        const int h = std::min (96, r.getHeight() / std::max (1, rows)), w = std::min (92, r.getWidth() / cols);
        for (int i = 0; i < n; ++i)
        {
            auto c = juce::Rectangle<int> (r.getX() + (i % cols) * w, r.getY() + (i / cols) * h, w, h);
            knobs[(size_t) i]->area = c;
            knobs[(size_t) i]->knob.setBounds (c.withTrimmedBottom (28).reduced (4, 2));
        }
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 8);
        const auto* m = studio.doc.get().device (id);
        if (m == nullptr) return;
        g.setColour (col::text);
        g.setFont (uiFont (15, true));
        g.drawFittedText (m->label() + (m->bypass ? "  (bypassed)" : ""), 14, 5, getWidth() - (m->kind == DeviceKind::compressor || m->kind == DeviceKind::limiter ? 94 : 28), 20,
                          juce::Justification::centredLeft, 1, 0.8f);
        if (const auto why = studio.missingReason (id); why.isNotEmpty())
        {
            g.setColour (col::themed (0xffffb0a8));
            g.drawFittedText (why + ". Its settings are kept.", getLocalBounds().reduced (20).withTrimmedTop (20), juce::Justification::centred, 3);
            return;
        }
        if (! loopButtons.empty())
            if (auto* l = dynamic_cast<Looper*> (studio.engine.builder.device (id)))
            {
                const int state = l->getState();
                const auto colour = state == Looper::recording ? col::bad : state == Looper::overdubbing ? col::warn : state == Looper::playing ? col::greenLight : col::silverDark;
                juce::Path circle, done;
                const auto c = ring.toFloat().reduced (3);
                circle.addEllipse (c);
                done.addCentredArc (c.getCentreX(), c.getCentreY(), c.getWidth() / 2, c.getHeight() / 2, 0, 0, l->getPlace() * juce::MathConstants<float>::twoPi, true);
                g.setColour (col::silverDark.withAlpha (0.4f));
                g.strokePath (circle, juce::PathStrokeType (2));
                g.setColour (l->isWaiting() && juce::Time::getMillisecondCounter() / 160 % 2 == 0 ? col::white : colour);
                g.strokePath (done, juce::PathStrokeType (4));
                if (l->getSeconds() > 0 && getWidth() > 300)
                {
                    g.setColour (col::textSoft);
                    g.setFont (uiFont (12));
                    g.drawText (juce::String (l->getSeconds(), 2) + " s", getWidth() - 100, 5, 86, 20, juce::Justification::centredRight);
                }
            }
        for (auto& k : knobs)
        {
            const float v = studio.targetValue (k->target);
            if (! k->knob.isMouseButtonDown() && std::abs (k->knob.getValue() - v) > 1e-4) k->knob.setValue (v, juce::dontSendNotification);
            auto label = k->area.withTop (k->area.getBottom() - 28);
            if (k->area.getBottom() > getHeight()) continue;
            g.setColour (col::text);
            g.setFont (uiFont (12, true));
            g.drawFittedText (k->name, label.removeFromTop (14), juce::Justification::centred, 1, 0.75f);
            g.setColour (col::textSoft);
            g.setFont (uiFont (11));
            juce::String t;
            if (k->info != nullptr)
                t = k->info->text (k->info->fromNorm (v));
            else if (auto* p = studio.pluginDevice (id))
                if (auto* par = p->plugin().getParameters()[k->target.param]) t = par->getText (v, 12) + " " + par->getLabel();
            g.drawFittedText (t, label, juce::Justification::centred, 1, 0.75f);
        }
        if (auto* d = studio.engine.builder.device (id); d != nullptr && (m->kind == DeviceKind::compressor || m->kind == DeviceKind::limiter))
        {
            const float gr = juce::jlimit (0.0f, 24.0f, d->activity.load());
            auto bar = juce::Rectangle<float> ((float) getWidth() - 74, 10, 60, 9);
            g.setColour (col::black.withAlpha (0.5f));
            g.fillRoundedRectangle (bar, 2);
            g.setColour (col::warn);
            g.fillRoundedRectangle (bar.withLeft (bar.getRight() - bar.getWidth() * gr / 24), 2);
        }
    }

private:
    void timerCallback() override
    {
        auto* l = dynamic_cast<Looper*> (studio.engine.builder.device (id));
        if (l == nullptr || ! isShowing()) return;
        const int s = l->getState();
        const bool has = l->getSeconds() > 0;
        loopButtons[0]->setButtonText (s == Looper::recording ? "Finish" : s == Looper::playing ? "Overdub" : s == Looper::overdubbing || has ? "Play" : "Record");
        loopButtons[0]->setColour (juce::TextButton::buttonColourId, s == Looper::recording ? col::bad : s == Looper::overdubbing ? col::warn : col::panelLight);
        repaint();
    }
    struct Item
    {
        juce::String name;
        Target target;
        const ParamInfo* info;
        Knob knob;
        juce::Rectangle<int> area;
        Item (const juce::String& n, Target t, const ParamInfo* i, float def) : name (n), target (t), info (i), knob (n, 0, 1, def) {}
    };
    void addKnob (const juce::String& name, Target t, const ParamInfo* info)
    {
        auto k = std::make_unique<Item> (name, t, info, info != nullptr ? info->toNorm (info->def) : studio.targetValue (t));
        if (info != nullptr && (info->curve == ParamInfo::Curve::choice || info->curve == ParamInfo::Curve::toggle))
            k->knob.setRange (0, 1, 1.0 / std::max (1.0f, info->max - info->min));
        k->knob.setValue (studio.targetValue (t), juce::dontSendNotification);
        auto* raw = k.get();
        k->knob.onValueChange = [this, raw]
        {
            studio.lastTouch = { raw->target.id, raw->target.param, raw->name };
            studio.setTarget (raw->target, (float) raw->knob.getValue(), true);
            repaint();
        };
        k->knob.onDragEnd = [this] { studio.doc.endJoin(); };
        k->knob.setPopupMenuEnabled (false);
        k->knob.addMouseListener (this, false);
        addAndMakeVisible (k->knob);
        knobs.push_back (std::move (k));
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isRightButtonDown()) return;
        for (auto& k : knobs)
            if (e.eventComponent == &k->knob)
            {
                juce::PopupMenu m;
                m.addItem (1, "Automate " + k->name);
                m.addItem (2, "Learn from a MIDI knob");
                addModulateMenu (m, studio, 100);
                const auto t = k->target;
                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (k->knob),
                                 [s = &studio, t] (int r)
                                 {
                                     if (r == 1) s->automate (t);
                                     if (r == 2) s->learn (t);
                                     chooseModulate (*s, t, r, 100);
                                 });
            }
    }
    Studio& studio;
    [[maybe_unused]] Shell& shell;
    const Id id;
    bool isPlugin = false;
    juce::TextButton openButton { "Open" };
    std::vector<std::unique_ptr<juce::TextButton>> loopButtons;
    juce::Rectangle<int> ring;
    std::vector<std::unique_ptr<Item>> knobs;
};

// A return moved this many places along among the returns (their order is their order in the song).
void moveReturn (Studio& s, Id id, int by)
{
    s.doc.edit ("Move return",
                [=] (Project& p)
                {
                    std::vector<size_t> at;      // where the returns are among the tracks
                    for (size_t i = 0; i < p.tracks.size(); ++i)
                        if (p.tracks[i].isReturn && p.tracks[i].id != 1) at.push_back (i);
                    int from = -1;
                    for (int k = 0; k < (int) at.size(); ++k)
                        if (p.tracks[at[(size_t) k]].id == id) from = k;
                    if (from < 0) return;
                    const int to = juce::jlimit (0, (int) at.size() - 1, from + by);
                    std::vector<MixTrack> order;
                    for (auto i : at) order.push_back (p.tracks[i]);
                    auto moving = order[(size_t) from];
                    order.erase (order.begin() + from);
                    order.insert (order.begin() + to, moving);
                    for (size_t k = 0; k < at.size(); ++k) p.tracks[at[k]] = order[k];
                });
}

// A compressor on this track listening to another, so this one ducks under it: the one there already is, or a new one set
// for ducking. Right-click the track, Duck under, the track: three clicks.
void duckUnder (Studio& s, Id track, Id under)
{
    juce::String what;
    s.doc.edit ("Duck under",
                [&] (Project& p)
                {
                    auto* t = p.track (track);
                    if (t == nullptr || ! p.canRoute (under, track)) return;
                    for (auto& d : t->fx)
                        if (d.kind == DeviceKind::compressor)
                        {
                            d.sidechain = under;
                            what = "Its compressor now listens to ";
                            return;
                        }
                    auto c = p.makeDevice (DeviceKind::compressor);
                    c.params[0] = -30;      // threshold
                    c.params[1] = 6;        // ratio
                    c.params[2] = 2;        // attack, ms
                    c.params[3] = 150;      // release, ms
                    c.sidechain = under;
                    t->fx.push_back (c);
                    what = "A compressor listens to ";
                });
    if (const auto* u = s.doc.get().track (under); u != nullptr && what.isNotEmpty())
        s.toast (what + u->name + ": " + s.doc.get().track (track)->name + " ducks under it");
}

// ================================================================ one strip
class Strip final : public juce::Component, public juce::TooltipClient, public DropHints, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget
{
public:
    std::set<Id>* chosen = nullptr;      // shared by all the strips
    bool* choosing = nullptr;
    std::function<void (Id, const juce::ModifierKeys&)> onChoose;
    std::function<void (Id, int)> onMoveReturn;      // a return dragged this many places along
    Strip (Studio& s, Shell& sh, Id t) : id (t), studio (s), shell (sh)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &fader, &pan, &width, &mute, &solo, &name }) addAndMakeVisible (c);
        addChildComponent (fold);
        width.setTooltip ("Stereo width: left is mono, the middle as it is, right twice as wide");
        width.onValueChange = [this]
        {
            const float w = (float) width.getValue();
            studio.doc.edit (
                "Width",
                [track = id, w] (Project& p)
                {
                    if (auto* x = p.track (track)) x->width = w;
                },
                "width" + juce::String (id));
        };
        width.onDragEnd = [this] { studio.doc.endJoin(); };
        fold.setTooltip ("Fold: hide the tracks that go into this one, or show them again");
        fold.onClick = [this]
        {
            studio.doc.edit ("Fold",
                             [this] (Project& p)
                             {
                                 if (auto* x = p.track (id)) x->folded = ! x->folded;
                             });
        };
        fader.setSliderStyle (juce::Slider::LinearVertical);
        fader.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        fader.setRange (0, 1, 0);
        fader.setDoubleClickReturnValue (true, gainToFader (1));
        fader.setTitle ("Volume");
        fader.onValueChange = [this]
        {
            if (chosen == nullptr || ! chosen->contains (id) || chosen->size() < 2)
            {
                studio.setTarget ({ Target::Kind::trackGain, id, 0 }, (float) fader.getValue(), true);
                return;
            }
            // all the chosen ones together, as far apart as they were
            const auto* t = studio.doc.get().track (id);
            const float by = (float) fader.getValue() - (t != nullptr ? gainToFader (t->gain) : 0.0f);
            studio.doc.edit (
                "Levels",
                [&] (Project& p)
                {
                    for (Id c : *chosen)
                        if (auto* x = p.track (c)) x->gain = faderToGain (juce::jlimit (0.0f, 1.0f, gainToFader (x->gain) + by));
                },
                "levels together");
        };
        fader.onDragEnd = [this] { studio.doc.endJoin(); };
        pan.onValueChange = [this] { studio.setTarget ({ Target::Kind::trackPan, id, 0 }, (float) pan.getValue() * 0.5f + 0.5f, true); };
        pan.onDragEnd = [this] { studio.doc.endJoin(); };
        mute.setColour (juce::TextButton::buttonOnColourId, col::warn);
        setThemedColour (solo, juce::TextButton::buttonOnColourId, 0xff00c2ff);
        mute.onClick = [this]
        {
            studio.doc.edit ("Mute",
                             [this] (Project& p)
                             {
                                 if (auto* x = p.track (id)) x->mute = ! x->mute;
                             });
        };
        solo.onClick = [this]
        {
            studio.doc.edit ("Solo",
                             [this] (Project& p)
                             {
                                 if (auto* x = p.track (id)) x->solo = ! x->solo;
                             });
        };
        name.onClick = [this] { studio.selectTrack (id); };
        solo.setVisible (t != 1);
        fader.setTooltip ("Volume (double-click: 0 dB)");
        refresh();
    }
    const Id id;
    void refresh()
    {
        const auto* t = studio.doc.get().track (id);
        if (t == nullptr) return;
        if (! fader.isMouseButtonDown()) fader.setValue (gainToFader (t->gain), juce::dontSendNotification);
        if (! pan.isMouseButtonDown()) pan.setValue (t->pan, juce::dontSendNotification);
        if (! width.isMouseButtonDown()) width.setValue (t->width, juce::dontSendNotification);
        width.setEnabled (! t->mono);
        // a group: tracks go into it
        const auto& p = studio.doc.get();
        children = 0;
        for (auto& o : p.tracks)
            if (o.id != id && o.output == id && ! o.isReturn) ++children;
        if (const bool group = children > 0 && id != 1; group != fold.isVisible())
        {
            fold.setVisible (group);
            resized();
        }
        fold.setButtonText (t->folded ? "+" + juce::String (children) : "-");
        fold.setToggleState (t->folded, juce::dontSendNotification);
        mute.setToggleState (t->mute, juce::dontSendNotification);
        solo.setToggleState (t->solo, juce::dontSendNotification);
        name.setButtonText (t->name);
        name.setToggleState (studio.track == id, juce::dontSendNotification);
        repaint();
    }
    void tick()
    {
        auto* rt = studio.engine.builder.track (id);
        if (rt == nullptr) return;
        const float l = rt->peakL.exchange (0), r = rt->peakR.exchange (0);
        const float top = std::max (l, r);
        // RMS: about 300 ms of what was heard, the average loudness under the peaks
        rms = std::sqrt (std::max (rms * rms * 0.85f, rt->power.exchange (0)));
        level[0] = std::max (l, level[0] * 0.86f);
        level[1] = std::max (r, level[1] * 0.86f);
        if (top >= 1 && id == 1) clip = 60;
        if (clip > 0) --clip;
        if (top >= hold)
        {
            hold = top;
            holdTime = 45;
        }
        else if (--holdTime < 0)
            hold *= 0.9f;
        repaint (meter.expanded (2));
        // the CPU figures change slowly: twice a second is enough
        if (++cpuTick % 15 == 0)
        {
            repaint (chain);
            repaint (readout);
        }
        if (auto* t = studio.doc.get().track (id); t != nullptr && rt->gainOverride >= 0 && ! fader.isMouseButtonDown())
            fader.setValue (gainToFader (rt->gainOverride), juce::dontSendNotification);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (5, 6);
        name.setBounds (r.removeFromTop (40).reduced (0, 2));
        chain = r.removeFromTop (juce::jlimit (20, 70, r.getHeight() / 5));
        auto knobs = r.removeFromTop (38);
        pan.setBounds (knobs.removeFromLeft (knobs.getWidth() / 2).withSizeKeepingCentre (34, 34));
        width.setBounds (knobs.withSizeKeepingCentre (34, 34));
        auto b = r.removeFromBottom (30);
        if (fold.isVisible()) fold.setBounds (b.removeFromRight (26).reduced (1));
        mute.setBounds (b.removeFromLeft (id == 1 ? b.getWidth() : b.getWidth() / 2).reduced (1));
        solo.setBounds (b.reduced (1));
        readout = r.removeFromBottom (18);
        meter = r.removeFromRight (20).reduced (2, 6);
        fader.setBounds (r.reduced (2, 2));
    }
    void paint (juce::Graphics& g) override
    {
        const auto* t = studio.doc.get().track (id);
        if (t == nullptr) return;
        const bool picked = chosen != nullptr && chosen->contains (id), sel = studio.track == id;
        const auto strip = cutCorners (getLocalBounds().toFloat().reduced (2), 9);
        g.setColour (theme().darkMode ? col::themed (sel ? 0xff121c28 : 0xff0b1017) : col::white.withAlpha (sel ? 0.85f : 0.55f));
        g.fillPath (strip);
        g.setColour (sel ? col::green : col::panelLight);
        g.strokePath (strip, juce::PathStrokeType (sel ? 1.6f : 1.0f));
        g.setColour (col::themed (t->colour));
        g.fillRect (getLocalBounds().toFloat().reduced (2).removeFromTop (4).withTrimmedLeft (9));
        if (picked)
        {
            g.setColour (col::warn.withAlpha (0.16f));
            g.fillPath (strip);
            g.setColour (col::warn);
            g.strokePath (strip, juce::PathStrokeType (2.2f));
        }
        if ((choosing != nullptr && *choosing) || picked)
        {
            const auto box = juce::Rectangle<float> ((float) getWidth() - 22, 8, 14, 14);
            g.setColour (picked ? col::warn : col::silverDark);
            g.drawRect (box, 1.5f);
            if (picked) g.fillRect (box.reduced (3));
        }
        g.setFont (uiFont (11));
        g.setColour (col::ink);
        int y = chain.getY();
        if (t->fx.empty())
        {
            g.setColour (overRow == 0 ? col::ink : col::inkSoft);
            g.drawText ("+ Effect", chain.getX() + 3, y, chain.getWidth() - 4, 14, juce::Justification::centredLeft);
        }
        for (size_t i = 0; i < t->fx.size() && y + 14 <= chain.getBottom(); ++i, y += 14)
        {
            if ((int) i == overRow)
            {
                g.setColour (col::green.withAlpha (0.28f));
                g.fillRect (chain.getX(), y, chain.getWidth(), 14);
            }
            g.setColour (t->fx[i].bypass ? col::inkSoft : col::ink);
            // each effect's share of the CPU, at the right when it is worth seeing
            const float load = studio.deviceLoad (t->fx[i].id);
            const bool showLoad = load >= 0.005f && ! (i == 3 && t->fx.size() > 4);
            const int loadW = showLoad ? 30 : 0;
            g.drawFittedText ((i == 3 && t->fx.size() > 4 ? "+" + juce::String ((int) t->fx.size() - 3) + " more" : t->fx[i].label()), chain.getX() + 3, y,
                              chain.getWidth() - 4 - loadW, 14, juce::Justification::centredLeft, 1, 0.8f);
            if (showLoad)
            {
                g.setColour (load >= 0.25f ? col::bad : load >= 0.1f ? col::warn : col::inkSoft);
                g.drawText (cpuText (load), chain.getRight() - loadW - 2, y, loadW, 14, juce::Justification::centredRight);
            }
            if (i == 3 && t->fx.size() > 4) break;
        }
        g.setColour (col::black.withAlpha (0.75f));
        g.fillRoundedRectangle (meter.toFloat(), 2);
        for (int c = 0; c < 2; ++c)
        {
            const float f = gainToFader (std::min (level[c], 2.0f));
            auto m = meter.toFloat().reduced (1.5f);
            m = m.removeFromLeft (m.getWidth() / 2).translated (c == 0 ? 0.0f : m.getWidth() / 2, 0).reduced (0.5f, 0);
            drawMeterFill (g, m, f);      // a bar, LEDs or blocks, as the theme has them
        }
        if (hold > 0.001f)
        {
            g.setColour (col::white);
            g.fillRect ((float) meter.getX(), (float) meter.getBottom() - (float) meter.getHeight() * gainToFader (std::min (hold, 2.0f)), (float) meter.getWidth(), 2.0f);
        }
        if (rms > 0.001f)
        {
            // the average loudness: a mark across both sides
            g.setColour (col::themed (0xff00c2ff));
            g.fillRect ((float) meter.getX() - 2, (float) meter.getBottom() - (float) meter.getHeight() * gainToFader (std::min (rms, 2.0f)) - 1, (float) meter.getWidth() + 4, 3.0f);
        }
        if (t->mono || t->folded)
        {
            g.setColour (col::warn);
            g.setFont (uiFont (10, true));
            g.drawText (t->mono && t->folded ? "MONO, FOLDED" : t->mono ? "MONO" : "FOLDED", readout.translated (0, -16), juce::Justification::centredLeft);
        }
        if (t->frozen.on())
        {
            g.setColour (col::themed (0xff66d9ff).withAlpha (0.14f));
            g.fillPath (strip);
            g.setColour (col::themed (0xff9be8ff));
            g.setFont (uiFont (12, true));
            g.drawText ("FROZEN", chain, juce::Justification::centredBottom);
        }
        if (over)
        {
            g.setColour (col::greenLight);
            g.strokePath (strip, juce::PathStrokeType (3));
        }
        g.setColour (clip > 0 ? col::bad : col::ink);
        g.setFont (uiFont (12, true));
        g.drawText (hold > 0.0003f ? juce::String (gainToDb (hold), 1) : juce::String ("-inf"), readout.withTrimmedRight (30), juce::Justification::centred);
        // the whole track's share of the CPU: its effects and the instruments playing into it
        const float load = studio.trackLoad (id);
        g.setFont (uiFont (10.5f, true));
        g.setColour (load >= 0.4f ? col::bad : load >= 0.15f ? col::warn : col::inkSoft);
        g.drawText (cpuText (load), readout.removeFromRight (30), juce::Justification::centredRight);
    }
    static juce::String cpuText (float load)
    {
        const float pct = load * 100;
        return pct < 0.5f ? juce::String ("0%") : pct < 10 ? juce::String (pct, 1) + "%" : juce::String (juce::roundToInt (pct)) + "%";
    }
    int cpuTick = 0;
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isRightButtonDown() && onChoose && ((choosing != nullptr && *choosing) || e.mods.isCtrlDown() || e.mods.isShiftDown()))
        {
            onChoose (id, e.mods);
            return;
        }
        const int row = rowAt (e.getPosition());
        studio.selectTrack (id);
        downRow = row;
        dragging = false;
        if (row < 0 && e.mods.isRightButtonDown()) menu();
    }
    // a click on an effect opens its menu; held and moved, it goes to another place or track.
    // A return strip held and moved goes to another place among the returns.
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto* t = studio.doc.get().track (id);
        if (t != nullptr && t->isReturn && downRow < 0 && ! e.mods.isRightButtonDown() && (dragging || std::abs (e.getDistanceFromDragStartX()) > 12))
        {
            if (! dragging) home = getPosition();
            dragging = true;
            setTopLeftPosition (home.x + e.getDistanceFromDragStartX(), home.y);
            toFront (false);
            return;
        }
        if (downRow < 0 || e.getDistanceFromDragStart() < 8 || t == nullptr) return;
        const int row = std::exchange (downRow, -1);
        if (row < (int) t->fx.size() && ! isMore (*t, row) && ! e.mods.isRightButtonDown()) startDrag (studio, *this, "effect:" + juce::String (t->fx[(size_t) row].id));
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (std::exchange (dragging, false))
        {
            const int by = (int) std::lround ((double) e.getDistanceFromDragStartX() / std::max (1, getWidth()));
            setTopLeftPosition (home);
            if (by != 0 && onMoveReturn) onMoveReturn (id, by);
            return;
        }
        if (const int row = std::exchange (downRow, -1); row >= 0) rowMenu (row);
    }
    void mouseMove (const juce::MouseEvent& e) override { setOverRow (rowAt (e.getPosition())); }
    void mouseExit (const juce::MouseEvent&) override { setOverRow (-1); }
    juce::String getTooltip() override
    {
        const auto* t = studio.doc.get().track (id);
        if (t == nullptr || overRow < 0) return {};
        if (t->fx.empty()) return "Click to add an effect to " + t->name;
        if (overRow >= (int) t->fx.size() || isMore (*t, overRow)) return "Click for all the effects of " + t->name;
        return "Click to remove " + t->fx[(size_t) overRow].label() + ", switch it off, move it or open it";
    }
    // the effects by name at the top; -1 where there is none
    int rowAt (juce::Point<int> p) const
    {
        const auto* t = studio.doc.get().track (id);
        if (t == nullptr || ! chain.contains (p)) return -1;
        const int r = (p.y - chain.getY()) / 14;
        const int n = t->fx.empty() ? 1 : std::min ({ (int) t->fx.size(), 4, chain.getHeight() / 14 });
        return r < n ? r : -1;
    }
    void menu();
    void rowMenu (int row);
    bool isInterestedInDragSource (const SourceDetails& d) override { return isDrop (d.description, "file plugin clip slot pattern effect"); }
    juce::String dropHint (const juce::String& what, juce::Point<int>) override
    {
        const auto* t = studio.doc.get().track (id);
        if (t == nullptr) return {};
        if (what.startsWith ("effect:")) return "Move to " + t->name + " (Ctrl copies)";
        const auto d = readDrop (studio, what);
        if (d.plugin || d.kind != DeviceKind::none) return d.instrument() ? "New instrument through " + t->name : "Add to " + t->name;
        return d.any() ? "New lane through " + t->name : juce::String();
    }
    void itemDragEnter (const SourceDetails&) override { setOver (true); }
    void itemDragExit (const SourceDetails&) override { setOver (false); }
    void itemDropped (const SourceDetails& d) override
    {
        setOver (false);
        const auto what = d.description.toString();
        if (what.startsWith ("effect:"))
        {
            const auto* t = studio.doc.get().track (id);
            const int row = rowAt (d.localPosition);
            moveEffect (studio, (Id) what.fromFirstOccurrenceOf (":", false, false).getLargeIntValue(), id, row >= 0 || t == nullptr ? std::max (0, row) : (int) t->fx.size(),
                        juce::ModifierKeys::currentModifiers.isCtrlDown());
            return;
        }
        dropOnTrack (studio, readDrop (studio, d.description), id);
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override
    {
        return std::any_of (f.begin(), f.end(), [] (auto& x) { return isSoundFile (x); });
    }
    void fileDragEnter (const juce::StringArray&, int, int) override { setOver (true); }
    void fileDragExit (const juce::StringArray&) override { setOver (false); }
    void filesDropped (const juce::StringArray& f, int, int) override
    {
        setOver (false);
        Dropped d;
        for (auto& x : f)
            if (isSoundFile (x)) d.files.add (x);
        dropOnTrack (studio, d, id);
    }
    void setOver (bool o)
    {
        over = o;
        repaint();
    }
    bool over = false;

private:
    static bool isMore (const MixTrack& t, int row) { return row == 3 && t.fx.size() > 4; }
    void setOverRow (int r)
    {
        if (r == overRow) return;
        overRow = r;
        setMouseCursor (r >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint (chain);
    }
    int overRow = -1, downRow = -1, children = 0;
    bool dragging = false;
    juce::Point<int> home;
    float rms = 0;
    Studio& studio;
    Shell& shell;
    juce::Slider fader;
    Knob pan { "Pan", -1, 1, 0 }, width { "Width", 0, 2, 1 };
    juce::TextButton mute { "M" }, solo { "S" }, name, fold { "-" };
    juce::Rectangle<int> chain, meter, readout;
    float level[2] {}, hold = 0;
    int holdTime = 0, clip = 0;
};

void Strip::rowMenu (int row)
{
    const auto* t = studio.doc.get().track (id);
    if (t == nullptr) return;
    if (t->fx.empty())
    {
        showDeviceMenu (
            studio, *this, false, [s = &studio, tid = id] (const PluginRef& r) { s->addEffect (tid, r); }, [s = &studio, tid = id] (DeviceKind k) { s->addEffect (tid, k); });
        return;
    }
    juce::PopupMenu m;
    const bool one = row < (int) t->fx.size() && ! isMore (*t, row);
    if (one)
    {
        effectMenu (m, studio, shell, id, t->fx[(size_t) row].id);
        m.addSeparator();
    }
    addEffectsMenu (m, studio, shell, id, *this, ! one);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (chain.getX(), chain.getY() + row * 14, chain.getWidth(), 14))));
}

void Strip::menu()
{
    const auto& p = studio.doc.get();
    const auto* t = p.track (id);
    if (t == nullptr) return;
    juce::PopupMenu m, out, send;
    for (auto& o : p.tracks)
        if (o.id != id)
        {
            const bool has = std::any_of (t->sends.begin(), t->sends.end(), [&] (auto& s) { return s.to == o.id; });
            out.addItem (1000 + (int) o.id, o.name, p.canRoute (id, o.id) || t->output == o.id, t->output == o.id);
            if (o.id != 1) send.addItem (1000000 + (int) o.id, o.name, has || p.canRoute (id, o.id), has);
        }
    m.addItem (1, "Rename...");
    m.addSubMenu ("Output", out, id != 1);
    m.addSubMenu ("Sends", send, id != 1);
    // ducking in one go: a compressor here (the one there is, or a new one) listening to the chosen track
    juce::PopupMenu duck;
    for (auto& o : p.tracks)
        if (o.id != id && o.id != 1) duck.addItem (3000000 + (int) o.id, o.name, p.canRoute (o.id, id), std::any_of (t->fx.begin(), t->fx.end(), [&] (auto& d) { return d.sidechain == o.id; }));
    m.addSubMenu ("Duck under (side-chain from)", duck, id != 1);
    m.addItem (6, "Mono", true, t->mono);
    int groupOf = 0;
    for (auto& o : p.tracks) groupOf += o.output == id && o.id != id && ! o.isReturn;
    m.addItem (9, "Fold the tracks that go into it", groupOf > 0, t->folded);
    if (t->isReturn)
    {
        m.addItem (7, "Move left among the returns");
        m.addItem (8, "Move right among the returns");
    }
    m.addItem (2, "Automate volume");
    m.addItem (3, "Automate pan");
    m.addItem (4, "Learn volume from a knob");
    juce::PopupMenu moving;
    addMotionMenu (moving, studio, id);
    m.addSubMenu ("Motion: automation made for you", moving);
    juce::PopupMenu modVolume, modPan;
    addModulateMenu (modVolume, studio, 200);
    addModulateMenu (modPan, studio, 300);
    m.addSubMenu ("Volume: modulate", modVolume);
    m.addSubMenu ("Pan: modulate", modPan);
    m.addSeparator();
    addEffectsMenu (m, studio, shell, id, *this);
    addFreezeMenu (m, studio, id, 60);
    m.addSeparator();
    m.addItem (5, "Delete track", id != 1);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (name),
                     [s = &studio, sh = &shell, tid = id] (int r)
                     {
                         if (s->doc.get().track (tid) == nullptr) return;
                         if (chooseFreeze (*s, *sh, tid, r, 60)) return;
                         if (r >= 3000000)
                         {
                             duckUnder (*s, tid, (Id) (r - 3000000));
                             return;
                         }
                         if (r == 6)
                             s->doc.edit ("Mono",
                                          [=] (Project& q)
                                          {
                                              if (auto* x = q.track (tid)) x->mono = ! x->mono;
                                          });
                         if (r == 9)
                             s->doc.edit ("Fold",
                                          [=] (Project& q)
                                          {
                                              if (auto* x = q.track (tid)) x->folded = ! x->folded;
                                          });
                         if (r == 7 || r == 8)
                         {
                             moveReturn (*s, tid, r == 7 ? -1 : 1);
                             return;
                         }
                         if (r >= 1000000)
                             s->doc.edit ("Send",
                                          [=] (Project& q)
                                          {
                                              auto& sends = q.track (tid)->sends;
                                              const Id to = (Id) (r - 1000000);
                                              if (std::erase_if (sends, [to] (auto& x) { return x.to == to; }) == 0) sends.push_back ({ to, 0.35f });
                                          });
                         else if (r >= 1000)
                             s->doc.edit ("Output", [=] (Project& q) { q.track (tid)->output = (Id) (r - 1000); });
                         else if (r == 1)
                             sh->askText ("Track name", s->doc.get().track (tid)->name,
                                          [s, tid] (juce::String n)
                                          {
                                              s->doc.edit ("Rename track",
                                                           [=] (Project& q)
                                                           {
                                                               if (auto* x = q.track (tid)) x->name = n;
                                                           });
                                          });
                         else if (r == 2)
                             s->automate ({ Target::Kind::trackGain, tid, 0 });
                         else if (r == 3)
                             s->automate ({ Target::Kind::trackPan, tid, 0 });
                         else if (r == 4)
                             s->learn ({ Target::Kind::trackGain, tid, 0 });
                         else if (r >= 300 && r < 340)
                             chooseModulate (*s, { Target::Kind::trackPan, tid, 0 }, r, 300);
                         else if (r >= 200 && r < 240)
                             chooseModulate (*s, { Target::Kind::trackGain, tid, 0 }, r, 200);
                         else if (r == 5)
                             s->doc.edit ("Delete track", [=] (Project& q) { q.removeTrack (tid); });
                     });
}

// ================================================================ device chain
class Chain final : public juce::Component, public DropHints, public juce::DragAndDropTarget
{
public:
    Chain (Studio& s, Shell& sh) : studio (s), shell (sh)
    {
        addAndMakeVisible (add);
        setThemedColour (add, juce::TextButton::buttonColourId, 0xff00b8ff);
        add.onClick = [this] { addMenu(); };
    }
    void refresh()
    {
        const auto* t = studio.doc.get().track (studio.track);
        juce::String key = juce::String (studio.track) + ":";
        if (t != nullptr)
            for (auto& d : t->fx)
            {
                key << juce::String (d.id) << (d.kind == DeviceKind::plugin ? "p" : "b") << (studio.missingReason (d.id).isNotEmpty() ? "x" : "") << ",";
                if (d.kind == DeviceKind::rack) key << juce::StringArray (d.labels.data(), (int) d.labels.size()).joinIntoString ("|") << ";";      // its chains and names
            }
        if (key != shown)
        {
            shown = key;
            boxes.clear();
            sends.clear();
            if (t != nullptr)
                for (auto& d : t->fx)
                {
                    auto b = std::make_unique<Box>();
                    const Id id = d.id;
                    b->id = id;
                    b->panel = makeDevicePanel (studio, shell, id);
                    addAndMakeVisible (*b->panel);
                    for (auto* x : { &b->on, &b->left, &b->right, &b->more }) addAndMakeVisible (x);
                    b->on.onClick = [this, id]
                    {
                        studio.doc.edit ("Bypass",
                                         [id] (Project& p)
                                         {
                                             if (auto* x = p.device (id)) x->bypass = ! x->bypass;
                                         });
                    };
                    b->on.setTooltip ("On or bypassed");
                    b->left.onClick = [this, id] { move (id, -1); };
                    b->right.onClick = [this, id] { move (id, 1); };
                    b->more.onClick = [this, id] { deviceMenu (id); };
                    b->panel->addMouseListener (this, false);      // a right-click on the panel itself opens the same menu
                    boxes.push_back (std::move (b));
                }
        }
        // sends
        juce::String skey;
        if (t != nullptr)
            for (auto& s : t->sends) skey << juce::String (s.to) << ",";
        if (skey != shownSends || sends.size() != (t != nullptr ? t->sends.size() : 0))
        {
            shownSends = skey;
            sends.clear();
            if (t != nullptr)
                for (auto& s : t->sends)
                {
                    auto k = std::make_unique<Knob> ("Send", 0, 1, 0.5);
                    const Id from = t->id, to = s.to;
                    auto* raw = k.get();
                    k->onValueChange = [this, raw, from, to]
                    {
                        const float g = faderToGain ((float) raw->getValue());
                        studio.doc.edit (
                            "Send level",
                            [=] (Project& p)
                            {
                                if (auto* x = p.track (from))
                                    for (auto& q : x->sends)
                                        if (q.to == to) q.gain = g;
                            },
                            "send" + juce::String (from) + "/" + juce::String (to));
                    };
                    addAndMakeVisible (*k);
                    sends.push_back (std::move (k));
                }
        }
        if (t != nullptr)
        {
            for (size_t i = 0; i < t->sends.size() && i < sends.size(); ++i)
                if (! sends[i]->isMouseButtonDown()) sends[i]->setValue (gainToFader (t->sends[i].gain), juce::dontSendNotification);
            for (auto& b : boxes)
                if (auto* d = studio.doc.get().device (b->id))
                {
                    b->on.setToggleState (! d->bypass, juce::dontSendNotification);
                    b->on.setButtonText (d->bypass ? "Off" : "On");
                }
        }
        resized();
        repaint();
    }
    int neededWidth() const
    {
        int w = 130 + (int) sends.size() * 64;
        for (auto& b : boxes) w += widthOf (*b);
        return w;
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (4);
        for (size_t i = 0; i < sends.size(); ++i) sends[i]->setBounds (r.removeFromLeft (64).withTrimmedTop (26).removeFromTop (46).reduced (6, 2));
        for (auto& b : boxes)
        {
            auto c = r.removeFromLeft (widthOf (*b)).reduced (3, 0);
            b->panel->setBounds (c);
            auto bar = c.removeFromBottom (28).reduced (6, 3);
            b->on.setBounds (bar.removeFromLeft (48).reduced (1, 0));
            b->more.setBounds (bar.removeFromRight (36).reduced (1, 0));
            b->right.setBounds (bar.removeFromRight (30).reduced (1, 0));
            b->left.setBounds (bar.removeFromRight (30).reduced (1, 0));
        }
        add.setBounds (r.removeFromLeft (120).withSizeKeepingCentre (112, 50));
    }
    void paint (juce::Graphics& g) override
    {
        const auto* t = studio.doc.get().track (studio.track);
        if (t == nullptr) return;
        g.setColour (col::ink);
        g.setFont (uiFont (12, true));
        for (size_t i = 0; i < t->sends.size() && i < sends.size(); ++i)
        {
            auto* to = studio.doc.get().track (t->sends[i].to);
            const auto b = sends[i]->getBounds();
            g.drawFittedText (to != nullptr ? "To " + to->name : juce::String(), b.getX() - 6, b.getY() - 24, 64, 22, juce::Justification::centred, 2, 0.8f);
            g.drawFittedText (juce::String (gainToDb (t->sends[i].gain), 1) + " dB", b.getX() - 6, b.getBottom(), 64, 16, juce::Justification::centred, 1);
        }
    }
    void tick()
    {
        for (auto& b : boxes) b->panel->repaint();
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isRightButtonDown()) return;
        for (auto& b : boxes)
            if (e.eventComponent == b->panel.get())
            {
                deviceMenu (b->id);
                return;
            }
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        // effects in a rack's chain: which rack and chain, along their top
        const auto& p = studio.doc.get();
        for (auto& b : boxes)
            if (const auto* d = p.device (b->id); d != nullptr && d->rack != 0)
                if (const auto* rk = p.device (d->rack))
                {
                    auto strip = b->panel->getBounds().removeFromTop (16);
                    const auto top = strip.removeFromRight (std::min (strip.getWidth() / 2, 170)).reduced (6, 0);      // the device's own name stays readable
                    g.setColour (col::warn.withAlpha (0.9f));
                    g.fillRoundedRectangle (top.toFloat(), 4);
                    g.setColour (col::black);
                    g.setFont (uiFont (11, true));
                    g.drawFittedText ("In " + rk->label() + ", " + chainName (*rk, d->chain), top, juce::Justification::centred, 1, 0.7f);
                }
    }
    bool isInterestedInDragSource (const SourceDetails& d) override { return isDrop (d.description, "plugin file clip slot effect"); }
    juce::String dropHint (const juce::String& what, juce::Point<int>) override
    {
        const auto* t = studio.doc.get().track (studio.track);
        if (t == nullptr) return {};
        if (what.startsWith ("effect:")) return "Put here on " + t->name + " (Ctrl copies)";
        const auto d = readDrop (studio, what);
        if (d.plugin || d.kind != DeviceKind::none) return d.instrument() ? "New instrument through " + t->name : "Add to " + t->name;
        return d.any() ? "New lane through " + t->name : juce::String();
    }
    void itemDropped (const SourceDetails& d) override
    {
        const auto what = d.description.toString();
        if (! what.startsWith ("effect:"))
        {
            dropOnTrack (studio, readDrop (studio, d.description), studio.track);
            return;
        }
        int at = 0;
        for (auto& b : boxes) at += d.localPosition.x > b->panel->getBounds().getCentreX() ? 1 : 0;
        moveEffect (studio, (Id) what.fromFirstOccurrenceOf (":", false, false).getLargeIntValue(), studio.track, at, juce::ModifierKeys::currentModifiers.isCtrlDown());
    }
    void addMenu()
    {
        showDeviceMenu (studio, add, false, [this] (const PluginRef& r) { studio.addEffect (studio.track, r); }, [this] (DeviceKind k) { studio.addEffect (studio.track, k); });
    }

private:
    struct Box
    {
        Id id = 0;
        std::unique_ptr<juce::Component> panel;
        juce::TextButton on { "On" }, left { "<" }, right { ">" }, more { "..." };
    };
    int widthOf (const Box& b) const
    {
        const auto* d = studio.doc.get().device (b.id);
        if (d == nullptr) return 100;
        if (d->kind == DeviceKind::plugin) return 420;
        if (d->kind == DeviceKind::core) return juce::jlimit (740, kCoreWidth, getParentWidth());
        int n = (int) kindInfo (d->kind).params.size();
        if (d->kind == DeviceKind::rack)
        {
            n = 8;      // its macros, and two for each chain it has
            for (int c = 0; c < 8; ++c) n += (size_t) (8 + c) < d->labels.size() && d->labels[(size_t) (8 + c)].isNotEmpty() ? 2 : 0;
        }
        const int rows = std::max (1, (getHeight() - 70) / 84);
        return std::max (190, (n + rows - 1) / rows * 84 + 30);
    }
    void move (Id id, int by)
    {
        studio.doc.edit ("Move device",
                         [=] (Project& p)
                         {
                             for (auto& t : p.tracks)
                                 for (int i = 0; i < (int) t.fx.size(); ++i)
                                     if (t.fx[(size_t) i].id == id)
                                     {
                                         const int j = i + by;
                                         if (j >= 0 && j < (int) t.fx.size()) std::swap (t.fx[(size_t) i], t.fx[(size_t) j]);
                                         return;
                                     }
                         });
    }
    void deviceMenu (Id id)
    {
        const auto& p = studio.doc.get();
        const auto* d = p.device (id);
        if (d == nullptr) return;
        juce::PopupMenu m, side;
        bool canSide = d->kind == DeviceKind::compressor || d->kind == DeviceKind::ember || d->kind == DeviceKind::spark;
        if (auto* pd = studio.pluginDevice (id)) canSide = pd->hasSidechain();
        side.addItem (999, "None", true, d->sidechain == 0);
        for (auto& t : p.tracks)
            if (t.id != 1 && t.id != studio.track) side.addItem (1000 + (int) t.id, t.name, d->sidechain == t.id || p.canRoute (t.id, studio.track), d->sidechain == t.id);
        m.addSubMenu ("Side-chain from", side, canSide);
        // ---- racks: effects side by side, and macros
        const auto* t = p.track (studio.track);
        if (t != nullptr && d->kind != DeviceKind::rack)
        {
            juce::PopupMenu into;
            for (size_t i = 0; i < t->fx.size() && i < 500; ++i)
                if (const auto& r = t->fx[i]; r.kind == DeviceKind::rack)
                    for (int c = 0; c < 8; ++c) into.addItem (3000 + (int) i * 8 + c, r.label() + ": " + chainName (r, c), true, d->rack == r.id && d->chain == c);
            into.addItem (2990, "A new rack, with this in its first chain");
            m.addSubMenu ("Put in a rack", into);
            if (d->rack != 0) m.addItem (2991, "Take out of its rack");
        }
        if (d->kind == DeviceKind::rack)
        {
            juce::PopupMenu chains, names, maps;
            for (int c = 0; c < 8; ++c) chains.addItem (2900 + c, chainName (*d, c) + (hasChain (*d, c) ? "" : " (new)"), true, hasChain (*d, c));
            m.addSubMenu ("Chains: a ticked one plays, even with nothing in it", chains);
            for (int k = 0; k < 8; ++k) names.addItem (2950 + k, macroName (*d, k) + "...");
            m.addSubMenu ("Rename a macro", names);
            // every control of this track's own effects and its instruments
            macroTargets.clear();
            for (auto& x : t->fx)
                if (x.id != id && x.kind != DeviceKind::plugin && x.kind != DeviceKind::rack)
                    for (int i = 0; i < (int) kindInfo (x.kind).params.size() && i < 64; ++i) macroTargets.push_back ({ Target::Kind::device, x.id, i });
            for (auto& ch : p.channels)
                if (ch.track == studio.track && ch.inst.kind != DeviceKind::plugin && ch.inst.kind != DeviceKind::none)
                    for (int i = 0; i < (int) kindInfo (ch.inst.kind).params.size() && i < 64; ++i) macroTargets.push_back ({ Target::Kind::device, ch.inst.id, i });
            for (int k = 0; k < 8; ++k)
            {
                juce::PopupMenu one;
                std::map<juce::String, juce::PopupMenu> byDevice;
                for (size_t i = 0; i < macroTargets.size(); ++i)
                {
                    const auto name = studio.targetName (macroTargets[i]);
                    const bool mapped = std::any_of (d->maps.begin(), d->maps.end(), [&] (auto& q) { return q.macro == k && q.device == macroTargets[i].id && q.param == macroTargets[i].param; });
                    byDevice[name.upToFirstOccurrenceOf (":", false, false)].addItem (10000 + k * 4000 + (int) i, name.fromFirstOccurrenceOf (":", false, false).trim(), true, mapped);
                }
                for (auto& [dev, sub] : byDevice) one.addSubMenu (dev, sub);
                const int count = (int) std::count_if (d->maps.begin(), d->maps.end(), [k] (auto& q) { return q.macro == k; });
                one.addSeparator();
                one.addItem (2960 + k, "Clear what it moves", count > 0);
                maps.addSubMenu (macroName (*d, k) + (count > 0 ? " (" + juce::String (count) + ")" : juce::String()), one);
            }
            m.addSubMenu ("What the macros move", maps, ! macroTargets.empty());
        }
        m.addItem (1, "Swap...");
        m.addItem (2, "Remove " + d->label());
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this),
                         [this, id] (int r)
                         {
                             if (r >= 2900)
                             {
                                 rackChoice (id, r);
                                 return;
                             }
                             if (r >= 999)
                                 studio.doc.edit ("Side-chain",
                                                  [=] (Project& q)
                                                  {
                                                      if (auto* x = q.device (id)) x->sidechain = r == 999 ? 0 : (Id) (r - 1000);
                                                  });
                             if (r == 2) removeEffect (studio, id);
                             if (r == 1)
                                 showDeviceMenu (
                                     studio, add, false,
                                     [this, id] (const PluginRef& ref)
                                     {
                                         Id made = 0;
                                         studio.doc.edit ("Swap device",
                                                          [&] (Project& q)
                                                          {
                                                              for (auto& t : q.tracks)
                                                                  for (auto& x : t.fx)
                                                                      if (x.id == id)
                                                                      {
                                                                          const Id sc = x.sidechain;
                                                                          x = q.makeDevice (DeviceKind::plugin);
                                                                          x.plugin = ref;
                                                                          x.sidechain = sc;
                                                                          made = x.id;
                                                                          return;
                                                                      }
                                                          });
                                         if (made != 0) studio.openEditor (made);
                                     },
                                     [this, id] (DeviceKind k)
                                     {
                                         studio.doc.edit ("Swap device",
                                                          [=] (Project& q)
                                                          {
                                                              for (auto& t : q.tracks)
                                                                  for (auto& x : t.fx)
                                                                      if (x.id == id)
                                                                      {
                                                                          x = q.makeDevice (k);
                                                                          return;
                                                                      }
                                                          });
                                     });
                         });
    }
public:
    // ---- racks
    static bool hasChain (const DeviceModel& rack, int c) { return (size_t) (8 + c) < rack.labels.size() && rack.labels[(size_t) (8 + c)].isNotEmpty(); }
    static juce::String chainName (const DeviceModel& rack, int c) { return hasChain (rack, c) ? rack.labels[(size_t) (8 + c)] : "Chain " + juce::String (c + 1); }
    static juce::String macroName (const DeviceModel& rack, int k)
    {
        return (size_t) k < rack.labels.size() && rack.labels[(size_t) k].isNotEmpty() ? rack.labels[(size_t) k] : "Macro " + juce::String (k + 1);
    }
    // The choices of a device's menu about racks: 2900+c a chain, 2950+k rename, 2960+k clear, 2990 new rack, 2991 out,
    // 3000+ into a rack's chain, 10000+ a macro's control.
    void rackChoice (Id id, int r)
    {
        const Id track = studio.track;
        if (r >= 2950 && r < 2958)
        {
            const int k = r - 2950;
            const auto* d = studio.doc.get().device (id);
            shell.askText ("Name of " + (d != nullptr ? macroName (*d, k) : juce::String ("the macro")), d != nullptr ? macroName (*d, k) : juce::String(),
                           [this, id, k] (juce::String s)
                           {
                               studio.doc.edit ("Macro name",
                                                [=] (Project& p)
                                                {
                                                    if (auto* x = p.device (id))
                                                    {
                                                        x->labels.resize (16);
                                                        x->labels[(size_t) k] = s.substring (0, 40);
                                                    }
                                                });
                           });
            return;
        }
        studio.doc.edit (
            "Rack",
            [&] (Project& p)
            {
                auto* t = p.track (track);
                if (t == nullptr) return;
                auto* d = p.device (id);
                if (d == nullptr) return;
                if (r >= 2900 && r < 2908)
                {
                    // a chain on or off: off only when nothing is in it
                    const int c = r - 2900;
                    d->labels.resize (16);
                    const bool used = std::any_of (t->fx.begin(), t->fx.end(), [&] (auto& x) { return x.rack == id && x.chain == c; });
                    if (hasChain (*d, c) && ! used)
                        d->labels[(size_t) (8 + c)] = {};
                    else if (! hasChain (*d, c))
                        d->labels[(size_t) (8 + c)] = "Chain " + juce::String (c + 1);
                }
                if (r >= 2960 && r < 2968) std::erase_if (d->maps, [k = r - 2960] (auto& q) { return q.macro == k; });
                if (r == 2991) d->rack = 0;
                if (r == 2990)
                {
                    // the rack goes where the effect was, and the effect into its first chain
                    auto rack = p.makeDevice (DeviceKind::rack);
                    rack.labels.resize (16);
                    rack.labels[8] = "Chain 1";
                    d->rack = rack.id;
                    d->chain = 0;
                    for (size_t i = 0; i < t->fx.size(); ++i)
                        if (t->fx[i].id == id)
                        {
                            t->fx.insert (t->fx.begin() + (std::ptrdiff_t) i, rack);
                            break;
                        }
                }
                if (r >= 3000 && r < 10000)
                {
                    const size_t index = (size_t) ((r - 3000) / 8);
                    const int c = (r - 3000) % 8;
                    auto* rk = index < t->fx.size() ? &t->fx[index] : nullptr;
                    const Id rackId = rk != nullptr ? rk->id : 0;
                    if (rk != nullptr && rk->kind == DeviceKind::rack)
                    {
                        rk->labels.resize (16);
                        if (! hasChain (*rk, c)) rk->labels[(size_t) (8 + c)] = "Chain " + juce::String (c + 1);
                        d->rack = rackId;
                        d->chain = c;
                    }
                }
                if (r >= 10000)
                {
                    const int k = (r - 10000) / 4000, i = (r - 10000) % 4000;
                    if (k < 8 && i < (int) macroTargets.size())
                    {
                        const auto tg = macroTargets[(size_t) i];
                        auto it = std::find_if (d->maps.begin(), d->maps.end(), [&] (auto& q) { return q.macro == k && q.device == tg.id && q.param == tg.param; });
                        if (it != d->maps.end())
                            d->maps.erase (it);
                        else
                            d->maps.push_back ({ k, tg.id, tg.param, 0.0f, 1.0f });
                    }
                }
                validate (p);      // members go after their rack
            });
    }
    std::vector<Target> macroTargets;

private:
    Studio& studio;
    Shell& shell;
    juce::String shown, shownSends;
    std::vector<std::unique_ptr<Box>> boxes;
    std::vector<std::unique_ptr<Knob>> sends;
    juce::TextButton add { "+ Effect" };
};

class MixerPage final : public Page
{
public:
    MixerPage (Studio& s, Shell& sh) : Page (s, sh, "Mixer", Icon::sliders, 0xff00ffa3), chain (s, sh)
    {
        view.setViewedComponent (&strips, false);
        view.setScrollBarsShown (false, true);
        chainView.setViewedComponent (&chain, false);
        chainView.setScrollBarsShown (false, true);
        fixedView.setViewedComponent (&fixed, false);
        fixedView.setScrollBarsShown (false, true);
        for (auto* c : std::initializer_list<juce::Component*> { &view, &fixedView, &chainView, &addTrack, &addReturn, &options, &select, &all, &act, &fxTab, &modTab, &checkTab, &motionTab })
            addAndMakeVisible (c);
        modulation = makeModulationPanel (s, sh);
        addChildComponent (*modulation);
        check = makeCheckPanel (s);
        addChildComponent (*check);
        motionPanel = makeMotionPanel (s, sh);
        addChildComponent (*motionPanel);
        motionTab.setTooltip ("Motion: automation made for you. Builds, drops, wobbles and more in one click, shapes in time with the song for any control, and morphs between sounds");
        checkTab.setTooltip ("Check my mix: loudness, balance and width, in words, and against a finished song");
        onShowCheck = [safe = juce::Component::SafePointer<MixerPage> (this)]
        {
            if (safe == nullptr) return;
            safe->checkTab.setToggleState (true, juce::dontSendNotification);
            safe->fxTab.setToggleState (false, juce::dontSendNotification);
            safe->modTab.setToggleState (false, juce::dontSendNotification);
            safe->motionTab.setToggleState (false, juce::dontSendNotification);
            safe->resized();
        };
        for (auto* b : { &fxTab, &modTab, &checkTab, &motionTab })
        {
            b->setClickingTogglesState (true);
            b->setRadioGroupId (57);
            b->onClick = [this] { resized(); };
        }
        fxTab.setToggleState (true, juce::dontSendNotification);
        fxTab.setTooltip ("The effects of the selected track");
        modTab.setTooltip ("Modulation: LFOs, random, steps and envelope followers that move controls");
        select.setClickingTogglesState (true);
        select.setColour (juce::TextButton::buttonOnColourId, col::warn);
        select.setTooltip ("Choose several tracks by clicking them. Ctrl-click and Shift-click choose any time");
        select.onClick = [this]
        {
            choosing = select.getToggleState();
            if (! choosing) chosen.clear();
            showChosen();
        };
        all.setTooltip ("Choose every track, or none");
        all.onClick = [this]
        {
            const auto& p = studio.doc.get();
            const bool none = chosen.size() + 1 >= p.tracks.size();
            chosen.clear();
            if (! none)
                for (auto& t : p.tracks)
                    if (t.id != 1) chosen.insert (t.id);
            choosing = ! chosen.empty() || choosing;
            select.setToggleState (choosing, juce::dontSendNotification);
            showChosen();
        };
        act.setTooltip ("What to do with the chosen tracks");
        act.onClick = [this] { chosenMenu(); };
        addTrack.onClick = [this]
        {
            Id id = 0;
            studio.doc.edit ("Add track", [&] (Project& p) { id = p.addTrack ("Track " + juce::String ((int) p.tracks.size())).id; });
            studio.selectTrack (id);
        };
        addReturn.onClick = [this]
        {
            Id id = 0;
            studio.doc.edit ("Add return", [&] (Project& p) { id = p.addTrack ("Return", true).id; });
            studio.selectTrack (id);
        };
        options.onClick = [this]
        {
            for (auto& x : list)
                if (x->id == studio.track) x->menu();
        };
        refresh();
    }
    ~MixerPage() override { onShowCheck = nullptr; }
    juce::String help() const override { return "Faders above, the selected track's effects below. Right-click a strip for sends and outputs."; }
    void refresh() override
    {
        const auto& p = studio.doc.get();
        std::vector<Id> ids;
        // the tracks, then the returns, then the master; tracks inside a folded group are not shown
        const auto hidden = [&p] (const MixTrack& t)
        {
            Id at = t.output;
            for (int hops = 0; at != 0 && at != 1 && hops < 64; ++hops)
            {
                const auto* g = p.track (at);
                if (g == nullptr) break;
                if (g->folded) return true;
                at = g->output;
            }
            return false;
        };
        for (bool ret : { false, true })
            for (size_t i = 1; i < p.tracks.size(); ++i)
                if (p.tracks[i].isReturn == ret && (ret || ! hidden (p.tracks[i]))) ids.push_back (p.tracks[i].id);
        ids.push_back (1);
        std::erase_if (chosen, [&] (Id id) { return p.track (id) == nullptr; });
        std::vector<Id> have;
        have.reserve (list.size());
        for (auto& x : list) have.push_back (x->id);
        if (ids != have)
        {
            list.clear();
            for (Id id : ids)
            {
                list.push_back (std::make_unique<Strip> (studio, shell, id));
                auto* x = list.back().get();
                x->chosen = &chosen;
                x->choosing = &choosing;
                x->onChoose = [this] (Id c, const juce::ModifierKeys& k) { choose (c, k); };
                x->onMoveReturn = [this] (Id c, int by) { moveReturn (studio, c, by); };
                const auto* t = p.track (id);
                (id == 1 || (t != nullptr && t->isReturn) ? fixed : strips).addAndMakeVisible (*x);
            }
            resized();
        }
        for (auto& x : list) x->refresh();
        showChosen();
        chain.refresh();
        chain.setSize (std::max (chainView.getWidth(), chain.neededWidth()), chainView.getHeight() - chainView.getScrollBarThickness());
        repaint();
    }
    void tick() override
    {
        for (auto& x : list) x->tick();
        chain.tick();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 8);
        auto lower = r.removeFromBottom (juce::jlimit (170, 330, r.getHeight() * 42 / 100));
        fitRow (r.removeFromTop (34), { { &select, 80 }, { &all, 50 }, { &act, 130 } }, { { &options, 110 }, { &addReturn, 96 }, { &addTrack, 90 } });
        heads = r.removeFromTop (20);
        auto bar = lower.removeFromTop (34);
        fxTab.setBounds (bar.removeFromLeft (90).reduced (2));
        modTab.setBounds (bar.removeFromLeft (120).reduced (2));
        checkTab.setBounds (bar.removeFromLeft (90).reduced (2));
        motionTab.setBounds (bar.removeFromLeft (90).reduced (2));
        bar.removeFromLeft (8);
        title = bar;
        const bool mods = modTab.getToggleState();
        const bool checks = checkTab.getToggleState();
        const bool moving = motionTab.getToggleState();
        chainView.setVisible (! mods && ! checks && ! moving);
        motionPanel->setVisible (moving);
        motionPanel->setBounds (lower);
        modulation->setVisible (mods);
        check->setVisible (checks);
        check->setBounds (lower);
        chainView.setBounds (lower);
        modulation->setBounds (lower);
        int apart = 1;
        for (auto& t : studio.doc.get().tracks) apart += t.isReturn && t.id != 1;
        fixedView.setBounds (r.removeFromRight (std::min (r.getWidth() * 45 / 100, apart * 96 + 2)));
        r.removeFromRight (10);
        view.setBounds (r);
        layoutStrips();
        chain.setSize (std::max (chainView.getWidth(), chain.neededWidth()), chainView.getHeight() - chainView.getScrollBarThickness());
    }
    void paint (juce::Graphics& g) override
    {
        g.setFont (uiFont (13, true));
        g.setColour (col::greenLight);
        g.drawText ("TRACKS", heads.withX (view.getX() + 4), juce::Justification::centredLeft);
        g.setColour (col::themed (0xffb14cff));
        g.drawText ("RETURNS AND MASTER", heads.withX (fixedView.getX() + 4).withWidth (fixedView.getWidth()), juce::Justification::centredLeft);
        g.setColour (col::themed (0xffb14cff).withAlpha (0.10f));
        g.fillRect (fixedView.getBounds());
        g.setColour (col::themed (0xffb14cff).withAlpha (0.7f));
        g.fillRect (fixedView.getX() - 6, fixedView.getY(), 2, fixedView.getHeight());
        if (auto* t = studio.doc.get().track (studio.track); t != nullptr && fxTab.getToggleState())
        {
            g.setColour (col::ink);
            g.setFont (uiFont (18, true));
            auto* out = studio.doc.get().track (t->output);
            g.drawText (t->name + (out != nullptr ? juce::String (juce::CharPointer_UTF8 ("  \xe2\x86\x92  ")) + out->name : juce::String()), title,
                        juce::Justification::centredLeft);
        }
    }

private:
    void layoutStrips()
    {
        int tracks = 0, others = 0;
        for (auto& s : list) ++(s->getParentComponent() == &fixed ? others : tracks);
        const int w = juce::jlimit (84, 120, view.getWidth() / std::max (6, tracks));
        strips.setSize (std::max (view.getWidth(), w * tracks), view.getHeight() - view.getScrollBarThickness());
        fixed.setSize (std::max (fixedView.getWidth(), 96 * others), fixedView.getHeight() - fixedView.getScrollBarThickness());
        int x = 0, y = 0;
        for (auto& s : list)
        {
            if (s->getParentComponent() == &fixed)
            {
                s->setBounds (y, 0, 96, fixed.getHeight());
                y += 96;
            }
            else
            {
                s->setBounds (x, 0, w, strips.getHeight());
                x += w;
            }
        }
    }
    void choose (Id id, const juce::ModifierKeys& k)
    {
        if (id == 1)
        {
            studio.toast ("The master is always on its own");
            return;
        }
        if (k.isShiftDown() && lastChosen != 0)
        {
            // everything between
            int a = -1, b = -1;
            for (int i = 0; i < (int) list.size(); ++i)
            {
                if (list[(size_t) i]->id == lastChosen) a = i;
                if (list[(size_t) i]->id == id) b = i;
            }
            for (int i = std::min (a, b); a >= 0 && b >= 0 && i <= std::max (a, b); ++i)
                if (list[(size_t) i]->id != 1) chosen.insert (list[(size_t) i]->id);
        }
        else if (! chosen.erase (id))
            chosen.insert (id);
        lastChosen = id;
        showChosen();
    }
    void showChosen()
    {
        act.setEnabled (! chosen.empty());
        act.setButtonText (chosen.empty() ? "Chosen" : juce::String ((int) chosen.size()) + " chosen...");
        for (auto& s : list) s->repaint();
    }
    void chosenMenu()
    {
        juce::PopupMenu m, out, level, send;
        const auto& p = studio.doc.get();
        const juce::String n ((int) chosen.size());
        m.addSectionHeader (n + (chosen.size() == 1 ? " track" : " tracks"));
        level.addItem (10, "0 dB, the usual");
        level.addItem (11, "-3 dB");
        level.addItem (12, "-6 dB");
        level.addItem (13, "-12 dB");
        level.addItem (14, "Silent");
        m.addSubMenu ("Set level to", level);
        m.addItem (1, "Reset: level, pan, mute and solo");
        m.addItem (2, "Centre the pan");
        m.addItem (3, "Mute");
        m.addItem (4, "Unmute");
        m.addItem (5, "Solo");
        m.addItem (6, "Unsolo");
        for (auto& t : p.tracks)
            if (! chosen.contains (t.id)) out.addItem (1000 + (int) t.id, t.name);
        m.addSubMenu ("Output to", out);
        for (auto& t : p.tracks)
            if (t.isReturn && ! chosen.contains (t.id)) send.addItem (1000000 + (int) t.id, t.name);
        m.addSubMenu ("Send to", send, send.getNumItems() > 0);
        m.addItem (7, "Remove their sends");
        m.addItem (8, "Remove their effects");
        m.addItem (15, "Switch their effects off");
        m.addItem (16, "Switch their effects on");
        m.addSeparator();
        m.addItem (9, "Delete them");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (act),
                         [safe = juce::Component::SafePointer<MixerPage> (this)] (int r)
                         {
                             if (safe != nullptr && r > 0) safe->doChosen (r);
                         });
    }

public:
    void doChosen (int r)
    {
        const auto ids = chosen;
        if (ids.empty()) return;
        const auto each = [&] (const char* name, const std::function<void (Project&, MixTrack&)>& f)
        {
            studio.doc.edit (name,
                             [&] (Project& p)
                             {
                                 for (Id id : ids)
                                     if (auto* t = p.track (id)) f (p, *t);
                             });
        };
        if (r >= 1000000)
            each ("Send",
                  [to = (Id) (r - 1000000)] (Project& p, MixTrack& t)
                  {
                      if (std::none_of (t.sends.begin(), t.sends.end(), [to] (auto& s) { return s.to == to; }) && p.canRoute (t.id, to)) t.sends.push_back ({ to, 0.35f });
                  });
        else if (r >= 1000)
            each ("Output",
                  [to = (Id) (r - 1000)] (Project& p, MixTrack& t)
                  {
                      if (p.canRoute (t.id, to)) t.output = to;
                  });
        else if (r >= 10 && r <= 14)
        {
            static constexpr float db[] = { 0, -3, -6, -12, -1000 };
            each ("Set level", [g = r == 14 ? 0.0f : std::pow (10.0f, db[r - 10] / 20)] (Project&, MixTrack& t) { t.gain = g; });
        }
        else if (r == 1)
            each ("Reset tracks",
                  [] (Project&, MixTrack& t)
                  {
                      t.gain = 1;
                      t.pan = 0;
                      t.mute = t.solo = false;
                  });
        else if (r == 2)
            each ("Centre pan", [] (Project&, MixTrack& t) { t.pan = 0; });
        else if (r == 3 || r == 4)
            each (r == 3 ? "Mute" : "Unmute", [r] (Project&, MixTrack& t) { t.mute = r == 3; });
        else if (r == 5 || r == 6)
            each (r == 5 ? "Solo" : "Unsolo", [r] (Project&, MixTrack& t) { t.solo = r == 5; });
        else if (r == 7)
            each ("Remove sends", [] (Project&, MixTrack& t) { t.sends.clear(); });
        else if (r == 8)
        {
            studio.gatherStates();      // so that undo brings plug-ins back as they were
            each ("Remove effects", [] (Project&, MixTrack& t) { t.fx.clear(); });
        }
        else if (r == 15 || r == 16)
            each ("Effects",
                  [r] (Project&, MixTrack& t)
                  {
                      for (auto& d : t.fx) d.bypass = r == 15;
                  });
        else if (r == 9)
        {
            studio.gatherStates();
            studio.doc.edit ("Delete tracks",
                             [&] (Project& p)
                             {
                                 for (Id id : ids) p.removeTrack (id);
                             });
            studio.toast (juce::String ((int) ids.size()) + " tracks deleted. Ctrl+Z brings them back");
            chosen.clear();
            showChosen();
        }
    }
    std::set<Id> chosen;

private:
    juce::Viewport view, fixedView, chainView;
    juce::Component strips, fixed;
    bool choosing = false;
    Id lastChosen = 0;
    juce::Rectangle<int> heads;
    std::unique_ptr<juce::Component> modulation, check, motionPanel;
    juce::TextButton select { "Select" }, all { "All" }, act { "Chosen" }, fxTab { "Effects" }, modTab { "Modulation" }, checkTab { "Check" }, motionTab { "Motion" };
    std::vector<std::unique_ptr<Strip>> list;
    Chain chain;
    juce::TextButton addTrack { "+ Track" }, addReturn { "+ Return" }, options { "Routing..." };
    juce::Rectangle<int> title;
};
}

void sidechainDuck (Studio& s, Id track, Id under)
{
    duckUnder (s, track, under);
}

std::unique_ptr<juce::Component> makeDevicePanel (Studio& s, Shell& sh, Id d)
{
    if (const auto* m = s.doc.get().device (d); m != nullptr && m->kind == DeviceKind::core) return makeCorePanel (s, d);
    return std::make_unique<DevicePanel> (s, sh, d);
}
std::unique_ptr<Page> makeMixerPage (Studio& s, Shell& sh)
{
    return std::make_unique<MixerPage> (s, sh);
}
}
