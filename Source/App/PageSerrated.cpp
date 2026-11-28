// The Serrated Blade: Loopblade's own big synth with a rave generator inside. Tabs for the oscillators (four modes), the
// sixteen rave layers (with a sample browser, a waveform with loop points, and a delay), filters, envelopes and LFOs (drawn
// or by knobs), the matrix, the clip sequencer, the table editor, effects (rack, EQ, multiband) and playing. Drag a source (an envelope, LFO or macro) onto any knob to make it move that knob.
#include "App/Pages.h"
#include "Core/Serrated.h"
#include "Engine/Serrated.h"
#include <complex>
#include <juce_dsp/juce_dsp.h>

namespace lb
{
namespace
{
using namespace ser;
// the blade's own colours, brought into the theme each time they are drawn
juce::Colour kRed() { return col::themed (0xffff3b5c); }
juce::Colour kSteel() { return col::themed (0xff9fb3c8); }
juce::Colour kMod() { return col::themed (0xff35e0ff); }
juce::Colour kRave() { return col::themed (0xff9dff3a); }
const juce::String kModDrag = "sermod:";
constexpr int kTop = 2048;      // samples in a frame of a table

const ParamInfo& infoOf (int i)
{
    return kindInfo (DeviceKind::serrated).params[(size_t) juce::jlimit (0, kNumParams - 1, i)];
}

// a value as people read it: whole percents, a decimal only where it helps
juce::String readable (const ParamInfo& in, float v)
{
    const juce::String unit = in.unit;
    if (in.curve == ParamInfo::Curve::choice) return in.text (v);
    if (unit == "%") return juce::String (juce::roundToInt (v * 100)) + "%";
    if (unit == "Hz") return v >= 1000 ? juce::String (v / 1000, 1) + " kHz" : v >= 10 ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v, 2) + " Hz";
    if (unit == "ms") return v >= 1000 ? juce::String (v / 1000, 2) + " s" : v >= 10 ? juce::String (juce::roundToInt (v)) + " ms" : juce::String (v, 1) + " ms";
    if (unit == "harm") return juce::String (juce::roundToInt (v)) + " harm";
    if (unit == "x") return juce::String (v, 2) + "x";
    if (unit == "Q") return juce::String (v, 1) + " Q";
    if (unit == "dB") return (v > 0.04f ? "+" : "") + juce::String (v, 1) + " dB";
    if (unit == "voices" || unit == "oct" || unit == "bits" || unit == "ct" || unit == "st" || unit.isEmpty())
    {
        const bool whole = std::abs (v - std::round (v)) < 0.01f;
        if (unit.isEmpty() && ! whole) return juce::String (v, 2);
        return (whole ? juce::String (juce::roundToInt (v)) : juce::String (v, 1)) + (unit.isEmpty() ? juce::String() : " " + unit);
    }
    return juce::String (v, 2) + " " + unit;
}

// What a control does, in a sentence, for the help line at the bottom when the mouse is over it.
juce::String describe (int i)
{
    if (i < kSub)
    {
        switch (i % kOscFields)
        {
            case oOn: return "Turns this oscillator on or off.";
            case oLevel: return "How loud this oscillator is.";
            case oPan: return "Left or right.";
            case oOct: return "Up or down in octaves.";
            case oSemi: return "Up or down in semitones: 7 is a fifth, 12 an octave.";
            case oFine: return "A small detune, in hundredths of a semitone.";
            case oTable: return "The wavetable it plays: each is a row of shapes that Position moves through.";
            case oPos: return "Where in the table it plays: the most used knob for movement. Drag an LFO or envelope here.";
            case oWarp: return "Bends the wave as it is read: sync, bend, pulse, FM from the next oscillator and more.";
            case oWarpAmt: return "How much the warp bends the wave.";
            case oUnison: return "How many copies play at once, a little out of tune with each other: thicker and wider.";
            case oDetune: return "How far apart the unison copies are tuned. A little: chorus; a lot: a supersaw.";
            case oBlend: return "Between the middle copy and the detuned ones.";
            case oWidth: return "How far the unison copies spread left and right.";
            case oPhase: return "Where each note starts in its wave.";
            case oRand: return "How differently each note starts: 0 is the same click every time, 100% sounds analogue.";
            default: return "Which filter this oscillator goes through, or straight out.";
        }
    }
    if (i < kLayer0) return i < kNoise ? "The sub: a plain wave one or more octaves down, for weight." : "Noise, for air, grit and hits.";
    if (i < kDelay0)
    {
        switch ((i - kLayer0) % kLayerFields)
        {
            case yStart: return "Where the sample starts. Shift+click on the waveform sets it.";
            case yLoopStart: return "Where the loop starts. Ctrl+click on the waveform sets it.";
            case yLoopEnd: return "Where the loop ends. Ctrl+right-click on the waveform sets it.";
            case yDirty: return "Old sampler grit: a lower sample rate. More is rougher.";
            case yBits: return "Fewer bits: crunchier, like an early sampler.";
            case yExpand: return "Plays it longer without changing its pitch, with a grainy, stretched voice.";
            case yExpandAmt: return "How much longer the stretched voice lasts.";
            case yChannel: return "Only notes on this MIDI channel play this layer. Omni: every channel.";
            case yLow:
            case yHigh: return "The keys this layer answers to: split the keyboard between layers.";
            case yPitchEnv: return "How far the pitch envelope moves it, in semitones: a falling stab, a rising riser.";
            default: return "This layer's own setting: sound, loudness envelope or pitch envelope.";
        }
    }
    if (i < kFilter0) return "The rave delay: echoes in time with the song, bouncing left and right.";
    if (i < kFilterMode)
    {
        switch ((i - kFilter0) % kFilterFields)
        {
            case fCutoff: return "Where the filter cuts. The most played knob of all: drag an envelope or LFO here.";
            case fRes: return "A ring at the cutoff. High: it whistles.";
            case fDrive: return "Pushes the sound into the filter harder: warmer, then dirty.";
            case fKey: return "Higher notes open the filter more, so the sound stays even across the keyboard.";
            case fMix: return "How much of the filtered sound against the plain one.";
            case fType: return "Low cuts highs, High cuts lows, Band keeps the middle, Comb and Vowel colour it.";
            default: return "Turns this filter on or off.";
        }
    }
    if (i < kLfo0) return "An envelope: how something rises and falls with each note. Drag it onto a knob, or click its picture to draw your own.";
    if (i < kMacro0) return "An LFO: a slow wave that moves things by itself. In time: with the song. Drag it onto a knob.";
    if (i < kVoice0) return "A macro: one knob that moves many. Drag its name onto knobs, double-click its name to call it something.";
    if (i < kArp0) return "How notes are played: how many at once, gliding between them, bending.";
    if (i < kFxOn) return "The arpeggiator: hold a chord and it plays the notes one by one, in time.";
    if (i < kSlot0) return "The effects rack after the voices.";
    if (i < kOscX0) return "A slot of the matrix: a source moves a control by an amount.";
    if (i < kEnvMode0)
    {
        switch ((i - kOscX0) % kOscXFields)
        {
            case xMode: return "Wavetable plays shapes; Granular, clouds of tiny pieces; Spectral, harmonics you can move; Multisample, real instruments across the keys.";
            case xGrainSize: return "How long each grain is. Short: buzzy and pitched; long: smooth and washy.";
            case xGrainDensity: return "How many grains overlap. More: thicker and smoother.";
            case xGrainSpray: return "How far from Position each grain may start: more is more scattered.";
            case xGrainPitch: return "Each grain a little out of tune, at random: shimmer.";
            case xGrainShape: return "The grains' edges: 0 soft, 100% hard and clicky.";
            case xGrainSpeed: return "How fast the place it reads from moves through the sound. 0: frozen; 1: as recorded; below 0: backwards.";
            case xGrainSpread: return "Grains scattered left and right.";
            case xSpecShift: return "Moves every harmonic up or down: metallic, bell-like, inharmonic.";
            case xSpecStretch: return "Spreads the harmonics apart or squeezes them together.";
            case xSpecLow: return "Takes away the harmonics below this one: a perfect high-pass that follows the key.";
            case xSpecHigh: return "Takes away the harmonics above this one: a perfect low-pass that follows the key.";
            case xSpecOddEven: return "Right: only odd harmonics (hollow, square-like). Left: only even (an octave up, airy).";
            case xSpecSmear: return "Blurs the harmonics into each other: softer, more like a pad.";
            case xSpecTilt: return "Brighter (right) or darker (left), smoothly across all harmonics.";
            case xSpecPhase: return "Scatters the harmonics' timing: the same notes with a rougher, more spread wave.";
            default: return "Loops each sample to its end instead of stopping when it runs out.";
        }
    }
    if (i < kSeq0) return "Whether this envelope comes from its knobs or from the shape you draw.";
    if (i < kEq0) return "The clips: short phrases the synth plays by itself, with the song or while you hold a key (the key moves it up or down).";
    if (i < kMb0) return "The EQ: cuts and lifts frequencies after the voices. Drag its dots on the curve.";
    if (i < kFxOrder) return "The multiband: loud parts pushed down and quiet parts lifted, in three bands. Big, in-your-face sound.";
    if (i == kFxOrder) return "Which effect comes first.";
    if (i == kMpeOn) return "MPE: for keyboards like the Seaboard or Linnstrument. Each note bends, presses and slides on its own.";
    return "How far one note bends with MPE, in semitones.";
}

void box (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title, juce::Colour c)
{
    drawInset (g, r.toFloat(), 10);
    if (title.isEmpty()) return;
    g.setColour (c);
    g.setFont (uiFont (13, true));
    g.drawText (title.toUpperCase(), r.reduced (12, 6).removeFromTop (16), juce::Justification::centredLeft);
}

struct Panel final : juce::Component
{
    std::function<void()> lay;
    std::function<void (juce::Graphics&)> draw;
    void resized() override
    {
        if (lay) lay();
    }
    void paint (juce::Graphics& g) override
    {
        if (draw) draw (g);
    }
};

class SerratedPage;

// One control of the synth: a knob, a switch or a list, whichever its parameter is. Sources dropped on it move it.
class Ctl final : public juce::Component, public juce::DragAndDropTarget
{
public:
    Ctl (SerratedPage& p, int param, juce::String label = {}) : page (p), shown (std::move (label))
    {
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        knob.setRange (0.0, 1.0);
        knob.setScrollWheelEnabled (true);
        knob.onValueChange = [this] { sendKnob(); };
        knob.onDragEnd = [this] { endDrag(); };
        toggle.onClick = [this] { send (toggle.getToggleState() ? 1.0f : 0.0f); };
        combo.onChange = [this]
        {
            if (combo.getSelectedId() > 0) send ((float) (combo.getSelectedId() - 1) + infoOf (index).min);
        };
        addChildComponent (knob);
        addChildComponent (toggle);
        addChildComponent (combo);
        bind (param);
    }
    void bind (int param)
    {
        index = param;
        const auto& in = infoOf (index);
        const juce::String name = shown.isNotEmpty() ? shown : juce::String (in.name);
        knob.setVisible (in.curve != ParamInfo::Curve::toggle && in.curve != ParamInfo::Curve::choice);
        toggle.setVisible (in.curve == ParamInfo::Curve::toggle);
        combo.setVisible (in.curve == ParamInfo::Curve::choice);
        knob.setTitle (in.name);
        toggle.setTitle (in.name);
        combo.setTitle (in.name);
        toggle.setButtonText ({});
        knob.setDoubleClickReturnValue (true, in.toNorm (in.def));
        if (combo.isVisible())
        {
            combo.clear (juce::dontSendNotification);
            const auto items = juce::StringArray::fromTokens (in.choices, "|", "");
            for (int i = 0; i < items.size(); ++i) combo.addItem (items[i], i + 1);
        }
        // its name, what it does, and that sources can be dropped on it
        const auto tip = juce::String (in.name) + ": " + describe (index) + (dest() && ! describe (index).contains ("Drag") ? " Drag an envelope, LFO or macro here to move it." : "");
        knob.setTooltip (tip);
        combo.setTooltip (tip);
        toggle.setTooltip (tip);
        label = name;
        shownOnce = false;      // another parameter: its value is shown next time, whatever the last one was
        repaint();
    }
    void setLabel (const juce::String& text)
    {
        if (label == text) return;
        label = text;
        repaint();
    }
    // what it shows; drawn again only when that has changed
    void show (float value, float modAmount, bool live = true)
    {
        const auto& in = infoOf (index);
        const float alpha = live ? 1.0f : 0.42f;
        if (shownOnce && value == value_ && modAmount == mod && getAlpha() == alpha) return;
        shownOnce = true;
        value_ = value;
        mod = modAmount;
        setAlpha (alpha);
        if (knob.isVisible() && ! knob.isMouseButtonDown()) knob.setValue (in.toNorm (value), juce::dontSendNotification);
        if (toggle.isVisible()) toggle.setToggleState (value > 0.5f, juce::dontSendNotification);
        if (combo.isVisible()) combo.setSelectedId ((int) std::round (value - in.min) + 1, juce::dontSendNotification);
        repaint();
    }
    // the parameter that switches the part this control belongs to on (an oscillator, a filter, a slot...); -1: none
    int gate = -1;
    // knobs one size everywhere, however much room the row has
    static constexpr int kKnobMost = 56;
    juce::Rectangle<int> comboBlock() const
    {
        // a list sits level with the knobs beside it: its middle where theirs is
        auto r = getLocalBounds();
        if (r.getHeight() < 70) return r.removeFromTop (42);
        return r.withTrimmedBottom (30).withSizeKeepingCentre (r.getWidth(), 42);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        if (toggle.isVisible())
            toggle.setBounds (getHeight() < 50 ? r.removeFromLeft (30).withSizeKeepingCentre (26, 26) : r.withTrimmedBottom (30).withSizeKeepingCentre (28, 28));
        else if (combo.isVisible())
        {
            auto b = comboBlock();
            b.removeFromTop (16);
            combo.setBounds (b.removeFromTop (26).reduced (2, 0));
        }
        else
        {
            const auto k = r.withTrimmedBottom (30).reduced (4, 0);
            const int size = std::min ({ k.getWidth(), k.getHeight(), kKnobMost });
            knob.setBounds (k.withSizeKeepingCentre (k.getWidth(), size).withY (k.getBottom() - size));
        }
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        if (combo.isVisible())
        {
            r = comboBlock();
            g.setColour (col::textSoft);
            g.setFont (uiFont (12, true));
            g.drawFittedText (label, r.removeFromTop (16), juce::Justification::centredLeft, 1, 0.8f);
            return;
        }
        if (! knob.isVisible() && ! toggle.isVisible()) return;
        if (toggle.isVisible() && getHeight() < 50)
        {
            // short: the name beside the box
            r.removeFromLeft (34);
            g.setColour (value_ > 0.5f ? col::text : col::textSoft);
            g.setFont (uiFont (15, true));
            g.drawFittedText (label, r, juce::Justification::centredLeft, 1, 0.8f);
            return;
        }
        auto under = r.removeFromBottom (30);
        if (toggle.isVisible())
        {
            g.setColour (value_ > 0.5f ? col::text : col::textSoft);
            g.setFont (uiFont (12, true));
            g.drawFittedText (label, under.removeFromTop (15), juce::Justification::centred, 1, 0.7f);
            g.setColour (value_ > 0.5f ? kRed() : col::textSoft);
            g.setFont (uiFont (11.5f));
            g.drawFittedText (value_ > 0.5f ? "On" : "Off", under, juce::Justification::centred, 1);
            return;
        }
        g.setColour (col::text);
        g.setFont (uiFont (12, true));
        g.drawFittedText (label, under.removeFromTop (15), juce::Justification::centred, 1, 0.7f);
        g.setColour (col::textSoft);
        g.setFont (uiFont (11.5f));
        g.drawFittedText (readable (infoOf (index), value_), under, juce::Justification::centred, 1, 0.8f);
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        if (! knob.isVisible()) return;
        const auto k = knob.getBounds().toFloat();
        const float size = std::min (k.getWidth(), k.getHeight()) - 2;
        const auto c = k.withSizeKeepingCentre (size, size).reduced (1);
        const float start = juce::MathConstants<float>::pi * 1.2f, span = juce::MathConstants<float>::pi * 1.6f;
        if (mod != 0)
        {
            // where the matrix can take it
            const float from = (float) knob.getValue(), to = juce::jlimit (0.0f, 1.0f, from + mod);
            juce::Path p;
            p.addCentredArc (c.getCentreX(), c.getCentreY(), c.getWidth() / 2 + 3, c.getHeight() / 2 + 3, 0, start + span * std::min (from, to), start + span * std::max (from, to), true);
            g.setColour (kMod());
            g.strokePath (p, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        if (hovering)
        {
            g.setColour (kMod().withAlpha (0.5f));
            g.drawEllipse (c.expanded (5), 2);
        }
    }
    bool isInterestedInDragSource (const SourceDetails& d) override { return dest() && d.description.toString().startsWith (kModDrag); }
    void itemDragEnter (const SourceDetails&) override { hovering = true, repaint(); }
    void itemDragExit (const SourceDetails&) override { hovering = false, repaint(); }
    void itemDropped (const SourceDetails& d) override;
    bool dest() const { return std::find (destinations().begin(), destinations().end(), index) != destinations().end(); }

    SerratedPage& page;
    int index = 0;
    juce::String shown, label;
    float value_ = 0, mod = 0;
    bool hovering = false, shownOnce = false;
    juce::Slider knob;
    juce::ToggleButton toggle;
    juce::ComboBox combo;

private:
    void sendKnob() { send (infoOf (index).fromNorm ((float) knob.getValue())); }
    void send (float v);
    void endDrag();
};

// A source to drag onto knobs.
class Chip final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Chip (int s, juce::Colour c) : source (s), colour (c)
    {
        setTitle (sourceName (s));
        setTooltip ("Drag " + sourceName (s) + " onto a knob to make it move that knob");
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1);
        g.setColour (colour.withAlpha (isMouseOver() ? 0.45f : 0.22f));
        g.fillRoundedRectangle (r, 5);
        g.setColour (colour);
        g.drawRoundedRectangle (r, 5, 1);
        g.setColour (col::text);
        g.setFont (uiFont (11.5f, true));
        g.drawFittedText ((named.isNotEmpty() ? named : sourceName (source)).toUpperCase(), getLocalBounds(), juce::Justification::centred, 1, 0.7f);
    }
    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (onRename) onRename();
    }
    juce::String named;      // a macro's own name, when it has one
    std::function<void()> onRename;
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 4) return;
        if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor (this))
            if (! c->isDragAndDropActive()) c->startDragging (kModDrag + juce::String (source), this);
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    int source;
    juce::Colour colour;
};

// A table's frames one behind another, the one playing lit. Drag up and down to move through them.
class TableView final : public juce::Component
{
public:
    TableView (SerratedPage& p, int o) : page (p), oscIndex (o)
    {
        setTitle ("Table of oscillator " + juce::String::charToString ((juce::juce_wchar) ('A' + o)));
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    SerratedPage& page;
    int oscIndex;
    float startPos = 0;
};

// The selected layer's sound with its start and loop points, as on the old samplers: drag the markers;
// Ctrl+click sets the loop start, Ctrl+right-click its end, Shift+click the start. The wheel zooms.
class WaveView final : public juce::Component, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget
{
public:
    explicit WaveView (SerratedPage& p) : page (p) { setTitle ("Layer waveform"); }
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& f, int, int) override;
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("sample:"); }
    void itemDropped (const SourceDetails& d) override;
    float xToPos (float x) const { return juce::jlimit (0.0f, 1.0f, offset + x / (float) getWidth() / zoom); }
    float posToX (float p) const { return (p - offset) * zoom * (float) getWidth(); }
    SerratedPage& page;
    float zoom = 1, offset = 0;
    int dragging = -1;      // 0 start, 1 loop start, 2 loop end
};

// Sixteen layers, as a list: click one to work on it; drop sounds on them.
class LayerList final : public juce::Component, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget
{
public:
    explicit LayerList (SerratedPage& p) : page (p) { setTitle ("Rave layers"); }
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent&) override;
    int rowAt (int y) const { return juce::jlimit (0, kLayers - 1, y / rowH()); }
    int rowH() const { return std::max (18, getHeight() / kLayers); }
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& f, int, int y) override;
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("sample:"); }
    void itemDropped (const SourceDetails& d) override;
    SerratedPage& page;
};

// The samples on this computer, to drop on layers.
class Browser final : public juce::Component, private juce::ListBoxModel
{
public:
    explicit Browser (SerratedPage& p);
    void resized() override
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop (30);
        shape.setBounds (top.removeFromRight (90).reduced (2));
        search.setBounds (top.reduced (2));
        list.setBounds (r);
    }
    void update();
    int getNumRows() override { return (int) found.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override { use (row); }
    void use (int row);
    void selectedRowsChanged (int row) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override;
    SerratedPage& page;
    TextBox search;
    juce::ComboBox shape;
    juce::ListBox list { "Samples", this };
    std::vector<juce::String> found;      // paths
    std::vector<juce::String> names;
    int gen = -1;
};

// A shape drawn by hand: an LFO's cycle or an envelope. Click to add a point, drag to move it, right-click to take it
// away, Alt+drag a stretch up or down to bend it, Shift to snap. On an envelope, double-click a point to hold there while
// the key is down. Clicking a shape made by knobs turns it into points to draw on.
class ShapeEditor final : public juce::Component, public juce::SettableTooltipClient
{
public:
    ShapeEditor (SerratedPage& p, bool env_, int i) : page (p), isEnv (env_), index (i)
    {
        setTitle (env_ ? "Envelope " + juce::String (i + 1) + " shape" : juce::String ("LFO shape"));
        setTooltip (env_ ? "Click to draw this envelope. Drag points, right-click to remove, Alt+drag to bend, double-click: hold here"
                          : "Click to draw this LFO. Drag points, right-click to remove, Alt+drag to bend, Shift snaps");
        setRepaintsOnMouseActivity (true);
    }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    int which() const;      // the envelope, or the LFO now chosen
    juce::String key() const { return (isEnv ? "envDraw" : "lfoDraw") + juce::String (which() + 1); }
    bool drawn() const;
    DrawnShape shape() const;
    void store (const DrawnShape&);
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (8, 6); }
    float span (const DrawnShape& s) const { return isEnv ? std::max (300.0f, (s.points.empty() ? 0.0f : s.points.back().x) * 1.15f) : 1.0f; }
    float px (float x, float sp) const { return area().getX() + x / sp * area().getWidth(); }
    float py (float y) const { return area().getBottom() - y * area().getHeight(); }
    int hit (const DrawnShape& s, juce::Point<float> at, float sp) const
    {
        for (int i = 0; i < (int) s.points.size(); ++i)
            if (at.getDistanceFrom ({ px (s.points[(size_t) i].x, sp), py (s.points[(size_t) i].y) }) < 9) return i;
        return -1;
    }
    SerratedPage& page;
    bool isEnv;
    int index;
    DrawnShape held;
    int dragging = -1, bending = -1;
    float spanAtDown = 1, curveAtDown = 0;
};

// The table editor: a wavetable as frames of one cycle each. Draw on a frame (Shift for straight lines), set its
// harmonics with the bars below, add, delete and blend frames, then use it on an oscillator.
class TableEditor final : public juce::Component
{
public:
    explicit TableEditor (SerratedPage& p);
    void resized() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void load (int osc);      // the table the oscillator plays now
    void loadFile (const juce::File&);
    void use();
    void keep();      // for Undo
    void changed();
    std::vector<float> harmonics (const std::vector<float>& frame) const;      // 1..32, as heights
    void setHarmonic (int h, float height);
    SerratedPage& page;
    std::vector<std::vector<float>> frames;
    std::vector<std::vector<std::vector<float>>> history;
    int current = 0, target = 0;
    juce::String name = "My table";
    juce::Rectangle<int> drawArea, barArea, stripArea;
    std::vector<float> bars;
    juce::Point<float> last, lineFrom;
    bool drawing = false, line = false;
    int barDrag = -1;
    juce::ComboBox oscPick, preset;
    juce::TextButton loadOsc { "From the oscillator" }, openFile { "Open a WAV..." }, addFrame { "Add frame" }, deleteFrame { "Delete frame" }, blend { "Blend to 32 frames" },
        normalize { "Normalize" }, smooth { "Smooth" }, reverse { "Reverse" }, invert { "Invert" }, undoButton { "Undo" }, useButton { "Use on Osc A" };
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::dsp::FFT> fft = std::make_unique<juce::dsp::FFT> (11);
};

// A clip of the sequencer as a piano roll: click to add a note, drag it to move, drag its end to lengthen it,
// right-click to remove it. The wheel moves up and down the keys.
class ClipEditor final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ClipEditor (SerratedPage& p) : page (p)
    {
        setTitle ("Clip notes");
        setTooltip ("Click to add a note, drag to move, drag its end to lengthen, right-click to remove. The wheel moves through the keys");
    }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        lowKey = juce::jlimit (0, 127 - rows(), lowKey + (w.deltaY > 0 ? 2 : -2));
        repaint();
    }
    int clipIndex() const;
    SeqClip clip() const;
    void store (const SeqClip&);
    int rows() const { return juce::jlimit (12, 48, getHeight() / 14); }
    float rowH() const { return (float) getHeight() / (float) rows(); }
    juce::Rectangle<float> roll() const { return getLocalBounds().toFloat().withTrimmedLeft (40); }
    float beatX (double b, double beats) const { return roll().getX() + (float) (b / beats) * roll().getWidth(); }
    double xBeat (float x, double beats) const { return juce::jlimit (0.0, beats, (double) ((x - roll().getX()) / roll().getWidth()) * beats); }
    int yKey (float y) const { return juce::jlimit (0, 127, lowKey + rows() - 1 - (int) (y / rowH())); }
    float keyY (int k) const { return (float) (lowKey + rows() - 1 - k) * rowH(); }
    SerratedPage& page;
    int lowKey = 48, dragging = -1, heard = -1;
    bool resizing = false;
    double grabOffset = 0, snap = 0.25;
    SeqClip held;
};

// The EQ as a curve with a dot for each band: drag them; the wheel over a bell makes it wider or narrower.
class EqView final : public juce::Component
{
public:
    explicit EqView (SerratedPage& p) : page (p) { setTitle ("EQ curve"); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    float freqX (float hz) const { return (float) getWidth() * std::log (hz / 20.0f) / std::log (1000.0f); }
    float xFreq (float x) const { return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, x / (float) getWidth())); }
    float dbY (float db) const { return (float) getHeight() * 0.5f - db / 20.0f * (float) getHeight() * 0.45f; }
    float yDb (float y) const { return ((float) getHeight() * 0.5f - y) / ((float) getHeight() * 0.45f) * 20.0f; }
    juce::Point<float> handle (int band) const;
    int hit (juce::Point<float>) const;
    SerratedPage& page;
    int dragging = -1;
};

// Where the multiband splits, and how each band is set: drag the two split lines.
class MbView final : public juce::Component
{
public:
    explicit MbView (SerratedPage& p) : page (p) { setTitle ("Multiband bands"); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    float freqX (float hz) const { return (float) getWidth() * std::log (hz / 20.0f) / std::log (1000.0f); }
    float xFreq (float x) const { return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, x / (float) getWidth())); }
    SerratedPage& page;
    int dragging = -1;
};

// Two macros on one pad, to play with a finger or the mouse: across moves Macro 1, up moves Macro 2.
class XyPad final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit XyPad (SerratedPage& p) : page (p)
    {
        setTitle ("Macro pad");
        setTooltip ("Drag across for Macro 1, up and down for Macro 2. Drag the macros onto knobs first to choose what they move");
    }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    SerratedPage& page;
};

// Where the matrix sends one slot: every control, in groups.
class DestButton final : public juce::TextButton
{
public:
    DestButton (SerratedPage& p, int s) : page (p), slotIndex (s) { setTitle ("Mod " + juce::String (s + 1) + " to"); }
    void clicked() override;
    SerratedPage& page;
    int slotIndex;
};

// ---------------------------------------------------------------- the page
class SerratedPage final : public Page, public juce::DragAndDropContainer, private juce::MidiKeyboardState::Listener, private juce::Timer
{
    friend class ShapeEditor;
    friend class TableEditor;
    friend class ClipEditor;
    friend class EqView;
    friend class MbView;
public:
    SerratedPage (Studio& s, Shell& sh) : Page (s, sh, "Serrated Blade", Icon::wave, 0xffff3b5c)
    {
        // the top
        for (auto* b : { &prevButton, &nextButton, &soundsButton, &randomButton, &channelButton, &makeButton }) addAndMakeVisible (b);
        prevButton.onClick = [this] { step (-1); };
        nextButton.onClick = [this] { step (1); };
        prevButton.setTooltip ("The sound before");
        nextButton.setTooltip ("The next sound");
        soundsButton.onClick = [this] { soundsMenu(); };
        soundsButton.setTooltip ("Sounds that come with it, and yours: open, save");
        randomButton.onClick = [this] { random(); };
        randomButton.setTooltip ("A new sound made up at random");
        channelButton.onClick = [this] { channelMenu(); };
        channelButton.setTooltip ("Which Serrated Blade you are working on");
        makeButton.onClick = [this] { ensure(); };
        makeButton.setColour (juce::TextButton::buttonColourId, kRed().darker (0.3f));
        makeButton.setTooltip ("Adds a Serrated Blade instrument to the song, on a channel of its own");
        const char* tabNames[] = { "Synth", "Rave", "Filters", "Mod", "Matrix", "Clips", "Tables", "FX", "Play" };
        for (int i = 0; i < kTabs; ++i)
        {
            auto b = std::make_unique<juce::TextButton> (tabNames[i]);
            b->setClickingTogglesState (true);
            b->setRadioGroupId (41);
            b->onClick = [this, i] { showTab (i); };
            addAndMakeVisible (*b);
            tabs.push_back (std::move (b));
        }
        tabs[0]->setToggleState (true, juce::dontSendNotification);
        buildSynth();
        buildRave();
        buildFilters();
        buildMod();
        buildMatrix();
        buildClips();
        buildTables();
        buildFx();
        buildPlay();
        for (auto& p : panels) addChildComponent (*p);
        panels[0]->setVisible (true);
        // always there: the macros and a keyboard
        for (int i = 0; i < kMacros; ++i)
        {
            macros.push_back (std::make_unique<Ctl> (*this, kMacro0 + i, "Macro " + juce::String (i + 1)));
            addAndMakeVisible (*macros.back());
            macroChips.push_back (std::make_unique<Chip> (srcMacro1 + i, kRed()));
            macroChips.back()->setTooltip ("Drag Macro " + juce::String (i + 1) + " onto a knob to make it move that knob. Double-click to name it");
            macroChips.back()->onRename = [this, i]
            {
                shell.askText ("A name for Macro " + juce::String (i + 1) + " (empty: its number again)", macroName (i),
                               [this, i] (juce::String n)
                               {
                                   setText ("macroName" + juce::String (i + 1), n.trim().substring (0, 24));
                                   studio.doc.endJoin();
                                   refresh();
                               });
            };
            addAndMakeVisible (*macroChips.back());
        }
        onRefresh.push_back ([this]
                             {
                                 for (int i = 0; i < kMacros; ++i)
                                 {
                                     const auto n = macroName (i);
                                     if (macroChips[(size_t) i]->named != n) macroChips[(size_t) i]->named = n, macroChips[(size_t) i]->repaint();
                                     macros[(size_t) i]->setLabel (n.isNotEmpty() ? n : "Macro " + juce::String (i + 1));
                                 }
                             });
        keys.addListener (this);
        keyboard.setTitle ("Keyboard");
        keyboard.setAvailableRange (24, 108);
        keyboard.setOctaveForMiddleC (4);
        keyboard.setLowestVisibleKey (36);
        addAndMakeVisible (keyboard);
        startTimerHz (15);
        refresh();
    }
    ~SerratedPage() override { keys.removeListener (this); }
    juce::String help() const override
    {
        return "Serrated Blade: three oscillators (wavetable, granular, spectral or multisample) and sixteen rave layers in one instrument. Drag an envelope, LFO or macro onto a knob to move it; click an envelope or LFO picture to draw it.";
    }

    // ---- the song's side
    const Channel* channel() const
    {
        const auto& p = studio.doc.get();
        if (auto* c = p.channel (studio.channel); c != nullptr && c->inst.kind == DeviceKind::serrated) return c;
        if (auto* c = p.channel (chosen); c != nullptr && c->inst.kind == DeviceKind::serrated) return c;
        for (auto& c : p.channels)
            if (c.inst.kind == DeviceKind::serrated) return &c;
        return nullptr;
    }
    float value (int i) const
    {
        if (auto* c = channel(); c != nullptr && i < (int) c->inst.params.size()) return c->inst.params[(size_t) i];
        return infoOf (i).def;
    }
    Id ensure()
    {
        if (auto* c = channel()) return c->id;
        const Id id = studio.addInstrument (DeviceKind::serrated);
        studio.doc.edit ("Name it",
                         [&] (Project& p)
                         {
                             if (auto* c = p.channel (id)) c->name = "Serrated Blade";
                         });
        chosen = id;
        studio.toast ("Serrated Blade is on a channel of its own. Play the keyboard below, or your controller");
        return id;
    }
    void set (int i, float v)
    {
        const Id id = ensure();
        studio.doc.edit (
            "Serrated Blade",
            [&] (Project& p)
            {
                if (auto* c = p.channel (id))
                {
                    auto& pr = c->inst.params;
                    if ((int) pr.size() < kNumParams)
                    {
                        const auto d = defaults();
                        for (size_t k = pr.size(); k < d.size(); ++k) pr.push_back (d[k]);
                    }
                    pr[(size_t) i] = v;
                }
            },
            "serrated" + juce::String (i));
    }
    void setMany (std::initializer_list<std::pair<int, float>> values, const juce::String& joinKey)
    {
        const Id id = ensure();
        studio.doc.edit (
            "Serrated Blade",
            [&] (Project& p)
            {
                if (auto* c = p.channel (id))
                {
                    auto& pr = c->inst.params;
                    if ((int) pr.size() < kNumParams)
                    {
                        const auto d = defaults();
                        for (size_t k = pr.size(); k < d.size(); ++k) pr.push_back (d[k]);
                    }
                    for (auto [i, v] : values) pr[(size_t) i] = v;
                }
            },
            joinKey);
    }
    void setAll (const std::vector<float>& values, const juce::String& state, const juce::String& name)
    {
        const Id id = ensure();
        studio.doc.edit ("Sound: " + name,
                         [&] (Project& p)
                         {
                             if (auto* c = p.channel (id))
                             {
                                 c->inst.params = values;
                                 c->inst.state = state.isEmpty() ? Blob() : std::make_shared<juce::MemoryBlock> (state.toRawUTF8(), state.getNumBytesAsUTF8());
                             }
                         });
        soundName = name;
        studio.doc.endJoin();
    }
    juce::StringPairArray files() const
    {
        juce::StringPairArray f;
        if (auto* c = channel(); c != nullptr && c->inst.state)
            for (auto& line : juce::StringArray::fromLines (c->inst.state->toString()))
                if (line.contains ("=")) f.set (line.upToFirstOccurrenceOf ("=", false, false), line.fromFirstOccurrenceOf ("=", false, false));
        return f;
    }
    juce::String fileOf (const juce::String& key) const { return files()[key]; }
    juce::String macroName (int i) const { return fileOf ("macroName" + juce::String (i + 1)); }
    void setFile (const juce::String& key, const juce::String& path) { setText (key, path, {}, true); }
    // one line of the device's text: a file, a drawn shape, a clip. Dragging joins its edits into one undo step.
    void setText (const juce::String& key, const juce::String& value, const juce::String& joinKey = {}, bool isFile = false)
    {
        const Id id = ensure();
        auto f = files();
        if (value.isEmpty())
            f.remove (juce::StringRef (key));
        else
            f.set (key, value);
        juce::String text;
        for (auto& k : f.getAllKeys()) text << k << "=" << f[k] << "\n";
        studio.doc.edit (isFile ? "Serrated Blade file" : "Serrated Blade " + key,
                         [&] (Project& p)
                         {
                             if (auto* c = p.channel (id)) c->inst.state = std::make_shared<juce::MemoryBlock> (text.toRawUTF8(), text.getNumBytesAsUTF8());
                         },
                         joinKey);
        if (isFile && value.isNotEmpty() && juce::File (value).existsAsFile()) studio.engine.assets.find (value, true);
        if (! isFile) repaint();
    }
    static juce::String letter (int o) { return juce::String::charToString ((juce::juce_wchar) ('A' + o)); }
    void loadLayer (int l, const juce::String& path)
    {
        if (! juce::File (path).existsAsFile()) return;
        setFile ("layer" + juce::String (l + 1), path);
        set (layer (l, yOn), 1);
        selectLayer (l);
        studio.toast (juce::File (path).getFileNameWithoutExtension() + " is on layer " + juce::String (l + 1));
    }
    // a source dropped on a control: a slot of the matrix for it
    void route (int source, int param)
    {
        const auto& d = destinations();
        const auto at = std::find (d.begin(), d.end(), param);
        if (at == d.end()) return;
        const int dest = (int) (at - d.begin()) + 1;
        int free = -1;
        for (int s = 0; s < kSlots; ++s)
        {
            if ((int) value (slot (s, mSource)) == source && (int) value (slot (s, mDest)) == dest)
            {
                studio.toast (sourceName (source) + " already moves " + infoOf (param).name + ". Change how much in the Matrix");
                return;
            }
            if (free < 0 && ((int) value (slot (s, mSource)) == srcOff || (int) value (slot (s, mDest)) == 0)) free = s;
        }
        if (free < 0)
        {
            studio.toast ("All 32 matrix slots are in use: clear one in the Matrix first", true);
            return;
        }
        set (slot (free, mSource), (float) source);
        set (slot (free, mDest), (float) dest);
        set (slot (free, mAmount), 0.35f);
        studio.doc.endJoin();
        studio.toast (sourceName (source) + " now moves " + infoOf (param).name);
    }
    float modOn (int param) const
    {
        float sum = 0;
        for (int s = 0; s < kSlots; ++s)
        {
            const int d = (int) value (slot (s, mDest));
            if ((int) value (slot (s, mSource)) != srcOff && d > 0 && d <= (int) destinations().size() && destinations()[(size_t) d - 1] == param) sum += value (slot (s, mAmount));
        }
        return sum;
    }

    // ---- refreshing
    void refresh() override
    {
        const auto* c = channel();
        if (makeButton.isVisible() != (c == nullptr))
        {
            makeButton.setVisible (c == nullptr);
            resized();
        }
        channelButton.setButtonText (c != nullptr ? c->name : juce::String ("No channel yet"));
        soundsButton.setButtonText (soundName.isNotEmpty() ? soundName : juce::String ("Sounds"));
        {
            // every control from one look at the sound: the matrix summed once, not once a control
            std::vector<float> now ((size_t) kNumParams), moved ((size_t) kNumParams, 0.0f);
            const auto* ch = channel();
            for (int i = 0; i < kNumParams; ++i) now[(size_t) i] = ch != nullptr && i < (int) ch->inst.params.size() ? ch->inst.params[(size_t) i] : infoOf (i).def;
            const auto& d = destinations();
            for (int sl = 0; sl < kSlots; ++sl)
            {
                const int dest = (int) now[(size_t) slot (sl, mDest)];
                if ((int) now[(size_t) slot (sl, mSource)] != srcOff && dest > 0 && dest <= (int) d.size()) moved[(size_t) d[(size_t) dest - 1]] += now[(size_t) slot (sl, mAmount)];
            }
            for (auto* k : allCtls)
                k->show (now[(size_t) k->index], moved[(size_t) k->index], k->gate < 0 || now[(size_t) k->gate] > 0.5f);
        }
        for (auto& d : dests)
        {
            d->setButtonText (destName ((int) value (slot (d->slotIndex, mDest))));
            d->setAlpha ((int) value (slot (d->slotIndex, mSource)) != srcOff ? 1.0f : 0.42f);
        }
        for (int o = 0; o < kOscs; ++o)
            if (shownModes[(size_t) o] != (int) value (oscX (o, xMode)))
            {
                panels[0]->resized();      // other controls for the other mode
                break;
            }
        for (int e = 0; e < kEnvs; ++e)
            if (shownEnvModes[(size_t) e] != (value (kEnvMode0 + e) > 0.5f))
            {
                for (int k = 0; k < kEnvs; ++k) shownEnvModes[(size_t) k] = value (kEnvMode0 + k) > 0.5f;
                panels[3]->resized();
                break;
            }
        for (auto& r : onRefresh) r();
        browser->update();
        repaint();
        for (auto& p : panels)
            if (p->isVisible()) p->repaint();
    }
    void tick() override {}
    void timerCallback() override
    {
        // a file still loading shows when it arrives
        if (waveView != nullptr && panels[1]->isVisible() && waitingForWave) waveView->repaint();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 8);
        auto top = r.removeFromTop (34);
        const int unit = top.getWidth() / 9;
        if (makeButton.isVisible()) makeButton.setBounds (top.removeFromRight (std::min (230, unit * 2)).reduced (2));
        channelButton.setBounds (top.removeFromRight (std::min (170, unit * 3 / 2)).reduced (2));
        randomButton.setBounds (top.removeFromRight (std::min (90, unit)).reduced (2));
        top.removeFromLeft (std::min (190, unit * 2));      // the name
        prevButton.setBounds (top.removeFromLeft (30).reduced (2));
        nextButton.setBounds (top.removeFromRight (30).reduced (2));
        soundsButton.setBounds (top.reduced (2));
        r.removeFromTop (6);
        auto tabRow = r.removeFromTop (30);
        const int tw = std::min (110, tabRow.getWidth() / kTabs);
        for (auto& t : tabs) t->setBounds (tabRow.removeFromLeft (tw).reduced (2, 0));
        r.removeFromTop (6);
        auto keysArea = r.removeFromBottom (juce::jlimit (40, 70, r.getHeight() / 9));
        keyboard.setBounds (keysArea);
        r.removeFromBottom (4);
        auto macroRow = r.removeFromBottom (juce::jlimit (74, 96, r.getHeight() / 6));
        const int mw = macroRow.getWidth() / kMacros;
        for (int i = 0; i < kMacros; ++i)
        {
            auto m = macroRow.removeFromLeft (mw).reduced (4, 2);
            macroChips[(size_t) i]->setBounds (m.removeFromTop (18).reduced (10, 0));
            macros[(size_t) i]->setBounds (m);
        }
        r.removeFromBottom (6);
        for (auto& p : panels) p->setBounds (r);
    }
    void paint (juce::Graphics& g) override
    {
        auto head = getLocalBounds().reduced (14, 8).removeFromTop (34);
        head = head.removeFromLeft (std::min (190, head.getWidth() / 9 * 2));
        g.setColour (kRed());
        g.setFont (uiFont (22, true));
        g.drawFittedText ("SERRATED BLADE", head, juce::Justification::centredLeft, 1, 0.7f);
    }

    // ---- what the other parts ask
    int selectedLayer = 0, selectedLfo = 0;
    bool waitingForWave = false;
    void selectLayer (int l)
    {
        selectedLayer = juce::jlimit (0, kLayers - 1, l);
        for (int f = 0; f < kLayerFields; ++f)
            if (layerCtls[(size_t) f] != nullptr)
            {
                layerCtls[(size_t) f]->bind (layer (selectedLayer, f));
                layerCtls[(size_t) f]->gate = f == yOn ? -1 : layer (selectedLayer, yOn);
            }
        refresh();
        panels[1]->resized();
    }
    AssetPtr layerAsset (int l)
    {
        const auto path = fileOf ("layer" + juce::String (l + 1));
        if (path.isEmpty()) return {};
        auto a = studio.engine.assets.find (path, true);
        waitingForWave = a == nullptr;
        return a;
    }
    void layerMenu (int l)
    {
        juce::PopupMenu m;
        m.addItem (1, "Choose a file...");
        m.addItem (2, "Make a sound with the synth, and put it here");
        m.addItem (3, "Clear", fileOf ("layer" + juce::String (l + 1)).isNotEmpty());
        m.addItem (4, "Hear it alone (others off)");
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                         [this, l] (int r)
                         {
                             if (r == 1) chooseLayerFile (l);
                             if (r == 2) printSynth (l);
                             if (r == 3)
                             {
                                 setFile ("layer" + juce::String (l + 1), {});
                                 set (layer (l, yOn), 0);
                             }
                             if (r == 4)
                                 for (int k = 0; k < kLayers; ++k) set (layer (k, yOn), k == l ? 1.0f : 0.0f);
                         });
    }
    void chooseLayerFile (int l)
    {
        chooser = std::make_unique<juce::FileChooser> ("A sound for layer " + juce::String (l + 1), juce::File(), studio.engine.assets.wildcard());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, l] (const juce::FileChooser& fc)
                              {
                                  if (fc.getResult().existsAsFile()) loadLayer (l, fc.getResult().getFullPathName());
                              });
    }
    // what the oscillator's file button means depends on its mode: a table, a sample, a folder of samples
    void chooseOscFile (int o)
    {
        const int mode = (int) value (oscX (o, xMode));
        if (mode == modeMulti)
        {
            chooser = std::make_unique<juce::FileChooser> ("A folder of samples for oscillator " + letter (o), juce::File (fileOf ("multi" + letter (o))));
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [this, o] (const juce::FileChooser& fc)
                                  {
                                      const auto d = fc.getResult();
                                      if (! d.isDirectory()) return;
                                      const auto found = d.findChildFiles (juce::File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
                                      for (auto& f : found) studio.engine.assets.find (f.getFullPathName(), true);
                                      setText ("multi" + letter (o), d.getFullPathName(), {}, true);
                                      studio.toast (juce::String (found.size()) + " samples from " + d.getFileName() + " on oscillator " + letter (o)
                                                    + (found.isEmpty() ? juce::String (": none found there") : juce::String()));
                                  });
            return;
        }
        const bool sample = mode == modeGranular || mode == modeSpectral;
        chooser = std::make_unique<juce::FileChooser> (sample ? "A sound for oscillator " + letter (o) : juce::String ("A wavetable: a WAV of cycles 2048 samples long, or one cycle"), juce::File(),
                                                       studio.engine.assets.wildcard());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, o, sample] (const juce::FileChooser& fc)
                              {
                                  if (! fc.getResult().existsAsFile()) return;
                                  if (sample)
                                  {
                                      setFile ("sample" + letter (o), fc.getResult().getFullPathName());
                                      return;
                                  }
                                  setFile ("table" + letter (o), fc.getResult().getFullPathName());
                                  set (osc (o, oTable), (float) kTableFile);
                              });
    }
    void editTable (int o);
    std::array<int, kOscs> shownModes { -1, -1, -1 };
    std::array<bool, kEnvs> shownEnvModes {};
    static constexpr int kTabs = 9, kTablesTab = 6;
    TableEditor* tableEditor = nullptr;
    ClipEditor* clipEditor = nullptr;
    // the synth as it is now, one note, printed into a layer: the old way of making a rave stab
    void printSynth (int l)
    {
        const auto* c = channel();
        if (c == nullptr) return;
        auto params = c->inst.params;
        for (int k = 0; k < kLayers; ++k) params[(size_t) layer (k, yOn)] = 0;      // no layers inside the print
        auto dev = makeInstrument (DeviceKind::serrated);
        DeviceModel m = c->inst;
        m.params = params;
        dev->update (m, studio.engine.assets);
        const double rate = 48000;
        dev->prepare (rate, kMaxBlock);
        const int total = (int) (rate * 2.0);
        juce::AudioBuffer<float> out (2, total);
        out.clear();
        ProcessContext ctx;
        ctx.rate = rate;
        ctx.bpm = studio.doc.get().bpm;
        for (int at = 0; at < total; at += 480)
        {
            juce::AudioBuffer<float> part (out.getArrayOfWritePointers(), 2, at, std::min (480, total - at));
            juce::MidiBuffer midi;
            if (at == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 110), 0);
            if (at == (int) (rate * 0.7) / 480 * 480) midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            dev->process (part, midi, nullptr, ctx);
        }
        // trimmed where it has died away
        int end = total;
        while (end > 4800 && out.getMagnitude (end - 480, 480) < 1e-4f) end -= 480;
        const auto folder = studio.dataFolder.getChildFile ("Serrated Blade prints");
        folder.createDirectory();
        const auto file = folder.getNonexistentChildFile ((soundName.isNotEmpty() ? soundName : juce::String ("Print")).replaceCharacters ("\\/:*?\"<>|", "_________"), ".wav");
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (file), rate, 2, 24, {}, 0));
            if (w == nullptr) return;
            w->writeFromAudioSampleBuffer (out, 0, end);
        }
        loadLayer (l, file.getFullPathName());
    }

    std::vector<Ctl*> allCtls;
    std::vector<std::function<void()>> onRefresh;      // the editors, told the sound changed
    std::array<Ctl*, kLayerFields> layerCtls {};
    std::array<Ctl*, kLfoFields> lfoCtls {};
    std::vector<std::unique_ptr<DestButton>> dests;
    WaveView* waveView = nullptr;
    std::unique_ptr<Browser> browser;
    juce::String destName (int d) const { return d <= 0 || d > (int) destinations().size() ? juce::String ("Off") : juce::String (infoOf (destinations()[(size_t) d - 1]).name); }
    std::unique_ptr<juce::FileChooser> chooser;

private:
    Id chosen = 0;
    juce::String soundName;
    int soundIndex = -1;
    juce::TextButton prevButton { "<" }, nextButton { ">" }, soundsButton { "Sounds" }, randomButton { "Random" }, channelButton, makeButton { "Start a Serrated Blade" };
    std::vector<std::unique_ptr<juce::TextButton>> tabs;
    std::vector<std::unique_ptr<Panel>> panels;
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<std::unique_ptr<Ctl>> macros;
    std::vector<std::unique_ptr<Chip>> macroChips;
    juce::MidiKeyboardState keys;
    juce::MidiKeyboardComponent keyboard { keys, juce::MidiKeyboardComponent::horizontalKeyboard };

    void showTab (int i)
    {
        for (int k = 0; k < (int) panels.size(); ++k) panels[(size_t) k]->setVisible (k == i);
        refresh();
    }
    Ctl* ctl (Panel& p, int param, const juce::String& label = {})
    {
        auto c = std::make_unique<Ctl> (*this, param, label);
        auto* raw = c.get();
        p.addAndMakeVisible (*c);
        allCtls.push_back (raw);
        owned.push_back (std::move (c));
        return raw;
    }
    template <typename T>
    T* own (Panel& p, std::unique_ptr<T> c)
    {
        auto* raw = c.get();
        p.addAndMakeVisible (*c);
        owned.push_back (std::move (c));
        return raw;
    }
    Panel& panel()
    {
        panels.push_back (std::make_unique<Panel>());
        return *panels.back();
    }
    // a part's controls dim while the part is off
    static void gateAll (const std::vector<Ctl*>& cs, int onParam)
    {
        for (auto* c : cs)
            if (c != nullptr && c->index != onParam) c->gate = onParam;
    }
    // controls in a row, each as wide as the others
    static float weight (const Ctl* c)
    {
        const auto curve = infoOf (c->index).curve;
        return curve == ParamInfo::Curve::choice ? 1.7f : curve == ParamInfo::Curve::toggle ? 1.0f : 1.0f;
    }
    static void row (juce::Rectangle<int> r, const std::vector<Ctl*>& cs)
    {
        if (cs.empty()) return;
        float total = 0;
        for (auto* c : cs) total += weight (c);
        const float unit = (float) r.getWidth() / total;
        float x = (float) r.getX();
        for (auto* c : cs)
        {
            const float w = unit * weight (c);
            c->setBounds (juce::Rectangle<float> (x, (float) r.getY(), w, (float) r.getHeight()).toNearestInt());
            x += w;
        }
    }
    static void grid (juce::Rectangle<int> r, const std::vector<Ctl*>& cs, int cols, int h)
    {
        const int w = r.getWidth() / std::max (1, cols);
        for (int i = 0; i < (int) cs.size(); ++i) cs[(size_t) i]->setBounds (r.getX() + (i % cols) * w, r.getY() + (i / cols) * h, w, h);
    }

    // ---- Synth
    void buildSynth()
    {
        auto& p = panel();
        struct Osc
        {
            Ctl *on, *mode, *table, *warp, *route;
            std::vector<Ctl*> common, wave, grain, spectral, multi;
            TableView* view;
            juce::TextButton *file, *edit;
        };
        auto oscs = std::make_shared<std::vector<Osc>>();
        using Pairs = std::initializer_list<std::pair<int, const char*>>;
        for (int o = 0; o < kOscs; ++o)
        {
            Osc x;
            x.on = ctl (p, osc (o, oOn), "Osc " + letter (o));
            x.mode = ctl (p, oscX (o, xMode), "Mode");
            x.table = ctl (p, osc (o, oTable), "Table");
            x.warp = ctl (p, osc (o, oWarp), "Warp");
            x.route = ctl (p, osc (o, oRoute), "Goes to");
            for (auto [f, n] : Pairs { { oPos, "Position" }, { oLevel, "Level" }, { oPan, "Pan" }, { oOct, "Octave" }, { oSemi, "Semi" }, { oFine, "Fine" } })
                x.common.push_back (ctl (p, osc (o, f), n));
            for (auto [f, n] : Pairs { { oWarpAmt, "Warp" }, { oUnison, "Unison" }, { oDetune, "Detune" }, { oBlend, "Blend" }, { oWidth, "Width" }, { oPhase, "Phase" }, { oRand, "Random" } })
                x.wave.push_back (ctl (p, osc (o, f), n));
            for (auto [f, n] : Pairs { { xGrainSize, "Grain size" }, { xGrainDensity, "Grains" }, { xGrainSpray, "Spray" }, { xGrainPitch, "Pitch spread" },
                                       { xGrainShape, "Shape" }, { xGrainSpeed, "Scan speed" }, { xGrainSpread, "Stereo" } })
                x.grain.push_back (ctl (p, oscX (o, f), n));
            for (auto [f, n] : Pairs { { xSpecShift, "Shift" }, { xSpecStretch, "Stretch" }, { xSpecLow, "Low cut" }, { xSpecHigh, "High cut" },
                                       { xSpecOddEven, "Odd/even" }, { xSpecSmear, "Smear" }, { xSpecTilt, "Tilt" }, { xSpecPhase, "Scatter" } })
                x.spectral.push_back (ctl (p, oscX (o, f), n));
            x.multi.push_back (ctl (p, oscX (o, xMultiLoop), "Loop"));
            for (auto [f, n] : Pairs { { oUnison, "Unison" }, { oDetune, "Detune" }, { oBlend, "Blend" }, { oWidth, "Width" } })
                x.multi.push_back (ctl (p, osc (o, f), n));
            x.view = own (p, std::make_unique<TableView> (*this, o));
            auto b = std::make_unique<juce::TextButton> ("Use a file...");
            b->onClick = [this, o] { chooseOscFile (o); };
            x.file = own (p, std::move (b));
            auto e = std::make_unique<juce::TextButton> ("Edit");
            e->setTooltip ("Opens this oscillator's table in the table editor, to draw your own");
            e->onClick = [this, o] { editTable (o); };
            x.edit = own (p, std::move (e));
            for (auto* set : { &x.common, &x.wave, &x.grain, &x.spectral, &x.multi }) gateAll (*set, osc (o, oOn));
            gateAll ({ x.mode, x.table, x.warp, x.route }, osc (o, oOn));
            oscs->push_back (x);
        }
        std::vector<Ctl*> sub { ctl (p, kSub + sOn, "Sub"), ctl (p, kSub + sShape, "Shape"), ctl (p, kSub + sOct, "Octave"), ctl (p, kSub + sLevel, "Level"),
                                ctl (p, kSub + sPan, "Pan"), ctl (p, kSub + sRoute, "Goes to") };
        std::vector<Ctl*> noise { ctl (p, kNoise + nOn, "Noise"), ctl (p, kNoise + nType, "Type"), ctl (p, kNoise + nLevel, "Level"), ctl (p, kNoise + nColour, "Colour"),
                                  ctl (p, kNoise + nPan, "Pan"), ctl (p, kNoise + nRoute, "Goes to") };
        gateAll (sub, kSub + sOn);
        gateAll (noise, kNoise + nOn);
        auto areas = std::make_shared<std::vector<juce::Rectangle<int>>>();
        p.lay = [this, &p, oscs, sub, noise, areas]
        {
            areas->clear();
            auto r = p.getLocalBounds();
            auto low = r.removeFromBottom (std::min (100, r.getHeight() / 5));
            r.removeFromBottom (6);
            const int w = r.getWidth() / kOscs;
            for (int o = 0; o < kOscs; ++o)
            {
                auto& x = (*oscs)[(size_t) o];
                const int mode = juce::jlimit (0, kNumOscModes - 1, (int) value (oscX (o, xMode)));
                shownModes[(size_t) o] = mode;
                auto a = r.removeFromLeft (w).reduced (3, 0);
                areas->push_back (a);
                auto in = a.reduced (10, 8);
                auto head = in.removeFromTop (28);
                x.on->setBounds (head.removeFromLeft (84));
                x.edit->setBounds (head.removeFromRight (52).reduced (0, 2));
                x.file->setBounds (head.removeFromRight (std::min (110, head.getWidth() / 2)).reduced (2, 2));
                static const char* fileText[] = { "Use a file...", "Sample...", "Sample...", "Folder..." };
                static const char* fileTip[] = { "A WAV of your own as this oscillator's table: cycles of 2048 samples, or one cycle",
                                                 "A sound to make grains from. With none, the grains come from the table",
                                                 "A sound whose colour becomes the tone. With none, the table is used",
                                                 "A folder of samples, one a key or a few: notes in their names (Piano C3.wav) put each where it belongs" };
                x.file->setButtonText (fileText[mode]);
                x.file->setTooltip (fileTip[mode]);
                x.edit->setVisible (mode == modeTable || mode == modeSpectral);
                // the lists two to a row, wide enough to read
                auto pick = in.removeFromTop (44);
                x.mode->setBounds (pick.removeFromLeft (pick.getWidth() / 2));
                x.route->setBounds (pick);
                x.table->setVisible (mode != modeMulti);
                x.warp->setVisible (mode == modeTable);
                if (mode != modeMulti)
                {
                    auto second = in.removeFromTop (44);
                    x.table->setBounds (second.removeFromLeft (second.getWidth() / 2));
                    if (mode == modeTable) x.warp->setBounds (second);
                }
                std::vector<Ctl*> knobs = x.common;
                const auto& extra = mode == modeGranular ? x.grain : mode == modeSpectral ? x.spectral : mode == modeMulti ? x.multi : x.wave;
                for (auto* set : { &x.wave, &x.grain, &x.spectral, &x.multi })
                    for (auto* c : *set) c->setVisible (false);
                for (auto* c : extra) c->setVisible (true), knobs.push_back (c);
                // as many knobs to a row as keeps them a good size; the table takes what is left
                const int knobH = 62, cols = in.getHeight() - 2 * knobH >= 50 ? std::min (7, std::max (4, in.getWidth() / 52)) : (int) knobs.size();
                const int rows = ((int) knobs.size() + cols - 1) / cols;
                x.view->setBounds (in.removeFromTop (std::max (36, in.getHeight() - rows * knobH)).reduced (0, 4));
                grid (in, knobs, cols, std::max (40, in.getHeight() / rows));
            }
            const int half = low.getWidth() / 2;
            auto s = low.removeFromLeft (half).reduced (3, 0);
            areas->push_back (s);
            row (s.reduced (8, 4), sub);
            auto n = low.reduced (3, 0);
            areas->push_back (n);
            row (n.reduced (8, 4), noise);
        };
        p.draw = [areas] (juce::Graphics& g)
        {
            for (int i = 0; i < (int) areas->size(); ++i) box (g, (*areas)[(size_t) i], {}, kRed());
        };
    }

    // ---- Rave: the generator
    void buildRave()
    {
        auto& p = panel();
        browser = std::make_unique<Browser> (*this);
        p.addAndMakeVisible (*browser);
        auto* list = own (p, std::make_unique<LayerList> (*this));
        waveView = own (p, std::make_unique<WaveView> (*this));
        // the selected layer, in four parts as on the old generator: sound, loudness, pitch, special
        const int fields[] = { yLevel, yPan, ySemi, yFine, yChannel, yLow, yHigh, yRoute, yA, yD, yS, yR, yPitchEnv, yPA, yPD, yPS, yPR,
                               yReverse, yLoop, yDirty, yBits, yExpand, yExpandAmt, yStart, yLoopStart, yLoopEnd };
        const char* labels[] = { "Volume", "Pan", "Tune", "Fine", "Channel", "Lowest", "Highest", "Goes to", "Attack", "Decay", "Sustain", "Release",
                                 "Amount", "Attack", "Decay", "Sustain", "Release", "Reverse", "Loop", "Dirt", "Bits", "Stretch", "Amount", "Start",
                                 "Loop in", "Loop out" };
        for (int i = 0; i < 26; ++i) layerCtls[(size_t) fields[i]] = ctl (p, layer (0, fields[i]), labels[i]);
        layerCtls[yOn] = ctl (p, layer (0, yOn), "Layer on");
        for (int f = 0; f < kLayerFields; ++f)
            if (f != yOn && layerCtls[(size_t) f] != nullptr) layerCtls[(size_t) f]->gate = layer (0, yOn);
        std::vector<Ctl*> delayCtls { ctl (p, kDelay0 + dOn, "Delay"), ctl (p, kDelay0 + dSync, "In time"), ctl (p, kDelay0 + dPong, "Ping pong"),
                                      ctl (p, kDelay0 + dBeats, "Time"), ctl (p, kDelay0 + dTime, "Time"), ctl (p, kDelay0 + dFeedback, "Feedback"),
                                      ctl (p, kDelay0 + dVolume, "Volume"), ctl (p, kDelay0 + dSpread, "Spread") };
        auto* kit = own (p, std::make_unique<juce::TextButton> ("Random kit"));
        kit->setTooltip ("Fills empty layers with sounds from your library that sound like rave stabs");
        kit->onClick = [this] { randomKit(); };
        auto* print = own (p, std::make_unique<juce::TextButton> ("Synth to layer"));
        print->setTooltip ("Plays the synth once and puts the sound on the selected layer, to play like a sample");
        print->onClick = [this] { printSynth (selectedLayer); };
        auto areas = std::make_shared<std::vector<juce::Rectangle<int>>>();
        auto get = [this] (int f) { return layerCtls[(size_t) f]; };
        auto groups = std::make_shared<std::vector<std::pair<juce::Rectangle<int>, juce::String>>>();
        gateAll (delayCtls, kDelay0 + dOn);
        p.lay = [this, &p, list, delayCtls, kit, print, areas, get, groups]
        {
            areas->clear();
            auto r = p.getLocalBounds();
            auto left = r.removeFromLeft (std::min (260, r.getWidth() / 4));
            browser->setBounds (left.reduced (3));
            r.removeFromLeft (4);
            auto mid = r.removeFromLeft (std::min (230, r.getWidth() / 3));
            areas->push_back (mid);
            auto m = mid.reduced (8);
            m.removeFromTop (20);
            auto buttons = m.removeFromBottom (30);
            kit->setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).reduced (2, 0));
            print->setBounds (buttons.reduced (2, 0));
            m.removeFromBottom (4);
            list->setBounds (m);
            r.removeFromLeft (4);
            auto wave = r.removeFromTop (r.getHeight() / 3);
            areas->push_back (wave);
            auto w = wave.reduced (8);
            auto wtop = w.removeFromTop (26);
            get (yOn)->setBounds (wtop.removeFromLeft (110));
            waveView->setBounds (w);
            r.removeFromTop (4);
            auto del = r.removeFromBottom (96);
            areas->push_back (del);
            row (del.reduced (8, 4).withTrimmedTop (14), delayCtls);
            r.removeFromBottom (4);
            areas->push_back (r);
            // the layer in six small groups, two to a row, each with its name
            auto d = r.reduced (8);
            d.removeFromTop (20);
            groups->clear();
            const int h = d.getHeight() / 3;
            const auto pair = [&] (juce::Rectangle<int> band, const char* a, std::vector<Ctl*> ca, const char* b, std::vector<Ctl*> cb)
            {
                const float total = (float) (ca.size() + cb.size());
                auto left = band.removeFromLeft (juce::roundToInt ((float) band.getWidth() * (float) ca.size() / total));
                for (auto [area, name, cs] : { std::tuple { left, a, ca }, std::tuple { band, b, cb } })
                {
                    auto in = area.reduced (4, 0);
                    groups->push_back ({ in.removeFromTop (14), name });
                    row (in, cs);
                }
            };
            pair (d.removeFromTop (h), "Sound", { get (yLevel), get (yPan), get (ySemi), get (yFine), get (yRoute) }, "Keys",
                  { get (yChannel), get (yLow), get (yHigh) });
            pair (d.removeFromTop (h), "Volume", { get (yA), get (yD), get (yS), get (yR) }, "Pitch", { get (yPitchEnv), get (yPA), get (yPD), get (yPS), get (yPR) });
            pair (d, "Playing", { get (yStart), get (yReverse), get (yLoop), get (yLoopStart), get (yLoopEnd) }, "Old sampler",
                  { get (yDirty), get (yBits), get (yExpand), get (yExpandAmt) });
        };
        p.draw = [this, areas, groups] (juce::Graphics& g)
        {
            const char* titles[] = { "Layers", "", "Rave delay", "" };
            for (int i = 0; i < (int) areas->size(); ++i) box (g, (*areas)[(size_t) i], titles[std::min (3, i)], kRave());
            g.setFont (uiFont (11.5f, true));
            for (auto& [r, name] : *groups)
            {
                g.setColour (kRave().withAlpha (0.75f));
                g.drawText (name.toUpperCase(), r, juce::Justification::centredLeft);
                g.setColour (kRave().withAlpha (0.18f));
                g.drawHorizontalLine (r.getCentreY(), (float) r.getX() + juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), name.toUpperCase()) + 8, (float) r.getRight());
            }
            if (areas->size() >= 4)
            {
                auto t = (*areas)[3].reduced (12, 6).removeFromTop (16);
                g.setColour (kRave());
                g.setFont (uiFont (13, true));
                g.drawText ("LAYER " + juce::String (selectedLayer + 1) + "   " + juce::File (fileOf ("layer" + juce::String (selectedLayer + 1))).getFileNameWithoutExtension(), t,
                            juce::Justification::centredLeft);
            }
        };
    }

    // ---- Filters
    void buildFilters()
    {
        auto& p = panel();
        std::vector<std::vector<Ctl*>> f (kFilters);
        std::vector<Ctl*> heads;
        for (int i = 0; i < kFilters; ++i)
        {
            heads.push_back (ctl (p, filter (i, fOn), "Filter " + juce::String (i + 1)));
            heads.push_back (ctl (p, filter (i, fType), "Type"));
            for (auto [k, n] : std::initializer_list<std::pair<int, const char*>> { { fCutoff, "Cutoff" }, { fRes, "Resonance" }, { fDrive, "Drive" }, { fKey, "Key follow" }, { fMix, "Mix" } })
                f[(size_t) i].push_back (ctl (p, filter (i, k), n));
            gateAll (f[(size_t) i], filter (i, fOn));
            gateAll ({ heads.back() }, filter (i, fOn));
        }
        auto* mode = ctl (p, kFilterMode, "The two filters");
        auto areas = std::make_shared<std::vector<juce::Rectangle<int>>>();
        p.lay = [&p, f, heads, mode, areas]
        {
            areas->clear();
            auto r = p.getLocalBounds();
            mode->setBounds (r.removeFromTop (46).withWidth (260));
            r.removeFromTop (6);
            const int w = r.getWidth() / kFilters;
            for (int i = 0; i < kFilters; ++i)
            {
                auto a = r.removeFromLeft (w).reduced (3, 0);
                areas->push_back (a);
                auto in = a.reduced (12, 10);
                auto head = in.removeFromTop (46);
                heads[(size_t) i * 2]->setBounds (head.removeFromLeft (110));
                heads[(size_t) i * 2 + 1]->setBounds (head.removeFromLeft (200));
                in.removeFromTop (in.getHeight() / 2);      // the curve
                row (in.reduced (0, 4), f[(size_t) i]);
            }
        };
        p.draw = [this, areas] (juce::Graphics& g)
        {
            for (int i = 0; i < (int) areas->size(); ++i)
            {
                const auto a = (*areas)[(size_t) i];
                box (g, a, {}, kSteel());
                auto curve = a.reduced (12, 10).withTrimmedTop (50);
                curve = curve.removeFromTop (curve.getHeight() / 2).reduced (4);
                drawCurve (g, curve, i);
            }
        };
    }
    void drawCurve (juce::Graphics& g, juce::Rectangle<int> r, int f) const
    {
        g.setColour (col::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.toFloat(), 6);
        const bool on = value (filter (f, fOn)) > 0.5f;
        const int type = (int) value (filter (f, fType));
        const double fc = value (filter (f, fCutoff)), q = 0.6 + value (filter (f, fRes)) * 6;
        Biquad b;
        switch (type)
        {
            case ftHigh12:
            case ftHigh24: b.highPass (fc, q, 48000); break;
            case ftBand:
            case ftVowel: b.bell (fc, q, 18, 48000); break;
            case ftNotch: b.bell (fc, q, -30, 48000); break;
            case ftPeak: b.bell (fc, q, 12, 48000); break;
            default: b.lowPass (fc, q, 48000);
        }
        juce::Path p;
        for (int x = 0; x <= r.getWidth(); x += 2)
        {
            const double hz = 20 * std::pow (1000.0, (double) x / r.getWidth());
            const std::complex<double> z = std::polar (1.0, -juce::MathConstants<double>::twoPi * hz / 48000);
            const auto h = (b.b0 + b.b1 * z + b.b2 * z * z) / (1.0 + b.a1 * z + b.a2 * z * z);
            double db = 20 * std::log10 (std::max (1e-6, std::abs (h)));
            if (type == ftLow24 || type == ftHigh24) db *= 2;
            if (type == ftBand) db -= 18;
            if (type == ftCombPlus || type == ftCombMinus) db = 6 * std::cos (juce::MathConstants<double>::twoPi * hz / fc + (type == ftCombMinus ? juce::MathConstants<double>::pi : 0));
            const float y = (float) r.getCentreY() - (float) juce::jlimit (-36.0, 24.0, db) / 36.0f * (float) r.getHeight() * 0.45f;
            x == 0 ? p.startNewSubPath ((float) r.getX(), y) : p.lineTo ((float) (r.getX() + x), y);
        }
        g.setColour (on ? kSteel() : col::textSoft.withAlpha (0.4f));
        g.strokePath (p, juce::PathStrokeType (2));
        g.setFont (uiFont (12));
        g.setColour (col::textSoft);
        g.drawText (juce::StringArray::fromTokens (kFilterNames, "|", "")[type], r.reduced (8, 4), juce::Justification::topRight);
    }

    // ---- Mod: envelopes, LFOs and the sources to drag
    void buildMod()
    {
        auto& p = panel();
        std::vector<std::vector<Ctl*>> envs (kEnvs);
        std::vector<ShapeEditor*> envPics;
        std::vector<juce::TextButton*> envModes;
        for (int e = 0; e < kEnvs; ++e)
        {
            for (auto [k, n] : std::initializer_list<std::pair<int, const char*>> { { eAttack, "Attack" }, { eHold, "Hold" }, { eDecay, "Decay" }, { eSustain, "Sustain" },
                                                                                   { eRelease, "Release" }, { eCurve, "Curve" } })
                envs[(size_t) e].push_back (ctl (p, env (e, k), n));
            auto* pic = own (p, std::make_unique<ShapeEditor> (*this, true, e));
            envPics.push_back (pic);
            // knobs or drawn: one small button in the corner
            auto* b = own (p, std::make_unique<juce::TextButton> ("Knobs"));
            b->setTitle ("Env " + juce::String (e + 1) + " shape");
            b->setTooltip ("Made by its knobs, or drawn by hand: click to change");
            b->onClick = [this, e, pic]
            {
                if (value (kEnvMode0 + e) > 0.5f)
                {
                    set (kEnvMode0 + e, 0);
                    studio.doc.endJoin();
                    return;
                }
                if (parseShape (fileOf ("envDraw" + juce::String (e + 1))).points.size() < 2) pic->store (pic->shape());      // its knobs' shape, to start from
                set (kEnvMode0 + e, 1);
                studio.doc.endJoin();
            };
            envModes.push_back (b);
        }
        onRefresh.push_back ([this, envModes]
                             {
                                 for (int e = 0; e < kEnvs; ++e) envModes[(size_t) e]->setButtonText (value (kEnvMode0 + e) > 0.5f ? "Drawn" : "Knobs");
                             });
        auto* lfoPic = own (p, std::make_unique<ShapeEditor> (*this, false, 0));
        const char* lfoLabels[] = { "Shape", "Rate", "In time", "Mode", "Phase", "Smooth", "Rise" };
        for (int k = 0; k < kLfoFields; ++k) lfoCtls[(size_t) k] = ctl (p, lfo (0, k), lfoLabels[k]);
        std::vector<Chip*> chips;
        for (int e = 0; e < kEnvs; ++e) chips.push_back (own (p, std::make_unique<Chip> (srcEnv1 + e, col::themed (0xffffb020))));
        for (int l = 0; l < kLfos; ++l) chips.push_back (own (p, std::make_unique<Chip> (srcLfo1 + l, kMod())));
        for (int s : { (int) srcVelocity, (int) srcNote, (int) srcModWheel, (int) srcAftertouch, (int) srcBend, (int) srcSlide, (int) srcNotePressure, (int) srcRandom })
            chips.push_back (own (p, std::make_unique<Chip> (s, kSteel())));
        std::vector<juce::TextButton*> lfoTabs;
        for (int l = 0; l < kLfos; ++l)
        {
            auto* b = own (p, std::make_unique<juce::TextButton> ("LFO " + juce::String (l + 1)));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (42);
            b->onClick = [this, l]
            {
                selectedLfo = l;
                for (int k = 0; k < kLfoFields; ++k) lfoCtls[(size_t) k]->bind (lfo (l, k));
                refresh();
            };
            lfoTabs.push_back (b);
        }
        lfoTabs[0]->setToggleState (true, juce::dontSendNotification);
        auto areas = std::make_shared<std::vector<juce::Rectangle<int>>>();
        p.lay = [this, &p, envs, chips, lfoTabs, areas, envPics, lfoPic, envModes]
        {
            areas->clear();
            auto r = p.getLocalBounds();
            auto chipRow = r.removeFromTop (26);
            const int cw = chipRow.getWidth() / (int) chips.size();
            for (auto* c : chips) c->setBounds (chipRow.removeFromLeft (cw).reduced (2, 0));
            r.removeFromTop (6);
            auto envArea = r.removeFromTop (r.getHeight() / 2);
            const int ew = envArea.getWidth() / kEnvs;
            for (int e = 0; e < kEnvs; ++e)
            {
                auto a = envArea.removeFromLeft (ew).reduced (3, 0);
                areas->push_back (a);
                envModes[(size_t) e]->setBounds (a.reduced (8, 6).removeFromTop (20).removeFromRight (64));
                auto in = a.reduced (8, 6).withTrimmedTop (22);
                // drawn, its knobs do nothing: the picture takes the room
                const bool drawnEnv = value (kEnvMode0 + e) > 0.5f;
                for (auto* c : envs[(size_t) e]) c->setVisible (! drawnEnv);
                if (drawnEnv)
                {
                    envPics[(size_t) e]->setBounds (in.reduced (2));
                    continue;
                }
                envPics[(size_t) e]->setBounds (in.removeFromTop (in.getHeight() * 2 / 5 - 4).reduced (2));
                in.removeFromTop (4);
                grid (in, envs[(size_t) e], 3, in.getHeight() / 2);
            }
            r.removeFromTop (6);
            areas->push_back (r);
            auto in = r.reduced (8, 6);
            auto tabsRow = in.removeFromTop (26);
            const int tw = tabsRow.getWidth() / kLfos;
            for (auto* b : lfoTabs) b->setBounds (tabsRow.removeFromLeft (tw).reduced (2, 0));
            in.removeFromTop (4);
            lfoPic->setBounds (in.removeFromLeft (in.getWidth() / 3).reduced (6));
            std::vector<Ctl*> l;
            for (auto* c : lfoCtls) l.push_back (c);
            grid (in, l, 4, in.getHeight() / 2);
        };
        p.draw = [areas] (juce::Graphics& g)
        {
            for (int i = 0; i < (int) areas->size(); ++i)
            {
                const auto a = (*areas)[(size_t) i];
                if (i < kEnvs)
                    box (g, a, "Env " + juce::String (i + 1) + (i == 0 ? "  (volume)" : ""), col::themed (0xffffb020));
                else
                    box (g, a, {}, kMod());
            }
        };
    }
    void drawEnv (juce::Graphics& g, juce::Rectangle<int> r, int e) const
    {
        g.setColour (col::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.toFloat(), 5);
        const float a = value (env (e, eAttack)), h = value (env (e, eHold)), d = value (env (e, eDecay)), s = value (env (e, eSustain)), rl = value (env (e, eRelease));
        const float total = a + h + d + rl + 400;
        const auto X = [&] (float ms) { return (float) r.getX() + 4 + ms / total * (float) (r.getWidth() - 8); };
        const auto Y = [&] (float lv) { return (float) r.getBottom() - 4 - lv * (float) (r.getHeight() - 8); };
        juce::Path p;
        p.startNewSubPath (X (0), Y (0));
        p.lineTo (X (a), Y (1));
        p.lineTo (X (a + h), Y (1));
        p.quadraticTo (X (a + h + d * 0.2f), Y (s + (1 - s) * 0.2f), X (a + h + d), Y (s));
        p.lineTo (X (a + h + d + 400), Y (s));
        p.quadraticTo (X (a + h + d + 400 + rl * 0.2f), Y (s * 0.2f), X (total), Y (0));
        g.setColour (col::themed (0xffffb020));
        g.strokePath (p, juce::PathStrokeType (2));
    }
    void drawLfo (juce::Graphics& g, juce::Rectangle<int> r) const
    {
        g.setColour (col::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.toFloat(), 5);
        const int shape = (int) value (lfo (selectedLfo, lShape));
        juce::Path p;
        for (int x = 0; x <= r.getWidth(); ++x)
        {
            const float ph = std::fmod ((float) x / (float) r.getWidth() * 2 + value (lfo (selectedLfo, lPhase)), 1.0f);
            float v;
            switch (shape)
            {
                case 0: v = 0.5f + 0.5f * std::sin (juce::MathConstants<float>::twoPi * ph); break;
                case 1: v = ph < 0.5f ? ph * 2 : 2 - ph * 2; break;
                case 2: v = ph; break;
                case 3: v = 1 - ph; break;
                case 4: v = ph < 0.5f ? 1.0f : 0.0f; break;
                case 5: v = juce::Random ((juce::int64) (x * 2 / std::max (1, r.getWidth() / 8))).nextFloat(); break;
                case 6: v = 0.5f + 0.35f * std::sin ((float) x * 0.05f) * std::cos ((float) x * 0.013f); break;
                case 7: v = std::abs (std::sin (juce::MathConstants<float>::pi * ph)); break;
                default: v = std::floor (ph * 8) / 7.0f;
            }
            const float y = (float) r.getBottom() - 4 - v * (float) (r.getHeight() - 8);
            x == 0 ? p.startNewSubPath ((float) r.getX(), y) : p.lineTo ((float) (r.getX() + x), y);
        }
        g.setColour (kMod());
        g.strokePath (p, juce::PathStrokeType (2));
    }

    // ---- Matrix
    void buildMatrix()
    {
        auto& p = panel();
        auto view = std::make_unique<juce::Viewport>();
        auto inner = std::make_unique<Panel>();
        auto* in = inner.get();
        struct Row
        {
            Ctl *src, *amt, *aux;
            DestButton* dest;
            juce::TextButton* clear;
        };
        auto rows = std::make_shared<std::vector<Row>>();
        for (int s = 0; s < kSlots; ++s)
        {
            Row x;
            x.src = ctl (*in, slot (s, mSource), "From");
            x.amt = ctl (*in, slot (s, mAmount), "Amount");
            x.aux = ctl (*in, slot (s, mAux), "Times");
            gateAll ({ x.amt, x.aux }, slot (s, mSource));
            auto d = std::make_unique<DestButton> (*this, s);
            x.dest = d.get();
            in->addAndMakeVisible (*d);
            dests.push_back (std::move (d));
            x.clear = own (*in, std::make_unique<juce::TextButton> ("x"));
            x.clear->setTooltip ("Clear this slot");
            x.clear->onClick = [this, s]
            {
                set (slot (s, mSource), 0);
                set (slot (s, mDest), 0);
                set (slot (s, mAmount), 0);
                set (slot (s, mAux), 0);
                studio.doc.endJoin();
            };
            rows->push_back (x);
        }
        static constexpr int rowH = 64;
        auto toLabels = std::make_shared<std::vector<juce::Rectangle<int>>>();
        in->lay = [in, rows, toLabels]
        {
            toLabels->clear();
            auto r = in->getLocalBounds();
            for (auto& x : *rows)
            {
                auto a = r.removeFromTop (rowH).reduced (4, 2);
                a.removeFromLeft (28);      // the slot's number
                x.clear->setBounds (a.removeFromRight (30).withSizeKeepingCentre (26, 26));
                x.src->setBounds (a.removeFromLeft (a.getWidth() / 4));
                auto d = a.removeFromLeft (a.getWidth() * 2 / 5).reduced (2, 0);
                toLabels->push_back (d.withHeight (16));
                x.dest->setBounds (d.withTrimmedTop (16).removeFromTop (26));
                x.amt->setBounds (a.removeFromLeft (a.getWidth() / 2));
                x.aux->setBounds (a);
            }
        };
        in->draw = [this, in, toLabels] (juce::Graphics& g)
        {
            for (int s = 0; s < kSlots; ++s)
            {
                const bool used = (int) value (slot (s, mSource)) != srcOff && (int) value (slot (s, mDest)) > 0;
                g.setColour (col::white.withAlpha (s % 2 == 0 ? 0.03f : 0.0f));
                g.fillRect (0, s * rowH, in->getWidth(), rowH);
                g.setColour (used ? kMod() : col::textSoft.withAlpha (0.6f));
                g.setFont (uiFont (14, true));
                g.drawText (juce::String (s + 1), juce::Rectangle<int> (4, s * rowH, 26, rowH), juce::Justification::centred);
                if (s < (int) toLabels->size())
                {
                    g.setColour (col::textSoft);
                    g.setFont (uiFont (12, true));
                    g.drawText ("To", (*toLabels)[(size_t) s], juce::Justification::centredLeft);
                }
            }
        };
        auto* v = own (p, std::move (view));
        owned.push_back (std::move (inner));
        v->setViewedComponent (in, false);
        v->setScrollBarsShown (true, false);
        p.lay = [&p, v, in]
        {
            v->setBounds (p.getLocalBounds().withTrimmedTop (20));
            in->setSize (v->getWidth() - 12, kSlots * rowH);
        };
        p.draw = [] (juce::Graphics& g)
        {
            g.setColour (col::textSoft);
            g.setFont (uiFont (13));
            g.drawText ("Each slot: a source moves a control by an amount, times a second source if you like. Or drag a source onto any knob.", 4, 0, 1200, 18,
                        juce::Justification::centredLeft);
        };
    }

    // ---- Clips: the sequencer
    void buildClips()
    {
        auto& p = panel();
        std::vector<Ctl*> top { ctl (p, kSeq0 + qOn, "Clips"), ctl (p, kSeq0 + qMode, "They play"), ctl (p, kSeq0 + qTranspose, "Keys move it") };
        gateAll (top, kSeq0 + qOn);
        std::vector<juce::TextButton*> picks;
        for (int c = 0; c < kClips; ++c)
        {
            auto* b = own (p, std::make_unique<juce::TextButton> ("Clip " + juce::String (c + 1)));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (43);
            b->setTooltip ("Work on clip " + juce::String (c + 1) + ", and play it");
            b->onClick = [this, c]
            {
                set (kSeq0 + qClip, (float) c);
                studio.doc.endJoin();
            };
            picks.push_back (b);
        }
        auto* length = own (p, std::make_unique<juce::ComboBox> ("Clip length"));
        length->setTitle ("Clip length");
        for (int k = 0; k < 4; ++k) length->addItem (juce::String (1 << k) + (k == 0 ? " bar" : " bars"), k + 1);
        length->onChange = [this, length]
        {
            auto c = clipEditor->clip();
            c.beats = 4.0 * (1 << (length->getSelectedId() - 1));
            std::erase_if (c.notes, [&] (const ClipNote& n) { return n.start >= c.beats; });
            clipEditor->store (c);
            studio.doc.endJoin();
        };
        auto* snapBox = own (p, std::make_unique<juce::ComboBox> ("Snap"));
        snapBox->setTitle ("Snap notes to");
        snapBox->addItem ("1/4", 1);
        snapBox->addItem ("1/8", 2);
        snapBox->addItem ("1/16", 3);
        snapBox->addItem ("1/32", 4);
        snapBox->setSelectedId (3, juce::dontSendNotification);
        auto* clear = own (p, std::make_unique<juce::TextButton> ("Clear clip"));
        clear->onClick = [this]
        {
            auto c = clipEditor->clip();
            c.notes.clear();
            clipEditor->store (c);
            studio.doc.endJoin();
        };
        auto* riff = own (p, std::make_unique<juce::TextButton> ("Make a riff"));
        riff->setTooltip ("Fills the clip with a riff made up at random, in the song's key");
        riff->onClick = [this] { makeRiff(); };
        clipEditor = own (p, std::make_unique<ClipEditor> (*this));
        snapBox->onChange = [this, snapBox] { clipEditor->snap = 1.0 / (1 << (snapBox->getSelectedId() - 1)); };
        p.lay = [this, &p, top, picks, length, snapBox, clear, riff]
        {
            auto r = p.getLocalBounds();
            auto head = r.removeFromTop (50);
            for (auto* c : top) c->setBounds (head.removeFromLeft (std::min (170, head.getWidth() / 6)));
            head.removeFromLeft (8);
            riff->setBounds (head.removeFromRight (120).withSizeKeepingCentre (116, 30));
            clear->setBounds (head.removeFromRight (110).withSizeKeepingCentre (104, 30));
            snapBox->setBounds (head.removeFromRight (90).withSizeKeepingCentre (84, 28));
            length->setBounds (head.removeFromRight (110).withSizeKeepingCentre (104, 28));
            r.removeFromTop (4);
            auto row = r.removeFromTop (30);
            const int w = row.getWidth() / kClips;
            for (auto* b : picks) b->setBounds (row.removeFromLeft (w).reduced (2, 0));
            r.removeFromTop (6);
            clipEditor->setBounds (r);
        };
        onRefresh.push_back ([this, picks, length]
                             {
                                 const int c = juce::jlimit (0, kClips - 1, (int) value (kSeq0 + qClip));
                                 for (int k = 0; k < kClips; ++k) picks[(size_t) k]->setToggleState (k == c, juce::dontSendNotification);
                                 const double beats = clipEditor->clip().beats;
                                 length->setSelectedId (beats >= 32 ? 4 : beats >= 16 ? 3 : beats >= 8 ? 2 : 1, juce::dontSendNotification);
                                 clipEditor->repaint();
                             });
    }
    // a riff in the song's key: a few notes on the beat and off it, around one octave
    void makeRiff()
    {
        juce::Random r;
        auto c = clipEditor->clip();
        c.notes.clear();
        const auto& song = studio.doc.get();
        const int root = 48 + (song.key < 0 ? 9 : song.key % 12);      // A minor when the song has no key yet
        static const int minor[] = { 0, 2, 3, 5, 7, 8, 10, 12 }, major[] = { 0, 2, 4, 5, 7, 9, 11, 12 };
        const int* scale = song.minor || song.key < 0 ? minor : major;
        for (double b = 0; b < c.beats; b += 0.5)
            if (r.nextFloat() < (std::fmod (b, 1.0) == 0 ? 0.8f : 0.45f))
            {
                ClipNote n;
                n.start = b;
                n.length = r.nextBool() ? 0.25 : 0.5;
                n.key = root + scale[r.nextInt (8)] + (r.nextInt (5) == 0 ? 12 : 0);
                n.velocity = std::fmod (b, 1.0) == 0 ? 0.9f : 0.65f;
                c.notes.push_back (n);
            }
        clipEditor->store (c);
        studio.doc.endJoin();
        if (value (kSeq0 + qOn) < 0.5f)
        {
            set (kSeq0 + qOn, 1);
            studio.doc.endJoin();
        }
    }

    // ---- Tables: the wavetable editor
    void buildTables()
    {
        auto& p = panel();
        tableEditor = own (p, std::make_unique<TableEditor> (*this));
        p.lay = [&p, this] { tableEditor->setBounds (p.getLocalBounds()); };
    }

    // ---- FX: the rack, the EQ and the multiband, in the order chosen
    void buildFx()
    {
        auto& outer = panel();
        std::array<Panel*, 3> parts {};
        for (auto& part : parts)
        {
            auto q = std::make_unique<Panel>();
            part = q.get();
            outer.addChildComponent (*q);
            owned.push_back (std::move (q));
        }
        parts[0]->setVisible (true);
        std::vector<juce::TextButton*> partTabs;
        const char* partNames[] = { "Effects rack", "EQ", "Multiband" };
        for (int i = 0; i < 3; ++i)
        {
            auto* b = own (outer, std::make_unique<juce::TextButton> (partNames[i]));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (44);
            b->onClick = [parts, i]
            {
                for (int k = 0; k < 3; ++k) parts[(size_t) k]->setVisible (k == i);
            };
            partTabs.push_back (b);
        }
        partTabs[0]->setToggleState (true, juce::dontSendNotification);
        auto* order = ctl (outer, kFxOrder, "Order");
        outer.lay = [&outer, parts, partTabs, order]
        {
            auto r = outer.getLocalBounds();
            auto head = r.removeFromTop (46);
            order->setBounds (head.removeFromRight (std::min (260, head.getWidth() / 3)));
            auto t = head.removeFromBottom (30);
            for (auto* b : partTabs) b->setBounds (t.removeFromLeft (120).reduced (2, 0));
            r.removeFromTop (6);
            for (auto* q : parts) q->setBounds (r);
        };
        buildRack (*parts[0]);
        buildEq (*parts[1]);
        buildMultiband (*parts[2]);
    }
    void buildEq (Panel& p)
    {
        auto* on = ctl (p, kEq0 + eqOn, "EQ");
        auto* view = own (p, std::make_unique<EqView> (*this));
        std::vector<Ctl*> knobs;
        for (auto [f, n] : std::initializer_list<std::pair<int, const char*>> { { eqLowCut, "Low cut" }, { eqLowFreq, "Low shelf" }, { eqLowGain, "Gain" }, { eqMid1Freq, "Bell 1" },
                                                                               { eqMid1Gain, "Gain" }, { eqMid1Q, "Width" }, { eqMid2Freq, "Bell 2" }, { eqMid2Gain, "Gain" },
                                                                               { eqMid2Q, "Width" }, { eqHighFreq, "High shelf" }, { eqHighGain, "Gain" }, { eqHighCut, "High cut" } })
            knobs.push_back (ctl (p, kEq0 + f, n));
        gateAll (knobs, kEq0 + eqOn);
        auto area = std::make_shared<juce::Rectangle<int>>();
        p.lay = [pp = &p, on, view, knobs, area]
        {
            auto& p = *pp;
            auto r = p.getLocalBounds();
            *area = r;
            auto in = r.reduced (10, 8);
            on->setBounds (in.removeFromTop (32).removeFromLeft (110));
            auto low = in.removeFromBottom (std::min (90, in.getHeight() / 3));
            view->setBounds (in.reduced (0, 4));
            row (low, knobs);
        };
        p.draw = [area] (juce::Graphics& g) { box (g, *area, {}, kSteel()); };
    }
    void buildMultiband (Panel& p)
    {
        std::vector<Ctl*> head { ctl (p, kMb0 + mbOn, "Multiband"), ctl (p, kMb0 + mbLowX, "Low split"), ctl (p, kMb0 + mbHighX, "High split"), ctl (p, kMb0 + mbDepth, "Depth"),
                                 ctl (p, kMb0 + mbTime, "Time"),    ctl (p, kMb0 + mbOut, "Out") };
        std::vector<std::vector<Ctl*>> bands (3);
        const char* bandNames[] = { "Low", "Mid", "High" };
        for (int b = 0; b < 3; ++b)
        {
            bands[(size_t) b].push_back (ctl (p, kMb0 + mbLowDown + b * 3, juce::String (bandNames[b]) + " down"));
            bands[(size_t) b].push_back (ctl (p, kMb0 + mbLowUp + b * 3, "Up"));
            bands[(size_t) b].push_back (ctl (p, kMb0 + mbLowGain + b * 3, "Gain"));
        }
        gateAll (head, kMb0 + mbOn);
        for (auto& b : bands) gateAll (b, kMb0 + mbOn);
        auto* view = own (p, std::make_unique<MbView> (*this));
        auto areas = std::make_shared<std::vector<juce::Rectangle<int>>>();
        p.lay = [pp = &p, head, bands, view, areas]
        {
            auto& p = *pp;
            areas->clear();
            auto r = p.getLocalBounds();
            auto top = r.removeFromTop (90);
            areas->push_back (top);
            row (top.reduced (10, 6), head);
            r.removeFromTop (6);
            auto pic = r.removeFromTop (r.getHeight() / 2);
            view->setBounds (pic.reduced (3));
            r.removeFromTop (6);
            const int w = r.getWidth() / 3;
            for (int b = 0; b < 3; ++b)
            {
                auto a = r.removeFromLeft (w).reduced (3, 0);
                areas->push_back (a);
                row (a.reduced (10, 8), bands[(size_t) b]);
            }
        };
        p.draw = [areas] (juce::Graphics& g)
        {
            for (auto& a : *areas) box (g, a, {}, kRed());
        };
    }
    void buildRack (Panel& p)
    {
        auto* on = ctl (p, kFxOn, "Effects");
        auto* mix = ctl (p, kFxMix, "Mix");
        std::vector<std::vector<Ctl*>> slots (6);
        for (int q = 0; q < 6; ++q)
        {
            slots[(size_t) q].push_back (ctl (p, kRack0 + q * 7 + 4, "Slot " + juce::String (q + 1)));
            slots[(size_t) q].push_back (ctl (p, kRack0 + q * 7, "Effect"));
            slots[(size_t) q].push_back (ctl (p, kRack0 + q * 7 + 1, "Amount"));
            slots[(size_t) q].push_back (ctl (p, kRack0 + q * 7 + 2, "A"));
            slots[(size_t) q].push_back (ctl (p, kRack0 + q * 7 + 3, "B"));
            // an empty slot's knobs do nothing: dim until it has an effect
            gateAll ({ slots[(size_t) q][2], slots[(size_t) q][3], slots[(size_t) q][4] }, kRack0 + q * 7);
        }
        std::vector<Ctl*> strip;
        const char* names[] = { "In", "Filter", "Width", "Tone", "Rack mix", "Out" };
        for (int k = 0; k < 6; ++k) strip.push_back (ctl (p, kRack0 + 42 + k, names[k]));
        auto areas = std::make_shared<std::vector<juce::Rectangle<int>>>();
        p.lay = [pp = &p, on, mix, slots, strip, areas]
        {
            auto& p = *pp;
            areas->clear();
            auto r = p.getLocalBounds();
            auto top = r.removeFromTop (80);
            on->setBounds (top.removeFromLeft (120).withSizeKeepingCentre (120, 30));
            mix->setBounds (top.removeFromLeft (90));
            row (top, strip);
            r.removeFromTop (6);
            const int w = r.getWidth() / 3, h = r.getHeight() / 2;
            for (int q = 0; q < 6; ++q)
            {
                auto a = juce::Rectangle<int> (r.getX() + (q % 3) * w, r.getY() + (q / 3) * h, w, h).reduced (3);
                areas->push_back (a);
                auto in = a.reduced (10, 8);
                auto head = in.removeFromTop (46);
                slots[(size_t) q][0]->setBounds (head.removeFromLeft (90));
                slots[(size_t) q][1]->setBounds (head);
                row (in, { slots[(size_t) q][2], slots[(size_t) q][3], slots[(size_t) q][4] });
            }
        };
        p.draw = [areas] (juce::Graphics& g)
        {
            for (auto& a : *areas) box (g, a, {}, kRed());
        };
    }

    // ---- Play
    void buildPlay()
    {
        auto& p = panel();
        std::vector<Ctl*> voice { ctl (p, kVoice0 + vPoly, "Voices"), ctl (p, kVoice0 + vMono, "Mono"),    ctl (p, kVoice0 + vLegato, "Legato"),
                                  ctl (p, kVoice0 + vGlide, "Glide"), ctl (p, kVoice0 + vBend, "Bend range"), ctl (p, kVoice0 + vVel, "Velocity"),
                                  ctl (p, kVoice0 + vTune, "Tune"),   ctl (p, kVoice0 + vLevel, "Level") };
        std::vector<Ctl*> arp { ctl (p, kArp0 + aOn, "Arp"),        ctl (p, kArp0 + aMode, "Order"),  ctl (p, kArp0 + aRate, "Rate"), ctl (p, kArp0 + aOct, "Octaves"),
                                ctl (p, kArp0 + aGate, "Length"), ctl (p, kArp0 + aSwing, "Swing"), ctl (p, kArp0 + aLatch, "Hold") };
        gateAll (arp, kArp0 + aOn);
        std::vector<Ctl*> mpeCtls { ctl (p, kMpeOn, "MPE"), ctl (p, kMpeBend, "Note bend") };
        gateAll (mpeCtls, kMpeOn);
        auto* pad = own (p, std::make_unique<XyPad> (*this));
        auto areas = std::make_shared<std::vector<juce::Rectangle<int>>>();
        p.lay = [&p, voice, arp, areas, mpeCtls, pad]
        {
            areas->clear();
            auto r = p.getLocalBounds();
            // to the right, a pad to play two macros at once
            auto perform = r.removeFromRight (std::min (360, r.getWidth() / 3)).reduced (3);
            r.removeFromRight (3);
            const int h = r.getHeight() / 3;
            for (auto [cs, area] : { std::pair { voice, r.removeFromTop (h) }, std::pair { mpeCtls, r.removeFromTop (h) }, std::pair { arp, r } })
            {
                const auto a = area.reduced (3);
                areas->push_back (a);
                auto in = a.reduced (12, 8).withTrimmedTop (16);
                if (cs.size() == 2) in = in.withWidth (std::min (in.getWidth(), 260));      // two controls: not spread across the whole width
                row (in, cs);
            }
            areas->push_back (perform);
            pad->setBounds (perform.reduced (12, 10).withTrimmedTop (18));
        };
        p.draw = [areas] (juce::Graphics& g)
        {
            const char* t[] = { "Voices", "MPE: a channel a note, its own bend, pressure and slide", "Arpeggiator", "Perform" };
            for (int i = 0; i < (int) areas->size(); ++i) box (g, (*areas)[(size_t) i], t[std::min (3, i)], i == 3 ? kRed() : kSteel());
        };
    }

    // ---- sounds
    juce::File soundFolder() const { return studio.dataFolder.getChildFile ("Serrated Blade sounds"); }
    juce::Array<juce::File> mySounds() const
    {
        auto f = soundFolder().findChildFiles (juce::File::findFiles, false, "*.serrated");
        f.sort();
        return f;
    }
    void loadFactory (int i)
    {
        const auto& all = factorySounds();
        if (i < 0 || i >= (int) all.size()) return;
        soundIndex = i;
        setAll (all[(size_t) i].params, all[(size_t) i].files, all[(size_t) i].name);
    }
    void loadMine (const juce::File& f)
    {
        auto xml = juce::XmlDocument::parse (f);
        if (xml == nullptr) return;
        auto v = defaults();
        const auto values = juce::StringArray::fromTokens (xml->getStringAttribute ("params"), ",", "");
        for (int i = 0; i < std::min (values.size(), (int) v.size()); ++i) v[(size_t) i] = values[i].getFloatValue();
        setAll (v, xml->getStringAttribute ("files"), f.getFileNameWithoutExtension());
    }
    void save (const juce::String& name)
    {
        const auto* c = channel();
        if (c == nullptr || name.trim().isEmpty()) return;
        juce::XmlElement x ("SERRATED");
        juce::StringArray v;
        for (auto p : c->inst.params) v.add (juce::String (p, 6));
        x.setAttribute ("params", v.joinIntoString (","));
        x.setAttribute ("files", c->inst.state ? c->inst.state->toString() : juce::String());
        soundFolder().createDirectory();
        const auto f = soundFolder().getChildFile (juce::File::createLegalFileName (name.trim()) + ".serrated");
        if (x.writeTo (f))
        {
            soundName = name.trim();
            studio.toast ("Kept as " + soundName);
            refresh();
        }
    }
    // ---- sharing: a sound and every file it plays, in one .serratedshare file (Core/Serrated packs and unpacks it)
    bool shareTo (const juce::File& target)
    {
        const auto* c = channel();
        return c != nullptr && packShared ({ soundName.isNotEmpty() ? soundName : juce::String ("Shared sound"), {}, c->inst.params, c->inst.state ? c->inst.state->toString() : juce::String() }, target);
    }
    bool openShared (const juce::File& file)
    {
        Sound s;
        if (! unpackShared (file, soundFolder().getChildFile ("Shared"), s)) return false;
        auto v = defaults();
        for (size_t i = 0; i < std::min (v.size(), s.params.size()); ++i) v[i] = s.params[i];
        setAll (v, s.files, s.name);
        for (auto& line : juce::StringArray::fromLines (s.files))
            if (juce::File (line.fromFirstOccurrenceOf ("=", false, false)).existsAsFile()) studio.engine.assets.find (line.fromFirstOccurrenceOf ("=", false, false), true);
        save (s.name);      // among your sounds from now on
        return true;
    }
    void shareDialog()
    {
        const auto folder = studio.dataFolder.getChildFile ("Serrated Blade shared");
        folder.createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Share this sound as", folder.getChildFile (juce::File::createLegalFileName (soundName.isNotEmpty() ? soundName : juce::String ("My sound")) + ".serratedshare"),
                                                       "*.serratedshare");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc)
                              {
                                  auto f = fc.getResult();
                                  if (f == juce::File()) return;
                                  f = f.withFileExtension ("serratedshare");
                                  if (shareTo (f))
                                  {
                                      studio.toast ("Shared as " + f.getFileName() + ": send it to anyone with Loopblade");
                                      f.revealToUser();
                                  }
                                  else
                                      studio.toast ("Could not write " + f.getFileName(), true);
                              });
    }
    void openSharedDialog()
    {
        chooser = std::make_unique<juce::FileChooser> ("A shared Serrated Blade sound", studio.dataFolder.getChildFile ("Serrated Blade shared"), "*.serratedshare");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto f = fc.getResult();
                                  if (! f.existsAsFile()) return;
                                  if (openShared (f))
                                      studio.toast (f.getFileNameWithoutExtension() + " is open, and kept among your sounds");
                                  else
                                      studio.toast (f.getFileName() + " is not a shared Serrated Blade sound", true);
                              });
    }
    void step (int by)
    {
        const auto mine = mySounds();
        const int total = (int) factorySounds().size() + mine.size();
        soundIndex = ((soundIndex < 0 ? 0 : soundIndex + by) % total + total) % total;
        if (soundIndex < (int) factorySounds().size())
            loadFactory (soundIndex);
        else
            loadMine (mine[soundIndex - (int) factorySounds().size()]);
    }
    void soundsMenu()
    {
        juce::PopupMenu m;
        std::map<juce::String, juce::PopupMenu> kinds;
        const auto& all = factorySounds();
        for (int i = 0; i < (int) all.size(); ++i) kinds[all[(size_t) i].kind].addItem (1 + i, all[(size_t) i].name);
        m.addSectionHeader ("Comes with it");
        for (auto& [k, sub] : kinds) m.addSubMenu (k, sub);
        const auto mine = mySounds();
        m.addSectionHeader ("Yours");
        if (mine.isEmpty()) m.addItem (-1, "None yet: Save one below", false);
        for (int i = 0; i < mine.size(); ++i) m.addItem (1000 + i, mine[i].getFileNameWithoutExtension());
        m.addSeparator();
        m.addItem (2000, "Save this sound...", channel() != nullptr);
        m.addItem (2001, "Start from nothing (Init)");
        m.addItem (2002, "Show my sounds folder", soundFolder().isDirectory());
        m.addSeparator();
        m.addItem (2003, "Share this sound... (one file, with its samples)", channel() != nullptr);
        m.addItem (2004, "Open a shared sound...");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (soundsButton),
                         [this, mine] (int r)
                         {
                             if (r >= 1 && r <= (int) factorySounds().size()) loadFactory (r - 1);
                             if (r >= 1000 && r < 2000) loadMine (mine[r - 1000]), soundIndex = (int) factorySounds().size() + r - 1000;
                             if (r == 2000) shell.askText ("Save this sound as", soundName, [this] (juce::String n) { save (n); });
                             if (r == 2001) loadFactory (0);
                             if (r == 2002) soundFolder().revealToUser();
                             if (r == 2003) shareDialog();
                             if (r == 2004) openSharedDialog();
                         });
    }
    void channelMenu()
    {
        juce::PopupMenu m;
        std::vector<Id> ids;
        for (auto& c : studio.doc.get().channels)
            if (c.inst.kind == DeviceKind::serrated)
            {
                ids.push_back (c.id);
                m.addItem ((int) ids.size(), c.name, true, channel() != nullptr && channel()->id == c.id);
            }
        m.addSeparator();
        m.addItem (1000, "A new Serrated Blade channel");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (channelButton),
                         [this, ids] (int r)
                         {
                             if (r >= 1 && r <= (int) ids.size())
                             {
                                 chosen = ids[(size_t) r - 1];
                                 studio.selectChannel (chosen);
                             }
                             if (r == 1000)
                             {
                                 chosen = studio.addInstrument (DeviceKind::serrated);
                                 soundName.clear();
                             }
                             refresh();
                         });
    }
    // A sound made up, but one that works: a few oscillators, a filter that moves, some width.
    void random()
    {
        juce::Random r;
        auto v = defaults();
        const int oscCount = 1 + r.nextInt (3);
        for (int o = 0; o < oscCount; ++o)
        {
            v[(size_t) osc (o, oOn)] = 1;
            v[(size_t) osc (o, oTable)] = (float) r.nextInt (kNumTables);
            v[(size_t) osc (o, oPos)] = r.nextFloat();
            v[(size_t) osc (o, oOct)] = (float) (r.nextInt (3) - 1);
            v[(size_t) osc (o, oSemi)] = r.nextInt (4) == 0 ? (float) (r.nextBool() ? 7 : 12) : 0.0f;
            v[(size_t) osc (o, oUnison)] = (float) (r.nextBool() ? 1 : 2 + r.nextInt (7));
            v[(size_t) osc (o, oDetune)] = 0.1f + 0.3f * r.nextFloat();
            v[(size_t) osc (o, oLevel)] = o == 0 ? 0.75f : 0.35f + 0.3f * r.nextFloat();
            if (r.nextInt (3) == 0)
            {
                v[(size_t) osc (o, oWarp)] = (float) (1 + r.nextInt (kNumWarps - 1));
                v[(size_t) osc (o, oWarpAmt)] = 0.2f + 0.5f * r.nextFloat();
            }
        }
        v[(size_t) kSub + sOn] = r.nextInt (3) == 0 ? 1.0f : 0.0f;
        v[(size_t) filter (0, fType)] = (float) r.nextInt (kNumFilterTypes);
        v[(size_t) filter (0, fCutoff)] = 400 + 8000 * r.nextFloat() * r.nextFloat();
        v[(size_t) filter (0, fRes)] = 0.6f * r.nextFloat();
        const bool pluck = r.nextBool();
        v[(size_t) env (0, eAttack)] = pluck ? 1.0f : 5 + 800 * r.nextFloat() * r.nextFloat();
        v[(size_t) env (0, eDecay)] = 150 + 1500 * r.nextFloat();
        v[(size_t) env (0, eSustain)] = pluck ? 0.0f : 0.5f + 0.5f * r.nextFloat();
        v[(size_t) env (0, eRelease)] = 80 + 1500 * r.nextFloat() * r.nextFloat();
        auto routeTo = [&] (int s, int src, int param, float amt)
        {
            const auto& d = destinations();
            const auto at = std::find (d.begin(), d.end(), param);
            v[(size_t) slot (s, mSource)] = (float) src;
            v[(size_t) slot (s, mDest)] = (float) (at - d.begin() + 1);
            v[(size_t) slot (s, mAmount)] = amt;
        };
        routeTo (0, srcEnv1 + 1, filter (0, fCutoff), 0.15f + 0.4f * r.nextFloat());
        v[(size_t) env (1, eDecay)] = 100 + 900 * r.nextFloat();
        v[(size_t) lfo (0, lSync)] = (float) (4 + r.nextInt (6));
        v[(size_t) lfo (0, lShape)] = (float) r.nextInt (9);
        routeTo (1, srcLfo1, osc (0, oPos), 0.1f + 0.4f * r.nextFloat());
        routeTo (2, srcMacro1, filter (0, fCutoff), 0.5f);
        if (r.nextBool()) v[(size_t) kDelay0 + dOn] = 1;
        if (r.nextBool())
        {
            v[(size_t) kFxOn] = 1;
            v[(size_t) kRack0] = (float) (17 + r.nextInt (5));
            v[(size_t) kRack0 + 1] = 0.3f;
        }
        soundIndex = -1;
        setAll (v, channel() != nullptr && channel()->inst.state ? channel()->inst.state->toString() : juce::String(), "Random " + juce::String (r.nextInt (900) + 100));
    }
    // empty layers get sounds from the library that sound like stabs and hits
    void randomKit()
    {
        auto all = studio.samples.get();
        if (all == nullptr || all->samples.empty())
        {
            studio.toast ("Your sample library is empty or still being looked through", true);
            return;
        }
        juce::Random r;
        int filled = 0;
        for (const char* words : { "stab", "chord", "hoover", "rave", "organ", "piano", "vox" })
        {
            SampleIndex::Query q;
            q.words = words;
            q.shape = 1;
            const auto hits = SampleIndex::find (*all, q);
            if (hits.empty()) continue;
            for (int l = 0; l < kLayers && filled < 4; ++l)
                if (fileOf ("layer" + juce::String (l + 1)).isEmpty())
                {
                    const auto& s = all->samples[(size_t) hits[(size_t) r.nextInt ((int) hits.size())]];
                    if (s.cloud) continue;
                    setFile ("layer" + juce::String (l + 1), s.path);
                    set (layer (l, yOn), 1);
                    set (layer (l, ySemi), (float) (r.nextInt (3) - 1) * 12);
                    ++filled;
                    break;
                }
        }
        studio.doc.endJoin();
        studio.toast (filled > 0 ? juce::String (filled) + " layers filled from your library" : juce::String ("No empty layers, or nothing that sounds like a stab"));
    }

    // ---- the keyboard
    void handleNoteOn (juce::MidiKeyboardState*, int ch, int note, float v) override
    {
        const Id id = ensure();
        if (studio.channel != id) studio.selectChannel (id);
        studio.engine.midiIn (juce::MidiMessage::noteOn (ch, note, v));
    }
    void handleNoteOff (juce::MidiKeyboardState*, int ch, int note, float v) override { studio.engine.midiIn (juce::MidiMessage::noteOff (ch, note, v)); }
};

// ---------------------------------------------------------------- the parts, now the page is known
void Ctl::send (float v)
{
    value_ = v;
    page.set (index, v);
    repaint();
}
void Ctl::endDrag()
{
    page.studio.doc.endJoin();
}
void Ctl::itemDropped (const SourceDetails& d)
{
    hovering = false;
    page.route (d.description.toString().fromFirstOccurrenceOf (kModDrag, false, false).getIntValue(), index);
}

// ---------------------------------------------------------------- the macro pad
void XyPad::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (col::black.withAlpha (0.4f));
    g.fillRoundedRectangle (r, 8);
    g.setColour (col::white.withAlpha (0.06f));
    for (int k = 1; k < 4; ++k)
    {
        g.drawVerticalLine ((int) (r.getX() + r.getWidth() * (float) k / 4), r.getY(), r.getBottom());
        g.drawHorizontalLine ((int) (r.getY() + r.getHeight() * (float) k / 4), r.getX(), r.getRight());
    }
    const float x = page.value (kMacro0), y = page.value (kMacro0 + 1);
    const auto at = juce::Point<float> (r.getX() + x * r.getWidth(), r.getBottom() - y * r.getHeight());
    g.setColour (kRed().withAlpha (0.25f));
    g.fillEllipse (juce::Rectangle<float> (44, 44).withCentre (at));
    g.setColour (kRed());
    g.fillEllipse (juce::Rectangle<float> (16, 16).withCentre (at));
    g.setColour (col::textSoft);
    g.setFont (uiFont (12, true));
    const auto name = [this] (int i) { const auto n = page.macroName (i); return n.isNotEmpty() ? n : "Macro " + juce::String (i + 1); };
    g.drawText (name (0) + " " + juce::String (juce::roundToInt (x * 100)) + "%  >", r.reduced (10, 6), juce::Justification::bottomRight);
    g.drawText ("^  " + name (1) + " " + juce::String (juce::roundToInt (y * 100)) + "%", r.reduced (10, 6), juce::Justification::topLeft);
}
void XyPad::mouseDrag (const juce::MouseEvent& e)
{
    const auto r = getLocalBounds().toFloat();
    // both in one step, so a whole gesture undoes at once
    page.setMany ({ { kMacro0, juce::jlimit (0.0f, 1.0f, (e.position.x - r.getX()) / r.getWidth()) },
                    { kMacro0 + 1, juce::jlimit (0.0f, 1.0f, (r.getBottom() - e.position.y) / r.getHeight()) } },
                  "serratedPad");
    page.refresh();
}
void XyPad::mouseUp (const juce::MouseEvent&)
{
    page.studio.doc.endJoin();
}

// ---------------------------------------------------------------- shapes drawn by hand
int ShapeEditor::which() const
{
    return isEnv ? index : page.selectedLfo;
}
bool ShapeEditor::drawn() const
{
    return isEnv ? page.value (kEnvMode0 + index) > 0.5f : (int) page.value (lfo (page.selectedLfo, lShape)) == kLfoDrawn;
}
DrawnShape ShapeEditor::shape() const
{
    auto s = parseShape (page.fileOf (key()));
    if (s.points.size() >= 2) return s;
    if (! isEnv)
    {
        // the shape it has now, as points: the smooth ones followed closely, the random ones as a start
        const int sh = (int) page.value (lfo (page.selectedLfo, lShape));
        if (sh == 5 || sh == 6 || sh == kLfoDrawn) return defaultLfoShape();
        DrawnShape d;
        if (sh == 4)
            d.points = { { 0, 1, 0 }, { 0.5f, 1, 0 }, { 0.501f, 0, 0 }, { 1, 0, 0 } };
        else if (sh == 8)
            for (int k = 0; k < 8; ++k) d.points.push_back ({ k / 8.0f, k / 7.0f, 0 }), d.points.push_back ({ (k + 1) / 8.0f - 0.001f, k / 7.0f, 0 });
        else
            for (int k = 0; k <= 16; ++k)
            {
                const float ph = (float) k / 16.0f;
                float y;
                switch (sh)
                {
                    case 0: y = 0.5f + 0.5f * std::sin (juce::MathConstants<float>::twoPi * ph); break;
                    case 1: y = ph < 0.5f ? ph * 2 : 2 - ph * 2; break;
                    case 2: y = ph; break;
                    case 3: y = 1 - ph; break;
                    default: y = std::abs (std::sin (juce::MathConstants<float>::pi * ph));
                }
                d.points.push_back ({ ph, y, 0 });
            }
        return d;
    }
    // the envelope its knobs make, as points
    const int e = index;
    const float a = page.value (env (e, eAttack)), h = page.value (env (e, eHold)), dd = page.value (env (e, eDecay)), su = page.value (env (e, eSustain)),
                r = page.value (env (e, eRelease)), c = page.value (env (e, eCurve));
    DrawnShape d;
    d.points.push_back ({ 0, 0, c });
    d.points.push_back ({ a, 1, h > 0.5f ? 0.0f : c });
    if (h > 0.5f) d.points.push_back ({ a + h, 1, c });
    d.points.push_back ({ a + h + dd, su, c });
    d.sustain = (int) d.points.size() - 1;
    d.points.push_back ({ a + h + dd + r, 0, 0 });
    return d;
}
void ShapeEditor::store (const DrawnShape& s)
{
    page.setText (key(), shapeText (s), "serratedShape" + key());
}
void ShapeEditor::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds();
    if (! drawn())
    {
        // made by the knobs: their picture, and how to draw your own
        if (isEnv)
            page.drawEnv (g, r, index);
        else
            page.drawLfo (g, r);
        if (isMouseOver())
        {
            g.setColour (col::text.withAlpha (0.8f));
            g.setFont (uiFont (11.5f));
            g.drawFittedText ("Click to draw your own", r.reduced (6, 4), juce::Justification::topRight, 1);
        }
        return;
    }
    const auto colour = isEnv ? col::themed (0xffffb020) : kMod();
    g.setColour (col::black.withAlpha (0.35f));
    g.fillRoundedRectangle (r.toFloat(), 5);
    const auto s = dragging >= 0 || bending >= 0 ? held : shape();
    const float sp = dragging >= 0 || bending >= 0 ? spanAtDown : span (s);
    const auto a = area();
    g.setColour (col::white.withAlpha (0.05f));
    for (int k = 1; k < 4; ++k) g.drawVerticalLine ((int) (a.getX() + a.getWidth() * (float) k / 4), a.getY(), a.getBottom());
    g.drawHorizontalLine ((int) a.getCentreY(), a.getX(), a.getRight());
    juce::Path p;
    for (int x = 0; x <= (int) a.getWidth(); ++x)
    {
        const float y = py (shapeAt (s, (float) x / a.getWidth() * sp));
        x == 0 ? p.startNewSubPath (a.getX(), y) : p.lineTo (a.getX() + (float) x, y);
    }
    g.setColour (colour);
    g.strokePath (p, juce::PathStrokeType (2));
    for (int i = 0; i < (int) s.points.size(); ++i)
    {
        const auto& q = s.points[(size_t) i];
        const auto c = juce::Point<float> (px (q.x, sp), py (q.y));
        const bool sus = i == s.sustain;
        g.setColour (sus ? col::text : colour);
        g.fillEllipse (juce::Rectangle<float> (sus ? 10.0f : 7.0f, sus ? 10.0f : 7.0f).withCentre (c));
        if (sus)
        {
            g.setFont (uiFont (10.5f, true));
            g.drawText ("HOLD", juce::Rectangle<float> (40, 12).withCentre (c.translated (0, c.y > a.getY() + 14 ? -12.0f : 12.0f)), juce::Justification::centred);
        }
    }
    g.setColour (col::textSoft);
    g.setFont (uiFont (11));
    if (isEnv) g.drawText (sp >= 1000 ? juce::String (sp / 1000, 1) + " s" : juce::String (juce::roundToInt (sp)) + " ms", r.reduced (6, 3), juce::Justification::bottomRight);
}
void ShapeEditor::mouseDown (const juce::MouseEvent& e)
{
    auto s = shape();
    if (! drawn())
    {
        // turn it into points, then draw on
        store (s);
        if (isEnv)
            page.set (kEnvMode0 + index, 1);
        else
            page.set (lfo (page.selectedLfo, lShape), (float) kLfoDrawn);
        page.studio.doc.endJoin();
        page.refresh();
        page.panels[3]->resized();
        return;
    }
    held = s;
    spanAtDown = span (s);
    const int at = hit (s, e.position, spanAtDown);
    const auto a = area();
    const float x = juce::jlimit (0.0f, spanAtDown, (e.position.x - a.getX()) / a.getWidth() * spanAtDown), y = juce::jlimit (0.0f, 1.0f, (a.getBottom() - e.position.y) / a.getHeight());
    if (e.mods.isPopupMenu())
    {
        if (at > 0 && (isEnv || at < (int) s.points.size() - 1) && s.points.size() > 2)
        {
            s.points.erase (s.points.begin() + at);
            if (s.sustain == at) s.sustain = -1;
            if (s.sustain > at) --s.sustain;
            store (s);
            page.studio.doc.endJoin();
        }
        return;
    }
    if (e.mods.isAltDown())
    {
        for (int i = 0; i + 1 < (int) s.points.size(); ++i)
            if (x >= s.points[(size_t) i].x && x <= s.points[(size_t) i + 1].x)
            {
                bending = i;
                curveAtDown = s.points[(size_t) i].curve;
            }
        return;
    }
    if (at >= 0)
    {
        dragging = at;
        return;
    }
    // a new point where clicked
    size_t i = 0;
    while (i < s.points.size() && s.points[i].x <= x) ++i;
    if (i == 0) return;      // nothing goes before the first
    s.points.insert (s.points.begin() + (std::ptrdiff_t) i, DrawPoint { x, y, 0 });
    if (s.sustain >= (int) i) ++s.sustain;
    dragging = (int) i;
    held = s;
    store (s);
}
void ShapeEditor::mouseDrag (const juce::MouseEvent& e)
{
    auto s = held;
    if (bending >= 0)
    {
        s.points[(size_t) bending].curve = juce::jlimit (-1.0f, 1.0f, curveAtDown - (float) e.getDistanceFromDragStartY() / 80.0f);
        held = s;
        store (s);
        repaint();
        return;
    }
    if (dragging < 0 || dragging >= (int) s.points.size()) return;
    const auto a = area();
    float x = (e.position.x - a.getX()) / a.getWidth() * spanAtDown, y = juce::jlimit (0.0f, 1.0f, (a.getBottom() - e.position.y) / a.getHeight());
    if (e.mods.isShiftDown())
    {
        const float grid = isEnv ? spanAtDown / 32 : 1.0f / 16;
        x = std::round (x / grid) * grid;
        y = std::round (y * 8) / 8;
    }
    const int last = (int) s.points.size() - 1;
    const float lo = dragging == 0 ? 0.0f : s.points[(size_t) dragging - 1].x, hi = dragging == last ? (isEnv ? spanAtDown * 4 : 1.0f) : s.points[(size_t) dragging + 1].x;
    if (dragging == 0 || (! isEnv && dragging == last)) x = dragging == 0 ? 0.0f : 1.0f;      // the ends stay at the ends
    s.points[(size_t) dragging].x = juce::jlimit (lo, std::max (lo, hi), x);
    s.points[(size_t) dragging].y = y;
    held = s;
    store (s);
    repaint();
}
void ShapeEditor::mouseUp (const juce::MouseEvent&)
{
    dragging = bending = -1;
    page.studio.doc.endJoin();
    repaint();
}
void ShapeEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! isEnv || ! drawn()) return;
    auto s = shape();
    const int at = hit (s, e.position, span (s));
    if (at < 0) return;
    s.sustain = s.sustain == at ? -1 : at;
    store (s);
    page.studio.doc.endJoin();
}

// ---------------------------------------------------------------- the table editor
void SerratedPage::editTable (int o)
{
    tableEditor->load (o);
    tabs[(size_t) kTablesTab]->setToggleState (true, juce::dontSendNotification);
    showTab (kTablesTab);
}
TableEditor::TableEditor (SerratedPage& p) : page (p)
{
    setTitle ("Table editor");
    for (auto* b : { &loadOsc, &openFile, &addFrame, &deleteFrame, &blend, &normalize, &smooth, &reverse, &invert, &undoButton, &useButton }) addAndMakeVisible (b);
    addAndMakeVisible (oscPick);
    addAndMakeVisible (preset);
    oscPick.setTitle ("Oscillator to edit");
    for (int o = 0; o < kOscs; ++o) oscPick.addItem ("Osc " + SerratedPage::letter (o), o + 1);
    oscPick.setSelectedId (1, juce::dontSendNotification);
    oscPick.onChange = [this]
    {
        target = oscPick.getSelectedId() - 1;
        useButton.setButtonText ("Use on Osc " + SerratedPage::letter (target));
    };
    preset.setTitle ("Put a shape on this frame");
    preset.setTextWhenNothingSelected ("Put a shape here...");
    for (auto* s : { "Sine", "Triangle", "Saw", "Square", "Pulse", "Noise", "Silence" }) preset.addItem (s, preset.getNumItems() + 1);
    preset.onChange = [this]
    {
        const int s = preset.getSelectedId();
        if (s <= 0) return;
        keep();
        juce::Random r ((juce::int64) frames.size() * 977 + current);
        auto& f = frames[(size_t) current];
        for (int i = 0; i < kTop; ++i)
        {
            const float x = (float) i / kTop;
            float y = 0;
            switch (s)
            {
                case 1: y = std::sin (juce::MathConstants<float>::twoPi * x); break;
                case 2: y = x < 0.25f ? 4 * x : x < 0.75f ? 2 - 4 * x : 4 * x - 4; break;
                case 3: y = 1 - 2 * x; break;
                case 4: y = x < 0.5f ? 0.9f : -0.9f; break;
                case 5: y = x < 0.15f ? 0.9f : -0.9f; break;
                case 6: y = r.nextFloat() * 2 - 1; break;
                default: break;
            }
            f[(size_t) i] = y;
        }
        preset.setSelectedId (0, juce::dontSendNotification);
        changed();
    };
    loadOsc.setTooltip ("Starts from the table the chosen oscillator plays now");
    loadOsc.onClick = [this] { load (target); };
    openFile.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("A wavetable or any sound to make one from", juce::File(), page.studio.engine.assets.wildcard());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (fc.getResult().existsAsFile()) loadFile (fc.getResult());
                              });
    };
    addFrame.setTooltip ("A copy of this frame after it");
    addFrame.onClick = [this]
    {
        if (frames.size() >= 256) return;
        keep();
        frames.insert (frames.begin() + current + 1, frames[(size_t) current]);
        ++current;
        changed();
    };
    deleteFrame.onClick = [this]
    {
        if (frames.size() <= 1) return;
        keep();
        frames.erase (frames.begin() + current);
        current = std::min (current, (int) frames.size() - 1);
        changed();
    };
    blend.setTooltip ("32 frames that go smoothly from the first frame to the last");
    blend.onClick = [this]
    {
        if (frames.size() < 2) return;
        keep();
        const auto a = frames.front(), b = frames.back();
        frames.assign (32, std::vector<float> ((size_t) kTop));
        for (int f = 0; f < 32; ++f)
            for (int i = 0; i < kTop; ++i) frames[(size_t) f][(size_t) i] = a[(size_t) i] + (b[(size_t) i] - a[(size_t) i]) * (float) f / 31.0f;
        current = 0;
        changed();
    };
    normalize.setTooltip ("Every frame as loud as it can be");
    normalize.onClick = [this]
    {
        keep();
        for (auto& f : frames)
        {
            float mean = 0, peak = 0;
            for (float s : f) mean += s;
            mean /= (float) f.size();
            for (auto& s : f) s -= mean, peak = std::max (peak, std::abs (s));
            if (peak > 1e-6f)
                for (auto& s : f) s *= 0.95f / peak;
        }
        changed();
    };
    smooth.onClick = [this]
    {
        keep();
        auto& f = frames[(size_t) current];
        auto copy = f;
        for (int i = 0; i < kTop; ++i)
        {
            float sum = 0;
            for (int k = -8; k <= 8; ++k) sum += copy[(size_t) ((i + k + kTop) % kTop)];
            f[(size_t) i] = sum / 17;
        }
        changed();
    };
    reverse.onClick = [this]
    {
        keep();
        std::reverse (frames[(size_t) current].begin(), frames[(size_t) current].end());
        changed();
    };
    invert.onClick = [this]
    {
        keep();
        for (auto& s : frames[(size_t) current]) s = -s;
        changed();
    };
    undoButton.onClick = [this]
    {
        if (history.empty()) return;
        frames = history.back();
        history.pop_back();
        current = std::min (current, (int) frames.size() - 1);
        changed();
    };
    useButton.setTooltip ("Keeps this table as a WAV in your Serrated Blade tables folder and plays it on the oscillator");
    useButton.onClick = [this] { use(); };
    frames.assign (1, std::vector<float> ((size_t) kTop));
    for (int i = 0; i < kTop; ++i) frames[0][(size_t) i] = std::sin (juce::MathConstants<float>::twoPi * (float) i / kTop);
    changed();
}
void TableEditor::keep()
{
    history.push_back (frames);
    if (history.size() > 30) history.erase (history.begin());
}
void TableEditor::changed()
{
    current = juce::jlimit (0, (int) frames.size() - 1, current);
    bars = harmonics (frames[(size_t) current]);
    deleteFrame.setEnabled (frames.size() > 1);
    blend.setEnabled (frames.size() > 1);
    undoButton.setEnabled (! history.empty());
    repaint();
}
std::vector<float> TableEditor::harmonics (const std::vector<float>& frame) const
{
    std::vector<float> buf ((size_t) kTop * 2, 0.0f), out (33, 0.0f);
    std::copy (frame.begin(), frame.end(), buf.begin());
    fft->performRealOnlyForwardTransform (buf.data(), true);
    float most = 1e-9f;
    for (int h = 1; h <= 32; ++h) most = std::max (most, out[(size_t) h] = std::hypot (buf[(size_t) (2 * h)], buf[(size_t) (2 * h + 1)]) / (kTop / 2));
    for (int h = 1; h <= 32; ++h) out[(size_t) h] = std::min (1.0f, out[(size_t) h]);
    return out;
}
void TableEditor::setHarmonic (int h, float height)
{
    // the frame's spectrum with one harmonic set, its other harmonics as they were
    auto& f = frames[(size_t) current];
    std::vector<float> buf ((size_t) kTop * 2, 0.0f);
    std::copy (f.begin(), f.end(), buf.begin());
    fft->performRealOnlyForwardTransform (buf.data(), true);
    const float re = buf[(size_t) (2 * h)], im = buf[(size_t) (2 * h + 1)], mag = std::hypot (re, im);
    const float want = height * (kTop / 2);
    if (mag > 1e-6f)
        buf[(size_t) (2 * h)] = re / mag * want, buf[(size_t) (2 * h + 1)] = im / mag * want;
    else
        buf[(size_t) (2 * h)] = 0, buf[(size_t) (2 * h + 1)] = -want;      // a sine
    fft->performRealOnlyInverseTransform (buf.data());
    for (int i = 0; i < kTop; ++i) f[(size_t) i] = buf[(size_t) i];
    bars = harmonics (f);
    repaint();
}
void TableEditor::load (int o)
{
    target = o;
    oscPick.setSelectedId (o + 1, juce::dontSendNotification);
    useButton.setButtonText ("Use on Osc " + SerratedPage::letter (o));
    const int ti = (int) page.value (osc (o, oTable));
    if (ti >= kTableFile)
    {
        const juce::File f (page.fileOf ("table" + SerratedPage::letter (o)));
        if (f.existsAsFile())
        {
            loadFile (f);
            return;
        }
    }
    keep();
    const auto names = juce::StringArray::fromTokens (kTableNames, "|", "");
    const int t = juce::jlimit (0, kNumTables - 1, ti), count = t == 0 ? 64 : 32;
    frames.assign ((size_t) count, std::vector<float> ((size_t) kTop));
    for (int f = 0; f < count; ++f)
        for (int i = 0; i < kTop; ++i) frames[(size_t) f][(size_t) i] = tableSample (t, (float) f / (float) (count - 1), (float) i / kTop, 0);
    name = names[t] + " edit";
    current = juce::jlimit (0, count - 1, juce::roundToInt (page.value (osc (o, oPos)) * (float) (count - 1)));
    changed();
}
void TableEditor::loadFile (const juce::File& file)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
    if (r == nullptr) return;
    const int n = (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) kTop * 256);
    if (n < 16) return;
    juce::AudioBuffer<float> a ((int) r->numChannels, n);
    r->read (&a, 0, n, 0, true, true);
    auto mono = [&] (int i) { return 0.5f * (a.getSample (0, i) + a.getSample (std::min (1, a.getNumChannels() - 1), i)); };
    keep();
    frames.clear();
    if (n < kTop * 2 || (n <= 4096 && n % kTop != 0))
    {
        // one cycle, however long: stretched to fit
        std::vector<float> c ((size_t) kTop);
        for (int s = 0; s < kTop; ++s)
        {
            const float x = (float) s * (float) n / kTop;
            const int i = std::min (n - 1, (int) x);
            c[(size_t) s] = mono (i) + (x - (float) i) * (mono ((i + 1) % n) - mono (i));
        }
        frames.push_back (std::move (c));
    }
    else
        for (int f = 0; f < n / kTop; ++f)
        {
            std::vector<float> c ((size_t) kTop);
            for (int s = 0; s < kTop; ++s) c[(size_t) s] = mono (f * kTop + s);
            frames.push_back (std::move (c));
        }
    name = file.getFileNameWithoutExtension();
    current = 0;
    changed();
}
void TableEditor::use()
{
    const auto folder = page.studio.dataFolder.getChildFile ("Serrated Blade tables");
    folder.createDirectory();
    const auto file = folder.getNonexistentChildFile (juce::File::createLegalFileName (name.isNotEmpty() ? name : juce::String ("My table")), ".wav", false);
    juce::AudioBuffer<float> out (1, (int) frames.size() * kTop);
    for (int f = 0; f < (int) frames.size(); ++f)
        for (int i = 0; i < kTop; ++i) out.setSample (0, f * kTop + i, juce::jlimit (-1.0f, 1.0f, frames[(size_t) f][(size_t) i]));
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (file), 48000, 1, 24, {}, 0));
        if (w == nullptr) return;
        w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples());
    }
    const auto L = SerratedPage::letter (target);
    page.setFile ("table" + L, file.getFullPathName());
    page.set (osc (target, oTable), (float) kTableFile);
    page.set (osc (target, oOn), 1);
    if ((int) page.value (oscX (target, xMode)) != modeSpectral) page.set (oscX (target, xMode), (float) modeTable);
    page.studio.doc.endJoin();
    page.studio.toast (file.getFileNameWithoutExtension() + " is on Osc " + L + " (" + juce::String ((int) frames.size()) + " frames)");
}
void TableEditor::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (32);
    oscPick.setBounds (top.removeFromLeft (100).reduced (2));
    loadOsc.setBounds (top.removeFromLeft (150).reduced (2));
    openFile.setBounds (top.removeFromLeft (120).reduced (2));
    useButton.setBounds (top.removeFromRight (140).reduced (2));
    undoButton.setBounds (top.removeFromRight (70).reduced (2));
    preset.setBounds (top.removeFromRight (160).reduced (2));
    r.removeFromTop (4);
    auto second = r.removeFromTop (32);
    const int w = second.getWidth() / 7;
    for (auto* b : { &addFrame, &deleteFrame, &blend, &normalize, &smooth, &reverse, &invert }) b->setBounds (second.removeFromLeft (w).reduced (2));
    r.removeFromTop (6);
    stripArea = r.removeFromBottom (std::min (70, r.getHeight() / 5));
    r.removeFromBottom (6);
    barArea = r.removeFromBottom (r.getHeight() / 3);
    r.removeFromBottom (6);
    drawArea = r;
}
void TableEditor::paint (juce::Graphics& g)
{
    const auto frameAt = [&] (int f) -> const std::vector<float>& { return frames[(size_t) juce::jlimit (0, (int) frames.size() - 1, f)]; };
    // the frame being drawn on, the ones beside it faint
    g.setColour (col::black.withAlpha (0.4f));
    g.fillRoundedRectangle (drawArea.toFloat(), 6);
    const auto d = drawArea.toFloat().reduced (8);
    g.setColour (col::white.withAlpha (0.06f));
    g.drawHorizontalLine ((int) d.getCentreY(), d.getX(), d.getRight());
    for (int k = 1; k < 4; ++k) g.drawVerticalLine ((int) (d.getX() + d.getWidth() * (float) k / 4), d.getY(), d.getBottom());
    const auto wave = [&] (const std::vector<float>& f)
    {
        juce::Path p;
        for (int x = 0; x <= (int) d.getWidth(); ++x)
        {
            const float y = d.getCentreY() - juce::jlimit (-1.0f, 1.0f, f[(size_t) std::min (kTop - 1, (int) ((float) x / d.getWidth() * kTop))]) * d.getHeight() * 0.48f;
            x == 0 ? p.startNewSubPath (d.getX(), y) : p.lineTo (d.getX() + (float) x, y);
        }
        return p;
    };
    if (frames.size() > 1)
    {
        g.setColour (kSteel().withAlpha (0.18f));
        if (current > 0) g.strokePath (wave (frameAt (current - 1)), juce::PathStrokeType (1));
        if (current + 1 < (int) frames.size()) g.strokePath (wave (frameAt (current + 1)), juce::PathStrokeType (1));
    }
    g.setColour (kRed());
    g.strokePath (wave (frameAt (current)), juce::PathStrokeType (2.2f));
    if (line)
    {
        g.setColour (col::text.withAlpha (0.7f));
        g.drawLine ({ lineFrom, last }, 1.5f);
    }
    g.setColour (col::textSoft);
    g.setFont (uiFont (12));
    g.drawText (name + "   frame " + juce::String (current + 1) + " of " + juce::String ((int) frames.size()) + "   Draw with the mouse; Shift for a straight line", drawArea.reduced (12, 6),
                juce::Justification::topLeft);
    // the harmonics
    g.setColour (col::black.withAlpha (0.35f));
    g.fillRoundedRectangle (barArea.toFloat(), 6);
    const auto b = barArea.toFloat().reduced (8, 18);
    const float bw = b.getWidth() / 32;
    for (int h = 1; h <= 32 && h < (int) bars.size(); ++h)
    {
        const float height = std::sqrt (bars[(size_t) h]) * b.getHeight();      // square root: the quiet ones can be seen too
        g.setColour (kMod().withAlpha (0.75f));
        g.fillRect (juce::Rectangle<float> (b.getX() + (float) (h - 1) * bw + 1, b.getBottom() - height, bw - 2, height));
    }
    g.setColour (col::textSoft);
    g.drawText ("Harmonics 1 to 32: drag the bars", barArea.reduced (10, 2), juce::Justification::topLeft);
    // every frame, small; the one being drawn lit
    g.setColour (col::black.withAlpha (0.35f));
    g.fillRoundedRectangle (stripArea.toFloat(), 6);
    const auto s = stripArea.toFloat().reduced (6);
    const float fw = s.getWidth() / (float) frames.size();
    for (int f = 0; f < (int) frames.size(); ++f)
    {
        const auto cell = juce::Rectangle<float> (s.getX() + (float) f * fw, s.getY(), fw, s.getHeight());
        if (f == current)
        {
            g.setColour (kRed().withAlpha (0.25f));
            g.fillRect (cell);
        }
        if (fw >= 4)
        {
            juce::Path p;
            const int steps = std::max (2, (int) fw);
            for (int k = 0; k <= steps; ++k)
            {
                const float y = cell.getCentreY() - frames[(size_t) f][(size_t) std::min (kTop - 1, k * kTop / steps)] * cell.getHeight() * 0.42f;
                k == 0 ? p.startNewSubPath (cell.getX(), y) : p.lineTo (cell.getX() + (float) k / (float) steps * fw, y);
            }
            g.setColour (f == current ? kRed() : kSteel().withAlpha (0.6f));
            g.strokePath (p, juce::PathStrokeType (1));
        }
    }
}
void TableEditor::mouseDown (const juce::MouseEvent& e)
{
    const auto at = e.position;
    if (stripArea.contains (at.toInt()))
    {
        const auto s = stripArea.toFloat().reduced (6);
        current = juce::jlimit (0, (int) frames.size() - 1, (int) ((at.x - s.getX()) / s.getWidth() * (float) frames.size()));
        changed();
        return;
    }
    if (barArea.contains (at.toInt()))
    {
        keep();
        barDrag = 0;
        mouseDrag (e);
        return;
    }
    if (drawArea.contains (at.toInt()))
    {
        keep();
        drawing = true;
        line = e.mods.isShiftDown();
        last = lineFrom = at;
        if (! line) mouseDrag (e);
    }
}
void TableEditor::mouseDrag (const juce::MouseEvent& e)
{
    const auto at = e.position;
    if (barDrag >= 0)
    {
        const auto b = barArea.toFloat().reduced (8, 18);
        const int h = juce::jlimit (1, 32, 1 + (int) ((at.x - b.getX()) / (b.getWidth() / 32)));
        const float height = juce::jlimit (0.0f, 1.0f, (b.getBottom() - at.y) / b.getHeight());
        setHarmonic (h, height * height);
        return;
    }
    if (! drawing) return;
    const auto d = drawArea.toFloat().reduced (8);
    const auto toSample = [&] (juce::Point<float> p) { return juce::jlimit (0, kTop - 1, (int) ((p.x - d.getX()) / d.getWidth() * kTop)); };
    const auto toValue = [&] (juce::Point<float> p) { return juce::jlimit (-1.0f, 1.0f, (d.getCentreY() - p.y) / (d.getHeight() * 0.48f)); };
    if (line)
    {
        last = at;
        repaint();
        return;
    }
    // every sample between where the mouse was and where it is now
    auto& f = frames[(size_t) current];
    const int a = toSample (last), b = toSample (at);
    const float va = toValue (last), vb = toValue (at);
    for (int i = std::min (a, b); i <= std::max (a, b); ++i) f[(size_t) i] = a == b ? vb : va + (vb - va) * (float) (i - a) / (float) (b - a);
    last = at;
    repaint();
}
void TableEditor::mouseUp (const juce::MouseEvent&)
{
    if (drawing && line)
    {
        const auto d = drawArea.toFloat().reduced (8);
        auto& f = frames[(size_t) current];
        const int a = juce::jlimit (0, kTop - 1, (int) ((lineFrom.x - d.getX()) / d.getWidth() * kTop)), b = juce::jlimit (0, kTop - 1, (int) ((last.x - d.getX()) / d.getWidth() * kTop));
        const float va = juce::jlimit (-1.0f, 1.0f, (d.getCentreY() - lineFrom.y) / (d.getHeight() * 0.48f)), vb = juce::jlimit (-1.0f, 1.0f, (d.getCentreY() - last.y) / (d.getHeight() * 0.48f));
        for (int i = std::min (a, b); i <= std::max (a, b); ++i) f[(size_t) i] = a == b ? vb : va + (vb - va) * (float) (i - a) / (float) (b - a);
    }
    drawing = line = false;
    barDrag = -1;
    changed();
}

// ---------------------------------------------------------------- the clip piano roll
int ClipEditor::clipIndex() const
{
    return juce::jlimit (0, kClips - 1, (int) page.value (kSeq0 + qClip));
}
SeqClip ClipEditor::clip() const
{
    const auto t = page.fileOf ("clip" + juce::String (clipIndex() + 1));
    return t.isNotEmpty() ? parseClip (t) : SeqClip {};
}
void ClipEditor::store (const SeqClip& c)
{
    page.setText ("clip" + juce::String (clipIndex() + 1), clipText (c), "serratedClip");
}
void ClipEditor::paint (juce::Graphics& g)
{
    const auto c = dragging >= 0 ? held : clip();
    const auto r = roll();
    g.setColour (col::black.withAlpha (0.4f));
    g.fillRect (getLocalBounds());
    for (int k = lowKey; k < lowKey + rows(); ++k)
    {
        const float y = keyY (k);
        const bool black = juce::MidiMessage::isMidiNoteBlack (k);
        g.setColour (black ? col::black.withAlpha (0.25f) : col::white.withAlpha (0.03f));
        g.fillRect (juce::Rectangle<float> (r.getX(), y, r.getWidth(), rowH()));
        g.setColour (black ? col::themed (0xff15181d) : col::themed (0xffc8ced6));
        g.fillRect (juce::Rectangle<float> (0, y + 0.5f, 36, rowH() - 1));
        if (k % 12 == 0)
        {
            g.setColour (col::black);
            g.setFont (uiFont (10.5f, true));
            g.drawText (juce::MidiMessage::getMidiNoteName (k, true, true, 3), juce::Rectangle<float> (2, y, 32, rowH()), juce::Justification::centredLeft);
            g.setColour (col::white.withAlpha (0.12f));
            g.drawHorizontalLine ((int) (y + rowH()), r.getX(), r.getRight());
        }
    }
    for (double b = 0; b <= c.beats + 1e-9; b += snap)
    {
        const bool bar = std::fmod (b, 4.0) < 1e-6, beat = std::fmod (b, 1.0) < 1e-6;
        g.setColour (col::white.withAlpha (bar ? 0.3f : beat ? 0.14f : 0.05f));
        g.drawVerticalLine ((int) beatX (b, c.beats), r.getY(), r.getBottom());
    }
    for (auto& n : c.notes)
    {
        if (n.key < lowKey || n.key >= lowKey + rows()) continue;
        const auto box = juce::Rectangle<float> (beatX (n.start, c.beats), keyY (n.key) + 1, std::max (4.0f, beatX (n.start + n.length, c.beats) - beatX (n.start, c.beats)), rowH() - 2);
        g.setColour (kRed().withAlpha (0.45f + 0.5f * n.velocity));
        g.fillRoundedRectangle (box, 2);
        g.setColour (kRed().brighter (0.5f));
        g.drawRoundedRectangle (box, 2, 1);
    }
    if (c.notes.empty())
    {
        g.setColour (col::textSoft);
        g.setFont (uiFont (14));
        g.drawFittedText ("Clip " + juce::String (clipIndex() + 1) + " is empty. Click to add notes, or Make a riff. Turn Clips on, then play the song or hold a key",
                          getLocalBounds().reduced (60, 20), juce::Justification::centred, 2);
    }
}
void ClipEditor::mouseDown (const juce::MouseEvent& e)
{
    auto c = clip();
    held = c;
    if (e.position.x < roll().getX()) return;
    const double at = xBeat (e.position.x, c.beats);
    const int key = yKey (e.position.y);
    int found = -1;
    for (int i = 0; i < (int) c.notes.size(); ++i)
        if (c.notes[(size_t) i].key == key && at >= c.notes[(size_t) i].start && at <= c.notes[(size_t) i].start + c.notes[(size_t) i].length) found = i;
    if (e.mods.isPopupMenu())
    {
        if (found >= 0)
        {
            c.notes.erase (c.notes.begin() + found);
            store (c);
            page.studio.doc.endJoin();
        }
        return;
    }
    if (found < 0)
    {
        ClipNote n;
        n.start = std::floor (at / snap) * snap;
        n.length = snap;
        n.key = key;
        c.notes.push_back (n);
        std::stable_sort (c.notes.begin(), c.notes.end(), [] (const ClipNote& a, const ClipNote& b) { return a.start < b.start; });
        for (int i = 0; i < (int) c.notes.size(); ++i)
            if (c.notes[(size_t) i].start == n.start && c.notes[(size_t) i].key == key) found = i;
        resizing = true;
        store (c);
    }
    else
        resizing = beatX (c.notes[(size_t) found].start + c.notes[(size_t) found].length, c.beats) - e.position.x < 7;
    held = c;
    dragging = found;
    grabOffset = at - c.notes[(size_t) found].start;
    // heard as it is placed, when the clips follow the song (held keys start them otherwise)
    if ((int) page.value (kSeq0 + qMode) == 0 || page.value (kSeq0 + qOn) < 0.5f)
    {
        heard = c.notes[(size_t) found].key;
        page.studio.engine.midiIn (juce::MidiMessage::noteOn (1, heard, 0.8f));
    }
}
void ClipEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0 || dragging >= (int) held.notes.size()) return;
    auto& n = held.notes[(size_t) dragging];
    const double at = xBeat (e.position.x, held.beats);
    if (resizing)
        n.length = std::max (snap, std::round ((at - n.start) / snap) * snap);
    else
    {
        n.start = juce::jlimit (0.0, held.beats - snap, std::round ((at - grabOffset) / snap) * snap);
        n.key = yKey (e.position.y);
    }
    store (held);
    repaint();
}
void ClipEditor::mouseUp (const juce::MouseEvent&)
{
    if (heard >= 0) page.studio.engine.midiIn (juce::MidiMessage::noteOff (1, heard));
    heard = -1;
    dragging = -1;
    page.studio.doc.endJoin();
    repaint();
}

// ---------------------------------------------------------------- the EQ and the multiband pictures
namespace
{
// how much the EQ lifts or cuts at a frequency, in dB, as the engine's filters do it
double eqDb (const SerratedPage& page, double hz);
}
juce::Point<float> EqView::handle (int band) const
{
    const auto v = [&] (int f) { return page.value (kEq0 + f); };
    switch (band)
    {
        case 0: return { freqX (v (eqLowCut)), dbY (0) };
        case 1: return { freqX (v (eqLowFreq)), dbY (v (eqLowGain)) };
        case 2: return { freqX (v (eqMid1Freq)), dbY (v (eqMid1Gain)) };
        case 3: return { freqX (v (eqMid2Freq)), dbY (v (eqMid2Gain)) };
        case 4: return { freqX (v (eqHighFreq)), dbY (v (eqHighGain)) };
        default: return { freqX (v (eqHighCut)), dbY (0) };
    }
}
int EqView::hit (juce::Point<float> at) const
{
    int best = -1;
    float d = 14;
    for (int b = 0; b < 6; ++b)
        if (at.getDistanceFrom (handle (b)) < d) d = at.getDistanceFrom (handle (b)), best = b;
    return best;
}
void EqView::paint (juce::Graphics& g)
{
    g.setColour (col::black.withAlpha (0.4f));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6);
    g.setColour (col::white.withAlpha (0.06f));
    for (float hz : { 100.0f, 1000.0f, 10000.0f }) g.drawVerticalLine ((int) freqX (hz), 0, (float) getHeight());
    for (float db : { -12.0f, 0.0f, 12.0f }) g.drawHorizontalLine ((int) dbY (db), 0, (float) getWidth());
    const bool on = page.value (kEq0 + eqOn) > 0.5f;
    juce::Path p;
    for (int x = 0; x <= getWidth(); x += 2)
    {
        const float y = dbY ((float) juce::jlimit (-24.0, 24.0, eqDb (page, xFreq ((float) x))));
        x == 0 ? p.startNewSubPath (0, y) : p.lineTo ((float) x, y);
    }
    g.setColour (on ? kSteel() : col::textSoft.withAlpha (0.4f));
    g.strokePath (p, juce::PathStrokeType (2));
    const char* names[] = { "CUT", "LOW", "1", "2", "HIGH", "CUT" };
    for (int b = 0; b < 6; ++b)
    {
        const auto c = handle (b);
        g.setColour (b == dragging ? col::text : kRed());
        g.fillEllipse (juce::Rectangle<float> (12, 12).withCentre (c));
        g.setColour (col::textSoft);
        g.setFont (uiFont (10.5f, true));
        g.drawText (names[b], juce::Rectangle<float> (40, 12).withCentre (c.translated (0, -14)).constrainedWithin (getLocalBounds().toFloat()), juce::Justification::centred);
    }
    g.setFont (uiFont (11.5f));
    g.drawText (on ? "Drag the dots. The wheel over a bell makes it wider or narrower" : "EQ is off: turn it on to hear it", getLocalBounds().reduced (10, 6), juce::Justification::bottomLeft);
}
void EqView::mouseDown (const juce::MouseEvent& e)
{
    dragging = hit (e.position);
    if (dragging >= 0 && page.value (kEq0 + eqOn) < 0.5f) page.set (kEq0 + eqOn, 1);
    repaint();
}
void EqView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0) return;
    static const int freq[] = { eqLowCut, eqLowFreq, eqMid1Freq, eqMid2Freq, eqHighFreq, eqHighCut }, gain[] = { -1, eqLowGain, eqMid1Gain, eqMid2Gain, eqHighGain, -1 };
    const auto& fi = infoOf (kEq0 + freq[dragging]);
    page.set (kEq0 + freq[dragging], juce::jlimit (fi.min, fi.max, xFreq (e.position.x)));
    if (gain[dragging] >= 0) page.set (kEq0 + gain[dragging], juce::jlimit (-18.0f, 18.0f, std::round (yDb (e.position.y) * 2) / 2));
    page.refresh();
}
void EqView::mouseUp (const juce::MouseEvent&)
{
    dragging = -1;
    page.studio.doc.endJoin();
    repaint();
}
void EqView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int b = hit (e.position);
    if (b != 2 && b != 3) return;
    const int q = kEq0 + (b == 2 ? eqMid1Q : eqMid2Q);
    page.set (q, juce::jlimit (0.2f, 12.0f, page.value (q) * (w.deltaY > 0 ? 1.15f : 1 / 1.15f)));
    page.studio.doc.endJoin();
    page.refresh();
}
namespace
{
double eqDb (const SerratedPage& page, double hz)
{
    const auto v = [&] (int f) { return (double) page.value (kEq0 + f); };
    Biquad b[8];
    b[0].highPass (v (eqLowCut), 0.5412, 48000);
    b[1].highPass (v (eqLowCut), 1.3066, 48000);
    b[2].shelf (false, v (eqLowFreq), v (eqLowGain), 48000);
    b[3].bell (v (eqMid1Freq), v (eqMid1Q), v (eqMid1Gain), 48000);
    b[4].bell (v (eqMid2Freq), v (eqMid2Q), v (eqMid2Gain), 48000);
    b[5].shelf (true, v (eqHighFreq), v (eqHighGain), 48000);
    b[6].lowPass (v (eqHighCut), 0.5412, 48000);
    b[7].lowPass (v (eqHighCut), 1.3066, 48000);
    const bool use[8] = { v (eqLowCut) > 20.5, v (eqLowCut) > 20.5, true, true, true, true, v (eqHighCut) < 19990, v (eqHighCut) < 19990 };
    const std::complex<double> z = std::polar (1.0, -juce::MathConstants<double>::twoPi * hz / 48000);
    double db = 0;
    for (int i = 0; i < 8; ++i)
        if (use[i])
        {
            const auto h = (b[i].b0 + b[i].b1 * z + b[i].b2 * z * z) / (1.0 + b[i].a1 * z + b[i].a2 * z * z);
            db += 20 * std::log10 (std::max (1e-6, std::abs (h)));
        }
    return db;
}
}
void MbView::paint (juce::Graphics& g)
{
    g.setColour (col::black.withAlpha (0.4f));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6);
    const float x1 = freqX (page.value (kMb0 + mbLowX)), x2 = freqX (std::max (page.value (kMb0 + mbHighX), page.value (kMb0 + mbLowX) * 1.5f));
    const float edges[4] = { 0, x1, x2, (float) getWidth() };
    const char* names[] = { "LOW", "MID", "HIGH" };
    const bool on = page.value (kMb0 + mbOn) > 0.5f;
    for (int b = 0; b < 3; ++b)
    {
        const auto cell = juce::Rectangle<float> (edges[b], 0, edges[b + 1] - edges[b], (float) getHeight()).reduced (3, 6);
        const float down = page.value (kMb0 + mbLowDown + b * 3), up = page.value (kMb0 + mbLowUp + b * 3), gain = page.value (kMb0 + mbLowGain + b * 3);
        g.setColour ((b == 1 ? kMod() : b == 0 ? kRed() : kRave()).withAlpha (on ? 0.18f : 0.07f));
        g.fillRoundedRectangle (cell, 5);
        // how hard it pushes down (from the top) and lifts up (from the bottom)
        g.setColour (kRed().withAlpha (on ? 0.6f : 0.25f));
        g.fillRect (cell.withHeight (cell.getHeight() * 0.4f * down).reduced (cell.getWidth() * 0.3f, 0));
        g.setColour (kMod().withAlpha (on ? 0.6f : 0.25f));
        g.fillRect (cell.withTrimmedTop (cell.getHeight() * (1 - 0.4f * up)).reduced (cell.getWidth() * 0.3f, 0));
        g.setColour (col::text);
        g.setFont (uiFont (13, true));
        g.drawText (names[b], cell, juce::Justification::centred);
        g.setColour (col::textSoft);
        g.setFont (uiFont (11.5f));
        g.drawText ((gain >= 0 ? "+" : "") + juce::String (gain, 1) + " dB", cell.withTrimmedTop (cell.getHeight() / 2 + 10), juce::Justification::centredTop);
    }
    g.setColour (col::text.withAlpha (0.8f));
    for (float x : { x1, x2 }) g.drawLine (x, 0, x, (float) getHeight(), 2);
    g.setColour (col::textSoft);
    g.setFont (uiFont (11.5f));
    g.drawText (on ? "Drag the lines to move where the bands split. Red: pushed down when loud. Blue: lifted when quiet" : "Multiband is off: turn it on to hear it",
                getLocalBounds().reduced (10, 6), juce::Justification::bottomLeft);
}
void MbView::mouseDown (const juce::MouseEvent& e)
{
    const float x1 = freqX (page.value (kMb0 + mbLowX)), x2 = freqX (page.value (kMb0 + mbHighX));
    dragging = std::abs (e.position.x - x1) < 10 ? 0 : std::abs (e.position.x - x2) < 10 ? 1 : -1;
}
void MbView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0) return;
    const int param = kMb0 + (dragging == 0 ? mbLowX : mbHighX);
    const auto& in = infoOf (param);
    page.set (param, juce::jlimit (in.min, in.max, xFreq (e.position.x)));
    page.refresh();
}
void MbView::mouseUp (const juce::MouseEvent&)
{
    dragging = -1;
    page.studio.doc.endJoin();
}

void TableView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (col::black.withAlpha (0.4f));
    g.fillRoundedRectangle (r, 6);
    const int table = (int) page.value (osc (oscIndex, oTable));
    const float pos = page.value (osc (oscIndex, oPos)), mod = page.modOn (osc (oscIndex, oPos));
    const bool on = page.value (osc (oscIndex, oOn)) > 0.5f;
    const int mode = (int) page.value (oscX (oscIndex, xMode));
    const auto L = juce::String::charToString ((juce::juce_wchar) ('A' + oscIndex));
    if (mode == modeMulti || (mode != modeTable && page.fileOf ("sample" + L).isNotEmpty()))
    {
        juce::String text;
        if (mode == modeMulti)
        {
            const juce::File d (page.fileOf ("multi" + L));
            const auto found = d.isDirectory() ? d.findChildFiles (juce::File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3") : juce::Array<juce::File>();
            juce::StringArray keys;
            for (int i = 0; i < std::min (8, found.size()); ++i)
            {
                const int k = noteInName (found[i].getFileNameWithoutExtension());
                keys.add (k >= 0 ? juce::MidiMessage::getMidiNoteName (k, true, true, 4) : juce::String ("?"));
            }
            text = d.isDirectory() ? juce::String (found.size()) + " samples from " + d.getFileName() + "\n" + keys.joinIntoString ("  ") + (found.size() > 8 ? "  ..." : "")
                                   : juce::String ("Multisample: no folder yet. Folder... picks one");
        }
        else
            text = juce::String (mode == modeGranular ? "Grains from " : "Colour of ") + juce::File (page.fileOf ("sample" + L)).getFileNameWithoutExtension();
        g.setColour (on ? col::text : col::textSoft);
        g.setFont (uiFont (13));
        g.drawFittedText (text, getLocalBounds().reduced (10), juce::Justification::centred, 4);
        return;
    }
    if (table >= kTableFile)
    {
        g.setColour (col::textSoft);
        g.setFont (uiFont (13));
        const auto f = page.fileOf ("table" + juce::String::charToString ((juce::juce_wchar) ('A' + oscIndex)));
        g.drawFittedText (f.isEmpty() ? juce::String ("Your file: none chosen yet. Use a file...") : "Your file: " + juce::File (f).getFileNameWithoutExtension(),
                          getLocalBounds().reduced (8), juce::Justification::centred, 3);
        return;
    }
    // frames one behind another, a little up and to the right
    const int shown = 12;
    const float dx = r.getWidth() * 0.18f / shown, dy = r.getHeight() * 0.3f / shown;
    const auto area = r.reduced (8).withTrimmedRight (r.getWidth() * 0.18f).withTrimmedTop (r.getHeight() * 0.3f);
    for (int f = shown - 1; f >= -1; --f)
    {
        const bool current = f < 0;
        const float fp = current ? pos : (float) f / (shown - 1);
        juce::Path p;
        const auto a = current ? area.translated (dx * pos * shown, -dy * pos * shown) : area.translated (dx * (float) f, -dy * (float) f);
        for (int x = 0; x <= (int) a.getWidth(); x += 2)
        {
            const float s = tableSample (table, fp, (float) x / a.getWidth());
            const float y = a.getCentreY() - s * a.getHeight() * 0.45f;
            x == 0 ? p.startNewSubPath (a.getX(), y) : p.lineTo (a.getX() + (float) x, y);
        }
        g.setColour (current ? (on ? kRed() : col::textSoft) : kSteel().withAlpha (0.12f + 0.02f * (float) f));
        g.strokePath (p, juce::PathStrokeType (current ? 2.2f : 1.0f));
    }
    g.setColour (col::textSoft);
    g.setFont (uiFont (11.5f));
    g.drawText (juce::String (juce::roundToInt (pos * 100)) + "%" + (mod != 0 ? "  (moved)" : ""), getLocalBounds().reduced (6, 3), juce::Justification::bottomRight);
}
void TableView::mouseDown (const juce::MouseEvent&)
{
    startPos = page.value (osc (oscIndex, oPos));
}
void TableView::mouseDrag (const juce::MouseEvent& e)
{
    page.set (osc (oscIndex, oPos), juce::jlimit (0.0f, 1.0f, startPos - (float) e.getDistanceFromDragStartY() / 200.0f));
    page.refresh();
}
void TableView::mouseUp (const juce::MouseEvent&)
{
    page.studio.doc.endJoin();
}

void WaveView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (col::black.withAlpha (0.45f));
    g.fillRoundedRectangle (r.toFloat(), 6);
    const int l = page.selectedLayer;
    const auto a = page.layerAsset (l);
    if (a == nullptr || a->peaks.empty())
    {
        g.setColour (col::textSoft);
        g.setFont (uiFont (14));
        g.drawFittedText (page.fileOf ("layer" + juce::String (l + 1)).isEmpty() ? "Layer " + juce::String (l + 1) + " is empty. Drop a sound here, or double-click one in the list"
                                                                                  : juce::String ("Loading..."),
                          r.reduced (12), juce::Justification::centred, 2);
        return;
    }
    const int pairs = (int) a->peaks.size() / 2;
    const float mid = (float) r.getCentreY(), half = (float) r.getHeight() * 0.45f;
    g.setColour (kRave().withAlpha (0.85f));
    for (int x = 0; x < r.getWidth(); ++x)
    {
        const int i0 = juce::jlimit (0, pairs - 1, (int) (xToPos ((float) x) * (float) pairs)), i1 = juce::jlimit (i0, pairs - 1, (int) (xToPos ((float) x + 1) * (float) pairs));
        float lo = 0, hi = 0;
        for (int i = i0; i <= i1; ++i) lo = std::min (lo, a->peaks[(size_t) i * 2]), hi = std::max (hi, a->peaks[(size_t) i * 2 + 1]);
        g.drawVerticalLine (r.getX() + x, mid - hi * half, mid - lo * half + 1);
    }
    const bool loop = page.value (layer (l, yLoop)) > 0.5f;
    const auto marker = [&] (float p, const char* label, juce::Colour c)
    {
        const float x = posToX (p);
        if (x < 0 || x > (float) getWidth()) return;
        g.setColour (c);
        g.drawLine (x, 0, x, (float) getHeight(), 1.5f);
        g.fillRect (x, 0.0f, 14.0f, 14.0f);
        g.setColour (col::black);
        g.setFont (uiFont (11, true));
        g.drawText (label, juce::Rectangle<float> (x, 0, 14, 14), juce::Justification::centred);
    };
    if (loop)
    {
        g.setColour (kRave().withAlpha (0.08f));
        const float x0 = posToX (page.value (layer (l, yLoopStart))), x1 = posToX (page.value (layer (l, yLoopEnd)));
        g.fillRect (juce::Rectangle<float> (x0, 0, x1 - x0, (float) getHeight()));
        marker (page.value (layer (l, yLoopStart)), "L", col::white);
        marker (page.value (layer (l, yLoopEnd)), "E", col::white);
    }
    marker (page.value (layer (l, yStart)), "S", col::themed (0xffffb020));
    g.setColour (col::textSoft);
    g.setFont (uiFont (11.5f));
    g.drawText (juce::String (a->seconds(), 2) + " s" + (zoom > 1 ? "   zoom " + juce::String (zoom, 1) : juce::String()), r.reduced (6, 3), juce::Justification::bottomRight);
}
void WaveView::mouseDown (const juce::MouseEvent& e)
{
    const int l = page.selectedLayer;
    const float p = xToPos ((float) e.x);
    if (e.mods.isCtrlDown() && e.mods.isRightButtonDown())
    {
        page.set (layer (l, yLoop), 1);
        page.set (layer (l, yLoopEnd), p);
        dragging = 2;
    }
    else if (e.mods.isCtrlDown())
    {
        page.set (layer (l, yLoop), 1);
        page.set (layer (l, yLoopStart), p);
        dragging = 1;
    }
    else if (e.mods.isShiftDown())
    {
        page.set (layer (l, yStart), p);
        dragging = 0;
    }
    else
    {
        // the nearest marker
        const float points[3] = { page.value (layer (l, yStart)), page.value (layer (l, yLoopStart)), page.value (layer (l, yLoopEnd)) };
        const bool loop = page.value (layer (l, yLoop)) > 0.5f;
        dragging = -1;
        float best = 12;
        for (int k = 0; k < 3; ++k)
        {
            if (k > 0 && ! loop) continue;
            if (const float d = std::abs (posToX (points[k]) - (float) e.x); d < best) best = d, dragging = k;
        }
    }
    page.refresh();
}
void WaveView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0) return;
    const int fields[3] = { yStart, yLoopStart, yLoopEnd };
    page.set (layer (page.selectedLayer, fields[dragging]), xToPos ((float) e.x));
    page.refresh();
}
void WaveView::mouseUp (const juce::MouseEvent&)
{
    dragging = -1;
    page.studio.doc.endJoin();
}
void WaveView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float at = xToPos ((float) e.x);
    zoom = juce::jlimit (1.0f, 64.0f, zoom * (w.deltaY > 0 ? (e.mods.isShiftDown() ? 1.1f : 1.4f) : 1 / (e.mods.isShiftDown() ? 1.1f : 1.4f)));
    offset = juce::jlimit (0.0f, 1 - 1 / zoom, at - (float) e.x / (float) getWidth() / zoom);
    repaint();
}
void WaveView::filesDropped (const juce::StringArray& f, int, int)
{
    if (! f.isEmpty()) page.loadLayer (page.selectedLayer, f[0]);
}
void WaveView::itemDropped (const SourceDetails& d)
{
    page.loadLayer (page.selectedLayer, d.description.toString().fromFirstOccurrenceOf ("sample:", false, false));
}

void LayerList::paint (juce::Graphics& g)
{
    const int h = rowH();
    for (int l = 0; l < kLayers; ++l)
    {
        auto r = juce::Rectangle<int> (0, l * h, getWidth(), h).reduced (0, 1);
        const bool sel = l == page.selectedLayer, on = page.value (layer (l, yOn)) > 0.5f;
        const auto path = page.fileOf ("layer" + juce::String (l + 1));
        g.setColour (sel ? kRave().withAlpha (0.22f) : col::white.withAlpha (l % 2 == 0 ? 0.04f : 0.02f));
        g.fillRoundedRectangle (r.toFloat(), 4);
        g.setColour (on && path.isNotEmpty() ? kRave() : col::textSoft.withAlpha (0.5f));
        g.fillEllipse (r.removeFromLeft (h).toFloat().reduced ((float) h * 0.32f));
        g.setColour (sel ? col::text : col::textSoft);
        g.setFont (uiFont (std::min (14.0f, (float) h * 0.6f), sel));
        g.drawText (juce::String (l + 1), r.removeFromLeft (22), juce::Justification::centredLeft);
        g.drawFittedText (path.isEmpty() ? juce::String ("empty") : juce::File (path).getFileNameWithoutExtension(), r.reduced (2, 0), juce::Justification::centredLeft, 1, 0.8f);
    }
}
void LayerList::mouseDown (const juce::MouseEvent& e)
{
    const int l = rowAt (e.y);
    if (e.x < rowH() && page.fileOf ("layer" + juce::String (l + 1)).isNotEmpty())
    {
        page.set (layer (l, yOn), page.value (layer (l, yOn)) > 0.5f ? 0.0f : 1.0f);
        page.studio.doc.endJoin();
    }
    page.selectLayer (l);
    if (e.mods.isPopupMenu()) page.layerMenu (l);
    if (e.getNumberOfClicks() > 1 && page.fileOf ("layer" + juce::String (l + 1)).isEmpty()) page.chooseLayerFile (l);
}
void LayerList::filesDropped (const juce::StringArray& f, int, int y)
{
    const int l = rowAt (y);
    for (int i = 0; i < f.size() && l + i < kLayers; ++i) page.loadLayer (l + i, f[i]);
}
void LayerList::itemDropped (const SourceDetails& d)
{
    page.loadLayer (rowAt (d.localPosition.y), d.description.toString().fromFirstOccurrenceOf ("sample:", false, false));
}

Browser::Browser (SerratedPage& p) : page (p)
{
    search.setTextToShowWhenEmpty ("Search your samples: stab, hoover, vox...", col::textSoft);
    search.setTitle ("Search samples");
    search.onTextChange = [this] { gen = -1, update(); };
    addAndMakeVisible (search);
    shape.addItem ("Hits", 1);
    shape.addItem ("Loops", 2);
    shape.addItem ("All", 3);
    shape.setSelectedId (1, juce::dontSendNotification);
    shape.setTitle ("Which samples");
    shape.onChange = [this] { gen = -1, update(); };
    addAndMakeVisible (shape);
    list.setRowHeight (24);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (list);
}
void Browser::update()
{
    auto all = page.studio.samples.get();
    if (all == nullptr) return;
    const int g = page.studio.samples.generation() * 7 + shape.getSelectedId();
    if (g == gen) return;
    gen = g;
    SampleIndex::Query q;
    q.words = search.getText();
    q.shape = shape.getSelectedId() == 3 ? 0 : shape.getSelectedId();
    const auto hits = SampleIndex::find (*all, q);
    found.clear();
    names.clear();
    for (int i = 0; i < std::min ((int) hits.size(), 2000); ++i)
    {
        const auto& s = all->samples[(size_t) hits[(size_t) i]];
        if (s.cloud) continue;
        found.push_back (s.path);
        names.push_back (s.name);
    }
    list.updateContent();
    list.repaint();
}
void Browser::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (row >= (int) names.size()) return;
    if (selected) g.fillAll (kRave().withAlpha (0.2f));
    g.setColour (col::text);
    g.setFont (uiFont (13));
    g.drawFittedText (names[(size_t) row], 6, 0, w - 8, h, juce::Justification::centredLeft, 1, 0.8f);
}
void Browser::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    use (row);
}
void Browser::use (int row)
{
    if (row >= 0 && row < (int) found.size()) page.loadLayer (page.selectedLayer, found[(size_t) row]);
}
void Browser::selectedRowsChanged (int row)
{
    if (row >= 0 && row < (int) found.size()) page.studio.preview (juce::File (found[(size_t) row]));
}
juce::var Browser::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    if (rows.isEmpty() || rows[0] >= (int) found.size()) return {};
    return "sample:" + found[(size_t) rows[0]];
}

void DestButton::clicked()
{
    // every control the matrix can move, in groups, the way they sit on the blade
    juce::PopupMenu m;
    m.addItem (1, "Off");
    std::map<juce::String, juce::PopupMenu> groups;
    juce::StringArray order;
    const auto& d = destinations();
    for (int i = 0; i < (int) d.size(); ++i)
    {
        const juce::String name = infoOf (d[(size_t) i]).name;
        const auto words = juce::StringArray::fromTokens (name, " ", "");
        juce::String group;
        if (words.size() >= 2 && (words[1].containsOnly ("0123456789") || words[1].length() == 1))
            group = words[0] + " " + words[1];
        else if (words[0] == "Rave")
            group = "Rave delay";
        else if (words[0] == "Sub" || words[0] == "Noise")
            group = words[0];
        else
            group = "Playing and effects";
        if (! order.contains (group)) order.add (group);
        groups[group].addItem (i + 2, name);
    }
    for (auto& gname : order) m.addSubMenu (gname, groups[gname]);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*this),
                     [this] (int r)
                     {
                         if (r <= 0) return;
                         page.set (slot (slotIndex, mDest), (float) (r - 1));
                         page.studio.doc.endJoin();
                     });
}
}

std::unique_ptr<Page> makeSerratedPage (Studio& s, Shell& sh)
{
    return std::make_unique<SerratedPage> (s, sh);
}
}
