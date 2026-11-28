#include "LoopbladeSkin.h"
#include "Acid3Processor.h"
#include "Acid3Editor.h"

using namespace a3;

static inline float polyBlep (double t, double dt) noexcept
{
    if (t < dt) { t /= dt; return (float) (t + t - t * t - 1.0); }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt; return (float) (t * t + t + t + 1.0); }
    return 0.0f;
}


// The song's key, from Loopblade or by hand: Off plays as written. Notes move to the nearest step of the scale below.
namespace lbkey
{
inline int snap (int note, int root, bool major)
{
    static const int minorSteps[12] = { 0, 0, 2, 3, 3, 5, 5, 7, 8, 8, 10, 10 };
    static const int majorSteps[12] = { 0, 0, 2, 2, 4, 5, 5, 7, 7, 9, 9, 11 };
    const int rel = note - root;
    const int o = (int) std::floor (rel / 12.0), d = rel - o * 12;
    return juce::jlimit (0, 127, root + o * 12 + (major ? majorSteps : minorSteps)[d]);
}
inline juce::StringArray keyNames() { return { "Off", "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" }; }
}int Acid3Processor::inKey (int note) const
{
    const int k = (int) param ("key");
    if (k <= 0) return juce::jlimit (0, 127, note);
    const int root = k - 1, shift = root <= 6 ? root : root - 12;      // stays near where the bass lives
    return lbkey::snap (note + shift, 36 + shift, (int) param ("scale") == 1);
}

//==============================================================================
// Voice: saw/square VCO -> 4-pole ladder with high-passed resonance feedback (the 303's thin, squelchy
// resonance), MEG decay (shortened on accent), accent "wow" capacitor that builds up on consecutive accents,
// exponential slide with no envelope retrigger.
void Voice::noteOn (int note, bool accent, bool slideIn)
{
    logTarget = (float) ((note - 69) / 12.0);
    const bool legato = slideIn && gate;
    if (! legato)
    {
        logF = logTarget;
        meg = 1.0f;
        accGate = accent ? 1.0f : 0.0f;
    }
    accented = accent;
    gate = true;
}

float Voice::render (float tune, float cutoff, float reso, float envMod, float decay, float accent, float ext, float oscGain) noexcept
{
    if (! gate && veg < 1.0e-5f) { veg = 0; y[0] = y[1] = y[2] = y[3] *= 0.99f; return 0.0f; }
    const float glideK = 1.0f - std::exp (-1.0f / (0.045f * (float) sr));
    logF += (logTarget - logF) * glideK;
    const double freq = 440.0 * std::pow (2.0, (double) logF + tune / 12.0);
    const double dt = juce::jlimit (1.0e-6, 0.45, freq / sr);
    ph += dt; if (ph >= 1.0) ph -= 1.0;
    float osc;
    if (! square) osc = (float) (2.0 * ph - 1.0) - polyBlep (ph, dt);
    else
    {
        double p2 = ph + 0.5; if (p2 >= 1.0) p2 -= 1.0;
        osc = (ph < 0.5 ? 0.85f : -0.85f) + 0.85f * polyBlep (ph, dt) - 0.85f * polyBlep (p2, dt);
        osc += 0.12f * (float) (2.0 * ph - 1.0);   // the 303 square keeps a little saw slope
    }

    osc = osc * oscGain + ext;

    // envelopes
    const float megTime = accented && accGate > 0 ? 0.2f : 0.2f + decay * decay * 2.3f;
    meg *= std::exp (-4.0f / (megTime * (float) sr));
    const float att = 1.0f - std::exp (-1.0f / (0.003f * (float) sr));
    const float rel = std::exp (-1.0f / (0.008f * (float) sr));
    const float droop = std::exp (-1.0f / (3.5f * (float) sr));
    if (gate) veg = (veg + (1.0f - veg) * att) * droop; else veg *= rel;

    // accent sweep capacitor: charges from MEG on accented notes; slower with resonance so successive accents stack
    const float accTarget = (accGate > 0 && accented) ? meg * accent : 0.0f;
    const float cTau = accTarget > accCap ? 0.004f + reso * 0.03f : 0.06f + reso * 0.18f;
    accCap += (accTarget - accCap) * (1.0f - std::exp (-1.0f / (cTau * (float) sr)));

    float fc = 230.0f * std::pow (2.0f, cutoff * 5.4f + meg * envMod * 4.2f + accCap * 2.6f);
    fc = juce::jlimit (25.0f, (float) (sr * 0.45), fc);

    // 2x oversampled ladder
    const float sr2 = (float) sr * 2.0f;
    const float g = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * fc / sr2);
    const float k = reso * 4.15f;
    const float hpK = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * 140.0f / sr2);
    float out = 0;
    for (int os = 0; os < 2; ++os)
    {
        fbHp += hpK * (y[3] - fbHp);
        const float fb = y[3] - fbHp * 0.85f;
        const float in = std::tanh (osc * 1.1f - k * fb);
        y[0] += g * (std::tanh (in) - std::tanh (y[0]));
        y[1] += g * (y[0] - y[1]);
        y[2] += g * (y[1] - y[2]);
        y[3] += g * (y[2] - y[3]);
        out += y[3];
    }
    out *= 0.5f * (1.0f + reso * 1.1f);
    const float vca = veg * (accented ? 1.0f + accent * 0.85f : 1.0f);
    return out * vca;
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout Acid3Processor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto f = [&l] (const char* id, const char* name, float lo, float hi, float def)
    { l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, lo, hi, def)); };
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "wave", 1 }, "Waveform", StringArray { "Saw", "Square" }, 0));
    f ("tune", "Tuning", -12.0f, 12.0f, 0.0f);
    f ("cutoff", "Cut Off Freq", 0.0f, 1.0f, 0.32f);
    f ("reso", "Resonance", 0.0f, 1.0f, 0.72f);
    f ("envMod", "Env Mod", 0.0f, 1.0f, 0.55f);
    f ("decay", "Decay", 0.0f, 1.0f, 0.35f);
    f ("accent", "Accent", 0.0f, 1.0f, 0.65f);
    f ("volume", "Volume", 0.0f, 1.0f, 0.75f);
    f ("drive", "Overdrive", 0.0f, 1.0f, 0.0f);
    f ("delay", "Delay", 0.0f, 1.0f, 0.0f);
    f ("delayTime", "Delay Time", 0.0f, 1.0f, 0.5f);
    f ("shuffle", "Shuffle", 0.0f, 1.0f, 0.0f);
    f ("bpm", "Tempo", 40.0f, 300.0f, 126.0f);
    auto tog = [&l] (const char* id, const char* name, bool def) { l.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto ch = [&l] (const char* id, const char* name, StringArray items, int def) { l.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def)); };
    tog ("seqOn", "Sequencer On", true);
    ch ("source", "Source", { "Synth", "Both", "Sampler" }, 0);
    f ("sStart", "Sample Start", 0.0f, 1.0f, 0.0f);
    f ("sEnd", "Sample End", 0.0f, 1.0f, 1.0f);
    f ("sPitch", "Sample Pitch", -24.0f, 24.0f, 0.0f);
    f ("sDecay", "Sample Decay", 0.0f, 1.0f, 1.0f);
    f ("sLevel", "Sample Level", 0.0f, 1.0f, 0.8f);
    ch ("sMode", "Sample Mode", { "Keys", "Chop" }, 1);
    tog ("sFilter", "Sample Through Filter", false);
    tog ("sReverse", "Sample Reverse", false);
    tog ("sGate", "Sample Gate", false);
    tog ("phOn", "Phaser On", false);
    f ("phRate", "Phaser Rate", 0.0f, 1.0f, 0.25f);
    f ("phDepth", "Phaser Depth", 0.0f, 1.0f, 0.7f);
    f ("phFb", "Phaser Feedback", 0.0f, 1.0f, 0.5f);
    f ("phMix", "Phaser Mix", 0.0f, 1.0f, 0.5f);
    tog ("hyOn", "Hyper/Dimension On", false);
    f ("hyRate", "Hyper Rate", 0.0f, 1.0f, 0.35f);
    f ("hyDetune", "Hyper Detune", 0.0f, 1.0f, 0.35f);
    f ("hyMix", "Hyper Mix", 0.0f, 1.0f, 0.5f);
    f ("dimSize", "Dimension Size", 0.0f, 1.0f, 0.4f);
    f ("dimMix", "Dimension Mix", 0.0f, 1.0f, 0.4f);
    tog ("cvOn", "Convolver On", false);
    ch ("cvType", "Convolver Space", { "Room", "Plate", "Hall", "Spring", "Metal", "Reverse", "User" }, 1);
    f ("cvSize", "Convolver Size", 0.0f, 1.0f, 0.5f);
    f ("cvMix", "Convolver Mix", 0.0f, 1.0f, 0.3f);
    // appended, so songs saved before keep every value
    ch ("key", "Key", lbkey::keyNames(), 0);
    ch ("scale", "Scale", { "Minor", "Major" }, 0);
    return l;
}

Acid3Processor::Acid3Processor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "ACID3", createLayout())
{
    lbInbox.onMessage = [this] (int what, int, const juce::File& f)
    {
        if (what == lblink::kLoad) loadSample (f);
    };
    loadDefaultPattern();
    library = p12::SampleLibrary::getShared();
    startTimerHz (8);
}

void Acid3Processor::setParam (const char* id, float plain)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plain));
}

void Acid3Processor::loadDefaultPattern()
{
    // an original starter line (pattern I-A-1) so RUN makes sound immediately
    struct S { int n, o; bool a, sl; int t; };
    const S line[16] = {
        { 0, 0, true, false, tNote }, { 0, 0, false, false, tNote }, { 0, 1, false, true, tNote }, { 3, 0, false, false, tNote },
        { 0, 0, false, false, tRest }, { 7, 0, true, false, tNote }, { 0, 0, false, true, tNote }, { 10, 0, false, false, tNote },
        { 0, 0, true, false, tNote }, { 0, 0, false, false, tTie }, { 3, 1, false, true, tNote }, { 0, 1, false, false, tNote },
        { 5, 0, false, false, tNote }, { 0, 0, false, false, tRest }, { 7, 0, true, true, tNote }, { 12, -1, false, false, tNote } };
    auto& P = patterns[0];
    for (int i = 0; i < kSteps; ++i)
    {
        P.s[i].note = (juce::int8) line[i].n; P.s[i].oct = (juce::int8) line[i].o;
        P.s[i].acc = line[i].a; P.s[i].slide = line[i].sl; P.s[i].time = (juce::int8) line[i].t;
    }
    for (int p = 1; p < 4; ++p) randomPattern (p);
}

void Acid3Processor::prepareToPlay (double sampleRate, int block)
{
    sr = sampleRate;
    voice.prepare (sr);
    delayFx.prepare (sr, block);
    sendBuf.setSize (2, block, false, false, true);
    wet.setSize (2, block, false, false, true);
    phaser.prepare (sr); hyper.prepare (sr); sampler.kill();
    conv.prepare ({ sr, (juce::uint32) block, 2 });
    updateIR (true);
    events.reserve (256);
    uiEvents.reserve (64);
}

void Acid3Processor::uiNote (int midiNote, bool on, bool accent)
{
    const juce::SpinLock::ScopedLockType sl (uiLock);
    uiEvents.push_back ({ 0, on ? 0 : 2, midiNote, accent, -1 });
}

//==============================================================================
void Acid3Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    lbInbox.take (midi);
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    buffer.clear();
    if (sendBuf.getNumSamples() < n) sendBuf.setSize (2, n, false, false, true);
    sendBuf.clear();

    bool hostPlaying = false; double hostPpq = 0, hostBpm = 0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            hostPlaying = pos->getIsPlaying();
            if (auto b = pos->getBpm()) hostBpm = *b;
            if (auto q = pos->getPpqPosition()) hostPpq = *q;
        }
    if (resetInternal.exchange (false)) { internalPpq = 0; lastStepK = -1; }
    const double bpm = hostBpm > 0 ? hostBpm : (double) param ("bpm");
    const bool playing = (hostPlaying || internalPlay.load()) && param ("seqOn") > 0.5f;
    const double ppqStart = hostPlaying ? hostPpq : internalPpq;
    const double pps = bpm / 60.0 / sr, ppqEnd = ppqStart + pps * n;
    if (! hostPlaying && playing) internalPpq = ppqEnd;
    if (hostPlaying) internalPpq = hostPpq;
    const bool wasPlaying = playingNow.exchange (playing);
    displayBpm = (float) bpm;

    events.clear();
    {
        const juce::SpinLock::ScopedTryLockType tl (uiLock);
        if (tl.isLocked()) { for (auto& e : uiEvents) events.push_back (e); uiEvents.clear(); }
    }
    // live MIDI: legato playing slides like the hardware, velocity >= 100 = accent
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn())
        {
            const bool legato = ! heldMidi.empty();
            heldMidi.push_back (m.getNoteNumber());
            events.push_back ({ meta.samplePosition, legato ? 1 : 0, m.getNoteNumber(), m.getVelocity() >= 100, -1 });
        }
        else if (m.isNoteOff())
        {
            heldMidi.erase (std::remove (heldMidi.begin(), heldMidi.end(), m.getNoteNumber()), heldMidi.end());
            if (heldMidi.empty()) events.push_back ({ meta.samplePosition, 2, 0, false, -1 });
            else events.push_back ({ meta.samplePosition, 1, heldMidi.back(), false, -1 });
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff()) { heldMidi.clear(); events.push_back ({ meta.samplePosition, 2, 0, false, -1 }); }
    }
    midi.clear();

    if (wasPlaying && ! playing) { events.push_back ({ 0, 2, 0, false, -1 }); seqGate = false; gateOffPpq = -1; prevSlide = false; lastStepK = -1; curStep = -1; }

    // sequencer
    if (playing)
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        const float shuffle = param ("shuffle");
        const double stepLen = patterns[(size_t) curPat.load()].triplet ? 1.0 / 6.0 : 0.25;
        const long long k0 = (long long) std::floor (ppqStart / stepLen) - 1, k1 = (long long) std::ceil (ppqEnd / stepLen);
        for (long long k = k0; k <= k1; ++k)
        {
            double t = k * stepLen;
            if (k & 1) t += shuffle * stepLen * 0.66;
            if (t < ppqStart || t >= ppqEnd || k == lastStepK) continue;
            const int off = juce::jlimit (0, n - 1, (int) ((t - ppqStart) / pps));

            int cp = curPat.load();
            int pos;
            if (lastStepK >= 0 && k == lastStepK + 1)
            {
                pos = curStep.load() + 1;
                if (pos >= patterns[(size_t) cp].length)
                {
                    pos = 0;
                    if (nextPat.load() >= 0) cp = nextPat.exchange (-1);
                    else if (chainOn.load() && ! chain.empty())
                    {
                        const int cpos = (chainPos.load() + 1) % (int) chain.size();
                        chainPos = cpos; cp = chain[(size_t) cpos];
                    }
                    curPat = cp;
                }
            }
            else
            {
                if (nextPat.load() >= 0) curPat = cp = nextPat.exchange (-1);
                else if (chainOn.load() && ! chain.empty() && lastStepK < 0) { chainPos = 0; curPat = cp = chain[0]; }
                const int len = patterns[(size_t) cp].length;
                pos = (int) (((k % len) + len) % len);
            }
            lastStepK = k;
            curStep = pos;
            const auto& P = patterns[(size_t) cp];
            const auto& st = P.s[pos];
            const auto& nx = P.s[(pos + 1) % P.length];
            const int note = inKey (36 + st.oct * 12 + st.note);

            if (st.time == tRest || (st.time == tTie && ! seqGate))
            {
                if (seqGate) events.push_back ({ off, 2, 0, false, -1 });
                seqGate = false; prevSlide = false; gateOffPpq = -1;
                continue;
            }
            if (st.time == tNote)
            {
                events.push_back ({ off, (prevSlide && seqGate) ? 1 : 0, note, st.acc, pos });
                seqGate = true;
                gateFlash = gateFlash.load() + 1;
            }
            const bool hold = st.slide || nx.time == tTie;
            gateOffPpq = hold ? -1.0 : t + stepLen * 0.5;
            prevSlide = st.slide;
        }
    }

    std::stable_sort (events.begin(), events.end(), [] (const Ev& a, const Ev& b) { return a.off < b.off; });

    p12::SamplePtr smp;
    {
        const juce::SpinLock::ScopedTryLockType tl (lock);
        if (tl.isLocked()) sampler.current = sample;
        smp = sampler.current;
    }
    const float tune = param ("tune"), cutoff = param ("cutoff"), reso = param ("reso"), envMod = param ("envMod");
    const float decay = param ("decay"), accent = param ("accent"), vol = param ("volume");
    const float drive = param ("drive"), dsend = param ("delay");
    voice.square = param ("wave") > 0.5f;
    const int source = (int) param ("source");
    const float oscGain = source == 2 ? 0.0f : 1.0f;
    const bool useSample = source > 0 && smp != nullptr;
    const bool chop = param ("sMode") > 0.5f, thruFilter = param ("sFilter") > 0.5f, sRev = param ("sReverse") > 0.5f, sGate = param ("sGate") > 0.5f;
    const float s0 = param ("sStart"), s1 = param ("sEnd"), sPitch = param ("sPitch"), sDec = param ("sDecay"), sLev = param ("sLevel");
    auto* L = buffer.getWritePointer (0);
    auto* R = buffer.getWritePointer (1);
    const float sm = 1.0f - std::exp (-1.0f / (0.015f * (float) sr));
    size_t ei = 0;
    for (int i = 0; i < n; ++i)
    {
        if (gateOffPpq >= 0 && ppqStart + i * pps >= gateOffPpq && playing)
        {
            voice.noteOff(); if (sGate) sampler.release();
            seqGate = false; gateOffPpq = -1;
        }
        while (ei < events.size() && events[ei].off <= i)
        {
            const auto& e = events[ei++];
            if (e.type == 2) { voice.noteOff(); if (sGate) sampler.release(); continue; }
            voice.noteOn (e.note, e.acc, e.type == 1);
            if (! useSample) continue;
            if (chop) sampler.trigger (smp, s0, s1, e.slice >= 0 ? e.slice : (((e.note - 36) % 16) + 16) % 16, 0.0f, sRev, e.acc);
            else if (e.type == 1 && sampler.active) sampler.glideTo ((float) (e.note - 36));
            else sampler.trigger (smp, s0, s1, -1, (float) (e.note - 36), sRev, e.acc);
        }
        float xl = 0, xr = 0;
        if (useSample) sampler.render (xl, xr, sPitch, sDec, sr);
        xl *= sLev; xr *= sLev;
        float s = voice.render (tune, cutoff, reso, envMod, decay, accent, useSample && thruFilter ? (xl + xr) * 0.8f : 0.0f, oscGain);
        if (thruFilter || ! useSample) xl = xr = 0;
        xl += s; xr += s;
        driveSm += (drive - driveSm) * sm;
        if (driveSm > 0.001f)
        {
            // asymmetric soft clip, blended in so the knob starts from clean; DC of the bias removed
            const float dg = 1.0f + driveSm * driveSm * 12.0f, bias = 0.25f * driveSm, b0 = std::tanh (bias);
            const float bl = juce::jmin (1.0f, driveSm * 4.0f), mk = 0.75f;
            xl += (mk * (std::tanh (xl * dg + bias) - b0) - xl) * bl;
            xr += (mk * (std::tanh (xr * dg + bias) - b0) - xr) * bl;
        }
        L[i] = xl; R[i] = xr;
    }
    samplePos = useSample && sampler.active ? sampler.position() : -1.0f;

    phaser.process (L, R, n, param ("phRate"), param ("phDepth"), param ("phFb"), param ("phOn") > 0.5f ? param ("phMix") : 0.0f);
    const bool hy = param ("hyOn") > 0.5f;
    hyper.process (L, R, n, param ("hyRate"), param ("hyDetune"), hy ? param ("hyMix") : 0.0f, param ("dimSize"), hy ? param ("dimMix") : 0.0f);

    // delay always runs so its tail rings out and never reappears later
    for (int i = 0; i < n; ++i) { sendBuf.setSample (0, i, L[i] * dsend); sendBuf.setSample (1, i, R[i] * dsend); }
    delayFx.process (sendBuf, buffer, n, 0, param ("delayTime"), 0.45f, bpm);

    // convolver
    {
        const float target = param ("cvOn") > 0.5f ? param ("cvMix") : 0.0f;
        if (wet.getNumSamples() < n) wet.setSize (2, n, false, false, true);
        wet.copyFrom (0, 0, buffer, 0, 0, n); wet.copyFrom (1, 0, buffer, 1, 0, n);
        juce::dsp::AudioBlock<float> blk (wet.getArrayOfWritePointers(), 2, (size_t) n);
        conv.process (juce::dsp::ProcessContextReplacing<float> (blk));
        auto* wl = wet.getReadPointer (0); auto* wr = wet.getReadPointer (1);
        for (int i = 0; i < n; ++i)
        {
            convMixSm += (target - convMixSm) * sm;
            L[i] += (wl[i] - L[i]) * convMixSm; R[i] += (wr[i] - R[i]) * convMixSm;
        }
    }

    float pk = 0;
    for (int i = 0; i < n; ++i)
    {
        volSm += (vol * vol * 0.9f - volSm) * sm;
        auto clip = [] (float x) { const float a = std::abs (x); return a < 0.8f ? x : std::copysign (0.8f + 0.2f * std::tanh ((a - 0.8f) * 5.0f), x); };
        L[i] = clip (L[i] * volSm); R[i] = clip (R[i] * volSm);
        pk = juce::jmax (pk, std::abs (L[i]), std::abs (R[i]));
    }
    level = juce::jmax (pk, level.load() * 0.9f);
}

//==============================================================================
// Sampler
void Acid3Processor::setSample (p12::SamplePtr s)
{
    p12::SamplePtr old;
    { const juce::SpinLock::ScopedLockType sl (lock); old = sample; sample = std::move (s); }
    if (old != nullptr) { retired.push_back (old); if (retired.size() > 8) retired.erase (retired.begin()); }
}

bool Acid3Processor::loadSample (const juce::File& f)
{
    auto s = p12::loadSampleFile (f);
    if (s == nullptr) return false;
    setSample (s);
    if (param ("source") < 0.5f) setParam ("source", 1);
    return true;
}

bool Acid3Processor::randomSample()
{
    if (library == nullptr || ! library->isReady()) return false;
    using Lib = p12::SampleLibrary;
    static const int chopCats[] = { Lib::catDrumLoop, Lib::catLoop, Lib::catVocal, Lib::catDrumLoop };
    static const int keyCats[] = { Lib::catBass, Lib::catSynth, Lib::catVocal, Lib::cat808 };
    const bool chop = param ("sMode") > 0.5f;
    for (int a = 0; a < 12; ++a)
    {
        const int cat = (chop ? chopCats : keyCats)[rng.nextInt (4)];
        const auto path = library->pick (cat, -1, rng, sample != nullptr ? sample->path : juce::String());
        if (path.isEmpty()) continue;
        if (loadSample (juce::File (path))) return true;
        library->markUnreadable (path);
    }
    return false;
}

void Acid3Processor::clearSample() { setSample (nullptr); setParam ("source", 0); }

//==============================================================================
// Convolver: impulse responses are synthesised here (or loaded from a file)
bool Acid3Processor::loadIR (const juce::File& f)
{
    auto s = p12::loadSampleFile (f);
    if (s == nullptr) return false;
    userIR = s;
    setParam ("cvType", 6); setParam ("cvOn", 1);
    updateIR (false);
    return true;
}

void Acid3Processor::updateIR (bool force)
{
    const int type = (int) param ("cvType");
    const float size = param ("cvSize");
    if (! force && type == irTypeLoaded && std::abs (size - irSizeLoaded) < 0.01f && (type != 6 || irLoaded == userIR)) return;
    irTypeLoaded = type; irSizeLoaded = size; irLoaded = userIR;
    juce::AudioBuffer<float> ir;
    double rate = sr;
    if (type == 6 && userIR != nullptr)
    {
        rate = userIR->rate;
        const int len = juce::jlimit (64, juce::jmax (64, (int) (rate * 8)), (int) (userIR->buf.getNumSamples() * (0.1f + 0.9f * size)));
        ir.setSize (2, len); ir.clear();
        const int have = juce::jmin (len, userIR->buf.getNumSamples());
        for (int c = 0; c < 2; ++c) ir.copyFrom (c, 0, userIR->buf, juce::jmin (c, userIR->buf.getNumChannels() - 1), 0, have);
        const int fade = juce::jmin (have, (int) (rate * 0.02));
        ir.applyGainRamp (have - fade, fade, 1.0f, 0.0f);
    }
    else ir = a3::makeIR (type, size, sr);
    double e = 0;
    for (int c = 0; c < 2; ++c) for (int i = 0; i < ir.getNumSamples(); ++i) e += (double) ir.getSample (c, i) * ir.getSample (c, i);
    e *= rate / sr;   // resampling changes the number of taps
    ir.applyGain ((float) (1.0 / std::sqrt (juce::jmax (1.0e-9, e * 0.5))));
    conv.loadImpulseResponse (std::move (ir), rate, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
}

//==============================================================================
// Undo / redo: whole-instrument snapshots
Acid3Processor::Snap Acid3Processor::takeSnap()
{
    Snap s;
    { const juce::SpinLock::ScopedLockType sl (lock); s.pats = patterns; s.smp = sample; }
    s.cur = curPat.load(); s.ir = userIR;
    for (auto* p : getParameters()) s.vals.push_back (p->getValue());
    return s;
}

void Acid3Processor::applySnap (const Snap& s)
{
    { const juce::SpinLock::ScopedLockType sl (lock); patterns = s.pats; }
    if (sample != s.smp) setSample (s.smp);
    curPat = s.cur; nextPat = -1; userIR = s.ir;
    auto& ps = getParameters();
    for (int i = 0; i < ps.size() && i < (int) s.vals.size(); ++i)
        if (std::abs (ps[i]->getValue() - s.vals[(size_t) i]) > 1.0e-5f) ps[i]->setValueNotifyingHost (s.vals[(size_t) i]);
}

void Acid3Processor::pushUndo()
{
    undoStack.push_back (takeSnap());
    if (undoStack.size() > 60) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

bool Acid3Processor::undo()
{
    if (undoStack.empty()) return false;
    redoStack.push_back (takeSnap());
    auto s = std::move (undoStack.back()); undoStack.pop_back();
    applySnap (s);
    return true;
}

bool Acid3Processor::redo()
{
    if (redoStack.empty()) return false;
    undoStack.push_back (takeSnap());
    auto s = std::move (redoStack.back()); redoStack.pop_back();
    applySnap (s);
    return true;
}

void Acid3Processor::randomSound()
{
    auto r = [this] (const char* id, float lo, float hi) { setParam (id, lo + rng.nextFloat() * (hi - lo)); };
    setParam ("wave", rng.nextBool() ? 1.0f : 0.0f);
    r ("cutoff", 0.12f, 0.55f); r ("reso", 0.35f, 0.92f); r ("envMod", 0.25f, 0.85f);
    r ("decay", 0.1f, 0.75f); r ("accent", 0.4f, 0.95f);
    setParam ("drive", rng.nextFloat() < 0.55f ? rng.nextFloat() * 0.6f : 0.0f);
    setParam ("delay", rng.nextFloat() < 0.5f ? 0.1f + rng.nextFloat() * 0.3f : 0.0f);
    r ("delayTime", 0.1f, 0.65f);
    setParam ("phOn", rng.nextFloat() < 0.35f ? 1.0f : 0.0f); r ("phRate", 0.05f, 0.5f); r ("phDepth", 0.4f, 1.0f); r ("phFb", 0.1f, 0.75f); r ("phMix", 0.3f, 0.6f);
    setParam ("hyOn", rng.nextFloat() < 0.35f ? 1.0f : 0.0f); r ("hyRate", 0.1f, 0.6f); r ("hyDetune", 0.1f, 0.6f); r ("hyMix", 0.2f, 0.6f); r ("dimSize", 0.1f, 0.8f); r ("dimMix", 0.1f, 0.6f);
    setParam ("cvOn", rng.nextFloat() < 0.4f ? 1.0f : 0.0f); setParam ("cvType", (float) rng.nextInt (6)); r ("cvSize", 0.15f, 0.8f); r ("cvMix", 0.1f, 0.35f);
}

// Pattern -> .mid for drag and drop into a Live clip (slides become overlaps, accents become velocity)
juce::File Acid3Processor::exportMidi (int pat)
{
    Pattern P; { const juce::SpinLock::ScopedLockType sl (lock); P = patterns[(size_t) pat]; }
    const double stepTicks = P.triplet ? 160.0 : 240.0;    // 960 ppq
    juce::MidiMessageSequence seq;
    for (int i = 0; i < P.length; ++i)
    {
        const auto& s = P.s[i];
        if (s.time != tNote) continue;
        int j = i;
        while (j + 1 < P.length && P.s[j + 1].time == tTie) ++j;
        const bool slide = P.s[j].slide && j + 1 < P.length;
        const double on = i * stepTicks, off = slide ? (j + 1) * stepTicks + 30.0 : j * stepTicks + stepTicks * 0.5;
        const int note = inKey (36 + s.oct * 12 + s.note);
        seq.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) (s.acc ? 120 : 85)), on);
        seq.addEvent (juce::MidiMessage::noteOff (1, note), off);
    }
    seq.addEvent (juce::MidiMessage::endOfTrack(), P.length * stepTicks);
    seq.sort(); seq.updateMatchedPairs();
    juce::MidiFile mf; mf.setTicksPerQuarterNote (960); mf.addTrack (seq);
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("AC3D");
    dir.createDirectory();
    auto f = dir.getChildFile ("AC3D pattern " + juce::String (pat / 8 + 1) + "-" + juce::String (pat % 8 + 1) + ".mid");
    f.deleteFile();
    juce::FileOutputStream os (f);
    if (! os.openedOk() || ! mf.writeTo (os)) return {};
    return f;
}
//==============================================================================
void Acid3Processor::randomPattern (int pat)
{
    // acid-flavoured generator: minor/phrygian pool, root-heavy, octave jumps, accents and slides in clusters
    static const int pool[] = { 0, 0, 0, 3, 5, 7, 7, 10, 12, 1, 0, 3 };
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& P = patterns[(size_t) pat];

    for (int i = 0; i < kSteps; ++i)
    {
        auto& s = P.s[i];
        s.note = (juce::int8) pool[rng.nextInt (12)];
        if (s.note == 12) s.oct = 0;
        else s.oct = (juce::int8) (rng.nextFloat() < 0.22f ? 1 : rng.nextFloat() < 0.08f ? -1 : 0);
        const float r = rng.nextFloat();
        s.time = (juce::int8) (i == 0 ? tNote : r < 0.72f ? tNote : r < 0.85f ? tRest : tTie);
        s.acc = rng.nextFloat() < (i % 4 == 0 ? 0.45f : 0.22f);
        s.slide = rng.nextFloat() < 0.2f;
    }
}

void Acid3Processor::clearPattern (int pat)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& P = patterns[(size_t) pat];
    const int len = P.length; const bool tri = P.triplet;
    P = Pattern(); P.length = len; P.triplet = tri;
    for (auto& s : P.s) s.time = tRest;
}

void Acid3Processor::copyPattern (int from, int to)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    patterns[(size_t) to] = patterns[(size_t) from];
}

void Acid3Processor::shiftPattern (int pat, int dir)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& P = patterns[(size_t) pat];
    const int len = P.length;
    Step tmp[kSteps];
    for (int i = 0; i < len; ++i) tmp[((i + dir) % len + len) % len] = P.s[i];
    for (int i = 0; i < len; ++i) P.s[i] = tmp[i];
}

void Acid3Processor::transposePattern (int pat, int semis)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    for (auto& s : patterns[(size_t) pat].s)
    {
        int v = s.oct * 12 + s.note + semis;
        v = juce::jlimit (-12, 24, v);
        int o = (int) std::floor (v / 12.0); int nn = v - o * 12;
        if (o == 2) { o = 1; nn = 12; }
        s.oct = (juce::int8) o; s.note = (juce::int8) nn;
    }
}

//==============================================================================
void Acid3Processor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    auto xml = state.createXml();
    auto* pats = xml->createNewChildElement ("PATTERNS");
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        for (int p = 0; p < kPatterns; ++p)
        {
            auto* e = pats->createNewChildElement ("P");
            e->setAttribute ("i", p);
            e->setAttribute ("len", patterns[(size_t) p].length);
            e->setAttribute ("tri", patterns[(size_t) p].triplet);
            juce::String s;
            for (auto& st : patterns[(size_t) p].s)
                s << (int) st.note << "," << (int) st.oct << "," << (int) st.acc << "," << (int) st.slide << "," << (int) st.time << ";";
            e->setAttribute ("s", s);
        }
        juce::StringArray ch; for (int c : chain) ch.add (juce::String (c));
        xml->setAttribute ("chain", ch.joinIntoString (","));
    }
    xml->setAttribute ("cur", curPat.load());
    if (sample != nullptr) xml->setAttribute ("sample", sample->path);
    if (userIR != nullptr) xml->setAttribute ("ir", userIR->path);
    xml->setAttribute ("chainOn", chainOn.load());
    copyXmlToBinary (*xml, dest);
}

void Acid3Processor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    if (auto* pats = xml->getChildByName ("PATTERNS"))
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        for (auto* e : pats->getChildIterator())
        {
            const int p = e->getIntAttribute ("i", -1);
            if (p < 0 || p >= kPatterns) continue;
            auto& P = patterns[(size_t) p];
            P = Pattern();
            P.length = juce::jlimit (1, kSteps, e->getIntAttribute ("len", 16));
            P.triplet = e->getBoolAttribute ("tri");
            auto steps = juce::StringArray::fromTokens (e->getStringAttribute ("s"), ";", "");
            for (int i = 0; i < juce::jmin (kSteps, steps.size()); ++i)
            {
                auto v = juce::StringArray::fromTokens (steps[i], ",", "");
                if (v.size() < 5) continue;
                P.s[i].note = (juce::int8) juce::jlimit (0, 12, v[0].getIntValue());
                P.s[i].oct = (juce::int8) juce::jlimit (-1, 1, v[1].getIntValue());
                P.s[i].acc = v[2].getIntValue() != 0;
                P.s[i].slide = v[3].getIntValue() != 0;
                P.s[i].time = (juce::int8) juce::jlimit (0, 2, v[4].getIntValue());
            }
        }
        chain.clear();
        for (auto& c : juce::StringArray::fromTokens (xml->getStringAttribute ("chain"), ",", ""))
            if (c.isNotEmpty()) chain.push_back (juce::jlimit (0, kPatterns - 1, c.getIntValue()));
    }
    curPat = juce::jlimit (0, kPatterns - 1, xml->getIntAttribute ("cur", 0));
    chainOn = xml->getBoolAttribute ("chainOn", false);
    auto file = [&xml] (const char* a) -> p12::SamplePtr
    {
        const juce::File f (juce::File::isAbsolutePath (xml->getStringAttribute (a)) ? xml->getStringAttribute (a) : juce::String());
        return f.existsAsFile() ? p12::loadSampleFile (f) : nullptr;
    };
    setSample (file ("sample"));
    userIR = file ("ir");
    xml->deleteAllChildElementsWithTagName ("PATTERNS");
    apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* Acid3Processor::createEditor() { return lbskin::framed (new Acid3Editor (*this)); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Acid3Processor(); }
