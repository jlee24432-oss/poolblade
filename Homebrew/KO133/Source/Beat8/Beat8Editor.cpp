#include "LoopbladeSkin.h"
#include "Beat8Editor.h"
#include "../Aira/AiraStyle.h"

using namespace b8;
using juce::Colour;
using juce::Rectangle;

namespace
{
const char* kKeyNames[16] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B", "C", "OCT-", "OCT+", "SLIDE" };
const char* kKeyShift[16] = { "EXIT", "ENTER", "SHUFFLE", "LAST", "1-16", "17-32", "TRG", "PTN", "RHYTHM", "BASS", "ALL", "INST", "DELAY", "REVERB", "MENU", "WRITE" };
const char* kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
juce::String noteName (int n) { return juce::String (kNoteNames[((n % 12) + 12) % 12]) + juce::String (n / 12 - 1); }
}

Beat8Editor::Beat8Editor (Beat8Processor& p) : AudioProcessorEditor (&p), proc (p)
{
    const Colour red (lbskin::tone (0xffe0303a)), org (lbskin::tone (0xffff7a1a)), yel (lbskin::tone (0xffe6c21e)), wht (lbskin::tone (0xffe8e8e8));
    knobs = {
        { "bdLevel", { 310, 70 }, 17, "LEVEL", red }, { "bdTune", { 310, 135 }, 17, "TUNE", {} },
        { "sdLevel", { 420, 70 }, 17, "LEVEL", org }, { "sdTune", { 420, 135 }, 17, "TUNE", {} },
        { "tomLevel", { 530, 70 }, 17, "LEVEL", yel }, { "tomTune", { 530, 135 }, 17, "TUNE", {} },
        { "hhLevel", { 640, 70 }, 17, "LEVEL", wht }, { "hhDecay", { 640, 135 }, 17, "DECAY", {} },
        { "bassLevel", { 745, 70 }, 17, "LEVEL", wht }, { "bassPitch", { 745, 135 }, 17, "PITCH", {} }, { "bassDecay", { 745, 196 }, 15, "DECAY", {} },
        { "cutoff", { 850, 70 }, 17, "CUTOFF", {} }, { "reso", { 850, 135 }, 17, "RESO", {} }, { "envMod", { 850, 196 }, 15, "ENV MOD", {} },
        { "volume", { 950, 46 }, 13, "VOLUME", {} }, { "delay", { 950, 112 }, 16, "DELAY", {} }, { "reverb", { 950, 176 }, 16, "REVERB", {} },
        { "bpm", { 215, 88 }, 26, "TEMPO/VALUE", {} } };
    setResizable (true, true);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (W / H);
    setResizeLimits (600, (int) (600 * H / W), 1600, (int) (1600 * H / W));
    setSize (1000, 440);
    startTimerHz (30);
}

Rectangle<float> Beat8Editor::btnRect (int b) const
{
    switch (b)
    {
        case bShift: return { 40, 140, 74, 28 };
        case bPattern: return { 126, 140, 74, 28 };
        case bPlay: return { 40, 194, 74, 28 };
        case bRec: return { 126, 194, 74, 28 };
        case bBdDecay: return { 285, 176, 50, 24 };
        case bSdDecay: return { 395, 176, 50, 24 };
        case bBD: return { 280, 248, 60, 32 };
        case bSD: return { 390, 248, 60, 32 };
        case bClap: return { 500, 204, 60, 30 };
        case bTom: return { 500, 248, 60, 32 };
        case bCH: return { 610, 204, 60, 30 };
        case bOH: return { 610, 248, 60, 32 };
        case bBass: return { 715, 248, 60, 32 };
        case bKybd: return { 820, 248, 60, 32 };
        case bAccent: return { 920, 248, 60, 32 };
        default: return {};
    }
}

const Beat8Editor::Knob* Beat8Editor::knobAt (juce::Point<float> p, int& idx) const
{
    for (int i = 0; i < (int) knobs.size(); ++i)
        if (p.getDistanceFrom (knobs[(size_t) i].c) < knobs[(size_t) i].r + 6) { idx = i; return &knobs[(size_t) i]; }
    idx = -1;
    return nullptr;
}

const char* Beat8Editor::knobParam (int idx) const
{
    const juce::String id (knobs[(size_t) idx].id);
    if (id == "bdTune" && bdDecayMode) return "bdDecay";
    if (id == "sdTune" && sdDecayMode) return "sdDecay";
    if (id == "tomTune" && lastTomClap == tCLAP) return "clapTune";
    return knobs[(size_t) idx].id;
}

//==============================================================================
juce::String Beat8Editor::displayText()
{
    if (juce::Time::getMillisecondCounter() < flashUntil) return flashText;
    switch (vmode)
    {
        case vShuffle: return "SH" + juce::String (juce::roundToInt (proc.param ("shuffle") * 99)).paddedLeft ('0', 2);
        case vLast: { const juce::SpinLock::ScopedLockType sl (proc.lock); return "L." + juce::String (proc.patterns[(size_t) proc.curPat.load()].last).paddedLeft (' ', 2); }
        case vDelay: return "dt" + juce::String (juce::roundToInt (proc.param ("delayTime") * 99)).paddedLeft ('0', 2);
        case vReverb: return "rt" + juce::String (juce::roundToInt (proc.param ("reverbTime") * 99)).paddedLeft ('0', 2);
        case vRAcc: return "rA" + juce::String (juce::roundToInt (proc.param ("rAccent") * 99)).paddedLeft ('0', 2);
        case vBAcc: return "bA" + juce::String (juce::roundToInt (proc.param ("bAccent") * 99)).paddedLeft ('0', 2);
        case vMasterProb: return "P" + juce::String (juce::roundToInt (proc.param ("masterProb") * 100)).paddedLeft (' ', 3);
        default: break;
    }
    if (stepLoopMode) return "LooP";
    if (patternMode) return "P" + juce::String (bank + 1) + "." + juce::String (proc.curPat.load() % 16 + 1).paddedLeft ('0', 2);
    if (selTrack == tBASS && bassEdit == 1) return "b.ACC";
    if (selTrack == tBASS && bassEdit == 2) return "b.SLd";
    return juce::String (proc.displayBpm.load(), 1);
}

int Beat8Editor::keyState (int i)
{
    const juce::SpinLock::ScopedLockType sl (proc.lock);
    const auto& P = proc.patterns[(size_t) proc.curPat.load()];
    if (patternMode)
    {
        const int pi = bank * 16 + i;
        if (pi == proc.curPat.load()) return 1;
        if (pi == proc.nextPat.load()) return (juce::Time::getMillisecondCounter() / 200) % 2 ? 1 : 0;
        return proc.patterns[(size_t) pi].isEmpty() ? 0 : 3;
    }
    if (kybd)
        return downKey == i ? 1 : 0;
    const int s = page * 16 + i;
    const int cur = proc.curStep.load();
    if (s == cur && proc.playingNow.load()) return 2;
    if (s >= P.last) return 0;
    if (selTrack == tBASS)
    {
        const auto& st = P.s[tBASS][s];
        if (bassEdit == 1) return st.on && st.acc ? 1 : (st.on ? 3 : 0);
        if (bassEdit == 2) return st.on && st.slide ? 1 : (st.on ? 3 : 0);
        return st.on ? 1 : 0;
    }
    return P.s[selTrack][s].on ? 1 : 0;
}

//==============================================================================
void Beat8Editor::paint (juce::Graphics& g)
{
    using namespace aira;
    g.addTransform (juce::AffineTransform::scale (getWidth() / W));
    drawBody (g, W, H, lbskin::tone (0xffe0761e), "BEAT-8", "RHYTHM + BASS MACHINE");

    // section dividers
    g.setColour (lbskin::tone (0xff6a6c70));
    for (float x : { 255.0f, 365.0f, 475.0f, 585.0f, 695.0f, 905.0f })
        g.drawLine (x, 60, x - 14, 285, 1.0f);
    g.drawLine (715, 230, 885, 230, 1.0f);

    draw7Seg (g, { 40, 62, 132, 48 }, displayText(), 4);
    g.setColour (kInk); g.setFont (font (8.0f, true));
    g.drawText ("STEP LOOP", Rectangle<float> (126, 172, 74, 12), juce::Justification::centred);

    for (int i = 0; i < (int) knobs.size(); ++i)
    {
        const auto& k = knobs[(size_t) i];
        const char* pid = knobParam (i);
        float norm = 0.5f;
        if (auto* prm = proc.apvts.getParameter (pid)) norm = prm->getValue();
        juce::String label = k.label;
        if ((juce::String (k.id) == "bdTune" && bdDecayMode) || (juce::String (k.id) == "sdTune" && sdDecayMode)) label = "DECAY";
        drawKnob (g, k.c, k.r, norm, k.ring, label);
    }

    const bool playing = proc.playingNow.load();
    auto trackLit = [this] (int t) { return selTrack == t; };
    auto muted = [this] (int t) { return proc.mute[t].load() && (juce::Time::getMillisecondCounter() / 250) % 2; };
    drawButton (g, btnRect (bShift), "SHIFT", shift, downBtn == bShift);
    drawButton (g, btnRect (bPattern), "PATTERN", patternMode || stepLoopMode, downBtn == bPattern);
    drawButton (g, btnRect (bPlay), juce::CharPointer_UTF8 ("\xe2\x96\xb6"), playing, downBtn == bPlay, lbskin::tone (0xff3ee07a));
    drawButton (g, btnRect (bRec), juce::CharPointer_UTF8 ("\xe2\x97\x8f"), proc.recording.load(), downBtn == bRec, lbskin::tone (0xffff3030));
    drawButton (g, btnRect (bBdDecay), "DECAY", bdDecayMode, downBtn == bBdDecay);
    drawButton (g, btnRect (bSdDecay), "DECAY", sdDecayMode, downBtn == bSdDecay);
    drawButton (g, btnRect (bBD), "BASS\nDRUM", trackLit (tBD) && ! muted (tBD), downBtn == bBD, kInk);
    drawButton (g, btnRect (bSD), "SNARE\nDRUM", trackLit (tSD) && ! muted (tSD), downBtn == bSD);
    drawButton (g, btnRect (bClap), "HAND\nCLAP", trackLit (tCLAP) && ! muted (tCLAP), downBtn == bClap);
    drawButton (g, btnRect (bTom), "TOM", trackLit (tTOM) && ! muted (tTOM), downBtn == bTom, kInk);
    drawButton (g, btnRect (bCH), "CLOSED\nHIHAT", trackLit (tCH) && ! muted (tCH), downBtn == bCH);
    drawButton (g, btnRect (bOH), "OPEN\nHIHAT", trackLit (tOH) && ! muted (tOH), downBtn == bOH, kInk);
    drawButton (g, btnRect (bBass), "BASS", trackLit (tBASS) && ! muted (tBASS), downBtn == bBass);
    drawButton (g, btnRect (bKybd), "KYBD", kybd, downBtn == bKybd);
    drawButton (g, btnRect (bAccent), "ACCENT", selTrack == tACC || bassEdit > 0, downBtn == bAccent, kInk);

    // trigger flashes on instrument buttons
    static unsigned last[kTracks] {}; static float glow[kTracks] {};
    const int trkBtn[kTracks] = { bBD, bSD, bTom, bClap, bCH, bOH, bBass, -1 };
    for (int t = 0; t < tACC; ++t)
    {
        const unsigned c = proc.trig[t].load();
        if (c != last[t]) { last[t] = c; glow[t] = 1.0f; } else glow[t] *= 0.8f;
        if (glow[t] > 0.05f)
        {
            g.setColour (kOrange.withAlpha (glow[t] * 0.5f));
            g.fillRoundedRectangle (btnRect (trkBtn[t]).expanded (2), 5.0f);
        }
    }

    // key row
    for (int i = 0; i < 16; ++i)
    {
        drawKey (g, keyRect (i), kKeyNames[i], keyState (i), downKey == i);
        g.setColour (kInk);
        g.setFont (font (8.0f, true));
        g.drawText (kKeyShift[i], Rectangle<float> (keyRect (i).getX() - 6, 360, 64, 10), juce::Justification::centred);
    }
    g.setColour (kInkDim);
    g.setFont (font (7.5f, true));
    auto group = [&] (int a, int b, const char* t)
    {
        const float x0 = keyRect (a).getX(), x1 = keyRect (b).getRight();
        g.drawText (t, Rectangle<float> (x0, 372, x1 - x0, 10), juce::Justification::centred);
        g.drawLine (x0 + 4, 377, x0 + (x1 - x0) * 0.5f - 24, 377, 0.7f);
        g.drawLine (x0 + (x1 - x0) * 0.5f + 24, 377, x1 - 4, 377, 0.7f);
    };
    group (4, 5, "STEP"); group (6, 7, "FILL"); group (8, 9, "RANDOM"); group (10, 11, "PTN CLEAR");
    if (page == 1) { g.setColour (kOrange); g.drawText ("17-32", Rectangle<float> (40, 228, 74, 12), juce::Justification::centredLeft); }
    if (shift) { g.setColour (kOrange); g.setFont (font (8.5f, true)); g.drawText ("SHIFT", Rectangle<float> (176, 64, 40, 10), juce::Justification::centredLeft); }
    drawButton (g, midiRect(), "DRAG MIDI", midiDragging, midiDown, kInk);
}

//==============================================================================
void Beat8Editor::pressButton (int b)
{
    switch (b)
    {
        case bShift: shift = ! shift; return;
        case bPattern:
            if (shift) { stepLoopMode = ! stepLoopMode; if (! stepLoopMode) proc.loopStart = -1; shift = false; }
            else if (stepLoopMode) { stepLoopMode = false; proc.loopStart = -1; }
            else patternMode = ! patternMode;
            return;
        case bPlay:
        {
            const bool now = ! proc.internalPlay.load();
            if (now) proc.resetInternal = true;
            proc.internalPlay = now;
            return;
        }
        case bRec: proc.recording = ! proc.recording.load(); return;
        case bBdDecay: bdDecayMode = ! bdDecayMode; return;
        case bSdDecay: sdDecayMode = ! sdDecayMode; return;
        case bKybd: kybd = ! kybd; if (kybd) selTrack = tBASS; return;
        case bAccent:
            if (selTrack == tBASS || (selTrack == tACC && false)) { bassEdit = (bassEdit + 1) % 3; return; }
            if (shift) { vmode = selTrack == tBASS ? vBAcc : vRAcc; shift = false; return; }
            selTrack = selTrack == tACC ? tBD : tACC;
            return;
        default: break;
    }
    const int map[kNumBtns] = { -1, -1, -1, -1, -1, -1, tBD, tSD, tCLAP, tTOM, tCH, tOH, tBASS, -1, -1 };
    const int t = map[b];
    if (t < 0) return;
    if (shift) { proc.mute[t] = ! proc.mute[t].load(); flash (proc.mute[t].load() ? "NUtE" : "on"); shift = false; return; }
    selTrack = t;
    bassEdit = 0;
    if (t == tTOM || t == tCLAP) lastTomClap = t;
    if (t == tCH || t == tOH) lastHat = t;
    if (t != tBASS) proc.uiHit (t, 0.9f);
}

void Beat8Editor::shiftFunction (int i)
{
    shift = false;
    switch (i)
    {
        case 0: vmode = vNone; patternMode = false; flash ("EXIt"); break;
        case 1: vmode = vNone; flash ("donE"); break;
        case 2: vmode = vShuffle; break;
        case 3: vmode = vLast; break;
        case 4: page = 0; break;
        case 5:
        {
            const juce::SpinLock::ScopedLockType sl (proc.lock);
            auto& P = proc.patterns[(size_t) proc.curPat.load()];
            if (P.last <= 16) { P.last = 32; for (int t = 0; t < kTracks; ++t) for (int s = 0; s < 16; ++s) P.s[t][s + 16] = P.s[t][s]; }
            page = 1;
            break;
        }
        case 6: proc.fillNow = true; flash ("FILL"); break;
        case 7: proc.autoFill = ! proc.autoFill.load(); flash (proc.autoFill.load() ? "F.on" : "F.oF"); break;
        case 8: proc.randomRhythm(); flash ("rnd.r"); break;
        case 9: proc.randomBass(); flash ("rnd.b"); break;
        case 10: proc.clearPattern (-1); flash ("CLr"); break;
        case 11: proc.clearPattern (selTrack); flash ("CL.In"); break;
        case 12: vmode = vDelay; break;
        case 13: vmode = vReverb; break;
        case 14: openMenu(); break;
        case 15: flash ("SAvE"); break;
        default: break;
    }
}

void Beat8Editor::pressKey (int i, bool right)
{
    if (right) { if (! kybd && ! patternMode) stepMenu (page * 16 + i); return; }
    if (shift) { shiftFunction (i); return; }
    if (patternMode)
    {
        if (i < 4 && juce::ModifierKeys::currentModifiers.isAltDown()) { bank = i; return; }
        const int pi = bank * 16 + i;
        if (proc.playingNow.load()) proc.nextPat = pi; else proc.curPat = pi;
        return;
    }
    if (stepLoopMode)
    {
        const int s = page * 16 + i, ls = proc.loopStart.load();
        if (ls >= 0 && juce::ModifierKeys::currentModifiers.isShiftDown() && s > ls) proc.loopLen = s - ls + 1;
        else { proc.loopStart = s; proc.loopLen = 1; }
        return;
    }
    if (kybd)
    {
        if (i <= 12) { proc.uiBassNote (36 + i, true); downKey = i; }
        else if (i == 13) proc.bassOctave = juce::jmax (-2, proc.bassOctave.load() - 1), flash ("oCt" + juce::String (proc.bassOctave.load()));
        else if (i == 14) proc.bassOctave = juce::jmin (2, proc.bassOctave.load() + 1), flash ("oCt" + juce::String (proc.bassOctave.load()));
        return;
    }
    const int s = page * 16 + i;
    if (selTrack == tBASS && bassEdit > 0)
    {
        const juce::SpinLock::ScopedLockType sl (proc.lock);
        auto& st = proc.patterns[(size_t) proc.curPat.load()].s[tBASS][s];
        if (bassEdit == 1) st.acc = ! st.acc; else st.slide = ! st.slide;
        if (! st.on) st.on = true;
        return;
    }
    proc.toggleStep (selTrack, s);
}

void Beat8Editor::releaseKey (int i)
{
    if (kybd && i <= 12) proc.uiBassNote (36 + i, false);
}

void Beat8Editor::stepMenu (int step)
{
    const int t = selTrack;
    Step cur;
    { const juce::SpinLock::ScopedLockType sl (proc.lock); cur = proc.patterns[(size_t) proc.curPat.load()].s[t][step]; }
    juce::PopupMenu m;
    m.addSectionHeader ("STEP " + juce::String (step + 1));
    if (t == tBASS)
    {
        juce::PopupMenu notes;
        for (int nn = 24; nn <= 60; ++nn) notes.addItem (1000 + nn, noteName (nn), true, cur.on && cur.note == nn);
        m.addSubMenu ("Note", notes);
        m.addItem (1, "Accent", true, cur.acc);
        m.addItem (2, "Slide", true, cur.slide);
    }
    else
    {
        juce::PopupMenu prob, sub, vel;
        for (int p : { 100, 90, 75, 50, 25, 10 }) prob.addItem (2000 + p, "P." + juce::String (p), true, cur.prob == p);
        const char* subs[] = { "OFF", "1_2", "1_3", "1_4", "FLAN (flam)" };
        for (int s = 1; s <= 5; ++s) sub.addItem (3000 + s, subs[s - 1], true, cur.sub == s);
        for (int v = 10; v >= 1; --v) vel.addItem (4000 + v, "v." + juce::String (v), true, juce::roundToInt (cur.vel / 12.7f) == v);
        m.addSubMenu ("Probability", prob);
        m.addSubMenu ("Sub step", sub);
        m.addSubMenu ("Velocity", vel);
    }
    m.addItem (3, cur.on ? "Clear step" : "Set step");
    juce::Component::SafePointer<Beat8Editor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, t, step] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& pr = safe->proc;
        const juce::SpinLock::ScopedLockType sl (pr.lock);
        auto& st = pr.patterns[(size_t) pr.curPat.load()].s[t][step];
        if (r >= 1000 && r < 2000) { st.on = true; st.note = (juce::int8) (r - 1000); }
        else if (r >= 2000 && r < 3000) { st.on = true; st.prob = (juce::uint8) (r - 2000); }
        else if (r >= 3000 && r < 4000) { st.on = true; st.sub = (juce::uint8) (r - 3000); }
        else if (r >= 4000) { st.on = true; st.vel = (juce::uint8) juce::jlimit (1, 127, (r - 4000) * 13 - 3); }
        else if (r == 1) { st.on = true; st.acc = ! st.acc; }
        else if (r == 2) { st.on = true; st.slide = ! st.slide; }
        else if (r == 3) st.on = ! st.on;
    });
}

void Beat8Editor::openMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("MENU");
    const char* names[kDrums] = { "Bass Drum", "Snare", "Tom", "Hand Clap", "Closed Hihat", "Open Hihat" };
    const char* ids[kDrums] = { "kit_bd", "kit_sd", "kit_tom", "kit_clap", "kit_ch", "kit_oh" };
    for (int d = 0; d < kDrums; ++d)
    {
        juce::PopupMenu k;
        const int cur = (int) proc.param (ids[d]);
        for (int v = 0; v < 3; ++v) k.addItem (100 + d * 10 + v, juce::String (v == 0 ? "808" : v == 1 ? "909" : "606"), true, cur == v);
        m.addSubMenu (juce::String ("Kit: ") + names[d], k);
    }
    m.addItem (200, "Bass wave: Saw", true, (int) proc.param ("bassWave") == 0);
    m.addItem (201, "Bass wave: Square", true, (int) proc.param ("bassWave") == 1);
    m.addSeparator();
    juce::PopupMenu od, sc;
    for (int v : { 0, 25, 50, 75, 100 }) od.addItem (300 + v, juce::String (v) + "%", true, juce::roundToInt (proc.param ("drive") * 100) == v);
    for (int v : { 0, 25, 50, 75, 100 }) sc.addItem (500 + v, juce::String (v) + "%", true, juce::roundToInt (proc.param ("sidechain") * 100) == v);
    m.addSubMenu ("Overdrive", od);
    m.addSubMenu ("Side chain (kick ducks bass)", sc);
    m.addItem (700, "Rhythm accent strength (knob)");
    m.addItem (701, "Bass accent strength (knob)");
    m.addItem (702, "Master probability (knob)");
    juce::Component::SafePointer<Beat8Editor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, ids] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& pr = safe->proc;
        if (r >= 100 && r < 200) pr.setParam (ids[(r - 100) / 10], (float) ((r - 100) % 10));
        else if (r == 200 || r == 201) pr.setParam ("bassWave", (float) (r - 200));
        else if (r >= 300 && r < 500) pr.setParam ("drive", (r - 300) / 100.0f);
        else if (r >= 500 && r < 700) pr.setParam ("sidechain", (r - 500) / 100.0f);
        else if (r == 700) safe->vmode = vRAcc;
        else if (r == 701) safe->vmode = vBAcc;
        else if (r == 702) safe->vmode = vMasterProb;
    });
}

void Beat8Editor::turnValue (float d)
{
    auto bump = [this, d] (const char* id) { proc.setParam (id, juce::jlimit (0.0f, 1.0f, proc.param (id) + d)); };
    switch (vmode)
    {
        case vShuffle: bump ("shuffle"); break;
        case vDelay: bump ("delayTime"); break;
        case vReverb: bump ("reverbTime"); break;
        case vRAcc: bump ("rAccent"); break;
        case vBAcc: bump ("bAccent"); break;
        case vMasterProb: bump ("masterProb"); break;
        case vLast:
        {
            valueAccum += d * 40.0f;
            if (std::abs (valueAccum) >= 1.0f)
            {
                const juce::SpinLock::ScopedLockType sl (proc.lock);
                auto& P = proc.patterns[(size_t) proc.curPat.load()];
                P.last = juce::jlimit (1, kSteps, P.last + (int) valueAccum);
                valueAccum = 0;
            }
            break;
        }
        default:
            if (patternMode) { valueAccum += d * 10; if (std::abs (valueAccum) >= 1) { bank = juce::jlimit (0, 3, bank + (int) valueAccum); valueAccum = 0; } }
            else proc.setParam ("bpm", juce::jlimit (40.0f, 300.0f, proc.param ("bpm") + d * 120.0f));
            break;
    }
}

//==============================================================================
void Beat8Editor::mouseDown (const juce::MouseEvent& e)
{
    const auto p = toLogical (e.position);
    if (midiRect().contains (p)) { midiDown = true; midiDragging = false; flash ("DRAG"); repaint(); return; }
    for (int i = 0; i < 16; ++i)
        if (keyRect (i).contains (p)) { downKey = i; pressKey (i, e.mods.isPopupMenu()); return; }
    for (int b = 0; b < kNumBtns; ++b)
        if (btnRect (b).contains (p)) { downBtn = b; pressButton (b); return; }
    int idx;
    if (knobAt (p, idx) != nullptr)
    {
        dragKnob = idx; dragY = p.y;
        if (auto* prm = proc.apvts.getParameter (knobParam (idx))) dragStart = prm->getValue();
    }
}

void Beat8Editor::mouseDrag (const juce::MouseEvent& e)
{
    if (midiDown && ! midiDragging && e.getDistanceFromDragStart() > 6)
    {
        // the pattern leaves as a MIDI file: into Loopblade, a DAW or a folder
        midiDragging = true;
        const auto f = proc.exportMidi (proc.curPat.load());
        if (f.existsAsFile())
            juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
        else
            flash ("FAIL");
        midiDown = false;
        return;
    }
    if (dragKnob < 0) return;
    const auto p = toLogical (e.position);
    const float dy = (dragY - p.y) * (e.mods.isShiftDown() ? 0.0015f : 0.006f);
    if (juce::String (knobs[(size_t) dragKnob].id) == "bpm")
    {
        turnValue (dy);
        dragY = p.y;
        return;
    }
    if (auto* prm = proc.apvts.getParameter (knobParam (dragKnob)))
    {
        prm->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, dragStart + dy));
        flash (juce::String (juce::roundToInt (prm->getValue() * 100)));
    }
}

void Beat8Editor::mouseUp (const juce::MouseEvent&)
{
    if (downKey >= 0) releaseKey (downKey);
    downKey = -1; downBtn = -1; dragKnob = -1;
    if (midiDown || midiDragging) repaint();
    midiDown = midiDragging = false;
}

void Beat8Editor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    int idx;
    if (knobAt (toLogical (e.position), idx) == nullptr) return;
    const float d = (w.deltaY > 0 ? 1.0f : -1.0f) * 0.02f;
    if (juce::String (knobs[(size_t) idx].id) == "bpm") { turnValue (d * 0.5f); return; }
    if (auto* prm = proc.apvts.getParameter (knobParam (idx))) prm->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, prm->getValue() + d));
}
