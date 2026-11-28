#include "LoopbladeSkin.h"
#include "Grain6Processor.h"
#include "Grain6Editor.h"

using namespace g6;

namespace g6
{
float padDefault (int k)
{
    switch (k)
    {
        case ppLevel: return 0.8f; case ppEnd: return 1.0f; case ppLofi: return 0.5f; case ppPoly: return 1.0f;
        case ppBus: return 2.0f; case ppCutoff: return 1.0f; case ppReso: return 0.2f; case ppDec: return 0.5f; case ppSus: return 1.0f;
        case ppRel: return 0.1f; case ppPEnvDecay: return 0.3f;
        default: return 0.0f;
    }
}
float granDefault (int k)
{
    switch (k)
    {
        case grHeadPos: return 0.2f; case grSize: return 0.3f; case grLevel: return 0.8f; case grSpread: return 0.3f; case grGrains: return 0.4f;
        case grShape: return 0.5f; case grHeadSpeed: return 0.55f; case grDetune: return 0.1f; case grJitter: return 0.2f;
        default: return 0.0f;
    }
}
bool Pattern::isEmpty() const { for (auto& st : s) if (st.count || st.mcount) return false; return true; }
}

namespace
{
inline double frac (double x) { return x - std::floor (x); }
// built-in starter kit: bank A = drums, bank B = bass/synth, bank C = chords, bank D = fx (from the PUNCH-12 kit)
bool defaultKit (int slot, int& g, int& p)
{
    const int b = slot / kPadsPerBank, i = slot % kPadsPerBank;
    if (b > 3) return false;
    static const int drumPads[6] = { 0, 1, 2, 3, 4, 5 };
    g = b; p = b == 0 ? drumPads[i] : i;
    return true;
}
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout Grain6Processor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto f = [&l] (const char* id, const char* name, float def) { l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, 0.0f, 1.0f, def)); };
    f ("volume", "Volume", 0.8f); f ("busA", "Bus A", 0.8f); f ("busB", "Bus B", 0.8f); f ("busFx", "Bus Effect", 0.8f);
    f ("dlyTime", "Delay Time", 0.4f); f ("dlyLevel", "Delay Level", 0.5f); f ("revTime", "Reverb Time", 0.5f); f ("revLevel", "Reverb Level", 0.5f);
    f ("shuffle", "Shuffle", 0.0f); f ("masterProb", "Master Probability", 0.0f);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "bpm", 1 }, "Internal BPM", 40.0f, 300.0f, 120.0f));
    return l;
}

Grain6Processor::Grain6Processor()
    : AudioProcessor (BusesProperties().withInput ("Sampling In", juce::AudioChannelSet::stereo(), false)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    lbInbox.onMessage = [this] (int what, int pad, const juce::File& f)
    {
        if (what == lblink::kLoad) loadFile (slotOf (pad == lblink::kChosenPad ? selPad.load() : juce::jlimit (0, 6, pad)), f);
    };
    for (int s = 0; s < kSlots; ++s)
    {
        for (int k = 0; k < kPadParams; ++k) slots[(size_t) s].p[k] = padDefault (k);
        int g, p; if (defaultKit (s, g, p)) slots[(size_t) s].s = p12::kit::get (g, p);
    }
    for (int k = 0; k < kGranParams; ++k) gran[k] = granDefault (k);
    gran[grSource] = 13; // bank C pad 2: a chord pad makes a nice cloud
    for (int t = 0; t < kNumMfx; ++t) { mfxCtrl[t][0] = 0.5f; mfxCtrl[t][1] = 0.5f; mfxCtrl[t][2] = t == fxLooper ? 0.0f : 0.5f; }
    for (auto& m : mute) m = false;
    for (auto& t : trig) t = 0;
    // starter pattern
    auto put = [this] (int step, int slot, int vel) { auto& st = patterns[0].s[step]; st.n[st.count++] = { (juce::uint8) slot, 0, (juce::uint8) vel, 100, 80, 0, 1 }; };
    for (int s = 0; s < 16; s += 4) put (s, 0, 110);
    put (4, 1, 100); put (12, 1, 100);
    for (int s = 2; s < 16; s += 4) put (s, 2, 80);
    library = p12::SampleLibrary::getShared();
    uiEvents.reserve (128); events.reserve (1024);
}

bool Grain6Processor::isBusesLayoutSupported (const BusesLayout& l) const
{
    if (l.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()) return false;
    const auto in = l.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void Grain6Processor::prepareToPlay (double rate, int block)
{
    sr = rate;
    for (auto& v : voices) v.active = false;
    for (auto& v : gvoices) v.active = false;
    mfx.prepare (sr);
    delayFx.prepare (sr, block);
    reverbFx.prepare (sr, block);
    for (auto* b : { &busA, &busB, &busFx, &sendD, &sendRv, &inBuf }) b->setSize (2, juce::jmax (1, block));
    recBuf.setSize (2, (int) (sr * 24.0));
}

void Grain6Processor::setParam (const char* id, float plain)
{
    if (auto* p = apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (plain));
}

//==============================================================================
// UI side
void Grain6Processor::uiNote (int slot, int semis, float vel, bool on)
{
    const juce::SpinLock::ScopedLockType sl (uiLock);
    uiEvents.push_back ({ 0, on ? 0 : 1, slot, semis, vel, -1 });
}

void Grain6Processor::toggleStep (int slot, int step)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& st = patterns[(size_t) curPat.load()].s[step];
    for (int i = 0; i < st.count; ++i)
        if (st.n[i].pad == slot) { st.n[i] = st.n[--st.count]; return; }
    if (st.count < kMaxNotes) st.n[st.count++] = { (juce::uint8) slot, 0, 100, 100, 80, 0, 1 };
}

void Grain6Processor::recordMotion (int slot, int knob, float value)
{
    if (! (recording.load() && playingNow.load())) return;
    const int s = curStep.load();
    if (s < 0) return;
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& st = patterns[(size_t) curPat.load()].s[s];
    for (int i = 0; i < st.mcount; ++i) if (st.m[i].pad == slot && st.m[i].knob == knob) { st.m[i].v = value; return; }
    if (st.mcount < kMaxMotion) st.m[st.mcount++] = { (juce::uint8) slot, (juce::uint8) knob, value };
}

void Grain6Processor::clearPattern (int mode, int slot)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& P = patterns[(size_t) curPat.load()];
    for (auto& st : P.s)
    {
        if (mode == 0) { st.count = 0; st.mcount = 0; }
        else if (mode == 1) { for (int i = st.count - 1; i >= 0; --i) if (st.n[i].pad == slot) st.n[i] = st.n[--st.count]; }
        else st.mcount = 0;
    }
}

void Grain6Processor::copyPattern (int from, int to) { const juce::SpinLock::ScopedLockType sl (lock); patterns[(size_t) to] = patterns[(size_t) from]; }

void Grain6Processor::doubleLength()
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& P = patterns[(size_t) curPat.load()];
    if (P.length > 32) return;
    for (int s = 0; s < P.length; ++s) P.s[s + P.length] = P.s[s];
    P.length *= 2;
}

p12::SamplePtr Grain6Processor::storeSample (juce::AudioBuffer<float>& b, double rate, const juce::String& prefix)
{
    auto s = std::make_shared<p12::Sample>();
    s->buf = b; s->rate = rate; s->name = prefix.toUpperCase();
    auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("GRAIN-6").getChildFile ("Samples");
    dir.createDirectory();
    auto f = dir.getNonexistentChildFile (prefix + "_" + juce::Time::getCurrentTime().formatted ("%Y%m%d_%H%M%S"), ".wav");
    juce::WavAudioFormat wav;
    if (auto os = std::unique_ptr<juce::OutputStream> (f.createOutputStream()))
        if (auto w = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (os.get(), rate, (unsigned) b.getNumChannels(), 16, {}, 0)))
        {
            os.release(); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); w.reset();
            s->path = f.getFullPathName(); s->name = f.getFileNameWithoutExtension().toUpperCase().substring (0, 12);
        }
    s->computePeaks();
    return s;
}

void Grain6Processor::finishSampling()
{
    const int n = juce::jmin (recPos, recBuf.getNumSamples());
    smpState = smpIdle;
    if (n < 256) return;
    const int div = 1 + juce::jlimit (0, 3, smpRate.load());   // 44.1 / 22.05 / 14.7 / 11.025 kHz
    const bool stereo = smpStereo.load();
    juce::AudioBuffer<float> out (stereo ? 2 : 1, n / div);
    for (int i = 0; i < out.getNumSamples(); ++i)
        for (int c = 0; c < out.getNumChannels(); ++c)
        {
            float acc = 0;
            for (int j = 0; j < div; ++j)
                acc += stereo ? recBuf.getSample (c, i * div + j) : 0.5f * (recBuf.getSample (0, i * div + j) + recBuf.getSample (1, i * div + j));
            out.setSample (c, i, std::round (acc / div * 32767.0f) / 32767.0f);
        }
    auto s = storeSample (out, sr / div, "smp");
    const int slot = smpTarget.load();
    const juce::SpinLock::ScopedLockType sl (lock);
    slots[(size_t) slot].s = s;
    for (int k = 0; k < kPadParams; ++k) slots[(size_t) slot].p[k] = padDefault (k);
    slots[(size_t) slot].p[ppSlices] = (float) smpSlices.load();
    ++recCount;
}

// ---- SampleTool-style edits ---------------------------------------------------
void Grain6Processor::loadFile (int slot, const juce::File& f)
{
    if (auto s = p12::loadSampleFile (f))
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        slots[(size_t) slot].s = s;
        slots[(size_t) slot].p[ppStart] = 0; slots[(size_t) slot].p[ppEnd] = 1;
    }
}

bool Grain6Processor::randomFromLibrary (int slot)
{
    if (library == nullptr || ! library->isReady()) return false;
    juce::Random r;
    p12::SamplePtr cur; { const juce::SpinLock::ScopedLockType sl (lock); cur = slots[(size_t) slot].s; }
    const int cat = cur != nullptr ? p12::SampleLibrary::categorize (cur->path.isNotEmpty() ? cur->path : cur->name) : (int) p12::SampleLibrary::catOther;
    for (int a = 0; a < 6; ++a)
    {
        const auto path = library->pick (cat, library->packOf (cur ? cur->path : juce::String()), r, cur ? cur->path : juce::String());
        if (path.isEmpty()) return false;
        if (auto s = p12::loadSampleFile (juce::File (path))) { const juce::SpinLock::ScopedLockType sl (lock); slots[(size_t) slot].s = s; return true; }
        library->markUnreadable (path);
    }
    return false;
}

void Grain6Processor::snapToZero (int slot)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& S = slots[(size_t) slot];
    if (S.s == nullptr) return;
    const float* d = S.s->buf.getReadPointer (0);
    const int len = S.s->buf.getNumSamples();
    auto snap = [&] (float norm) {
        int i = juce::jlimit (1, len - 2, (int) (norm * len));
        for (int k = 0; k < 2000; ++k) { if (i - k > 0 && (d[i - k] >= 0) != (d[i - k - 1] >= 0)) return (float) (i - k) / len;
                                         if (i + k < len - 1 && (d[i + k] >= 0) != (d[i + k + 1] >= 0)) return (float) (i + k) / len; }
        return norm; };
    S.p[ppStart] = snap (S.p[ppStart]);
    S.p[ppEnd] = S.p[ppEnd] >= 0.999f ? 1.0f : snap (S.p[ppEnd]);
}

void Grain6Processor::truncate (int slot)
{
    p12::SamplePtr s; float a, b;
    { const juce::SpinLock::ScopedLockType sl (lock); s = slots[(size_t) slot].s; a = slots[(size_t) slot].p[ppStart]; b = slots[(size_t) slot].p[ppEnd]; }
    if (s == nullptr) return;
    const int len = s->buf.getNumSamples(), i0 = (int) (a * len), i1 = juce::jmax (i0 + 64, (int) (b * len));
    juce::AudioBuffer<float> out (s->buf.getNumChannels(), juce::jmin (len, i1) - i0);
    for (int c = 0; c < out.getNumChannels(); ++c) out.copyFrom (c, 0, s->buf, c, i0, out.getNumSamples());
    auto ns = storeSample (out, s->rate, "trunc");
    const juce::SpinLock::ScopedLockType sl (lock);
    slots[(size_t) slot].s = ns; slots[(size_t) slot].p[ppStart] = 0; slots[(size_t) slot].p[ppEnd] = 1;
}

void Grain6Processor::normalize (int slot)
{
    p12::SamplePtr s; { const juce::SpinLock::ScopedLockType sl (lock); s = slots[(size_t) slot].s; }
    if (s == nullptr) return;
    juce::AudioBuffer<float> out (s->buf);
    const float m = out.getMagnitude (0, out.getNumSamples());
    if (m > 1.0e-5f) out.applyGain (0.98f / m);
    auto ns = storeSample (out, s->rate, "norm");
    const juce::SpinLock::ScopedLockType sl (lock); slots[(size_t) slot].s = ns;
}

void Grain6Processor::downsample (int slot)
{
    p12::SamplePtr s; { const juce::SpinLock::ScopedLockType sl (lock); s = slots[(size_t) slot].s; }
    if (s == nullptr || s->rate < 8000) return;
    juce::AudioBuffer<float> out (s->buf.getNumChannels(), s->buf.getNumSamples() / 2);
    for (int c = 0; c < out.getNumChannels(); ++c)
        for (int i = 0; i < out.getNumSamples(); ++i) out.setSample (c, i, 0.5f * (s->buf.getSample (c, 2 * i) + s->buf.getSample (c, 2 * i + 1)));
    auto ns = storeSample (out, s->rate / 2, "down");
    const juce::SpinLock::ScopedLockType sl (lock); slots[(size_t) slot].s = ns;
}

void Grain6Processor::reverseSample (int slot)
{
    p12::SamplePtr s; { const juce::SpinLock::ScopedLockType sl (lock); s = slots[(size_t) slot].s; }
    if (s == nullptr) return;
    juce::AudioBuffer<float> out (s->buf); out.reverse (0, out.getNumSamples());
    auto ns = storeSample (out, s->rate, "rev");
    const juce::SpinLock::ScopedLockType sl (lock); slots[(size_t) slot].s = ns;
}

void Grain6Processor::deleteSample (int slot) { const juce::SpinLock::ScopedLockType sl (lock); slots[(size_t) slot].s = nullptr; }
void Grain6Processor::chop (int slot, int n) { const juce::SpinLock::ScopedLockType sl (lock); slots[(size_t) slot].p[ppSlices] = (float) n; }
void Grain6Processor::copySlot (int a, int b) { const juce::SpinLock::ScopedLockType sl (lock); slots[(size_t) b] = slots[(size_t) a]; }
void Grain6Processor::swapSlots (int a, int b) { const juce::SpinLock::ScopedLockType sl (lock); std::swap (slots[(size_t) a], slots[(size_t) b]); }

//==============================================================================
// Audio side (lock held)
void Grain6Processor::noteOn (int slot, int semis, float vel, int lenSamples)
{
    if (mute[slot].load()) return;
    trig[slot].fetch_add (1);
    if (slot == kGranularPad)
    {
        GVoice* v = nullptr;
        for (auto& g : gvoices) if (! g.active) { v = &g; break; }
        if (v == nullptr) v = &gvoices[0];
        *v = GVoice();
        v->active = true; v->key = semis; v->semis = (float) semis; v->untilNext = 0;
        const auto& src = slots[(size_t) juce::jlimit (0, kSlots - 1, (int) gran[grSource])];
        v->head = src.s != nullptr ? gran[grHeadPos] * src.s->buf.getNumSamples() : 0;
        if (lenSamples > 0) for (auto& o : offs) if (! o.used) { o = { true, (double) lenSamples, slot, semis }; break; }
        return;
    }
    auto& S = slots[(size_t) slot];
    if (S.s == nullptr) return;
    const float* P = S.p;
    if (P[ppPoly] < 0.5f)
        for (auto& v : voices) if (v.active && v.slot == slot && ! v.released) { v.released = true; v.relMul = (float) std::exp (std::log (0.001) / (0.004 * sr)); }

    SVoice* v = nullptr; SVoice* oldest = nullptr;
    for (auto& x : voices) { if (! x.active) { v = &x; break; } if (oldest == nullptr || x.age < oldest->age) oldest = &x; }
    if (v == nullptr) v = oldest;
    *v = SVoice();
    v->active = true; v->slot = slot; v->key = semis; v->s = S.s; v->age = ++age;
    const int len = S.s->buf.getNumSamples();
    const int slices = juce::roundToInt (P[ppSlices]);
    double a = P[ppStart] * (len - 1), b = juce::jmax (a + 64.0, (double) P[ppEnd] * (len - 1));
    float pitchSemis = P[ppCoarse] + P[ppFine] / 100.0f;
    if (slices > 1)
    {
        const int idx = ((semis % slices) + slices) % slices;
        const double sl = (b - a) / slices;
        a = a + idx * sl; b = a + sl;
    }
    else pitchSemis += (float) semis;
    v->a = a; v->b = b;
    v->rev = P[ppReverse] > 0.5f; v->loop = P[ppLoop] > 0.5f; v->gate = P[ppGate] > 0.5f || v->loop;
    v->pos = v->rev ? b - 1 : a;
    v->baseInc = (float) (S.s->rate / sr * std::pow (2.0, pitchSemis / 12.0));
    v->atk = P[ppAtk] * P[ppAtk] * 2.0f; v->dec = 0.01f + P[ppDec] * P[ppDec] * 2.0f; v->sus = P[ppSus];
    v->relMul = (float) std::exp (std::log (0.001) / ((0.005 + P[ppRel] * P[ppRel] * 3.0) * sr));
    v->pDepth = P[ppPEnvDepth]; v->pEnv = 1.0f; v->pEnvMul = (float) std::exp (std::log (0.001) / ((0.01 + P[ppPEnvDecay] * P[ppPEnvDecay]) * sr));
    const float pan = juce::jlimit (-1.0f, 1.0f, P[ppPan]), ang = (pan + 1.0f) * 0.785398f, gain = P[ppLevel] * P[ppLevel] * 1.3f * (0.4f + 0.6f * vel);
    v->gL = gain * std::cos (ang) * 1.414f; v->gR = gain * std::sin (ang) * 1.414f;
    v->sendD = P[ppSendDly]; v->sendR = P[ppSendRev]; v->bus = juce::jlimit (0, 2, juce::roundToInt (P[ppBus]));
    v->filt = P[ppCutoff] < 0.995f || P[ppFltType] > 0.5f || std::abs (P[ppFltEnv]) > 0.01f;
    v->ftype = juce::roundToInt (P[ppFltType]); v->cutoff = P[ppCutoff]; v->fEnvDepth = P[ppFltEnv]; v->k = 2.0f - P[ppReso] * 1.9f;
    v->lofi = P[ppLofiOn] > 0.5f; v->crushDiv = 1 + (int) (P[ppLofi] * 16.0f); v->crushSteps = 6.0f + (1.0f - P[ppLofi]) * 120.0f;
    if (lenSamples > 0) for (auto& o : offs) if (! o.used) { o = { true, (double) lenSamples, slot, semis }; break; }
}

void Grain6Processor::noteOff (int slot, int semis)
{
    if (slot == kGranularPad) { for (auto& g : gvoices) if (g.active && g.key == semis) g.released = true; return; }
    for (auto& v : voices) if (v.active && v.slot == slot && v.key == semis && v.gate) v.released = true;
}

void Grain6Processor::renderGrains (GVoice& v, float& l, float& r, float& sd, float& sr2, const Slot& src)
{
    if (src.s == nullptr) { v.active = false; return; }
    const auto& b = src.s->buf;
    const int len = b.getNumSamples();
    const float* d = b.getReadPointer (0);
    v.env += v.released ? -v.env * 0.0004f : (1.0f - v.env) * 0.004f;
    if (v.released && v.env < 0.001f) { v.active = false; return; }
    const double rateRatio = src.s->rate / sr;
    v.head += (gran[grHeadSpeed] - 0.5) * 8.0 * rateRatio;
    const double h0 = gran[grHeadPos] * len;
    if (v.head >= len - 1 || v.head < 0) v.head = h0;
    const double gSize = (0.01 + gran[grSize] * gran[grSize] * 0.49) * sr;
    if (--v.untilNext <= 0)
    {
        const double density = 0.5 + gran[grGrains] * 7.5;
        v.untilNext = gSize / density * (1.0 + (rng.nextFloat() - 0.5f) * gran[grJitter] * 1.8);
        for (auto& g : v.grains)
            if (! g.on)
            {
                g.on = true; g.age = 0; g.len = (int) gSize;
                const double spread = gran[grSpread] * rng.nextFloat() * len * 0.25 * (gran[grHeadSpeed] < 0.5f ? -1.0 : 1.0);
                g.pos = juce::jlimit (0.0, (double) len - 2, v.head + spread);
                const double det = (rng.nextFloat() * 2 - 1) * gran[grDetune] * 1.0;
                g.inc = rateRatio * std::pow (2.0, (gran[grCoarse] + v.semis + det) / 12.0);
                g.rev = rng.nextFloat() < gran[grRevProb];
                const float pan = (rng.nextFloat() * 2 - 1) * 0.5f;
                g.gl = 1.0f - juce::jmax (0.0f, pan); g.gr = 1.0f + juce::jmin (0.0f, pan);
                break;
            }
    }
    float out = 0, outR = 0;
    const float sh = gran[grShape];
    for (auto& g : v.grains)
    {
        if (! g.on) continue;
        const float x = (float) g.age / (float) juce::jmax (1, g.len);
        const float hann = 0.5f - 0.5f * std::cos (x * juce::MathConstants<float>::twoPi);
        const float w = sh < 0.02f ? 1.0f : sh < 0.5f ? (1.0f - x) * (1.0f - sh * 2) + hann * sh * 2 : hann * (1.0f - (sh - 0.5f) * 2) + x * (sh - 0.5f) * 2;
        const int i0 = (int) g.pos;
        if (i0 < 0 || i0 >= len - 1) { g.on = false; continue; }
        const float sm = d[i0] + (float) (g.pos - i0) * (d[i0 + 1] - d[i0]);
        out += sm * w * g.gl; outR += sm * w * g.gr;
        g.pos += g.rev ? -g.inc : g.inc;
        if (++g.age >= g.len) g.on = false;
    }
    const float gain = gran[grLevel] * gran[grLevel] * 0.8f * v.env;
    l += out * gain; r += outR * gain;
    sd += (out + outR) * 0.5f * gain * src.p[ppSendDly]; sr2 += (out + outR) * 0.5f * gain * src.p[ppSendRev];
}

void Grain6Processor::recordHit (int slot, int semis, float vel, double absStep)
{
    auto& P = patterns[(size_t) curPat.load()];
    const int L = juce::jlimit (1, kSteps, P.length);
    int s; int micro = 0;
    if (quantize.load()) s = (int) std::llround (absStep);
    else { s = (int) std::floor (absStep); micro = juce::jlimit (-50, 99, (int) ((absStep - s) * 100.0)); }
    s = ((s % L) + L) % L;
    auto& st = P.s[s];
    for (int i = 0; i < st.count; ++i) if (st.n[i].pad == slot && st.n[i].semis == semis) { st.n[i].vel = (juce::uint8) (vel * 127); st.n[i].micro = (juce::int8) micro; return; }
    if (st.count < kMaxNotes) st.n[st.count++] = { (juce::uint8) slot, (juce::int8) semis, (juce::uint8) juce::jlimit (1, 127, (int) (vel * 127)), 100, 80, (juce::int8) micro, 1 };
}

void Grain6Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    lbInbox.take (midi);
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples(), numIn = getTotalNumInputChannels();
    for (auto* b : { &busA, &busB, &busFx, &sendD, &sendRv, &inBuf }) { if (b->getNumSamples() < n) b->setSize (2, n, false, false, true); b->clear(); }
    for (int c = 0; c < juce::jmin (2, numIn); ++c) inBuf.copyFrom (c, 0, buffer, c, 0, n);
    if (numIn == 1) inBuf.copyFrom (1, 0, buffer, 0, 0, n);
    inPeak = juce::jmax (inPeak.load() * 0.9f, inBuf.getMagnitude (0, n));
    buffer.clear();

    bool hostPlaying = false; double hostPpq = 0, hostBpm = 0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            hostPlaying = pos->getIsPlaying();
            if (auto b = pos->getBpm()) hostBpm = *b;
            if (auto q = pos->getPpqPosition()) hostPpq = *q;
        }
    if (resetInternal.exchange (false)) internalPpq = 0;
    const double bpm = hostBpm > 0 ? hostBpm : (double) param ("bpm");
    const bool playing = hostPlaying || internalPlay.load();
    const double ppqStart = hostPlaying ? hostPpq : internalPpq, pps = bpm / 60.0 / sr, ppqEnd = ppqStart + pps * n;
    if (! hostPlaying && playing) internalPpq = ppqEnd;
    if (hostPlaying) internalPpq = hostPpq;
    playingNow = playing; displayBpm = (float) bpm;
    const double sps = pps * 4.0;

    events.clear();
    { const juce::SpinLock::ScopedTryLockType tl (uiLock); if (tl.isLocked()) { for (auto& e : uiEvents) events.push_back (e); uiEvents.clear(); } }
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (! m.isNoteOnOrOff()) continue;
        const int nn = m.getNoteNumber();
        int slot, semis = 0;
        if (m.getChannel() == 10 && nn >= 36 && nn <= 42) slot = nn == 42 ? kGranularPad : bank.load() * kPadsPerBank + (nn - 36);
        else { const int p = selPad.load(); slot = p >= 6 ? kGranularPad : bank.load() * kPadsPerBank + p; semis = nn - 60; }
        events.push_back ({ meta.samplePosition, m.isNoteOn() ? 0 : 1, slot, semis, m.getFloatVelocity(), -1 });
    }
    midi.clear();

    const juce::SpinLock::ScopedLockType dl (lock);
    // sequencer
    if (playing)
    {
        auto& P0 = patterns[(size_t) curPat.load()];
        const int L = juce::jlimit (1, kSteps, P0.length);
        const float shuffle = param ("shuffle"), master = param ("masterProb");
        const long long k0 = (long long) std::floor (ppqStart * 4.0) - 2, k1 = (long long) std::ceil (ppqEnd * 4.0) + 1;
        for (long long k = k0; k <= k1; ++k)
        {
            int s = (int) (((k % L) + L) % L);
            const int ls = loopStart.load();
            if (ls >= 0) s = ls + (int) (((k % loopLen.load()) + loopLen.load()) % loopLen.load());
            const double base = k * 0.25 + ((k & 1) ? shuffle * 0.25 * 0.66 : 0.0);
            if (base >= ppqStart && base < ppqEnd)
            {
                curStep = s;
                if (s == 0 && nextPat.load() >= 0) curPat = nextPat.exchange (-1);
                const auto& st = patterns[(size_t) curPat.load()].s[s];
                for (int i = 0; i < st.mcount; ++i)
                {
                    const auto& mo = st.m[i];
                    auto& S = slots[(size_t) juce::jmin ((int) mo.pad, kSlots - 1)];
                    if (mo.pad == kGranularPad) { const int gk[4] = { grCoarse, grHeadPos, grSize, grLevel }; gran[gk[mo.knob & 3]] = mo.v; }
                    else { const int pk[4] = { ppCoarse, ppStart, ppEnd, ppLevel }; S.p[pk[mo.knob & 3]] = mo.v; }
                }
            }
            const auto& st = patterns[(size_t) curPat.load()].s[s];
            for (int i = 0; i < st.count; ++i)
            {
                const auto& nt = st.n[i];
                const double t = base + nt.micro / 100.0 * 0.25;
                if (t < ppqStart || t >= ppqEnd) continue;
                const int prob = juce::jmin (100, nt.prob + (int) (master * (100 - nt.prob)));
                if (prob < 100 && rng.nextInt (100) >= prob) continue;
                const int off = juce::jlimit (0, n - 1, (int) ((t - ppqStart) / pps));
                const int sub = juce::jlimit (1, 4, (int) nt.sub);
                const int gateLen = juce::jmax (64, (int) (nt.gate / 100.0 / sps / sub));
                for (int j = 0; j < sub; ++j)
                    events.push_back ({ juce::jmin (n - 1, off + (int) (j / (double) sub / sps)), 0, nt.pad, nt.semis, nt.vel / 127.0f, gateLen });
            }
        }
    }
    else curStep = -1;
    // scheduled note-offs
    for (auto& o : offs)
        if (o.used && o.left < n) { events.push_back ({ juce::jmax (0, (int) o.left), 1, o.slot, o.semis, 0, 0 }); o.used = false; }
    std::stable_sort (events.begin(), events.end(), [] (const Ev& a, const Ev& b) { return a.off < b.off; });

    float* out[3][2] = { { busA.getWritePointer (0), busA.getWritePointer (1) }, { busB.getWritePointer (0), busB.getWritePointer (1) },
                         { busFx.getWritePointer (0), busFx.getWritePointer (1) } };
    float* SD = sendD.getWritePointer (0); float* SR = sendRv.getWritePointer (0);
    size_t ei = 0;
    const double absStep0 = ppqStart * 4.0;
    for (int i = 0; i < n; ++i)
    {
        while (ei < events.size() && events[ei].off <= i)
        {
            const auto e = events[ei++];
            if (e.type == 0)
            {
                if (e.len < 0 && playing && recording.load()) recordHit (e.slot, e.semis, e.vel, absStep0 + i * sps);
                noteOn (e.slot, e.semis, e.vel, e.len > 0 ? e.len : 0);
            }
            else noteOff (e.slot, e.semis);
        }
        for (auto& v : voices)
        {
            if (! v.active) continue;
            const auto& b = v.s->buf;
            const int i0 = (int) v.pos;
            if (i0 < 0 || i0 >= b.getNumSamples() - 1) { v.active = false; continue; }
            const float fr = (float) (v.pos - i0);
            float l, r;
            if (v.lofi && (v.crushCount++ % v.crushDiv) != 0) { l = v.hl; r = v.hr; }
            else
            {
                const float* d0 = b.getReadPointer (0);
                l = d0[i0] + fr * (d0[i0 + 1] - d0[i0]);
                r = b.getNumChannels() > 1 ? b.getSample (1, i0) + fr * (b.getSample (1, i0 + 1) - b.getSample (1, i0)) : l;
                if (v.lofi) { l = std::round (l * v.crushSteps) / v.crushSteps; r = std::round (r * v.crushSteps) / v.crushSteps; v.hl = l; v.hr = r; }
            }
            // envelopes
            v.envT += (float) (1.0 / sr);
            if (! v.released)
            {
                if (v.envT < v.atk) v.env = v.envT / juce::jmax (0.0005f, v.atk);
                else v.env = v.sus + (1.0f - v.sus) * std::exp (-(v.envT - v.atk) / v.dec);
            }
            else { v.env *= v.relMul; if (v.env < 0.0005f) { v.active = false; continue; } }
            v.pEnv *= v.pEnvMul;
            if (v.filt)
            {
                const float norm = juce::jlimit (0.0f, 1.0f, v.cutoff + v.fEnvDepth * v.pEnv);
                const float g = p12::svfG (20.0f * std::pow (1000.0f, norm), sr);
                float lp, bp, hp;
                v.fl.process (l, g, v.k, lp, bp, hp); l = v.ftype == 0 ? lp : v.ftype == 1 ? bp : hp;
                v.fr.process (r, g, v.k, lp, bp, hp); r = v.ftype == 0 ? lp : v.ftype == 1 ? bp : hp;
            }
            l *= v.env * v.gL; r *= v.env * v.gR;
            out[v.bus][0][i] += l; out[v.bus][1][i] += r;
            SD[i] += (l + r) * 0.5f * v.sendD; SR[i] += (l + r) * 0.5f * v.sendR;
            // advance
            const double inc = v.baseInc * std::pow (2.0, v.pDepth * v.pEnv / 12.0);
            v.pos += v.rev ? -inc : inc;
            if (v.loop) { if (! v.rev && v.pos >= v.b) v.pos -= (v.b - v.a); if (v.rev && v.pos < v.a) v.pos += (v.b - v.a); }
            else if (v.pos >= v.b || v.pos < v.a) { if (v.gate && ! v.released) v.released = true; if (v.pos >= v.b + 1 || v.pos < v.a - 1) v.active = false; }
            if (! v.gate && ! v.loop && v.pos >= v.b) v.active = false;
        }
        const auto& src = slots[(size_t) juce::jlimit (0, kSlots - 1, (int) gran[grSource])];
        const int gbus = juce::jlimit (0, 2, juce::roundToInt (src.p[ppBus]));
        for (auto& g : gvoices)
            if (g.active) { float l = 0, r = 0, sd = 0, s2 = 0; renderGrains (g, l, r, sd, s2, src); out[gbus][0][i] += l; out[gbus][1][i] += r; SD[i] += sd; SR[i] += s2; }
    }
    for (auto& o : offs) if (o.used) o.left -= n;
    {
        int used = 0; for (auto& v : voices) used += v.active ? 1 : 0; juce::ignoreUnused (used);
    }

    // buses -> output; MFX on BUS EFFECT
    const int t = mfxType.load();
    mfx.process (busFx.getWritePointer (0), busFx.getWritePointer (1), n, t, mfxCtrl[t][0], mfxCtrl[t][1], mfxCtrl[t][2], mfxOn.load(), bpm);
    const float va = param ("busA"), vb = param ("busB"), vf = param ("busFx");
    for (int c = 0; c < 2; ++c)
    {
        buffer.addFrom (c, 0, busA, c, 0, n, va);
        buffer.addFrom (c, 0, busB, c, 0, n, vb);
        buffer.addFrom (c, 0, busFx, c, 0, n, vf);
    }
    sendD.copyFrom (1, 0, sendD, 0, 0, n); sendRv.copyFrom (1, 0, sendRv, 0, 0, n);
    sendD.applyGain (param ("dlyLevel") * 1.5f); sendRv.applyGain (param ("revLevel") * 1.5f);
    delayFx.process (sendD, buffer, n, 0, param ("dlyTime"), 0.45f, bpm);
    reverbFx.process (sendRv, buffer, n, 1, 0.3f + param ("revTime") * 0.69f, 0.35f, bpm);
    const float vol = param ("volume"), gmain = vol * vol * 1.3f;
    for (int c = 0; c < 2; ++c) { float* d = buffer.getWritePointer (c); for (int i = 0; i < n; ++i) d[i] = std::tanh (d[i] * gmain); }

    // sampling
    const int st = smpState.load();
    if (st == smpArmed || st == smpRec)
    {
        const auto& src = smpSource.load() == 0 ? inBuf : buffer;
        int start = 0;
        if (st == smpArmed)
        {
            start = -1;
            const int trigMode = smpTrigger.load();
            if (trigMode == 0) start = 0;
            else if (trigMode == 1) { if (playing) start = 0; }
            else for (int i = 0; i < n && start < 0; ++i) if (std::abs (src.getSample (0, i)) > 0.06f || std::abs (src.getSample (1, i)) > 0.06f) start = i;
            if (start >= 0) { smpState = smpRec; recPos = 0; }
        }
        if (start >= 0)
        {
            int maxLen = recBuf.getNumSamples();
            if (smpLenBars.load() > 0) maxLen = juce::jmin (maxLen, (int) (smpLenBars.load() * 4.0 * 60.0 / bpm * sr));
            const int cnt = juce::jmin (n - start, maxLen - recPos);
            for (int c = 0; c < 2; ++c) recBuf.copyFrom (c, recPos, src, c, start, cnt);
            recPos += cnt;
            if (recPos >= maxLen) smpState = smpDone;
        }
    }
}

//==============================================================================
void Grain6Processor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement root ("GRAIN6");
    if (auto x = apvts.copyState().createXml()) root.addChildElement (x.release());
    root.setAttribute ("cur", curPat.load()); root.setAttribute ("mfx", mfxType.load());
    const juce::SpinLock::ScopedLockType sl (lock);
    juce::StringArray g, mc;
    for (float v : gran) g.add (juce::String (v, 4));
    for (auto& t : mfxCtrl) for (float v : t) mc.add (juce::String (v, 3));
    root.setAttribute ("gran", g.joinIntoString (",")); root.setAttribute ("mfxCtrl", mc.joinIntoString (","));
    for (int s = 0; s < kSlots; ++s)
    {
        auto* se = root.createNewChildElement ("SLOT");
        se->setAttribute ("i", s);
        juce::StringArray pp; for (float v : slots[(size_t) s].p) pp.add (juce::String (v, 4));
        se->setAttribute ("p", pp.joinIntoString (","));
        const auto& smp = slots[(size_t) s].s;
        se->setAttribute ("state", smp == nullptr ? "empty" : smp->path.isNotEmpty() ? "file" : "builtin");
        if (smp != nullptr && smp->path.isNotEmpty()) se->setAttribute ("path", smp->path);
    }
    for (int pi = 0; pi < kPatterns; ++pi)
    {
        const auto& P = patterns[(size_t) pi];
        if (P.isEmpty() && P.length == 16) continue;
        auto* pe = root.createNewChildElement ("PAT");
        pe->setAttribute ("i", pi); pe->setAttribute ("len", P.length);
        juce::StringArray ns, ms;
        for (int s = 0; s < kSteps; ++s)
        {
            for (int i = 0; i < P.s[s].count; ++i) { const auto& t = P.s[s].n[i]; ns.add (juce::String (s) + ":" + juce::String (t.pad) + ":" + juce::String (t.semis) + ":" + juce::String (t.vel) + ":" + juce::String (t.prob) + ":" + juce::String (t.gate) + ":" + juce::String (t.micro) + ":" + juce::String (t.sub)); }
            for (int i = 0; i < P.s[s].mcount; ++i) { const auto& m = P.s[s].m[i]; ms.add (juce::String (s) + ":" + juce::String (m.pad) + ":" + juce::String (m.knob) + ":" + juce::String (m.v, 4)); }
        }
        pe->setAttribute ("notes", ns.joinIntoString (",")); pe->setAttribute ("motion", ms.joinIntoString (","));
    }
    copyXmlToBinary (root, dest);
}

void Grain6Processor::setStateInformation (const void* data, int size)
{
    auto root = getXmlFromBinary (data, size);
    if (root == nullptr || ! root->hasTagName ("GRAIN6")) return;
    if (auto* ps = root->getChildByName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*ps));
    std::array<Slot, kSlots> ns;
    for (auto* se : root->getChildWithTagNameIterator ("SLOT"))
    {
        const int s = se->getIntAttribute ("i", -1); if (s < 0 || s >= kSlots) continue;
        juce::StringArray pp; pp.addTokens (se->getStringAttribute ("p"), ",", "");
        for (int k = 0; k < kPadParams; ++k) ns[(size_t) s].p[k] = k < pp.size() ? pp[k].getFloatValue() : padDefault (k);
        const auto stt = se->getStringAttribute ("state");
        int g, p;
        if (stt == "file") ns[(size_t) s].s = p12::loadSampleFile (juce::File (se->getStringAttribute ("path")));
        else if (stt == "builtin" && defaultKit (s, g, p)) ns[(size_t) s].s = p12::kit::get (g, p);
    }
    const juce::SpinLock::ScopedLockType sl (lock);
    slots = ns;
    juce::StringArray g; g.addTokens (root->getStringAttribute ("gran"), ",", "");
    for (int k = 0; k < kGranParams && k < g.size(); ++k) gran[k] = g[k].getFloatValue();
    juce::StringArray mc; mc.addTokens (root->getStringAttribute ("mfxCtrl"), ",", "");
    for (int i = 0; i < kNumMfx * 3 && i < mc.size(); ++i) mfxCtrl[i / 3][i % 3] = mc[i].getFloatValue();
    for (auto& P : patterns) P = Pattern();
    for (auto* pe : root->getChildWithTagNameIterator ("PAT"))
    {
        const int pi = pe->getIntAttribute ("i", -1); if (pi < 0 || pi >= kPatterns) continue;
        auto& P = patterns[(size_t) pi];
        P.length = juce::jlimit (1, kSteps, pe->getIntAttribute ("len", 16));
        juce::StringArray nn; nn.addTokens (pe->getStringAttribute ("notes"), ",", "");
        for (auto& e : nn) { juce::StringArray f; f.addTokens (e, ":", ""); if (f.size() < 8) continue; auto& st = P.s[juce::jlimit (0, kSteps - 1, f[0].getIntValue())];
            if (st.count < kMaxNotes) st.n[st.count++] = { (juce::uint8) f[1].getIntValue(), (juce::int8) f[2].getIntValue(), (juce::uint8) f[3].getIntValue(), (juce::uint8) f[4].getIntValue(), (juce::uint8) f[5].getIntValue(), (juce::int8) f[6].getIntValue(), (juce::uint8) f[7].getIntValue() }; }
        juce::StringArray mm; mm.addTokens (pe->getStringAttribute ("motion"), ",", "");
        for (auto& e : mm) { juce::StringArray f; f.addTokens (e, ":", ""); if (f.size() < 4) continue; auto& st = P.s[juce::jlimit (0, kSteps - 1, f[0].getIntValue())];
            if (st.mcount < kMaxMotion) st.m[st.mcount++] = { (juce::uint8) f[1].getIntValue(), (juce::uint8) f[2].getIntValue(), f[3].getFloatValue() }; }
    }
    curPat = juce::jlimit (0, kPatterns - 1, root->getIntAttribute ("cur", 0));
    mfxType = juce::jlimit (0, kNumMfx - 1, root->getIntAttribute ("mfx", 0));
}

juce::AudioProcessorEditor* Grain6Processor::createEditor() { return lbskin::framed (new Grain6Editor (*this)); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Grain6Processor(); }
