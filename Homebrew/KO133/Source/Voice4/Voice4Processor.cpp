#include "LoopbladeSkin.h"
#include "Voice4Processor.h"
#include "Voice4Editor.h"

using namespace v4;

namespace v4
{
static const char* kHarm[10] = { "UdP5", "Updn", "-Oct", "Oct", "P5", "3rd", "5th", "-5th", "7th", "-7th" };
const char* harmonyName (int t) { return kHarm[juce::jlimit (0, 9, t)]; }
static const char* kKeys[12] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
const char* keyName (int k) { return kKeys[((k % 12) + 12) % 12]; }

// interval tables per harmony type (voices 2..4), major / minor (manual: minor values in parentheses)
static void harmonyIntervals (int type, bool minor, std::vector<int>& out)
{
    const int third = minor ? 3 : 4, sev = minor ? 10 : 11, mseven = minor ? -2 : -1;
    switch (type)
    {
        case 0: out = { 12, -12, 7 }; break;
        case 1: out = { 12, -12 }; break;
        case 2: out = { -12 }; break;
        case 3: out = { 12 }; break;
        case 4: out = { 7 }; break;
        case 5: out = { third }; break;
        case 6: out = { third, 7 }; break;
        case 7: out = { third, -5 }; break;
        case 8: out = { third, 7, sev }; break;
        default: out = { third, 7, mseven }; break;
    }
}

//==============================================================================
void SpectralShifter::prepare()
{
    window.resize (kN);
    for (int i = 0; i < kN; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * i / kN);
    inFifo.assign (kN, 0.0f); outAccum.assign (2 * kN, 0.0f); frame.assign (2 * kN, 0.0f);
    lastPhase.assign (kBins, 0.0f); mag.assign (kBins, 0.0f); freq.assign (kBins, 0.0f); env.assign (kBins, 0.0f);
    for (auto& s : sumPhase) s.assign (kBins, 0.0f);
    sMag.assign (kBins, 0.0f); sFreq.assign (kBins, 0.0f);
    outFifo.assign (kN, 0.0f);
    rover = kN - kHop;
}

float SpectralShifter::process (float in, const float* ratios, const float* gains, int nVoices, float formantRatio)
{
    const int latency = kN - kHop;
    inFifo[(size_t) rover] = in;
    const float out = outFifo[(size_t) (rover - latency)];
    if (++rover < kN) return out;
    rover = latency;

    const float pi = juce::MathConstants<float>::pi, twoPi = 2.0f * pi;
    const float expct = twoPi * kHop / kN;
    const float osamp = (float) kN / kHop;
    // analysis
    for (int k = 0; k < kN; ++k) frame[(size_t) k] = inFifo[(size_t) k] * window[(size_t) k];
    std::fill (frame.begin() + kN, frame.end(), 0.0f);
    fft.performRealOnlyForwardTransform (frame.data());
    for (int k = 0; k < kBins; ++k)
    {
        const float re = frame[(size_t) (2 * k)], im = frame[(size_t) (2 * k + 1)];
        mag[(size_t) k] = 2.0f * std::sqrt (re * re + im * im);
        const float ph = std::atan2 (im, re);
        float tmp = ph - lastPhase[(size_t) k];
        lastPhase[(size_t) k] = ph;
        tmp -= (float) k * expct;
        int qpd = (int) (tmp / pi);
        if (qpd >= 0) qpd += qpd & 1; else qpd -= qpd & 1;
        tmp -= pi * (float) qpd;
        freq[(size_t) k] = (float) k + osamp * tmp / twoPi;   // true frequency in bins
    }
    // spectral envelope (smoothed magnitude) for formant handling
    {
        const int r = 10;
        float acc = 0; int cnt = 0;
        for (int k = 0; k <= r && k < kBins; ++k) { acc += mag[(size_t) k]; ++cnt; }
        for (int k = 0; k < kBins; ++k)
        {
            env[(size_t) k] = acc / (float) cnt + 1.0e-6f;
            const int add = k + r + 1, rem = k - r;
            if (add < kBins) { acc += mag[(size_t) add]; ++cnt; }
            if (rem >= 0) { acc -= mag[(size_t) rem]; --cnt; }
        }
    }
    auto envAt = [this] (float b) {
        if (b <= 0) return env[0];
        const int i = (int) b; if (i >= kBins - 1) return env[(size_t) (kBins - 1)];
        const float f = b - (float) i; return env[(size_t) i] + f * (env[(size_t) (i + 1)] - env[(size_t) i]); };

    std::fill (frame.begin(), frame.end(), 0.0f);
    for (int v = 0; v < nVoices; ++v)
    {
        const float r = ratios[v], g = gains[v];
        std::fill (sMag.begin(), sMag.end(), 0.0f);
        std::fill (sFreq.begin(), sFreq.end(), 0.0f);
        for (int k = 0; k < kBins; ++k)
        {
            const int j = (int) ((float) k * r + 0.5f);
            if (j >= kBins) break;
            const float excite = mag[(size_t) k] / env[(size_t) k];
            sMag[(size_t) j] += excite * envAt ((float) j / formantRatio);
            sFreq[(size_t) j] = freq[(size_t) k] * r;
        }
        auto& sp = sumPhase[v];
        for (int j = 0; j < kBins; ++j)
        {
            float tmp = sFreq[(size_t) j] - (float) j;
            tmp = twoPi * tmp / osamp + (float) j * expct;
            sp[(size_t) j] += tmp;
            const float ph = sp[(size_t) j];
            frame[(size_t) (2 * j)] += g * sMag[(size_t) j] * std::cos (ph);
            frame[(size_t) (2 * j + 1)] += g * sMag[(size_t) j] * std::sin (ph);
        }
    }
    fft.performRealOnlyInverseTransform (frame.data());
    const float scale = 1.0f / (osamp * 0.75f);   // Hann^2 overlap-add at 4x (inverse transform is normalised by JUCE)
    for (int k = 0; k < kN; ++k) outAccum[(size_t) k] += window[(size_t) k] * frame[(size_t) k] * scale;
    for (int k = 0; k < kHop; ++k) outFifo[(size_t) k] = outAccum[(size_t) k];
    std::memmove (outAccum.data(), outAccum.data() + kHop, sizeof (float) * (size_t) (2 * kN - kHop));
    std::fill (outAccum.end() - kHop, outAccum.end(), 0.0f);
    for (int k = 0; k < latency; ++k) inFifo[(size_t) k] = inFifo[(size_t) (k + kHop)];
    return out;
}

//==============================================================================
void PitchTracker::prepare (double rate) { sr = rate; buf.assign (2048, 0.0f); d.assign (1024, 0.0f); xs.assign (1024, 0.0f); pos = 0; count = 0; f0 = 0; }

void PitchTracker::push (float x)
{
    buf[(size_t) pos] = x; pos = (pos + 1) % (int) buf.size();
    if (++count >= kHop) { count = 0; analyse(); }
}

void PitchTracker::analyse()
{
    const int W = 1024, half = W / 2;
    if ((int) xs.size() < W) xs.resize ((size_t) W);
    auto& x = xs;
    float rms = 0;
    for (int i = 0; i < W; ++i) { x[(size_t) i] = buf[(size_t) ((pos - W + i + (int) buf.size() * 2) % (int) buf.size())]; rms += x[(size_t) i] * x[(size_t) i]; }
    rms = std::sqrt (rms / W);
    if (rms < 0.004f) { f0 = 0; confidence = 0; return; }
    const int tauMin = juce::jmax (2, (int) (sr / 1000.0)), tauMax = juce::jmin (half - 1, (int) (sr / 65.0));
    float run = 0;
    d[0] = 1;
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        float s = 0;
        for (int j = 0; j < half; ++j) { const float df = x[(size_t) j] - x[(size_t) (j + tau)]; s += df * df; }
        run += s;
        d[(size_t) tau] = s * tau / juce::jmax (1.0e-9f, run);
    }
    int best = -1;
    for (int tau = tauMin; tau <= tauMax; ++tau)
        if (d[(size_t) tau] < 0.15f) { while (tau + 1 <= tauMax && d[(size_t) (tau + 1)] < d[(size_t) tau]) ++tau; best = tau; break; }
    if (best < 0) { f0 = 0; confidence = 0; return; }
    float t = (float) best;
    if (best > 1 && best < tauMax)
    {
        const float a = d[(size_t) (best - 1)], b = d[(size_t) best], c = d[(size_t) (best + 1)];
        const float den = a - 2 * b + c;
        if (std::abs (den) > 1.0e-9f) t += 0.5f * (a - c) / den;
    }
    f0 = (float) (sr / t);
    confidence = 1.0f - d[(size_t) best];
}

void VocoderBank::prepare (double rate)
{
    sr = rate;
    for (int b = 0; b < kBands; ++b)
    {
        m[b].reset(); c[b].reset(); m2[b].reset(); c2[b].reset(); envM[b] = 0;
        const float fc = 100.0f * std::pow (80.0f, (float) b / (kBands - 1));
        g[b] = p12::svfG (fc, sr);
    }
    att = (float) (1.0 - std::exp (-1.0 / (0.004 * sr)));
    rel = (float) (1.0 - std::exp (-1.0 / (0.04 * sr)));
}

float VocoderBank::process (float mod, float car)
{
    float out = 0, lp, bp, hp;
    const float k = 0.18f;
    for (int b = 0; b < kBands; ++b)
    {
        m[b].process (mod, g[b], k, lp, bp, hp); m2[b].process (bp, g[b], k, lp, bp, hp);
        const float a = std::abs (bp);
        envM[b] += (a - envM[b]) * (a > envM[b] ? att : rel);
        c[b].process (car, g[b], k, lp, bp, hp); c2[b].process (bp, g[b], k, lp, bp, hp);
        out += bp * envM[b];
    }
    return out * 6.0f;
}
} // namespace v4

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout Voice4Processor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "sens", 1 }, "Sens", 0.0f, 1.0f, 0.5f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "volume", 1 }, "Volume", 0.0f, 1.0f, 0.8f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "pitch", 1 }, "Pitch", -12.0f, 12.0f, 0.0f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "formant", 1 }, "Formant", -10.0f, 10.0f, 0.0f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "reverb", 1 }, "Reverb", 0.0f, 1.0f, 0.2f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "scatter", 1 }, "Scatter", 0.0f, 1.0f, 0.0f));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "autoPitch", 1 }, "Auto Pitch", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "harmony", 1 }, "Harmony", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "vocoder", 1 }, "Vocoder", false));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "apMode", 1 }, "Auto Pitch Mode", StringArray { "F.-2", "F.-1", "Auto", "FIX", "F.1" }, 2));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "apDepth", 1 }, "Auto Pitch Depth", 0.0f, 1.0f, 1.0f));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Key", StringArray { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" }, 9));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "scale", 1 }, "Scale", StringArray { "Minor", "Chromatic", "Major" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "harmType", 1 }, "Harmony Type", StringArray { "UpDownP5", "UpDown", "-Octave", "Octave", "P5", "3rd", "5th", "-5th", "7th", "-7th" }, 5));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "vocWave", 1 }, "Vocoder Waveform", 0.0f, 1.0f, 0.35f));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "fxType", 1 }, "Effect", StringArray { "Reverb", "Echo", "Delay", "Chorus" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "lowCut", 1 }, "Low Cut", StringArray { "10 Hz", "25 Hz", "50 Hz", "100 Hz" }, 1));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "gate", 1 }, "Noise Gate", StringArray { "OFF", "LOW", "MID", "HIGH" }, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "keyIn", 1 }, "MIDI Key In", true));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "bpm", 1 }, "Internal BPM", 40.0f, 300.0f, 120.0f));
    return l;
}

Voice4Processor::Voice4Processor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true).withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    noteDown.fill (0);
}

bool Voice4Processor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() && (in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono());
}

void Voice4Processor::prepareToPlay (double rate, int block)
{
    sr = rate;
    shifter.prepare();
    tracker.prepare (sr);
    vocoder.prepare (sr);
    scatter.prepare (sr);
    reverb.setSampleRate (sr); reverb.reset();
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (1, block), 2 };
    chorus.prepare (spec); chorus.reset();
    dly.setSize (2, (int) (sr * 3)); dly.clear(); dlyW = 0;
    loop.setSize (2, (int) (sr * 24)); loop.clear();
    undoBuf.setSize (2, (int) (sr * 24)); undoBuf.clear();
    wet.setSize (2, juce::jmax (1, block));
    lowCutL.reset(); lowCutR.reset();
    setLatencySamples (kN - kHop);
}

void Voice4Processor::setParam (const char* id, float plain)
{
    if (auto* p = apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (plain));
}

float Voice4Processor::targetForNote (float midi, int& outNote)
{
    const int key = (int) param ("key"), scale = (int) param ("scale");
    static const int majorSteps[7] = { 0, 2, 4, 5, 7, 9, 11 }, minorSteps[7] = { 0, 2, 3, 5, 7, 8, 10 };
    int best = juce::roundToInt (midi);
    if (scale != scChromatic)
    {
        float bestDist = 99;
        for (int o = -1; o <= 10; ++o)
            for (int s = 0; s < 7; ++s)
            {
                const int nn = o * 12 + key + (scale == scMajor ? majorSteps[s] : minorSteps[s]);
                const float dd = std::abs ((float) nn - midi);
                if (dd < bestDist) { bestDist = dd; best = nn; }
            }
    }
    outNote = best;
    return (float) best;
}

void Voice4Processor::handleLoopCmd (int cmd, double bpm)
{
    const int st = loopState.load();
    switch (cmd)
    {
        case 1:
            if (st == lpEmpty) { loopState = lpRec; loopPos = 0; loop.clear(); }
            else if (st == lpRec)
            {
                loopLen = juce::jmax (1024, loopPos); loopPos = 0; loopState = lpPlay;
                const double secs = loopLen / sr;
                float found = 0;
                for (int beats : { 2, 4, 8, 16, 32 }) { const double b = 60.0 * beats / secs; if (b >= 80 && b <= 160) { found = (float) b; break; } }
                loopBpm = found;
            }
            else if (st == lpPlay) { undoBuf.makeCopyOf (loop, true); canUndo = true; loopState = lpOverdub; }
            else if (st == lpOverdub) loopState = lpPlay;
            else if (st == lpStop) { loopPos = 0; loopState = lpPlay; }
            break;
        case 2: if (st == lpRec) handleLoopCmd (1, bpm); if (loopState.load() != lpEmpty) loopState = lpStop; break;
        case 3: loopState = lpEmpty; loop.clear(); loopLen = 0; loopPos = 0; canUndo = false; loopBpm = 0; break;
        case 4: if (canUndo) { for (int c = 0; c < 2; ++c) { juce::HeapBlock<float> tmp ((size_t) loop.getNumSamples()); std::memcpy (tmp.get(), loop.getReadPointer (c), sizeof (float) * (size_t) loop.getNumSamples());
                    loop.copyFrom (c, 0, undoBuf, c, 0, loop.getNumSamples()); undoBuf.copyFrom (c, 0, tmp.get(), loop.getNumSamples()); } } break;
        case 5: loopPos = 0; if (st != lpEmpty) loopState = lpPlay; break;
        default: break;
    }
}

void Voice4Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    const int numIn = getTotalNumInputChannels();
    double bpm = param ("bpm");
    if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) if (auto b = pos->getBpm()) bpm = *b;
    if (loopBpm.load() > 0 && ! (getPlayHead() && getPlayHead()->getPosition() && getPlayHead()->getPosition()->getBpm())) bpm = loopBpm.load();
    displayBpm = (float) bpm;

    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn()) noteDown[(size_t) m.getNoteNumber()] = 1;
        else if (m.isNoteOff()) noteDown[(size_t) m.getNoteNumber()] = 0;
        else if (m.isPitchWheel()) pitchBend = (m.getPitchWheelValue() - 8192) / 8192.0f;
    }
    midi.clear();
    int held[kMaxVoices], nHeld = 0;
    for (int i = 0; i < 128 && nHeld < kMaxVoices; ++i) if (noteDown[(size_t) i]) held[nHeld++] = i;
    heldNotes = nHeld;

    if (const int cmd = loopCmd.exchange (0)) handleLoopCmd (cmd, bpm);

    const float sens = juce::Decibels::decibelsToGain (-12.0f + param ("sens") * 36.0f);
    const bool ap = param ("autoPitch") > 0.5f, harm = param ("harmony") > 0.5f, voc = param ("vocoder") > 0.5f, keyIn = param ("keyIn") > 0.5f;
    const int apMode = (int) param ("apMode"), scale = (int) param ("scale");
    const float formantRatio = std::pow (2.0f, param ("formant") / 10.0f * 0.75f);
    const float pitchSemis = param ("pitch") + pitchBend * 2.0f;
    static const float lowCuts[4] = { 10, 25, 50, 100 };
    const float lcG = p12::svfG (lowCuts[juce::jlimit (0, 3, (int) param ("lowCut"))], sr);
    static const float gateDb[4] = { -200, -54, -42, -30 };
    const float gateThr = juce::Decibels::decibelsToGain (gateDb[juce::jlimit (0, 3, (int) param ("gate"))]);
    std::vector<int> intervals; if (harm) harmonyIntervals ((int) param ("harmType"), scale == scMinor, intervals);
    const float w = param ("vocWave");

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : L;
    float pk = 0;
    for (int i = 0; i < n; ++i)
    {
        float x = (numIn > 1 ? 0.5f * (L[i] + R[i]) : L[i]) * sens;
        pk = juce::jmax (pk, std::abs (x));
        float lp, bp, hp;
        lowCutL.process (x, lcG, 1.4f, lp, bp, hp); x = hp;
        gateEnv += (std::abs (x) - gateEnv) * 0.002f;
        gateGain += ((gateEnv > gateThr ? 1.0f : 0.0f) - gateGain) * 0.002f;
        x *= gateGain;
        tracker.push (x);

        // ---- pitch targets
        const float f0 = tracker.f0;
        const float midiIn = f0 > 0 ? 69.0f + 12.0f * std::log2 (f0 / 440.0f) : -1.0f;
        if (midiIn > 0) detectedNote = midiIn;
        float ratios[kMaxVoices] = { 1, 1, 1, 1 }, gains[kMaxVoices] = { 1, 0.7f, 0.7f, 0.7f };
        int nv = 1;
        float baseSemis = 0;         // shift applied to the main voice (semitones)
        int targetNote = -1;
        if (midiIn > 0)
        {
            if (ap && apMode == apAuto) { targetForNote (midiIn, targetNote); baseSemis = ((float) targetNote - midiIn) * param ("apDepth"); }
            else if (ap)
            {
                static const int octs[5] = { -24, -12, 0, 0, 12 };
                targetNote = (keyIn && nHeld > 0) ? held[0] : 48 + (int) param ("key") + octs[apMode];
                baseSemis = (float) targetNote - midiIn;
            }
        }
        if (ap && keyIn && nHeld > 0 && midiIn > 0 && apMode != apAuto)
        {
            nv = nHeld;
            for (int v = 0; v < nHeld; ++v) ratios[v] = std::pow (2.0f, ((float) held[v] - midiIn + pitchSemis) / 12.0f);
        }
        else
        {
            const float target = std::pow (2.0f, (baseSemis + pitchSemis) / 12.0f);
            ratioSm += (target - ratioSm) * 0.003f;
            ratios[0] = ratioSm;
            for (size_t h = 0; h < intervals.size() && nv < kMaxVoices; ++h) ratios[nv++] = ratioSm * std::pow (2.0f, intervals[h] / 12.0f);
        }

        float y;
        const float shifted = shifter.process (x, ratios, gains, nv, formantRatio);
        if (voc)
        {
            // carrier notes: MIDI chord > auto-pitch target > detected pitch snapped to the key
            float notes[kMaxVoices]; int nc = 0;
            if (nHeld > 0) for (int v = 0; v < nHeld; ++v) notes[nc++] = (float) held[v];
            else
            {
                int tn = targetNote;
                if (tn < 0 && midiIn > 0) targetForNote (midiIn, tn);
                if (tn < 0) tn = (int) detectedNote.load() > 0 ? juce::roundToInt (detectedNote.load()) : 48;
                notes[nc++] = (float) tn + pitchSemis;
                for (size_t h = 0; h < intervals.size() && nc < kMaxVoices; ++h) notes[nc++] = (float) tn + pitchSemis + (float) intervals[h];
            }
            float car = 0;
            for (int v = 0; v < nc; ++v)
            {
                carPh[v] += (float) (440.0 * std::pow (2.0, (notes[v] - 69.0) / 12.0) / sr);
                carPh[v] -= std::floor (carPh[v]);
                const float ph = carPh[v];
                const float saw = 2.0f * ph - 1.0f, sq = ph < 0.5f ? 1.0f : -1.0f;
                float s;
                if (w < 0.25f) s = saw - (1.0f - w * 4.0f) * 0.8f * std::sin (ph * juce::MathConstants<float>::twoPi);
                else if (w < 0.5f) { const float a = (w - 0.25f) * 4.0f; s = saw * (1 - a) + sq * a; }
                else if (w < 0.75f) { const float duty = 0.5f - (w - 0.5f) * 1.6f; s = ph < duty ? 1.0f : -1.0f; }
                else { const float a = (w - 0.75f) * 4.0f; const float pulse = ph < 0.1f ? 1.0f : -1.0f; s = pulse * (1 - a) + (rng.nextFloat() * 2 - 1) * a; }
                car += s * 0.5f;
            }
            y = vocoder.process (x, car);
        }
        else y = shifted;
        L[i] = y; if (R != L) R[i] = y;
    }
    peak = juce::jmax (peak.load() * 0.85f, pk);

    // ---- looper (records the voice output, plays back with scatter)
    if (wet.getNumSamples() < n) wet.setSize (2, n, false, false, true);
    wet.clear();
    const int st = loopState.load();
    for (int i = 0; i < n; ++i)
    {
        if (st == lpRec)
        {
            if (loopPos < loop.getNumSamples()) { loop.setSample (0, loopPos, L[i]); loop.setSample (1, loopPos, R[i]); ++loopPos; }
            else { loopCmd = 1; }
        }
        else if ((st == lpPlay || st == lpOverdub) && loopLen > 0)
        {
            wet.setSample (0, i, loop.getSample (0, loopPos)); wet.setSample (1, i, loop.getSample (1, loopPos));
            if (st == lpOverdub) { loop.addSample (0, loopPos, L[i]); loop.addSample (1, loopPos, R[i]); }
            loopPos = (loopPos + 1) % loopLen;
        }
    }
    const float sc = param ("scatter");
    if (sc > 0.01f)
    {
        // dial: first part picks the type (10 phases), position within the phase is the depth
        const int phase = juce::jlimit (0, 9, (int) (sc * 10.0f));
        const float depth = 0.3f + 0.7f * (sc * 10.0f - phase);
        scatter.process (wet.getWritePointer (0), wet.getWritePointer (1), n, g6::fxScatter, phase / 9.0f, depth, (phase % 3) / 2.0f, true, bpm);
    }
    for (int c = 0; c < 2; ++c) buffer.addFrom (c, 0, wet, c, 0, n);

    // ---- reverb / echo / delay / chorus
    const float amt = param ("reverb");
    const int fx = (int) param ("fxType");
    if (amt > 0.005f)
    {
        if (fx == 0)
        {
            juce::Reverb::Parameters p; p.roomSize = 0.75f; p.damping = 0.4f; p.wetLevel = amt * 0.8f; p.dryLevel = 1.0f; p.width = 1.0f;
            reverb.setParameters (p); reverb.processStereo (L, R, n);
        }
        else if (fx == 3)
        {
            chorus.setRate (0.8f); chorus.setDepth (0.4f); chorus.setCentreDelay (9.0f); chorus.setFeedback (0.1f); chorus.setMix (amt * 0.6f);
            float* ch[2] = { L, R }; juce::dsp::AudioBlock<float> blk (ch, 2, (size_t) n);
            chorus.process (juce::dsp::ProcessContextReplacing<float> (blk));
        }
        else
        {
            const double d = fx == 1 ? 0.32 * sr : 0.75 * 60.0 / bpm * sr;   // echo fixed / tempo delay dotted 8th
            const int size = dly.getNumSamples();
            float lp, bp, hp;
            for (int i = 0; i < n; ++i)
            {
                const int rp = (int) ((dlyW - d + size * 2)) % size;
                float wl = dly.getSample (0, rp), wr = dly.getSample (1, rp);
                if (fx == 1) { echoLp.process (wl, p12::svfG (3000.0f, sr), 1.0f, lp, bp, hp); wl = lp; }
                dly.setSample (0, dlyW, L[i] + wr * 0.5f); dly.setSample (1, dlyW, R[i] + wl * 0.5f);
                dlyW = (dlyW + 1) % size;
                L[i] += wl * amt; R[i] += wr * amt;
            }
        }
    }
    const float vol = param ("volume"), g = vol * vol * 1.4f;
    for (int i = 0; i < n; ++i) { L[i] = std::tanh (L[i] * g); if (R != L) R[i] = std::tanh (R[i] * g); }
}

void Voice4Processor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto x = apvts.copyState().createXml()) copyXmlToBinary (*x, dest);
}

void Voice4Processor::setStateInformation (const void* data, int size)
{
    if (auto x = getXmlFromBinary (data, size)) if (x->hasTagName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*x));
}

juce::AudioProcessorEditor* Voice4Processor::createEditor() { return lbskin::framed (new Voice4Editor (*this)); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Voice4Processor(); }
