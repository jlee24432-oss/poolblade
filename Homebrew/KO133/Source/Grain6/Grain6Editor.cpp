#include "LoopbladeSkin.h"
#include "Grain6Editor.h"
#include "../Aira/AiraStyle.h"

using namespace g6;
using juce::Colour;
using juce::Rectangle;

namespace
{
const char* kKeyNames[16] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B", "C", "OCT-", "OCT+", "TIE" };
const char* kKeyShift[16] = { "EXIT", "ENTER", "SHUFFLE", "LAST", "PAGE<", "PAGE>", "P.ENV", "VOICE", "FILTER", "MIXER", "DLY/REV", "ALL", "PAD", "MOTION", "MENU", "WRITE" };
const int kFxForBtn[6] = { fxLooper, fxChromPS, fxSyncDelay, fxFilterDrive, fxScatter, -1 };
}

Grain6Editor::Grain6Editor (Grain6Processor& p) : AudioProcessorEditor (&p), proc (p)
{
    setResizable (true, true);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (W / H);
    setResizeLimits (600, (int) (600 * H / W), 1600, (int) (1600 * H / W));
    setSize (1000, 440);
    startTimerHz (30);
}

void Grain6Editor::timerCallback()
{
    for (int s = 0; s <= kSlots; ++s)
    {
        const unsigned t = proc.trig[s].load();
        if (t != lastTrig[s]) { lastTrig[s] = t; glow[s] = 1.0f; } else glow[s] *= 0.82f;
    }
    if (proc.smpState.load() == Grain6Processor::smpDone) { proc.finishSampling(); flash ("donE"); }
    repaint();
}

Rectangle<float> Grain6Editor::btnRect (int b) const
{
    switch (b)
    {
        case bShift: return { 40, 168, 70, 26 };
        case bPattern: return { 122, 168, 70, 26 };
        case bPlay: return { 40, 222, 70, 28 };
        case bRec: return { 122, 222, 70, 28 };
        case bLooper: return { 232, 104, 70, 26 };
        case bPitch: return { 322, 104, 70, 26 };
        case bDelay: return { 412, 104, 70, 26 };
        case bFilter: return { 232, 146, 70, 26 };
        case bScatter: return { 322, 146, 70, 26 };
        case bMfx: return { 412, 146, 70, 26 };
        case bLofi: return { 610, 100, 62, 26 };
        case bGate: return { 690, 100, 62, 26 };
        case bBankA: return { 770, 100, 62, 26 };
        case bBankB: return { 850, 100, 62, 26 };
        case bSampling: return { 518, 118, 56, 56 };
        case bDelete: return { 610, 142, 62, 26 };
        case bLoop: return { 690, 142, 62, 26 };
        case bBankC: return { 770, 142, 62, 26 };
        case bBankD: return { 850, 142, 62, 26 };
        case bGranular: return { 916, 196, 66, 32 };
        case bKybd: return { 916, 238, 66, 32 };
        default: return {};
    }
}

juce::Point<float> Grain6Editor::knobPos (int k) const
{
    static const juce::Point<float> pos[8] = { { 268, 62 }, { 358, 62 }, { 448, 62 }, { 545, 62 }, { 645, 62 }, { 745, 62 }, { 845, 62 }, { 115, 128 } };
    return pos[juce::jlimit (0, 7, k)];
}

juce::String Grain6Editor::knobLabel (int k) const
{
    const bool gr = proc.selPad.load() >= 6;
    if (k == 7) return "TEMPO/VALUE";
    if (k < 3)
    {
        if (page == pgVoice && gr) { const char* n[3] = { "SPREAD", "GRAINS", "SHAPE" }; return n[k]; }
        if (page == pgPEnv) { const char* n[3] = { "P.ENV DEPTH", "P.ENV DECAY", "-" }; return n[k]; }
        return juce::String ("CTRL") + juce::String (k + 1);
    }
    const int i = k - 3;
    switch (page)
    {
        case pgVoice: { if (gr) { const char* n[4] = { "HEAD SPEED", "DETUNE", "REVERSE", "JITTER" }; return n[i]; } const char* n[4] = { "ATTACK", "DECAY", "SUSTAIN", "RELEASE" }; return n[i]; }
        case pgFilter: { const char* n[4] = { "FLT TYPE", "CUTOFF", "RESO", "ENV DEPTH" }; return n[i]; }
        case pgMixer: { const char* n[4] = { "PAN", "SEND DLY", "SEND REV", "LEVEL" }; return n[i]; }
        case pgDlyRev: { const char* n[4] = { "DLY TIME", "DLY LEVEL", "REV TIME", "REV LEVEL" }; return n[i]; }
        default: { if (gr) { const char* n[4] = { "PITCH", "HEAD POS", "GRAIN SIZE", "LEVEL" }; return n[i]; } const char* n[4] = { "PITCH", "START", "END", "LEVEL" }; return n[i]; }
    }
}

float Grain6Editor::getKnob (int k)
{
    if (k == 7) return (proc.param ("bpm") - 40.0f) / 260.0f;
    const bool gr = proc.selPad.load() >= 6;
    const juce::SpinLock::ScopedLockType sl (proc.lock);
    auto& S = proc.slots[(size_t) juce::jmin (curSlot(), kSlots - 1)];
    auto& G = proc.gran;
    if (k < 3)
    {
        if (page == pgVoice && gr) { const int gk[3] = { grSpread, grGrains, grShape }; return G[gk[k]]; }
        if (page == pgPEnv) return k == 0 ? (S.p[ppPEnvDepth] + 24.0f) / 48.0f : k == 1 ? S.p[ppPEnvDecay] : 0.0f;
        return proc.mfxCtrl[proc.mfxType.load()][k];
    }
    const int i = k - 3;
    switch (page)
    {
        case pgVoice: if (gr) { const int gk[4] = { grHeadSpeed, grDetune, grRevProb, grJitter }; return G[gk[i]]; } { const int pk[4] = { ppAtk, ppDec, ppSus, ppRel }; return S.p[pk[i]]; }
        case pgFilter: return i == 0 ? S.p[ppFltType] / 2.0f : i == 1 ? S.p[ppCutoff] : i == 2 ? S.p[ppReso] : (S.p[ppFltEnv] + 1.0f) * 0.5f;
        case pgMixer: return i == 0 ? (S.p[ppPan] + 1.0f) * 0.5f : i == 1 ? S.p[ppSendDly] : i == 2 ? S.p[ppSendRev] : S.p[ppLevel];
        case pgDlyRev: { const char* id[4] = { "dlyTime", "dlyLevel", "revTime", "revLevel" }; return proc.apvts.getRawParameterValue (id[i])->load(); }
        default:
            if (gr) return i == 0 ? (G[grCoarse] + 24.0f) / 48.0f : i == 1 ? G[grHeadPos] : i == 2 ? G[grSize] : G[grLevel];
            return i == 0 ? (S.p[ppCoarse] + 24.0f) / 48.0f : i == 1 ? S.p[ppStart] : i == 2 ? S.p[ppEnd] : S.p[ppLevel];
    }
}

void Grain6Editor::setKnob (int k, float v)
{
    v = juce::jlimit (0.0f, 1.0f, v);
    if (k == 7) { proc.setParam ("bpm", 40.0f + v * 260.0f); return; }
    if (page == pgDlyRev && k >= 3) { const char* id[4] = { "dlyTime", "dlyLevel", "revTime", "revLevel" }; proc.setParam (id[k - 3], v); return; }
    const bool gr = proc.selPad.load() >= 6;
    const int slot = curSlot();
    {
        const juce::SpinLock::ScopedLockType sl (proc.lock);
        auto& S = proc.slots[(size_t) juce::jmin (slot, kSlots - 1)];
        auto& G = proc.gran;
        if (k < 3)
        {
            if (page == pgVoice && gr) { const int gk[3] = { grSpread, grGrains, grShape }; G[gk[k]] = v; }
            else if (page == pgPEnv) { if (k == 0) S.p[ppPEnvDepth] = std::round (v * 48.0f - 24.0f); else if (k == 1) S.p[ppPEnvDecay] = v; }
            else proc.mfxCtrl[proc.mfxType.load()][k] = v;
        }
        else
        {
            const int i = k - 3;
            switch (page)
            {
                case pgVoice: if (gr) { const int gk[4] = { grHeadSpeed, grDetune, grRevProb, grJitter }; G[gk[i]] = v; } else { const int pk[4] = { ppAtk, ppDec, ppSus, ppRel }; S.p[pk[i]] = v; } break;
                case pgFilter: if (i == 0) S.p[ppFltType] = std::round (v * 2.0f); else if (i == 1) S.p[ppCutoff] = v; else if (i == 2) S.p[ppReso] = v; else S.p[ppFltEnv] = v * 2.0f - 1.0f; break;
                case pgMixer: if (i == 0) S.p[ppPan] = v * 2.0f - 1.0f; else if (i == 1) S.p[ppSendDly] = v; else if (i == 2) S.p[ppSendRev] = v; else S.p[ppLevel] = v; break;
                default:
                    if (gr) { if (i == 0) G[grCoarse] = std::round (v * 48.0f - 24.0f); else if (i == 1) G[grHeadPos] = v; else if (i == 2) G[grSize] = v; else G[grLevel] = v; }
                    else { if (i == 0) S.p[ppCoarse] = std::round (v * 48.0f - 24.0f); else if (i == 1) S.p[ppStart] = juce::jmin (v, S.p[ppEnd] - 0.005f); else if (i == 2) S.p[ppEnd] = juce::jmax (v, S.p[ppStart] + 0.005f); else S.p[ppLevel] = v; }
                    break;
            }
        }
    }
    if (page == pgTop && k >= 3)
    {
        // motion recording (PITCH / START / END / LEVEL) while recording + playing
        float stored = v;
        if (k == 3) stored = std::round (v * 48.0f - 24.0f);
        proc.recordMotion (gr ? kGranularPad : slot, k - 3, stored);
    }
}

//==============================================================================
juce::String Grain6Editor::displayText()
{
    if (juce::Time::getMillisecondCounter() < flashUntil) return flashText;
    const int st = proc.smpState.load();
    if (st == Grain6Processor::smpArmed) return (juce::Time::getMillisecondCounter() / 300) % 2 ? "SNPL" : "    ";
    if (st == Grain6Processor::smpRec) return "rEC";
    switch (vmode)
    {
        case vShuffle: return "SH" + juce::String (juce::roundToInt (proc.param ("shuffle") * 99)).paddedLeft ('0', 2);
        case vLast: { const juce::SpinLock::ScopedLockType sl (proc.lock); return "L." + juce::String (proc.patterns[(size_t) proc.curPat.load()].length).paddedLeft (' ', 2); }
        case vMfxSelect: return mfxShort (proc.mfxType.load());
        default: break;
    }
    if (stepLoopMode) return "LooP";
    if (patternMode) return "P." + juce::String (proc.curPat.load() + 1).paddedLeft ('0', 2);
    return juce::String (proc.displayBpm.load(), 1);
}

int Grain6Editor::keyState (int i)
{
    if (kybd) return downKey == i || heldKybd == i ? 1 : 0;
    const juce::SpinLock::ScopedLockType sl (proc.lock);
    if (patternMode)
    {
        const int pi = patBank * 16 + i;
        if (pi == proc.curPat.load()) return 1;
        if (pi == proc.nextPat.load()) return (juce::Time::getMillisecondCounter() / 200) % 2;
        return proc.patterns[(size_t) pi].isEmpty() ? 0 : 3;
    }
    const auto& P = proc.patterns[(size_t) proc.curPat.load()];
    const int s = stepPage * 16 + i;
    if (s == proc.curStep.load() && proc.playingNow.load()) return 2;
    if (s >= P.length) return 0;
    const int slot = curSlot();
    for (int k = 0; k < P.s[s].count; ++k) if (P.s[s].n[k].pad == slot) return 1;
    return P.s[s].count > 0 ? 3 : 0;
}

void Grain6Editor::paint (juce::Graphics& g)
{
    using namespace aira;
    g.addTransform (juce::AffineTransform::scale (getWidth() / W));
    drawBody (g, W, H, lbskin::tone (0xffe6e21c), "GRAIN-6", "CREATIVE SAMPLER");
    g.setColour (lbskin::tone (0xff6a6c70));
    g.drawLine (212, 40, 212, 280, 1.0f); g.drawLine (500, 40, 500, 180, 1.0f);
    g.drawLine (232, 186, 482, 186, 1.0f);
    g.setColour (kInk); g.setFont (font (8.0f, true));
    g.drawText ("EFFECTS", Rectangle<float> (322, 180, 70, 12), juce::Justification::centred);
    g.drawText ("BANK", Rectangle<float> (770, 172, 142, 10), juce::Justification::centredRight);
    g.drawText ("STEP LOOP", Rectangle<float> (122, 198, 70, 12), juce::Justification::centred);
    g.drawText ("COPY", Rectangle<float> (40, 254, 70, 12), juce::Justification::centred);
    g.drawText ("QUANTIZE", Rectangle<float> (122, 254, 70, 12), juce::Justification::centred);
    g.drawText ("POLY", Rectangle<float> (690, 130, 62, 10), juce::Justification::centred);
    g.drawText ("MIC MUTE", Rectangle<float> (604, 172, 74, 10), juce::Justification::centred);
    g.drawText ("REVERSE", Rectangle<float> (684, 172, 74, 10), juce::Justification::centred);
    g.drawText ("HOLD", Rectangle<float> (916, 272, 66, 10), juce::Justification::centred);

    draw7Seg (g, { 40, 58, 152, 46 }, displayText(), 4);
    const Colour yel (lbskin::tone (0xffe6d21c)), wht (lbskin::tone (0xffe8e8e8));
    for (int k = 0; k < 8; ++k) drawKnob (g, knobPos (k), k == 7 ? 24.0f : 17.0f, getKnob (k), k < 3 ? yel : (k < 7 ? wht : Colour()), knobLabel (k));
    if (page != pgTop)
    {
        const char* pn[] = { "", "P.ENV", "VOICE", "FILTER", "MIXER", "DLY/REV" };
        g.setColour (kOrange); g.setFont (font (9.0f, true));
        g.drawText (juce::String ("EDIT: ") + pn[page], Rectangle<float> (520, 30, 200, 12), juce::Justification::centredLeft);
    }
    // MFX name under the CTRL knobs
    g.setColour (kInkDim); g.setFont (font (8.0f, true));
    g.drawText (mfxName (proc.mfxType.load()) + juce::String (proc.mfxOn.load() ? "  ON" : "  off"), Rectangle<float> (232, 30, 250, 12), juce::Justification::centredLeft);

    const int t = proc.mfxType.load();
    const bool on = proc.mfxOn.load();
    auto fxLit = [&] (int b) { const int ft = kFxForBtn[b - bLooper]; return on && (ft >= 0 ? t == ft : t > fxScatter); };
    drawButton (g, btnRect (bShift), "SHIFT", shift, downBtn == bShift, kInk);
    drawButton (g, btnRect (bPattern), "PATTERN", patternMode || stepLoopMode, downBtn == bPattern, kInk);
    drawButton (g, btnRect (bPlay), juce::CharPointer_UTF8 ("\xe2\x96\xb6"), proc.playingNow.load(), downBtn == bPlay, lbskin::tone (0xff3ee07a));
    drawButton (g, btnRect (bRec), juce::CharPointer_UTF8 ("\xe2\x97\x8f"), proc.recording.load(), downBtn == bRec, lbskin::tone (0xffff3030));
    const char* fxn[6] = { "LOOPER", "PITCH", "DELAY", "FILTER", "SCATTER", "MFX" };
    for (int b = bLooper; b <= bMfx; ++b) drawButton (g, btnRect (b), fxn[b - bLooper], fxLit (b), downBtn == b, kInk);
    bool lofi = false, gate = false, loop = false;
    if (proc.selPad.load() < 6) { const juce::SpinLock::ScopedLockType sl (proc.lock); auto& S = proc.slots[(size_t) curSlot()]; lofi = S.p[ppLofiOn] > 0.5f; gate = S.p[ppGate] > 0.5f; loop = S.p[ppLoop] > 0.5f; }
    drawButton (g, btnRect (bLofi), "LO-Fi", lofi, downBtn == bLofi);
    drawButton (g, btnRect (bGate), "GATE", gate, downBtn == bGate);
    drawButton (g, btnRect (bLoop), "LOOP", loop, downBtn == bLoop);
    drawButton (g, btnRect (bDelete), "DELETE", deleteMode, downBtn == bDelete, kInk);
    const int bk = proc.bank.load();
    const char* bn[4] = { "A/E", "B/F", "C/G", "D/H" };
    const int bb[4] = { bBankA, bBankB, bBankC, bBankD };
    for (int i = 0; i < 4; ++i) drawButton (g, btnRect (bb[i]), bn[i], bk % 4 == i, downBtn == bb[i], kInk, {}, bk >= 4 && bk % 4 == i ? lbskin::tone (0xff4a4c52) : lbskin::tone (0xff2a2c30));
    drawButton (g, btnRect (bGranular), "GRANULAR", proc.selPad.load() >= 6, downBtn == bGranular, kInk);
    drawButton (g, btnRect (bKybd), "KYBD", kybd, downBtn == bKybd, kInk);
    // round SAMPLING button with red ring
    {
        const auto r = btnRect (bSampling);
        const int st = proc.smpState.load();
        g.setColour (st == Grain6Processor::smpRec ? lbskin::tone (0xffff3030) : st == Grain6Processor::smpArmed ? lbskin::tone (0xffff3030).withAlpha ((juce::Time::getMillisecondCounter() / 300) % 2 ? 1.0f : 0.3f) : lbskin::tone (0xffb02020));
        g.drawEllipse (r.expanded (4), 3.0f);
        g.setGradientFill (juce::ColourGradient (lbskin::tone (0xff4a4c50), r.getX(), r.getY(), lbskin::tone (0xff1a1b1d), r.getRight(), r.getBottom(), false));
        g.fillEllipse (r);
        g.setColour (kInk); g.setFont (font (8.5f, true));
        g.drawText ("SAMPLING", r, juce::Justification::centred);
        g.drawText ("MIC", Rectangle<float> (518, 96, 56, 10), juce::Justification::centred);
    }

    // pads
    for (int i = 0; i < 6; ++i)
    {
        const auto r = padRect (i).translated (0, downPad == i ? 1.5f : 0.0f);
        const int slot = proc.slotOf (i);
        bool has; { const juce::SpinLock::ScopedLockType sl (proc.lock); has = proc.slots[(size_t) slot].s != nullptr; }
        const bool sel = proc.selPad.load() == i;
        const float gl = glow[slot];
        Colour face = has ? juce::Colour (0xff1f3a48) : juce::Colour (0xff142530);
        face = face.interpolatedWith (kOrange, juce::jmax (sel ? 0.35f : 0.0f, gl * 0.8f));
        if (proc.mute[slot].load()) face = face.darker (0.5f);
        g.setColour (lbskin::tone (0x90000000)); g.fillRoundedRectangle (padRect (i).translated (0, 3), 5);
        g.setGradientFill (juce::ColourGradient (face.brighter (0.1f), 0, r.getY(), face.darker (0.12f), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 5);
        g.setColour (juce::Colour (0xffdff3fa)); g.setFont (font (18.0f, true));
        g.drawText (juce::String (i + 1), r, juce::Justification::centred);
        g.setFont (font (7.5f, true));
        g.drawText (juce::String::charToString ((juce::juce_wchar) ('A' + proc.bank.load())) + "-" + juce::String (i + 1), r.reduced (6, 4), juce::Justification::topLeft);
        juce::String nm; { const juce::SpinLock::ScopedLockType sl (proc.lock); if (has) nm = proc.slots[(size_t) slot].s->name; }
        g.drawText (nm.substring (0, 14), r.reduced (6, 4), juce::Justification::bottomLeft);
    }
    if (glow[kGranularPad] > 0.05f) { g.setColour (kOrange.withAlpha (glow[kGranularPad] * 0.5f)); g.fillRoundedRectangle (btnRect (bGranular).expanded (2), 5); }

    for (int i = 0; i < 16; ++i)
    {
        drawKey (g, keyRect (i), kKeyNames[i], keyState (i), downKey == i);
        g.setColour (kInk); g.setFont (font (8.0f, true));
        g.drawText (kKeyShift[i], Rectangle<float> (keyRect (i).getX() - 6, 360, 64, 10), juce::Justification::centred);
    }
    g.setColour (kInkDim); g.setFont (font (7.5f, true));
    g.drawText ("SAMPLE EDIT", Rectangle<float> (keyRect (6).getX(), 372, keyRect (8).getRight() - keyRect (6).getX(), 10), juce::Justification::centred);
    g.drawText ("PTN CLEAR", Rectangle<float> (keyRect (11).getX(), 372, keyRect (13).getRight() - keyRect (11).getX(), 10), juce::Justification::centred);
    g.setColour (kOrange); g.setFont (font (8.0f, true));
    g.drawText ("PAGE " + juce::String (stepPage + 1) + "/4", Rectangle<float> (40, 282, 80, 10), juce::Justification::centredLeft);
    if (shift) g.drawText ("SHIFT", Rectangle<float> (140, 282, 60, 10), juce::Justification::centredLeft);
}

//==============================================================================
void Grain6Editor::pressButton (int b)
{
    const bool sh = shift;
    shift = false;
    switch (b)
    {
        case bShift: shift = ! sh; return;
        case bPattern:
            if (sh) { stepLoopMode = ! stepLoopMode; if (! stepLoopMode) proc.loopStart = -1; }
            else if (stepLoopMode) { stepLoopMode = false; proc.loopStart = -1; }
            else patternMode = ! patternMode;
            return;
        case bPlay:
            if (sh) { const int to = (proc.curPat.load() + 1) % kPatterns; proc.copyPattern (proc.curPat.load(), to); flash ("CoPy"); return; }
            { const bool now = ! proc.internalPlay.load(); if (now) proc.resetInternal = true; proc.internalPlay = now; }
            return;
        case bRec:
            if (sh) { proc.quantize = ! proc.quantize.load(); flash (proc.quantize.load() ? "Q.on" : "Q.oF"); return; }
            proc.recording = ! proc.recording.load();
            return;
        case bSampling:
        {
            const int st = proc.smpState.load();
            if (st == Grain6Processor::smpIdle) { proc.smpTarget = curSlot() >= kSlots ? 0 : curSlot(); proc.smpSource = sh ? 1 : proc.smpSource.load(); proc.smpState = Grain6Processor::smpArmed; flash (sh ? "rESN" : "SNPL"); }
            else if (st == Grain6Processor::smpRec) proc.smpState = Grain6Processor::smpDone;
            else proc.smpState = Grain6Processor::smpIdle;
            return;
        }
        case bDelete: deleteMode = ! deleteMode; return;
        case bGranular: proc.selPad = 6; proc.uiNote (kGranularPad, 0, 0.9f, true); downPad = 6; return;
        case bKybd: if (sh) { hold = ! hold; flash (hold ? "HoLd" : "    "); } else kybd = ! kybd; return;
        case bBankA: case bBankB: case bBankC: case bBankD:
        {
            const int i = b == bBankA ? 0 : b == bBankB ? 1 : b == bBankC ? 2 : 3;
            proc.bank = i + (sh ? 4 : 0);
            return;
        }
        default: break;
    }
    if (b >= bLooper && b <= bMfx)
    {
        const int ft = kFxForBtn[b - bLooper];
        if (ft >= 0)
        {
            if (proc.mfxType.load() == ft) proc.mfxOn = ! proc.mfxOn.load();
            else { proc.mfxType = ft; proc.mfxOn = true; }
        }
        else
        {
            if (sh || proc.mfxType.load() <= fxScatter) { if (proc.mfxType.load() <= fxScatter) proc.mfxType = fxIsolator; vmode = vMfxSelect; proc.mfxOn = true; }
            else proc.mfxOn = ! proc.mfxOn.load();
        }
        flash (mfxShort (proc.mfxType.load()));
        return;
    }
    if (proc.selPad.load() < 6)
    {
        const juce::SpinLock::ScopedLockType sl (proc.lock);
        auto& S = proc.slots[(size_t) curSlot()];
        if (b == bLofi) S.p[ppLofiOn] = S.p[ppLofiOn] > 0.5f ? 0.0f : 1.0f;
        if (b == bGate) { if (sh) S.p[ppPoly] = S.p[ppPoly] > 0.5f ? 0.0f : 1.0f; else S.p[ppGate] = S.p[ppGate] > 0.5f ? 0.0f : 1.0f; }
        if (b == bLoop) { if (sh) S.p[ppReverse] = S.p[ppReverse] > 0.5f ? 0.0f : 1.0f; else S.p[ppLoop] = S.p[ppLoop] > 0.5f ? 0.0f : 1.0f; }
    }
}

void Grain6Editor::shiftKey (int i)
{
    switch (i)
    {
        case 0: vmode = vNone; page = pgTop; patternMode = false; flash ("EXIt"); break;
        case 1: vmode = vNone; flash ("donE"); break;
        case 2: vmode = vShuffle; break;
        case 3: vmode = vLast; break;
        case 4: stepPage = juce::jmax (0, stepPage - 1); patBank = juce::jmax (0, patBank - 1); break;
        case 5: stepPage = juce::jmin (3, stepPage + 1); patBank = juce::jmin (3, patBank + 1); break;
        case 6: page = page == pgPEnv ? pgTop : pgPEnv; break;
        case 7: page = page == pgVoice ? pgTop : pgVoice; break;
        case 8: page = page == pgFilter ? pgTop : pgFilter; break;
        case 9: page = page == pgMixer ? pgTop : pgMixer; break;
        case 10: page = page == pgDlyRev ? pgTop : pgDlyRev; break;
        case 11: proc.clearPattern (0, 0); flash ("CLr"); break;
        case 12: proc.clearPattern (1, curSlot()); flash ("CL.Pd"); break;
        case 13: proc.clearPattern (2, 0); flash ("CL.nt"); break;
        case 14: settingsMenu(); break;
        case 15: flash ("SAvE"); break;
        default: break;
    }
}

void Grain6Editor::pressKey (int i, bool right)
{
    if (right) { if (! kybd && ! patternMode) stepMenu (stepPage * 16 + i); return; }
    if (shift) { shift = false; shiftKey (i); return; }
    if (patternMode)
    {
        const int pi = patBank * 16 + i;
        if (proc.playingNow.load()) proc.nextPat = pi; else proc.curPat = pi;
        return;
    }
    if (stepLoopMode)
    {
        const int s = stepPage * 16 + i, ls = proc.loopStart.load();
        if (ls >= 0 && juce::ModifierKeys::currentModifiers.isShiftDown() && s > ls) proc.loopLen = s - ls + 1;
        else { proc.loopStart = s; proc.loopLen = 1; }
        return;
    }
    if (kybd)
    {
        if (i == 13) { octave = juce::jmax (-3, octave - 1); return; }
        if (i == 14) { octave = juce::jmin (3, octave + 1); return; }
        if (i == 15) return;
        const int semis = i + octave * 12;
        if (hold && heldKybd >= 0) { proc.uiNote (curSlot(), heldKybd + octave * 12, 0, false); if (heldKybd == i) { heldKybd = -1; return; } }
        proc.uiNote (curSlot(), semis, 0.9f, true);
        if (hold) heldKybd = i;
        return;
    }
    if (i == 15) return; // TIE (step input): use right-click gate time
    proc.toggleStep (curSlot(), stepPage * 16 + i);
}

void Grain6Editor::padMenu (int pad)
{
    const int slot = proc.slotOf (pad);
    juce::PopupMenu m, chop, bus, copyTo;
    m.addSectionHeader ("PAD " + juce::String::charToString ((juce::juce_wchar) ('A' + proc.bank.load())) + "-" + juce::String (pad + 1));
    m.addItem (1, "Load sample file...");
    m.addItem (2, "Random sample from library");
    m.addSeparator();
    m.addItem (3, "Snap to zero (START/END)");
    m.addItem (4, "Truncate to START/END");
    m.addItem (5, "Normalize");
    m.addItem (6, "Downsample (half rate)");
    m.addItem (7, "Reverse sample");
    for (int n : { 0, 2, 4, 8, 16, 32, 64 }) chop.addItem (100 + n, n == 0 ? juce::String ("Off") : juce::String (n) + " slices");
    m.addSubMenu ("Chop (keys play slices)", chop);
    m.addSeparator();
    bus.addItem (200, "BUS A (dry)"); bus.addItem (201, "BUS B (dry)"); bus.addItem (202, "BUS EFFECT (MFX)");
    m.addSubMenu ("Output bus", bus);
    m.addItem (8, "Use as GRANULAR source");
    for (int t = 0; t < kPadsPerBank; ++t) if (t != pad) copyTo.addItem (300 + t, "Pad " + juce::String (t + 1));
    m.addSubMenu ("Swap with", copyTo);
    m.addItem (9, "Delete sample");
    juce::Component::SafePointer<Grain6Editor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, slot] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& pr = safe->proc;
        switch (r)
        {
            case 1:
                safe->chooser = std::make_unique<juce::FileChooser> ("Load sample", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3");
                safe->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                    [safe, slot] (const juce::FileChooser& fc) { if (safe != nullptr && fc.getResult().existsAsFile()) safe->proc.loadFile (slot, fc.getResult()); });
                return;
            case 2: safe->flash (pr.randomFromLibrary (slot) ? "rnd" : "Err"); return;
            case 3: pr.snapToZero (slot); safe->flash ("SnAP"); return;
            case 4: pr.truncate (slot); safe->flash ("trnc"); return;
            case 5: pr.normalize (slot); safe->flash ("norN"); return;
            case 6: pr.downsample (slot); safe->flash ("dSnP"); return;
            case 7: pr.reverseSample (slot); safe->flash ("rEv"); return;
            case 8: { const juce::SpinLock::ScopedLockType sl (pr.lock); pr.gran[grSource] = (float) slot; } safe->flash ("Grn"); return;
            case 9: pr.deleteSample (slot); safe->flash ("dEL"); return;
            default: break;
        }
        if (r >= 100 && r < 200) { pr.chop (slot, r - 100); safe->flash ("CH" + juce::String (r - 100)); }
        else if (r >= 200 && r < 203) { const juce::SpinLock::ScopedLockType sl (pr.lock); pr.slots[(size_t) slot].p[ppBus] = (float) (r - 200 == 2 ? 2 : r - 200); }
        else if (r >= 300) pr.swapSlots (slot, (slot / kPadsPerBank) * kPadsPerBank + (r - 300));
    });
}

void Grain6Editor::stepMenu (int step)
{
    const int slot = curSlot();
    StepNote cur; bool has = false;
    {
        const juce::SpinLock::ScopedLockType sl (proc.lock);
        const auto& st = proc.patterns[(size_t) proc.curPat.load()].s[step];
        for (int i = 0; i < st.count; ++i) if (st.n[i].pad == slot) { cur = st.n[i]; has = true; break; }
    }
    juce::PopupMenu m, prob, gate, micro, sub, vel, note;
    m.addSectionHeader ("STEP " + juce::String (step + 1));
    for (int p : { 100, 90, 75, 50, 25, 10 }) prob.addItem (1000 + p, "P." + juce::String (p), true, has && cur.prob == p);
    for (int g : { 10, 25, 50, 80, 100, 150 }) gate.addItem (2000 + g, "G." + juce::String (g), true, has && cur.gate == g);
    for (int t : { -50, -25, -10, 0, 10, 25, 50, 75 }) micro.addItem (3050 + t, "t." + juce::String (t) + "%", true, has && cur.micro == t);
    for (int s = 1; s <= 4; ++s) sub.addItem (4000 + s, s == 1 ? juce::String ("OFF") : "1/" + juce::String (s), true, has && cur.sub == s);
    for (int v : { 127, 100, 80, 60, 40, 20 }) vel.addItem (5000 + v, "v." + juce::String (v), true, has && cur.vel == v);
    for (int s = -12; s <= 12; ++s) note.addItem (6100 + s, (s > 0 ? "+" : "") + juce::String (s), true, has && cur.semis == s);
    m.addSubMenu ("Probability", prob); m.addSubMenu ("Gate time", gate); m.addSubMenu ("Micro-timing", micro);
    m.addSubMenu ("Sub step", sub); m.addSubMenu ("Velocity", vel); m.addSubMenu ("Note (semitones)", note);
    m.addItem (1, has ? "Clear note" : "Add note");
    juce::Component::SafePointer<Grain6Editor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, slot, step] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 1) { safe->proc.toggleStep (slot, step); return; }
        const juce::SpinLock::ScopedLockType sl (safe->proc.lock);
        auto& st = safe->proc.patterns[(size_t) safe->proc.curPat.load()].s[step];
        StepNote* n = nullptr;
        for (int i = 0; i < st.count; ++i) if (st.n[i].pad == slot) n = &st.n[i];
        if (n == nullptr && st.count < kMaxNotes) { st.n[st.count] = { (juce::uint8) slot, 0, 100, 100, 80, 0, 1 }; n = &st.n[st.count++]; }
        if (n == nullptr) return;
        if (r >= 1000 && r < 2000) n->prob = (juce::uint8) (r - 1000);
        else if (r >= 2000 && r < 3000) n->gate = (juce::uint8) (r - 2000);
        else if (r >= 3000 && r < 4000) n->micro = (juce::int8) (r - 3050);
        else if (r >= 4000 && r < 5000) n->sub = (juce::uint8) (r - 4000);
        else if (r >= 5000 && r < 6000) n->vel = (juce::uint8) (r - 5000);
        else if (r >= 6000) n->semis = (juce::int8) (r - 6100);
    });
}

void Grain6Editor::settingsMenu()
{
    juce::PopupMenu m, src, rate, len, trig, slices;
    m.addSectionHeader ("SAMPLING");
    src.addItem (1, "Plugin input (sidechain / Live audio)", true, proc.smpSource.load() == 0);
    src.addItem (2, "Resample (GRAIN-6 output)", true, proc.smpSource.load() == 1);
    const char* rates[4] = { "44.1 kHz", "22.05 kHz", "14.7 kHz", "11.025 kHz" };
    for (int i = 0; i < 4; ++i) rate.addItem (10 + i, rates[i], true, proc.smpRate.load() == i);
    for (int b : { 0, 1, 2, 4, 8 }) len.addItem (20 + b, b == 0 ? juce::String ("FREE (press SAMPLING to stop)") : juce::String (b) + " bar" + (b > 1 ? "s" : ""), true, proc.smpLenBars.load() == b);
    trig.addItem (40, "Immediately", true, proc.smpTrigger.load() == 0);
    trig.addItem (41, "When playback starts (sync)", true, proc.smpTrigger.load() == 1);
    trig.addItem (42, "When input passes threshold (hands-free)", true, proc.smpTrigger.load() == 2);
    for (int s : { 0, 2, 4, 8, 16, 32, 64 }) slices.addItem (100 + s, s == 0 ? juce::String ("Off") : "S." + juce::String (s), true, proc.smpSlices.load() == s);
    m.addSubMenu ("Source", src); m.addSubMenu ("Sample rate", rate); m.addSubMenu ("Length", len); m.addSubMenu ("Trigger", trig);
    m.addSubMenu ("Step sampling (slices)", slices);
    m.addItem (50, "Mono", true, ! proc.smpStereo.load());
    m.addSeparator();
    m.addItem (60, "Quantize recording", true, proc.quantize.load());
    m.addItem (61, "Double pattern length (copy)");
    juce::PopupMenu mp; for (int v : { 0, 25, 50, 75, 100 }) mp.addItem (70 + v, juce::String (v) + "%", true, juce::roundToInt (proc.param ("masterProb") * 100) == v);
    m.addSubMenu ("Master probability", mp);
    juce::Component::SafePointer<Grain6Editor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->proc;
        if (r == 1 || r == 2) p.smpSource = r - 1;
        else if (r >= 10 && r < 14) p.smpRate = r - 10;
        else if (r >= 20 && r < 30) p.smpLenBars = r - 20;
        else if (r >= 40 && r < 43) p.smpTrigger = r - 40;
        else if (r == 50) p.smpStereo = ! p.smpStereo.load();
        else if (r == 60) p.quantize = ! p.quantize.load();
        else if (r == 61) p.doubleLength();
        else if (r >= 70 && r < 100) p.setParam ("masterProb", (r - 70) / 100.0f);
        else if (r >= 100) p.smpSlices = r - 100;
    });
}

void Grain6Editor::turnValue (float d)
{
    switch (vmode)
    {
        case vShuffle: proc.setParam ("shuffle", juce::jlimit (0.0f, 1.0f, proc.param ("shuffle") + d)); return;
        case vLast:
            accum += d * 60; if (std::abs (accum) >= 1) { const juce::SpinLock::ScopedLockType sl (proc.lock); auto& P = proc.patterns[(size_t) proc.curPat.load()]; P.length = juce::jlimit (1, kSteps, P.length + (int) accum); accum = 0; }
            return;
        case vMfxSelect:
            accum += d * 30; if (std::abs (accum) >= 1) { proc.mfxType = juce::jlimit ((int) fxIsolator, kNumMfx - 1, proc.mfxType.load() + (int) accum); accum = 0; }
            return;
        default: setKnob (7, getKnob (7) + d * 0.5f); return;
    }
}

//==============================================================================
void Grain6Editor::mouseDown (const juce::MouseEvent& e)
{
    const auto p = toLogical (e.position);
    for (int i = 0; i < 16; ++i) if (keyRect (i).contains (p)) { downKey = i; pressKey (i, e.mods.isPopupMenu()); return; }
    for (int i = 0; i < 6; ++i)
        if (padRect (i).contains (p))
        {
            if (e.mods.isPopupMenu()) { proc.selPad = i; padMenu (i); return; }
            const int slot = proc.slotOf (i);
            if (shift) { proc.mute[slot] = ! proc.mute[slot].load(); shift = false; return; }
            if (deleteMode) { proc.deleteSample (slot); deleteMode = false; flash ("dEL"); return; }
            proc.selPad = i; downPad = i;
            const float vel = juce::jlimit (0.3f, 1.0f, 1.1f - (p.y - padRect (i).getY()) / padRect (i).getHeight() * 0.7f);
            proc.uiNote (slot, 0, vel, true);
            return;
        }
    for (int b = 0; b < kNumBtns; ++b) if (btnRect (b).contains (p)) { downBtn = b; pressButton (b); return; }
    for (int k = 0; k < 8; ++k)
        if (p.getDistanceFrom (knobPos (k)) < (k == 7 ? 30.0f : 23.0f)) { dragKnob = k; dragY = p.y; dragStart = getKnob (k); return; }
}

void Grain6Editor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragKnob < 0) return;
    const auto p = toLogical (e.position);
    const float dy = (dragY - p.y) * (e.mods.isShiftDown() ? 0.0015f : 0.006f);
    if (dragKnob == 7) { turnValue (dy); dragY = p.y; return; }
    setKnob (dragKnob, dragStart + dy);
    flash (juce::String (juce::roundToInt (getKnob (dragKnob) * 100)));
}

void Grain6Editor::mouseUp (const juce::MouseEvent&)
{
    if (downPad >= 0) proc.uiNote (downPad >= 6 ? kGranularPad : proc.slotOf (downPad), 0, 0, false);
    if (downKey >= 0 && kybd && ! hold && downKey < 13) proc.uiNote (curSlot(), downKey + octave * 12, 0, false);
    downPad = -1; downKey = -1; downBtn = -1; dragKnob = -1;
}

void Grain6Editor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto p = toLogical (e.position);
    const float d = (w.deltaY > 0 ? 1.0f : -1.0f) * 0.02f;
    for (int k = 0; k < 8; ++k)
        if (p.getDistanceFrom (knobPos (k)) < 28.0f) { if (k == 7) turnValue (d * 0.5f); else setKnob (k, getKnob (k) + d); return; }
}

void Grain6Editor::filesDropped (const juce::StringArray& files, int x, int y)
{
    const auto p = toLogical ({ (float) x, (float) y });
    int pad = proc.selPad.load() < 6 ? proc.selPad.load() : 0;
    for (int i = 0; i < 6; ++i) if (padRect (i).contains (p)) pad = i;
    for (int f = 0; f < files.size() && pad + f < 6; ++f) proc.loadFile (proc.slotOf (pad + f), juce::File (files[f]));
    flash ("LoAd");
}
