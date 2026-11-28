#include "LoopbladeSkin.h"
#include "EditorStyle.h"

namespace
{
const char* modeTag (int m)
{
    static const char* t[] = { "MAIN", "SCENE", "SONG", "EDIT", "TEMPO", "LOOP", "TIMING", "PUNCH", "OUTPUT", "SAMPLE", "SYSTEM", "FADER" };
    return t[juce::jlimit (0, 11, m)];
}
constexpr int kLearnX = 1000; // menu id base
} // namespace

//==============================================================================
Punch12Editor::Punch12Editor (Punch12Processor& p) : AudioProcessorEditor (&p), proc (p)
{
    setResizable (true, true);
    setResizeLimits (360, (int) (360 * H / W), 1080, (int) (1080 * H / W));
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (W / H);
    setSize (528, (int) (528 * H / W));
    startTimerHz (30);
}

Punch12Editor::~Punch12Editor()
{
    proc.punchMode = false;
    proc.punch = -1;
}

void Punch12Editor::timerCallback()
{
    for (int g = 0; g < kGroups; ++g)
        for (int p = 0; p < kPads; ++p)
        {
            const unsigned t = proc.trigCount[g][p].load();
            if (t != lastTrig[g][p]) { lastTrig[g][p] = t; glow[g][p] = 1.0f; }
            else glow[g][p] *= 0.8f;
        }

    const unsigned ma = proc.midiActivity.load();
    if (ma != lastMidi)
    {
        lastMidi = ma;
        midiGlow = 1.0f;
        const int cc = proc.lastCC.load();
        if (cc >= 0 && proc.learnTarget.load() < 0)
        {
            const int t = proc.ccMap[cc].load();
            flashText = "CC " + juce::String (cc) + " = " + juce::String (proc.lastCCVal.load()) + (t != ccNone ? "  > " + ccTargetName (t) : juce::String());
            flashUntil = juce::Time::getMillisecondCounter() + 700;
            proc.lastCC = -1;
        }
        else if (proc.lastNote.load() >= 0 && proc.learnTarget.load() < 0)
        {
            const int nt = proc.lastNote.exchange (-1), ch = proc.lastNoteCh.load();
            flashText = "NOTE " + juce::String (nt) + " CH " + juce::String (ch)
                      + (ch == 10 || ch == 15 ? (nt >= 48 && nt <= 51 ? "  > GROUP " + kGroupName[nt - 48] : "  > PAD") : juce::String ("  > KEYS/DRUM MAP"));
            flashUntil = juce::Time::getMillisecondCounter() + 700;
        }
    }
    else midiGlow *= 0.85f;

    for (int i = 0; i < 2; ++i)
    {
        const float v = proc.pendingKnob[i].exchange (-1.0f);
        if (v >= 0.0f) setKnobNorm (i == 0 ? cKnobX : cKnobY, v);
    }

    if (proc.samplerState.load() == Punch12Processor::smpDone)
    {
        if (auto s = proc.takeRecording())
        {
            proc.setSample (proc.samplerGroup.load(), proc.samplerPad.load(), s);
            flash ("SAMPLED " + s->name);
        }
    }
    if (mode != mFx && proc.punchMode.load()) proc.punchMode = false;
    repaint();
}

//==============================================================================
Punch12Editor::Hit Punch12Editor::hitTest (juce::Point<float> p) const
{
    if (kHelpR.contains (p)) return { cHelp };
    if (kClearR.contains (p)) return { cClear };
    if (kRandomR.contains (p)) return { cRandom };
    if (kUndoR.contains (p)) return { cUndo };
    if (kRedoR.contains (p)) return { cRedo };
    for (int r = 0; r < 4; ++r)
        for (int c = 1; c < 4; ++c)
            if (swapIconRect (colX[c], rowY[r]).expanded (2.0f).contains (p))
                return { cSwap0 + padAtGrid (r, c - 1) };
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            if (Rectangle<float> (colX[c], rowY[r], padW, padH).contains (p))
                return { c == 0 ? cGroup0 + r : cPad0 + padAtGrid (r, c - 1), false };

    for (auto& pd : kPairs)
        if (pairAll (pd.x, pd.y).contains (p))
            return { pd.id, p.y >= pd.y + 20 };

    if (Rectangle<float> (rightX[0], rowY[2], padW, padH).contains (p)) return { cMinus };
    if (Rectangle<float> (rightX[1], rowY[2], padW, padH).contains (p)) return { cPlus };
    if (Rectangle<float> (rightX[0], rowY[3], padW, padH).contains (p)) return { cRecord };
    if (Rectangle<float> (rightX[1], rowY[3], padW, padH).contains (p)) return { cPlay };
    if (Rectangle<float> (22, 378, 44, 18).contains (p)) return { cKeys };
    if (Rectangle<float> (22, 421, 44, 18).contains (p)) return { cFaderBtn };
    if (Rectangle<float> (22, 589, 44, 16).contains (p)) return { cShift };
    if (p.getDistanceFrom (kVolC) < 25) return { cVolume };
    if (p.getDistanceFrom (kXC) < 24) return { cKnobX };
    if (p.getDistanceFrom (kYC) < 24) return { cKnobY };
    if (Rectangle<float> (26, faderTop - 12, 36, faderBot - faderTop + 24).contains (p)) return { cFader };

    if (mode == mSample && kStripR.contains (p)) return { cWave };
    for (int i = 0; i < 16; ++i)
        if (stepRect (i).expanded (1.5f, 4).contains (p)) return { cStep0 + i };
    for (int g = 0; g < kGroups; ++g)
        if (tileRect (g).translated (0, kDispShift).withX (18).withWidth (64).expanded (0, 4).contains (p)) return { cTile0 + g };
    if (Rectangle<float> (286, 216 + kDispShift, 80, 16).contains (p)) return { cFxLabel };
    if (Rectangle<float> (412, 216 + kDispShift, 20, 16).contains (p)) return { cQ };
    return {};
}

void Punch12Editor::setMode (Mode m)
{
    mode = m;
    proc.punchMode = m == mFx;
    proc.randomWhat = m == mFx || m == mOutput ? Punch12Processor::rndFx : (m == mEdit ? Punch12Processor::rndSound : Punch12Processor::rndKit);
    if (m != mFx) proc.punch = -1;
    if (m != mMain) erase = false;
}

//==============================================================================
// Knobs
float Punch12Editor::knobNorm (int knob)
{
    auto norm = [] (float v, float lo, float hi) { return (v - lo) / (hi - lo); };
    if (knob == cVolume) return proc.param ("volume");
    if (knob == cFader) return proc.faderDisplayValue();
    const bool isX = knob == cKnobX;
    const int g = proc.selGroup.load(), p = proc.selPad.load();
    const juce::SpinLock::ScopedLockType sl (proc.lock);
    auto& P = proc.proj();
    switch (mode)
    {
        case mEdit:
            if (isX) return norm (P.params[g][p][selParam], paramMin (selParam), paramMax (selParam));
            return p / 11.0f;
        case mFx: return proc.param (isX ? "fxX" : "fxY");
        case mOutput: return isX ? proc.param ("comp") : proc.param ("fx2Type") / 6.0f;
        case mTiming: return isX ? norm (proc.param ("swing"), 0.5f, 0.75f) : proc.param ("metro");
        case mLoop: return isX ? (P.pat[g][P.curPat[g]].bars - 1) / 98.0f : P.groupLevel[g] / 1.5f;
        case mScene: return isX ? P.curScene / 98.0f : P.curPat[g] / 98.0f;
        case mSong: return isX ? P.song[songCursor] / 98.0f : songCursor / (float) juce::jmax (1, P.songLen - 1);
        case mSample: return isX ? P.params[g][p][pStart] : P.params[g][p][pEnd];
        case mSystem: return proc.projIdx.load() / 8.0f;
        default: break;
    }
    if (shift) return isX ? P.groupLevel[g] / 1.5f : norm (proc.param ("swing"), 0.5f, 0.75f);
    return isX ? norm (proc.param ("bpm"), 60, 200) : proc.param ("metro");
}

void Punch12Editor::setKnobNorm (int knob, float v)
{
    v = juce::jlimit (0.0f, 1.0f, v);
    auto lerp = [v] (float lo, float hi) { return lo + v * (hi - lo); };
    if (knob == cVolume) { proc.setParam ("volume", v); return; }
    if (knob == cFader) { proc.setFaderValue (v); return; }
    const bool isX = knob == cKnobX;
    const int g = proc.selGroup.load(), p = proc.selPad.load();

    // modes that only touch apvts params (no lock needed)
    switch (mode)
    {
        case mFx: proc.setParam (isX ? "fxX" : "fxY", v); return;
        case mOutput:
            if (isX) proc.setParam ("comp", v); else proc.setParam ("fx2Type", (float) juce::roundToInt (v * 6.0f));
            return;
        case mTiming:
            if (isX) proc.setParam ("swing", lerp (0.5f, 0.75f)); else proc.setParam ("metro", v);
            return;
        case mSystem:
        {
            const int pi = juce::roundToInt (v * 8.0f);
            if (pi != proc.projIdx.load()) { proc.selectProject (pi); flash ("PROJECT " + juce::String (pi + 1)); }
            return;
        }
        case mScene:
            if (isX) { proc.selectScene (juce::roundToInt (v * 98.0f)); return; }
            break;
        default: break;
    }

    const juce::SpinLock::ScopedLockType sl (proc.lock);
    auto& P = proc.proj();
    switch (mode)
    {
        case mEdit:
            if (isX)
            {
                float val = lerp (paramMin (selParam), paramMax (selParam));
                if (paramIsStepped (selParam)) val = (float) juce::roundToInt (val);
                P.params[g][p][selParam] = val;
            }
            else proc.selPad = juce::jlimit (0, 11, juce::roundToInt (v * 11.0f));
            return;
        case mLoop:
            if (isX) P.pat[g][P.curPat[g]].bars = 1 + juce::roundToInt (v * 98.0f);
            else P.groupLevel[g] = v * 1.5f;
            return;
        case mScene: P.curPat[g] = juce::roundToInt (v * 98.0f); return;
        case mSong:
            if (isX) P.song[songCursor] = juce::roundToInt (v * 98.0f);
            else songCursor = juce::jlimit (0, P.songLen - 1, juce::roundToInt (v * (P.songLen - 1)));
            return;
        case mSample:
            if (isX) P.params[g][p][pStart] = juce::jmin (v, P.params[g][p][pEnd] - 0.001f);
            else P.params[g][p][pEnd] = juce::jmax (v, P.params[g][p][pStart] + 0.001f);
            return;
        default: break;
    }
    if (shift)
    {
        if (isX) P.groupLevel[g] = v * 1.5f;
        else proc.setParam ("swing", lerp (0.5f, 0.75f));
        return;
    }
    if (isX) proc.setParam ("bpm", std::round (lerp (60, 200)));
    else proc.setParam ("metro", v);
}

void Punch12Editor::adjust (int knob, float delta) { setKnobNorm (knob, knobNorm (knob) + delta); }

//==============================================================================
// Pads and buttons
void Punch12Editor::padDown (int pad, float vel)
{
    const int g = proc.selGroup.load();
    pressedPad = -1;
    if (erase)
    {
        proc.clearPadNotes (g, pad);
        flash ("ERASED " + kGroupName[g] + " " + padLabel (pad));
        return;
    }
    switch (mode)
    {
        case mEdit:
        {
            const int prm = paramForPad (pad, editPage);
            if (prm >= 0) selParam = prm;
            return;
        }
        case mFx:
            proc.punchAmount = vel;
            proc.punch = pad;
            return;
        case mFaderAssign:
            proc.faderTarget = paramForPad (pad, 0) + 1;
            flash (juce::String ("FADER > ") + paramName (paramForPad (pad, 0)));
            return;
        case mSystem:
        {
            const int d = padDigit (pad);
            if (d >= 1) { proc.selectProject (d - 1); flash ("PROJECT " + juce::String (d)); }
            else if (pad == 0) exportProject();
            else if (pad == 1) importProject();
            return;
        }
        case mSong:
        {
            const juce::SpinLock::ScopedLockType sl (proc.lock);
            auto& P = proc.proj();
            if (pad == 2) { proc.songMode = ! proc.songMode.load(); flash (proc.songMode.load() ? "SONG MODE ON" : "SONG MODE OFF"); return; }
            if (pad == 0 && P.songLen > 1)
            {
                for (int i = songCursor; i < P.songLen - 1; ++i) P.song[i] = P.song[i + 1];
                --P.songLen;
                songCursor = juce::jmin (songCursor, P.songLen - 1);
                return;
            }
            if (pad == 1 && P.songLen < kSongMax)
            {
                for (int i = P.songLen; i > songCursor + 1; --i) P.song[i] = P.song[i - 1];
                P.song[songCursor + 1] = P.song[songCursor];
                ++P.songLen; ++songCursor;
                return;
            }
            break;
        }
        case mSample:
            if (shift)
            {
                proc.resetSample (g, pad);
                shift = false;
                flash ("RESET " + kGroupName[g] + " " + padLabel (pad));
                return;
            }
            break;
        default: break;
    }

    if (proc.keysMode.load())
    {
        const int semis = pad + proc.octave.load() * 12;
        proc.uiPadDown (g, proc.selPad.load(), vel, semis);
        pressedPad = proc.selPad.load(); pressedSemis = semis;
        return;
    }
    proc.selPad = pad;
    proc.uiPadDown (g, pad, vel, 0);
    pressedPad = pad; pressedSemis = 0;
}

void Punch12Editor::padUp()
{
    if (mode == mFx) proc.punch = -1;
    if (pressedPad >= 0) proc.uiPadUp (proc.selGroup.load(), pressedPad, pressedSemis);
    pressedPad = -1;
}

void Punch12Editor::press (const Hit& h, juce::Point<float> p)
{
    const bool sh = shift || h.lower;
    bool consumed = sh;
    const int g = proc.selGroup.load();

    if (h.id >= cSwap0 && h.id < cSwap0 + kPads)
    {
        const int pad = h.id - cSwap0;
        if (proc.library == nullptr || ! proc.library->isReady()) { flash ("SCANNING YOUR SAMPLE LIBRARY..."); return; }
        if (proc.swapPad (g, pad))
        {
            proc.selPad = pad;
            proc.uiPadDown (g, pad, 0.9f, 0);
            pressedPad = pad; pressedSemis = 0;
            if (auto s = proc.getSample (g, pad))
                flash (juce::String (SampleLibrary::catName (proc.padCategory (g, pad))) + ": " + s->name);
        }
        else flash ("NO SIMILAR SAMPLES FOUND");
        return;
    }

    if (h.id >= cPad0 && h.id < cPad0 + kPads)
    {
        const int pad = h.id - cPad0;
        int row = 0;
        for (int r = 0; r < 4; ++r) for (int c = 0; c < 3; ++c) if (padAtGrid (r, c) == pad) row = r;
        const float rel = (p.y - rowY[row]) / padH;
        padDown (pad, juce::jlimit (0.3f, 1.0f, 1.05f - rel * 0.6f));
        return;
    }
    if ((h.id >= cGroup0 && h.id < cGroup0 + kGroups) || (h.id >= cTile0 && h.id < cTile0 + kGroups))
    {
        const int ng = h.id >= cTile0 ? h.id - cTile0 : h.id - cGroup0;
        proc.selGroup = ng;
        if (erase && h.id < cTile0) { proc.clearGroupPattern (ng); flash ("ERASED GROUP " + kGroupName[ng]); }
        return;
    }
    if (h.id >= cStep0 && h.id < cStep0 + 16)
    {
        if (mode == mMain || mode == mLoop || mode == mTiming || mode == mTempo || mode == mScene)
            proc.toggleStep (g, proc.selPad.load(), page * 16 + (h.id - cStep0));
        return;
    }

    switch (h.id)
    {
        case cSound:
        {
            const int pg = h.lower || shift ? 1 : 0;
            if (mode == mEdit && editPage == pg) setMode (mMain);
            else { setMode (mEdit); editPage = pg; selParam = paramForPad (pg == 0 ? 9 : 9, pg); }
            break;
        }
        case cMain:
            if (sh)
            {
                if (mode == mScene || mode == mSong) { proc.commitScene(); flash ("COMMIT TO SCENE"); }
                else { proc.doublePattern (g); flash ("COMMIT: PATTERN x2"); }
            }
            else setMode (mode == mMain ? mScene : (mode == mScene ? mSong : mMain));
            break;
        case cTempo: setMode (sh ? (mode == mLoop ? mMain : mLoop) : (mode == mTempo ? mMain : mTempo)); break;
        case cSample:
            if (sh)
            {
                proc.chopPad (g, proc.selPad.load(), chopEqual);
                flash (chopEqual ? "CHOP: 12 EQUAL SLICES" : "CHOP: AUTO SLICES");
                chopEqual = ! chopEqual;
            }
            else setMode (mode == mSample ? mMain : mSample);
            break;
        case cTiming:
            if (sh) { proc.correctTiming (g); flash ("TIME CORRECTED " + kGroupName[g]); }
            else setMode (mode == mTiming ? mMain : mTiming);
            break;
        case cFx: setMode (sh ? (mode == mOutput ? mMain : mOutput) : (mode == mFx ? mMain : mFx)); break;
        case cErase:
            if (sh) setMode (mode == mSystem ? mMain : mSystem);
            else { erase = ! erase; if (erase) setMode (mMain), erase = true; }
            break;
        case cMinus:
        case cPlus:
        {
            const int d = h.id == cPlus ? 1 : -1;
            const juce::SpinLock::ScopedLockType sl (proc.lock);
            auto& P = proc.proj();
            switch (mode)
            {
                case mEdit: proc.selPad = (proc.selPad.load() + d + kPads) % kPads; break;
                case mLoop: { auto& b = P.pat[g][P.curPat[g]].bars; b = juce::jlimit (1, kMaxBars, b + d); break; }
                case mTempo: proc.setParam ("bpm", juce::jlimit (60.0f, 200.0f, proc.param ("bpm") + d * (sh ? 10.0f : 1.0f))); break;
                case mFx:
                case mOutput: proc.setParam ("fxType", (float) (((int) proc.param ("fxType") + d + MasterFx::kTypes) % MasterFx::kTypes)); break;
                case mScene:
                    P.curScene = juce::jlimit (0, kScenes - 1, P.curScene + d);
                    for (int gg = 0; gg < kGroups; ++gg) P.curPat[gg] = P.scene[P.curScene][gg];
                    break;
                case mSong:
                    if (sh) P.songLen = juce::jlimit (1, kSongMax, P.songLen + d);
                    songCursor = juce::jlimit (0, P.songLen - 1, songCursor + (sh ? 0 : d));
                    break;
                case mSample: proc.samplerSource = proc.samplerSource.load() == 0 ? 1 : 0; break;
                case mSystem: break;
                default:
                    if (proc.keysMode.load()) proc.octave = juce::jlimit (-3, 3, proc.octave.load() + d);
                    else if (sh) page = juce::jlimit (0, P.pat[g][P.curPat[g]].bars - 1, page + d);
                    else { P.curPat[g] = juce::jlimit (0, kPatterns - 1, P.curPat[g] + d); page = 0; }
                    break;
            }
            break;
        }
        case cRecord:
            if (mode == mSample)
            {
                const int st = proc.samplerState.load();
                if (st == Punch12Processor::smpIdle)
                {
                    proc.samplerGroup = g; proc.samplerPad = proc.selPad.load();
                    proc.recSamples = 0;
                    proc.samplerState = Punch12Processor::smpArmed;
                }
                else if (st == Punch12Processor::smpRecording) proc.samplerState = Punch12Processor::smpDone;
                else if (st == Punch12Processor::smpArmed) proc.samplerState = Punch12Processor::smpIdle;
            }
            else proc.recording = ! proc.recording.load();
            consumed = false;
            break;
        case cPlay:
            if (sh) { proc.internalPlay = false; proc.resetInternal = true; }
            else
            {
                if (mode == mSong) proc.songMode = true;
                const bool now = ! proc.internalPlay.load();
                if (now) proc.resetInternal = true;
                proc.internalPlay = now;
            }
            break;
        case cKeys: proc.keysMode = ! proc.keysMode.load(); consumed = false; break;
        case cFaderBtn:
            if (sh) { proc.faderTarget = 0; flash ("FADER > DJ FILTER"); }
            else setMode (mode == mFaderAssign ? mMain : mFaderAssign);
            break;
        case cShift: shift = ! shift; consumed = false; break;
        case cFxLabel: proc.setParam ("fxType", (float) (((int) proc.param ("fxType") + 1) % MasterFx::kTypes)); break;
        case cQ: proc.quantize = ! proc.quantize.load(); break;
        case cWave: openSampleChooser(); break;
        case cClear: openClearPanel(); consumed = false; break;
        case cRandom:
        {
            const int what = sh ? (int) Punch12Processor::rndPattern : proc.randomWhat.load();
            if (what == Punch12Processor::rndKit && (proc.library == nullptr || ! proc.library->isReady()))
            {
                flash ("SCANNING YOUR SAMPLE LIBRARY...");
                break;
            }
            proc.randomize (g, what);
            static const char* msg[] = { "RANDOM PATTERN ", "RANDOM SOUND ", "RANDOM FX", "RANDOM KIT " };
            flash (juce::String (msg[what]) + (what == Punch12Processor::rndFx ? juce::String() : kGroupName[g]) + "  (UNDO to go back)");
            if (what == Punch12Processor::rndKit) proc.uiPadDown (g, 0, 0.9f, 0);
            break;
        }
        case cUndo: flash (proc.undo() ? "UNDO (" + juce::String (proc.undoDepth()) + " left)" : juce::String ("NOTHING TO UNDO")); consumed = false; break;
        case cRedo: flash (proc.redo() ? juce::String ("REDO") : juce::String ("NOTHING TO REDO")); consumed = false; break;
        default: consumed = false; break;
    }
    if (consumed) shift = false;
}

void Punch12Editor::mouseDown (const juce::MouseEvent& e)
{
    const auto p = toLogical (e.position);
    if (showHelp) { showHelp = false; pressed = {}; return; }
    pressed = hitTest (p);
    if (pressed.id == cHelp) { showHelp = true; return; }
    if (e.mods.isPopupMenu())
    {
        if (pressed.id == cVolume || pressed.id == cKnobX || pressed.id == cKnobY || pressed.id == cFader
            || pressed.id == cRandom || pressed.id == cUndo || pressed.id == cRedo) showLearnMenu (pressed.id);
        else if (pressed.id >= cPad0 && pressed.id < cPad0 + kPads) showPadMenu (pressed.id - cPad0);
        else if (pressed.id >= cSwap0 && pressed.id < cSwap0 + kPads) showPadMenu (pressed.id - cSwap0);
        pressed = {};
        return;
    }
    if (pressed.id == cVolume || pressed.id == cKnobX || pressed.id == cKnobY || pressed.id == cFader)
    {
        dragKnob = pressed.id;
        if (dragKnob == cFader) setKnobNorm (cFader, (faderBot - p.y) / (faderBot - faderTop));
        dragStartNorm = knobNorm (dragKnob);
        dragStartY = p.y;
        return;
    }
    press (pressed, p);
}

void Punch12Editor::mouseDrag (const juce::MouseEvent& e)
{
    const auto p = toLogical (e.position);
    if (dragKnob == cFader) setKnobNorm (cFader, (faderBot - p.y) / (faderBot - faderTop));
    else if (dragKnob >= 0) setKnobNorm (dragKnob, dragStartNorm + (dragStartY - p.y) * (e.mods.isShiftDown() ? 0.0015f : 0.006f));
    else if (mode == mFx && pressed.id >= cPad0 && pressed.id < cPad0 + kPads)
    {
        // drag up/down on a held punch pad = pressure
        int row = 0;
        for (int r = 0; r < 4; ++r) for (int c = 0; c < 3; ++c) if (padAtGrid (r, c) == pressed.id - cPad0) row = r;
        proc.punchAmount = juce::jlimit (0.2f, 1.0f, 1.05f - (p.y - rowY[row]) / padH * 0.6f);
    }
}

void Punch12Editor::mouseUp (const juce::MouseEvent&)
{
    if ((pressed.id >= cPad0 && pressed.id < cPad0 + kPads) || (pressed.id >= cSwap0 && pressed.id < cSwap0 + kPads)) padUp();
    pressed = {};
    dragKnob = -1;
}

void Punch12Editor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto h = hitTest (toLogical (e.position));
    if (h.id == cVolume || h.id == cKnobX || h.id == cKnobY || h.id == cFader)
        adjust (h.id, (w.deltaY > 0 ? 1.0f : -1.0f) * 0.02f);
}

void Punch12Editor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto h = hitTest (toLogical (e.position));
    if (h.id == cFader && proc.faderTarget.load() == 0) proc.setParam ("fader", 0.5f);
    if (h.id == cFader && proc.faderTarget.load() > 0) proc.setFaderValue (0.5f);
    if (h.id == cKnobX && mode == mEdit)
    {
        const juce::SpinLock::ScopedLockType sl (proc.lock);
        proc.proj().params[proc.selGroup.load()][proc.selPad.load()][selParam] = paramDefault (selParam);
    }
}

void Punch12Editor::showLearnMenu (int ctl)
{
    juce::PopupMenu m;
    int target = ccNone;
    juce::String what;
    switch (ctl)
    {
        case cVolume: target = ccVolume; what = "VOLUME"; break;
        case cFader: target = ccFader; what = "FADER"; break;
        case cKnobX: target = mode == mEdit ? ccSoundParam0 + selParam : ccKnobX; what = mode == mEdit ? juce::String (paramName (selParam)) : "KNOB X"; break;
        case cRandom: target = ccRandom; what = "RANDOM"; break;
        case cUndo: target = ccUndo; what = "UNDO"; break;
        case cRedo: target = ccRedo; what = "REDO"; break;
        default: target = ccKnobY; what = "KNOB Y"; break;
    }
    m.addSectionHeader ("MIDI: " + what);
    m.addItem (1, "MIDI Learn (move/press a control on your MiniLab)");
    m.addItem (2, "Clear MIDI for " + what);
    m.addSeparator();
    m.addItem (3, "Reset to MiniLab 3 defaults");
    if (ctl == cRandom && proc.library != nullptr)
    {
        m.addSeparator();
        m.addSectionHeader ("SAMPLE LIBRARY: " + (proc.library->isReady() ? juce::String (proc.library->size()) + " samples" : juce::String ("scanning...")));
        m.addItem (10, "Add sample folder...");
        m.addItem (11, "Rescan library");
        for (auto& d : proc.library->getRoots()) m.addItem (-1, d.getFullPathName(), false);
    }
    juce::Component::SafePointer<Punch12Editor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, target, what] (int r)
    {
        if (safe == nullptr) return;
        auto& pr = safe->proc;
        if (r == 11 && pr.library != nullptr) { pr.library->rescan(); safe->flash ("RESCANNING LIBRARY..."); return; }
        if (r == 10)
        {
            safe->chooser = std::make_unique<juce::FileChooser> ("Add a sample folder to PUNCH-12's library");
            safe->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                        [safe] (const juce::FileChooser& fc)
                                        {
                                            if (safe != nullptr && fc.getResult().isDirectory() && safe->proc.library != nullptr)
                                            {
                                                safe->proc.library->addRoot (fc.getResult());
                                                safe->flash ("ADDED FOLDER, RESCANNING...");
                                            }
                                        });
            return;
        }
        if (r == 1) { pr.learnTarget = target; safe->flash ("LEARN " + what + ": MOVE A CONTROL"); }
        if (r == 2) { for (auto& c : pr.ccMap) if (c.load() == target) c = ccNone; safe->flash ("CLEARED " + what); }
        if (r == 3) { pr.resetCcMap(); safe->flash ("MINILAB 3 MAP RESTORED"); }
    });
}

//==============================================================================
// Files
void Punch12Editor::loadInto (int g, int p, const juce::File& f)
{
    if (auto s = loadSampleFile (f)) { proc.setSample (g, p, s); flash ("LOADED " + s->name); }
    else flash ("CAN'T READ FILE");
}

void Punch12Editor::openSampleChooser()
{
    const int g = proc.selGroup.load(), pd = proc.selPad.load();
    chooser = std::make_unique<juce::FileChooser> ("Load sample into " + kGroupName[g] + " " + padLabel (pd),
                                                   juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    juce::Component::SafePointer<Punch12Editor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe, g, pd] (const juce::FileChooser& fc)
                          {
                              if (safe != nullptr && fc.getResult().existsAsFile()) safe->loadInto (g, pd, fc.getResult());
                          });
}

void Punch12Editor::exportProject()
{
    const int pi = proc.projIdx.load();
    auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("PUNCH-12");
    dir.createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Back up project " + juce::String (pi + 1),
                                                   dir.getChildFile ("project" + juce::String (pi + 1) + ".p12"), "*.p12");
    juce::Component::SafePointer<Punch12Editor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe, pi] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr || fc.getResult() == juce::File()) return;
                              auto x = safe->proc.projectToXml (pi);
                              if (x->writeTo (fc.getResult())) safe->flash ("BACKED UP PROJECT " + juce::String (pi + 1));
                          });
}

void Punch12Editor::importProject()
{
    const int pi = proc.projIdx.load();
    chooser = std::make_unique<juce::FileChooser> ("Restore into project " + juce::String (pi + 1),
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("PUNCH-12"), "*.p12");
    juce::Component::SafePointer<Punch12Editor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe, pi] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr || ! fc.getResult().existsAsFile()) return;
                              if (auto x = juce::XmlDocument::parse (fc.getResult()))
                              {
                                  safe->proc.projectFromXml (pi, *x);
                                  safe->flash ("RESTORED PROJECT " + juce::String (pi + 1));
                              }
                          });
}

void Punch12Editor::filesDropped (const juce::StringArray& files, int x, int y)
{
    if (files.isEmpty()) return;
    const auto h = hitTest (toLogical ({ (float) x, (float) y }));
    int pad = proc.selPad.load();
    if (h.id >= cPad0 && h.id < cPad0 + kPads) pad = h.id - cPad0;
    proc.selPad = pad;
    loadInto (proc.selGroup.load(), pad, juce::File (files[0]));
}

//==============================================================================
void Punch12Editor::paint (juce::Graphics& g)
{
    g.fillAll (lbskin::tone (0xff1a1a1a));
    g.addTransform (juce::AffineTransform::scale (getWidth() / W));
    drawBody (g);
    drawDisplay (g);
    drawControls (g);
    if (wearImg.isNull()) buildWear();
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.excludeClipRegion (juce::Rectangle<int> (0, (int) kDispTop, (int) W, (int) (kDispBot - kDispTop))); // keep the screen crisp
        g.drawImage (wearImg, Rectangle<float> (0, 0, W, H));
    }
    if (showHelp) drawHelp (g);
}

//==============================================================================
// CLEAR panel: pick which group sequencers to clear / reset
namespace
{
struct ClearPanel : public juce::Component
{
    ClearPanel (Punch12Processor& p, std::function<void (juce::String)> onDone) : proc (p), done (std::move (onDone))
    {
        title.setText ("CLEAR SEQUENCERS", juce::dontSendNotification);
        title.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        title.setColour (juce::Label::textColourId, kInk);
        addAndMakeVisible (title);
        for (int g = 0; g < kGroups; ++g)
        {
            auto& t = groups[(size_t) g];
            t.setButtonText ("Group " + kGroupName[g]);
            t.setToggleState (g == p.selGroup.load(), juce::dontSendNotification);
            t.setColour (juce::ToggleButton::textColourId, kInk);
            t.setColour (juce::ToggleButton::tickColourId, kGroupCol[g]);
            addAndMakeVisible (t);
        }
        all.setButtonText ("All groups");
        all.setColour (juce::ToggleButton::textColourId, kInk);
        all.onClick = [this] { for (auto& t : groups) t.setToggleState (all.getToggleState(), juce::dontSendNotification); };
        addAndMakeVisible (all);
        scope.addItem ("Current pattern only", 1);
        scope.addItem ("All 99 patterns", 2);
        scope.setSelectedId (1, juce::dontSendNotification);
        addAndMakeVisible (scope);
        resetLen.setButtonText ("Also reset length to 1 bar + fader moves");
        resetLen.setColour (juce::ToggleButton::textColourId, kInk);
        addAndMakeVisible (resetLen);
        clearBtn.setButtonText ("CLEAR SELECTED");
        clearBtn.setColour (juce::TextButton::buttonColourId, kOrange);
        clearBtn.onClick = [this] { run (maskFromTicks()); };
        addAndMakeVisible (clearBtn);
        everything.setButtonText ("CLEAR EVERYTHING");
        everything.setColour (juce::TextButton::buttonColourId, lbskin::tone (0xff3a3a3a));
        everything.onClick = [this] { scope.setSelectedId (2, juce::dontSendNotification); run (0xF); };
        addAndMakeVisible (everything);
        setSize (250, 250);
    }

    int maskFromTicks() const
    {
        int m = 0;
        for (int g = 0; g < kGroups; ++g) if (groups[(size_t) g].getToggleState()) m |= 1 << g;
        return m;
    }

    void run (int mask)
    {
        if (mask == 0) { if (done) done ("TICK A GROUP FIRST"); return; }
        const bool allPats = scope.getSelectedId() == 2;
        const int n = proc.clearSequences (mask, allPats, resetLen.getToggleState());
        juce::String which;
        for (int g = 0; g < kGroups; ++g) if (mask & (1 << g)) which << kGroupName[g];
        if (done) done ("CLEARED " + which + (allPats ? " ALL PATTERNS" : " CURRENT") + " (" + juce::String (n) + ")");
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff0e1b25)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        title.setBounds (r.removeFromTop (20));
        r.removeFromTop (4);
        auto row = r.removeFromTop (22);
        groups[0].setBounds (row.removeFromLeft (row.getWidth() / 2)); groups[1].setBounds (row);
        row = r.removeFromTop (22);
        groups[2].setBounds (row.removeFromLeft (row.getWidth() / 2)); groups[3].setBounds (row);
        all.setBounds (r.removeFromTop (22));
        r.removeFromTop (6);
        scope.setBounds (r.removeFromTop (24));
        r.removeFromTop (4);
        resetLen.setBounds (r.removeFromTop (22));
        r.removeFromTop (8);
        clearBtn.setBounds (r.removeFromTop (28));
        r.removeFromTop (6);
        everything.setBounds (r.removeFromTop (28));
    }

    Punch12Processor& proc;
    std::function<void (juce::String)> done;
    juce::Label title;
    std::array<juce::ToggleButton, kGroups> groups;
    juce::ToggleButton all, resetLen;
    juce::ComboBox scope;
    juce::TextButton clearBtn, everything;
};
} // namespace

void Punch12Editor::showPadMenu (int pad)
{
    const int g = proc.selGroup.load();
    proc.selPad = pad;
    const juce::String name = kGroupName[g] + " " + padLabel (pad);
    juce::PopupMenu m;
    m.addSectionHeader ("PAD " + name);
    m.addItem (1, "Copy notes");
    m.addItem (2, "Paste notes", proc.hasNoteClip());
    m.addItem (3, "Copy sound");
    m.addItem (4, "Paste sound", proc.hasSoundClip());
    m.addSeparator();
    m.addItem (5, "Nudge notes earlier  (1/64)");
    m.addItem (6, "Nudge notes later  (1/64)");
    m.addItem (7, "Clear this pad's notes");
    m.addSeparator();
    m.addItem (8, "Reverse sample");
    m.addItem (9, "Crop sample to START/END");
    m.addItem (10, "Swap for a similar sample");
    m.addItem (11, "Load sample file...");
    m.addItem (12, "Reset pad to built-in sound");
    m.addSeparator();
    m.addItem (13, "Erase fader moves (group " + kGroupName[g] + ")");
    m.addItem (14, "Reset group " + kGroupName[g] + " to built-in kit");
    juce::Component::SafePointer<Punch12Editor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, g, pad, name] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& pr = safe->proc;
        juce::String msg;
        switch (r)
        {
            case 1: pr.copyPadNotes (g, pad); msg = "COPIED NOTES " + name; break;
            case 2: msg = pr.pastePadNotes (g, pad) ? "PASTED NOTES > " + name : "NOTHING COPIED"; break;
            case 3: pr.copyPadSound (g, pad); msg = "COPIED SOUND " + name; break;
            case 4: msg = pr.pastePadSound (g, pad) ? "PASTED SOUND > " + name : "NOTHING COPIED"; break;
            case 5: pr.nudgePad (g, pad, -6); msg = "NUDGED EARLIER " + name; break;
            case 6: pr.nudgePad (g, pad, 6); msg = "NUDGED LATER " + name; break;
            case 7: pr.clearPadNotes (g, pad); msg = "CLEARED NOTES " + name; break;
            case 8: msg = pr.reversePad (g, pad) ? "REVERSED " + name : "NO SAMPLE"; break;
            case 9: msg = pr.cropPad (g, pad) ? "CROPPED " + name : "SET START/END FIRST"; break;
            case 10: msg = pr.swapPad (g, pad) ? "SWAPPED " + name : "LIBRARY NOT READY"; break;
            case 11: safe->openSampleChooser(); return;
            case 12: pr.pushUndo (g); pr.resetSample (g, pad); msg = "RESET " + name; break;
            case 13: pr.clearFaderMoves (g); msg = "ERASED FADER MOVES " + kGroupName[g]; break;
            case 14: pr.resetGroupKit (g); msg = "GROUP " + kGroupName[g] + " BUILT-IN KIT"; break;
            default: break;
        }
        safe->flash (msg + "  (UNDO to revert)");
    });
}

void Punch12Editor::openClearPanel()
{
    juce::Component::SafePointer<Punch12Editor> safe (this);
    auto panel = std::make_unique<ClearPanel> (proc, [safe] (juce::String msg) { if (safe != nullptr) safe->flash (msg); });
    const float sc = getWidth() / W;
    const auto area = (kClearR * sc).toNearestInt();
    juce::CallOutBox::launchAsynchronously (std::move (panel), area, this);
}

// Procedural "weathered" overlay: grain, scratches, scuffed edges, grime and rubbed keys. Built once, fixed seed.
void Punch12Editor::buildWear()
{
    const float s = 2.0f; // image resolution = 2x logical
    wearImg = juce::Image (juce::Image::ARGB, (int) (W * s), (int) (H * s), true);
    juce::Graphics g (wearImg);
    juce::Random r (1977);
    const auto any = [&] (float lo, float hi) { return lo + r.nextFloat() * (hi - lo); };

    // grime toward the edges and corners
    g.setGradientFill (juce::ColourGradient (lbskin::tone (0x00000000), W * s * 0.5f, H * s * 0.45f, lbskin::tone (0x2a10202c), 0, 0, true));
    g.fillAll();
    // large faint stains
    for (int i = 0; i < 14; ++i)
    {
        const float cx = any (0, W * s), cy = any (0, H * s), rad = any (30, 120);
        g.setGradientFill (juce::ColourGradient (lbskin::tone (0x10302018), cx, cy, lbskin::tone (0x00302018), cx + rad, cy, true));
        g.fillEllipse (cx - rad, cy - rad, rad * 2, rad * 2);
    }
    // fine grain
    for (int i = 0; i < 40000; ++i)
    {
        g.setColour ((r.nextBool() ? lbskin::tone (juce::Colours::white) : lbskin::tone (juce::Colours::black)).withAlpha (any (0.02f, 0.07f)));
        g.fillRect (any (0, W * s), any (0, H * s), 1.0f, 1.0f);
    }
    // scratches
    for (int i = 0; i < 70; ++i)
    {
        const float x = any (0, W * s), y = any (0, H * s), len = any (6, 50);
        const float ang = any (-0.5f, 0.5f) + (r.nextFloat() < 0.3f ? 1.57f : 0.0f);
        juce::Path p;
        p.startNewSubPath (x, y);
        p.quadraticTo (x + std::cos (ang) * len * 0.5f + any (-3, 3), y + std::sin (ang) * len * 0.5f + any (-3, 3),
                       x + std::cos (ang) * len, y + std::sin (ang) * len);
        g.setColour ((r.nextFloat() < 0.65f ? lbskin::tone (juce::Colours::white) : lbskin::tone (0xff10202c)).withAlpha (any (0.04f, 0.10f)));
        g.strokePath (p, juce::PathStrokeType (any (0.5f, 1.0f)));
    }
    // scuffed / chipped outer edges
    for (int i = 0; i < 220; ++i)
    {
        float x, y;
        switch (r.nextInt (4))
        {
            case 0: x = any (0, W * s); y = any (0, 10); break;
            case 1: x = any (0, W * s); y = H * s - any (0, 14); break;
            case 2: x = any (0, 10); y = any (0, H * s); break;
            default: x = W * s - any (0, 10); y = any (0, H * s); break;
        }
        const float d = any (1.5f, 6.0f);
        g.setColour ((r.nextFloat() < 0.6f ? lbskin::tone (juce::Colours::white) : lbskin::tone (0xff1a2a36)).withAlpha (any (0.12f, 0.3f)));
        g.fillEllipse (x - d * 0.5f, y - d * 0.5f, d, d * any (0.4f, 1.0f));
    }
    // rubbed, polished spots on the most-played keys
    auto rub = [&] (Rectangle<float> k, float strength)
    {
        k = k * s;
        const auto c = k.getCentre().translated (any (-4, 4), any (-2, 6));
        const float rad = k.getWidth() * any (0.3f, 0.45f);
        g.setGradientFill (juce::ColourGradient (lbskin::tone (juce::Colours::white).withAlpha (0.10f * strength), c.x, c.y,
                                                 lbskin::tone (juce::Colours::white).withAlpha (0.0f), c.x + rad, c.y, true));
        g.fillEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2);
        for (int j = 0; j < 6; ++j)
        {
            const float cx = r.nextBool() ? k.getX() + any (1, 5) : k.getRight() - any (1, 5);
            const float cy = r.nextBool() ? k.getY() + any (1, 5) : k.getBottom() - any (1, 5);
            g.setColour (lbskin::tone (juce::Colours::white).withAlpha (any (0.05f, 0.14f) * strength));
            g.fillEllipse (cx - 1.5f, cy - 1.5f, 3.0f, 3.0f);
        }
    };
    for (int rr = 0; rr < 4; ++rr)
        for (int c = 0; c < 4; ++c)
            rub ({ colX[c], rowY[rr], padW, padH }, c == 0 ? 0.6f : (rr >= 2 ? 1.4f : 1.0f));
    rub ({ rightX[0], rowY[3], padW, padH }, 1.2f);
    rub ({ rightX[1], rowY[3], padW, padH }, 1.2f);
}

void Punch12Editor::drawHelp (juce::Graphics& g)
{
    static const char* lines[] = {
        "#HOW TO RECORD A BEAT (EP-133 style)",
        "  1. MiniLab: CLICK the big knob  -> PUNCH-12 RECORD on (red dot)",
        "  2. SHIFT + PLAY pad  -> Live plays, PUNCH-12 loops along",
        "  3. Hit pads - each hit is added to the loop (Q = snap to grid)",
        "  4. CLICK the knob again to stop recording. SHIFT + STOP = stop",
        "  Mistake? ERASE then a pad clears that sound, or UNDO",
        "*Want it in Live instead? SHIFT + REC records a Live MIDI clip",
        "",
        "#MINILAB 3  -  'PUNCH12' program (User 2)",
        "  Pads 1-12   the 12 sounds of the selected group (orange)",
        "  Pads 13-16  select group A / B / C / D (bank B, coloured)",
        "  Knobs 1-8   LEVEL PITCH LPF HPF FX ATTACK RELEASE PAN",
        "  Big knob    turn = sound   SHIFT+turn = pattern",
        "              click = RECORD   SHIFT+click = RANDOM kit",
        "  Faders      1 Live tempo  2 DJ filter  3 swing  4 volume",
        "  Touch strip FX amount   Keys: every key a different pad,",
        "              each octave = a group (A B C D).  KEYS here = melodic",
        "  SHIFT+pads  LOOP STOP PLAY REC = Live transport",
        "",
        "#SOUNDS",
        "  RANDOM = new kit from your library   arrow on a pad = swap",
        "  RIGHT-CLICK a pad: copy/paste, nudge, reverse, crop, resets",
        "  EDIT page 2: filter envelope + insert FX (drive/crush/ring)",
        "  OUTPUT: Y knob = FX 2 (stacks after FX 1)   CLEAR = sequencers",
        "  UNDO / REDO step through changes",
        "  Tempo always follows Live (top-left BPM box)",
        "",
        "                    click anywhere to close" };

    const Rectangle<float> r (10, 150, W - 20, H - 160);
    g.setColour (lbskin::tone (0xf20d0d0d));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (kOrange);
    g.drawRoundedRectangle (r, 6.0f, 1.2f);
    float y = r.getY() + 12;
    for (auto* l : lines)
    {
        juce::String s (l);
        if (s.startsWith ("#")) { g.setColour (kOrange); g.setFont (font (11.0f, true)); s = s.substring (1); y += 4; }
        else if (s.startsWith ("*")) { g.setColour (lbskin::tone (juce::Colours::white)); g.setFont (font (9.5f, true)); s = s.substring (1); }
        else { g.setColour (lbskin::tone (0xffcfcfcf)); g.setFont (mono (8.6f)); }
        g.drawText (s, Rectangle<float> (r.getX() + 14, y, r.getWidth() - 28, 14), juce::Justification::centredLeft);
        y += 16.5f;
    }
}

void Punch12Editor::drawDisplay (juce::Graphics& g)
{
    const bool playing = proc.playingNow.load();
    const int sg = proc.selGroup.load(), sp = proc.selPad.load();

    // ---- snapshot of project data
    int curPat[kGroups] {}, bars = 1, curScene = 0, songLen = 1, songAtCursor = 0, scenePats[kGroups] {};
    bool cells[16] {};
    float pv = 0, start = 0, end = 1;
    SamplePtr smp;
    {
        const juce::SpinLock::ScopedLockType sl (proc.lock);
        auto& P = proc.proj();
        for (int gr = 0; gr < kGroups; ++gr) curPat[gr] = P.curPat[gr];
        const auto& pt = P.pat[sg][P.curPat[sg]];
        bars = pt.bars;
        if (playing && proc.curTick[sg].load() >= 0 && mode != mSong) page = proc.curTick[sg].load() / kTicksPerBar;
        page = juce::jlimit (0, bars - 1, page);
        for (auto& n : pt.notes)
            if (n.pad == sp)
            {
                const int c = n.tick / kTicksPer16 - page * 16;
                if (c >= 0 && c < 16) cells[c] = true;
            }
        curScene = P.curScene;
        songLen = P.songLen;
        songCursor = juce::jlimit (0, songLen - 1, songCursor);
        songAtCursor = P.song[songCursor];
        for (int gr = 0; gr < kGroups; ++gr) scenePats[gr] = P.scene[curScene][gr];
        pv = P.params[sg][sp][selParam];
        start = P.params[sg][sp][pStart];
        end = P.params[sg][sp][pEnd];
        smp = P.samples[sg][sp];
    }

    // classic display layout, moved up into the taller screen; the step strip below is drawn unshifted
    g.saveState();
    g.addTransform (juce::AffineTransform::translation (0, kDispShift));

    // ---- group rows
    for (int gr = 0; gr < kGroups; ++gr)
    {
        const float y0 = 161.0f + gr * 27.0f;
        const bool sel = gr == sg;
        if (sel)
        {
            juce::Path flag;
            flag.addRectangle (18, y0 + 4, 10, 8);
            flag.addTriangle (28, y0 + 2, 28, y0 + 14, 34, y0 + 8);
            g.setColour (kOrange);
            g.fillPath (flag);
        }
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 3; ++c)
            {
                const float gl = glow[gr][padAtGrid (r, c)];
                g.setColour (kOrange.withAlpha (0.25f + 0.75f * gl));
                g.fillRect (Rectangle<float> (42.0f + c * 5.4f, y0 + r * 4.1f, 4.4f, 3.3f));
            }
        auto tile = tileRect (gr);
        if (sel)
        {
            g.setColour (kGroupCol[gr]);
            g.fillRect (tile);
            g.setColour (lbskin::tone (juce::Colours::white));
            g.fillRect (tile.reduced (2.0f).withTrimmedRight (5).withTrimmedBottom (5));
            g.setColour (kBlack);
        }
        else
        {
            g.setColour (kGroupCol[gr].withAlpha (0.35f));
            g.drawRect (tile, 1.0f);
            g.setColour (kGroupCol[gr].withAlpha (0.6f));
        }
        g.setFont (font (8.0f, true));
        g.drawText (kGroupName[gr], tile.reduced (2).withTrimmedRight (5).withTrimmedBottom (5).translated (0, 0.5f), juce::Justification::centred);
        g.setColour (sel ? lbskin::tone (0xffdddddd) : lbskin::tone (0xff777777));
        g.setFont (mono (8.5f));
        g.drawText ("P" + juce::String (curPat[gr] + 1).paddedLeft ('0', 2), Rectangle<float> (86, y0 + 2, 30, 12), juce::Justification::centredLeft);
    }

    // ---- readouts
    juce::String seg, info;
    const juce::String tag = erase ? "ERASE" : (proc.keysMode.load() && mode == mMain ? "KEYS" : modeTag (mode));
    const auto two = [] (int v) { return juce::String (v).paddedLeft ('0', 2); };
    switch (mode)
    {
        case mEdit:
            seg = formatParam (selParam, pv);
            info = kGroupName[sg] + " " + padLabel (sp) + "  " + paramName (selParam) + (editPage ? "  [PG2]" : "");
            break;
        case mTempo:
            if (proc.hostTempo.load()) { seg = juce::String (proc.displayBpm.load(), 1); info = "TEMPO FOLLOWS LIVE - SET IT IN LIVE"; }
            else { seg = juce::String (proc.param ("bpm"), 1); info = "BPM  (X KNOB, +/- 1, SHIFT 10)"; }
            break;
        case mLoop: seg = juce::String (bars); info = "GROUP " + kGroupName[sg] + " P" + two (curPat[sg] + 1) + " BARS (1-99)"; break;
        case mTiming: seg = juce::String (juce::roundToInt (proc.param ("swing") * 100)); info = "SWING   Y: METRONOME"; break;
        case mFx:
        {
            const int pn = proc.punch.load();
            seg = juce::String (juce::roundToInt (proc.param ("fxX") * 99));
            info = pn >= 0 ? juce::String (PunchFx::name (pn)) + "  " + juce::String (juce::roundToInt (proc.punchAmount.load() * 100)) + "%"
                           : juce::String ("HOLD PAD = PUNCH  XY = ") + MasterFx::typeName ((int) proc.param ("fxType"));
            break;
        }
        case mOutput:
        {
            const int f2 = (int) proc.param ("fx2Type") - 1;
            seg = juce::String (juce::roundToInt (proc.param ("comp") * 99));
            info = juce::String ("X COMP  Y FX2 ") + (f2 < 0 ? juce::String ("OFF") : juce::String (MasterFx::typeName (f2)))
                 + "  +/- FX1 " + MasterFx::typeName ((int) proc.param ("fxType"));
            break;
        }
        case mScene:
            seg = "S" + two (curScene + 1);
            info = "A" + two (scenePats[0] + 1) + " B" + two (scenePats[1] + 1) + " C" + two (scenePats[2] + 1) + " D" + two (scenePats[3] + 1) + "  COMMIT=SAVE";
            break;
        case mSong:
            seg = two (songCursor + 1);
            info = "POS " + two (songCursor + 1) + "/" + two (songLen) + " > SCENE " + two (songAtCursor + 1) + (proc.songMode.load() ? "  SONG ON" : "  ENTER=ON");
            if (playing && proc.songMode.load()) info = "PLAYING POS " + two (proc.songPos.load() + 1) + "/" + two (songLen);
            break;
        case mSample:
        {
            const int st = proc.samplerState.load();
            const double secs = proc.recSamples.load() / proc.getSr();
            seg = st == Punch12Processor::smpRecording ? juce::String (secs, 1) : (st == Punch12Processor::smpArmed ? juce::String ("---") : juce::String ("rdy"));
            info = juce::String (proc.samplerSource.load() == 0 ? "SRC INPUT" : "SRC RESAMPLE") + "  " + kGroupName[sg] + " " + padLabel (sp)
                 + (st == Punch12Processor::smpArmed ? "  WAITING FOR SOUND" : (st == Punch12Processor::smpRecording ? "  REC" : "  REC=ARM"));
            break;
        }
        case mSystem:
            seg = "Pr" + juce::String (proc.projIdx.load() + 1);
            info = "1-9 PROJECT  . BACKUP  0 RESTORE";
            break;
        case mFaderAssign:
        {
            const int t = proc.faderTarget.load();
            seg = "FAd";
            info = juce::String ("FADER > ") + (t == 0 ? "DJ FILTER" : paramName (t - 1)) + "  PICK A PAD";
            break;
        }
        default:
        {
            if (playing)
            {
                const int st = proc.curTick[sg].load() / kTicksPer16;
                seg = st >= 0 ? juce::String (st / 16 + 1) + "." + juce::String (st % 16 / 4 + 1) + "." + juce::String (st % 4 + 1) : juce::String ("---");
            }
            else seg = juce::String (juce::roundToInt (proc.displayBpm.load()));
            info = kGroupName[sg] + " P" + two (curPat[sg] + 1) + " " + padLabel (sp) + " " + (smp ? smp->name : juce::String ("--"));
            if (! playing) info = (proc.hostTempo.load() ? "LIVE " : "BPM ") + juce::String (juce::roundToInt (proc.displayBpm.load())) + "  " + info;
            if (proc.keysMode.load()) info += "  OCT " + juce::String (proc.octave.load() >= 0 ? "+" : "") + juce::String (proc.octave.load());
            break;
        }
    }
    if (shift && mode == mMain) info = "SHIFT  X: GAIN  Y: SWING  +/-: PAGE";
    if (proc.learnTarget.load() >= 0) info = "LEARN " + ccTargetName (proc.learnTarget.load()) + ": MOVE A CONTROL";
    else if (juce::Time::getMillisecondCounter() < flashUntil) info = flashText;

    if (mode == mMain && playing)
    {
        g.setColour (kOrange);
        g.drawRect (Rectangle<float> (150, 168, 24, 11), 0.8f);
        g.setFont (font (7.0f, true));
        g.drawText ("BAR", Rectangle<float> (150, 168, 24, 11), juce::Justification::centred);
    }
    draw7Seg (g, seg, 184, 165, 20, 38, 27);

    // project / voices / song indicators (top right)
    g.setFont (mono (8.0f));
    g.setColour (lbskin::tone (0xff9a9a9a));
    g.drawText ("PRJ " + juce::String (proc.projIdx.load() + 1), Rectangle<float> (300, 160, 50, 10), juce::Justification::centredLeft);
    g.drawText ("VOX " + juce::String (proc.voicesUsed.load() / 3), Rectangle<float> (300, 172, 50, 10), juce::Justification::centredLeft);
    if (proc.songMode.load())
    {
        g.setColour (kOrange);
        g.drawText ("SONG " + two (proc.songPos.load() + 1), Rectangle<float> (300, 184, 60, 10), juce::Justification::centredLeft);
    }
    // MIDI activity
    g.setColour (lbskin::tone (0xff3e8eff).withAlpha (0.2f + 0.8f * midiGlow));
    g.fillEllipse (300, 198, 5, 5);
    g.setColour (lbskin::tone (0xff777777));
    g.drawText ("MIDI", Rectangle<float> (308, 195, 30, 10), juce::Justification::centredLeft);

    // status row
    if (proc.recording.load() || proc.samplerState.load() == Punch12Processor::smpRecording)
    {
        g.setColour (lbskin::tone (0xffff2a10));
        g.fillEllipse (172, 219, 10, 10);
    }
    {
        juce::Path tri;
        tri.addTriangle (198, 218, 198, 230, 209, 224);
        g.setColour (playing ? lbskin::tone (juce::Colours::white) : lbskin::tone (0xff2a2a2a));
        g.fillPath (tri);
    }
    g.setColour (lbskin::tone (juce::Colours::white));
    g.setFont (font (12.0f, true));
    g.drawText ("FX", Rectangle<float> (286, 216, 22, 16), juce::Justification::centredLeft);
    g.setColour (lbskin::tone (0xffbbbbbb));
    g.setFont (font (8.0f));
    {
        const int f2 = (int) proc.param ("fx2Type") - 1;
        g.drawText (juce::String (MasterFx::typeName ((int) proc.param ("fxType"))) + (f2 >= 0 ? juce::String (">") + MasterFx::typeName (f2) : juce::String()),
                    Rectangle<float> (309, 219, 60, 12), juce::Justification::centredLeft);
    }
    g.setColour (proc.quantize.load() ? lbskin::tone (juce::Colours::white) : lbskin::tone (0xff2a2a2a));
    g.setFont (font (13.0f, true));
    g.drawText ("Q", Rectangle<float> (412, 216, 20, 16), juce::Justification::centred);
    if (shift)
    {
        g.setColour (kOrange);
        g.setFont (font (8.0f, true));
        g.drawText ("SHIFT", Rectangle<float> (355, 219, 40, 12), juce::Justification::centredLeft);
    }

    // tag + info
    g.setFont (font (8.0f, true));
    const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), tag) + 10.0f;
    g.setColour (erase ? lbskin::tone (0xffff2a10) : kOrange);
    g.fillRect (150.0f, 240.0f, tw, 12.0f);
    g.setColour (lbskin::tone (juce::Colours::white));
    g.drawText (tag, Rectangle<float> (150, 240, tw, 12), juce::Justification::centred);
    g.setFont (mono (9.0f));
    g.drawText (info, Rectangle<float> (156 + tw, 240, 318 - tw, 12), juce::Justification::centredLeft);

    // per-group activity columns
    for (int gr = 0; gr < kGroups; ++gr)
    {
        float m = 0;
        for (int p = 0; p < kPads; ++p) m = juce::jmax (m, glow[gr][p]);
        for (int k = 0; k < 4; ++k)
        {
            const bool lit = m > 0.15f + k * 0.2f;
            g.setColour (lit ? kGroupCol[gr] : kGroupCol[gr].withAlpha (0.18f));
            g.fillRect (444.0f + gr * 6.0f, 200.0f - k * 6.0f, 4.0f, 4.0f);
        }
    }
    g.restoreState(); // back to real screen coordinates

    // ---- big bottom strip: waveform / value bar / song / steps
    const auto wr = kStripR;
    if (mode == mSample || (mode == mEdit && editPage == 1))
    {
        g.setColour (lbskin::tone (0xff161616));
        g.fillRoundedRectangle (wr, 2.0f);
        if (smp != nullptr && ! smp->peaks.empty())
        {
            const float bw = wr.getWidth() / (float) smp->peaks.size();
            for (size_t i = 0; i < smp->peaks.size(); ++i)
            {
                const float x = wr.getX() + i * bw;
                const float fr = (float) i / (float) smp->peaks.size();
                const bool in = fr >= start && fr <= end;
                g.setColour (in ? lbskin::tone (0xff2fd3c3) : lbskin::tone (0xff2fd3c3).withAlpha (0.25f));
                const float h = juce::jmax (0.5f, smp->peaks[i] * (wr.getHeight() - 4) * 0.5f);
                g.fillRect (x, wr.getCentreY() - h, juce::jmax (0.8f, bw - 0.3f), h * 2);
            }
        }
        g.setColour (kOrange);
        g.fillRect (wr.getX() + start * wr.getWidth() - 0.7f, wr.getY(), 1.4f, wr.getHeight());
        g.fillRect (wr.getX() + end * wr.getWidth() - 0.7f, wr.getY(), 1.4f, wr.getHeight());
        if (mode == mSample)
        {
            const float lvl = juce::jlimit (0.0f, 1.0f, proc.inputPeak.load());
            g.setColour (lbskin::tone (0xff262626));
            g.fillRect (wr.getRight() + 6, wr.getY(), 5.0f, wr.getHeight());
            g.setColour (lvl > 0.9f ? lbskin::tone (0xffff2a10) : lbskin::tone (0xff2fd3c3));
            g.fillRect (wr.getRight() + 6, wr.getBottom() - wr.getHeight() * lvl, 5.0f, wr.getHeight() * lvl);
        }
    }
    else if (mode == mEdit || mode == mFx || mode == mOutput || mode == mTiming || mode == mSystem)
    {
        const float v = knobNorm (cKnobX);
        const auto bar = wr.withSizeKeepingCentre (wr.getWidth(), 10.0f);
        g.setColour (lbskin::tone (0xff262626));
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (mode == mEdit ? kGroupCol[sg] : kOrange);
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (6.0f, bar.getWidth() * v)), 3.0f);
    }
    else if (mode == mSong)
    {
        const int first = juce::jmax (0, songCursor - 7);
        g.setFont (mono (10.0f));
        for (int i = 0; i < 16 && first + i < songLen; ++i)
        {
            const auto r = stepRect (i);
            const bool cur = first + i == songCursor;
            const bool playingPos = playing && proc.songMode.load() && first + i == proc.songPos.load();
            g.setColour (cur ? kOrange : lbskin::tone (0xff2a2a2a));
            g.fillRoundedRectangle (r, 2.0f);
            if (playingPos) { g.setColour (lbskin::tone (juce::Colours::white)); g.drawRoundedRectangle (r, 2.0f, 1.2f); }
            juce::SpinLock::ScopedLockType sl (proc.lock);
            g.setColour (cur ? kBlack : lbskin::tone (0xffbbbbbb));
            g.drawText ("S" + juce::String (proc.proj().song[first + i] + 1), r, juce::Justification::centred);
        }
    }
    else
    {
        const int cur = proc.curTick[sg].load() / kTicksPer16;
        for (int i = 0; i < 16; ++i)
        {
            const int s = page * 16 + i;
            const auto r = stepRect (i);
            g.setColour (i % 4 == 0 ? lbskin::tone (0xff343434) : lbskin::tone (0xff242424));
            g.fillRoundedRectangle (r, 2.0f);
            if (cells[i])
            {
                g.setColour (kGroupCol[sg]);
                g.fillRoundedRectangle (r.reduced (2.0f), 2.0f);
            }
            if (playing && s == cur)
            {
                g.setColour (lbskin::tone (juce::Colours::white));
                g.drawRoundedRectangle (r, 2.0f, 1.4f);
            }
        }
        g.setColour (lbskin::tone (0xff8a8a8a));
        g.setFont (font (8.0f));
        g.drawText ("BAR " + juce::String (page + 1) + "/" + juce::String (bars), Rectangle<float> (wr.getRight() - 60, wr.getY() - 12, 60, 10), juce::Justification::centredRight);
    }
}

void Punch12Editor::drawControls (juce::Graphics& g)
{
    const int sg = proc.selGroup.load();
    g.setColour (kInk);
    g.setFont (font (7.0f));
    g.drawText ("VOLUME", Rectangle<float> (14, 288, 60, 9), juce::Justification::centred);
    g.drawText ("BPM", Rectangle<float> (351, 288, 40, 9), juce::Justification::centred);
    g.drawText ("METRONOME", Rectangle<float> (406, 288, 60, 9), juce::Justification::centred);
    g.setColour (lbskin::tone (0xff4a4a4a));
    g.drawLine (239, 302, 239, 293, 0.7f);
    g.drawLine (239, 293, 356, 293, 0.7f);
    g.drawLine (391, 293, 404, 293, 0.7f);
    g.setColour (kOrange);
    g.drawLine (345, 313, 345, 352, 0.7f);
    g.drawLine (345, 352, 365, 352, 0.7f);
    g.drawLine (345, 313, 352, 313, 0.7f);
    g.setColour (lbskin::tone (0xff4a4a4a));
    g.drawLine (462, 313, 462, 352, 0.7f);
    g.drawLine (462, 352, 442, 352, 0.7f);
    g.drawLine (462, 313, 455, 313, 0.7f);
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.setFont (font (6.5f));
        g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, 340, 333));
        g.setColour (kOrange);
        g.drawText ("GAIN", Rectangle<float> (320, 329, 40, 8), juce::Justification::centred);
    }
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.setFont (font (6.5f));
        g.addTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi, 467, 333));
        g.setColour (kInk);
        g.drawText ("SWING", Rectangle<float> (447, 329, 40, 8), juce::Justification::centred);
    }

    drawKnob (g, kVolC, 21, juce::Colour (0xff1d3343), juce::Colour (0xff2c5a70), knobNorm (cVolume));
    drawKnob (g, kXC, 21, kOrange, lbskin::tone (0xffe14a12), knobNorm (cKnobX));
    drawKnob (g, kYC, 20, lbskin::tone (0xff1d1d1d), lbskin::tone (0xff111111), knobNorm (cKnobY));
    g.setColour (kOrange); g.fillRect (366.0f, 354.0f, 10.0f, 9.0f);
    g.setColour (kBlack); g.fillRect (431.0f, 354.0f, 10.0f, 9.0f);
    g.setColour (lbskin::tone (juce::Colours::white)); g.setFont (font (6.5f, true));
    g.drawText ("X", Rectangle<float> (366, 354, 10, 9), juce::Justification::centred);
    g.drawText ("Y", Rectangle<float> (431, 354, 10, 9), juce::Justification::centred);

    const Colour lt (0xff1d3343), ltT (0xffcfe9f3);      // Loopblade: dark glass caps, light writing
    const Colour w = lbskin::tone (juce::Colours::white);
    drawPair (g, 88, 303, "SOUND", "EDIT", kBlack, mode == mEdit && editPage == 0 ? kOrange : w, lt, mode == mEdit && editPage == 1 ? kOrange : ltT, cSound);
    drawPair (g, 153, 303, "MAIN", "COMMIT", kBlack, (mode == mScene || mode == mSong) ? kOrange : w, kOrange, w, cMain);
    drawPair (g, 218, 303, "TEMPO", "LOOP", kBlack, mode == mTempo ? kOrange : w, lbskin::tone (0xff5b8fb8), mode == mLoop ? kOrange : w, cTempo);
    drawPair (g, 348, 368, "SAMPLE", "CHOP", kOrange, mode == mSample ? kBlack : w, lt, ltT, cSample);
    drawPair (g, 413, 368, "TIMING", "CORRECT", kBlack, mode == mTiming ? kOrange : w, lt, ltT, cTiming);
    drawPair (g, 348, 433, "FX", "OUTPUT", kBlack, mode == mFx ? kOrange : w, lt, mode == mOutput ? kOrange : ltT, cFx);
    drawPair (g, 413, 433, "ERASE", "SYSTEM", erase ? lbskin::tone (0xffff3a1a) : lt, erase ? w : ltT, lt, mode == mSystem ? kOrange : ltT, cErase);

    const int ft = proc.faderTarget.load();
    for (int r = 0; r < 4; ++r)
    {
        const float ly = rowY[r] - 11.0f;
        drawLed (g, 98, ly, r == sg);
        for (int c = 0; c < 3; ++c)
        {
            const int pad = padAtGrid (r, c);
            const int prm = paramForPad (pad, 0);
            const float x = colX[c + 1];
            const bool lit = (mode == mEdit && paramForPad (pad, editPage) == selParam)
                          || ((mode == mFaderAssign || ft > 0) && ft - 1 == prm && mode != mEdit);
            drawLed (g, x + 9, ly, lit);
            g.setColour (kInk);
            g.setFont (font (6.8f));
            g.drawText (juce::CharPointer_UTF8 (kShortParam[prm]), Rectangle<float> (x + 15, ly - 4.5f, 36, 9), juce::Justification::centredLeft);
            if (prm == pSend)
            {
                juce::Path a;
                a.startNewSubPath (x + 15.5f, ly); a.lineTo (x + 21.5f, ly);
                a.startNewSubPath (x + 19.0f, ly - 2.2f); a.lineTo (x + 21.5f, ly); a.lineTo (x + 19.0f, ly + 2.2f);
                g.strokePath (a, juce::PathStrokeType (0.8f));
            }
        }
    }

    for (int r = 0; r < 4; ++r)
    {
        const Rectangle<float> gr (colX[0], rowY[r], padW, padH);
        const bool sel = r == sg;
        drawPad (g, gr, kGroupName[r], true, pressed.id == cGroup0 + r,
                 sel ? kOrange : kLightKey, sel ? lbskin::tone (0xff5a5a58) : lbskin::tone (0xffa3a3a0));
        {
            const float ox = gr.getX() + 9.5f, oy = gr.getY() + 26.0f + (pressed.id == cGroup0 + r ? 1.4f : 0.0f);
            juce::Path ic;
            switch (r)
            {
                case 0:
                    for (int k = 0; k < 3; ++k)
                    {
                        const float a = k * juce::MathConstants<float>::pi / 3.0f;
                        ic.startNewSubPath (ox - 3.2f * std::cos (a), oy - 3.2f * std::sin (a));
                        ic.lineTo (ox + 3.2f * std::cos (a), oy + 3.2f * std::sin (a));
                    }
                    break;
                case 1:
                    ic.startNewSubPath (ox + 3.5f, oy - 3.5f); ic.lineTo (ox + 3.5f, oy + 1.0f); ic.lineTo (ox - 3.5f, oy + 1.0f);
                    ic.startNewSubPath (ox - 1.5f, oy - 1.0f); ic.lineTo (ox - 3.5f, oy + 1.0f); ic.lineTo (ox - 1.5f, oy + 3.0f);
                    break;
                case 2:
                    ic.startNewSubPath (ox, oy + 3.5f); ic.lineTo (ox, oy - 3.0f);
                    ic.startNewSubPath (ox - 2.8f, oy - 0.5f); ic.lineTo (ox, oy - 3.3f); ic.lineTo (ox + 2.8f, oy - 0.5f);
                    ic.startNewSubPath (ox - 3.2f, oy + 3.8f); ic.lineTo (ox + 3.2f, oy + 3.8f);
                    break;
                default:
                    ic.startNewSubPath (ox, oy - 3.5f); ic.lineTo (ox, oy + 2.5f);
                    ic.startNewSubPath (ox - 2.8f, oy); ic.lineTo (ox, oy + 2.8f); ic.lineTo (ox + 2.8f, oy);
                    ic.startNewSubPath (ox - 3.2f, oy + 4.2f); ic.lineTo (ox + 3.2f, oy + 4.2f);
                    break;
            }
            g.setColour (sel ? lbskin::tone (0xff5a5a58) : lbskin::tone (0xffa3a3a0));
            g.strokePath (ic, juce::PathStrokeType (0.9f));
        }

        for (int c = 0; c < 3; ++c)
        {
            const int pad = padAtGrid (r, c);
            const bool down = pressed.id == cPad0 + pad;
            const Rectangle<float> pr (colX[c + 1], rowY[r], padW, padH);
            drawPad (g, pr, padLabel (pad), false, down);
            const float gl = glow[sg][pad];
            if (gl > 0.05f)
            {
                g.setColour (kGroupCol[sg].withAlpha (gl * 0.35f));
                g.fillRoundedRectangle (pr.reduced (2).translated (0, down ? 1.4f : 0.0f), 3.0f);
            }
            if (mode == mFx && proc.punch.load() == pad)
            {
                g.setColour (kOrange.withAlpha (0.3f + 0.4f * proc.punchAmount.load()));
                g.fillRoundedRectangle (pr.reduced (2).translated (0, 1.4f), 3.0f);
            }
            if (pad == proc.selPad.load() && (mode == mEdit || mode == mSample))
            {
                g.setColour (kGroupCol[sg]);
                g.drawRoundedRectangle (pr.reduced (1.5f).translated (0, down ? 1.4f : 0.0f), 3.5f, 1.2f);
            }
        }
    }

    drawPad (g, { rightX[0], rowY[2], padW, padH }, {}, true, pressed.id == cMinus);
    drawPad (g, { rightX[1], rowY[2], padW, padH }, {}, true, pressed.id == cPlus);
    g.setColour (kInk);
    {
        const float yo = rowY[2] + 21;
        g.fillRect (rightX[0] + 15.0f, yo + (pressed.id == cMinus ? 1.4f : 0.0f), 13.0f, 1.6f);
        const float xo = rightX[1] + 21.5f;
        const float yp = yo + (pressed.id == cPlus ? 1.4f : 0.0f);
        g.fillRect (xo - 6.5f, yp, 13.0f, 1.6f);
        g.fillRect (xo - 0.8f, yp - 5.7f, 1.6f, 13.0f);
    }
    drawLed (g, 358, rowY[3] - 11, proc.recording.load() || proc.samplerState.load() == Punch12Processor::smpRecording);
    const bool beat = proc.playingNow.load() && (proc.curTick[sg].load() / kTicksPer16) % 4 == 0;
    drawLed (g, 372, rowY[3] - 11, beat);
    const bool recLit = proc.recording.load() || proc.samplerState.load() != Punch12Processor::smpIdle;
    drawPad (g, { rightX[0], rowY[3], padW, padH }, mode == mSample ? "SAMPLE" : "RECORD", false, pressed.id == cRecord,
             recLit ? lbskin::tone (0xffff3f0a) : kOrange, w);
    drawPad (g, { rightX[1], rowY[3], padW, padH }, "PLAY", false, pressed.id == cPlay,
             proc.playingNow.load() ? lbskin::tone (0xff8a8a88) : kGreyKey, lbskin::tone (0xffeeeeee));

    drawCap (g, { 22, 378, 44, 18 }, "KEYS", kBlack, proc.keysMode.load() ? kOrange : w, pressed.id == cKeys);
    drawCap (g, { 22, 421, 44, 18 }, "FADER", kBlack, mode == mFaderAssign ? kOrange : w, pressed.id == cFaderBtn);
    drawCap (g, { 22, 589, 44, 16 }, "SHIFT", shift ? kOrange : lt, shift ? w : ltT, pressed.id == cShift || shift);
    g.setColour (lbskin::tone (0xff6a6a68));
    g.setFont (font (6.0f));
    g.drawText (ft == 0 ? juce::String ("DJ FILTER") : juce::String (paramName (ft - 1)), Rectangle<float> (10, 442, 68, 8), juce::Justification::centred);

    // RANDOM / UNDO / REDO on the name plate
    drawCap (g, kRandomR, "RANDOM", kOrange, w, pressed.id == cRandom);
    drawCap (g, kUndoR, "UNDO", lbskin::tone (0xff3a3a3a), proc.undoDepth() > 0 ? w : lbskin::tone (0xff8a8a8a), pressed.id == cUndo);
    drawCap (g, kRedoR, "REDO", lbskin::tone (0xff3a3a3a), proc.redoDepth() > 0 ? w : lbskin::tone (0xff8a8a8a), pressed.id == cRedo);
    drawCap (g, kHelpR, "?", lt, ltT, showHelp);
    drawCap (g, kClearR, "CLEAR", lbskin::tone (0xff3a3a3a), w, pressed.id == cClear);
    g.setColour (lbskin::tone (0xff8a8a86));
    g.setFont (font (6.5f));
    if (proc.library != nullptr)
        g.drawText (proc.library->isReady() ? "SAMPLE LIBRARY  " + juce::String (proc.library->size()) : juce::String ("SCANNING LIBRARY..."),
                    Rectangle<float> (236, 56, 222, 12), juce::Justification::centredRight);

    // swap icons on the 12 sound pads
    for (int r = 0; r < 4; ++r)
        for (int c = 1; c < 4; ++c)
        {
            const int pad = padAtGrid (r, c - 1);
            auto ir = swapIconRect (colX[c], rowY[r]);
            if (pressed.id == cPad0 + pad || pressed.id == cSwap0 + pad) ir = ir.translated (0, 1.4f);
            const bool hot = pressed.id == cSwap0 + pad;
            const auto ctr = ir.getCentre();
            const float rad = 3.6f;
            juce::Path arc;
            arc.addCentredArc (ctr.x, ctr.y, rad, rad, 0.0f, 0.5f, 5.3f, true);
            g.setColour (hot ? kOrange : lbskin::tone (0xff8c8c88));
            g.strokePath (arc, juce::PathStrokeType (1.0f));
            const float ax = ctr.x + rad * std::sin (0.5f), ay = ctr.y - rad * std::cos (0.5f);
            juce::Path head;
            head.addTriangle (ax - 0.4f, ay - 2.2f, ax + 2.2f, ay + 0.2f, ax - 1.4f, ay + 1.6f);
            g.fillPath (head);
        }

    g.setColour (lbskin::tone (0xff2b2b2b));
    g.fillRoundedRectangle (42.0f, faderTop - 4, 4.0f, faderBot - faderTop + 8, 2.0f);
    g.setColour (lbskin::tone (0xff8f8f8c));
    g.drawLine (36, (faderTop + faderBot) * 0.5f, 40, (faderTop + faderBot) * 0.5f, 0.7f);
    const float fy = faderBot - knobNorm (cFader) * (faderBot - faderTop);
    const Rectangle<float> hnd (33, fy - 8, 22, 16);
    g.setColour (lbskin::tone (0x55000000));
    g.fillRoundedRectangle (hnd.translated (0.5f, 2.0f), 3.0f);
    g.setGradientFill (juce::ColourGradient (lbskin::tone (0xffb5b5b2), 0, hnd.getY(), lbskin::tone (0xff7d7d7a), 0, hnd.getBottom(), false));
    g.fillRoundedRectangle (hnd, 3.0f);
    g.setColour (lbskin::tone (0xff5c5c5a));
    g.drawLine (hnd.getX() + 4, fy, hnd.getRight() - 4, fy, 1.0f);
}
