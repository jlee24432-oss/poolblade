#include "Processor.h"
using namespace juce;

String targetName (int t)
{
    if (t < 0) return {};
    if (t < kNumParams) return pname (t);
    static const char* n[] = { "ONE CLICK", "Undo", "A / B", "Selected band freq", "Selected band gain", "Selected band Q", "Select band (encoder)" };
    return n[t - kNumParams];
}

AudioProcessorValueTreeState::ParameterLayout TrivetProcessor::layout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    for (int i = 0; i < kNumParams; ++i)
    {
        const auto& d = pdef (i); const ParameterID id { pid (i), 1 };
        if (d.type == 'B') l.add (std::make_unique<AudioParameterBool> (id, pname (i), d.def > 0.5f));
        else if (d.type == 'C') l.add (std::make_unique<AudioParameterChoice> (id, pname (i), pchoices (i), (int) d.def));
        else
        {
            NormalisableRange<float> r (d.lo, d.hi); const String u (d.unit);
            if (d.centre > d.lo && (d.lo > 0 || d.centre > 0)) { if (d.hi / std::max (d.lo, 0.001f) > 100 && d.lo > 0) { const float lo = d.lo, hi = d.hi;
                    r = NormalisableRange<float> (lo, hi, [] (float a, float b, float x) { return a * std::pow (b / a, x); }, [] (float a, float b, float x) { return std::log (jmax (a, x) / a) / std::log (b / a); }, [] (float a, float b, float x) { return jlimit (a, b, x); }); }
                else r.setSkewForCentre (d.centre); }
            l.add (std::make_unique<AudioParameterFloat> (id, pname (i), r, defaultValue (i), AudioParameterFloatAttributes().withLabel (u).withStringFromValueFunction ([] (float v, int) { return std::abs (v) >= 100 ? String (roundToInt (v)) : String (v, std::abs (v) < 1 ? 2 : 1); })
                .withAutomatable (i != gp (gAmount))));
        }
    }
    return l;
}

TrivetProcessor::TrivetProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true).withInput ("Sidechain", AudioChannelSet::stereo(), true).withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", layout())
{
    for (int p = 0; p < kNumParams; ++p) { raw[p] = apvts.getRawParameterValue (pid (p)); par[p] = apvts.getParameter (pid (p)); }
    for (auto& a : pending) a = -1.f; for (auto& a : actions) a = 0; for (auto& a : grHist) a = 0; for (auto& a : lvHist) a = -100;
    if (! loadDefaultMap()) miniLabMap();
    snapshot (slot[0]); slot[1] = slot[0];
    startTimerHz (40);
}
TrivetProcessor::~TrivetProcessor() { stopTimer(); if (worker) worker->stopThread (20000); }

bool TrivetProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto o = l.getMainOutputChannelSet();
    if (o != AudioChannelSet::mono() && o != AudioChannelSet::stereo()) return false;
    if (l.getMainInputChannelSet() != o) return false;
    if (l.inputBuses.size() > 1) { const auto& s = l.inputBuses.getReference (1); if (! s.isDisabled() && s != AudioChannelSet::mono() && s != AudioChannelSet::stereo()) return false; }
    return true;
}

void TrivetProcessor::prepareToPlay (double s, int)
{
    sr = s; float v[kNumParams]; for (int i = 0; i < kNumParams; ++i) v[i] = val (i);
    engine.prepare (sr, v); setLatencySamples (engine.total);
    cap = capIdle; capLen = (int) (capMax * sr); for (auto* b : { &capL, &capR, &capKL, &capKR }) b->assign ((size_t) capLen, 0.f); capPos = 0;
    chkFade = 1; chkLast = check; zl.assign (Engine::kMax, 0.f); zr = zl; prepared = true;
}

void TrivetProcessor::checkConfig()
{
    if (! prepared) return;
    const int lat = roundToInt (val (gp (gLat))), os = lat == 0 ? 0 : roundToInt (val (gp (gOS)));
    if (lat == engine.latMode && os == engine.osMode && (roundToInt (val (gp (gOrder))) == 0 ? engine.spec.latency() : 0) == engine.keyD[0].d) return;
    suspendProcessing (true);
    { const ScopedLock sl (getCallbackLock()); float v[kNumParams]; for (int i = 0; i < kNumParams; ++i) v[i] = val (i); engine.prepare (sr, v); }
    suspendProcessing (false);
    setLatencySamples (engine.total); ++uiRev;
}

void TrivetProcessor::processBlock (AudioBuffer<float>& b, MidiBuffer& midi)
{
    ScopedNoDenormals nd; ++blockCount;
    for (auto m : midi) handleMidi (m.getMessage());
    midi.clear();
    const int n = b.getNumSamples(); if (n == 0) return;
    auto mainB = getBusBuffer (b, true, 0); const int ch = mainB.getNumChannels(); if (ch == 0) return;
    const float* k0 = nullptr; const float* k1 = nullptr;
    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled()) { auto kb = getBusBuffer (b, true, 1); if (kb.getNumChannels() > 0) { k0 = kb.getReadPointer (0); k1 = kb.getReadPointer (jmin (1, kb.getNumChannels() - 1)); } }
    double bpm = 120; if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) if (auto t = pos->getBpm()) bpm = jlimit (20.0, 400.0, *t);
    float v[kNumParams]; for (int i = 0; i < kNumParams; ++i) v[i] = val (i);
    float* L = mainB.getWritePointer (0); float* Rw = ch > 1 ? mainB.getWritePointer (1) : nullptr; float kpk = 0;
    for (int s = 0; s < n; s += Engine::kMax)
    {
        const int m = jmin ((int) Engine::kMax, n - s); float* l = L + s; float* r = Rw ? Rw + s : zr.data(); if (! Rw) std::copy (l, l + m, r);
        pre.push (l, r, m); if (k0) { keyRing.push (k0 + s, k1 + s, m); kpk = jmax (kpk, FloatVectorOperations::findMaximum (k0 + s, m)); }
        // ---- capture for the one-click / match
        int c = cap.load();
        if (c == capArmed || c == capRec)
        {
            const float g = (float) dbToLin (v[gp (gIn)]); float pk = 0; for (int i = 0; i < m; ++i) pk = jmax (pk, std::abs (l[i]), k0 && capKind == kindReference ? std::abs (k0[s + i]) : 0.f);
            if (c == capArmed && pk * g > 0.0015f) { cap = capRec; c = capRec; }
            if (c == capRec) { int p = capPos.load(); for (int i = 0; i < m && p < capLen; ++i, ++p) { capL[(size_t) p] = l[i] * g; capR[(size_t) p] = r[i] * g; capKL[(size_t) p] = k0 ? k0[s + i] : 0; capKR[(size_t) p] = k0 ? k1[s + i] : 0; } capPos = p; }
        }
        engine.chunk (v, bpm, l, r, k0 ? k0 + s : nullptr, k0 ? k1 + s : nullptr, m);
        if (! Rw) for (int i = 0; i < m; ++i) l[i] = 0.5f * (l[i] + r[i]);
        post.push (l, r, m);
        const int hp = histPos.load(); grHist[hp] = engine.comp.grDb.load(); lvHist[hp] = engine.comp.inDb.load(); histPos = (hp + 1) & 1023;
    }
    keyActive = kpk > 0.001f; { float pk = 0; for (int c = 0; c < ch; ++c) pk = jmax (pk, mainB.getMagnitude (c, 0, n)); if (pk > outPeak.load()) outPeak = pk; }
    if (! isNonRealtime()) runCheck (L, Rw, n);
    for (int c = 2; c < b.getNumChannels(); ++c) if (c >= getMainBusNumOutputChannels()) b.clear (c, 0, n);
}

// ================================================================ parameters, A/B, undo
void TrivetProcessor::setNorm (int p, float n) { par[p]->beginChangeGesture(); par[p]->setValueNotifyingHost (jlimit (0.f, 1.f, n)); par[p]->endChangeGesture(); }
void TrivetProcessor::set (int p, float plain) { const float n = par[p]->convertTo0to1 (plain); if (std::abs (n - par[p]->getValue()) > 1e-6f) setNorm (p, n); }
void TrivetProcessor::snapshot (std::vector<float>& s) const { s.resize (kNumParams); for (int i = 0; i < kNumParams; ++i) s[(size_t) i] = val (i); }
static bool inSnapshot (int i) { const int g = i - kGlobal0; return g != gBypass && g != gLat && g != gOS; }
void TrivetProcessor::recall (const std::vector<float>& s) { if (s.size() != kNumParams) return; for (int i = 0; i < kNumParams; ++i) if (inSnapshot (i)) set (i, s[(size_t) i]); lastAmount = val (gp (gAmount)); ++uiRev; }
void TrivetProcessor::swapAB() { snapshot (slot[ab]); ab ^= 1; recall (slot[ab]); }
void TrivetProcessor::copyAB() { snapshot (slot[ab]); slot[ab ^ 1] = slot[ab]; ++uiRev; }
void TrivetProcessor::pushUndo() { std::vector<float> s; snapshot (s); redoStack.clear(); undoStack.push_back ({ s, planApplied }); if (undoStack.size() > 30) undoStack.erase (undoStack.begin()); }
void TrivetProcessor::undo() { if (undoStack.empty()) return; std::vector<float> now; snapshot (now); redoStack.push_back ({ now, planApplied }); auto u = undoStack.back(); undoStack.pop_back(); recall (u.s); planApplied = u.planOn && plan.valid; message = planApplied ? plan.summary : "Undone."; ++uiRev; }
void TrivetProcessor::redo() { if (redoStack.empty()) return; std::vector<float> now; snapshot (now); undoStack.push_back ({ now, planApplied }); auto u = redoStack.back(); redoStack.pop_back(); recall (u.s); planApplied = u.planOn && plan.valid; message = planApplied ? plan.summary : "Redone."; ++uiRev; }
void TrivetProcessor::undoPlan() { if (! planApplied || planBefore.size() != kNumParams) { message = "There is no one-click result to undo."; ++uiRev; return; } pushUndo(); recall (planBefore); planApplied = false; message = "One-click undone. Redo it with the undo button."; ++uiRev; }

// ================================================================ CHECK listening modes
StringArray TrivetProcessor::checkNames() { return { "Off", "Mono", "Phone speaker", "Laptop", "Car", "Club", "Sides only", "Selected EQ band only" }; }
void TrivetProcessor::runCheck (float* l, float* r, int n)
{
    const int m = check.load();
    if (m != chkLast) { chkLast = m; chkFade = 0; for (auto& a : chkSt) for (auto& c : a) for (auto& q : c) q.reset(); }
    if (m == chkOff) { if (chkFade < 1) for (int i = 0; i < n; ++i) { l[i] *= chkFade; if (r) r[i] *= chkFade; chkFade = jmin (1.f, chkFade + (float) (1.0 / (0.02 * sr))); } return; }
    int k = 0; auto F = [&] (int s, double f, double g, double q, int slope = 3) { designBand (chkSec[k++], s, f, g, q, slope, sr); };
    switch (m)
    {
        case chkPhone:  F (sLowCut, 480, 0, 0.7); F (sHighCut, 9000, 0, 0.7, 1); F (sBell, 2600, 4, 1.1); break;
        case chkLaptop: F (sLowCut, 190, 0, 0.7); F (sBell, 900, 2, 1); F (sHighCut, 14000, 0, 0.7, 1); break;
        case chkCar:    F (sBell, 85, 6, 1.2); F (sBell, 400, -2.5, 0.8); F (sHighShelf, 9000, -4, 0.7); break;
        case chkClub:   F (sLowShelf, 90, 5, 0.7); F (sBell, 2500, -2, 0.8); F (sHighShelf, 10000, -3, 0.7); break;
        case chkBand:   { const int bd = selBand; const double f = jlimit (30.0, 18000.0, (double) val (bp (bd, bFreq)) * std::pow (2.0, val (gp (gShift)) / 12)); const double w = std::pow (2.0, jlimit (0.15, 1.0, 0.7 / jmax (0.2f, val (bp (bd, bQ))))); const int sh = roundToInt (val (bp (bd, bShape)));
                          if (sh == sLowShelf || sh == sLowCut) F (sHighCut, f, 0, 0.7); else if (sh == sHighShelf || sh == sHighCut) F (sLowCut, f, 0, 0.7); else { F (sLowCut, f / w, 0, 0.7); F (sHighCut, jmin (19000.0, f * w), 0, 0.7); } break; }
        default: break;
    }
    const float up = (float) (1.0 / (0.02 * sr)), trim = m == chkCar || m == chkClub ? 0.63f : 1.f;       // headroom for the boosts
    for (int i = 0; i < n; ++i)
    {
        double x = l[i], y = r ? r[i] : x;
        if (m == chkMono || m == chkPhone) x = y = 0.5 * (x + y); else if (m == chkSides) { const double s = 0.5 * (x - y); x = s; y = -s; }
        for (int a = 0; a < k; ++a) for (int c = 0; c < chkSec[a].n; ++c) { x = chkSt[a][0][c].run (chkSec[a].c[c], x); y = chkSt[a][1][c].run (chkSec[a].c[c], y); }
        chkFade = jmin (1.f, chkFade + up); l[i] = (float) x * chkFade * trim; if (r) r[i] = (float) y * chkFade * trim;
        if (! std::isfinite (l[i]) || (r && ! std::isfinite (r[i]))) { l[i] = 0; if (r) r[i] = 0; for (auto& q : chkSt) for (auto& c : q) for (auto& z : c) z.reset(); }
    }
}

// ================================================================ ease of use
bool TrivetProcessor::locked (int i) const
{
    const int b = locks.load(), g = i - kGlobal0; if (b == 0) return false;
    if (i < kGlobal0 || (g >= gEqOn && g <= gDrive)) return b & 1;
    if (g >= cOn && g <= mRel) return b & 2;
    return g >= rOn && (b & 4);
}
struct QuickBand { int shape; float f, q; };
static const QuickBand kQuick[3] = { { sLowShelf, 120, 0.7f }, { sBell, 3200, 0.7f }, { sHighShelf, 11000, 0.7f } };
static int quickBand (const TrivetProcessor& p, int k) { for (int b = 0; b < kBands; ++b) if (p.val (bp (b, bOn)) > 0.5f && roundToInt (p.val (bp (b, bShape))) == kQuick[k].shape && roundToInt (p.val (bp (b, bMode))) == 0 && std::abs (p.val (bp (b, bFreq)) / kQuick[k].f - 1) < 0.01f) return b; return -1; }
float TrivetProcessor::quickGet (int k) const
{
    if (k < 3) { const int b = quickBand (*this, k); return b < 0 ? 0.f : jlimit (-1.f, 1.f, val (bp (b, bGain)) / 9); }
    if (k == 3) return val (gp (cOn)) < 0.5f ? 0.f : jlimit (0.f, 1.f, val (gp (cRange)) / 18);
    return val (gp (rOn)) < 0.5f ? 0.f : jlimit (0.f, 1.f, val (gp (rMix)) / 50);
}
void TrivetProcessor::quickSet (int k, float v)
{
    if (k < 3) { int b = quickBand (*this, k); if (b < 0) { if (std::abs (v) < 0.005f) return; b = addBand (kQuick[k].shape, kQuick[k].f, 0, kQuick[k].q); } if (b < 0) { message = "All 16 EQ bands are in use. Remove one first."; ++uiRev; return; } set (bp (b, bGain), v * 9); set (gp (gEqOn), 1); return; }
    const bool on = v > 0.005f;
    if (k == 3) { if (on) { set (gp (cAuto), 1); set (gp (cAutoMk), 1); set (gp (cRatio), 1.5f + 4.5f * v); set (gp (cRange), v * 18); } set (gp (cOn), on ? 1.f : 0.f); return; }
    if (on) set (gp (rMix), v * 50); set (gp (rOn), on ? 1.f : 0.f);
}
StringArray TrivetProcessor::presetNames() { return { "Start clean", "Vocal: clear and present", "Drums: punch", "Bass: tight and even", "Synth / pad: wide and smooth", "Guitar / keys: cut the mud", "Parallel squash", "Big dreamy space", "Mix bus: light glue" }; }
void TrivetProcessor::applyPreset (int n)
{
    pushUndo(); for (int i = 0; i < kNumParams; ++i) if (planTouches (i) || (i - kGlobal0 >= cOn)) set (i, defaultValue (i)); planApplied = false;
    auto G = [this] (int g, double v) { set (gp (g), (float) v); }; auto B = [this] (int s, double f, double g, double q) { addBand (s, (float) f, (float) g, (float) q); };
    auto comp = [&] (int style, double ratio, double atk, double rel, double range) { G (cOn, 1); G (cStyle, style); G (cAuto, 1); G (cAutoMk, 1); G (cRatio, ratio); G (cAtk, atk); G (cRel, rel); G (cRange, range); };
    auto verb = [&] (double size, double decay, double pre, double mix, double duck) { G (rOn, 1); G (rSize, size); G (rDecay, decay); G (rPre, pre); G (rMix, mix); G (rDuck, duck); G (rLC, 180); G (rHC, 9000); };
    switch (n)
    {
        case 1: B (sLowCut, 85, 0, 0.7); B (sBell, 300, -2, 1); B (sBell, 3500, 2, 0.8); B (sHighShelf, 11000, 1.5, 0.7); comp (4, 3, 6, 110, 8); verb (45, 1.5, 35, 10, 4); break;
        case 2: B (sLowShelf, 70, 2, 0.7); B (sBell, 380, -2.5, 1); B (sBell, 4500, 1.5, 0.8); comp (2, 4, 18, 90, 8); G (cMix, 70); break;
        case 3: B (sLowCut, 28, 0, 0.7); B (sBell, 250, -2, 1); B (sBell, 800, 1.5, 0.9); comp (0, 4, 15, 140, 9); break;
        case 4: B (sLowCut, 60, 0, 0.7); B (sBell, 350, -1.5, 0.8); B (sHighShelf, 9000, 1.5, 0.7); verb (70, 3.2, 20, 18, 3); G (rWidth, 120); break;
        case 5: B (sLowCut, 80, 0, 0.7); B (sBell, 320, -3, 0.9); B (sBell, 2800, 1.5, 0.8); comp (6, 2.5, 20, 150, 5); break;
        case 6: comp (2, 10, 2, 60, 24); G (cMix, 35); break;
        case 7: B (sLowCut, 120, 0, 0.7); verb (95, 7, 40, 38, 6); G (rDist, 70); G (rWidth, 130); break;
        case 8: B (sLowCut, 24, 0, 0.7); B (sHighShelf, 10000, 0.8, 0.7); comp (1, 2, 30, 200, 3); break;
        default: break;
    }
    message = n == 0 ? "Everything is back to neutral." : "Preset: " + presetNames()[n] + ". A starting point: the threshold follows your level automatically."; ++uiRev;
}
int TrivetProcessor::freeBand() const { for (int b = 0; b < kBands; ++b) if (val (bp (b, bOn)) < 0.5f) return b; return -1; }
int TrivetProcessor::addBand (int shape, float f, float g, float q)
{
    const int b = freeBand(); if (b < 0) return -1;
    for (int k = 0; k < kBF; ++k) set (bp (b, k), defaultValue (bp (b, k)));
    set (bp (b, bShape), (float) shape); set (bp (b, bFreq), f); set (bp (b, bGain), g); set (bp (b, bQ), q); set (bp (b, bOn), 1); return b;
}

// ================================================================ one-click
void TrivetProcessor::updateTrackProperties (const TrackProperties& t) { hostNamed = t.name.isNotEmpty(); if (hostNamed && t.name != trackName) { trackName = t.name; ++uiRev; } }
void TrivetProcessor::nameFromWindow (const String& title) { if (hostNamed) return; const auto n = trackFromTitle (title); if (n.isNotEmpty() && n != trackName) { trackName = n; ++uiRev; } }
void TrivetProcessor::startCapture (int kind)
{
    if (cap == capThink) return;
    if (! prepared) { message = "Audio is not running yet."; ++uiRev; return; }
    if (kind == kindMatch && refThird.empty()) { message = "Capture a reference first (from the sidechain, or from this track while the reference plays)."; ++uiRev; return; }
    capKind = kind; capPos = 0; capStart = Time::getMillisecondCounterHiRes(); cap = capArmed; message = "Waiting for sound..."; ++uiRev;
}
void TrivetProcessor::finishCapture()
{
    if (cap != capRec && cap != capArmed) return;
    cap = capThink; const int n = capPos.load(); bool key = false;
    if (capKind == kindReference) { float pk = 0; for (int i = 0; i < n; ++i) pk = jmax (pk, std::abs (capKL[(size_t) i])); key = pk > 0.002f; }
    auto& a = key ? capKL : capL; auto& c = key ? capKR : capR;
    workNamed = namedSource(); workName = trackName; wl.assign (a.begin(), a.begin() + n); wr.assign (c.begin(), c.begin() + n); snapshot (workCur); workDone = false; message = "Working it out..."; ++uiRev;
    struct W : Thread { TrivetProcessor& p; int k; W (TrivetProcessor& q, int kk) : Thread ("trivet"), p (q), k (kk) {} void run() override { p.runAnalysisBlocking (k); } };
    if (worker) worker->stopThread (20000);
    worker = std::make_unique<W> (*this, capKind); worker->startThread();
}
void TrivetProcessor::runAnalysisBlocking (int kind)
{
    ScopedNoDenormals nd; const int n = (int) wl.size(); workAn = analyse (wl.data(), wr.data(), n, sr); workPlan = {}; workFit.clear();
    if (kind == kindOneClick && sourceOverride == srcAuto) applyNameHint (workAn, workNamed);
    if (workAn.ok && kind == kindOneClick) workPlan = makePlan (workAn, wl.data(), wr.data(), n, workCur.data(), sourceOverride);
    if (workAn.ok && kind == kindMatch && refThird.size() == kThirds)
    {
        // difference of 1/3-octave shapes, level-independent, smoothed and limited; shown as ordinary editable bands
        double d[kThirds], mean = 0; int k = 0; for (int i = 0; i < kThirds; ++i) { d[i] = refThird[(size_t) i] - workAn.third[i]; if (thirdHz (i) > 100 && thirdHz (i) < 8000) { mean += d[i]; ++k; } } mean /= k;
        std::vector<double> hz, db; for (int i = 0; i < kThirds; ++i) { double s = 0, w = 0; for (int q = -1; q <= 1; ++q) if (i + q >= 0 && i + q < kThirds) { s += d[i + q] * (2 - std::abs (q)); w += 2 - std::abs (q); } hz.push_back (thirdHz (i)); db.push_back (jlimit (-12.0, 12.0, s / w - mean)); }
        workFit = fitBands (hz, db, 8, sr);
    }
    workDone = true;
}
void TrivetProcessor::collectWork()
{
    if (! workDone.exchange (false)) return;
    cap = capIdle; ++uiRev;
    if (! workAn.ok) { message = workAn.error + " Nothing was changed."; return; }
    if (capKind == kindReference) { refThird.assign (workAn.third, workAn.third + kThirds); message = "Reference captured. Now play your track and press MATCH."; return; }
    if (capKind == kindMatch)
    {
        pushUndo(); int used = 0; for (auto& f : workFit) if (addBand (f.shape, (float) f.f, (float) f.g, (float) f.q) >= 0) ++used;
        message = "Matched with " + String (used) + " editable bands. Use EQ Scale to soften it."; return;
    }
    pushUndo(); planBefore = undoStack.back().s; plan = workPlan; ignoredName = workAn.nameHint == 2 ? workName : String();
    if (! plan.valid) { message = "Analysis failed. Nothing was changed."; return; }
    if (plan.safety <= 0) { message = "Every version tried changed the sound too much, so nothing was applied."; planApplied = false; undoStack.pop_back(); return; }
    set (gp (gAmount), 100); lastAmount = 100; set (gp (gMatch), 1); applyPlan (1.0f); planApplied = true; message = plan.summary;
}
void TrivetProcessor::applyPlan (float a)
{
    if (! plan.valid) return;
    for (int i = 0; i < kNumParams; ++i) if (planTouches (i) && ! locked (i)) set (i, plan.value (i, a));
    ++uiRev;
}

void TrivetProcessor::timerCallback()
{
    for (int t = 0; t < kNumTargets; ++t)
    {
        const float x = pending[t].exchange (-1.f); if (x < 0) continue;
        if (t < kNumParams) setNorm (t, x); else if (t == tBandFreq) setNorm (bp (selBand, bFreq), x); else if (t == tBandGain) setNorm (bp (selBand, bGain), x); else if (t == tBandQ) setNorm (bp (selBand, bQ), x);
    }
    for (int i = 0; i < 3; ++i) if (actions[i].exchange (0) > 0) doAction (kNumParams + i);
    if (const int d = encDelta.exchange (0)) { selBand = ((selBand + d) % kBands + kBands) % kBands; ++uiRev; }
    checkConfig();
    if (cap == capArmed && Time::getMillisecondCounterHiRes() - capStart > 20000) { cap = capIdle; message = "No sound arrived in 20 seconds. Nothing was changed."; ++uiRev; }
    if (cap == capRec)
    {
        const int p = capPos.load(); if (p != lastRunPos) { lastRunPos = p; lastRunTime = Time::getMillisecondCounterHiRes(); }
        if (p >= capLen || Time::getMillisecondCounterHiRes() - lastRunTime > 4000) finishCapture();      // full, or the host stopped sending audio
    }
    collectWork();
    const float am = val (gp (gAmount));
    if (std::abs (am - lastAmount) > 0.05f) { lastAmount = am; if (planApplied) applyPlan (am * 0.01f); }
}

void TrivetProcessor::doAction (int t)
{
    if (t == tOneClick) { if (cap == capRec) finishCapture(); else if (cap == capArmed) cancelCapture(); else startCapture (kindOneClick); }
    else if (t == tUndo) undo(); else if (t == tSwapAB) swapAB();
}

// ================================================================ MIDI
void TrivetProcessor::handleMidi (const MidiMessage& m)
{
    auto learn = [this] (std::atomic<int>* map, int n) { const int lt = learnTarget.exchange (-1); forget (lt); map[n] = lt; ++learnedFlash; };
    auto fire = [this] (int t, float x, bool press) {
        if (t >= tOneClick && t <= tSwapAB) { if (press) ++actions[t - tOneClick]; return; }
        if (t < kNumParams && pdef (t).type == 'B') { if (press) pending[t] = val (t) > 0.5f ? 0.f : 1.f; return; }
        pending[t] = x; };
    if (m.isController())
    {
        const int cc = m.getControllerNumber(), v = m.getControllerValue(); if (cc >= 120) return; lastCc = cc;
        if (learnTarget >= 0) { learn (ccMap, cc); return; }
        const int t = ccMap[cc]; if (t < 0) return;
        if (t == tBandSelect) encDelta += v > 64 ? 1 : v < 64 ? -1 : 0;       // Arturia relative encoder: 64 +/- n
        else fire (t, v / 127.f, v >= 64);
    }
    else if (m.isNoteOn())
    {
        const int n = m.getNoteNumber(); if (learnTarget >= 0) { learn (noteMap, n); return; }
        const int t = noteMap[n]; if (t >= 0 && t != tBandSelect) fire (t, m.getFloatVelocity(), true); else if (t == tBandSelect) ++encDelta;
    }
}
void TrivetProcessor::clearMap() { for (auto& c : ccMap) c = -1; for (auto& c : noteMap) c = -1; }
void TrivetProcessor::miniLabMap()
{
    clearMap(); const int knobs[8] = { 74, 71, 76, 77, 93, 18, 19, 16 }, to[8] = { gp (gAmount), tBandFreq, tBandGain, tBandQ, gp (cThr), gp (cRatio), gp (rMix), gp (rDecay) };
    for (int i = 0; i < 8; ++i) ccMap[knobs[i]] = to[i];
    ccMap[83] = gp (gScale); ccMap[85] = gp (cMix); ccMap[17] = gp (rSize); ccMap[114] = tBandSelect; ccMap[115] = tOneClick;      // fader 1 (CC 82) stays with Live's tempo
}
void TrivetProcessor::forget (int t) { for (auto& c : ccMap) if (c == t) c = -1; for (auto& c : noteMap) if (c == t) c = -1; }
String TrivetProcessor::mapLabel (int t) const { for (int i = 0; i < 128; ++i) if (ccMap[i] == t) return "CC" + String (i); for (int i = 0; i < 128; ++i) if (noteMap[i] == t) return "N" + String (i); return {}; }

// the map is stored by parameter id so it survives parameter-list changes
static String targetId (int t) { return t < 0 ? String ("-") : t < kNumParams ? pid (t) : "!" + String (t - kNumParams); }
static int idTarget (const String& s) { if (s.startsWithChar ('!')) { const int a = s.substring (1).getIntValue(); return a >= 0 && a < kNumTargets - kNumParams ? kNumParams + a : -1; } for (int i = 0; i < kNumParams; ++i) if (pid (i) == s) return i; return -1; }
static String mapToText (const std::atomic<int>* m) { StringArray a; for (int i = 0; i < 128; ++i) if (m[i] >= 0) a.add (String (i) + "=" + targetId (m[i])); return a.joinIntoString (","); }
static void textToMap (const String& s, std::atomic<int>* m) { for (int i = 0; i < 128; ++i) m[i] = -1; for (auto& t : StringArray::fromTokens (s, ",", "")) { const int n = t.upToFirstOccurrenceOf ("=", false, false).getIntValue(); if (n >= 0 && n < 128 && t.containsChar ('=')) m[n] = idTarget (t.fromFirstOccurrenceOf ("=", false, false)); } }
static File mapFile() { return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Homebrew/Trivet-map.txt"); }
void TrivetProcessor::saveDefaultMap() const { auto f = mapFile(); f.getParentDirectory().createDirectory(); f.replaceWithText (mapToText (ccMap) + "\n" + mapToText (noteMap)); }
bool TrivetProcessor::loadDefaultMap() { auto f = mapFile(); if (! f.existsAsFile()) return false; StringArray l; f.readLines (l); if (l.size() < 2) return false; textToMap (l[0], ccMap); textToMap (l[1], noteMap); return true; }

// ================================================================ state
static String vecText (const std::vector<float>& v) { StringArray a; for (float x : v) a.add (String (x, 6)); return a.joinIntoString (","); }
static std::vector<float> textVec (const String& s) { std::vector<float> v; if (s.isEmpty()) return v; for (auto& t : StringArray::fromTokens (s, ",", "")) v.push_back (t.getFloatValue()); return v; }
void TrivetProcessor::getStateInformation (MemoryBlock& mb)
{
    auto v = apvts.copyState();
    v.setProperty ("ccs", mapToText (ccMap), nullptr); v.setProperty ("notes", mapToText (noteMap), nullptr); v.setProperty ("ab", ab, nullptr); v.setProperty ("slotA", vecText (slot[0]), nullptr); v.setProperty ("slotB", vecText (slot[1]), nullptr);
    v.setProperty ("sel", selBand.load(), nullptr); v.setProperty ("locks", locks.load(), nullptr); v.setProperty ("useName", useTrackName, nullptr); v.setProperty ("nameOff", ignoredName, nullptr); v.setProperty ("planB", vecText (planBefore), nullptr); v.setProperty ("hold", engine.holdVal, nullptr); v.setProperty ("src", sourceOverride, nullptr); v.setProperty ("ref", vecText (refThird), nullptr);
    if (plan.valid)
    {
        v.setProperty ("planN", vecText (plan.neutral), nullptr); v.setProperty ("planT", vecText (plan.target), nullptr); v.setProperty ("planS", plan.summary, nullptr); v.setProperty ("planOn", planApplied, nullptr); v.setProperty ("planW", plan.warnings.joinIntoString ("\n"), nullptr); v.setProperty ("planSafe", plan.safety, nullptr);
        StringArray n; for (auto& x : plan.notes) n.add (x.what + "\t" + x.why); v.setProperty ("planNotes", n.joinIntoString ("\n"), nullptr);
    }
    if (auto x = v.createXml()) copyXmlToBinary (*x, mb);
}
void TrivetProcessor::setStateInformation (const void* d, int n)
{
    auto x = getXmlFromBinary (d, n); if (x == nullptr) return; auto v = ValueTree::fromXml (*x); if (! v.isValid() || ! v.hasType (apvts.state.getType())) return;
    for (int i = 0; i < kNumParams; ++i) par[i]->setValueNotifyingHost (par[i]->convertTo0to1 (defaultValue (i)));
    apvts.replaceState (v);
    if (v.hasProperty ("ccs")) { textToMap (v["ccs"].toString(), ccMap); textToMap (v["notes"].toString(), noteMap); }
    ab = jlimit (0, 1, (int) v["ab"]); auto a = textVec (v["slotA"].toString()), b = textVec (v["slotB"].toString()); if (a.size() == kNumParams) slot[0] = a; if (b.size() == kNumParams) slot[1] = b;
    selBand = jlimit (0, kBands - 1, (int) v["sel"]); engine.holdVal = (float) v["hold"]; sourceOverride = jlimit (0, kNumSources - 1, (int) v["src"]); refThird = textVec (v["ref"].toString());
    plan = {}; planApplied = false; undoStack.clear(); redoStack.clear(); locks = (int) v["locks"] & 7; useTrackName = (bool) v.getProperty ("useName", true); ignoredName = v["nameOff"].toString(); planBefore = textVec (v["planB"].toString());
    auto pn = textVec (v["planN"].toString()), pt = textVec (v["planT"].toString());
    if (pn.size() == kNumParams && pt.size() == kNumParams)
    {
        plan.valid = true; plan.neutral = pn; plan.target = pt; plan.summary = v["planS"].toString(); planApplied = (bool) v["planOn"]; plan.safety = (double) v["planSafe"]; if (v["planW"].toString().isNotEmpty()) plan.warnings = StringArray::fromLines (v["planW"].toString());
        for (auto& l : StringArray::fromLines (v["planNotes"].toString())) if (l.isNotEmpty()) plan.notes.push_back ({ l.upToFirstOccurrenceOf ("\t", false, false), l.fromFirstOccurrenceOf ("\t", false, false) });
        message = plan.summary;
    }
    lastAmount = val (gp (gAmount)); ++uiRev;
}
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TrivetProcessor(); }
