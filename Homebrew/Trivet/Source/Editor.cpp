#include "LoopbladeSkin.h"
#include "Processor.h"
#include <functional>
using namespace juce;
juce::String hostWindowTitle (void* nativeHandle);

// Year-2000 chrome: light steel-blue metal, glass screens, cut corners.
namespace col { const Colour paper (lbskin::tone (0xffb9cfe6)), sheet (lbskin::tone (0xffeaf4fd)), ink (lbskin::tone (0xff0b2545)), soft (lbskin::tone (0xff53708f)), line (lbskin::tone (0xffa9c3de)), eq (lbskin::tone (0xff0077c2)), comp (lbskin::tone (0xff2340b8)), rev (lbskin::tone (0xff6450d2)), go (lbskin::tone (0xff0093b8)); }
static Font fnt (float h, bool b = false) { return Font (FontOptions ("Bahnschrift", h, b ? Font::bold : Font::plain)); }
static Path cut (Rectangle<float> r, float c)     // rectangle with two cut corners
{
    Path p; p.startNewSubPath (r.getX() + c, r.getY()); p.lineTo (r.getRight(), r.getY()); p.lineTo (r.getRight(), r.getBottom() - c); p.lineTo (r.getRight() - c, r.getBottom()); p.lineTo (r.getX(), r.getBottom()); p.lineTo (r.getX(), r.getY() + c); p.closeSubPath(); return p;
}
static ColourGradient metal (Rectangle<float> r, bool hot = false)   // horizon-line chrome
{
    ColourGradient g (lbskin::tone (juce::Colours::white), r.getX(), r.getY(), hot ? lbskin::tone (0xffd9efff) : lbskin::tone (0xffdceafa), r.getX(), r.getBottom(), false);
    g.addColour (0.42, lbskin::tone ((juce::uint32) (hot ? 0xffd2ebff : 0xffd3e3f3))); g.addColour (0.50, lbskin::tone ((juce::uint32) (hot ? 0xff93c4ee : 0xff9fbcd9))); g.addColour (0.56, lbskin::tone ((juce::uint32) (hot ? 0xffabd5f7 : 0xffb3cce4))); return g;
}
static void chromeKey (Graphics& g, Rectangle<float> r, Colour c, bool on, bool hover, bool arm)
{
    const float q = jmin (7.f, r.getHeight() * 0.3f); const auto p = cut (r, q);
    if (on) { ColourGradient gr (c.brighter (0.35f), r.getX(), r.getY(), c.darker (0.25f), r.getX(), r.getBottom(), false); gr.addColour (0.48, c); gr.addColour (0.52, c.darker (0.2f)); g.setGradientFill (gr); }
    else g.setGradientFill (metal (r, hover));
    g.fillPath (p); g.setColour (lbskin::tone (juce::Colours::white).withAlpha (on ? 0.35f : 0.8f)); g.strokePath (cut (r.reduced (1.2f), q), PathStrokeType (0.9f));
    g.setColour (arm ? lbskin::tone (0xffff7a1a) : on ? c.darker (0.5f) : lbskin::tone (0xff5f82a8)); g.strokePath (p, PathStrokeType (arm ? 2.6f : 1.1f));
}
static void glass (Graphics& g, Rectangle<float> r)   // screen reflection + frame, drawn over a display
{
    Path s; s.startNewSubPath (r.getX(), r.getY()); s.lineTo (r.getX() + r.getWidth() * 0.62f, r.getY()); s.lineTo (r.getX() + r.getWidth() * 0.42f, r.getBottom()); s.lineTo (r.getX(), r.getBottom()); s.closeSubPath();
    g.setGradientFill (ColourGradient (lbskin::tone (juce::Colours::white).withAlpha (0.28f), r.getX(), r.getY(), lbskin::tone (juce::Colours::white).withAlpha (0.02f), r.getX(), r.getBottom(), false)); g.fillPath (s);
    g.setColour (lbskin::tone (0xff3f6690)); g.drawRect (r, 1.6f); g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.75f)); g.drawRect (r.reduced (1.6f), 0.8f);
}
static void screen (Graphics& g, Rectangle<float> r) { g.setGradientFill (ColourGradient (lbskin::tone (0xfff4faff), r.getX(), r.getY(), lbskin::tone (0xffc9e1f6), r.getX(), r.getBottom(), false)); g.fillRect (r); }
static String fmt (int p, float v)
{
    const auto& d = pdef (p);
    if (d.type == 'C') return pchoices (p)[roundToInt (v)]; if (d.type == 'B') return v > 0.5f ? "On" : "Off";
    const String u (d.unit);
    if (u == "Hz" && v >= 1000) return String (v / 1000, v >= 10000 ? 1 : 2) + " k"; if (u == "Hz") return (v < 100 ? String (v, 1) : String (roundToInt (v))) + " Hz";
    if (u == "ms") return v >= 1000 ? String (v / 1000, 2) + " s" : (v < 10 ? String (v, 1) : String (roundToInt (v))) + " ms"; if (u == "%") return String (roundToInt (v)) + "%"; if (u == ":1") return String (v, 1) + ":1";
    if (u == "dB") return (v > 0 ? "+" : "") + String (v, 1); return String (v, 2) + (u.isEmpty() ? "" : " " + u);
}


static String helpText (int i)
{
    const String id (pdef (i).id); static const StringPairArray h = [] { StringPairArray a; auto p = [&] (const char* k, const char* t) { a.set (k, t); };
        p ("shape", "What kind of EQ curve this band is. Bell boosts or cuts around a point. Shelves tilt everything above or below. Cuts remove lows or highs."); p ("freq", "Which pitch area the band works on. Low numbers are bass, high numbers are treble."); p ("gain", "How much louder or quieter this area gets."); p ("q", "How narrow the band is. Higher is narrower."); p ("slope", "How steep a low or high cut is."); p ("place", "Which part of the stereo image the band affects: everything, left, right, the centre (mid) or the edges (side).");
        p ("focus", "Act on everything, only on hits (transient), or only on the held part (sustain)."); p ("mode", "Static stays put. Dynamic moves only when the sound gets loud. Spectral ducks only the harsh peaks inside the band."); p ("range", "The most this is allowed to turn the sound down or up."); p ("thr", "How loud the area must be before a dynamic band reacts."); p ("auto", "Sets the threshold for you by following the level."); p ("ratio", "How firmly levels over the threshold are held back. 2:1 is gentle, 10:1 is hard."); p ("atk", "How quickly it reacts. Slower lets hits punch through."); p ("rel", "How quickly it lets go again."); p ("ext", "React to the sidechain input instead of this track."); p ("track", "The band follows the note being played."); p ("on", "Turns the selected EQ band on or off.");
        p ("eqOn", "Turns the whole EQ on or off."); p ("gScale", "Makes every EQ move bigger or smaller at once. 50% is half as strong."); p ("gShift", "Slides every EQ band up or down in pitch."); p ("gChar", "Adds a little analog-style colour."); p ("gDrive", "How hard the colour stage is pushed."); p ("gOrder", "Whether EQ or compression comes first."); p ("gLat", "Zero for playing live. Mix gives the smoothest spectral processing but adds delay."); p ("gOS", "Cleaner saturation and fast compression for more CPU."); p ("gMatch", "Keeps the output as loud as the input, so louder does not trick you into thinking better."); p ("gIn", "Level going in."); p ("gOut", "Level coming out."); p ("gMix", "Blend between untouched and processed."); p ("gBypass", "Hear the original."); p ("gAmount", "How much of the one-click result is applied.");
        p ("cOn", "Turns the compressor on. It evens out loud and quiet parts."); p ("cStyle", "The compressor's personality, from invisible (Clean) to pumping."); p ("cThr", "Sounds louder than this get turned down."); p ("cAuto", "Sets the threshold for you by following the level."); p ("cRatio", "How firmly loud parts are held back."); p ("cKnee", "How gradually compression starts."); p ("cRange", "The most it may turn the sound down."); p ("cAtk", "How fast it clamps down. Slower keeps more punch."); p ("cRel", "How fast it lets go. Too fast can pump."); p ("cHold", "Waits this long before letting go. Usually near zero."); p ("cLook", "Sees peaks slightly early. Adds delay."); p ("cMix", "Blend in the uncompressed sound (parallel compression)."); p ("cMake", "Makes up the level lost to compression."); p ("cAutoMk", "Makes up the lost level automatically."); p ("cLink", "How much both sides compress together."); p ("cProtect", "Keeps drum hits from being flattened."); p ("cUpThr", "Parts quieter than this can be lifted."); p ("cUpAmt", "How much quiet parts are lifted."); p ("cExt", "Compress this track when the sidechain track plays, for example ducking to a kick."); p ("cSync", "Release in time with the song."); p ("cListen", "Hear exactly what the compressor is reacting to.");
        p ("rOn", "Turns the reverb on. It adds a sense of space."); p ("rSize", "How big the room is."); p ("rDecay", "How long the reverb rings."); p ("rPre", "Gap before the reverb. More keeps the sound up front."); p ("rMix", "How much reverb you hear."); p ("rWidth", "How wide the reverb spreads."); p ("rDist", "How far away the sound seems."); p ("rER", "Level of the first reflections."); p ("rModD", "Movement in the tail. Adds lushness."); p ("rModR", "Speed of that movement."); p ("rDuck", "Turns the reverb down while the sound plays, so it stays clear."); p ("rGate", "Cuts the reverb off suddenly."); p ("rFreeze", "Holds the reverb forever."); p ("rLC", "Removes lows from the reverb, to avoid mud."); p ("rHC", "Removes highs from the reverb."); p ("rDecSync", "Set the decay length to the song tempo."); p ("rPreSync", "Set the predelay to the song tempo."); return a; }();
    const auto t = h[id]; return t.isNotEmpty() ? t : pname (i) + ". Drag to change, double-click to reset, right-click for MIDI learn.";
}

// ---------------------------------------------------------------- one control for every parameter type
struct Ctl : Component, SettableTooltipClient
{
    TrivetProcessor& p; int base; bool band; String label; Colour c; float dragStart = 0;
    Ctl (TrivetProcessor& q, int b, Colour cc, String l = {}, bool isBand = false) : p (q), base (b), band (isBand), label (l), c (cc) { if (label.isEmpty()) label = pdef (band ? b : b).name; setTooltip (pname (param()) + ". Right-click: MIDI learn, type a value."); }
    int param() const { return band ? bp (p.selBand, base) : base; }
    char type() const { return pdef (param()).type; }
    bool flat() const { return getHeight() < 40; }
    void paint (Graphics& g) override
    {
        const int i = param(); const float v = p.val (i), n = p.norm (i); auto r = getLocalBounds().toFloat().reduced (1.5f); const bool arm = p.learnTarget == i;
        const bool used = isMouseOver();
        if (type() == 'B')
        {
            const bool on = v > 0.5f; auto b = r.withSizeKeepingCentre (r.getWidth(), jmin (22.f, r.getHeight()));
            chromeKey (g, b, c, on, used, arm); g.setColour (on ? lbskin::tone (juce::Colours::white) : col::ink); g.setFont (fnt (12.5f, on)); g.drawText (label, b, Justification::centred);
        }
        else if (type() == 'C')
        {
            auto b = r.withSizeKeepingCentre (r.getWidth(), jmin (22.f, r.getHeight())); chromeKey (g, b, c, false, used, arm);
            g.setColour (col::ink); g.setFont (fnt (12.5f)); g.drawFittedText ((label.isNotEmpty() && label != "-" ? label + ": " : "") + fmt (i, v), b.reduced (7, 0).withTrimmedRight (9).toNearestInt(), Justification::centredLeft, 1, 0.75f);
            Path t; const float x = b.getRight() - 12, y = b.getCentreY() - 2; t.addTriangle (x, y, x + 7, y, x + 3.5f, y + 4.5f); g.setColour (c); g.fillPath (t);
        }
        else if (flat())
        {
            chromeKey (g, r, c, false, used, arm); g.saveState(); g.reduceClipRegion (cut (r, jmin (7.f, r.getHeight() * 0.3f))); g.setColour (c.withAlpha (0.30f)); g.fillRect (r.withWidth (r.getWidth() * n)); g.setColour (c); g.fillRect (r.getX() + r.getWidth() * n - 1, r.getY(), 2.f, r.getHeight()); g.restoreState();
            g.setColour (col::ink); g.setFont (fnt (12.5f)); g.drawText (label, r.reduced (7, 0), Justification::centredLeft); g.drawText (fmt (i, v), r.reduced (7, 0), Justification::centredRight);
        }
        else
        {
            const float lh = 15; auto top = r.removeFromTop (lh), bot = r.removeFromBottom (lh); const float d = jmin (r.getWidth(), r.getHeight()) - 4; auto k = r.withSizeKeepingCentre (d, d); const auto ce = k.getCentre(); const float rad = d * 0.5f - 2;
            const float a0 = -2.45f, a1 = 2.45f, a = a0 + n * (a1 - a0); const bool bi = pdef (i).lo < 0 && pdef (i).hi > 0; const float z = bi ? a0 + par01 (i, 0) * (a1 - a0) : a0;
            { const auto kb = k.reduced (5); g.setColour (lbskin::tone (0xff3f6690).withAlpha (0.35f)); g.fillEllipse (kb.translated (0.8f, 2.f)); g.setGradientFill (metal (kb, used)); g.fillEllipse (kb); g.setColour (lbskin::tone (0xff4a6f98)); g.drawEllipse (kb, used ? 1.8f : 1.2f);
              const auto cap = kb.reduced (kb.getWidth() * 0.17f); ColourGradient cg (lbskin::tone (juce::Colours::white), cap.getX() + cap.getWidth() * 0.32f, cap.getY() + cap.getHeight() * 0.25f, lbskin::tone (0xff8fb0d2), cap.getRight(), cap.getBottom(), true); cg.addColour (0.45, lbskin::tone (0xffd8e8f8)); g.setGradientFill (cg); g.fillEllipse (cap); g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.8f)); g.drawEllipse (cap, 0.9f); }
            Path t; t.addCentredArc (ce.x, ce.y, rad, rad, 0, a0, a1, true); g.setColour (lbskin::tone (0xff7f9fc2).withAlpha (0.55f)); g.strokePath (t, PathStrokeType (3.2f)); Path f; f.addCentredArc (ce.x, ce.y, rad, rad, 0, jmin (z, a), jmax (z, a), true); g.setColour (c.withAlpha (0.22f)); g.strokePath (f, PathStrokeType (6.5f)); g.setColour (c); g.strokePath (f, PathStrokeType (3.2f));
            g.setColour (col::ink); g.drawLine (Line<float> (ce.getPointOnCircumference (rad * 0.25f, a), ce.getPointOnCircumference (rad - 5, a)), 2.2f);
            if (arm) { g.setColour (lbskin::tone (0xffff7a1a)); g.drawEllipse (k.reduced (1), 2.5f); }
            g.setColour (col::ink); g.setFont (fnt (12)); g.drawFittedText (label, top.toNearestInt(), Justification::centred, 1, 0.7f); g.setFont (fnt (12, true)); g.drawFittedText (fmt (i, v), bot.toNearestInt(), Justification::centred, 1, 0.8f);
        }
        const auto m = p.mapLabel (i); if (m.isNotEmpty() && ! flat() && type() == 'F') { g.setColour (col::go.darker (0.3f)); g.setFont (fnt (9.5f, true)); g.drawText (m, getLocalBounds().removeFromBottom (28).removeFromTop (12), Justification::centredRight); }
    }
    float par01 (int i, float v) const { return p.par[i]->convertTo0to1 (v); }
    void mouseEnter (const MouseEvent&) override { repaint(); } void mouseExit (const MouseEvent&) override { repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        const int i = param();
        if (e.mods.isPopupMenu()) { menu(); return; }
        if (type() == 'B') { if (i != gp (gBypass)) p.pushUndo(); p.set (i, p.val (i) > 0.5f ? 0.f : 1.f); }
        else if (type() == 'C')
        {
            PopupMenu m; auto ch = pchoices (i); for (int k = 0; k < ch.size(); ++k) m.addItem (k + 1, ch[k], true, k == roundToInt (p.val (i)));
            Component::SafePointer<Ctl> s (this); m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [s, i] (int r) { if (s && r > 0) { s->p.pushUndo(); s->p.set (i, (float) (r - 1)); s->repaint(); } });
        }
        else { dragStart = p.norm (i); pushed = false; p.par[i]->beginChangeGesture(); dragging = true; }
        repaint();
    }
    bool dragging = false, pushed = false; int dragP = 0;
    void mouseDrag (const MouseEvent& e) override { if (! dragging) return; if (! pushed) { p.pushUndo(); pushed = true; } const float s = e.mods.isShiftDown() ? 0.0008f : 0.005f; const float d = flat() ? (float) e.getDistanceFromDragStartX() : (float) -e.getDistanceFromDragStartY(); p.par[param()]->setValueNotifyingHost (jlimit (0.f, 1.f, dragStart + d * s)); repaint(); }
    void mouseUp (const MouseEvent&) override { if (dragging) { dragging = false; p.par[param()]->endChangeGesture(); } }
    void mouseDoubleClick (const MouseEvent&) override { if (type() == 'F') { p.pushUndo(); p.set (param(), defaultValue (param())); repaint(); } }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override { if (type() == 'F') p.setNorm (param(), p.norm (param()) + w.deltaY * (e.mods.isShiftDown() ? 0.02f : 0.1f)); repaint(); }
    void menu()
    {
        const int i = param(); const auto l = p.mapLabel (i); PopupMenu m; m.addItem (1, "MIDI learn" + (l.isNotEmpty() ? "  (now " + l + ")" : String())); m.addItem (2, "Forget mapping", l.isNotEmpty()); m.addItem (3, "Reset to default"); if (type() == 'F') m.addItem (4, "Type a value...");
        Component::SafePointer<Ctl> s (this); m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [s, i] (int r) { if (! s) return; if (r == 1) s->p.learnTarget = i; else if (r == 2) s->p.forget (i); else if (r == 3) { s->p.pushUndo(); s->p.set (i, defaultValue (i)); } else if (r == 4) s->typeIn(); s->repaint(); });
    }
    std::unique_ptr<TextEditor> te;
    void typeIn()
    {
        te = std::make_unique<TextEditor>(); addAndMakeVisible (*te); te->setBounds (getLocalBounds().withSizeKeepingCentre (getWidth(), 24)); te->setText (String (p.val (param()), 2)); te->setFont (fnt (14)); te->setColour (TextEditor::backgroundColourId, lbskin::tone (juce::Colours::white)); te->setColour (TextEditor::textColourId, col::ink); te->selectAll(); te->grabKeyboardFocus();
        auto done = [this] (bool ok) { if (te == nullptr) return; auto t = te->getText().toLowerCase(); Component::SafePointer<Ctl> s (this); if (ok) p.pushUndo(); if (ok) p.set (param(), jlimit (pdef (param()).lo, pdef (param()).hi, t.getFloatValue() * (t.containsChar ('k') ? 1000.f : 1.f))); MessageManager::callAsync ([s] { if (s) { s->te.reset(); s->repaint(); } }); };
        te->onReturnKey = [done] { done (true); }; te->onEscapeKey = [done] { done (false); }; te->onFocusLost = [done] { done (true); };
    }
};

struct Btn : Component, SettableTooltipClient
{
    String t; Colour c; std::function<void()> fn; std::function<bool()> lit; std::function<void()> alt; int learn = -1; TrivetProcessor* p = nullptr; float fs = 12.5f;
    Btn (String s, Colour cc, std::function<void()> f, std::function<bool()> l = {}) : t (s), c (cc), fn (f), lit (l) {}
    void paint (Graphics& g) override { auto r = getLocalBounds().toFloat().reduced (1.5f); const bool on = lit && lit(); const bool arm = p && learn >= 0 && p->learnTarget == learn; chromeKey (g, r, c, on, isMouseOver(), arm); if (fs > 16) { g.setColour (c.withAlpha (on ? 0.9f : 0.5f)); g.strokePath (cut (r.reduced (4), 6), PathStrokeType (1.6f)); } g.setColour (on ? lbskin::tone (juce::Colours::white) : col::ink); g.setFont (fnt (fs, true)); g.drawFittedText (t, r.toNearestInt().reduced (3, 0), Justification::centred, 2, 0.8f); }
    void mouseEnter (const MouseEvent&) override { repaint(); } void mouseExit (const MouseEvent&) override { repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && learn >= 0 && p) { PopupMenu m; const auto l = p->mapLabel (learn); m.addItem (1, "MIDI learn" + (l.isNotEmpty() ? "  (now " + l + ")" : String())); m.addItem (2, "Forget mapping", l.isNotEmpty()); Component::SafePointer<Btn> s (this); m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [s] (int r) { if (s && r == 1) s->p->learnTarget = s->learn; if (s && r == 2) s->p->forget (s->learn); }); return; }
        if (e.mods.isPopupMenu() && alt) { alt(); return; }
        if (fn) fn(); repaint();
    }
};

// ---------------------------------------------------------------- big simple knobs
struct Quick : Component
{
    TrivetProcessor& p; int k; float start = 0; bool pushed = false; Quick (TrivetProcessor& q, int i) : p (q), k (i) {}
    static const char* name (int k) { static const char* n[5] = { "BODY", "CLARITY", "AIR", "SQUEEZE", "SPACE" }; return n[k]; }
    static const char* help (int k) { static const char* n[5] = { "Warmth and weight. Turns the low end up or down.", "Presence. Brings the sound forward or pushes it back.", "Sparkle at the very top.", "Evens out the level using the compressor, with automatic threshold and makeup. It takes over those compressor settings.", "Adds reverb using the current room." }; return n[k]; }
    void paint (Graphics& g) override
    {
        const float v = p.quickGet (k); const bool bi = k < 3; static const uint32 cs[5] = { 0xff2b62f0, 0xffe8a100, 0xffec3f8c, 0xff2340b8, 0xff6450d2 }; const Colour c (lbskin::tone (cs[k]));
        auto r = getLocalBounds().toFloat(); auto kn = r.withSizeKeepingCentre (44, 44).withY (2); const auto ce = kn.getCentre(); const float a0 = -2.45f, a = bi ? v * 2.45f : a0 + v * 4.9f, z = bi ? 0 : a0;
        g.setGradientFill (metal (kn.reduced (6), isMouseOver())); g.fillEllipse (kn.reduced (6)); g.setColour (lbskin::tone (0xff4a6f98)); g.drawEllipse (kn.reduced (6), 1.2f); g.setGradientFill (ColourGradient (lbskin::tone (juce::Colours::white), ce.x - 7, ce.y - 8, lbskin::tone (0xff9dbcdb), ce.x + 14, ce.y + 14, true)); g.fillEllipse (kn.reduced (11));
        Path t, f; t.addCentredArc (ce.x, ce.y, 20, 20, 0, a0, -a0, true); g.setColour (lbskin::tone (0xff7f9fc2).withAlpha (0.55f)); g.strokePath (t, PathStrokeType (3.6f)); f.addCentredArc (ce.x, ce.y, 20, 20, 0, jmin (z, a), jmax (z, a), true); g.setColour (c); g.strokePath (f, PathStrokeType (3.6f)); g.setColour (col::ink); g.drawLine (Line<float> (ce.getPointOnCircumference (4, a), ce.getPointOnCircumference (14, a)), 2.4f);
        g.setFont (fnt (10, true)); g.drawText (name (k), r.withTop (46).withHeight (13), Justification::centred); g.setFont (fnt (10)); g.setColour (col::soft); g.drawText (bi ? (v > 0 ? "+" : "") + String (v * 9, 1) : String (roundToInt (v * 100)) + "%", r.withTop (58).withHeight (12), Justification::centred);
    }
    void mouseEnter (const MouseEvent&) override { repaint(); } void mouseExit (const MouseEvent&) override { repaint(); }
    void mouseDown (const MouseEvent&) override { start = p.quickGet (k); pushed = false; }
    void mouseDrag (const MouseEvent& e) override { if (! pushed) { p.pushUndo(); pushed = true; } float v = start - e.getDistanceFromDragStartY() * (e.mods.isShiftDown() ? 0.0015f : 0.008f); if (k < 3 && std::abs (v) < 0.03f) v = 0; p.quickSet (k, jlimit (k < 3 ? -1.f : 0.f, 1.f, v)); repaint(); }
    void mouseDoubleClick (const MouseEvent&) override { p.pushUndo(); p.quickSet (k, 0); repaint(); }
};

// ---------------------------------------------------------------- EQ display
struct EqView : Component
{
    TrivetProcessor& p; bool sketch = false, phase = false, showKey = false; std::vector<float> sk; int drag = -1; float dbR = 18; Point<float> dragOff; std::function<void()> onSel;
    static constexpr int kPts = 720; dsp::FFT fftHi { 12 }, fftLo { 14 }; std::vector<float> bufHi = std::vector<float> (8192), bufLo = std::vector<float> (32768), win = std::vector<float> (4096), winLo = std::vector<float> (16384); float sp[3][kPts] {}, disp[3][kPts] {}, hold[kPts] {}; int holdAge[kPts] {}; Point<float> mouse { -1, -1 }; Point<float> downPos; bool moved = false;
    EqView (TrivetProcessor& q) : p (q) { for (int i = 0; i < 4096; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2 * MathConstants<float>::pi * (i + 0.5f) / 4096); for (int i = 0; i < 16384; ++i) winLo[(size_t) i] = 0.5f - 0.5f * std::cos (2 * MathConstants<float>::pi * (i + 0.5f) / 16384); for (auto& a : sp) for (auto& x : a) x = -120; for (auto& a : disp) for (auto& x : a) x = -120; for (auto& x : hold) x = -120; setWantsKeyboardFocus (true); }
    float xOf (double f) const { return (float) (getWidth() * std::log (f / 18.0) / std::log (22000.0 / 18.0)); }
    double fOf (float x) const { return 18.0 * std::pow (22000.0 / 18.0, x / getWidth()); }
    float yOf (double db) const { return (float) (getHeight() * 0.5 * (1 - db / dbR)); }
    double dbOf (float y) const { return dbR * (1 - 2.0 * y / getHeight()); }
    double fs() const { return p.engine.fs; }
    static bool hasGain (int s) { return s == sBell || s == sLowShelf || s == sHighShelf || s == sTilt; }

    void tick()
    {
        const Ring* r[3] = { &p.pre, &p.post, &p.keyRing };
        for (int k = 0; k < 3; ++k)
        {
            if (k == 2 && ! showKey) continue;
            // long window for tight lows, short window for quick highs, cross-faded between 350 and 1400 Hz
            auto run = [&] (dsp::FFT& t, std::vector<float>& u, const std::vector<float>& w) { std::fill (u.begin(), u.end(), 0.f); r[k]->last (u.data(), (int) w.size()); for (size_t i = 0; i < w.size(); ++i) u[i] *= w[i]; t.performFrequencyOnlyForwardTransform (u.data()); };
            run (fftHi, bufHi, win); run (fftLo, bufLo, winLo);
            auto read = [&] (const std::vector<float>& u, int n, double f0, double f1) { const double i0 = f0 * n / fs(), i1 = jmax (i0 + 0.01, f1 * n / fs()); float m = 0; if (i1 - i0 < 1.0) { const double c = 0.5 * (i0 + i1); const int i = jlimit (0, n / 2 - 2, (int) c); const float t = (float) (c - i); m = u[(size_t) i] * (1 - t) + u[(size_t) i + 1] * t; } else for (int i = (int) i0; i <= jmin (n / 2 - 1, (int) i1); ++i) m = jmax (m, u[(size_t) i]); return Decibels::gainToDecibels (m / (n * 0.25f), -120.f); };
            for (int b = 0; b < kPts; ++b)
            {
                const double f0 = 18.0 * std::pow (22000.0 / 18.0, b / (double) kPts), f1 = 18.0 * std::pow (22000.0 / 18.0, (b + 1) / (double) kPts), fc = std::sqrt (f0 * f1); if (f0 >= fs() * 0.5) { sp[k][b] = -120; continue; }
                const float x = (float) jlimit (0.0, 1.0, std::log2 (fc / 350.0) / 2.0), lo = x < 1 ? read (bufLo, 16384, f0, f1) : 0.f, hi = x > 0 ? read (bufHi, 4096, f0, f1) : 0.f;
                const float db = lo * (1 - x) + hi * x + (float) (4.5 * std::log2 (fc / 1000.0)); sp[k][b] = db > sp[k][b] ? sp[k][b] + 0.55f * (db - sp[k][b]) : sp[k][b] + 0.14f * (db - sp[k][b]);
            }
            static const float gk[4] = { 0.28f, 0.22f, 0.11f, 0.03f };
            for (int b = 0; b < kPts; ++b) { float s = 0, w = 0; for (int d = -3; d <= 3; ++d) if (b + d >= 0 && b + d < kPts) { s += gk[std::abs (d)] * sp[k][b + d]; w += gk[std::abs (d)]; } disp[k][b] = s / w; }
            if (k == 1) for (int b = 0; b < kPts; ++b) { if (disp[1][b] >= hold[b]) { hold[b] = disp[1][b]; holdAge[b] = 0; } else if (++holdAge[b] > 24) hold[b] = jmax (-120.f, hold[b] - 0.55f); }
        }
        repaint();
    }
    float spY (float db) const { return jmap (jlimit (-84.f, 6.f, db), -84.f, 6.f, (float) getHeight(), 0.f); }
    // ---- colour-coded zones
    struct ZoneC { double hz; const char* name; uint32 c; };
    static const ZoneC* zones() { static const ZoneC z[7] = { { 18, "SUB", 0xff7a3ff2 }, { 60, "BASS", 0xff2b62f0 }, { 250, "LOW MID", 0xff00a3e0 }, { 500, "MID", 0xff00b58a }, { 2000, "PRESENCE", 0xffe8a100 }, { 6000, "AIR", 0xffec3f8c }, { 22000, "", 0xffec3f8c } }; return z; }
    ColourGradient zoneGrad (float W, float alpha, float darker) const
    {
        auto c = [&] (int i) { return lbskin::tone (zones()[i].c).darker (darker).withAlpha (alpha); }; ColourGradient g (c (0), 0, 0, c (5), W, 0, false);
        for (int i = 0; i < 6; ++i) { const float x0 = jmax (0.f, xOf (zones()[i].hz)), x1 = xOf (zones()[i + 1].hz); g.addColour (jlimit (0.001, 0.999, (double) (x0 + (x1 - x0) * 0.22f) / W), c (i)); g.addColour (jlimit (0.001, 0.999, (double) (x0 + (x1 - x0) * 0.78f) / W), c (i)); }
        return g;
    }
    template <class F> void drawSpectrum (Graphics& g, float W, float H, F&& specPath)
    {
        for (int i = 0; i < 6; ++i)
        {
            const float x0 = jmax (0.f, xOf (zones()[i].hz)), x1 = jmin (W, xOf (zones()[i + 1].hz)); const Colour c (lbskin::tone (zones()[i].c)); g.setColour (c.withAlpha (i % 2 ? 0.035f : 0.06f)); g.fillRect (x0, 0.f, x1 - x0, H);
        }
        const auto fill = specPath (1, true); g.setGradientFill (zoneGrad (W, 0.50f, 0)); g.fillPath (fill);
        g.setGradientFill (ColourGradient (lbskin::tone (0x00f4faff), 0, H * 0.3f, lbskin::tone (0xb0eef6ff), 0, H, false)); g.fillPath (fill);
        g.setColour (col::ink.withAlpha (0.28f)); g.strokePath (specPath (0, false), PathStrokeType (0.8f));                                  // before processing
        { Path q; for (int b = 0; b < kPts; ++b) { const float x = W * (b + 0.5f) / kPts, y = spY (hold[b]); b ? q.lineTo (x, y) : q.startNewSubPath (x, y); } g.setGradientFill (zoneGrad (W, 0.45f, 0.1f)); g.strokePath (q, PathStrokeType (0.9f)); }
        const auto line = specPath (1, false); g.setGradientFill (zoneGrad (W, 0.22f, 0)); g.strokePath (line, PathStrokeType (4.5f, PathStrokeType::curved)); g.setGradientFill (zoneGrad (W, 1.f, 0.15f)); g.strokePath (line, PathStrokeType (1.4f, PathStrokeType::curved));
        g.setFont (fnt (11)); g.setColour (col::ink.withAlpha (0.75f)); for (int f : { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000 }) g.drawText (f >= 1000 ? String (f / 1000) + "k" : String (f), (int) xOf (f) + 3, (int) H - 21, 34, 14, Justification::left);
        for (int i = 0; i < 6; ++i)
        {
            const float x0 = jmax (0.f, xOf (zones()[i].hz)), x1 = jmin (W, xOf (zones()[i + 1].hz)); const Colour c (lbskin::tone (zones()[i].c)); g.setColour (c); g.fillRect (x0 + 1, H - 5, x1 - x0 - 2, 4.f);
            g.setFont (fnt (9.5f, true)); Rectangle<float> t ((x0 + x1) * 0.5f - 29, H - 36, 58, 13); g.setColour (lbskin::tone (0xd8f4faff)); g.fillPath (cut (t, 4)); g.setColour (c.darker (0.4f)); g.drawText (zones()[i].name, t, Justification::centred);
        }
    }
    void drawCursor (Graphics& g, float W, float H)
    {
        if (mouse.x < 0 || drag >= 0) return; const double f = fOf (mouse.x); const int b = jlimit (0, kPts - 1, (int) (mouse.x / W * kPts)); const float y = spY (disp[1][b]);
        g.setColour (col::ink.withAlpha (0.3f)); g.drawVerticalLine ((int) mouse.x, 0, H - 5); g.setColour (col::ink); g.fillEllipse (mouse.x - 2.5f, y - 2.5f, 5, 5);
        const double n = 69 + 12 * std::log2 (f / 440.0); const int ni = roundToInt (n), ct = roundToInt ((n - ni) * 100); static const char* nm[12] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
        const String s = (f >= 1000 ? String (f / 1000, 2) + " kHz" : String (f, 1) + " Hz") + "   " + nm[((ni % 12) + 12) % 12] + String (ni / 12 - 1) + (ct >= 0 ? " +" : " ") + String (ct) + "c   " + String (disp[1][b], 1) + " dB";
        Rectangle<float> r (jlimit (4.f, W - 190, mouse.x + 10), jlimit (40.f, H - 60, mouse.y - 26), 184, 19); g.setColour (lbskin::tone (0xf0f6fbff)); g.fillPath (cut (r, 5)); g.setColour (col::eq); g.strokePath (cut (r, 5), PathStrokeType (1.f)); g.setColour (col::ink); g.setFont (fnt (11.5f, true)); g.drawText (s, r, Justification::centred);
    }
    void mouseMove (const MouseEvent& e) override { mouse = e.position; }
    void mouseExit (const MouseEvent&) override { mouse = { -1, -1 }; }
    void bandSec (int b, SecList& s, bool live) const
    {
        const double sc = p.val (gp (gScale)) * 0.01, sh = std::pow (2.0, p.val (gp (gShift)) / 12); const int md = roundToInt (p.val (bp (b, bMode))); const int shape = roundToInt (p.val (bp (b, bShape)));
        double f = p.val (bp (b, bFreq)) * sh, g = p.val (bp (b, bGain)) * sc; if (live && md != 2 && p.engine.band[b].shownFreq > 0) { if (md == 1) g = p.engine.band[b].shownGain; if (p.val (bp (b, bTrack)) > 0.5f) f = p.engine.band[b].shownFreq; }
        if (md == 2) g = 0; designBand (s, md == 2 ? (int) sBell : shape, jlimit (10.0, 20000.0, f), g, p.val (bp (b, bQ)), roundToInt (p.val (bp (b, bSlope))), fs());
    }
    static std::complex<double> resp (const SecList& s, double w) { std::complex<double> h (1, 0); for (int i = 0; i < s.n; ++i) h *= s.c[i].at (w); return h; }
    void paint (Graphics& g) override
    {
        const float W = (float) getWidth(), H = (float) getHeight(); screen (g, getLocalBounds().toFloat()); g.setFont (fnt (11));
        for (double d : { 1.0, 10.0, 100.0, 1000.0, 10000.0 }) for (int k = 1; k < 10; ++k) { const double f = d * k; if (f < 20 || f > 20000) continue; const float x = xOf (f); g.setColour (col::line.withAlpha (k == 1 ? 1.f : 0.45f)); g.drawVerticalLine ((int) x, 0, H); if (false) { g.setColour (col::soft); g.drawText (f >= 1000 ? String (f / 1000, 0) + "k" : String (f, 0), (int) x + 3, (int) H - 21, 34, 14, Justification::left); } }
        for (int d = -(int) dbR; d <= dbR; d += 6) { const float y = yOf (d); g.setColour (d == 0 ? col::soft : col::line.withAlpha (0.7f)); g.drawHorizontalLine ((int) y, 0, W); g.setColour (col::soft); if (std::abs (d) < dbR) g.drawText (String (d), (int) W - 28, (int) y - 13, 24, 12, Justification::right); }
        auto specPath = [&] (int k, bool close) { Path q; for (int b = 0; b < kPts; ++b) { const float x = W * (b + 0.5f) / kPts, y = spY (disp[k][b]); b ? q.lineTo (x, y) : q.startNewSubPath (x, y); } if (close) { q.lineTo (W, H); q.lineTo (0, H); q.closeSubPath(); } return q; };
        drawSpectrum (g, W, H, specPath);
        if (showKey)
        {   // masking: where both the track and the key are strong
            for (int b = 0; b < kPts; ++b) { const float o = jmin (disp[0][b], disp[2][b]), d = std::abs (disp[0][b] - disp[2][b]); if (o > -55 && d < 9) { g.setColour (col::comp.withAlpha (0.16f * (1 - d / 9))); g.fillRect (W * b / (float) kPts, 0.f, W / kPts + 1, H); } }
            g.setColour (col::comp.withAlpha (0.7f)); g.strokePath (specPath (2, false), PathStrokeType (1.f));
        }
        const bool on = p.val (gp (gEqOn)) > 0.5f; SecList s[kBands]; bool act[kBands] {}; for (int b = 0; b < kBands; ++b) if (p.val (bp (b, bOn)) > 0.5f) { act[b] = true; bandSec (b, s[b], true); }
        const int sel = p.selBand; Path tot, ph; const int N = 500;
        auto& spec = p.engine.spec;
        if (act[sel]) { Path q; const int md = roundToInt (p.val (bp (sel, bMode))); for (int i = 0; i <= N; ++i) { const float x = W * i / N; const double w = jmin (kPi, 2 * kPi * fOf (x) / fs()); const float y = yOf (linToDb (std::abs (resp (s[sel], w)))); i ? q.lineTo (x, y) : q.startNewSubPath (x, y); } q.lineTo (W, yOf (0)); q.lineTo (0, yOf (0)); q.closeSubPath(); g.setColour (col::eq.withAlpha (0.18f)); g.fillPath (q);
            if (md > 0) { SecList t; designBand (t, md == 2 ? (int) sBell : roundToInt (p.val (bp (sel, bShape))), p.val (bp (sel, bFreq)), p.val (bp (sel, bRange)) + (md == 1 ? p.val (bp (sel, bGain)) : 0.f), p.val (bp (sel, bQ)), 1, fs()); Path z; for (int i = 0; i <= N; ++i) { const float x = W * i / N; const float y = yOf (linToDb (std::abs (resp (t, jmin (kPi, 2 * kPi * fOf (x) / fs()))))); i ? z.lineTo (x, y) : z.startNewSubPath (x, y); } float da[2] = { 5, 4 }; Path zz; PathStrokeType (1.4f).createDashedStroke (zz, z, da, 2); g.setColour (col::go.darker (0.2f)); g.fillPath (zz); } }
        for (int i = 0; i <= N; ++i) { const float x = W * i / N; const double w = jmin (kPi, 2 * kPi * fOf (x) / fs()); std::complex<double> h (1, 0); for (int b = 0; b < kBands; ++b) if (act[b]) h *= resp (s[b], w); const float y = jlimit (-20.f, H + 20, yOf (linToDb (std::abs (h)))); i ? tot.lineTo (x, y) : tot.startNewSubPath (x, y); const float yp = (float) (H * 0.5 * (1 - std::arg (h) / kPi)); i && std::abs (yp - ph.getCurrentPosition().y) < H * 0.5f ? ph.lineTo (x, yp) : ph.startNewSubPath (x, yp); }
        if (phase) { g.setColour (col::rev.withAlpha (0.8f)); g.strokePath (ph, PathStrokeType (1.3f)); }
        if (spec.maxRed > 0.2f && ! spec.zero) { Path q; for (int i = 1; i < spec.N / 2; ++i) { const float x = xOf (i * fs() / spec.N), y = yOf (spec.red[0][(size_t) i] + spec.red[3][(size_t) i]); i > 1 ? q.lineTo (x, y) : q.startNewSubPath (x, y); } g.setColour (col::go.darker (0.2f)); g.strokePath (q, PathStrokeType (1.2f)); }
        if (spec.zero) for (auto& n : spec.nt) if (n.g < -0.2) { g.setColour (col::go.darker (0.2f)); g.drawLine (xOf (n.f), yOf (0), xOf (n.f), yOf (n.g), 2.5f); }
        g.setColour ((on ? lbskin::tone (0xff00b7ff) : col::soft).withAlpha (0.25f)); g.strokePath (tot, PathStrokeType (7.f)); g.setColour (on ? col::eq : col::soft); g.strokePath (tot, PathStrokeType (2.6f));
        if (! sk.empty()) { Path q; for (size_t i = 0; i < sk.size(); ++i) if (sk[i] > -900) q.getLength() > 0 || ! q.isEmpty() ? q.lineTo ((float) i * W / sk.size(), yOf (sk[i])) : q.startNewSubPath ((float) i * W / sk.size(), yOf (sk[i])); g.setColour (col::comp); g.strokePath (q, PathStrokeType (2.2f)); }
        for (int b = 0; b < kBands; ++b) if (act[b])
        {
            const auto pt = node (b); const bool sl = b == sel; const float r = sl ? 11.f : 9.f; const int md = roundToInt (p.val (bp (b, bMode))); if (sl) g.setColour (col::eq); else g.setGradientFill (metal ({ pt.x - r, pt.y - r, 2 * r, 2 * r })); g.fillEllipse (pt.x - r, pt.y - r, 2 * r, 2 * r); g.setColour (md ? col::go.darker (0.15f) : col::eq); g.drawEllipse (pt.x - r, pt.y - r, 2 * r, 2 * r, md ? 2.6f : 1.8f);
            g.setColour (sl ? lbskin::tone (juce::Colours::white) : col::ink); g.setFont (fnt (12, true)); g.drawText (String (b + 1), Rectangle<float> (pt.x - r, pt.y - r, 2 * r, 2 * r), Justification::centred);
            const int pl = roundToInt (p.val (bp (b, bPlace))); if (pl) { g.setColour (col::eq); g.setFont (fnt (10, true)); g.drawText (String::charToString ("-LRMS"[pl]), Rectangle<float> (pt.x + r - 2, pt.y - r - 8, 14, 12), Justification::centred); }
        }
        g.setColour (col::soft); g.setFont (fnt (11.5f)); g.drawText (sketch ? "Draw the curve you want. It becomes editable bands." : "Double-click: add band.  Drag: move.  Wheel: Q.  Right-click: shape and more.  Del: remove.", 10, 6, 560, 16, Justification::left);
        if (p.engine.pitch.conf > 0.8 && p.engine.pitch.f0 > 0) g.drawText ("pitch " + String (p.engine.pitch.f0, 1) + " Hz", 10, 22, 160, 16, Justification::left);
        glass (g, getLocalBounds().toFloat()); drawCursor (g, W, H);
    }
    Point<float> node (int b) const { const int sh = roundToInt (p.val (bp (b, bShape))), md = roundToInt (p.val (bp (b, bMode))); const double f = p.val (bp (b, bFreq)) * std::pow (2.0, p.val (gp (gShift)) / 12); double y = hasGain (sh) && md != 2 ? p.val (bp (b, bGain)) * p.val (gp (gScale)) * 0.01 * (sh == sLowShelf || sh == sHighShelf || sh == sTilt ? 0.5 : 1) : 0; return { xOf (jlimit (18.0, 21000.0, f)), jlimit (12.f, getHeight() - 12.f, yOf (y)) }; }
    int hit (Point<float> m) const { int r = -1; float bd = 15; for (int b = 0; b < kBands; ++b) if (p.val (bp (b, bOn)) > 0.5f) { const float d = node (b).getDistanceFrom (m); if (d < bd) { bd = d; r = b; } } return r; }
    void select (int b) { p.selBand = b; if (onSel) onSel(); repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        grabKeyboardFocus(); moved = false;
        if (sketch) { sk.assign (200, -999.f); p.pushUndo(); mouseDrag (e); return; }
        drag = hit (e.position); if (drag >= 0) { select (drag); dragOff = node (drag) - e.position; if (e.mods.isPopupMenu()) { const int b = drag; drag = -1; bandMenu (b); } else { p.pushUndo(); p.par[bp (drag, bFreq)]->beginChangeGesture(); p.par[bp (drag, bGain)]->beginChangeGesture(); } }
    }
    int lastSk = -1;
    void mouseDrag (const MouseEvent& e) override
    {
        if (sketch) { const int i = jlimit (0, 199, (int) (e.position.x / getWidth() * 200)); const float d = (float) jlimit (-(double) dbR, (double) dbR, dbOf (e.position.y)); if (lastSk >= 0 && sk[(size_t) lastSk] > -900) { const float d0 = sk[(size_t) lastSk]; for (int k = jmin (i, lastSk); k <= jmax (i, lastSk); ++k) sk[(size_t) k] = jmap ((float) k, (float) lastSk, i == lastSk ? i + 0.01f : (float) i, d0, d); } sk[(size_t) i] = d; lastSk = i; repaint(); return; }
        if (drag < 0) return; moved = true; const auto pt = e.position + dragOff; const int sh = roundToInt (p.val (bp (drag, bShape))); const double shift = std::pow (2.0, p.val (gp (gShift)) / 12);
        auto setN = [&] (int f, double v) { auto* q = p.par[bp (drag, f)]; q->setValueNotifyingHost (q->convertTo0to1 ((float) jlimit ((double) pdef (f).lo, (double) pdef (f).hi, v))); };
        if (! e.mods.isAltDown()) setN (bFreq, fOf (pt.x) / shift); const double sc = p.val (gp (gScale)) * 0.01;
        if (hasGain (sh) && roundToInt (p.val (bp (drag, bMode))) != 2 && ! e.mods.isShiftDown() && std::abs (sc) > 0.05) setN (bGain, dbOf (pt.y) / sc * (sh == sLowShelf || sh == sHighShelf || sh == sTilt ? 2 : 1)); repaint();
    }
    void mouseUp (const MouseEvent&) override
    {
        if (sketch)
        {
            lastSk = -1; std::vector<double> hz, db; int lo = -1, hi = -1; for (int i = 0; i < (int) sk.size(); ++i) if (sk[(size_t) i] > -900) { if (lo < 0) lo = i; hi = i; }
            if (lo >= 0 && hi - lo > 8) { for (int i = 0; i < 200; i += 2) { hz.push_back (18.0 * std::pow (22000.0 / 18.0, i / 200.0)); const bool in = i >= lo && i <= hi; db.push_back (in ? sk[(size_t) i] : 0.0); } for (auto& f : fitBands (hz, db, jmin (8, kBands), fs())) p.addBand (f.shape, (float) f.f, (float) f.g, (float) f.q); }
            sk.clear(); sketch = false; repaint(); return;
        }
        if (drag >= 0) { p.par[bp (drag, bFreq)]->endChangeGesture(); p.par[bp (drag, bGain)]->endChangeGesture(); if (! moved && ! p.undoStack.empty()) p.undoStack.pop_back(); } drag = -1;
    }
    void mouseDoubleClick (const MouseEvent& e) override { if (sketch) return; const int h = hit (e.position); if (h >= 0) { p.pushUndo(); p.set (bp (h, bGain), 0); return; } p.pushUndo(); const double f = fOf (e.position.x); const int b = p.addBand (f < 35 ? (int) sLowCut : f > 14000 ? (int) sHighShelf : (int) sBell, (float) jlimit (10.0, 20000.0, f), (float) jlimit (-dbR * 0.9, dbR * 0.9, dbOf (e.position.y)), 1); if (b >= 0) select (b); }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override { const int h = hit (e.position); const int b = h >= 0 ? h : p.selBand.load(); if (p.val (bp (b, bOn)) > 0.5f) p.setNorm (bp (b, bQ), p.norm (bp (b, bQ)) + w.deltaY * 0.08f); }
    bool keyPressed (const KeyPress& k) override { if (k == KeyPress::deleteKey || k == KeyPress::backspaceKey) { p.pushUndo(); p.set (bp (p.selBand, bOn), 0); return true; } return false; }
    void bandMenu (int b)
    {
        PopupMenu m, a, c, d, r; int id = 1; auto sub = [&] (PopupMenu& q, int field) { auto ch = pchoices (bp (b, field)); for (int i = 0; i < ch.size(); ++i) q.addItem (100 * (field + 1) + i, ch[i], true, i == roundToInt (p.val (bp (b, field)))); };
        sub (a, bShape); sub (c, bPlace); sub (d, bMode); sub (r, bFocus); m.addSubMenu ("Shape", a); m.addSubMenu ("Stereo placement", c); m.addSubMenu ("Mode", d); m.addSubMenu ("Acts on", r); m.addSeparator(); m.addItem (id, "Invert gain"); m.addItem (2, "Remove band"); m.setLookAndFeel (&getLookAndFeel());
        Component::SafePointer<EqView> s (this); m.showMenuAsync (PopupMenu::Options(), [s, b] (int x) { if (! s || x == 0) return; s->p.pushUndo(); if (x >= 100) s->p.set (bp (b, x / 100 - 1), (float) (x % 100)); else if (x == 1) s->p.set (bp (b, bGain), -s->p.val (bp (b, bGain))); else if (x == 2) s->p.set (bp (b, bOn), 0); s->repaint(); });
    }
};

struct CompView : Component
{
    TrivetProcessor& p; CompView (TrivetProcessor& q) : p (q) {}
    void paint (Graphics& g) override
    {
        const float W = (float) getWidth(), H = (float) getHeight(); screen (g, getLocalBounds().toFloat()); const int hp = p.histPos; const float cw = W - H - 40; Path lv, gr; const int N = 300; lv.startNewSubPath (0, H);
        for (int i = 0; i < N; ++i) { const int k = (hp - N + i) & 1023; const float x = cw * i / N; const float y = jmap (jlimit (-60.f, 0.f, p.lvHist[k].load()), -60.f, 0.f, H, 0.f), r = jmin (H, -p.grHist[k].load() * H / 24); lv.lineTo (x, y); i ? gr.lineTo (x, r) : gr.startNewSubPath (x, r); } lv.lineTo (cw, H); lv.closeSubPath();
        g.setColour (col::soft.withAlpha (0.3f)); g.fillPath (lv); g.setColour (col::comp); g.strokePath (gr, PathStrokeType (1.8f));
        const float thr = p.val (gp (cAuto)) > 0.5f ? p.engine.comp.thrShown.load() : p.val (gp (cThr)); const float ty = jmap (jlimit (-60.f, 0.f, thr), -60.f, 0.f, H, 0.f); g.setColour (col::comp.withAlpha (0.6f)); float da[2] = { 4, 3 }; g.drawDashedLine ({ 0, ty, cw, ty }, da, 2, 1.2f);
        g.setFont (fnt (11)); g.setColour (col::ink); g.drawText ((p.val (gp (cAuto)) > 0.5f ? "auto threshold " : "threshold ") + String (thr, 1), 4, (int) jlimit (0.f, H - 14, ty + 1), 160, 13, Justification::left);
        GainCell::K k {}; k.thr = thr; k.ratio = p.val (gp (cRatio)); k.knee = p.val (gp (cKnee)); k.range = p.val (gp (cRange)); k.st = compStyle (roundToInt (p.val (gp (cStyle)))); k.knee += k.st.kneeAdd; k.upThr = p.val (gp (cUpThr)); k.upAmt = p.val (gp (cUpAmt));
        Path t; const float x0 = W - H - 36; g.setColour (col::line); g.drawRect (x0, 0.f, H, H); g.drawLine (x0, H, x0 + H, 0); for (int i = 0; i <= 60; ++i) { const double x = -60 + i; double o = x - GainCell::curve (k, x, thr); if (k.upAmt > 0 && x < k.upThr) o += jmin (k.upAmt, (k.upThr - x) * 0.6) * jlimit (0.0, 1.0, (x + 78) / 14); const float px = x0 + H * i / 60, py = jmap ((float) jlimit (-60.0, 0.0, o), -60.f, 0.f, H, 0.f); i ? t.lineTo (px, py) : t.startNewSubPath (px, py); } g.setColour (col::comp); g.strokePath (t, PathStrokeType (2.f));
        const float gd = -p.engine.comp.grDb.load(), up = p.engine.comp.upDb.load(); Rectangle<float> m (W - 26, 2, 18, H - 4); g.setColour (col::line); g.fillRect (m); g.setColour (col::comp); g.fillRect (m.withHeight (jlimit (0.f, m.getHeight(), gd / 24 * m.getHeight()))); g.setColour (col::eq); const float uh = jlimit (0.f, m.getHeight(), up / 24 * m.getHeight()); g.fillRect (m.withTop (m.getBottom() - uh)); g.setColour (col::ink); g.setFont (fnt (10.5f, true)); g.drawText (gd > 0.05f ? "-" + String (gd, 1) : String ("0"), (int) W - 34, (int) H - 15, 34, 13, Justification::centred);
        glass (g, getLocalBounds().toFloat());
    }
};
struct RevView : Component
{
    TrivetProcessor& p; RevView (TrivetProcessor& q) : p (q) {}
    void paint (Graphics& g) override
    {
        const float W = (float) getWidth(), H = (float) getHeight(); screen (g, getLocalBounds().toFloat()); const double T = jmax (0.15f, p.val (gp (rDecay))); Path t; const double fsr = 48000;
        auto X = [&] (int i) { return p.val (gp (i)); }; const double bl = -60 * 0.05 / T; const double dl = bl * (100.0 / X (rLoX) - 1), dm = bl * (100.0 / X (rMdX) - 1), dh = bl * (100.0 / X (rHiX) - 1);
        auto lo = design::bilinear (1, std::pow (10, dl / 40) * 1.4142, std::pow (10, dl / 20), 1.4142, 2 * kPi * X (rLoF) / fsr / std::sqrt (std::pow (10, dl / 40))), md = design::bell (2 * kPi * X (rMdF) / fsr, dm, 0.8), hi = design::highShelf (2 * kPi * X (rHiF) / fsr, jmax (-60.0, dh), 0.7071);
        const double top = jmax (1.0, T * 1.6); g.setFont (fnt (11));
        for (int i = 0; i <= 200; ++i) { const double f = 30 * std::pow (600.0, i / 200.0), w = 2 * kPi * f / fsr; const double a = bl + linToDb (lo.mag (w)) + linToDb (md.mag (w)) + linToDb (hi.mag (w)); const double tt = -60 * 0.05 / jmin (-0.01, a); const float x = W * i / 200, y = (float) (H - 4 - (H - 18) * jlimit (0.0, 1.0, tt / top)); i ? t.lineTo (x, y) : t.startNewSubPath (x, y); }
        Path f (t); f.lineTo (W, H); f.lineTo (0, H); f.closeSubPath(); g.setColour (col::rev.withAlpha (0.16f)); g.fillPath (f); g.setColour (col::rev); g.strokePath (t, PathStrokeType (2.f)); g.setColour (col::soft);
        for (auto fr : { 100, 1000, 10000 }) { const int x = (int) (W * std::log (fr / 30.0) / std::log (600.0)); g.drawVerticalLine (x, 0, H); g.drawText (fr >= 1000 ? String (fr / 1000) + "k" : String (fr), x + 3, (int) H - 15, 30, 13, Justification::left); }
        g.setColour (col::ink); g.drawText ("decay time by frequency", 6, 2, 200, 14, Justification::left); const float d = p.engine.rev.duckShown; if (d > 0.1f) g.drawText ("ducking -" + String (d, 1) + " dB", (int) W - 130, 2, 124, 14, Justification::right);
        glass (g, getLocalBounds().toFloat());
    }
};

// ---------------------------------------------------------------- everything at 1280 x 800; the editor scales it
struct Root : Component, Timer
{
    TrivetProcessor& p; EqView eq; CompView cv; RevView rv; OwnedArray<Component> all; struct Tabbed { Component* c; int panel, tab; }; std::vector<Tabbed> tabbed; int tab[2] {}; TextEditor log; int rev = -1; int flash = -1; std::vector<Btn*> tabs[2]; std::function<void (int)> setScale;
    Btn* go = nullptr; Btn* abB = nullptr; Btn* srcB = nullptr; Btn* chkB = nullptr;
    template <class T> T* add (T* c, int x, int y, int w, int h) { all.add (c); addAndMakeVisible (c); c->setBounds (x, y, w, h); return c; }
    Ctl* ctl (int i, Colour c, int x, int y, int w, int h, String l = {}, bool band = false) { return add (new Ctl (p, i, c, l, band), x, y, w, h); }
    void tctl (int panel, int t, int i, Colour c, int x, int y, int w, int h, String l = {}) { tabbed.push_back ({ ctl (i, c, x, y, w, h, l), panel, t }); }
    Root (TrivetProcessor& q) : p (q), eq (q), cv (q), rv (q)
    {
        setSize (1280, 800); addAndMakeVisible (eq); eq.setBounds (10, 54, 980, 340); eq.onSel = [this] { repaint(); }; addAndMakeVisible (cv); addAndMakeVisible (rv); cv.setBounds (20, 546, 470, 76); rv.setBounds (512, 546, 470, 76);
        // top bar
        int x = 150; auto top = [&] (Component* c, int w) { all.add (c); addAndMakeVisible (c); c->setBounds (x, 11, w, 26); x += w + 5; };
        abB = new Btn ("A", col::ink, [this] { p.swapAB(); }, [this] { return p.ab == 1; }); abB->learn = tSwapAB; abB->p = &p; abB->setTooltip ("Switch between two complete settings. Turn Level match on to compare fairly."); top (abB, 44);
        top (new Btn ("copy", col::ink, [this] { p.copyAB(); }), 46); auto* u = new Btn ("undo", col::ink, [this] { p.undo(); }); u->learn = tUndo; u->p = &p; top (u, 50); top (new Btn ("redo", col::ink, [this] { p.redo(); }), 44);
        top (new Ctl (p, gp (gMatch), col::go, "Match"), 100); top (new Ctl (p, gp (gOrder), col::ink, "-"), 106); top (new Ctl (p, gp (gLat), col::ink, "Latency"), 112); top (new Ctl (p, gp (gOS), col::ink, "OS"), 66);
        top (new Ctl (p, gp (gIn), col::eq, "In"), 76); top (new Ctl (p, gp (gOut), col::eq, "Out"), 76); top (new Ctl (p, gp (gMix), col::eq, "Mix"), 76); top (new Ctl (p, gp (gBypass), col::comp, "Bypass"), 66); top (new Btn ("MIDI / size", col::go, [this] { mapMenu(); }, [this] { return p.learnTarget >= 0; }), 82);
        // EQ buttons
        add (new Btn ("sketch", col::comp, [this] { eq.sketch = ! eq.sketch; }, [this] { return eq.sketch; }), 660, 60, 58, 24); add (new Btn ("get ref", col::eq, [this] { p.startCapture (TrivetProcessor::kindReference); }), 720, 60, 58, 24)->setTooltip ("Listen to the sidechain (or to this track) and remember its tone as the reference."); add (new Btn ("match", col::eq, [this] { p.startCapture (TrivetProcessor::kindMatch); }, [this] { return ! p.refThird.empty(); }), 780, 60, 56, 24); add (new Btn ("phase", col::rev, [this] { eq.phase = ! eq.phase; }, [this] { return eq.phase; }), 838, 60, 52, 24); add (new Btn ("masking", col::comp, [this] { eq.showKey = ! eq.showKey; }, [this] { return eq.showKey; }), 892, 60, 62, 24)->setTooltip ("Overlay the sidechain spectrum and shade where it collides with this track.");
        // band strip
        const int y = 402; auto b = [&] (int f, int xx, int yy, int w, int h, String l = {}) { ctl (f, f >= bRange && f <= bRel ? col::go.darker (0.2f) : col::eq, xx, yy, w, h, l, true); };
        b (bOn, 18, y + 8, 98, 26, "Band on"); b (bShape, 18, y + 36, 98, 26, "-"); b (bSlope, 18, y + 64, 98, 26, "dB/oct"); int k = 120; for (int f : { (int) bFreq, (int) bGain, (int) bQ }) { b (f, k, y + 8, 60, 82); k += 60; }
        b (bPlace, 304, y + 8, 96, 26, "-"); b (bFocus, 304, y + 36, 96, 26, "On"); b (bMode, 304, y + 64, 96, 26, "-"); k = 404; for (int f = bRange; f <= bRel; ++f) if (f != bAutoThr) { b (f, k, y + 8, 55, 82); k += 55; }
        b (bAutoThr, 682, y + 8, 78, 26); b (bExt, 682, y + 36, 78, 26); b (bTrack, 682, y + 64, 78, 26, "Pitch lock"); k = 766; for (int g : { (int) gScale, (int) gShift, (int) gDrive }) { ctl (gp (g), col::eq, k, y + 8, 52, 82, g == gScale ? "Scale" : g == gShift ? "Shift" : "Drive"); k += 52; } ctl (gp (gChar), col::eq, 924, y + 22, 62, 26, "-"); ctl (gp (gEqOn), col::eq, 924, y + 52, 62, 26, "EQ");
        // compressor
        const auto C = col::comp; ctl (gp (cOn), C, 20, 514, 60, 26, "COMP"); ctl (gp (cStyle), C, 84, 514, 130, 26, "-"); const char* ct[4] = { "main", "more", "key", "expand" }; for (int i = 0; i < 4; ++i) tabs[0].push_back (add (new Btn (ct[i], C, [this, i] { tab[0] = i; showTabs(); }, [this, i] { return tab[0] == i; }), 222 + i * 67, 514, 65, 26));
        const int r1 = 628, r2 = 708, w = 67, h = 78; auto X = [&] (int i) { return 20 + i * w; };
        { int i = 0; for (int g : { (int) cThr, (int) cRatio, (int) cKnee, (int) cRange, (int) cAtk, (int) cRel, (int) cHold }) tctl (0, 0, gp (g), C, X (i++), r1, w, h); i = 0; for (int g : { (int) cLook, (int) cProtect, (int) cMix, (int) cMake, (int) cLink }) tctl (0, 0, gp (g), C, X (i++), r2, w, h); tctl (0, 0, gp (cAuto), C, X (5), r2 + 10, 130, 26, "Auto threshold"); tctl (0, 0, gp (cAutoMk), C, X (5), r2 + 40, 130, 26); }
        { tctl (0, 1, gp (cUpThr), C, X (0), r1, w, h); tctl (0, 1, gp (cUpAmt), C, X (1), r1, w, h); tctl (0, 1, gp (cDrive), C, X (2), r1, w, h, "Drive"); tctl (0, 1, gp (cChar), C, X (3) + 10, r1 + 4, 200, 26, "Character"); tctl (0, 1, gp (cSync), C, X (3) + 10, r1 + 34, 200, 26); tctl (0, 1, gp (cChan), C, X (3) + 10, r1 + 64, 200, 26); }
        { int i = 0; for (int g : { (int) cHP, (int) cLP, (int) cBF, (int) cBG }) tctl (0, 2, gp (g), C, X (i++), r1, w, h); tctl (0, 2, gp (cExt), C, X (4) + 10, r1 + 4, 150, 26, "External sidechain"); tctl (0, 2, gp (cFilt), C, X (4) + 10, r1 + 34, 150, 26, "Filters on"); tctl (0, 2, gp (cListen), C, X (4) + 10, r1 + 64, 150, 26, "Listen to key"); }
        { tctl (0, 3, gp (mOn), C, X (0), r1 + 22, 110, 26, "Expander"); int i = 2; for (int g : { (int) mX1, (int) mX2, (int) mAtk, (int) mRel }) tctl (0, 3, gp (g), C, X (i++), r1, w, h); i = 0; for (int q2 = 0; q2 < 3; ++q2) { tctl (0, 3, gp (mT0 + q2), C, X (i++), r2, w, h); tctl (0, 3, gp (mR0 + q2), C, X (i++), r2, w, h); } }
        // reverb
        const auto R = col::rev; ctl (gp (rOn), R, 512, 514, 72, 26, "REVERB"); const char* rt[4] = { "main", "decay EQ", "post EQ", "duck / gate" }; for (int i = 0; i < 4; ++i) tabs[1].push_back (add (new Btn (rt[i], R, [this, i] { tab[1] = i; showTabs(); }, [this, i] { return tab[1] == i; }), 618 + i * 91, 514, 89, 26)); auto Y = [&] (int i) { return 512 + i * w; };
        { int i = 0; for (int g : { (int) rSize, (int) rDecay, (int) rPre, (int) rMix, (int) rWidth, (int) rDist, (int) rER }) tctl (1, 0, gp (g), R, Y (i++), r1, w, h, g == rMix ? "Mix" : ""); tctl (1, 0, gp (rModD), R, Y (0), r2, w, h); tctl (1, 0, gp (rModR), R, Y (1), r2, w, h); tctl (1, 0, gp (rDecSync), R, Y (2) + 8, r2 + 10, 180, 26); tctl (1, 0, gp (rPreSync), R, Y (2) + 8, r2 + 40, 180, 26); tctl (1, 0, gp (rFreeze), R, Y (5) + 8, r2 + 24, 100, 28); }
        { int i = 0; for (int g = rLoF; g <= rHiX; ++g) tctl (1, 1, gp (g), R, Y (i++), r1, w, h); }
        { int i = 0; for (int g : { (int) rLC, (int) rHC, (int) rP1F, (int) rP1G, (int) rP2F, (int) rP2G }) tctl (1, 2, gp (g), R, Y (i++), r1, w, h); tctl (1, 2, gp (rPEQ), R, Y (0), r2 + 10, 110, 26); tctl (1, 2, gp (rP1P), R, Y (2), r2 + 10, 128, 26, "Bell 1"); tctl (1, 2, gp (rP2P), R, Y (4), r2 + 10, 128, 26, "Bell 2"); }
        { tctl (1, 3, gp (rDuck), R, Y (0), r1, w, h); tctl (1, 3, gp (rDuckA), R, Y (1), r1, w, h); tctl (1, 3, gp (rDuckR), R, Y (2), r1, w, h); tctl (1, 3, gp (rGate), R, Y (0), r2 + 22, 64, 26); tctl (1, 3, gp (rGateT), R, Y (1), r2, w, h); tctl (1, 3, gp (rGateH), R, Y (2), r2, w, h); tctl (1, 3, gp (rGateR), R, Y (3), r2, w, h); }
        // one-click panel
        go = add (new Btn ("LISTEN AND SET", col::go, [this] { p.doAction (tOneClick); }, [this] { return p.cap != TrivetProcessor::capIdle; }), 1010, 92, 250, 58); go->fs = 20; go->learn = tOneClick; go->p = &p; go->setTooltip ("Listens for 7 seconds, then sets EQ, compressor and reverb. Press again while listening to stop early.");
        srcB = add (new Btn ("", col::ink, [this] { srcMenu(); }), 1010, 158, 144, 28); chkB = add (new Btn ("CHECK", col::comp, [this] { if (p.check != 0) p.check = 0; else checkMenu(); }, [this] { return p.check != 0; }), 1158, 158, 102, 28); chkB->alt = [this] { checkMenu(); }; chkB->setTooltip ("Hear it on other speakers, in mono, or one EQ band alone. Click again to turn it off. Right-click to switch modes. Not included in offline exports, but real-time recording and resampling do hear it."); ctl (gp (gAmount), col::go, 1010, 194, 250, 30, "Amount"); add (new Btn ("undo it", col::ink, [this] { p.undoPlan(); }), 1010, 230, 122, 28)->setTooltip ("Puts everything back to how it was before the last one-click."); add (new Btn ("hear without", col::comp, [this] { p.set (gp (gBypass), p.val (gp (gBypass)) > 0.5f ? 0.f : 1.f); }, [this] { return p.val (gp (gBypass)) > 0.5f; }), 1138, 230, 122, 28)->setTooltip ("Bypass. With Match set to Live or Hold the processed sound is already at the dry sound's loudness, so this is a level-matched comparison.");
        addAndMakeVisible (log); log.setBounds (1010, 296, 250, 344); log.setMultiLine (true); log.setReadOnly (true); log.setCaretVisible (false); log.setColour (TextEditor::backgroundColourId, lbskin::tone (0xffeef6fe)); log.setColour (TextEditor::outlineColourId, col::line); log.setColour (TextEditor::focusedOutlineColourId, col::line); log.setColour (TextEditor::textColourId, col::ink); log.setScrollbarsShown (true);
        add (new Btn ("PRESETS", col::eq, [this] { presetMenu(); }), 1010, 262, 122, 28)->setTooltip ("Ready-made starting points for common sounds."); add (new Btn ("HELP", col::rev, [this] { help = ! help; lastHelp = "?"; if (! help) rev = -1; }, [this] { return help; }), 1138, 262, 122, 28)->setTooltip ("Turn on, then point at anything to read what it does.");
        for (int i = 0; i < 5; ++i) add (new Quick (p, i), 1010 + i * 50, 662, 50, 72);
        const char* lk[3] = { "lock EQ", "lock comp", "lock verb" }; const Colour lc[3] = { col::eq, col::comp, col::rev }; for (int i = 0; i < 3; ++i) add (new Btn (lk[i], lc[i], [this, i] { p.locks = p.locks ^ (1 << i); }, [this, i] { return (p.locks >> i & 1) != 0; }), 1010 + i * 84, 742, 82, 26)->setTooltip ("One-click will not touch this section while it is locked.");
        showTabs(); timerCallback(); startTimerHz (30);
    }
    void showTabs() { for (auto& t : tabbed) t.c->setVisible (tab[t.panel] == t.tab); repaint(); }
    bool help = false; String lastHelp; float pkShow = 0; int clipT = 0, pkAge = 0;
    void checkMenu() { PopupMenu m; m.addSectionHeader ("Listen only (off during offline export)"); auto n = TrivetProcessor::checkNames(); for (int i = 0; i < n.size(); ++i) m.addItem (i + 1, n[i], true, i == p.check); m.setLookAndFeel (&getLookAndFeel()); Component::SafePointer<Root> s (this); m.showMenuAsync (PopupMenu::Options().withTargetComponent (chkB), [s] (int r) { if (s && r > 0) { s->p.check = r - 1; s->chkB->repaint(); } }); }
    void presetMenu() { PopupMenu m; auto n = TrivetProcessor::presetNames(); for (int i = 0; i < n.size(); ++i) m.addItem (i + 1, n[i]); m.setLookAndFeel (&getLookAndFeel()); Component::SafePointer<Root> s (this); m.showMenuAsync (PopupMenu::Options(), [s] (int r) { if (s && r > 0) s->p.applyPreset (r - 1); }); }
    void showHelp()
    {
        String title ("HELP IS ON"), text ("Point at any knob, button or display to see what it does.\n\nNew here? Press LISTEN AND SET while your track plays, or pick a preset, then use the five knobs below.\n\nRight-click a knob to control it from your MIDI controller or type a value. Double-click a knob to reset it.");
        auto* c = Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
        for (auto* k = c; k != nullptr; k = k->getParentComponent())
        {
            if (auto* x = dynamic_cast<Ctl*> (k)) { title = pname (x->param()); text = helpText (x->param()); break; }
            if (auto* x = dynamic_cast<Quick*> (k)) { title = Quick::name (x->k); text = Quick::help (x->k); break; }
            if (auto* x = dynamic_cast<Btn*> (k)) { if (x->t.isEmpty()) break; title = x->t; text = x->getTooltip(); if (text.isEmpty()) text = x->t == "undo" ? "Step back through your changes." : x->t == "redo" ? "Bring back what you undid." : x->t == "copy" ? "Copy this setting to the other A/B slot." : x->t == "sketch" ? "Draw the EQ curve you want and TRIVET builds it." : x->t == "match" ? "Make this track's tone like the captured reference." : x->t == "phase" ? "Show how the EQ shifts timing between frequencies." : x->t.startsWith ("Source") ? "Tell one-click what this sound is if it guesses wrong." : x->t.startsWith ("MIDI") ? "Map a controller, load the MiniLab 3 map, or change the window size." : "Shows another page of controls for this section."; break; }
            if (k == &eq) { title = "EQ and spectrum"; text = "Colours show the area: purple SUB, blue BASS, cyan LOW MID, green MID, amber PRESENCE, pink AIR. The filled shape is what you hear, the thin dark line is before processing, and the faint line on top holds recent peaks.\n\nDouble-click to add a band, drag it to shape the sound."; break; }
            if (k == &cv) { title = "Compressor display"; text = "Grey is the level, the line from the top is how much it is being turned down right now."; break; }
            if (k == &rv) { title = "Reverb display"; text = "How long each part of the sound rings, from lows on the left to highs on the right."; break; }
        }
        if (title + text == lastHelp) return; lastHelp = title + text; log.clear(); auto put = [&] (const String& s, float h, bool b, Colour cc) { log.setColour (TextEditor::textColourId, cc); log.setFont (fnt (h, b)); log.insertTextAtCaret (s); }; put (title + "\n\n", 16, true, col::eq); put (text, 14.5f, false, col::ink); log.moveCaretToTop (false);
    }
    void refresh()
    {
        rev = p.uiRev; { static const char* sh[kNumSources] = { "Auto", "Kick", "Bass", "Perc", "Hats", "Drums", "Vocal", "Melodic", "Pad", "Full mix", "" }; const int nm = p.namedSource(); srcB->t = p.sourceOverride == srcAuto ? (nm != srcUnknown && p.nameIgnored() ? String ("Auto: name ignored") : nm != srcUnknown ? "Auto: " + String (sh[nm]) + " by name" : String ("Source: Auto-detect")) : "Source: " + String (sh[p.sourceOverride]); srcB->setTooltip (p.trackName.isEmpty() ? String ("TRIVET has not received this track's name. It decides by listening.") : "Track name: \"" + p.trackName + "\". " + (p.nameIgnored() ? "Ignored last time, because the sound disagreed. " : "") + "In Auto, a clear name is used as a strong hint and the sound can overrule it."); } abB->t = p.ab ? "B" : "A"; log.clear();
        auto put = [&] (const String& s, float h, bool b, Colour c) { log.setColour (TextEditor::textColourId, c); log.setFont (fnt (h, b)); log.insertTextAtCaret (s); };
        put (p.message + "\n\n", 13.5f, true, col::ink);
        if (p.plan.valid && p.planApplied) { if (p.locks) { put (String ("Locked and left alone:") + (p.locks & 1 ? " EQ" : "") + (p.locks & 2 ? " compressor" : "") + (p.locks & 4 ? " reverb" : "") + "\n\n", 13, true, col::comp); } for (auto& w : p.plan.warnings) put ("! " + w + "\n\n", 13, true, col::comp); put ("WHAT CHANGED AND WHY\n", 12, true, col::soft); for (auto& n : p.plan.notes) { put (n.what + "\n", 13.5f, true, col::eq); put (n.why + "\n\n", 13, false, col::ink); } put ("This is a careful starting point from the sound alone. It cannot know the rest of the mix or your taste.", 12, false, col::soft); }
        log.moveCaretToTop (false); repaint();
    }
    void timerCallback() override
    {
        if (frame % 15 == 0 && PluginHostType().isAbletonLive()) if (auto* pr = getPeer()) p.nameFromWindow (hostWindowTitle (pr->getNativeHandle()));
        if (help) showHelp(); else if (rev != p.uiRev) refresh(); { const float k = p.outPeak.exchange (0.f); if (k >= pkShow) { pkShow = k; pkAge = 0; } else if (++pkAge > 40) pkShow *= 0.93f; if (k > 1.0006f) clipT = 90; else if (clipT > 0) --clipT; } eq.tick(); cv.repaint(); rv.repaint();
        const int c = p.cap; go->t = c == TrivetProcessor::capArmed ? "waiting for sound" : c == TrivetProcessor::capRec ? "listening " + String (p.capPos / p.engine.fs, 1) + " s" : c == TrivetProcessor::capThink ? "working it out" : "LISTEN AND SET"; abB->t = p.ab ? "B" : "A"; { static const char* sn[8] = { "CHECK", "MONO - off", "PHONE - off", "LAPTOP - off", "CAR - off", "CLUB - off", "SIDES - off", "BAND - off" }; chkB->t = sn[p.check]; }
        if (++frame % 2 == 0) { for (auto* a : all) a->repaint(); repaint (1000, 58, 270, 30); repaint (1168, 4, 108, 42); }
    }
    Image bg; int frame = 0;
    void drawBackground()
    {
        bg = Image (Image::RGB, 2560, 1600, true); Graphics g (bg); g.addTransform (AffineTransform::scale (2)); const Rectangle<float> all4 (0, 0, 1280, 800);
        ColourGradient b (lbskin::tone (0xffe6f1fb), 0, 0, lbskin::tone (0xff9dbbd9), 0, 800, false); b.addColour (0.35, lbskin::tone (0xffc3d8ed)); b.addColour (0.5, lbskin::tone (0xffd9e8f6)); b.addColour (0.75, lbskin::tone (0xffb0cae4)); g.setGradientFill (b); g.fillRect (all4);
        Random r (2000); for (int y = 0; y < 800; ++y) { g.setColour ((r.nextBool() ? lbskin::tone (juce::Colours::white) : lbskin::tone (0xff4a6f98)).withAlpha (0.05f * r.nextFloat())); g.fillRect (0.f, (float) y, 1280.f, 1.f); }   // brushed metal
        g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.35f)); for (float rad : { 90.f, 130.f, 178.f, 236.f }) g.drawEllipse (1135 - rad, 560 - rad, rad * 2, rad * 2, 2.f);
        // top bar
        const Rectangle<float> bar (4, 4, 1272, 42); g.setColour (lbskin::tone (0xff2f527a).withAlpha (0.3f)); g.fillPath (cut (bar.translated (0, 2), 14)); g.setGradientFill (metal (bar)); g.fillPath (cut (bar, 14)); g.setColour (lbskin::tone (0xff4a6f98)); g.strokePath (cut (bar, 14), PathStrokeType (1.4f)); g.setColour (lbskin::tone (juce::Colours::white)); g.strokePath (cut (bar.reduced (1.6f), 13), PathStrokeType (1.f));
        // emblem: an original three-legged ring
        g.saveState(); g.addTransform (AffineTransform::translation (27, 25)); for (int i = 0; i < 3; ++i) { const float a = i * MathConstants<float>::twoPi / 3; const Colour cs[3] = { col::eq, col::comp, col::rev }; g.setColour (cs[i]); g.drawLine (0, 0, std::sin (a) * 13, -std::cos (a) * 13, 3.4f); g.fillEllipse (std::sin (a) * 13 - 3.2f, -std::cos (a) * 13 - 3.2f, 6.4f, 6.4f); } g.setGradientFill (metal ({ -6, -6, 12, 12 })); g.fillEllipse (-6, -6, 12, 12); g.setColour (col::ink); g.drawEllipse (-6, -6, 12, 12, 1.2f); g.restoreState();
        GlyphArrangement ga; ga.addLineOfText (fnt (29, true), "TRIVET", 0, 0); Path w; ga.createPath (w); w.applyTransform (AffineTransform::shear (-0.22f, 0).translated (46, 35)); auto wb = w.getBounds(); w.applyTransform (AffineTransform::scale (96 / wb.getWidth(), 1.f, wb.getX(), wb.getY())); wb = w.getBounds();
        g.setColour (lbskin::tone (juce::Colours::white)); g.strokePath (w, PathStrokeType (3.f)); ColourGradient tg (lbskin::tone (0xff9fd2ff), 0, wb.getY(), lbskin::tone (0xff3d7fc4), 0, wb.getBottom(), false); tg.addColour (0.48, lbskin::tone (0xff2b6cb5)); tg.addColour (0.52, lbskin::tone (0xff06224a)); g.setGradientFill (tg); g.fillPath (w); g.setColour (col::ink); g.strokePath (w, PathStrokeType (0.7f));
        auto card = [&] (float x, float y, float cw, float h, Colour c, const char* tag)
        {
            const Rectangle<float> q (x, y, cw, h); g.setColour (lbskin::tone (0xff2f527a).withAlpha (0.28f)); g.fillPath (cut (q.translated (1.5f, 2.5f), 10)); ColourGradient f (lbskin::tone (0xfff3f9ff), x, y, lbskin::tone (0xffc4d9ee), x, y + h, false); f.addColour (0.5, lbskin::tone (0xffdceaf7)); g.setGradientFill (f); g.fillPath (cut (q, 10));
            g.setColour (lbskin::tone (juce::Colours::white)); g.strokePath (cut (q.reduced (1.6f), 9), PathStrokeType (1.f)); g.setColour (lbskin::tone (0xff5f82a8)); g.strokePath (cut (q, 10), PathStrokeType (1.3f));
            g.setGradientFill (ColourGradient (c, x, 0, c.withAlpha (0.1f), x + cw, 0, false)); g.fillRect (x + 10, y, cw - 10, 3.f);
            for (int i = 0; i < 14; ++i) { g.setColour (c.withAlpha (0.45f)); g.fillRect (x + cw - 20 - i * 4.f, y + h - 6, i % 3 ? 1.f : 2.2f, 3.5f); }
            g.setColour (col::soft); g.setFont (fnt (8)); g.drawText (tag, Rectangle<float> (x + cw - 170, y + h - 9, 88, 8), Justification::right);
        };
        card (10, 400, 980, 96, col::eq, "EQ-01"); card (10, 504, 490, 288, col::comp, "DYN-02"); card (502, 504, 488, 288, col::rev, "SPACE-03"); card (1000, 54, 270, 738, col::go, "AUTO-04");
        for (auto s : { Point<float> (994.5f, 400), Point<float> (994.5f, 788), Point<float> (5, 498), Point<float> (1274, 420) }) { g.setGradientFill (metal ({ s.x - 4, s.y - 4, 8, 8 })); g.fillEllipse (s.x - 4, s.y - 4, 8, 8); g.setColour (lbskin::tone (0xff4a6f98)); g.drawEllipse (s.x - 4, s.y - 4, 8, 8, 1); g.drawLine (s.x - 2.5f, s.y - 2, s.x + 2.5f, s.y + 2, 1.2f); }
    }
    void paint (Graphics& g) override
    {
        if (bg.isNull()) drawBackground(); g.drawImage (bg, getLocalBounds().toFloat());
        g.setColour (col::ink); g.setFont (fnt (15, true)); g.drawText ("ONE CLICK", 1022, 62, 130, 24, Justification::left);
        g.setColour (col::soft); g.setFont (fnt (12)); g.setColour (clipT > 0 ? lbskin::tone (0xffd81e3a) : col::soft); g.setFont (fnt (11.5f, clipT > 0)); { auto db = [] (float x) { const float q = std::abs (x) < 0.05f ? 0.f : x; return String (q, 1); }; g.drawFittedText ((clipT > 0 ? "CLIP " : "peak ") + (pkShow > 1e-5f ? db (Decibels::gainToDecibels (pkShow)) : String ("-")) + "  match " + db (p.engine.shownMatch.load()) + (p.matchLimited() ? " (safe)" : ""), 1106, 62, 156, 24, Justification::centredRight, 1, 0.7f); } g.setColour (col::ink); g.setFont (fnt (11, true)); g.drawText ("QUICK TONE", 1012, 644, 100, 16, Justification::left);
        g.setColour (p.learnTarget >= 0 ? col::comp : col::soft); g.setFont (fnt (11)); const double ms = 1000.0 * p.engine.total / jmax (1.0, p.engine.fs);
        g.drawFittedText (p.learnTarget >= 0 ? "Move a control for " + targetName (p.learnTarget) : String (ms, 1) + " ms latency", 1170, 8, 100, 32, Justification::centredRight, 2);
        if (tab[0] == 3) { g.setColour (col::soft); g.setFont (fnt (11)); g.drawFittedText ("range below 0 = quieter parts pushed down, above 0 = loud parts lifted", 424, 712, 72, 72, Justification::centredLeft, 6); }
        if (tab[1] == 1) { g.setColour (col::soft); g.setFont (fnt (12)); g.drawText ("100% = same as the Decay knob. Below shortens that range, above lengthens it.", 516, 716, 460, 20, Justification::left); }
    }
    void srcMenu() { PopupMenu m; for (int i = 0; i < srcUnknown; ++i) m.addItem (i + 1, kSourceNames[i], true, i == p.sourceOverride); m.addSeparator(); m.addItem (500, "Use the track name as a hint" + (p.trackName.isEmpty() ? String (" (no name received)") : " (" + p.trackName.substring (0, 28) + ")"), true, p.useTrackName); Component::SafePointer<Root> s (this); m.showMenuAsync (PopupMenu::Options().withTargetComponent (srcB), [s] (int r) { if (s && r == 500) { s->p.useTrackName = ! s->p.useTrackName; ++s->p.uiRev; } else if (s && r > 0) { s->p.sourceOverride = r - 1; ++s->p.uiRev; } }); }
    void mapMenu()
    {
        PopupMenu m, z, a; for (int t : { (int) tOneClick, (int) tUndo, (int) tSwapAB, (int) tBandSelect, (int) tBandFreq, (int) tBandGain, (int) tBandQ }) { const auto l = p.mapLabel (t); a.addItem (100 + t - kNumParams, targetName (t) + (l.isEmpty() ? String() : "   " + l)); }
        m.addSectionHeader ("Right-click any control for MIDI learn"); m.addSubMenu ("Learn", a); m.addItem (1, "Load MiniLab 3 map (PUNCH-12 program)"); m.addItem (2, "Clear all mappings"); m.addItem (3, "Save as default map"); m.addItem (4, "Cancel learn", p.learnTarget >= 0); m.addSeparator(); for (int s : { 75, 90, 100, 125, 150 }) z.addItem (1000 + s, String (s) + "%"); m.addSubMenu ("Window size", z); m.setLookAndFeel (&getLookAndFeel());
        Component::SafePointer<Root> s (this); m.showMenuAsync (PopupMenu::Options(), [s] (int r) { if (! s || r == 0) return; auto& p = s->p; if (r == 1) p.miniLabMap(); else if (r == 2) p.clearMap(); else if (r == 3) p.saveDefaultMap(); else if (r == 4) p.learnTarget = -1; else if (r >= 1000) { if (s->setScale) s->setScale (r - 1000); } else if (r >= 100) p.learnTarget = kNumParams + r - 100; s->repaint(); });
    }
};

struct TrivetEditor : AudioProcessorEditor
{
    struct Look : LookAndFeel_V4
    {
        Look()
        {
            setColour (PopupMenu::backgroundColourId, lbskin::tone (0xffe6f1fb)); setColour (PopupMenu::textColourId, col::ink); setColour (PopupMenu::headerTextColourId, col::soft); setColour (PopupMenu::highlightedBackgroundColourId, col::eq); setColour (PopupMenu::highlightedTextColourId, lbskin::tone (juce::Colours::white));
            setColour (TooltipWindow::backgroundColourId, lbskin::tone (0xfff3f9ff)); setColour (TooltipWindow::textColourId, col::ink); setColour (TooltipWindow::outlineColourId, col::eq); setColour (ScrollBar::thumbColourId, lbskin::tone (0xff7fa6cf));
        }
        Font getPopupMenuFont() override { return fnt (15); }
    } look;
    Root root; TooltipWindow tips { this, 700 };
    TrivetEditor (TrivetProcessor& p) : AudioProcessorEditor (p), root (p) { setLookAndFeel (&look); addAndMakeVisible (root); setResizable (true, true); getConstrainer()->setFixedAspectRatio (1280.0 / 800); setResizeLimits (832, 520, 2560, 1600); root.setScale = [this] (int s) { setSize (1280 * s / 100, 800 * s / 100); }; setSize (1152, 720); }
    ~TrivetEditor() override { setLookAndFeel (nullptr); }
    void paint (Graphics& g) override { g.fillAll (col::paper); }
    void resized() override { root.setTransform (AffineTransform::scale (getWidth() / 1280.f)); root.setBounds (0, 0, 1280, 800); }
};
AudioProcessorEditor* TrivetProcessor::createEditor() { return lbskin::framed (new TrivetEditor (*this)); }
