#include "LoopbladeSkin.h"
#include "Voice4Editor.h"
#include "../Aira/AiraStyle.h"

using juce::Colour;
using juce::Rectangle;

namespace
{
const juce::Point<float> kSens { 87, 137 }, kVol { 725, 40 }, kAuto { 195, 138 }, kHarm { 280, 138 }, kVoc { 365, 138 },
                         kStopP { 468, 138 }, kPlayP { 553, 138 }, kDial { 510, 318 };
constexpr float kSlTop = 258, kSlBot = 390;
const float kSlX[3] = { 229, 331, 686 };
}

Voice4Editor::Voice4Editor (Voice4Processor& p) : AudioProcessorEditor (&p), proc (p)
{
    setResizable (true, true);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (W / H);
    setResizeLimits (480, (int) (480 * H / W), 1400, (int) (1400 * H / W));
    setSize (800, 450);
    startTimerHz (30);
}

const char* Voice4Editor::paramFor (int c) const
{
    switch (c)
    {
        case cSens: return "sens"; case cVolume: return "volume"; case cPitch: return "pitch"; case cFormant: return "formant";
        case cReverb: return "reverb"; case cScatter: return "scatter"; case cAuto: return "autoPitch"; case cHarm: return "harmony"; case cVoc: return "vocoder";
        default: return nullptr;
    }
}

int Voice4Editor::hit (juce::Point<float> p) const
{
    if (p.getDistanceFrom (kSens) < 16) return cSens;
    if (p.getDistanceFrom (kVol) < 16) return cVolume;
    if (p.getDistanceFrom (kAuto) < 28) return cAuto;
    if (p.getDistanceFrom (kHarm) < 28) return cHarm;
    if (p.getDistanceFrom (kVoc) < 28) return cVoc;
    if (p.getDistanceFrom (kStopP) < 26) return cStop;
    if (p.getDistanceFrom (kPlayP) < 26) return cPlay;
    if (p.getDistanceFrom (kDial) < 72) return cScatter;
    for (int i = 0; i < 3; ++i)
        if (Rectangle<float> (kSlX[i] - 30, kSlTop - 14, 60, kSlBot - kSlTop + 28).contains (p)) return i == 0 ? cPitch : i == 1 ? cFormant : cReverb;
    return cNone;
}

juce::String Voice4Editor::displayText()
{
    if (juce::Time::getMillisecondCounter() < flashUntil) return flashText;
    switch (proc.loopState.load())
    {
        case Voice4Processor::lpRec: return "rEC";
        case Voice4Processor::lpOverdub: return "rEC";
        default: break;
    }
    return juce::String (proc.displayBpm.load(), 1);
}

void Voice4Editor::paint (juce::Graphics& g)
{
    using namespace aira;
    g.addTransform (juce::AffineTransform::scale (getWidth() / W));
    g.fillAll (lbskin::tone (0xff0b0b0c));
    const Rectangle<float> body (6, 6, W - 12, H - 12);
    g.setColour (lbskin::tone (0xffc4161c)); g.fillRoundedRectangle (body, 16);
    g.setGradientFill (juce::ColourGradient (lbskin::tone (0xff222326), 0, 0, lbskin::tone (0xff141517), 0, H, false));
    g.fillRoundedRectangle (body.withTrimmedBottom (10), 16);
    // inner panel
    const Rectangle<float> inner (150, 80, 625, 335);
    g.setColour (lbskin::tone (0xff0f1011)); g.fillRoundedRectangle (inner, 6);
    g.setColour (lbskin::tone (0x22ffffff)); g.drawRoundedRectangle (inner, 6, 1);
    g.setColour (lbskin::tone (0xffeeeeee));
    g.setFont (juce::Font (juce::FontOptions (22.0f, juce::Font::bold)).withHorizontalScale (1.1f));
    g.drawText ("VOICE-4", Rectangle<float> (50, 22, 200, 26), juce::Justification::centredLeft);
    g.setColour (kInkDim); g.setFont (font (8.5f, true));
    g.drawText ("VOICE TWEAKER", Rectangle<float> (52, 46, 200, 11), juce::Justification::centredLeft);
    // jacks (decor)
    for (float x : { 465.0f, 523.0f, 585.0f, 642.0f })
    {
        g.setColour (lbskin::tone (0xff050505)); g.fillEllipse (x - 11, 26, 22, 22);
        g.setColour (lbskin::tone (0xff3a3a3a)); g.drawEllipse (x - 11, 26, 22, 22, 1.5f);
    }
    g.setColour (kInk); g.setFont (font (7.5f, true));
    g.drawText ("IN-SYNC-OUT", Rectangle<float> (450, 52, 90, 10), juce::Justification::centred);
    g.drawText ("IN-MIX-OUT", Rectangle<float> (570, 52, 90, 10), juce::Justification::centred);
    // mic block
    g.setColour (lbskin::tone (0xff1c1d1f)); g.fillRoundedRectangle (35, 255, 105, 180, 8);
    g.setColour (kInk); g.setFont (font (9.0f, true)); g.drawText ("MIC IN", Rectangle<float> (35, 385, 105, 14), juce::Justification::centred);

    drawKnob (g, kSens, 12, proc.apvts.getParameter ("sens")->getValue(), {}, "SENS");
    drawKnob (g, kVol, 12, proc.apvts.getParameter ("volume")->getValue(), {}, "VOLUME");
    const float pk = proc.peak.load();
    g.setColour (pk > 0.9f ? lbskin::tone (0xffff2020) : pk > 0.05f ? lbskin::tone (0xff60ff60).withAlpha (juce::jmin (1.0f, pk * 3)) : lbskin::tone (0xff333333));
    g.fillEllipse (kSens.x - 3, 200, 6, 6);
    g.setColour (kInk); g.setFont (font (8.0f, true)); g.drawText ("PEAK", Rectangle<float> (kSens.x - 30, 208, 60, 10), juce::Justification::centred);

    // round effect buttons
    auto roundBtn = [&] (juce::Point<float> c, const juce::String& t, bool lit, bool dn, float r = 26)
    {
        g.setColour (lbskin::tone (0x90000000)); g.fillEllipse (c.x - r, c.y - r + (dn ? 1.0f : 3.0f), r * 2, r * 2);
        const auto cc = c.translated (0, dn ? 1.5f : 0);
        g.setGradientFill (juce::ColourGradient (lbskin::tone (0xff3a2a26), cc.x, cc.y - r, lbskin::tone (0xff160f0d), cc.x, cc.y + r, false));
        g.fillEllipse (cc.x - r, cc.y - r, r * 2, r * 2);
        if (lit) { g.setColour (kOrange.withAlpha (0.35f)); g.fillEllipse (cc.x - r, cc.y - r, r * 2, r * 2); }
        g.setColour (lit ? lbskin::tone (0xffffb070) : kOrange);
        g.setFont (font (9.0f, true));
        g.drawFittedText (t, Rectangle<float> (cc.x - r + 4, cc.y - 12, r * 2 - 8, 24).toNearestInt(), juce::Justification::centred, 2);
    };
    roundBtn (kAuto, "AUTO\nPITCH", proc.param ("autoPitch") > 0.5f && ((int) proc.param ("apMode") == 2 || (juce::Time::getMillisecondCounter() / 300) % 2), down == cAuto);
    roundBtn (kHarm, "HARMONY", proc.param ("harmony") > 0.5f, down == cHarm);
    roundBtn (kVoc, "VOCODER", proc.param ("vocoder") > 0.5f, down == cVoc);

    // looper
    const int ls = proc.loopState.load();
    g.setColour (kInk); g.setFont (font (8.5f, true));
    g.drawText ("LOOPER", Rectangle<float> (470, 96, 80, 10), juce::Justification::centred);
    g.drawLine (494, 138, 527, 138, 1.0f);
    roundBtn (kStopP, "", false, down == cStop, 24);
    g.setColour (lbskin::tone (0xff9a9a9a)); g.fillRect (kStopP.x - 5, kStopP.y - 5 + (down == cStop ? 1.5f : 0), 10.0f, 10.0f);
    roundBtn (kPlayP, "", false, down == cPlay, 24);
    {
        const bool rec = ls == Voice4Processor::lpRec || ls == Voice4Processor::lpOverdub, play = ls == Voice4Processor::lpPlay;
        const bool stopped = ls == Voice4Processor::lpStop;
        const Colour c = rec ? Colour (lbskin::tone (0xffff3030)) : (play || (stopped && (juce::Time::getMillisecondCounter() / 400) % 2)) ? Colour (lbskin::tone (0xff3ee07a)) : Colour (lbskin::tone (0xff6fdc8a)).withAlpha (0.35f);
        juce::Path tri; tri.addTriangle (kPlayP.x - 9, kPlayP.y - 6, kPlayP.x - 9, kPlayP.y + 6, kPlayP.x - 1, kPlayP.y);
        g.setColour (c); g.fillPath (tri); g.fillEllipse (kPlayP.x + 1, kPlayP.y - 5, 10, 10);
    }
    g.setColour (kInk); g.setFont (font (7.5f, true));
    g.drawFittedText ("CLEAR\n(HOLD)", Rectangle<int> ((int) kStopP.x - 30, 166, 60, 22), juce::Justification::centred, 2);
    g.drawFittedText ("UNDO/REDO\n(HOLD)", Rectangle<int> ((int) kPlayP.x - 40, 166, 80, 22), juce::Justification::centred, 2);

    draw7Seg (g, { 623, 103, 125, 62 }, displayText(), 4);

    // sliders
    const char* sl[3] = { "PITCH", "FORMANT", "REVERB" };
    const char* top[3] = { "+OCT", "+10", "MAX" }; const char* bot[3] = { "-OCT", "-10", "OFF" };
    const char* ids[3] = { "pitch", "formant", "reverb" };
    for (int i = 0; i < 3; ++i)
    {
        const float x = kSlX[i];
        g.setColour (kInk); g.setFont (font (9.0f, true));
        g.drawText (sl[i], Rectangle<float> (x - 50, 208, 100, 12), juce::Justification::centred);
        g.setFont (font (7.5f, true));
        g.drawText (top[i], Rectangle<float> (x - 62, kSlTop - 6, 30, 10), juce::Justification::centredRight);
        g.drawText (bot[i], Rectangle<float> (x - 62, kSlBot - 4, 30, 10), juce::Justification::centredRight);
        g.setColour (lbskin::tone (0xff050505)); g.fillRoundedRectangle (x - 10, kSlTop - 12, 20, kSlBot - kSlTop + 24, 4);
        g.setColour (lbskin::tone (0xff555555));
        for (int t = 0; t <= 10; ++t) { const float y = kSlTop + (kSlBot - kSlTop) * t / 10.0f; g.drawLine (x + 18, y, x + 30, y, t % 5 == 0 ? 1.4f : 0.8f); g.drawLine (x - 30, y, x - 18, y, t % 5 == 0 ? 1.4f : 0.8f); }
        const float v = proc.apvts.getParameter (ids[i])->getValue();
        const float y = kSlBot - v * (kSlBot - kSlTop);
        g.setColour (lbskin::tone (0x90000000)); g.fillRoundedRectangle (x - 30, y - 9, 60, 22, 3);
        g.setGradientFill (juce::ColourGradient (lbskin::tone (0xff4a4b4e), 0, y - 11, lbskin::tone (0xff1c1d1f), 0, y + 11, false));
        g.fillRoundedRectangle (x - 30, y - 11, 60, 22, 3);
        g.setColour (lbskin::tone (0xffeeeeee)); g.drawLine (x - 26, y, x + 26, y, 2.0f);
    }

    // scatter dial with ring
    {
        g.setColour (kInk); g.setFont (font (9.0f, true));
        g.drawText ("SCATTER", Rectangle<float> (kDial.x - 50, 208, 100, 12), juce::Justification::centred);
        const float v = proc.apvts.getParameter ("scatter")->getValue();
        juce::Path ring; ring.addCentredArc (kDial.x, kDial.y, 76, 76, 0, -2.5f, 2.5f, true);
        g.setColour (lbskin::tone (0xffd8d8d8)); g.strokePath (ring, juce::PathStrokeType (5.0f));
        juce::Path val; val.addCentredArc (kDial.x, kDial.y, 76, 76, 0, -2.5f, -2.5f + 5.0f * v, true);
        g.setColour (kOrange); g.strokePath (val, juce::PathStrokeType (5.0f));
        drawKnob (g, kDial, 50, v, {}, {});
    }

    // MIDI / pitch status line
    g.setColour (kInkDim); g.setFont (font (8.0f, true));
    juce::String status = juce::String ("KEY ") + v4::keyName ((int) proc.param ("key")) + (proc.param ("scale") < 0.5f ? "m" : proc.param ("scale") < 1.5f ? " CHR" : "")
                        + "   HARM " + v4::harmonyName ((int) proc.param ("harmType"))
                        + "   FX " + juce::String (((int) proc.param ("fxType") == 0 ? "RVB" : (int) proc.param ("fxType") == 1 ? "ECHO" : (int) proc.param ("fxType") == 2 ? "DLY" : "CHO"));
    if (proc.heldNotes.load() > 0) status << "   MIDI KEY IN x" << proc.heldNotes.load();
    if (proc.detectedNote.load() > 0) status << "   IN " << juce::String (proc.detectedNote.load(), 1);
    g.drawText (status, Rectangle<float> (160, 398, 600, 12), juce::Justification::centredLeft);
}

void Voice4Editor::settingsMenu (int c)
{
    juce::PopupMenu m;
    auto choice = [&] (juce::PopupMenu& menu, const char* id, int base)
    {
        if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (id)))
            for (int i = 0; i < p->choices.size(); ++i) menu.addItem (base + i, p->choices[i], true, p->getIndex() == i);
    };
    juce::PopupMenu a, b, d;
    if (c == cAuto)
    {
        m.addSectionHeader ("AUTO PITCH");
        choice (a, "apMode", 100); m.addSubMenu ("Mode (Auto / robot fixed pitch)", a);
        for (int v : { 25, 50, 75, 100 }) b.addItem (200 + v, juce::String (v) + "%", true, juce::roundToInt (proc.param ("apDepth") * 100) == v);
        m.addSubMenu ("Correction depth", b);
        choice (d, "lowCut", 300); m.addSubMenu ("Low cut filter", d);
    }
    else if (c == cHarm)
    {
        m.addSectionHeader ("HARMONY / KEY");
        choice (a, "key", 400); m.addSubMenu ("Key", a);
        choice (b, "scale", 500); m.addSubMenu ("Scale", b);
        choice (d, "harmType", 600); m.addSubMenu ("Harmony type", d);
        juce::PopupMenu gt; choice (gt, "gate", 700); m.addSubMenu ("Noise gate", gt);
    }
    else
    {
        m.addSectionHeader ("VOCODER / EFFECT");
        const char* waves[] = { "Saw (thin)", "Saw", "Square", "Pulse", "Noise" };
        for (int i = 0; i < 5; ++i) a.addItem (800 + i, waves[i]);
        m.addSubMenu ("Carrier waveform", a);
        choice (b, "fxType", 900); m.addSubMenu ("Reverb slider effect", b);
        m.addItem (1000, "MIDI KEY IN (play vocoder / robot from MIDI)", true, proc.param ("keyIn") > 0.5f);
    }
    juce::Component::SafePointer<Voice4Editor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->proc;
        if (r >= 100 && r < 200) p.setParam ("apMode", (float) (r - 100));
        else if (r >= 200 && r < 300) p.setParam ("apDepth", (r - 200) / 100.0f);
        else if (r >= 300 && r < 400) p.setParam ("lowCut", (float) (r - 300));
        else if (r >= 400 && r < 500) p.setParam ("key", (float) (r - 400));
        else if (r >= 500 && r < 600) p.setParam ("scale", (float) (r - 500));
        else if (r >= 600 && r < 700) p.setParam ("harmType", (float) (r - 600));
        else if (r >= 700 && r < 800) p.setParam ("gate", (float) (r - 700));
        else if (r >= 800 && r < 900) { const float wv[] = { 0.1f, 0.3f, 0.5f, 0.7f, 0.95f }; p.setParam ("vocWave", wv[r - 800]); }
        else if (r >= 900 && r < 1000) p.setParam ("fxType", (float) (r - 900));
        else if (r == 1000) p.setParam ("keyIn", p.param ("keyIn") > 0.5f ? 0.0f : 1.0f);
    });
}

void Voice4Editor::mouseDown (const juce::MouseEvent& e)
{
    const auto p = toLogical (e.position);
    const int c = hit (p);
    if (e.mods.isPopupMenu()) { if (c == cAuto || c == cHarm || c == cVoc) settingsMenu (c); return; }
    down = c; downTime = juce::Time::getMillisecondCounter();
    if (c == cAuto || c == cHarm || c == cVoc) { auto* prm = proc.apvts.getParameter (paramFor (c)); prm->setValueNotifyingHost (prm->getValue() > 0.5f ? 0.0f : 1.0f); return; }
    if (const char* id = paramFor (c)) { drag = c; dragY = p.y; dragStart = proc.apvts.getParameter (id)->getValue(); }
}

void Voice4Editor::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == cNone) return;
    const auto p = toLogical (e.position);
    auto* prm = proc.apvts.getParameter (paramFor (drag));
    float v;
    if (drag == cPitch || drag == cFormant || drag == cReverb) v = (kSlBot - p.y) / (kSlBot - kSlTop);
    else v = dragStart + (dragY - p.y) * (e.mods.isShiftDown() ? 0.0015f : 0.005f);
    prm->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, v));
    const float plain = prm->convertFrom0to1 (prm->getValue());
    if (drag == cPitch) flash ((plain >= 0 ? "P " : "P") + juce::String (juce::roundToInt (plain)));
    else if (drag == cFormant) flash ((plain >= 0 ? "F " : "F") + juce::String (juce::roundToInt (plain)));
    else if (drag == cScatter) { const int ph = juce::jlimit (0, 9, (int) (plain * 10)); flash (plain < 0.01f ? "oFF" : juce::String (ph + 1).paddedLeft ('0', 2) + juce::String (juce::roundToInt ((plain * 10 - ph) * 99)).paddedLeft ('0', 2)); }
    else flash (juce::String (juce::roundToInt (prm->getValue() * 100)));
}

void Voice4Editor::mouseUp (const juce::MouseEvent&)
{
    const bool longPress = juce::Time::getMillisecondCounter() - downTime > 700;
    if (down == cStop) { proc.loopCmd = longPress ? 3 : 2; flash (longPress ? "CLr" : "StoP"); }
    if (down == cPlay)
    {
        if (longPress) { proc.loopCmd = 4; flash (proc.canUndo ? "UndO" : "----"); }
        else { proc.loopCmd = 1; }
    }
    down = cNone; drag = cNone;
}

void Voice4Editor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int c = hit (toLogical (e.position));
    if (c == cPitch || c == cFormant) proc.apvts.getParameter (paramFor (c))->setValueNotifyingHost (0.5f);
    if (c == cScatter) proc.apvts.getParameter ("scatter")->setValueNotifyingHost (0.0f);
}

void Voice4Editor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int c = hit (toLogical (e.position));
    if (const char* id = paramFor (c))
        if (c != cAuto && c != cHarm && c != cVoc)
        {
            auto* prm = proc.apvts.getParameter (id);
            prm->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, prm->getValue() + (w.deltaY > 0 ? 0.02f : -0.02f)));
        }
}
