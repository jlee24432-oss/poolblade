// The channel rack with its step grid, the piano roll, and the focused instrument's panel.
#include "Core/MidiIO.h"
#include "Core/NoteTools.h"
#include "App/Grid.h"
#include "App/Pages.h"

namespace lb
{
namespace
{
namespace nt = lb::notes;
constexpr int kHead = 336, kRow = 40;

// ================================================================ steps
class RackGrid final : public juce::Component,
                       public NavClient,
                       public DropHints,
                       public juce::DragAndDropTarget,
                       public juce::FileDragAndDropTarget,
                       public juce::SettableTooltipClient
{
public:
    RackGrid (Studio& s, Shell& sh) : studio (s), shell (sh)
    {
        markNav (*this);
        getProperties().set ("navFirst", true);
        setTitle ("Channel rack");
        setInfo (*this, "The channel rack: one row per instrument. Click steps for a beat, the name to open the instrument, the light to mute.");
    }
    int steps() const
    {
        const auto p = studio.selectedPattern();
        return p ? juce::jlimit (1, 64, (int) (p->length / kStep)) : 16;
    }
    int rows() const { return (int) studio.doc.get().channels.size(); }
    int needed() const { return std::max (1, rows()) * kRow + 44; }
    juce::Rectangle<int> stepCell (int r, int step) const
    {
        const float w = (float) (getWidth() - kHead - 8) / (float) std::max (16, steps());
        return juce::Rectangle<float> ((float) kHead + (float) step * w, (float) (r * kRow + 4), w, (float) kRow - 8).getSmallestIntegerContainer().reduced (1, 0);
    }
    bool navAction (NavAction a) override
    {
        const int n = rows();
        if (n == 0)
        {
            if (a == NavAction::accept) addMenu();
            return a == NavAction::accept;
        }
        switch (a)
        {
            case NavAction::left:
                if (col < 0) return false;
                --col;
                break;
            case NavAction::right:
                if (col + 1 >= steps()) return false;
                ++col;
                break;
            case NavAction::up:
                if (row == 0) return false;
                --row;
                break;
            case NavAction::down:
                if (row + 1 >= n) return false;
                ++row;
                break;
            case NavAction::accept:
                if (col < 0)
                    open (row);
                else
                    toggle (row, col);
                break;
            case NavAction::alt: mute (row); break;
            case NavAction::menu: rowMenu (row); break;
            case NavAction::more: nudgeGain (row, 0.02f); break;
            case NavAction::less: nudgeGain (row, -0.02f); break;
            default: return false;
        }
        row = juce::jlimit (0, n - 1, row);
        if (a == NavAction::up || a == NavAction::down) studio.selectChannel (studio.doc.get().channels[(size_t) row].id);
        repaint();
        return true;
    }
    juce::Rectangle<int> navBounds() const override
    {
        if (rows() == 0) return {};
        const int r = juce::jlimit (0, rows() - 1, row);
        return col < 0 ? juce::Rectangle<int> (2, r * kRow + 2, kHead - 8, kRow - 4) : stepCell (r, std::min (col, steps() - 1));
    }
    juce::String navHint() const override { return col < 0 ? "A Open   X Mute   Y Menu   Right stick Volume" : "A Step on/off   X Mute   Y Menu   Start Play"; }

    void paint (juce::Graphics& g) override
    {
        const auto& p = studio.doc.get();
        const auto pat = studio.selectedPattern();
        const int n = steps();
        const double beat = studio.engine.getBeat();
        int playStep = -1;
        if (studio.engine.isPlaying() && pat && ! studio.isSongMode()) playStep = (int) (beat * 4);
        for (int r = 0; r < (int) p.channels.size(); ++r)
        {
            const auto& c = p.channels[(size_t) r];
            const bool sel = c.id == studio.channel;
            const auto head = juce::Rectangle<int> (2, r * kRow + 2, kHead - 8, kRow - 4);
            drawGloss (g, head.toFloat(), 8, sel ? col::green : col::themed (0xff44566b), sel);
            auto h = head.reduced (6, 3);
            // light: on = not muted, flashing with the sound
            auto led = h.removeFromLeft (20).toFloat().withSizeKeepingCentre (13, 13);
            auto* rt = studio.engine.builder.channel (c.id);
            const float lev = rt != nullptr ? juce::jlimit (0.0f, 1.0f, rt->level.load()) : 0.0f;
            g.setColour (c.mute ? col::themed (0xff12181f) : col::greenLight.interpolatedWith (col::white, lev));
            g.fillEllipse (led);
            g.setColour (col::black.withAlpha (0.5f));
            g.drawEllipse (led, 1);
            if (c.solo)
            {
                g.setColour (col::warn);
                g.drawEllipse (led.expanded (2), 2);
            }
            h.removeFromLeft (4);
            auto right = h.removeFromRight (140);
            drawIcon (g,
                      c.inst.kind == DeviceKind::plugin    ? Icon::plug
                      : c.inst.kind == DeviceKind::sampler ? Icon::wave
                                                           : Icon::note,
                      h.removeFromLeft (18).toFloat(), col::white.withAlpha (0.9f));
            h.removeFromLeft (5);
            const bool lost = studio.missingReason (c.inst.id).isNotEmpty();
            // the instrument's share of the CPU, when it is worth seeing
            if (const float load = studio.deviceLoad (c.inst.id); load >= 0.005f)
            {
                g.setColour (load >= 0.25f ? col::bad : load >= 0.1f ? col::warn : col::white.withAlpha (0.6f));
                g.setFont (uiFont (11, true));
                const float pct = load * 100;
                g.drawText (pct < 10 ? juce::String (pct, 1) + "%" : juce::String (juce::roundToInt (pct)) + "%", h.removeFromRight (34), juce::Justification::centredRight);
            }
            g.setColour (lost ? col::themed (0xffffc9c4) : col::white);
            g.setFont (uiFont (16, true));
            g.drawFittedText (c.name + (lost ? "  (missing)" : ""), h, juce::Justification::centredLeft, 1, 0.75f);
            drawMini (g, right.removeFromLeft (34), gainToFader (c.gain), false);
            drawMini (g, right.removeFromLeft (34), c.pan * 0.5f + 0.5f, true);
            g.setColour (col::white.withAlpha (0.9f));
            g.setFont (uiFont (12));
            auto* t = p.track (c.track);
            g.drawFittedText (t != nullptr ? t->name : juce::String ("-"), right.reduced (2, 0), juce::Justification::centred, 2, 0.7f);

            const std::vector<Note>* notes = nullptr;
            if (pat)
                if (auto it = pat->notes.find (c.id); it != pat->notes.end() && ! it->second.empty()) notes = &it->second;
            const bool melodic =
                notes != nullptr && std::any_of (notes->begin(), notes->end(), [&] (auto& x) { return x.key != c.rootKey || x.start % kStep != 0 || x.length > kStep * 2; });
            if (melodic)
            {
                // a miniature of the piano roll instead of steps
                const auto area = stepCell (r, 0).getUnion (stepCell (r, n - 1)).toFloat();
                drawInset (g, area, 6);
                int lo = 127, hi = 0;
                for (auto& x : *notes)
                {
                    lo = std::min (lo, x.key);
                    hi = std::max (hi, x.key);
                }
                g.setColour (col::themed (c.colour).brighter (0.3f));
                for (auto& x : *notes)
                    if (x.start < pat->length)
                        g.fillRoundedRectangle (area.getX() + area.getWidth() * (float) x.start / (float) pat->length,
                                                area.getBottom() - 6 - (float) (x.key - lo) / (float) std::max (1, hi - lo) * (area.getHeight() - 10),
                                                std::max (2.0f, area.getWidth() * (float) std::min (x.length, pat->length - x.start) / (float) pat->length - 1), 3, 1);
                if (playStep >= 0)
                {
                    g.setColour (col::greenLight);
                    g.fillRect (area.getX() + area.getWidth() * (float) (beat * kPpq / (double) pat->length), area.getY(), 2.0f, area.getHeight());
                }
                continue;
            }
            for (int s = 0; s < n; ++s)
            {
                const auto cell = stepCell (r, s).toFloat().reduced (0.5f);
                const bool on = pat && hasStep (*pat, c.id, s);
                auto base = (s / 4) % 2 == 0 ? col::themed (0xff48535a) : col::themed (0xff6a767e);
                if (on) base = col::themed (c.colour);
                if (c.mute) base = base.withMultipliedSaturation (0.4f);
                if (s == playStep) base = base.brighter (0.5f);
                drawGloss (g, cell, 5, base, on);
                if (on && notes != nullptr)
                    if (const float pan = nt::stepPan (*notes, s); pan != 0)
                    {
                        // its own pan: a bar from the middle toward that side
                        const float mid = cell.getCentreX(), to = mid + pan * (cell.getWidth() / 2 - 3);
                        g.setColour (col::white.withAlpha (0.85f));
                        g.fillRect (juce::Rectangle<float> (std::min (mid, to), cell.getBottom() - 6, std::max (2.0f, std::abs (to - mid)), 3));
                        g.fillRect (mid - 0.5f, cell.getBottom() - 8, 1.0f, 7.0f);
                    }
            }
        }
        const auto foot = juce::Rectangle<int> (2, rows() * kRow + 4, kHead - 8, 36);
        drawGloss (g, foot.toFloat(), 8, col::themed (0xff00b8ff), hoverAdd);
        g.setColour (col::white);
        g.setFont (uiFont (16, true));
        g.drawText ("+  Add plug-in or instrument", foot, juce::Justification::centred);
        if (dropping)
        {
            g.setColour (col::green.withAlpha (0.25f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 2);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int r = e.y / kRow;
        drag = Drag::none;
        if (r >= rows())
        {
            if (e.y < rows() * kRow + 44 && e.x < kHead) addMenu();
            return;
        }
        row = r;
        const auto& c = studio.doc.get().channels[(size_t) r];
        if (e.x >= kHead)
        {
            col = stepAt (e);
            if (col >= 0 && e.mods.isAltDown())
            {
                // a lit step's own pan: Alt-drag up for right, down for left; Alt-right-click for the middle
                studio.selectChannel (c.id);
                const auto pat = studio.selectedPattern();
                if (! pat || ! hasStep (*pat, c.id, col)) return;
                const auto it = pat->notes.find (c.id);
                start = it == pat->notes.end() ? 0.0f : nt::stepPan (it->second, col);
                drag = Drag::stepPan;
                if (e.mods.isRightButtonDown())
                {
                    setStepPan (r, col, 0);
                    drag = Drag::none;
                }
                return;
            }
            if (col >= 0)
            {
                painting = ! (studio.selectedPattern() && hasStep (*studio.selectedPattern(), c.id, col));
                if (e.mods.isRightButtonDown()) painting = false;
                drag = Drag::steps;
                setStep (r, col, painting);
            }
            studio.selectChannel (c.id);
            return;
        }
        col = -1;
        studio.selectChannel (c.id);
        if (e.mods.isRightButtonDown())
        {
            rowMenu (r);
            return;
        }
        if (e.x < 32)
        {
            if (e.mods.isCtrlDown() || e.mods.isShiftDown())
                studio.doc.edit ("Solo", [&] (Project& p) { p.channels[(size_t) r].solo = ! p.channels[(size_t) r].solo; });
            else
                mute (r);
        }
        else if (e.x >= kHead - 8 - 146 && e.x < kHead - 8 - 112)
        {
            drag = Drag::gain;
            start = gainToFader (c.gain);
        }
        else if (e.x >= kHead - 8 - 112 && e.x < kHead - 8 - 78)
        {
            drag = Drag::pan;
            start = c.pan;
        }
        else if (e.x >= kHead - 8 - 78)
            trackMenu (r);
        else
            drag = Drag::name;
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (row >= rows()) return;
        const Id id = studio.doc.get().channels[(size_t) row].id;
        if (drag == Drag::steps)
        {
            const int s = stepAt (e);
            if (s >= 0 && s != col)
            {
                col = s;
                setStep (row, s, painting);
            }
        }
        else if (drag == Drag::stepPan)
            setStepPan (row, col, juce::jlimit (-1.0f, 1.0f, start - (float) e.getDistanceFromDragStartY() / 60));
        else if (drag == Drag::gain)
        {
            const float v = juce::jlimit (0.0f, 1.0f, start - (float) e.getDistanceFromDragStartY() / 150);
            studio.setTarget ({ Target::Kind::channelGain, id, 0 }, v, true);
        }
        else if (drag == Drag::pan)
        {
            const float v = juce::jlimit (-1.0f, 1.0f, start - (float) e.getDistanceFromDragStartY() / 75);
            studio.setTarget ({ Target::Kind::channelPan, id, 0 }, v * 0.5f + 0.5f, true);
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (drag == Drag::name && ! e.mouseWasDraggedSinceMouseDown()) open (row);
        drag = Drag::none;
        studio.doc.endJoin();
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int r = e.y / kRow;
        if (r < rows() && e.x >= kHead - 8 - 146 && e.x < kHead - 8 - 112)
            studio.setTarget ({ Target::Kind::channelGain, studio.doc.get().channels[(size_t) r].id, 0 }, gainToFader (0.8f), true);
        if (r < rows() && e.x >= kHead - 8 - 112 && e.x < kHead - 8 - 78) studio.setTarget ({ Target::Kind::channelPan, studio.doc.get().channels[(size_t) r].id, 0 }, 0.5f, true);
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        const bool h = e.y >= rows() * kRow && e.y < rows() * kRow + 44 && e.x < kHead;
        if (h != hoverAdd)
        {
            hoverAdd = h;
            repaint();
        }
        juce::String tip;
        if (e.y / kRow < rows() && e.x >= kHead) tip = "A step. Click to switch it on or off, drag to paint. Alt-drag a lit step up or down to pan it.";
        if (e.y / kRow < rows() && e.x < kHead)
            tip = e.x < 32            ? "Mute (Ctrl-click: solo)"
                  : e.x < kHead - 154 ? "Open this instrument"
                  : e.x < kHead - 120 ? "Volume: drag up or down"
                  : e.x < kHead - 86  ? "Pan: drag up or down"
                                      : "Mixer track";
        setTooltip (tip);
    }

    bool isInterestedInDragSource (const SourceDetails& d) override { return isDrop (d.description, "plugin file clip slot pattern"); }
    juce::String dropHint (const juce::String& what, juce::Point<int> p) override
    {
        const auto d = readDrop (studio, what);
        const int r2 = p.x >= 0 && p.x < kHead && p.y >= 0 && p.y / kRow < rows() ? p.y / kRow : -1;
        const auto name = r2 >= 0 ? studio.doc.get().channels[(size_t) r2].name : juce::String();
        if (d.plugin || d.kind != DeviceKind::none)
        {
            if (! d.instrument()) return r2 >= 0 ? "Add to the track of " + name : juce::String ("Add to the selected track");
            return r2 >= 0 ? "Replace the instrument of " + name : juce::String ("Add as a new instrument");
        }
        if (! d.files.isEmpty()) return r2 >= 0 ? "Replace the sound of " + name : juce::String ("Make a new sampler");
        return d.pattern != 0 ? juce::String ("Open this pattern") : juce::String();
    }
    void itemDragEnter (const SourceDetails&) override { setDropping (true); }
    void itemDragMove (const SourceDetails& d) override { dropRow (d.localPosition); }
    void itemDragExit (const SourceDetails&) override { setDropping (false); }
    void itemDropped (const SourceDetails& d) override
    {
        dropRow (d.localPosition);
        const Id to = overRow >= 0 ? studio.doc.get().channels[(size_t) overRow].id : 0;
        setDropping (false);
        dropOnChannel (studio, readDrop (studio, d.description), to);
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override
    {
        return std::any_of (f.begin(), f.end(), [] (auto& x) { return isDropFile (x); });
    }
    void fileDragMove (const juce::StringArray&, int x, int y) override
    {
        dropping = true;
        dropRow ({ x, y });
    }
    void fileDragExit (const juce::StringArray&) override { setDropping (false); }
    void filesDropped (const juce::StringArray& f, int x, int y) override
    {
        dropRow ({ x, y });
        const Id to = overRow >= 0 ? studio.doc.get().channels[(size_t) overRow].id : 0;
        setDropping (false);
        // a MIDI file on a row plays on that instrument
        const auto d = droppedFiles (studio, f, to);
        dropOnChannel (studio, d, d.files.size() == 1 ? to : 0);
    }
    // the name of a row: its sound is replaced; anywhere else a new row is made
    void dropRow (juce::Point<int> p)
    {
        const int r2 = p.x >= 0 && p.x < kHead && p.y >= 0 && p.y / kRow < rows() ? p.y / kRow : -1;
        if (r2 == overRow) return;
        overRow = r2;
        repaint();
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        if (! dropping || overRow < 0) return;
        g.setColour (col::warn);
        g.drawRect (0, overRow * kRow, kHead, kRow, 3);
    }
    int overRow = -1;
    int row = 0, col = 0;

    void addMenu()
    {
        showDeviceMenu (studio, *this, true, [this] (const PluginRef& r) { studio.addPlugin (r); }, [this] (DeviceKind k) { studio.addInstrument (k); });
    }

private:
    enum class Drag
    {
        none,
        steps,
        stepPan,
        gain,
        pan,
        name
    };
    void setStepPan (int r, int s, float pan)
    {
        const auto& c = studio.doc.get().channels[(size_t) r];
        const auto pat = studio.selectedPattern();
        if (! pat) return;
        const Id ch = c.id, pid = pat->id;
        if (pan > -0.04f && pan < 0.04f) pan = 0;      // the middle catches
        studio.doc.edit (
            "Step pan",
            [=] (Project& p)
            {
                if (auto* x = p.editPattern (pid)) nt::setStepPan (x->notes[ch], s, pan);
            },
            "steppan" + juce::String (ch) + "/" + juce::String (s));
        setTooltip (pan == 0 ? juce::String ("Pan: middle") : (pan < 0 ? "Pan: L" : "Pan: R") + juce::String ((int) std::lround (std::abs (pan) * 100)));
    }
    void setDropping (bool b)
    {
        dropping = b;
        if (! b) overRow = -1;
        repaint();
    }
    static void drawMini (juce::Graphics& g, juce::Rectangle<int> r, float v, bool bipolar)
    {
        const auto k = r.toFloat().withSizeKeepingCentre (24, 24);
        const float a0 = -2.4f, a = a0 + v * 4.8f;
        juce::Path arc;
        arc.addCentredArc (k.getCentreX(), k.getCentreY(), 11, 11, 0, bipolar ? 0.0f : a0, a, true);
        g.setColour (col::black.withAlpha (0.35f));
        g.fillEllipse (k);
        g.setColour (col::greenLight);
        g.strokePath (arc, juce::PathStrokeType (3));
        g.setColour (col::white);
        juce::Path t;
        t.addRectangle (-1, -8, 2, 6);
        g.fillPath (t, juce::AffineTransform::rotation (a).translated (k.getCentreX(), k.getCentreY()));
    }
    int stepAt (const juce::MouseEvent& e) const
    {
        for (int s = 0; s < steps(); ++s)
        {
            const auto c = stepCell (0, s);
            if (e.x >= c.getX() - 1 && e.x <= c.getRight()) return s;
        }
        return -1;
    }
    void setStep (int r, int s, bool on)
    {
        const auto& c = studio.doc.get().channels[(size_t) r];
        const auto pat = studio.selectedPattern();
        if (! pat || hasStep (*pat, c.id, s) == on) return;
        const Id ch = c.id, pid = pat->id;
        const int key = c.rootKey;
        studio.doc.edit (
            "Steps",
            [=] (Project& p)
            {
                if (auto* x = p.editPattern (pid)) toggleStep (*x, ch, s, key);
            },
            drag == Drag::steps ? "steps" + juce::String (ch) : juce::String());
    }
    void toggle (int r, int s)
    {
        const auto& c = studio.doc.get().channels[(size_t) r];
        const auto pat = studio.selectedPattern();
        if (pat) setStep (r, s, ! hasStep (*pat, c.id, s));
    }
    void mute (int r)
    {
        studio.doc.edit ("Mute",
                         [r] (Project& p)
                         {
                             if (r < (int) p.channels.size()) p.channels[(size_t) r].mute = ! p.channels[(size_t) r].mute;
                         });
    }
    void nudgeGain (int r, float d)
    {
        const auto& c = studio.doc.get().channels[(size_t) r];
        studio.setTarget ({ Target::Kind::channelGain, c.id, 0 }, juce::jlimit (0.0f, 1.0f, gainToFader (c.gain) + d), true);
    }
    void open (int r)
    {
        const auto& c = studio.doc.get().channels[(size_t) r];
        studio.selectChannel (c.id);
        if (c.inst.kind != DeviceKind::plugin) return;
        const auto why = studio.missingReason (c.inst.id);
        if (why.isNotEmpty())
            studio.toast (why, true);
        else
            studio.openEditor (c.inst.id);
    }
    void trackMenu (int r)
    {
        const auto& p = studio.doc.get();
        juce::PopupMenu m;
        for (auto& t : p.tracks) m.addItem ((int) t.id + 10, t.name, true, p.channels[(size_t) r].track == t.id);
        m.addSeparator();
        m.addItem (1, "New mixer track");
        const Id ch = p.channels[(size_t) r].id;
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this),
                         [this, ch] (int x)
                         {
                             if (x <= 0) return;
                             studio.doc.edit ("Route",
                                              [=] (Project& q)
                                              {
                                                  auto* c = q.channel (ch);
                                                  if (c == nullptr) return;
                                                  const auto name = c->name;
                                                  const Id to = x == 1 ? q.addTrack (name).id : (Id) (x - 10);
                                                  q.channel (ch)->track = to;
                                              });
                         });
    }
    void rowMenu (int r)
    {
        const auto& p = studio.doc.get();
        if (r >= (int) p.channels.size()) return;
        const auto& c = p.channels[(size_t) r];
        const Id ch = c.id;
        juce::PopupMenu m, midi, fill;
        m.addItem (1, "Open", c.inst.kind == DeviceKind::plugin);
        m.addItem (2, "Rename...");
        m.addItem (3, "Swap instrument...");
        m.addItem (4, "Choose sample...", c.inst.kind == DeviceKind::sampler);
        m.addItem (11, "Choose sample from the library", c.inst.kind == DeviceKind::sampler);
        midi.addItem (500, "Nowhere", true, c.midiTo == 0);
        for (auto& o : p.channels)
            if (o.id != ch) midi.addItem (1000 + (int) o.id, o.name, true, c.midiTo == o.id);
        m.addSubMenu ("Also send its notes to", midi);
        for (int k : { 1, 2, 4, 8 }) fill.addItem (20 + k, "Every " + juce::String (k) + (k == 1 ? " step" : " steps"));
        m.addSubMenu ("Fill", fill);
        juce::PopupMenu pans;
        pans.addItem (80, "All in the middle");
        pans.addItem (81, "Left, right, left...");
        pans.addItem (82, "Left, right, a little");
        pans.addItem (83, "Spread from left to right");
        pans.addItem (84, "Here and there");
        m.addSubMenu ("Pan its steps (Alt-drag a step for one)", pans);
        m.addItem (5, "Clear its notes");
        m.addItem (70, "Bounce its notes to a new sampler");
        m.addItem (71, "Bounce its notes to the playlist");
        m.addItem (72, "Bounce the whole pattern to the playlist");
        addFreezeMenu (m, studio, c.track, 60);
        m.addSeparator();
        m.addItem (6, "Automate volume");
        m.addItem (7, "Learn volume from a knob");
        m.addSeparator();
        m.addItem (8, "Move up", r > 0);
        m.addItem (9, "Duplicate");
        m.addItem (10, "Delete");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (30, r * kRow, 200, kRow))).withDeletionCheck (*this),
                         [this, ch, r] (int x) { choose (ch, r, x); });
    }
    void choose (Id ch, int r, int x)
    {
        auto* c = studio.doc.get().channel (ch);
        if (x <= 0 || c == nullptr) return;
        auto edit = [this] (const char* name, std::function<void (Project&)> f) { studio.doc.edit (name, f); };
        const Id pat = studio.pattern;
        if (chooseFreeze (studio, shell, c->track, x, 60)) return;
        if (x >= 70 && x <= 72)
        {
            bouncePattern (studio, shell, pat, x == 72 ? 0 : ch, x == 70);
            return;
        }
        if (x >= 1000)
            edit ("Send notes", [=] (Project& p) { p.channel (ch)->midiTo = (Id) (x - 1000); });
        else if (x == 500)
            edit ("Send notes", [=] (Project& p) { p.channel (ch)->midiTo = 0; });
        else if (x >= 80 && x <= 84)
            edit ("Pan steps",
                  [=, n = steps()] (Project& p)
                  {
                      auto* q = p.editPattern (pat);
                      if (q == nullptr) return;
                      const nt::PanShape shapes[] = { nt::PanShape::centre, nt::PanShape::alternate, nt::PanShape::alternate, nt::PanShape::spread, nt::PanShape::random };
                      nt::panSteps (q->notes[ch], n, shapes[x - 80], x == 82 ? 0.35f : x == 84 ? 0.6f : 0.8f, juce::Random::getSystemRandom().nextInt());
                  });
        else if (x > 20 && x < 40)
            edit ("Fill steps",
                  [=, n = steps()] (Project& p)
                  {
                      auto* q = p.editPattern (pat);
                      if (q == nullptr) return;
                      q->notes[ch].clear();
                      for (int s = 0; s < n; s += x - 20) toggleStep (*q, ch, s, p.channel (ch)->rootKey);
                  });
        else
            switch (x)
            {
                case 1: open (r); break;
                case 2:
                    shell.askText ("Channel name", c->name,
                                   [=, this] (juce::String s)
                                   {
                                       studio.doc.edit ("Rename",
                                                        [=] (Project& p)
                                                        {
                                                            if (auto* k = p.channel (ch)) k->name = s;
                                                        });
                                   });
                    break;
                case 3:
                    showDeviceMenu (
                        studio, *this, true, [=, this] (const PluginRef& ref) { studio.replaceInstrument (ch, ref); },
                        [=, this] (DeviceKind k)
                        {
                            studio.doc.edit ("Swap instrument",
                                             [=] (Project& p)
                                             {
                                                 if (auto* q = p.channel (ch)) q->inst = p.makeDevice (k);
                                             });
                        });
                    break;
                case 4:
                    chooser = std::make_unique<juce::FileChooser> ("Sample", juce::File(), studio.engine.assets.wildcard());
                    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                          [=, this] (const juce::FileChooser& f)
                                          {
                                              if (f.getResult() == juce::File()) return;
                                              studio.doc.edit ("Choose sample",
                                                               [&] (Project& p)
                                                               {
                                                                   if (auto* q = p.channel (ch)) q->inst.sample = f.getResult().getFullPathName();
                                                               });
                                          });
                    break;
                case 11:
                    studio.selectChannel (ch);
                    shell.showBrowser (true);
                    studio.toast ("Right-click a sample and choose Put it in " + c->name);
                    break;
                case 5:
                    edit ("Clear",
                          [=] (Project& p)
                          {
                              if (auto* q = p.editPattern (pat)) q->notes.erase (ch);
                          });
                    break;
                case 6: studio.automate ({ Target::Kind::channelGain, ch, 0 }); break;
                case 7: studio.learn ({ Target::Kind::channelGain, ch, 0 }); break;
                case 8: edit ("Move", [=] (Project& p) { std::swap (p.channels[(size_t) r], p.channels[(size_t) r - 1]); }); break;
                case 9:
                    studio.gatherStates();
                    edit ("Duplicate",
                          [=] (Project& p)
                          {
                              Channel copy = *p.channel (ch);
                              copy.id = p.newId();
                              copy.inst.id = p.newId();
                              copy.name << " 2";
                              const Id nid = copy.id;
                              p.channels.insert (p.channels.begin() + r + 1, copy);
                              for (size_t i = 0; i < p.patterns.size(); ++i)
                                  if (p.patterns[i]->notes.contains (ch))
                                  {
                                      auto* q = p.editPattern (p.patterns[i]->id);
                                      q->notes[nid] = q->notes[ch];
                                  }
                          });
                    break;
                case 10: edit ("Delete channel", [=] (Project& p) { p.removeChannel (ch); }); break;
                default: break;
            }
    }
    Studio& studio;
    Shell& shell;
    Drag drag = Drag::none;
    float start = 0;
    bool painting = true, dropping = false, hoverAdd = false;
    std::unique_ptr<juce::FileChooser> chooser;
};

// ================================================================ piano roll
class PianoRoll final : public juce::Component, public NavClient
{
public:
    PianoRoll (Studio& s, Shell& sh) : studio (s), shell (sh)
    {
        grid.kind = Grid::Kind::fixed;
        grid.step_ = 7;      // sixteenths
        grid.fromString (s.settings.getValue ("grid.roll"));
        rowH = juce::jlimit (7, 32, s.settings.getIntValue ("rollRow", 14));
        markNav (*this);
        setTitle ("Piano roll");
        setInfo (*this, "The piano roll: click to add a note, drag to move or stretch it, right-click to delete. Velocity, its range, chance, release, pan and slide are "
                        "underneath: drag to draw, Shift-drag for a ramp, right-click to reset. The names of the chords are along the top: click one to choose its notes. "
                        "P draws notes, H whole chords, C cuts; Alt with Q, H, S, L, A, U or K quantises, humanises, strums, makes legato, arpeggiates, chops or "
                        "moves into the key; Alt+M lights the key.");
        setWantsKeyboardFocus (true);
        showScale = s.settings.getBoolValue ("rollScale", false);
    }
    static constexpr int kKeys = 54, kVel = 96, kTop = 18;
    static constexpr int kStrips = 6;
    enum class Strip      // what is drawn under the notes
    {
        velocity,
        range,
        chance,
        release,
        pan,
        slide
    };
    Strip strip = Strip::velocity;
    // each strip as 0..1 from the bottom; pan and slide have their middle in the middle
    static bool bipolar (Strip s) { return s == Strip::pan || s == Strip::slide; }
    static constexpr float kSlideMost = 12;      // semitones up or down the strip shows
    static float stripGet (const Note& n, Strip s)
    {
        switch (s)
        {
            case Strip::velocity: return n.velocity;
            case Strip::range: return n.deviation;
            case Strip::chance: return n.chance;
            case Strip::release: return n.release;
            case Strip::pan: return (n.pan + 1) / 2;
            case Strip::slide: return juce::jlimit (0.0f, 1.0f, (n.slide + kSlideMost) / (2 * kSlideMost));
        }
        return 0;
    }
    static void stripSet (Note& n, Strip s, float v)
    {
        switch (s)
        {
            case Strip::velocity: n.velocity = v; break;
            case Strip::range: n.deviation = v; break;
            case Strip::chance: n.chance = v; break;
            case Strip::release: n.release = v; break;
            case Strip::pan: n.pan = std::abs (v - 0.5f) < 0.02f ? 0.0f : v * 2 - 1; break;      // the middle catches
            case Strip::slide: n.slide = std::round (v * 2 * kSlideMost - kSlideMost); break;      // whole semitones
        }
    }
    static juce::String stripWords (Strip s, float v)
    {
        switch (s)
        {
            case Strip::chance: return juce::String ((int) std::lround (v * 100)) + "%";
            case Strip::range: return "+-" + juce::String ((int) std::lround (v * 127));
            case Strip::pan:
            {
                Note n;
                stripSet (n, s, v);
                const int p = (int) std::lround (n.pan * 100);
                return p == 0 ? juce::String ("C") : (p < 0 ? "L" : "R") + juce::String (std::abs (p));
            }
            case Strip::slide:
            {
                Note n;
                stripSet (n, s, v);
                return n.slide == 0 ? juce::String ("0 st") : (n.slide > 0 ? "+" : "") + juce::String ((int) n.slide) + " st";
            }
            case Strip::velocity:
            case Strip::release: break;
        }
        return juce::String (std::max (1, (int) std::lround (v * 127)));
    }
    juce::Rectangle<int> stripTab (int i) const { return { 2, gridBottom() + 2 + i * 15, kKeys - 4, 14 }; }
    // drawing tools
    enum class Tool
    {
        notes,
        chord,
        cut
    };
    Tool tool = Tool::notes;
    int chordKind = 0;
    int arpOrder = -1;      // a chord's notes together, or one after another: up, down, up and down
    bool showScale = false;      // the song's key: its notes are lighter, and new and moved notes keep to it
    bool keyKnown() const { return studio.doc.get().key >= 0; }
    bool snapping() const { return showScale && keyKnown(); }
    int inKey (int k) const { return snapping() ? nt::snapToScale (k, studio.doc.get().key, studio.doc.get().minor) : k; }
    juce::String toolName() const
    {
        if (tool == Tool::cut) return "Cut";
        if (tool == Tool::chord)
            return (chordKind < 0 ? juce::String (chordKind == -3 ? "Key triad" : chordKind == -4 ? "Key 7th" : "Key 9th") : juce::String (nt::chordKinds()[(size_t) chordKind].name)) +
                   (arpOrder < 0 ? "" : arpOrder == 0 ? " arp up" : arpOrder == 1 ? " arp down" : " arp up-down");
        return "Notes";
    }
    std::function<void()> onTool;
    // the chosen notes, or every one
    std::function<bool (const Note&)> chosenNotes() const
    {
        return [s = selection] (const Note& n) { return s.empty() || s.contains (n.start * 128 + n.key); };
    }
    Grid grid;
    std::function<void()> onGrid;
    Tick bar() const { return studio.doc.get().barLength(); }
    Tick cursorStep() const { return grid.snapping ? snap() : kStep; }
    Tick snap() const { return grid.snapping ? std::max<Tick> (1, (Tick) std::llround (grid.step (bar(), pixelsPerTick))) : 1; }
    void gridChanged()
    {
        studio.settings.setValue ("grid.roll", grid.toString());
        if (onGrid) onGrid();
        repaint();
    }
    void gridMenu (juce::Component& near_)
    {
        juce::PopupMenu m;
        grid.addTo (m, 100);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near_).withDeletionCheck (*this),
                         [this] (int r)
                         {
                             if (r == 100 + Grid::kCustomId)
                                 shell.askText ("How many grid lines to a bar?", juce::String (grid.divisions),
                                                [this] (juce::String s)
                                                {
                                                    if (const int n = s.getIntValue(); n >= 1 && n <= 256)
                                                    {
                                                        grid.kind = Grid::Kind::custom;
                                                        grid.divisions = n;
                                                        grid.snapping = true;
                                                        gridChanged();
                                                    }
                                                });
                             else if (grid.choose (r, 100))
                                 gridChanged();
                         });
    }
    int keyHeight() const { return rowH; }
    double ppt() const { return pixelsPerTick; }
    int xOf (Tick t) const { return kKeys + (int) std::lround ((double) (t - scrollX) * pixelsPerTick); }
    Tick tickAt (int x) const { return (Tick) std::llround ((x - kKeys) / pixelsPerTick) + scrollX; }
    int yOf (int key) const { return kTop + (topKey - key) * rowH; }
    int keyAt (int y) const { return juce::jlimit (0, 127, topKey - (int) std::floor ((double) (y - kTop) / rowH)); }
    int gridBottom() const { return getHeight() - kVel; }

    const std::vector<Note>& notes() const
    {
        static const std::vector<Note> none;
        const auto p = studio.selectedPattern();
        if (! p) return none;
        auto it = p->notes.find (studio.channel);
        return it == p->notes.end() ? none : it->second;
    }
    void fit()
    {
        const auto p = studio.selectedPattern();
        if (! p || getWidth() < 100) return;
        pixelsPerTick = (double) (getWidth() - kKeys - 6) / (double) p->length;
        scrollX = 0;
        const auto& n = notes();
        int mid = studio.selectedChannel() != nullptr ? studio.selectedChannel()->rootKey : 60;
        if (! n.empty())
        {
            int lo = 127, hi = 0;
            for (auto& x : n)
            {
                lo = std::min (lo, x.key);
                hi = std::max (hi, x.key);
            }
            mid = (lo + hi) / 2;
        }
        topKey = juce::jlimit (12, 127, mid + (gridBottom() - kTop) / rowH / 2);
        curKey = mid;
        repaint();
    }
    void show()
    {
        const std::pair now (studio.channel, studio.pattern);
        if (now != shown)
        {
            shown = now;
            selection.clear();
            fit();
        }
        repaint();
    }
    void resized() override { fit(); }

    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 8);
        const auto p = studio.selectedPattern();
        const auto* c = studio.selectedChannel();
        if (! p || c == nullptr)
        {
            g.setColour (col::textSoft);
            g.setFont (uiFont (18));
            g.drawText ("Add an instrument to draw notes", getLocalBounds(), juce::Justification::centred);
            return;
        }
        const int bottom = gridBottom();
        const int songKey = studio.doc.get().key;
        const bool songMinor = studio.doc.get().minor, lit = showScale && songKey >= 0;
        {
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (kKeys, kTop, getWidth() - kKeys, bottom - kTop);
            for (int k = keyAt (bottom); k <= topKey; ++k)
            {
                const bool black = juce::MidiMessage::isMidiNoteBlack (k);
                auto row = black ? col::themed (0xff0a0e13) : col::themed (0xff11171f);
                if (lit)
                    row = ! nt::inScale (k, songKey, songMinor) ? col::themed (0xff07090c)
                          : (k - songKey) % 12 == 0             ? col::themed (0xff163225)
                                                                : col::themed (0xff18212b);
                g.setColour (row);
                g.fillRect (kKeys, yOf (k), getWidth(), rowH - 1);
                if (k % 12 == 0)
                {
                    g.setColour (col::white.withAlpha (0.12f));
                    g.fillRect (kKeys, yOf (k) + rowH - 1, getWidth(), 1);
                }
            }
            grid.lines (std::max<Tick> (0, scrollX), std::min (p->length, tickAt (getWidth())), bar(), pixelsPerTick,
                        [&] (Tick t, int strength)
                        {
                            const float alpha[] = { 0.06f, 0.16f, 0.34f, 0.34f };
                            g.setColour (col::white.withAlpha (alpha[strength]));
                            g.fillRect (xOf (t), 0, 1, bottom);
                        });
            g.setColour (col::black.withAlpha (0.35f));
            g.fillRect (xOf (p->length), 0, getWidth(), bottom);
            // other channels, faintly
            for (auto& [id, list] : p->notes)
                if (id != studio.channel)
                {
                    g.setColour (col::white.withAlpha (0.07f));
                    for (auto& n : list) g.fillRect (xOf (n.start), yOf (n.key) + 1, std::max (2, (int) ((double) n.length * pixelsPerTick)), rowH - 3);
                }
            const auto& list = notes();
            for (size_t i = 0; i < list.size(); ++i)
            {
                const auto r = noteRect (list[i]);
                const bool sel = selection.contains (list[i].start * 128 + list[i].key);
                auto base = col::themed (c->colour).withMultipliedSaturation (1.5f).withMultipliedBrightness (0.7f + 0.5f * list[i].velocity);
                drawGloss (g, r.toFloat(), 3, sel ? col::white.interpolatedWith (base, 0.35f) : base, sel);
                if (list[i].slide != 0)
                {
                    // where it slides to, as a line toward that pitch
                    const float to = (float) yOf (list[i].key) + (float) rowH / 2 - list[i].slide * (float) rowH;
                    g.setColour (col::white.withAlpha (0.7f));
                    g.drawLine ((float) r.getX() + 2, (float) r.getCentreY(), (float) r.getRight(), to, 1.5f);
                }
                if (r.getWidth() > 34 && rowH > 11)
                {
                    g.setColour (col::white);
                    g.setFont (uiFont (11, true));
                    g.drawText (juce::MidiMessage::getMidiNoteName (list[i].key, true, true, 3), r.reduced (4, 0), juce::Justification::centredLeft);
                }
            }
            if (lasso)
            {
                g.setColour (col::greenLight.withAlpha (0.25f));
                g.fillRect (lassoRect);
            }
            if (studio.engine.isPlaying() && ! studio.isSongMode())
            {
                g.setColour (col::greenLight);
                g.fillRect (xOf ((Tick) (studio.engine.getBeat() * kPpq)), 0, 2, bottom);
            }
        }
        {
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (0, kTop, kKeys, bottom - kTop);
            for (int k = keyAt (bottom); k <= topKey; ++k)
            {
                const bool black = juce::MidiMessage::isMidiNoteBlack (k);
                auto r = juce::Rectangle<int> (1, yOf (k), kKeys - 3, rowH - 1);
                if (r.getY() >= bottom) continue;
                g.setColour (k == pressedKey ? col::green : black ? col::themed (0xff1a222c) : col::themed (0xffb9c6d3));
                g.fillRect (black ? r.withTrimmedRight (16) : r);
                if (lit && nt::inScale (k, songKey, songMinor))
                {
                    // a mark on the keys of the song's key; brighter on its root
                    g.setColour ((k - songKey) % 12 == 0 ? col::green : col::greenLight.withAlpha (0.55f));
                    g.fillRect (r.getRight() - 4, r.getY() + 1, 3, r.getHeight() - 2);
                }
                if (k % 12 == 0)
                {
                    g.setColour (col::black);
                    g.setFont (uiFont (11, true));
                    g.drawText (juce::MidiMessage::getMidiNoteName (k, true, true, 3), r.reduced (3, 0).withTrimmedRight (3), juce::Justification::centredRight);
                }
            }
        }
        // the chords, along the top
        g.setColour (col::themed (0xff080b0f));
        g.fillRect (1, 1, getWidth() - 2, kTop - 1);
        g.setFont (uiFont (11, true));
        g.setColour (col::textSoft);
        g.drawFittedText (lit ? juce::MidiMessage::getMidiNoteName (songKey, true, false, 3) + (songMinor ? " min" : " maj") : juce::String ("Chords"),
                          juce::Rectangle<int> (3, 1, kKeys - 6, kTop - 2), juce::Justification::centred, 1, 0.7f);
        {
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (kKeys, 0, getWidth() - kKeys, kTop);
            for (auto& ch : chordsOfShown())
            {
                const auto r = juce::Rectangle<int> (xOf (ch.start), 2, std::max (6, xOf (ch.end) - xOf (ch.start) - 2), kTop - 4);
                g.setColour (col::themed (c->colour).withAlpha (0.45f));
                g.fillPath (cutCorners (r.toFloat(), 3));
                g.setColour (col::white);
                g.drawFittedText (ch.name, r.reduced (3, 0), juce::Justification::centredLeft, 1, 0.6f);
            }
        }
        g.setColour (col::black.withAlpha (0.3f));
        g.fillRect (0, bottom, getWidth(), kVel);
        const char* const tabs[] = { "Velocity", "Range", "Chance", "Release", "Pan", "Slide" };
        for (int i = 0; i < kStrips; ++i)
        {
            const auto t = stripTab (i);
            g.setColour ((int) strip == i ? col::green : col::white.withAlpha (0.06f));
            g.fillPath (cutCorners (t.toFloat(), 4));
            g.setColour ((int) strip == i ? col::white : col::textSoft);
            g.setFont (uiFont (10.5f, (int) strip == i));
            g.drawFittedText (tabs[i], t, juce::Justification::centred, 1, 0.8f);
        }
        g.setColour (col::white.withAlpha (0.08f));
        for (float q : { 0.25f, 0.5f, 0.75f, 1.0f }) g.fillRect (kKeys, getHeight() - 4 - (int) ((kVel - 12) * q), getWidth(), 1);
        const int middle = getHeight() - 4 - (kVel - 12) / 2;
        if (bipolar (strip))
        {
            g.setColour (col::white.withAlpha (0.2f));
            g.fillRect (kKeys, middle, getWidth(), 1);
            g.setFont (uiFont (10));
            g.setColour (col::textSoft);
            g.drawText (strip == Strip::pan ? "R" : "+12", kKeys + 4, gridBottom() + 4, 30, 12, juce::Justification::centredLeft);
            g.drawText (strip == Strip::pan ? "L" : "-12", kKeys + 4, getHeight() - 16, 30, 12, juce::Justification::centredLeft);
        }
        for (auto n : notes())
        {
            const int x = xOf (n.start), h = (int) ((float) (kVel - 12) * stripGet (n, strip));
            if (x < kKeys) continue;
            if (bipolar (strip))
            {
                const bool sel = selection.contains (n.start * 128 + n.key);
                const int y = getHeight() - 4 - h;
                g.setColour ((sel ? col::white : col::themed (c->colour)).withAlpha (0.85f));
                g.fillRect (x, std::min (y, middle), 3, std::max (1, std::abs (y - middle)));
                g.fillEllipse ((float) x - 2, (float) y - 3, 7, 7);
                continue;
            }
            const bool sel = selection.contains (n.start * 128 + n.key);
            const auto colour = sel ? col::white : col::themed (c->colour);
            if (strip == Strip::velocity && n.deviation > 0)
            {
                // how far it may stray
                const int up = (int) ((float) (kVel - 12) * std::min (1.0f, n.velocity + n.deviation)),
                          down = (int) ((float) (kVel - 12) * std::max (0.0f, n.velocity - n.deviation));
                g.setColour (colour.withAlpha (0.3f));
                g.fillRect (x - 2, getHeight() - 4 - up, 7, up - down);
            }
            g.setColour (colour.withAlpha (strip == Strip::velocity ? 1.0f : 0.8f));
            g.fillRect (x, getHeight() - 4 - h, 3, h);
            g.fillEllipse ((float) x - 2, (float) (getHeight() - 7 - h), 7, 7);
        }
        if (mode == Mode::velocity && stripSaid >= 0)
        {
            const auto words = stripWords (strip, stripSaid);
            const auto at = juce::Rectangle<int> (46, 20).withCentre ({ juce::jlimit (kKeys + 24, getWidth() - 24, getMouseXYRelative().x), bottom - 12 });
            g.setColour (col::themed (0xee070a0e));
            g.fillPath (cutCorners (at.toFloat(), 5));
            g.setColour (col::greenLight);
            g.setFont (uiFont (14, true));
            g.drawText (words, at, juce::Justification::centred);
        }
        if (mode == Mode::velocity && ramping)
        {
            g.setColour (col::warn);
            g.drawLine ((float) rampFrom.x, (float) rampFrom.y, (float) getMouseXYRelative().x, (float) getMouseXYRelative().y, 1.5f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        const auto* c = studio.selectedChannel();
        const auto p = studio.selectedPattern();
        if (c == nullptr || ! p) return;
        mode = Mode::none;
        if (e.y < kTop)
        {
            // a chord's name chooses its notes
            for (auto& ch : chordsOfShown())
                if (e.x >= xOf (ch.start) && e.x < xOf (ch.end))
                {
                    if (! e.mods.isShiftDown()) selection.clear();
                    for (auto& n : notes())
                        if (n.start < ch.end && n.start + n.length > ch.start) selection.insert (n.start * 128 + n.key);
                    repaint();
                }
            return;
        }
        if (e.x < kKeys && e.y < gridBottom())
        {
            pressKey (keyAt (e.y));
            mode = Mode::keys;
            return;
        }
        if (e.y >= gridBottom())
        {
            for (int i = 0; i < kStrips; ++i)
                if (stripTab (i).contains (e.getPosition()))
                {
                    strip = (Strip) i;
                    repaint();
                    return;
                }
            mode = Mode::velocity;
            before = notes();
            resetting = e.mods.isRightButtonDown();
            ramping = e.mods.isShiftDown() && ! resetting;
            rampFrom = e.getPosition();
            // taken by its own marker, a chosen note moves all the chosen ones with it
            together = false;
            for (auto n : before)
                if (! ramping && ! resetting && selection.size() > 1 && selection.contains (n.start * 128 + n.key) && std::abs (xOf (n.start) - e.x) < 6 &&
                    std::abs (getHeight() - 4 - (int) ((float) (kVel - 12) * stripGet (n, strip)) - e.y) < 9)
                    together = true;
            mouseDrag (e);
            return;
        }
        const int hit = noteAt (e.getPosition());
        const auto& list = notes();
        if (e.mods.isRightButtonDown())
        {
            mode = Mode::erase;
            if (hit >= 0) erase (list[(size_t) hit]);
            return;
        }
        if (tool == Tool::cut)
        {
            // the scissors: cut where it was clicked, on the grid (Alt: anywhere)
            if (hit >= 0)
            {
                const auto n = list[(size_t) hit];
                const Tick at = tickAt (e.x), cut = e.mods.isAltDown() ? at : grid.roundTo (at, bar(), pixelsPerTick);
                const Tick where = cut > n.start && cut < n.start + n.length ? cut : at;
                change ("Cut note",
                        [&] (std::vector<Note>& l)
                        {
                            for (size_t i = 0; i < l.size(); ++i)
                                if (l[i] == n)
                                {
                                    nt::split (l, i, where);
                                    break;
                                }
                        });
                selection.clear();
            }
            repaint();
            return;
        }
        if (tool == Tool::chord && hit < 0 && ! e.mods.isCtrlDown())
        {
            // a whole chord at once, on the clicked key
            const Tick at = tickAt (e.x);
            if (at < 0 || at >= p->length) return;
            const Tick start = std::max<Tick> (0, e.mods.isAltDown() ? at : grid.floorTo (at, bar(), pixelsPerTick));
            const int root = inKey (keyAt (e.y));
            const auto& song = studio.doc.get();
            auto made = chordKind < 0 ? nt::stampInKey (start, lastLength, root, -chordKind, song.key, song.minor, 0.8f) : nt::stamp (start, lastLength, root, chordKind, 0.8f);
            if (arpOrder >= 0)
            {
                std::vector<int> keys;
                for (auto& n : made) keys.push_back (n.key);
                const Tick step = std::max<Tick> (kStep / 4, snap());
                made = nt::arpeggiate (keys, start, std::max (lastLength, step * (Tick) keys.size()), step, (nt::ArpOrder) arpOrder, 0.8f);
            }
            std::erase_if (made, [&] (const Note& n) { return n.start >= p->length; });
            if (made.empty()) return;
            keptSelection.clear();
            change ("Add chord", [&] (std::vector<Note>& l) { l.insert (l.end(), made.begin(), made.end()); });
            selection.clear();
            for (auto& n : made) selection.insert (n.start * 128 + n.key);
            original = made.front();
            mode = Mode::move;
            for (auto& n : made) studio.engine.noteOn (studio.channel, n.key, 0.6f);
            juce::Timer::callAfterDelay (250,
                                         [s = &studio, ch = studio.channel, made]
                                         {
                                             for (auto& n : made) s->engine.noteOff (ch, n.key);
                                         });
            before = notes();
            curKey = original.key;
            curTick = original.start;
            repaint();
            return;
        }
        if (e.mods.isCtrlDown() && hit < 0)
        {
            lasso = true;
            mode = Mode::lasso;
            if (! e.mods.isShiftDown()) selection.clear();
            return;
        }
        if (hit >= 0)
        {
            original = list[(size_t) hit];
            const auto key = original.start * 128 + original.key;
            if (! selection.contains (key))
            {
                if (! e.mods.isShiftDown()) selection.clear();
                selection.insert (key);
            }
            mode = e.x > noteRect (original).getRight() - std::min (9, noteRect (original).getWidth() / 3) ? Mode::resize : Mode::move;
            lastLength = original.length;
            pressKey (original.key);
        }
        else
        {
            const Tick at = tickAt (e.x);
            if (at < 0 || at >= p->length) return;
            original = { std::max<Tick> (0, e.mods.isAltDown() ? at : grid.floorTo (at, bar(), pixelsPerTick)), lastLength, inKey (keyAt (e.y)), 0.8f };
            addNote (original);
            selection = { original.start * 128 + original.key };
            mode = Mode::move;
            pressKey (original.key);
        }
        before = notes();
        curKey = original.key;
        curTick = original.start;
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto p = studio.selectedPattern();
        if (! p) return;
        switch (mode)
        {
            case Mode::keys: pressKey (keyAt (e.y)); break;
            case Mode::erase:
                if (const int h = noteAt (e.getPosition()); h >= 0) erase (notes()[(size_t) h]);
                break;
            case Mode::velocity:
            {
                const auto valueAt = [this] (float y) { return (float) (getHeight() - 4 - y) / (float) (kVel - 12); };
                const float least = strip == Strip::velocity ? 1.0f / 127 : 0.0f, v = juce::jlimit (least, 1.0f, valueAt ((float) e.y));
                stripSaid = resetting ? stripGet (Note(), strip) : v;
                const auto all = chosenNotes();
                const char* const names[] = { "Velocity", "Velocity range", "Chance", "Release", "Note pan", "Slide" };
                change (
                    names[(int) strip],
                    [&] (std::vector<Note>& list)
                    {
                        if (resetting)
                        {
                            // back to what a new note has
                            for (auto& n : list)
                                if (all (n) && std::abs (xOf (n.start) - e.x) < 5) stripSet (n, strip, stripGet (Note(), strip));
                        }
                        else if (together)
                        {
                            list = before;
                            const float by = valueAt ((float) e.y) - valueAt ((float) rampFrom.y);
                            for (auto& n : list)
                                if (all (n)) stripSet (n, strip, juce::jlimit (least, 1.0f, stripGet (n, strip) + by));
                        }
                        else if (ramping)
                        {
                            // a straight line from where it was started
                            list = before;
                            const int x0 = std::min (rampFrom.x, e.x), x1 = std::max (rampFrom.x, e.x);
                            for (auto& n : list)
                                if (const int x = xOf (n.start); all (n) && x >= x0 - 3 && x <= x1 + 3)
                                {
                                    const float part = e.x == rampFrom.x ? 1.0f : (float) (x - rampFrom.x) / (float) (e.x - rampFrom.x);
                                    stripSet (n, strip, juce::jlimit (least, 1.0f, valueAt ((float) rampFrom.y + part * (float) (e.y - rampFrom.y))));
                                }
                        }
                        else
                            for (auto& n : list)
                                if (all (n) && std::abs (xOf (n.start) - e.x) < 5) stripSet (n, strip, v);
                    },
                    "strip" + juce::String ((int) strip));
                break;
            }
            case Mode::lasso:
                lassoRect = juce::Rectangle<int> (e.getMouseDownPosition(), e.getPosition());
                selection.clear();
                for (auto& n : notes())
                    if (noteRect (n).intersects (lassoRect)) selection.insert (n.start * 128 + n.key);
                break;
            case Mode::move:
            case Mode::resize:
            {
                const bool fine = e.mods.isAltDown();
                const Tick step = fine ? 1 : snap();
                Tick dt = (Tick) std::llround (e.getDistanceFromDragStartX() / pixelsPerTick);
                if (! fine) dt = (Tick) std::llround ((double) dt / (double) step) * step;
                int dk = mode == Mode::move ? -(int) std::lround ((double) e.getDistanceFromDragStartY() / rowH) : 0;
                const auto chosen = selectionBefore();
                for (auto& n : chosen)
                {
                    if (mode == Mode::move)
                    {
                        dt = std::max (dt, -n.start);
                        dt = std::min (dt, p->length - 1 - n.start);
                        dk = juce::jlimit (-n.key, 127 - n.key, dk);
                    }
                }
                std::set<Tick> moved;
                const bool resizing = mode == Mode::resize;
                change (
                    resizing ? "Resize notes" : "Move notes",
                    [&] (std::vector<Note>& list)
                    {
                        list = before;
                        for (auto& n : list)
                            if (std::any_of (chosen.begin(), chosen.end(), [&] (auto& x) { return x == n; }))
                            {
                                if (resizing)
                                    n.length = std::max<Tick> (fine ? 10 : std::min (kStep / 2, std::max<Tick> (10, snap())), n.length + dt);
                                else
                                {
                                    n.start += dt;
                                    n.key = dk != 0 ? inKey (n.key + dk) : n.key;      // moved up or down, it keeps to the key
                                }
                                moved.insert (n.start * 128 + n.key);
                                lastLength = n.length;
                            }
                    },
                    "notes");
                selection = moved;
                if (dk != 0) pressKey (inKey (original.key + dk));
                break;
            }
            case Mode::none: break;
        }
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        pressKey (-1);
        mode = Mode::none;
        lasso = false;
        resetting = false;
        stripSaid = -1;
        before.clear();
        studio.doc.endJoin();
        repaint();
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        const int h = e.x >= kKeys && e.y < gridBottom() ? noteAt (e.getPosition()) : -1;
        const bool edge = h >= 0 && e.x > noteRect (notes()[(size_t) h]).getRight() - std::min (9, noteRect (notes()[(size_t) h]).getWidth() / 3);
        setMouseCursor (h >= 0 && tool == Tool::cut ? juce::MouseCursor::IBeamCursor
                        : edge                      ? juce::MouseCursor::LeftRightResizeCursor
                        : h >= 0                    ? juce::MouseCursor::DraggingHandCursor
                        : tool == Tool::chord && e.y >= kTop && e.y < gridBottom() && e.x >= kKeys ? juce::MouseCursor::CrosshairCursor
                                                                                           : juce::MouseCursor::NormalCursor);
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (e.mods.isCtrlDown())
        {
            const Tick at = tickAt (e.x);
            pixelsPerTick = juce::jlimit (0.005, 1.2, pixelsPerTick * std::exp (w.deltaY * 0.6));
            scrollX = std::max<Tick> (0, at - (Tick) ((e.x - kKeys) / pixelsPerTick));
            if (onGrid) onGrid();
        }
        else if (e.mods.isAltDown())
        {
            const int key = keyAt (e.y);
            rowH = juce::jlimit (7, 32, rowH + (w.deltaY > 0 ? 1 : -1));
            topKey = juce::jlimit (12, 127, key + (e.y - kTop) / rowH);
            studio.settings.setValue ("rollRow", rowH);
        }
        else if (e.mods.isShiftDown())
            scrollX = std::max<Tick> (0, scrollX - (Tick) (w.deltaY * 300 / pixelsPerTick));
        else
            topKey = juce::jlimit (12, 127, topKey + (int) std::lround (w.deltaY * 12));
        repaint();
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
        {
            change ("Delete notes", [&] (std::vector<Note>& l) { std::erase_if (l, [&] (auto& n) { return selection.contains (n.start * 128 + n.key); }); });
            selection.clear();
            return true;
        }
        if (grid.key (k, bar(), pixelsPerTick))
        {
            gridChanged();
            return true;
        }
        if (k == juce::KeyPress ('a', juce::ModifierKeys::ctrlModifier, 0))
        {
            for (auto& n : notes()) selection.insert (n.start * 128 + n.key);
            repaint();
            return true;
        }
        if (k == juce::KeyPress ('d', juce::ModifierKeys::ctrlModifier, 0))
        {
            duplicate();
            return true;
        }
        // the drawing tools: P notes, C cut, H chords
        for (auto [ch, t] : { std::pair { 'p', Tool::notes }, std::pair { 'c', Tool::cut }, std::pair { 'h', Tool::chord } })
            if (k == juce::KeyPress (ch))
            {
                tool = t;
                if (onTool) onTool();
                repaint();
                return true;
            }
        // the tools, with Alt: Q quantise, H humanise, S strum, L legato, A arpeggiate, U chop, K into the key; Alt+M lights the key
        for (auto [ch, r] : { std::pair { 'q', 200 }, std::pair { 'h', 201 }, std::pair { 's', 301 }, std::pair { 'l', 400 }, std::pair { 'a', 501 }, std::pair { 'u', 600 },
                              std::pair { 'k', 700 } })
            if (k == juce::KeyPress (ch, juce::ModifierKeys::altModifier, 0))
            {
                runTool (r);
                return true;
            }
        if (k == juce::KeyPress ('m', juce::ModifierKeys::altModifier, 0))
        {
            setShowScale (! showScale);
            return true;
        }
        if (! selection.empty() && (k.getKeyCode() == juce::KeyPress::upKey || k.getKeyCode() == juce::KeyPress::downKey))
        {
            const int d = (k.getKeyCode() == juce::KeyPress::upKey ? 1 : -1) * (k.getModifiers().isCtrlDown() || k.getModifiers().isShiftDown() ? 12 : 1);
            std::set<Tick> moved;
            change ("Transpose",
                    [&] (std::vector<Note>& l)
                    {
                        for (auto& n : l)
                            if (selection.contains (n.start * 128 + n.key))
                            {
                                n.key = juce::jlimit (0, 127, n.key + d);
                                moved.insert (n.start * 128 + n.key);
                            }
                    });
            selection = moved;
            return true;
        }
        return false;
    }
    bool navAction (NavAction a) override
    {
        const auto p = studio.selectedPattern();
        if (! p || studio.selectedChannel() == nullptr) return false;
        switch (a)
        {
            case NavAction::left:
                if (curTick == 0) return false;
                curTick = std::max<Tick> (0, curTick - cursorStep());
                break;
            case NavAction::right:
                if (curTick + cursorStep() >= p->length) return false;
                curTick += cursorStep();
                break;
            case NavAction::up:
                if (curKey >= 127) return false;
                ++curKey;
                break;
            case NavAction::down:
                if (curKey <= 0) return false;
                --curKey;
                break;
            case NavAction::accept:
                if (const int h = cursorNote(); h >= 0)
                    erase (notes()[(size_t) h]);
                else
                {
                    addNote ({ curTick, lastLength, curKey, 0.8f });
                    studio.engine.noteOn (studio.channel, curKey, 0.7f);
                    juce::Timer::callAfterDelay (150, [s = &studio, ch = studio.channel, k = curKey] { s->engine.noteOff (ch, k); });
                }
                break;
            case NavAction::alt:
            case NavAction::menu:
                // shorter, longer
                if (const int h = cursorNote(); h >= 0)
                {
                    const auto n = notes()[(size_t) h];
                    change ("Note length",
                            [&] (std::vector<Note>& l)
                            {
                                for (auto& x : l)
                                    if (x == n)
                                    {
                                        x.length = std::max<Tick> (kStep, x.length + (a == NavAction::menu ? kStep : -kStep));
                                        lastLength = x.length;
                                    }
                            });
                }
                break;
            case NavAction::more: topKey = std::min (127, topKey + 1); break;
            case NavAction::less: topKey = std::max (12, topKey - 1); break;
            default: return false;
        }
        while (yOf (curKey) < kTop && topKey < 127) ++topKey;
        while (yOf (curKey) + rowH > gridBottom() && topKey > 12) --topKey;
        if (xOf (curTick) > getWidth() - 40) scrollX += p->length / 8;
        if (xOf (curTick) < kKeys) scrollX = curTick;
        repaint();
        return true;
    }
    juce::Rectangle<int> navBounds() const override { return { xOf (curTick), yOf (curKey), std::max (8, (int) ((double) cursorStep() * pixelsPerTick)), rowH }; }
    juce::String navHint() const override { return "A Add / remove note   X Shorter   Y Longer   Right stick Scroll"; }

    void quantise()
    {
        change ("Quantise",
                [&] (std::vector<Note>& l)
                {
                    const auto p = studio.selectedPattern();
                    for (auto& n : l)
                        if (selection.empty() || selection.contains (n.start * 128 + n.key))
                            n.start = juce::jlimit<Tick> (0, p->length - 1,
                                                          grid.snapping ? grid.roundTo (n.start, bar(), pixelsPerTick) : (Tick) std::llround ((double) n.start / kStep) * kStep);
                });
        selection.clear();
    }
    void duplicate()
    {
        const auto p = studio.selectedPattern();
        if (! p) return;
        std::vector<Note> chosen;
        for (auto& n : notes())
            if (selection.empty() || selection.contains (n.start * 128 + n.key)) chosen.push_back (n);
        if (chosen.empty()) return;
        Tick from = chosen.front().start, to = 0;
        for (auto& n : chosen) to = std::max (to, n.start + n.length);
        from = from / kPpq * kPpq;
        const Tick shift = std::max<Tick> (kPpq, ((to - from + kPpq - 1) / kPpq) * kPpq);
        std::set<Tick> fresh;
        change ("Duplicate notes",
                [&] (std::vector<Note>& l)
                {
                    for (auto n : chosen)
                    {
                        n.start += shift;
                        if (n.start >= p->length) continue;
                        l.push_back (n);
                        fresh.insert (n.start * 128 + n.key);
                    }
                });
        selection = fresh;
    }

    // The chords the notes make, kept until the notes change.
    const std::vector<nt::ChordAt>& chordsOfShown() const
    {
        const auto& l = notes();
        if (l != chordsFor)
        {
            chordsFor = l;
            chordsSeen = nt::chordsOf (l);
        }
        return chordsSeen;
    }
    // A tool on the chosen notes (or all of them), which stay chosen afterwards.
    void applyTool (const char* name, const std::function<void (std::vector<Note>&)>& f)
    {
        const bool all = selection.empty();
        std::set<Tick> fresh;
        change (name,
                [&] (std::vector<Note>& l)
                {
                    std::vector<Note> mine, rest;
                    for (auto& n : l) (all || selection.contains (n.start * 128 + n.key) ? mine : rest).push_back (n);
                    f (mine);
                    if (! all)
                        for (auto& n : mine) fresh.insert (n.start * 128 + n.key);
                    l = rest;
                    l.insert (l.end(), mine.begin(), mine.end());
                });
        selection = fresh;
        keptSelection.clear();
        repaint();
    }
    void toolsMenu (juce::Component& near_)
    {
        const auto& p = studio.doc.get();
        const auto* ch = studio.selectedChannel();
        juce::PopupMenu m, q, h, s, arp, range;
        const auto on = selection.empty() ? juce::String (" (all notes)") : juce::String (" (chosen notes)");
        for (int pct : { 100, 75, 50, 25 }) q.addItem (100 + pct, juce::String (pct) + "% onto the grid");
        m.addSubMenu ("Quantise starts" + on, q);
        h.addItem (201, "A little: timing and velocity");
        h.addItem (202, "More");
        h.addItem (203, "Only velocity");
        m.addSubMenu ("Humanise" + on, h);
        s.addItem (301, "Up, quick");
        s.addItem (302, "Up, slow");
        s.addItem (303, "Down, quick");
        s.addItem (304, "Down, slow");
        m.addSubMenu ("Strum chords" + on, s);
        m.addItem (400, "Legato: each note lasts until the next" + on);
        arp.addItem (501, "Up");
        arp.addItem (502, "Down");
        arp.addItem (503, "Up and down");
        m.addSubMenu ("Arpeggiate chords, one step of the grid each" + on, arp);
        m.addItem (600, "Chop into steps of the grid" + on);
        m.addItem (700, "Move into the key" + (p.key >= 0 ? " of " + juce::MidiMessage::getMidiNoteName (p.key, true, false, 3) + (p.minor ? " minor" : " major") : juce::String()) + on,
                   p.key >= 0);
        m.addSeparator();
        for (int r : { 1, 2, 3, 5, 7, 12, 24, 48 }) range.addItem (800 + r, juce::String (r) + (r == 1 ? " semitone" : " semitones"), true, ch != nullptr && ch->bendRange == r);
        m.addSubMenu ("Slide range: the instrument's pitch bend range", range, ch != nullptr);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near_).withDeletionCheck (*this), [this] (int r) { runTool (r); });
    }
    void runTool (int r)
    {
        const Tick g = std::max<Tick> (1, grid.snapping ? snap() : kStep);
        const auto& p = studio.doc.get();
        if (r >= 100 && r <= 200)
            applyTool ("Quantise", [&] (std::vector<Note>& l) { nt::quantize (l, g, (float) (r - 100) / 100, nullptr); });
        else if (r >= 201 && r <= 203)
            applyTool ("Humanise",
                  [&] (std::vector<Note>& l)
                  { nt::humanize (l, r == 203 ? 0 : r == 202 ? kStep / 8 : kStep / 20, r == 202 ? 0.15f : 0.07f, juce::Random::getSystemRandom().nextInt(), nullptr); });
        else if (r >= 301 && r <= 304)
            applyTool ("Strum", [&] (std::vector<Note>& l) { nt::strum (l, r == 301 || r == 303 ? kStep / 12 : kStep / 4, r >= 303, nullptr); });
        else if (r == 400)
            applyTool ("Legato", [&] (std::vector<Note>& l) { nt::legato (l, nullptr); });
        else if (r >= 501 && r <= 503)
            applyTool ("Arpeggiate",
                  [&] (std::vector<Note>& l)
                  {
                      // each group of notes that start together becomes one line
                      std::map<Tick, std::vector<Note>> groups;
                      for (auto& n : l) groups[n.start].push_back (n);
                      std::vector<Note> out;
                      for (auto& [at, group] : groups)
                      {
                          if (group.size() < 2)
                          {
                              out.insert (out.end(), group.begin(), group.end());
                              continue;
                          }
                          std::vector<int> keys;
                          Tick len = 0;
                          float vel = 0;
                          for (auto& n : group)
                          {
                              keys.push_back (n.key);
                              len = std::max (len, n.length);
                              vel += n.velocity / (float) group.size();
                          }
                          for (auto& n : nt::arpeggiate (keys, at, len, g, (nt::ArpOrder) (r - 501), vel)) out.push_back (n);
                      }
                      l = out;
                  });
        else if (r == 600)
            applyTool ("Chop notes",
                  [&] (std::vector<Note>& l)
                  {
                      for (size_t i = 0; i < l.size(); ++i)
                          for (Tick at = (l[i].start / g + 1) * g; at < l[i].start + l[i].length; at += g)
                              if (nt::split (l, i, at)) break;      // the rest is cut when its turn comes
                  });
        else if (r == 700)
            applyTool ("Move into the key", [&] (std::vector<Note>& l) { nt::toScale (l, p.key, p.minor, nullptr); });
        else if (r > 800 && r <= 848)
        {
            const Id ch = studio.channel;
            studio.doc.edit ("Slide range",
                             [=] (Project& pr)
                             {
                                 if (auto* c = pr.channel (ch)) c->bendRange = r - 800;
                             });
            studio.toast ("Slides now reach " + juce::String (r - 800) + " semitones at most. Set the instrument's pitch bend range to the same");
        }
    }
    void drawMenu (juce::Component& near_)
    {
        juce::PopupMenu m, chords, arps;
        m.addItem (1, "Notes: click to add, drag to move", true, tool == Tool::notes);
        m.addItem (2, "Cut: click a note to cut it in two", true, tool == Tool::cut);
        const auto& kinds = nt::chordKinds();
        // chords made from the song's key: the right kind on every note of the scale
        const bool known = keyKnown();
        chords.addItem (93, "Of the key: triads", known, tool == Tool::chord && chordKind == -3);
        chords.addItem (94, "Of the key: sevenths", known, tool == Tool::chord && chordKind == -4);
        chords.addItem (95, "Of the key: ninths", known, tool == Tool::chord && chordKind == -5);
        chords.addSeparator();
        for (int i = 0; i < (int) kinds.size(); ++i) chords.addItem (100 + i, kinds[(size_t) i].name, true, tool == Tool::chord && chordKind == i);
        m.addSubMenu ("Chords: click to add a whole chord", chords, true, nullptr, tool == Tool::chord);
        arps.addItem (10, "Together", true, arpOrder < 0);
        arps.addItem (11, "One after another, up", true, arpOrder == 0);
        arps.addItem (12, "One after another, down", true, arpOrder == 1);
        arps.addItem (13, "One after another, up and down", true, arpOrder == 2);
        m.addSubMenu ("How a chord is played", arps);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near_).withDeletionCheck (*this),
                         [this] (int r)
                         {
                             if (r == 1) tool = Tool::notes;
                             if (r == 2) tool = Tool::cut;
                             if (r >= 100 || (r >= 93 && r <= 95))
                             {
                                 tool = Tool::chord;
                                 chordKind = r >= 100 ? r - 100 : -(r - 90);
                             }
                             if (r >= 10 && r <= 13)
                             {
                                 arpOrder = r - 11;
                                 tool = Tool::chord;
                             }
                             if (r > 0 && onTool) onTool();
                         });
    }
    void scaleMenu (juce::Component& near_)
    {
        const auto& p = studio.doc.get();
        juce::PopupMenu m, maj, min;
        m.addItem (1, "Show the key and keep notes in it", p.key >= 0, showScale && p.key >= 0);
        for (int k = 0; k < 12; ++k)
        {
            maj.addItem (100 + k, juce::MidiMessage::getMidiNoteName (k, true, false, 3) + " major", true, p.key == k && ! p.minor);
            min.addItem (200 + k, juce::MidiMessage::getMidiNoteName (k, true, false, 3) + " minor", true, p.key == k && p.minor);
        }
        m.addSubMenu ("The song's key: major", maj);
        m.addSubMenu ("The song's key: minor", min);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near_).withDeletionCheck (*this),
                         [this] (int r)
                         {
                             if (r == 1) setShowScale (! showScale);
                             if (r >= 100 && r < 224)
                             {
                                 const int k = r % 100;
                                 const bool mi = r >= 200;
                                 studio.doc.edit ("Song key",
                                                  [=] (Project& pr)
                                                  {
                                                      pr.key = k;
                                                      pr.minor = mi;
                                                  });
                                 setShowScale (true);
                             }
                         });
    }
    void setShowScale (bool on)
    {
        showScale = on;
        studio.settings.setValue ("rollScale", on);
        if (onTool) onTool();
        repaint();
    }

private:
    enum class Mode
    {
        none,
        keys,
        move,
        resize,
        erase,
        lasso,
        velocity
    };
    juce::Rectangle<int> noteRect (const Note& n) const { return { xOf (n.start), yOf (n.key), std::max (4, (int) ((double) n.length * pixelsPerTick) - 1), rowH - 1 }; }
    int noteAt (juce::Point<int> p) const
    {
        const auto& l = notes();
        for (int i = (int) l.size(); --i >= 0;)
            if (noteRect (l[(size_t) i]).contains (p)) return i;
        return -1;
    }
    int cursorNote() const
    {
        const auto& l = notes();
        for (int i = (int) l.size(); --i >= 0;)
            if (l[(size_t) i].key == curKey && l[(size_t) i].start <= curTick && l[(size_t) i].start + l[(size_t) i].length > curTick) return i;
        return -1;
    }
    std::vector<Note> selectionBefore() const
    {
        if (! keptSelection.empty() && ! before.empty() && keptFor == before) return keptSelection;
        std::vector<Note> out;
        for (auto& n : before)
            if (selection.contains (n.start * 128 + n.key)) out.push_back (n);
        keptSelection = out;
        keptFor = before;
        return out;
    }
    void change (const char* name, const std::function<void (std::vector<Note>&)>& f, const juce::String& join = {})
    {
        const Id ch = studio.channel, pat = studio.pattern;
        studio.doc.edit (
            name,
            [&] (Project& p)
            {
                if (auto* x = p.editPattern (pat))
                {
                    f (x->notes[ch]);
                    sortNotes (x->notes[ch]);
                }
            },
            join.isEmpty() ? join : join + juce::String (ch) + "/" + juce::String (pat));
    }
    void addNote (const Note& n)
    {
        keptSelection.clear();
        change ("Add note", [&] (std::vector<Note>& l) { l.push_back (n); });
    }
    void erase (const Note& n)
    {
        change ("Delete note", [&] (std::vector<Note>& l) { std::erase (l, n); });
    }
    void pressKey (int k)
    {
        if (k == pressedKey) return;
        if (pressedKey >= 0) studio.engine.noteOff (pressedChannel, pressedKey);
        pressedKey = k;
        pressedChannel = studio.channel;
        if (k >= 0) studio.engine.noteOn (studio.channel, k, 0.7f);
        repaint();
    }
    Studio& studio;
    Shell& shell;
    std::pair<Id, Id> shown { 0, 0 };
    double pixelsPerTick = 0.1;
    Tick scrollX = 0, lastLength = kStep, curTick = 0;
    int topKey = 84, rowH = 14, curKey = 60, pressedKey = -1;
    Id pressedChannel = 0;
    Mode mode = Mode::none;
    Note original;
    std::vector<Note> before;
    mutable std::vector<Note> keptSelection, keptFor;
    std::set<Tick> selection;
    bool lasso = false, ramping = false, together = false, resetting = false;
    mutable std::vector<Note> chordsFor;
    mutable std::vector<nt::ChordAt> chordsSeen;
    juce::Point<int> rampFrom;
    float stripSaid = -1;
    juce::Rectangle<int> lassoRect;
};

// ================================================================ page
class RackPage final : public Page
{
public:
    RackPage (Studio& s, Shell& sh) : Page (s, sh, "Rack", Icon::grid, 0), grid (s, sh), roll (s, sh)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &patterns, &newButton, &copyButton, &menuButton, &shorter, &longer, &swing, &addButton, &quantise, &gridButton,
                                                                 &rollTab, &soundTab, &velocityTab, &grooveTab, &modeButton, &samplesButton, &catchButton, &drawButton,
                                                                 &toolsButton, &scaleButton })
            addAndMakeVisible (c);
        view.setViewedComponent (&grid, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        addAndMakeVisible (roll);
        patterns.setTitle ("Pattern");
        patterns.onChange = [this]
        {
            if (patterns.getSelectedId() > 0) studio.selectPattern ((Id) patterns.getSelectedId());
        };
        newButton.onClick = [this] { addPattern (false); };
        copyButton.onClick = [this] { addPattern (true); };
        menuButton.onClick = [this] { patternMenu(); };
        shorter.onClick = [this] { scaleLength (false); };
        longer.onClick = [this] { scaleLength (true); };
        swing.onValueChange = [this]
        {
            const Id id = studio.pattern;
            const float v = (float) swing.getValue();
            if (auto p = studio.selectedPattern(); p && p->swing != v)
                studio.doc.edit (
                    "Swing",
                    [=] (Project& pr)
                    {
                        if (auto* x = pr.editPattern (id)) x->swing = v;
                    },
                    "swing");
        };
        setThemedColour (addButton, juce::TextButton::buttonColourId, 0xff00b8ff);
        addButton.onClick = [this] { shell.showPage ("Arsenal"); };
        quantise.onClick = [this] { roll.quantise(); };
        quantise.setTooltip ("Move the chosen notes, or all, onto the grid");
        gridButton.setTooltip ("The grid of the piano roll: its size, triplets, and whether notes snap to it");
        gridButton.onClick = [this] { roll.gridMenu (gridButton); };
        roll.onGrid = [this] { showGrid(); };
        roll.onTool = [this] { showGrid(); };
        drawButton.setTooltip ("What a click in the piano roll draws: notes, whole chords (together or one after another), or the scissors that cut a note in two");
        drawButton.onClick = [this] { roll.drawMenu (drawButton); };
        toolsButton.setTooltip ("Quantise, humanise, strum, legato, arpeggiate, chop, or move into the key: on the chosen notes, or all of them");
        toolsButton.onClick = [this] { roll.toolsMenu (toolsButton); };
        scaleButton.setTooltip ("The song's key: its notes are lit in the piano roll, and notes you add or move keep to it");
        scaleButton.onClick = [this] { roll.scaleMenu (scaleButton); };
        samplesButton.setTooltip ("Every sample on this computer (Ctrl+B)");
        samplesButton.onClick = [this] { shell.showBrowser (true); };
        catchButton.setTooltip ("Writes down what you just played, also when nothing was recording (Ctrl+Shift+R)");
        catchButton.onClick = [this]
        {
            if (const auto e = studio.catchPlayed(); e.isNotEmpty()) studio.toast (e);
        };
        modeButton.onClick = [this] { studio.setSongMode (! studio.isSongMode()); };
        groove = makeGroovePanel (s, sh);
        addChildComponent (*groove);
        velocity = makeVelocityPanel (s, [this] { return roll.chosenNotes(); });
        addChildComponent (*velocity);
        velocityTab.setTooltip ("How hard notes are played: a shaper for the instrument, and tools for its notes");
        velocityTab.onClick = [this] { showTab(); };
        rollTab.setTooltip ("The notes of the selected instrument");
        soundTab.setTooltip ("The controls of the selected instrument");
        grooveTab.setTooltip ("Swing and groove of this pattern");
        grooveTab.onClick = [this] { showTab(); };
        for (auto* b : { &rollTab, &soundTab, &velocityTab, &grooveTab })
        {
            b->setClickingTogglesState (true);
            b->setRadioGroupId (3);
        }
        rollTab.setToggleState (true, juce::dontSendNotification);
        rollTab.onClick = [this] { showTab(); };
        soundTab.onClick = [this] { showTab(); };
        newButton.setTooltip ("A new empty pattern");
        copyButton.setTooltip ("A copy of this pattern");
        swing.setTooltip ("Swing: delays the off-beat steps. More in the Groove tab below");
        modeButton.setTooltip ("What Play plays: this pattern, or the playlist and session");
        refresh();
    }
    juce::String help() const override { return "Each row is an instrument. Click steps to build a beat; open the piano roll below for melodies."; }
    void refresh() override
    {
        const auto& p = studio.doc.get();
        patterns.clear (juce::dontSendNotification);
        for (auto& x : p.patterns) patterns.addItem (x->name.isEmpty() ? juce::String ("Pattern") : x->name, (int) x->id);
        patterns.setSelectedId ((int) studio.pattern, juce::dontSendNotification);
        if (auto x = studio.selectedPattern())
        {
            swing.setValue (x->swing, juce::dontSendNotification);
            lengthText = juce::String ((double) x->length / (double) p.barLength(), 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " bar" +
                         (x->length == p.barLength() ? "" : "s");
        }
        modeButton.setButtonText (studio.isSongMode() ? "Play: song" : "Play: pattern");
        modeButton.setToggleState (! studio.isSongMode(), juce::dontSendNotification);
        grid.setSize (std::max (400, view.getWidth() - 20), grid.needed());
        grid.row = juce::jlimit (0, std::max (0, grid.rows() - 1), grid.row);
        roll.show();
        const auto* c = studio.selectedChannel();
        const std::pair now (c != nullptr ? c->inst.id : 0, c != nullptr ? c->inst.kind : DeviceKind::none);
        if (now != panelFor)
        {
            panelFor = now;
            panel = now.first != 0 ? makeDevicePanel (studio, shell, now.first) : nullptr;
            if (panel) addChildComponent (*panel);
        }
        showTab();
        grid.repaint();
        repaint();
    }
    void tick() override
    {
        grid.repaint();
        if (studio.engine.isPlaying()) roll.repaint();
        for (auto& c : studio.doc.get().channels)
            if (auto* rt = studio.engine.builder.channel (c.id)) rt->level = rt->level * 0.8f;
        if (panel && panel->isVisible()) panel->repaint();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 8);
        auto top = r.removeFromTop (40);
        fitRow (top,
                { { &patterns, 190 },
                  { &newButton, 62 },
                  { &copyButton, 62 },
                  { &menuButton, 40 },
                  { &shorter, 38 },
                  { nullptr, 74 },
                  { &longer, 38 },
                  { nullptr, 56 },
                  { &swing, 42 } },
                { { &modeButton, 120 }, { &addButton, 110 }, { &samplesButton, 84 }, { &catchButton, 74 } });
        lengthArea = shorter.getBounds().withLeft (shorter.getRight()).withRight (longer.getX());
        swingArea = longer.getBounds().withLeft (longer.getRight()).withRight (swing.getX() - 2);
        r.removeFromTop (4);
        auto lower = r.removeFromBottom (juce::jlimit (170, 420, r.getHeight() * 48 / 100));
        auto tabs = lower.removeFromTop (34);
        const int tab = std::min (110, tabs.getWidth() * 15 / 100);
        for (auto* b : { &rollTab, &soundTab, &velocityTab, &grooveTab }) b->setBounds (tabs.removeFromLeft (tab).reduced (2));
        // the piano roll's own buttons, narrower when there is little room
        const float room = juce::jlimit (0.3f, 1.0f, (float) (tabs.getWidth() - 40) / 560.0f);      // what is left after the four tabs
        const auto w = [room] (int x) { return (int) ((float) x * room); };
        quantise.setBounds (tabs.removeFromRight (w (96)).reduced (2));
        gridButton.setBounds (tabs.removeFromRight (w (120)).reduced (2));
        toolsButton.setBounds (tabs.removeFromRight (w (78)).reduced (2));
        drawButton.setBounds (tabs.removeFromRight (w (150)).reduced (2));
        scaleButton.setBounds (tabs.removeFromRight (w (116)).reduced (2));
        roll.setBounds (lower);
        groove->setBounds (lower);
        velocity->setBounds (lower);
        if (panel) panel->setBounds (lower);
        view.setBounds (r);
        grid.setSize (std::max (400, r.getWidth() - 10), grid.needed());
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (col::ink);
        g.setFont (uiFont (15, true));
        g.drawText (lengthText, lengthArea, juce::Justification::centred);
        g.drawText ("Swing", swingArea, juce::Justification::centredRight);
        g.setColour (col::card);
        g.fillRect (view.getBounds());
        if (auto* c = studio.selectedChannel())
        {
            g.setColour (col::ink);
            const int nameEnd = scaleButton.isVisible() ? scaleButton.getX() : gridButton.getX();
            g.drawText (c->name, rollTab.getBounds().withX (grooveTab.getRight() + 10).withWidth (std::max (40, nameEnd - grooveTab.getRight() - 20)),
                        juce::Justification::centredLeft);
        }
    }

private:
    void showTab()
    {
        const bool sound = soundTab.getToggleState(), feel = grooveTab.getToggleState(), hard = velocityTab.getToggleState(), notes = ! sound && ! feel && ! hard;
        velocity->setVisible (hard);
        roll.setVisible (notes);
        quantise.setVisible (notes);
        gridButton.setVisible (notes);
        drawButton.setVisible (notes);
        toolsButton.setVisible (notes);
        scaleButton.setVisible (notes);
        groove->setVisible (feel);
        showGrid();
        if (panel)
        {
            panel->setBounds (roll.getBounds());
            panel->setVisible (sound);
        }
    }
    void showGrid()
    {
        gridButton.setButtonText ("Grid " + roll.grid.name (studio.doc.get().barLength(), roll.ppt()));
        gridButton.setToggleState (roll.grid.snapping, juce::dontSendNotification);
        drawButton.setButtonText ("Draw: " + roll.toolName());
        drawButton.setToggleState (roll.tool != PianoRoll::Tool::notes, juce::dontSendNotification);
        const auto& p = studio.doc.get();
        scaleButton.setButtonText (p.key < 0 ? juce::String ("Key: none")
                                             : "Key: " + juce::MidiMessage::getMidiNoteName (p.key, true, false, 3) + (p.minor ? " min" : " maj") + (roll.showScale ? "" : " (off)"));
        scaleButton.setToggleState (roll.snapping(), juce::dontSendNotification);
        repaint();
    }
    void addPattern (bool copy)
    {
        const auto from = studio.selectedPattern();
        Id id = 0;
        studio.doc.edit (copy ? "Copy pattern" : "New pattern",
                         [&] (Project& p)
                         {
                             auto& x = p.addPattern ("Pattern " + juce::String ((int) p.patterns.size() + 1));
                             id = x.id;
                             if (copy && from)
                             {
                                 x.notes = from->notes;
                                 x.length = from->length;
                                 x.swing = from->swing;
                                 x.groove = from->groove;
                                 x.grooveTiming = from->grooveTiming;
                                 x.grooveVelocity = from->grooveVelocity;
                                 x.grooveRandom = from->grooveRandom;
                                 x.name = from->name + " copy";
                             }
                         });
        studio.selectPattern (id);
    }
    void scaleLength (bool up)
    {
        const Id id = studio.pattern;
        studio.doc.edit ("Pattern length",
                         [=] (Project& p)
                         {
                             auto* x = p.editPattern (id);
                             if (x == nullptr) return;
                             const Tick bar = p.barLength(), now = x->length;
                             x->length = up ? (now < bar ? now * 2 : now + (now >= bar * 4 ? bar * 4 : bar)) : (now <= bar ? now / 2 : now - (now > bar * 4 ? bar * 4 : bar));
                             x->length = juce::jlimit<Tick> (kPpq, bar * 64, x->length);
                         });
    }
    void patternMenu()
    {
        const Id id = studio.pattern;
        juce::PopupMenu m;
        m.addItem (1, "Rename...");
        m.addItem (2, "Double it, with its notes");
        m.addItem (3, "Put it in the playlist");
        juce::PopupMenu one, every;
        addShapes (one, studio, 100);
        addShapes (every, studio, 200);
        juce::PopupMenu with;
        for (auto& x : studio.doc.get().patterns)
            if (x->id != id && with.getNumItems() < 60) with.addItem (1000 + (int) (&x - &studio.doc.get().patterns.front()), x->name);
        m.addSubMenu ("Combine with another pattern", with, with.getNumItems() > 0);
        m.addItem (5, "Save as a MIDI file...");
        m.addSubMenu ("Build a song from this pattern", one);
        m.addSubMenu ("Build a song from all patterns", every);
        m.addItem (4, "Delete", studio.doc.get().patterns.size() > 1);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (menuButton).withDeletionCheck (*this),
                         [this, id] (int r)
                         {
                             if (r >= 100 && r < 200) buildFrom (studio, shell, id, r - 100);
                             if (r >= 1000 && r - 1000 < (int) studio.doc.get().patterns.size())
                             {
                                 const auto other = studio.doc.get().patterns[(size_t) (r - 1000)];
                                 const auto mine = studio.doc.get().pattern (id);
                                 if (other == nullptr || mine == nullptr) return;
                                 Id made = 0;
                                 studio.doc.edit ("Combine patterns",
                                                  [&] (Project& p)
                                                  {
                                                      const Tick len = std::max (mine->length, other->length);
                                                      made = combinePatterns (p, { { mine->id, 0, 0, len }, { other->id, 0, 0, len } }, mine->name + " + " + other->name);
                                                  });
                                 studio.selectPattern (made);
                                 studio.toast ("Both in one new pattern; the two you had stay as they were");
                             }
                             if (r == 5)
                                 if (const auto pat = studio.doc.get().pattern (id))
                                 {
                                     chooser = std::make_unique<juce::FileChooser> (
                                         "Save as MIDI", studio.projectFolder().getChildFile (juce::File::createLegalFileName (pat->name) + ".mid"), "*.mid");
                                     chooser->launchAsync (
                                         juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                                         [this, id] (const juce::FileChooser& c)
                                         {
                                             const auto pt = studio.doc.get().pattern (id);
                                             if (c.getResult() == juce::File() || pt == nullptr) return;
                                             const bool ok = writePatternMidi (studio.doc.get(), *pt, c.getResult().withFileExtension ("mid"));
                                             studio.toast (ok ? "Saved " + c.getResult().withFileExtension ("mid").getFileName() : juce::String ("It could not be saved"), ! ok);
                                         });
                                 }
                             if (r >= 200 && r < 300) buildFrom (studio, shell, 0, r - 200);
                             if (r == 1)
                                 shell.askText ("Pattern name", studio.selectedPattern() ? studio.selectedPattern()->name : juce::String(),
                                                [=, this] (juce::String s)
                                                {
                                                    studio.doc.edit ("Rename pattern",
                                                                     [=] (Project& p)
                                                                     {
                                                                         if (auto* x = p.editPattern (id)) x->name = s;
                                                                     });
                                                });
                             if (r == 2)
                                 studio.doc.edit ("Double pattern",
                                                  [=] (Project& p)
                                                  {
                                                      auto* x = p.editPattern (id);
                                                      if (x == nullptr) return;
                                                      for (auto& [ch, l] : x->notes)
                                                      {
                                                          const auto n = l.size();
                                                          for (size_t i = 0; i < n; ++i)
                                                              if (l[i].start < x->length)
                                                              {
                                                                  auto k = l[i];
                                                                  k.start += x->length;
                                                                  l.push_back (k);
                                                              }
                                                          sortNotes (l);
                                                      }
                                                      x->length *= 2;
                                                  });
                             if (r == 3)
                             {
                                 studio.doc.edit ("Place pattern",
                                                  [=] (Project& p)
                                                  {
                                                      for (auto& l : p.lanes)
                                                          if (l.clips.empty() || &l == &p.lanes.back())
                                                          {
                                                              Tick end = 0;
                                                              for (auto& c : l.clips) end = std::max (end, c.start + c.length);
                                                              l.clips.push_back (p.makePatternClip (id, end));
                                                              return;
                                                          }
                                                  });
                                 studio.toast ("Added to the playlist");
                             }
                             if (r == 4) studio.doc.edit ("Delete pattern", [=] (Project& p) { p.removePattern (id); });
                         });
    }
    juce::ComboBox patterns;
    juce::TextButton newButton { "New" }, copyButton { "Copy" }, menuButton { "..." }, shorter { "-" }, longer { "+" }, addButton { "+ Plug-in" }, quantise { "Quantise" },
        gridButton, rollTab { "Piano roll" }, soundTab { "Sound" }, velocityTab { "Velocity" }, grooveTab { "Groove" }, samplesButton { "Samples" }, catchButton { "Catch" },
        modeButton, drawButton, toolsButton { "Tools" }, scaleButton;
    Knob swing { "Swing", 0, 1, 0 };
    juce::Viewport view;
    RackGrid grid;
    PianoRoll roll;
    std::unique_ptr<juce::Component> panel, groove, velocity;
    std::pair<Id, DeviceKind> panelFor { 0, DeviceKind::none };
    juce::String lengthText;
    juce::Rectangle<int> lengthArea, swingArea;
    std::unique_ptr<juce::FileChooser> chooser;
};
}

std::unique_ptr<Page> makeRackPage (Studio& s, Shell& sh)
{
    return std::make_unique<RackPage> (s, sh);
}
}
