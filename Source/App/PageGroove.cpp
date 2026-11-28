// The groove section of the rack, and the clip section under the playlist and the session.
#include "App/Pages.h"
#include "Core/Groove.h"

namespace lb
{
namespace
{
// Every groove there is: none, the built-in ones, the song's own.
class GrooveBox final : public juce::ComboBox
{
public:
    explicit GrooveBox (Studio& s) : studio (s)
    {
        setTitle ("Groove");
        setTooltip ("The feel this pattern is played with: when each step really falls, and how hard");
        setTextWhenNothingSelected ("Its own");
        onChange = [this]
        {
            const int id = getSelectedId();
            if (id <= 0 || target == 0) return;
            Groove g;
            if (id >= 1000)
            {
                for (auto& x : studio.doc.get().grooves)
                    if ((int) x.id + 1000 == id) g = x;
            }
            else if (id >= 2)
                g = builtInGrooves()[(size_t) std::min ((int) builtInGrooves().size() - 1, id - 2)];
            g.id = 0;
            studio.doc.edit ("Groove",
                             [&] (Project& p)
                             {
                                 if (auto* x = p.editPattern (target)) x->groove = g;
                             });
        };
    }
    void show (Id pattern)
    {
        target = pattern;
        const auto p = studio.doc.get().pattern (pattern);
        clear (juce::dontSendNotification);
        addItem ("No groove", 1);
        addSectionHeading ("Built in");
        int chosen = p && p->groove.steps.empty() ? 1 : 0;
        int i = 2;
        for (auto& g : builtInGrooves())
        {
            addItem (g.name, i);
            if (p && p->groove == g) chosen = i;
            ++i;
        }
        if (! studio.doc.get().grooves.empty()) addSectionHeading ("In this song");
        for (auto& g : studio.doc.get().grooves)
        {
            addItem (g.name.isEmpty() ? juce::String ("Groove") : g.name, (int) g.id + 1000);
            if (p && p->groove.steps == g.steps && p->groove.perBeat == g.perBeat) chosen = (int) g.id + 1000;
        }
        setSelectedId (chosen, juce::dontSendNotification);
        if (chosen == 0) setText ("Changed by hand", juce::dontSendNotification);
        setEnabled (p != nullptr);
    }

private:
    Studio& studio;
    Id target = 0;
};

// The three amounts.
struct GrooveKnobs
{
    GrooveKnobs (Studio& s) : studio (s)
    {
        timing.setTooltip ("How far the groove moves notes in time");
        velocity.setTooltip ("How much the groove changes how hard notes are played");
        random.setTooltip ("Small changes by chance, the same each time round");
        hook (timing, "Groove timing", "gt", &Pattern::grooveTiming);
        hook (velocity, "Groove velocity", "gv", &Pattern::grooveVelocity);
        hook (random, "Groove chance", "gr", &Pattern::grooveRandom);
    }
    void show (Id pattern)
    {
        target = pattern;
        const auto p = studio.doc.get().pattern (pattern);
        const Pattern none;
        const auto& x = p ? *p : none;
        timing.setValue (x.grooveTiming, juce::dontSendNotification);
        velocity.setValue (x.grooveVelocity, juce::dontSendNotification);
        random.setValue (x.grooveRandom, juce::dontSendNotification);
        timing.setEnabled (p && ! x.groove.steps.empty());
        velocity.setEnabled (p && ! x.groove.steps.empty());
        random.setEnabled (p != nullptr);
    }
    Knob timing { "Timing", 0, 1.5, 1 }, velocity { "Velocity", 0, 1, 0.5 }, random { "Chance", 0, 1, 0 };

private:
    void hook (Knob& k, const char* name, const char* join, float Pattern::* field)
    {
        k.onValueChange = [this, &k, name, join, field]
        {
            const auto v = (float) k.getValue();
            if (const auto p = studio.doc.get().pattern (target); p && (*p).*field != v)
                studio.doc.edit (
                    name,
                    [&] (Project& pr)
                    {
                        if (auto* x = pr.editPattern (target)) x->*field = v;
                    },
                    join + juce::String (target));
        };
        k.onDragEnd = [this] { studio.doc.endJoin(); };
    }
    Studio& studio;
    Id target = 0;
};

void caption (juce::Graphics& g, const juce::Component& c, const juce::String& name, const juce::String& value = {})
{
    if (! c.isVisible()) return;
    g.setColour (col::ink);
    g.setFont (uiFont (13, true));
    const auto b = c.getBounds();
    g.drawText (name, b.withY (b.getY() - 17).withHeight (16).expanded (22, 0), juce::Justification::centred);
    g.setFont (uiFont (12));
    if (value.isNotEmpty()) g.drawText (value, b.withY (b.getBottom()).withHeight (15).expanded (22, 0), juce::Justification::centred);
}

juce::String percent (double v)
{
    return juce::String ((int) std::lround (v * 100)) + "%";
}

// ================================================================ the picture of a groove, whose steps can be dragged
class GrooveView final : public juce::Component
{
public:
    explicit GrooveView (Studio& s) : studio (s)
    {
        setTitle ("Groove steps");
        setInfo (*this, "Each bar is a step. Drag it sideways to play it earlier or later, up or down for how hard. Right-click puts it back");
    }
    Id target = 0;
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 6);
        const auto p = studio.doc.get().pattern (target);
        if (! p) return;
        const auto& gr = p->groove;
        if (gr.steps.empty())
        {
            g.setColour (col::inkSoft);
            g.setFont (uiFont (15));
            g.drawFittedText ("No groove: every note is played where it is written. Choose one above, or drag here to make your own.", getLocalBounds().reduced (20),
                              juce::Justification::centred, 3);
        }
        const int n = count();
        const float w = (float) getWidth() / (float) n;
        for (int i = 0; i < n; ++i)
        {
            const float x = ((float) i + 0.5f) * w;
            const bool beat = i % perBeat() == 0;
            g.setColour (col::white.withAlpha (beat ? 0.35f : 0.12f));
            g.fillRect (x - 0.5f, 4.0f, 1.0f, (float) getHeight() - 8);
            if (gr.steps.empty()) continue;
            const auto& s = gr.steps[(size_t) i];
            const float at = x + s.shift * w * p->grooveTiming, weight = 1 + (s.velocity - 1) * p->grooveVelocity;
            const float tall = juce::jlimit (0.06f, 1.0f, weight / 1.6f) * ((float) getHeight() - 26);
            const auto bar = juce::Rectangle<float> (juce::jlimit (3.0f, 12.0f, w * 0.4f), tall).withCentre ({ at, 0 }).withBottomY ((float) getHeight() - 8);
            g.setColour (std::abs (s.shift) < 0.005f ? col::greenLight : s.shift > 0 ? col::warn : col::themed (0xff00b8ff));
            g.fillRect (bar);
            if (std::abs (at - x) > 1) g.fillRect (std::min (at, x), bar.getBottom() + 2, std::abs (at - x), 2.0f);
            if (w > 30 && std::abs (s.shift) >= 0.005f)
            {
                g.setFont (uiFont (11));
                g.drawText ((s.shift > 0 ? "+" : "") + percent (s.shift * p->grooveTiming), juce::Rectangle<float> (44, 13).withCentre ({ x, 11 }), juce::Justification::centred);
            }
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto p = studio.doc.get().pattern (target);
        grabbed = -1;
        if (! p) return;
        before = p->groove;
        if (before.steps.empty())
        {
            before = {};
            before.name = "By hand";
            before.steps.resize (16);
        }
        grabbed = juce::jlimit (0, count() - 1, e.x * count() / std::max (1, getWidth()));
        if (e.mods.isRightButtonDown())
        {
            auto g = before;
            g.steps[(size_t) grabbed] = {};
            put (g, {});
            grabbed = -1;
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (grabbed < 0) return;
        auto g = before;
        auto& s = g.steps[(size_t) grabbed];
        const float w = (float) getWidth() / (float) std::max<size_t> (1, g.steps.size());
        s.shift = juce::jlimit (-0.5f, 0.5f, s.shift + (float) e.getDistanceFromDragStartX() / w);
        if (std::abs (s.shift) < 0.02f) s.shift = 0;
        s.velocity = juce::jlimit (0.1f, 2.0f, s.velocity - (float) e.getDistanceFromDragStartY() / 100);
        put (g, "step" + juce::String (target));
    }
    void mouseUp (const juce::MouseEvent&) override { studio.doc.endJoin(); }

private:
    int perBeat() const
    {
        const auto p = studio.doc.get().pattern (target);
        return p && ! p->groove.steps.empty() ? p->groove.perBeat : 4;
    }
    int count() const
    {
        const auto p = studio.doc.get().pattern (target);
        return p && ! p->groove.steps.empty() ? (int) p->groove.steps.size() : 16;
    }
    void put (const Groove& g, const juce::String& join)
    {
        studio.doc.edit (
            "Groove step",
            [&] (Project& p)
            {
                if (auto* x = p.editPattern (target)) x->groove = g;
            },
            join);
    }
    Studio& studio;
    Groove before;
    int grabbed = -1;
};

// ================================================================ groove section
class GroovePanel final : public juce::Component, private Studio::Watcher
{
public:
    GroovePanel (Studio& s, Shell& sh) : studio (s), shell (sh), box (s), knobs (s), view (s)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &box, &view, &swing, &knobs.timing, &knobs.velocity, &knobs.random, &keep, &write, &all, &remove })
            addAndMakeVisible (c);
        swing.setTooltip ("Swing: delays every second sixteenth, up to a triplet. Works together with the groove");
        swing.onValueChange = [this]
        {
            const auto v = (float) swing.getValue();
            if (const auto p = studio.selectedPattern(); p && p->swing != v)
                studio.doc.edit (
                    "Swing",
                    [&] (Project& pr)
                    {
                        if (auto* x = pr.editPattern (studio.pattern)) x->swing = v;
                    },
                    "swing");
        };
        swing.onDragEnd = [this] { studio.doc.endJoin(); };
        keep.setTooltip ("Takes the feel of this pattern's notes, and keeps it with the song for other patterns");
        keep.onClick = [this]
        {
            if (const auto p = studio.selectedPattern())
            {
                auto g = grooveOf (*p);
                // what was shaped by hand is kept as it is
                if (! p->groove.steps.empty() && p->grooveRandom == 0 && p->swing == 0) g = p->groove;
                shell.askText ("Name of the groove", p->name,
                               [this, g] (juce::String name) mutable
                               {
                                   g.name = name;
                                   studio.keepGroove (g);
                               });
            }
        };
        write.setTooltip ("Moves the notes themselves to where the groove plays them, so they can be edited there. The groove comes off");
        write.onClick = [this]
        {
            studio.doc.edit ("Write groove into notes",
                             [this] (Project& p)
                             {
                                 if (auto* x = p.editPattern (studio.pattern)) commitGroove (*x);
                             });
            studio.toast ("The notes are now where they were played");
        };
        all.setTooltip ("Gives every pattern in the song this groove, swing and amounts");
        all.onClick = [this]
        {
            const auto from = studio.selectedPattern();
            if (! from) return;
            studio.doc.edit ("Groove on every pattern",
                             [&] (Project& p)
                             {
                                 std::vector<Id> ids;
                                 for (auto& x : p.patterns) ids.push_back (x->id);
                                 for (Id id : ids)
                                     if (auto* x = p.editPattern (id))
                                     {
                                         x->groove = from->groove;
                                         x->swing = from->swing;
                                         x->grooveTiming = from->grooveTiming;
                                         x->grooveVelocity = from->grooveVelocity;
                                         x->grooveRandom = from->grooveRandom;
                                     }
                             });
            studio.toast ("Every pattern has it now");
        };
        remove.setTooltip ("Removes this groove from the song's own. Patterns that use it keep their copy");
        remove.onClick = [this]
        {
            const int id = box.getSelectedId() - 1000;
            studio.doc.edit ("Delete groove", [id] (Project& p) { std::erase_if (p.grooves, [id] (auto& g) { return (int) g.id == id; }); });
        };
        studio.addListener (this);
        studioChanged();
    }
    ~GroovePanel() override { studio.removeListener (this); }
    void studioChanged() override
    {
        const auto p = studio.selectedPattern();
        box.show (studio.pattern);
        knobs.show (studio.pattern);
        view.target = studio.pattern;
        swing.setValue (p ? p->swing : 0, juce::dontSendNotification);
        remove.setEnabled (box.getSelectedId() > 1000);
        write.setEnabled (p && (! p->groove.steps.empty() || p->swing > 0 || p->grooveRandom > 0));
        repaint();
        view.repaint();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        auto top = r.removeFromTop (34);
        fitRow (top, { { &box, 240 } }, { { &remove, 80 }, { &all, 150 }, { &write, 150 }, { &keep, 110 } });
        r.removeFromTop (6);
        auto side = r.removeFromRight (std::min (270, r.getWidth() / 3));
        side.removeFromTop (18);
        auto row = side.removeFromTop (46);
        const int w = row.getWidth() / 4;
        for (auto* k : { &swing, &knobs.timing, &knobs.velocity, &knobs.random }) k->setBounds (row.removeFromLeft (w).withSizeKeepingCentre (44, 44));
        r.removeFromRight (8);
        view.setBounds (r);
    }
    void paint (juce::Graphics& g) override
    {
        caption (g, swing, "Swing", percent (swing.getValue()));
        caption (g, knobs.timing, "Timing", percent (knobs.timing.getValue()));
        caption (g, knobs.velocity, "Velocity", percent (knobs.velocity.getValue()));
        caption (g, knobs.random, "Chance", percent (knobs.random.getValue()));
        const auto words = getLocalBounds().reduced (8, 6).withLeft (view.getRight() + 8).withTop (swing.getBottom() + 22);
        if (words.getHeight() < 40) return;
        g.setColour (col::inkSoft);
        g.setFont (uiFont (14));
        g.drawFittedText ("Orange steps are late, blue ones early. Nothing is changed in the notes until you write it into them.", words, juce::Justification::topLeft, 4);
    }

private:
    Studio& studio;
    Shell& shell;
    GrooveBox box;
    GrooveKnobs knobs;
    GrooveView view;
    Knob swing { "Swing", 0, 1, 0 };
    juce::TextButton keep { "Keep it" }, write { "Write into notes" }, all { "Every pattern" }, remove { "Delete" };
};

// ================================================================ clip section
class ClipPanel final : public juce::Component
{
public:
    ClipPanel (Studio& s, Shell& sh) : studio (s), shell (sh), box (s), knobs (s)
    {
        setTitle ("Clip");
        for (auto* c : everything()) addChildComponent (c);
        setInfo (*this, "The clip section: everything about the clip you selected.");
        close.setTooltip ("Hide the clip section");
        close.onClick = [this]
        {
            if (onClose) onClose();
        };
        mute.setTooltip ("Keeps the clip where it is, silent");
        mute.onClick = [this] { edit ("Mute clip", [] (Clip& x) { x.mute = ! x.mute; }); };
        rename.setTooltip ("Give the clip another name");
        rename.onClick = [this]
        {
            if (const auto* c = clip())
                shell.askText ("Clip name", clipLabel (studio, *c),
                               [this, id = shown] (juce::String name)
                               {
                                   studio.doc.edit ("Rename clip",
                                                    [&] (Project& p)
                                                    {
                                                        auto* x = p.clip (id);
                                                        if (x == nullptr) return;
                                                        x->name = name;
                                                        if (x->type == ClipType::pattern)
                                                            if (auto* pat = p.editPattern (x->pattern)) pat->name = name;
                                                    });
                               });
        };
        notes.setTooltip ("Audio to MIDI: listens to the clip and writes its notes as a new pattern beside it. The recording stays as it is");
        notes.onClick = [this] { notesMenu(); };
        groove.setTooltip ("Takes the feel of this clip, and keeps it in the song's grooves");
        groove.onClick = [this] { studio.keepGroove (studio.grooveFromClip (shown)); };
        open.setTooltip ("The piano roll of this pattern");
        open.onClick = [this]
        {
            if (const auto* c = clip()) studio.selectPattern (c->pattern);
            shell.showPage ("Rack");
        };
        unique.setTooltip ("Gives this clip a pattern of its own, so that changing it leaves the other clips alone");
        unique.onClick = [this]
        {
            Id made = 0;
            studio.doc.edit ("Make unique",
                             [&] (Project& p)
                             {
                                 auto* c = p.clip (shown);
                                 const auto from = c != nullptr ? p.pattern (c->pattern) : nullptr;
                                 if (! from) return;
                                 auto& x = p.addPattern (from->name + " copy");
                                 const Id id = x.id;
                                 const auto colour = x.colour;
                                 x = *from;
                                 x.id = made = id;
                                 x.colour = colour;
                                 x.name = from->name + " copy";
                                 p.clip (shown)->pattern = id;
                             });
            if (made != 0) studio.selectPattern (made);
        };
        shorter.setTooltip ("Half as long");
        longer.setTooltip ("Twice as long");
        shorter.onClick = [this] { scale (false); };
        longer.onClick = [this] { scale (true); };
        earlier.setTooltip ("Starts a sixteenth earlier in what it plays");
        later.setTooltip ("Starts a sixteenth later in what it plays");
        earlier.onClick = [this] { edit ("Clip offset", [] (Clip& x) { x.offset = std::max<Tick> (0, x.offset - kStep); }); };
        later.onClick = [this] { edit ("Clip offset", [] (Clip& x) { x.offset += kStep; }); };

        // ---- audio
        fadeIn.setTooltip ("Fade in, in beats. Where the clip starts inside the one before it, this is a crossfade");
        fadeOut.setTooltip ("Fade out, in beats");
        inCurve.setTooltip ("Shape of the fade in: early or late");
        outCurve.setTooltip ("Shape of the fade out");
        gain.setTooltip ("Louder or quieter, for this clip alone");
        pitch.setTooltip ("Higher or lower, in semitones");
        warp.setTooltip ("Follow the song's tempo");
        tonal.setTooltip ("Stretches in longer pieces, for pads and sustained sounds");
        reverse.setTooltip ("Plays backwards");
        bpm.setTooltip ("The tempo of the recording itself");
        half.setTooltip ("Half the tempo");
        dbl.setTooltip ("Twice the tempo");
        detect.setTooltip ("Works out the tempo of the recording");
        loop.setTooltip ("Repeats it for as long as the clip is");
        bpm.setTitle ("Clip tempo");
        fadeIn.setSkewFactor (0.4);
        fadeOut.setSkewFactor (0.4);
        fadeIn.onValueChange = [this]
        {
            edit (
                "Fade in",
                [this] (Clip& x)
                {
                    x.fadeIn = std::min (x.length, (Tick) (fadeIn.getValue() * kPpq));
                    x.fadeOut = std::min (x.fadeOut, x.length - x.fadeIn);
                },
                "fi");
        };
        fadeOut.onValueChange = [this]
        {
            edit (
                "Fade out",
                [this] (Clip& x)
                {
                    x.fadeOut = std::min (x.length, (Tick) (fadeOut.getValue() * kPpq));
                    x.fadeIn = std::min (x.fadeIn, x.length - x.fadeOut);
                },
                "fo");
        };
        inCurve.onValueChange = [this] { edit ("Fade shape", [this] (Clip& x) { x.fadeInBend = (float) inCurve.getValue(); }, "fc"); };
        outCurve.onValueChange = [this] { edit ("Fade shape", [this] (Clip& x) { x.fadeOutBend = (float) outCurve.getValue(); }, "fd"); };
        bpm.setInputRestrictions (8, "0123456789.");
        bpm.onReturnKey = [this] { typed(); };
        bpm.onFocusLost = bpm.onReturnKey;
        warp.onClick = [this] { edit ("Warp", [this] (Clip& x) { x.audio.warp = warp.getToggleState(); }); };
        tonal.setTooltip ("How it is stretched: Beats for drums and loops, Tonal for pads and held notes, Complex for whole songs and anything with both");
        tonal.onClick = [this]
        {
            const auto* c = clip();
            if (c == nullptr) return;
            juce::PopupMenu m;
            m.addItem (1, "Beats: drums and loops, hits stay sharp", true, ! c->audio.tonal && ! c->audio.complex);
            m.addItem (2, "Tonal: pads and held notes", true, c->audio.tonal && ! c->audio.complex);
            m.addItem (3, "Complex: whole songs, and anything with both", true, c->audio.complex);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (tonal).withDeletionCheck (*this),
                             [this] (int r)
                             {
                                 if (r > 0) setWarpMode (r - 1);
                             });
        };
        envButton.setTooltip ("This clip's own automation: a control that moves while the clip plays, and goes round again with it");
        envButton.onClick = [this] { envelopeMenu(); };
        reverse.onClick = [this] { edit ("Reverse", [this] (Clip& x) { x.audio.reverse = reverse.getToggleState(); }); };
        gain.onValueChange = [this] { edit ("Clip gain", [this] (Clip& x) { x.audio.gain = (float) juce::Decibels::decibelsToGain (gain.getValue(), -40.0); }, "cg"); };
        pitch.onValueChange = [this] { edit ("Clip pitch", [this] (Clip& x) { x.audio.semitones = (float) std::round (pitch.getValue()); }, "cp"); };
        for (auto* k : { &gain, &pitch, &fadeIn, &fadeOut, &inCurve, &outCurve }) k->onDragEnd = [this] { studio.doc.endJoin(); };
        half.onClick = [this] { setBpm (currentBpm() / 2); };
        dbl.onClick = [this] { setBpm (currentBpm() * 2); };
        detect.onClick = [this]
        {
            if (const auto* c = clip())
                if (const auto a = studio.engine.assets.facts (c->audio.file); a.seconds > 0)
                {
                    if (a.bpm > 0)
                        setBpm (a.bpm);
                    else
                        studio.toast ("No steady beat was found", true);
                }
        };
        loop.onClick = [this]
        {
            edit ("Loop clip",
                  [] (Clip& x)
                  {
                      if (x.loopLength > 0)
                          x.loopLength = 0;
                      else if (x.audio.markers.size() >= 2)
                          x.loopLength = std::max<Tick> (kStep, (Tick) std::llround ((x.audio.markers.back().beat - x.audio.markers.front().beat) * kPpq));
                  });
        };
        show();
    }
    std::function<void()> onClose;

    // Called often; does little when nothing changed.
    void follow()
    {
        if (shown != studio.clip) show();
        const bool busy = studio.isListening();
        if (busy || wasBusy)
        {
            notes.setButtonText (busy ? "Listening " + percent (studio.listeningProgress()) : "To notes");
            wasBusy = busy;
        }
    }
    void show()
    {
        shown = studio.clip;
        const auto* c = clip();
        kind = c == nullptr ? -1 : (int) c->type;
        const bool audio = kind == (int) ClipType::audio, pat = kind == (int) ClipType::pattern;
        for (auto* k : everything()) k->setVisible (k == &close);
        if (c != nullptr)
            for (auto* k : std::initializer_list<juce::Component*> { &mute, &rename, &shorter, &longer }) k->setVisible (true);
        if (audio || pat)
            for (auto* k : std::initializer_list<juce::Component*> { &groove, &earlier, &later, &envButton }) k->setVisible (true);
        if (c == nullptr || envIndex >= (int) c->envelopes.size()) envIndex = -1;
        envButton.setButtonText (envIndex >= 0 ? "Envelope: " + studio.targetName (c->envelopes[(size_t) envIndex].target)
                                 : c != nullptr && ! c->envelopes.empty() ? "Envelopes (" + juce::String ((int) c->envelopes.size()) + ")"
                                                                          : juce::String ("Envelope"));
        envButton.setToggleState (envIndex >= 0, juce::dontSendNotification);
        if (audio)
        {
            for (auto* k : std::initializer_list<juce::Component*> { &notes, &warp, &tonal, &reverse, &loop, &bpm, &half, &dbl, &detect, &gain, &pitch, &fadeIn, &fadeOut, &inCurve,
                                                                     &outCurve })
                k->setVisible (true);
            warp.setToggleState (c->audio.warp, juce::dontSendNotification);
            tonal.setButtonText (c->audio.complex ? "Complex" : c->audio.tonal ? "Tonal" : "Beats");
            reverse.setToggleState (c->audio.reverse, juce::dontSendNotification);
            gain.setValue (juce::Decibels::gainToDecibels (c->audio.gain, -40.0f), juce::dontSendNotification);
            pitch.setValue (c->audio.semitones, juce::dontSendNotification);
            fadeIn.setValue ((double) c->fadeIn / kPpq, juce::dontSendNotification);
            fadeOut.setValue ((double) c->fadeOut / kPpq, juce::dontSendNotification);
            inCurve.setValue (c->fadeInBend, juce::dontSendNotification);
            outCurve.setValue (c->fadeOutBend, juce::dontSendNotification);
            if (! bpm.hasKeyboardFocus (true)) bpm.setText (juce::String (currentBpm(), 2), juce::dontSendNotification);
            loop.setButtonText (c->loopLength > 0 ? "Looping" : "Loop");
            loop.setToggleState (c->loopLength > 0, juce::dontSendNotification);
        }
        if (pat)
        {
            for (auto* k : std::initializer_list<juce::Component*> { &open, &unique, &box, &knobs.timing, &knobs.velocity, &knobs.random }) k->setVisible (true);
            box.show (c->pattern);
            knobs.show (c->pattern);
        }
        if (c != nullptr) mute.setToggleState (c->mute, juce::dontSendNotification);
        resized();
        repaint();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 6);
        auto top = r.removeFromTop (32);
        close.setBounds (top.removeFromRight (34).reduced (2));
        const auto put = [&top] (juce::Component& c, int w)
        {
            if (c.isVisible()) c.setBounds (top.removeFromRight (w).reduced (2));
        };
        const int tight = getWidth() < 900 ? 1 : 0;
        put (notes, 116);
        put (envButton, tight ? 110 : 150);
        put (groove, tight ? 104 : 124);
        put (open, 100);
        put (unique, 112);
        put (rename, 80);
        put (mute, 60);
        put (longer, 36);
        put (shorter, 36);
        put (later, 32);
        put (earlier, 32);
        title = top;
        r.removeFromTop (4);
        auto side = r.removeFromRight (kind == (int) ClipType::audio     ? std::min (430, r.getWidth() * 58 / 100)
                                       : kind == (int) ClipType::pattern ? std::min (330, r.getWidth() / 2)
                                                                         : 0);
        if (side.getWidth() > 0) r.removeFromRight (10);
        wave = r;
        if (kind == (int) ClipType::audio)
        {
            auto row = side.removeFromTop (30);
            const int w = row.getWidth();
            warp.setBounds (row.removeFromLeft (w * 22 / 100));
            tonal.setBounds (row.removeFromLeft (w * 31 / 100).reduced (2));
            reverse.setBounds (row.removeFromLeft (w * 25 / 100));
            loop.setBounds (row.reduced (2));
            row = side.removeFromTop (34);
            tempoLabel = row.removeFromLeft (w * 20 / 100);
            bpm.setBounds (row.removeFromLeft (w * 19 / 100).reduced (2));
            half.setBounds (row.removeFromLeft (w * 13 / 100).reduced (2));
            dbl.setBounds (row.removeFromLeft (w * 13 / 100).reduced (2));
            detect.setBounds (row.reduced (2));
            side.removeFromTop (20);
            row = side.removeFromTop (44);
            for (auto* k : { &gain, &pitch, &fadeIn, &inCurve, &fadeOut, &outCurve }) k->setBounds (row.removeFromLeft (w / 6).withSizeKeepingCentre (42, 42));
        }
        if (kind == (int) ClipType::pattern)
        {
            box.setBounds (side.removeFromTop (34).reduced (2));
            side.removeFromTop (24);
            auto row = side.removeFromTop (44);
            const int w = row.getWidth() / 3;
            for (auto* k : { &knobs.timing, &knobs.velocity, &knobs.random }) k->setBounds (row.removeFromLeft (w).withSizeKeepingCentre (42, 42));
        }
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (col::card);
        g.fillRect (getLocalBounds());
        g.setColour (col::green.withAlpha (0.8f));
        g.fillRect (0, 0, getWidth(), 2);
        const auto* c = clip();
        g.setColour (col::ink);
        g.setFont (uiFont (16, true));
        if (c == nullptr)
        {
            g.drawFittedText ("Select a clip to see all about it here.", getLocalBounds().reduced (12), juce::Justification::centred, 2);
            return;
        }
        const double bar = (double) studio.doc.get().barLength();
        const auto number = [] (double v) { return juce::String (v, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); };
        juce::String words = number ((double) c->length / bar) + " bars";
        if (c->offset > 0) words << ", from " << number ((double) c->offset / kPpq) << " beats in";
        auto t = title;
        g.drawFittedText (clipLabel (studio, *c), t.removeFromTop (t.getHeight() / 2 + 2), juce::Justification::centredLeft, 1, 0.8f);
        g.setFont (uiFont (12));
        g.setColour (col::inkSoft);
        g.drawFittedText (words, t, juce::Justification::centredLeft, 1, 0.8f);
        drawInset (g, wave.toFloat(), 6);
        Clip whole = *c;
        whole.name = {};
        if (c->type == ClipType::audio)
        {
            whole.offset = 0;
            whole.loopLength = 0;
            whole.fadeIn = whole.fadeOut = 0;
            whole.length = std::max (c->length, (Tick) (c->audio.markers.empty() ? 0 : c->audio.markers.back().beat * kPpq));
        }
        else if (c->type == ClipType::automation)
        {
            whole.offset = 0;
            for (auto& p : c->points) whole.length = std::max (whole.length, p.at);
        }
        ppt = (double) wave.getWidth() / (double) std::max<Tick> (1, whole.length);
        auto inside = wave.reduced (1, 2);
        drawClip (g, studio, whole, inside.toFloat(), col::themed (0xff3a86ff), false, ppt);
        // beats
        double every = kPpq;
        while (every * ppt < 26) every *= 2;
        g.setColour (col::white.withAlpha (0.14f));
        for (double b = 0; b * ppt < wave.getWidth(); b += every) g.fillRect ((float) wave.getX() + (float) (b * ppt), (float) wave.getY(), 1.0f, (float) wave.getHeight());
        if (c->type == ClipType::audio)
        {
            // what the clip does not play is dimmed
            const auto x = [&] (double tick) { return (float) wave.getX() + (float) juce::jlimit (0.0, (double) wave.getWidth(), tick * ppt); };
            const float a = x ((double) c->offset), b = x ((double) (c->offset + (c->loopLength > 0 ? std::min (c->loopLength, c->length) : c->length)));
            g.setColour (col::black.withAlpha (0.55f));
            g.fillRect ((float) wave.getX(), (float) wave.getY(), a - (float) wave.getX(), (float) wave.getHeight());
            g.fillRect (b, (float) wave.getY(), (float) wave.getRight() - b, (float) wave.getHeight());
            if (c->audio.warp)
                for (auto& m : c->audio.markers)
                {
                    const float mx = (float) wave.getX() + (float) (m.beat * kPpq * ppt);
                    g.setColour (col::warn);
                    g.fillRect (mx - 1, (float) wave.getY(), 2.0f, (float) wave.getHeight());
                    g.fillEllipse (mx - 5, (float) wave.getY() - 4, 10, 10);
                }
            if (c->audio.warp && wave.getHeight() > 60)
            {
                g.setColour (col::white.withAlpha (0.75f));
                g.setFont (uiFont (12));
                g.drawFittedText ("Double-click pins a warp marker, drag moves it, right-click removes it", wave.reduced (8, 2).removeFromBottom (16),
                                  juce::Justification::centredLeft, 1, 0.7f);
            }
            g.setColour (col::ink);
            g.setFont (uiFont (14, true));
            g.drawFittedText ("Clip tempo", tempoLabel, juce::Justification::centredLeft, 1, 0.8f);
            caption (g, gain, "Gain", juce::String (gain.getValue(), 1) + " dB");
            caption (g, pitch, "Pitch", juce::String ((int) std::round (pitch.getValue())) + " st");
            caption (g, fadeIn, "Fade in", juce::String (fadeIn.getValue(), 2));
            caption (g, inCurve, "Shape", juce::String (inCurve.getValue(), 2));
            caption (g, fadeOut, "Fade out", juce::String (fadeOut.getValue(), 2));
            caption (g, outCurve, "Shape", juce::String (outCurve.getValue(), 2));
        }
        if (c->type == ClipType::pattern)
        {
            caption (g, knobs.timing, "Timing", percent (knobs.timing.getValue()));
            caption (g, knobs.velocity, "Velocity", percent (knobs.velocity.getValue()));
            caption (g, knobs.random, "Chance", percent (knobs.random.getValue()));
        }
        if (envIndex >= 0 && envIndex < (int) c->envelopes.size())
        {
            // the envelope over the picture: one time round, left to right, nothing at the bottom and all at the top
            const auto& pts = c->envelopes[(size_t) envIndex].points;
            g.setColour (col::black.withAlpha (0.45f));
            g.fillRect (wave);
            juce::Path line;
            for (int x = 0; x <= wave.getWidth(); x += 2)
            {
                const float y = envY (evaluate (pts, envTickAt (wave.getX() + x)));
                if (x == 0)
                    line.startNewSubPath ((float) wave.getX(), y);
                else
                    line.lineTo ((float) (wave.getX() + x), y);
            }
            g.setColour (col::greenLight);
            g.strokePath (line, juce::PathStrokeType (2));
            for (size_t i = 0; i < pts.size(); ++i)
            {
                const float x = envX (pts[i].at), y = envY (pts[i].value);
                g.setColour ((int) i == envGrabbed ? col::white : col::greenLight);
                g.fillEllipse (x - 4, y - 4, 8, 8);
            }
            g.setColour (col::white.withAlpha (0.8f));
            g.setFont (uiFont (12));
            g.drawFittedText (studio.targetName (c->envelopes[(size_t) envIndex].target) + ": click adds a point, drag moves one, right-click removes",
                              wave.reduced (8, 2).removeFromTop (16), juce::Justification::centredLeft, 1, 0.7f);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        grabbed = -1;
        envGrabbed = -1;
        const auto* c = clip();
        if (c != nullptr && envIndex >= 0 && envIndex < (int) c->envelopes.size() && wave.contains (e.getPosition()))
        {
            const auto& pts = c->envelopes[(size_t) envIndex].points;
            for (size_t i = 0; i < pts.size(); ++i)
                if (std::abs (envX (pts[i].at) - (float) e.x) < 7 && std::abs (envY (pts[i].value) - (float) e.y) < 7) envGrabbed = (int) i;
            if (envGrabbed >= 0 && e.mods.isRightButtonDown())
            {
                edit ("Envelope point", [k = envGrabbed, i = envIndex] (Clip& x) { x.envelopes[(size_t) i].points.erase (x.envelopes[(size_t) i].points.begin() + k); });
                envGrabbed = -1;
                return;
            }
            if (envGrabbed < 0 && ! e.mods.isRightButtonDown())
            {
                // a new point where it was clicked
                const Point pt { envTickAt (e.x), envValueAt (e.y), 0 };
                int made = 0;
                edit (
                    "Envelope point",
                    [&] (Clip& x)
                    {
                        auto& v = x.envelopes[(size_t) envIndex].points;
                        auto it = std::upper_bound (v.begin(), v.end(), pt.at, [] (Tick t, const Point& q) { return t < q.at; });
                        made = (int) (v.insert (it, pt) - v.begin());
                    },
                    "envelope");
                envGrabbed = made;
            }
            return;
        }
        if (c == nullptr || c->type != ClipType::audio || ! c->audio.warp || ! wave.expanded (0, 6).contains (e.getPosition())) return;
        for (size_t i = 0; i < c->audio.markers.size(); ++i)
            if (std::abs (e.x - wave.getX() - c->audio.markers[i].beat * kPpq * ppt) < 7) grabbed = (int) i;
        if (grabbed >= 0 && e.mods.isRightButtonDown() && c->audio.markers.size() > 2)
        {
            edit ("Remove marker", [k = grabbed] (Clip& x) { x.audio.markers.erase (x.audio.markers.begin() + k); });
            grabbed = -1;
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (envGrabbed >= 0)
        {
            const Tick at = envTickAt (e.x);
            const float v = envValueAt (e.y);
            edit (
                "Envelope point",
                [&] (Clip& x)
                {
                    if (envIndex < 0 || envIndex >= (int) x.envelopes.size()) return;
                    auto& pts = x.envelopes[(size_t) envIndex].points;
                    if (envGrabbed >= (int) pts.size()) return;
                    // between its neighbours
                    const Tick lo = envGrabbed > 0 ? pts[(size_t) envGrabbed - 1].at : 0, hi = envGrabbed + 1 < (int) pts.size() ? pts[(size_t) envGrabbed + 1].at : envSpan();
                    pts[(size_t) envGrabbed].at = juce::jlimit (lo, std::max (lo, hi), at);
                    pts[(size_t) envGrabbed].value = v;
                },
                "envelope");
            return;
        }
        if (grabbed < 0) return;
        double beat = (e.x - wave.getX()) / ppt / kPpq;
        if (! e.mods.isAltDown()) beat = std::round (beat * 4) / 4;
        edit (
            "Move marker",
            [&] (Clip& x)
            {
                auto& m = x.audio.markers;
                if (grabbed >= (int) m.size()) return;
                const double lo = grabbed > 0 ? m[(size_t) grabbed - 1].beat + 0.05 : -1000, hi = grabbed + 1 < (int) m.size() ? m[(size_t) grabbed + 1].beat - 0.05 : 1e5;
                if (lo < hi) m[(size_t) grabbed].beat = juce::jlimit (lo, hi, beat);
            },
            "marker");
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        envGrabbed = -1;
        studio.doc.endJoin();
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const auto* c = clip();
        if (envIndex >= 0) return;      // the envelope is being drawn, not the markers
        if (c == nullptr || c->type != ClipType::audio || ! wave.contains (e.getPosition())) return;
        const double beat = (e.x - wave.getX()) / ppt / kPpq;
        edit ("Add marker",
              [&] (Clip& x)
              {
                  auto& m = x.audio.markers;
                  if (m.size() < 2) return;
                  AudioPlan plan;
                  plan.warp = true;
                  plan.asset = std::make_shared<AudioAsset>();
                  for (auto& w : m) plan.markers.push_back ({ w.beat, w.seconds });
                  m.push_back ({ beat, plan.frameAt (beat, 120) });
                  x.audio.warp = true;
              });
    }

    // ---- the clip's envelopes
    int envIndex = -1;      // the one drawn over the picture, or none
    // what can be moved: the clip's instruments (or its lane's track) and their effects, their faders, a rack's macros
    std::vector<Target> envelopeTargets() const
    {
        std::vector<Target> out;
        const auto* c = clip();
        if (c == nullptr) return out;
        const auto& p = studio.doc.get();
        const auto addDevice = [&] (const DeviceModel& d)
        {
            if (d.kind == DeviceKind::plugin || d.kind == DeviceKind::none) return;
            const auto& info = kindInfo (d.kind).params;
            for (int i = 0; i < (int) info.size() && i < 48; ++i) out.push_back ({ Target::Kind::device, d.id, i });
        };
        const auto addTrack = [&] (Id t)
        {
            if (std::any_of (out.begin(), out.end(), [t] (auto& x) { return x.kind == Target::Kind::trackGain && x.id == t; })) return;
            out.push_back ({ Target::Kind::trackGain, t, 0 });
            out.push_back ({ Target::Kind::trackPan, t, 0 });
            if (const auto* tr = p.track (t))
                for (auto& d : tr->fx) addDevice (d);
        };
        if (c->type == ClipType::pattern)
            if (auto pat = p.pattern (c->pattern))
                for (auto& [ch, notes_] : pat->notes)
                    if (const auto* chan = p.channel (ch); chan != nullptr && ! notes_.empty())
                    {
                        out.push_back ({ Target::Kind::channelGain, ch, 0 });
                        out.push_back ({ Target::Kind::channelPan, ch, 0 });
                        addDevice (chan->inst);
                        addTrack (chan->track);
                    }
        if (c->type == ClipType::audio) out.push_back ({ Target::Kind::clipGain, c->id, 0 });      // its own loudness, first
        if (c->type == ClipType::audio)
            for (auto& l : p.lanes)
            {
                bool mine = std::any_of (l.clips.begin(), l.clips.end(), [c] (auto& x) { return x.id == c->id; }) ||
                            std::any_of (l.slots.begin(), l.slots.end(), [c] (auto& x) { return x && x->id == c->id; });
                if (mine) addTrack (l.track);
            }
        return out;
    }
    void envelopeMenu()
    {
        const auto* c = clip();
        if (c == nullptr) return;
        menuTargets = envelopeTargets();
        juce::PopupMenu m, add;
        for (size_t i = 0; i < c->envelopes.size(); ++i) m.addItem (100 + (int) i, "Show: " + studio.targetName (c->envelopes[i].target), true, envIndex == (int) i);
        if (! c->envelopes.empty()) m.addItem (98, "Hide envelopes", envIndex >= 0);
        if (envIndex >= 0) m.addItem (99, "Remove this envelope");
        m.addSeparator();
        // grouped by what they belong to, so a long list stays readable
        std::map<juce::String, juce::PopupMenu> groups;
        for (size_t i = 0; i < menuTargets.size(); ++i)
        {
            const auto name = studio.targetName (menuTargets[i]);
            const auto group = name.upToFirstOccurrenceOf (":", false, false).trim();
            groups[group].addItem (1000 + (int) i, name.fromFirstOccurrenceOf (":", false, false).trim().isEmpty() ? name : name.fromFirstOccurrenceOf (":", false, false).trim());
        }
        for (auto& [g, sub] : groups) add.addSubMenu (g, sub);
        m.addSubMenu ("New envelope for", add, ! menuTargets.empty());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (envButton).withDeletionCheck (*this), [this] (int r) { envelopeChoice (r); });
    }

public:
    void envelopeChoice (int r)
    {
        const auto* c = clip();
        if (c == nullptr || r <= 0) return;
        if (r >= 100 && r < 100 + (int) c->envelopes.size()) envIndex = r - 100;
        if (r == 98) envIndex = -1;
        if (r == 99 && envIndex >= 0)
        {
            edit ("Remove envelope", [i = envIndex] (Clip& x) { x.envelopes.erase (x.envelopes.begin() + i); });
            envIndex = -1;
        }
        if (r >= 1000 && r - 1000 < (int) menuTargets.size())
        {
            // flat at where the control stands now, across one time round
            const auto t = menuTargets[(size_t) (r - 1000)];
            const float v = studio.targetValue (t);
            const Tick span = envSpan();
            int made = -1;
            edit ("New envelope",
                  [&] (Clip& x)
                  {
                      x.envelopes.push_back ({ t, { { 0, v, 0 }, { span, v, 0 } } });
                      made = (int) x.envelopes.size() - 1;
                  });
            envIndex = made;
        }
        show();
    }
    std::vector<Target> menuTargets;

private:
    // ticks of the clip's content that one time round covers
    Tick envSpan() const
    {
        const auto* c = clip();
        if (c == nullptr) return kPpq * 4;
        if (c->type == ClipType::pattern)
            if (auto pat = studio.doc.get().pattern (c->pattern)) return pat->length;
        if (c->type == ClipType::audio && c->loopLength > 0) return c->loopLength;
        if (c->type == ClipType::audio && c->audio.markers.size() >= 2) return std::max (c->length + c->offset, (Tick) (c->audio.markers.back().beat * kPpq));
        return std::max<Tick> (kStep, c->length + c->offset);
    }
    float envX (Tick t) const { return (float) wave.getX() + (float) wave.getWidth() * (float) t / (float) std::max<Tick> (1, envSpan()); }
    float envY (float v) const { return (float) wave.getBottom() - 4 - v * (float) (wave.getHeight() - 8); }
    Tick envTickAt (int x) const { return juce::jlimit<Tick> (0, envSpan(), (Tick) std::llround ((double) (x - wave.getX()) / std::max (1, wave.getWidth()) * (double) envSpan())); }
    float envValueAt (int y) const { return juce::jlimit (0.0f, 1.0f, (float) (wave.getBottom() - 4 - y) / (float) std::max (1, wave.getHeight() - 8)); }
    int envGrabbed = -1;
    void setWarpMode (int mode)
    {
        edit ("Warp mode",
              [mode] (Clip& x)
              {
                  x.audio.tonal = mode == 1;
                  x.audio.complex = mode == 2;
              });
    }

    std::vector<juce::Component*> everything()
    {
        return { &close,  &mute, &rename, &notes,  &groove, &open,  &unique, &shorter, &longer,  &earlier,  &later, &warp,         &tonal,          &reverse,      &loop,
                 &bpm,    &half, &dbl,    &detect, &gain,   &pitch, &fadeIn, &fadeOut, &inCurve, &outCurve, &box,   &knobs.timing, &knobs.velocity, &knobs.random, &envButton };
    }
    const Clip* clip() const { return shown != 0 ? studio.doc.get().clip (shown) : nullptr; }
    void notesMenu()
    {
        if (studio.isListening())
        {
            studio.stopListening();
            notes.setButtonText ("To notes");
            return;
        }
        juce::PopupMenu m;
        m.addSectionHeader ("Audio to notes");
        m.addItem (1, "Decide for me");
        m.addItem (2, "Drums: kick, snare, hats");
        m.addItem (3, "Melody or bass: one note at a time");
        m.addItem (4, "Chords: several notes at once");
        juce::PopupMenu fine;
        fine.addItem (12, "Drums, only what is sure");
        fine.addItem (13, "Melody, only what is sure");
        fine.addItem (14, "Chords, only what is sure");
        fine.addSeparator();
        fine.addItem (22, "Drums, faint ones too");
        fine.addItem (23, "Melody, faint ones too");
        fine.addItem (24, "Chords, faint ones too");
        m.addSubMenu ("Fewer or more notes", fine);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (notes),
                         [safe = juce::Component::SafePointer<ClipPanel> (this), id = shown] (int r)
                         {
                             if (safe == nullptr || r == 0) return;
                             static constexpr Listen kinds[] = { Listen::automatic, Listen::automatic, Listen::drums, Listen::melody, Listen::chords };
                             safe->studio.toNotes (id, kinds[r % 10], r > 20 ? 0.8f : r > 10 ? 0.2f : 0.5f);
                         });
    }
    void scale (bool up)
    {
        edit ("Clip length",
              [up] (Clip& x)
              {
                  x.length = juce::jlimit<Tick> (kStep, kMaxTick / 4, up ? x.length * 2 : x.length / 2);
                  x.fadeIn = std::min (x.fadeIn, x.length);
                  x.fadeOut = std::min (x.fadeOut, x.length - x.fadeIn);
              });
    }
    double currentBpm() const
    {
        const auto* c = clip();
        if (c == nullptr || c->audio.markers.size() < 2) return 120;
        const auto &a = c->audio.markers.front(), &b = c->audio.markers.back();
        return (b.beat - a.beat) * 60 / std::max (0.001, b.seconds - a.seconds);
    }
    void typed()
    {
        // only a real change: going round with the tab key must not touch the markers
        if (const double v = bpm.getText().getDoubleValue(); std::abs (v - currentBpm()) > 0.006) setBpm (v);
    }
    void setBpm (double v)
    {
        if (v < 20 || v > 400) return;
        edit ("Clip tempo",
              [v] (Clip& x)
              {
                  auto& m = x.audio.markers;
                  if (m.size() < 2) return;
                  const auto a = m.front();
                  auto b = m.back();
                  b.beat = a.beat + (b.seconds - a.seconds) * v / 60;
                  m = { a, b };
                  x.audio.warp = true;
                  if (x.loopLength == 0) x.length = std::max<Tick> (kStep, (Tick) std::llround ((b.beat - a.beat) * kPpq));
              });
    }
    void edit (const char* name, const std::function<void (Clip&)>& f, const juce::String& join = {})
    {
        if (clip() == nullptr) return;
        studio.doc.edit (
            name,
            [&] (Project& p)
            {
                if (auto* c = p.clip (shown)) f (*c);
            },
            join.isEmpty() ? join : join + juce::String (shown));
        show();
    }
    Studio& studio;
    Shell& shell;
    Id shown = 0;
    int kind = -1;
    bool wasBusy = false;
    juce::TextButton close { "x" }, mute { "Mute" }, rename { "Rename" }, notes { "To notes" }, groove { "Keep groove" }, open { "Edit notes" }, unique { "Make unique" },
        shorter { "/2" }, longer { "x2" }, earlier { "<" }, later { ">" };
    juce::ToggleButton warp { "Warp" }, reverse { "Reverse" };
    juce::TextButton tonal { "Beats" }, envButton { "Envelope" };
    juce::TextEditor bpm;
    juce::TextButton half { "/2" }, dbl { "x2" }, detect { "Find tempo" }, loop { "Loop" };
    Knob gain { "Gain", -40, 12, 0 }, pitch { "Pitch", -24, 24, 0 };
    Knob fadeIn { "Fade in", 0, 32, 0 }, fadeOut { "Fade out", 0, 32, 0 }, inCurve { "Fade in shape", -1, 1, 0 }, outCurve { "Fade out shape", -1, 1, 0 };
    GrooveBox box;
    GrooveKnobs knobs;
    juce::Rectangle<int> wave, title, tempoLabel;
    double ppt = 1;
    int grabbed = -1;
};
}

std::unique_ptr<juce::Component> makeGroovePanel (Studio& s, Shell& sh)
{
    return std::make_unique<GroovePanel> (s, sh);
}

ClipDock::ClipDock (Studio& s, Shell& sh) : studio (s)
{
    auto p = std::make_unique<ClipPanel> (s, sh);
    auto* raw = p.get();
    raw->onClose = [this] { setOpen (false); };
    follow = [raw] { raw->follow(); };
    show = [raw] { raw->show(); };
    panel = std::move (p);
    button.setClickingTogglesState (true);
    button.setTooltip ("The clip section: everything about the selected clip, and audio to MIDI");
    button.onClick = [this] { setOpen (button.getToggleState()); };
}

bool ClipDock::isOpen() const
{
    return studio.settings.getBoolValue ("clipPanel", true);
}

void ClipDock::setOpen (bool on)
{
    studio.settings.setValue ("clipPanel", on);
    if (onLayout) onLayout();
}

juce::Rectangle<int> ClipDock::place (juce::Rectangle<int>& area)
{
    const bool on = isOpen();
    button.setToggleState (on, juce::dontSendNotification);
    panel->setVisible (on);
    if (! on) return {};
    tall = studio.doc.get().clip (studio.clip) != nullptr;
    auto r = area.removeFromBottom (tall ? std::min (216, area.getHeight() * 46 / 100) : 44);
    area.removeFromBottom (4);
    panel->setBounds (r);
    show();
    return r;
}

void ClipDock::tick()
{
    // the other page may have opened or closed it
    const bool wants = studio.doc.get().clip (studio.clip) != nullptr;
    const bool changed = isOpen() != panel->isVisible() || (panel->isVisible() && wants != tall);
    if (changed && onLayout && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) onLayout();
    if (panel->isVisible()) follow();
}

void openClip (Studio& s, Shell& sh, Id id)
{
    const auto* c = s.doc.get().clip (id);
    if (c == nullptr) return;
    s.clip = id;
    if (c->type == ClipType::pattern)
    {
        s.selectPattern (c->pattern);
        sh.showPage ("Rack");
    }
    else
        s.settings.setValue ("clipPanel", true);
}
}
