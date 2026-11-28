#include "Engine.h"

namespace p12
{
static const char* kParamNames[kParams] = { "LEVEL", "PITCH", "TIME", "LPF", "HPF", "FX SEND",
                                            "ATTACK", "RELEASE", "PAN", "TUNE", "VELOCITY", "MOD",
                                            "PLAY MODE", "LOOP LEN", "SLIDE", "START", "END", "MIDI CH",
                                            "SC SEND", "SC DUCK", "FILTER ENV", "F.ENV DECAY", "INSERT FX", "INSERT AMT" };

const char* paramName (int p) { return kParamNames[juce::jlimit (0, kParams - 1, p)]; }

float paramDefault (int p)
{
    switch (p)
    {
        case pLevel: return 0.8f;
        case pTime: return 1.0f;
        case pLpf: return 1.0f;
        case pRel: return 0.15f;
        case pVel: return 0.7f;
        case pLoopLen: return 0.25f;
        case pEnd: return 1.0f;
        case pFEnvDec: return 0.3f;
        case pInsAmt: return 0.5f;
        default: return 0.0f;
    }
}

float paramMin (int p)
{
    switch (p)
    {
        case pPitch: return -24.0f;
        case pPan: return -1.0f;
        case pTune: return -100.0f;
        default: return 0.0f;
    }
}

float paramMax (int p)
{
    switch (p)
    {
        case pPitch: return 24.0f;
        case pTune: return 100.0f;
        case pMode: return 2.0f;
        case pMidiCh: return 16.0f;
        case pInsType: return (float) (kInsertTypes - 1);
        default: return 1.0f;
    }
}

bool paramIsStepped (int p) { return p == pPitch || p == pMode || p == pMidiCh || p == pInsType; }

juce::String formatParam (int p, float v)
{
    switch (p)
    {
        case pPitch:
        case pTune: return (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v));
        case pPan:
        {
            const int i = juce::roundToInt (v * 50);
            return i == 0 ? juce::String ("C") : (i < 0 ? "L" + juce::String (-i) : "R" + juce::String (i));
        }
        case pMode:
        {
            static const char* m[] = { "ONE", "KEY", "LOOP" };
            return m[juce::jlimit (0, 2, juce::roundToInt (v))];
        }
        case pMidiCh: { const int c = juce::roundToInt (v); return c == 0 ? juce::String ("OFF") : juce::String (c); }
        case pInsType:
        {
            static const char* t[] = { "OFF", "DRIVE", "CRUSH", "RING" };
            return t[juce::jlimit (0, kInsertTypes - 1, juce::roundToInt (v))];
        }
        default: return juce::String (juce::roundToInt (v * 100));
    }
}

static const char* kPadLabels[kPads] = { ".", "0", "ENTER", "1", "2", "3", "4", "5", "6", "7", "8", "9" };
const char* padLabel (int pad) { return kPadLabels[juce::jlimit (0, kPads - 1, pad)]; }

int padDigit (int pad)
{
    if (pad == 1) return 0;
    if (pad >= 3 && pad <= 11) return pad - 2;
    return -1;
}

int paramForPad (int pad, int page)
{
    static const int map1[kPads] = { pTune, pVel, pMod, pAtk, pRel, pPan, pLpf, pHpf, pSend, pLevel, pPitch, pTime };
    static const int map2[kPads] = { pFEnvAmt, pFEnvDec, pInsType, pScSend, pScDuck, pInsAmt, pStart, pEnd, pMidiCh, pMode, pLoopLen, pSlide };
    pad = juce::jlimit (0, kPads - 1, pad);
    return page == 0 ? map1[pad] : map2[pad];
}

void Sample::computePeaks()
{
    const int n = buf.getNumSamples();
    peaks.assign (256, 0.0f);
    if (n < 2) return;
    for (int b = 0; b < 256; ++b)
    {
        const int a = (int) ((juce::int64) n * b / 256);
        const int e = juce::jmax (a + 1, (int) ((juce::int64) n * (b + 1) / 256));
        float m = 0;
        for (int c = 0; c < buf.getNumChannels(); ++c)
            m = juce::jmax (m, buf.getMagnitude (c, a, e - a));
        peaks[(size_t) b] = m;
    }
}

SamplePtr loadSampleFile (const juce::File& f)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr)
        return nullptr;
    auto s = std::make_shared<Sample>();
    const int len = (int) juce::jmin<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * 30.0));
    const int ch = (int) juce::jlimit (1u, 2u, r->numChannels);
    s->buf.setSize (ch, juce::jmax (len, 2));
    s->buf.clear();
    r->read (&s->buf, 0, len, 0, true, ch > 1);
    s->rate = r->sampleRate;
    s->name = f.getFileNameWithoutExtension().toUpperCase().substring (0, 12);
    s->path = f.getFullPathName();
    s->computePeaks();
    return s;
}

std::vector<int> detectOnsets (const Sample& s, int maxSlices)
{
    const int n = s.buf.getNumSamples();
    const int hop = 256;
    const int frames = n / hop;
    std::vector<float> energy ((size_t) juce::jmax (frames, 1), 0.0f);
    for (int f = 0; f < frames; ++f)
    {
        float e = 0;
        for (int c = 0; c < s.buf.getNumChannels(); ++c)
        {
            const float* d = s.buf.getReadPointer (c, f * hop);
            for (int i = 0; i < hop; ++i) e += d[i] * d[i];
        }
        energy[(size_t) f] = std::sqrt (e / hop);
    }
    // positive flux
    std::vector<std::pair<float, int>> cands;
    const int minGap = juce::jmax (1, (int) (0.06 * s.rate / hop));
    for (int f = 1; f < frames - 1; ++f)
    {
        const float flux = energy[(size_t) f] - energy[(size_t) f - 1];
        if (flux > 0.01f && flux >= energy[(size_t) f + 1] - energy[(size_t) f])
            cands.push_back ({ flux, f });
    }
    std::sort (cands.begin(), cands.end(), [] (auto& a, auto& b) { return a.first > b.first; });
    std::vector<int> picked { 0 };
    for (auto& c : cands)
    {
        if ((int) picked.size() >= maxSlices) break;
        bool ok = true;
        for (int pk : picked) if (std::abs (pk - c.second) < minGap) { ok = false; break; }
        if (ok) picked.push_back (c.second);
    }
    std::sort (picked.begin(), picked.end());
    std::vector<int> out;
    for (int f : picked) out.push_back (f * hop);
    return out;
}

//==============================================================================
void Voice::start (SamplePtr smp, int g, int p, int noteKey, const VoiceParams& vp, double sr, uint64_t a)
{
    s = std::move (smp);
    group = g; pad = p; age = a; key = noteKey;
    active = s != nullptr && s->buf.getNumSamples() > 2;
    if (! active) return;
    stereo = s->buf.getNumChannels() > 1;

    const float* P = vp.p;
    const double semis = P[pPitch] + P[pTune] / 100.0 + vp.semis;
    inc = s->rate / sr * std::pow (2.0, semis / 12.0);
    const int len = s->buf.getNumSamples();
    const double rs = juce::jlimit (0.0, 1.0, (double) P[pStart]) * (len - 2);
    double re = juce::jlimit (0.0, 1.0, (double) P[pEnd]) * (len - 2);
    if (re <= rs + 32) re = juce::jmin ((double) len - 2, rs + 32);
    regionEnd = re;
    mode = juce::jlimit (0, 2, juce::roundToInt (P[pMode]));
    endPos = rs + juce::jlimit (0.02, 1.0, (double) P[pTime]) * (re - rs);
    loopLen = juce::jmax (64.0, juce::jlimit (0.005, 1.0, (double) P[pLoopLen]) * (re - rs));
    loopStart = rs + juce::jlimit (0.0, 1.0, (double) P[pSlide]) * juce::jmax (0.0, (re - rs) - loopLen);
    pos = mode == modeLoop ? loopStart : rs;

    const float vel = 1.0f - P[pVel] + P[pVel] * vp.vel;
    const float gain = P[pLevel] * P[pLevel] * 1.4f * vel * vp.groupGain;
    const float pan = juce::jlimit (-1.0f, 1.0f, P[pPan]);
    const float ang = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
    gainL = gain * std::cos (ang) * 1.4142f;
    gainR = gain * std::sin (ang) * 1.4142f;
    send = juce::jlimit (0.0f, 1.0f, P[pSend] + vp.groupSend);
    duckAmt = juce::jlimit (0.0f, 1.0f, P[pScDuck]);

    const float atkSec = P[pAtk] * P[pAtk] * 1.5f;
    atkInc = atkSec < 0.0005f ? 1.0f : (float) (1.0 / (atkSec * sr));
    env = atkInc >= 1.0f ? 1.0f : 0.0f;
    stage = env >= 1.0f ? 1 : 0;
    const float relSec = 0.005f + P[pRel] * P[pRel] * 3.0f;
    relMul = (float) std::exp (std::log (0.0005) / (relSec * sr));

    useLp = P[pLpf] < 0.995f;
    useHp = P[pHpf] > 0.005f;
    gLp = svfG (20.0f * std::pow (1000.0f, P[pLpf]), sr);
    gHp = svfG (20.0f * std::pow (1000.0f, P[pHpf]), sr);
    lpL.reset(); lpR.reset(); hpL.reset(); hpR.reset();

    decim = 1 + (int) (P[pMod] * P[pMod] * 40.0f);
    decimCount = 0;

    // filter envelope: cutoff starts at LPF and closes by AMT over DECAY (plucks / snappy hats)
    sampleRate = sr;
    lpfBase = P[pLpf];
    fenvAmt = juce::jlimit (0.0f, 1.0f, P[pFEnvAmt]);
    fenv = 1.0f;
    fenvCount = 0;
    const float decSec = 0.01f + P[pFEnvDec] * P[pFEnvDec] * 2.0f;
    fenvMul = (float) std::exp (std::log (0.001) / (decSec * sr));
    if (fenvAmt > 0.001f) useLp = true;

    insType = juce::jlimit (0, kInsertTypes - 1, juce::roundToInt (P[pInsType]));
    insAmt = juce::jlimit (0.0f, 1.0f, P[pInsAmt]);
    ringPh = 0.0f;
    ringInc = (float) ((30.0 + insAmt * insAmt * 1500.0) / sr);
    crushDiv = 1 + (int) (insAmt * 24.0f);
    crushCount = 0;
    fading = false;
    fade = 1.0f;
}

void Voice::render (float& outL, float& outR, float& sendL, float& sendR, float duck) noexcept
{
    if (mode == modeLoop && stage < 2 && pos >= loopStart + loopLen) pos -= loopLen;
    const int i0 = (int) pos;
    if (i0 >= (int) regionEnd || i0 >= s->buf.getNumSamples() - 1) { active = false; return; }
    const float fr = (float) (pos - i0);

    float l, r;
    if (decim > 1 && (decimCount++ % decim) != 0)
    {
        l = holdL; r = holdR;
    }
    else
    {
        const float* d0 = s->buf.getReadPointer (0);
        l = d0[i0] + fr * (d0[i0 + 1] - d0[i0]);
        if (stereo)
        {
            const float* d1 = s->buf.getReadPointer (1);
            r = d1[i0] + fr * (d1[i0 + 1] - d1[i0]);
        }
        else r = l;
        if (decim > 1)
        {
            l = std::round (l * 24.0f) / 24.0f;
            r = std::round (r * 24.0f) / 24.0f;
        }
        holdL = l; holdR = r;
    }

    float lp, bp, hp;
    if (fenvAmt > 0.001f)
    {
        fenv *= fenvMul;
        if ((fenvCount++ & 31) == 0)
        {
            const float norm = juce::jlimit (0.0f, 1.0f, lpfBase - fenvAmt * (1.0f - fenv));
            gLp = svfG (20.0f * std::pow (1000.0f, norm), sampleRate);
        }
    }
    if (useLp)
    {
        lpL.process (l, gLp, 1.2f, lp, bp, hp); l = lp;
        lpR.process (r, gLp, 1.2f, lp, bp, hp); r = lp;
    }
    if (useHp)
    {
        hpL.process (l, gHp, 1.2f, lp, bp, hp); l = hp;
        hpR.process (r, gHp, 1.2f, lp, bp, hp); r = hp;
    }

    switch (insType)
    {
        case insDrive:
        {
            const float d = 1.0f + insAmt * insAmt * 30.0f, n = 1.0f / std::tanh (d);
            l = std::tanh (l * d) * n; r = std::tanh (r * d) * n;
            break;
        }
        case insCrush:
        {
            if ((crushCount++ % crushDiv) == 0)
            {
                const float steps = 4.0f + (1.0f - insAmt) * 60.0f;
                crushL = std::round (l * steps) / steps; crushR = std::round (r * steps) / steps;
            }
            l = crushL; r = crushR;
            break;
        }
        case insRing:
        {
            ringPh += ringInc; if (ringPh >= 1.0f) ringPh -= 1.0f;
            const float m = std::sin (ringPh * juce::MathConstants<float>::twoPi);
            l = l * (1.0f - insAmt * 0.5f) + l * m * insAmt; r = r * (1.0f - insAmt * 0.5f) + r * m * insAmt;
            break;
        }
        default: break;
    }

    if (stage == 0)
    {
        env += atkInc;
        if (env >= 1.0f) { env = 1.0f; stage = 1; }
    }
    if (stage < 2 && mode != modeLoop && pos >= endPos) stage = 2;
    if (stage == 2)
    {
        env *= relMul;
        if (env < 0.0005f) { active = false; return; }
    }
    float g = env * (1.0f - duck * duckAmt);
    if (fading)
    {
        fade -= fadeStep;
        if (fade <= 0.0f) { active = false; return; }
        g *= fade;
    }

    l *= g; r *= g;
    outL += l * gainL; outR += r * gainR;
    sendL += l * gainL * send; sendR += r * gainR * send;
    pos += inc;
}
} // namespace p12
