#include "Grain6Fx.h"

namespace g6
{
static const char* kNames[kNumMfx] = { "DJFX Looper", "Chromatic PS", "Sync Delay", "Filter+Drive", "Scatter", "Isolator", "Resonator", "Stopper",
                                       "Super Filter", "Vinyl Sim", "Cassette Sim", "Lo-fi", "Reverb", "Chorus", "Flanger", "Phaser", "Tremolo/Pan",
                                       "Ring Mod", "Crusher", "Compressor" };
static const char* kShort[kNumMfx] = { "LooP", "PtCH", "dLy", "FLtr", "SCAt", "iSo", "rES", "StoP", "S.FLt", "vny", "CSt", "LoFi", "rEv",
                                       "Cho", "FLnG", "PhAS", "trEn", "rinG", "CrSh", "CoNP" };
static const char* kCtrl[kNumMfx][3] = { { "LENGTH", "SPEED", "LOOP SW" }, { "PITCH1", "PITCH2", "BALANCE" }, { "TIME", "FEEDBACK", "LEVEL" },
    { "CUTOFF", "RESONANCE", "DRIVE" }, { "TYPE", "DEPTH", "SCATTER" }, { "LOW", "MID", "HIGH" }, { "ROOT", "BRIGHT", "FEEDBACK" },
    { "DEPTH", "RATE", "RESONANCE" }, { "CUTOFF", "RESONANCE", "FLT TYPE" }, { "FREQUENCY", "NOISE", "WOW FLUT" }, { "TONE", "HISS", "AGE" },
    { "PRE FILT", "LOFI TYPE", "TONE" }, { "TYPE", "TIME", "LEVEL" }, { "DEPTH", "RATE", "BALANCE" }, { "DEPTH", "RATE", "MANUAL" },
    { "DEPTH", "RATE", "MANUAL" }, { "DEPTH", "RATE", "TYPE" }, { "FREQUENCY", "SENS", "BALANCE" }, { "FILTER", "RATE", "BALANCE" },
    { "SUSTAIN", "ATTACK", "RATIO" } };

const char* mfxName (int t) { return kNames[juce::jlimit (0, kNumMfx - 1, t)]; }
const char* mfxShort (int t) { return kShort[juce::jlimit (0, kNumMfx - 1, t)]; }
const char* mfxCtrl (int t, int k) { return kCtrl[juce::jlimit (0, kNumMfx - 1, t)][juce::jlimit (0, 2, k)]; }

void Mfx::prepare (double s)
{
    sr = s;
    size = (int) (sr * 4.0);
    buf.setSize (2, size);
    reverb.setSampleRate (sr);
    juce::dsp::ProcessSpec spec { sr, 4096, 2 };
    comp.prepare (spec);
    reset();
}

void Mfx::reset()
{
    buf.clear(); w = 0; rp = 0; phase = 0; t = 0; rate = 1; lfo = 0; mix = 0; env = 0; frozen = false; hold = 0;
    fL.reset(); fR.reset(); f2L.reset(); f2R.reset(); f3L.reset(); f3R.reset();
    std::fill (&ap[0][0], &ap[0][0] + 12, 0.0f);
    reverb.reset(); comp.reset();
}

void Mfx::process (float* L, float* R, int n, int type, float c1, float c2, float c3, bool on, double bpm)
{
    if (type != lastType) { reset(); lastType = type; }
    float* bl = buf.getWritePointer (0); float* br = buf.getWritePointer (1);
    const double beat = 60.0 / bpm * sr;
    auto rd = [&] (const float* b, double pos) { while (pos < 0) pos += size; while (pos >= size) pos -= size;
                                                  const int i0 = (int) pos; const float fr = (float) (pos - i0); return b[i0] + fr * (b[(i0 + 1) % size] - b[i0]); };
    const float pi2 = juce::MathConstants<float>::twoPi;

    if (type == fxReverb && on)
    {
        // whole-block juce reverb into temp copies
        juce::Reverb::Parameters p; p.roomSize = 0.3f + c1 * 0.69f; p.damping = 1.0f - c2; p.wetLevel = c3; p.dryLevel = 1.0f; p.width = 1.0f;
        reverb.setParameters (p);
        reverb.processStereo (L, R, n);
        return;
    }
    if (type == fxCompressor && on)
    {
        comp.setThreshold (-40.0f * c1); comp.setAttack (0.5f + c2 * 80.0f); comp.setRatio (1.0f + c3 * 19.0f); comp.setRelease (120.0f);
        float* ch[2] = { L, R };
        juce::dsp::AudioBlock<float> blk (ch, 2, (size_t) n);
        comp.process (juce::dsp::ProcessContextReplacing<float> (blk));
        const float makeup = juce::Decibels::decibelsToGain (c1 * 20.0f * (1.0f - 1.0f / (1.0f + c3 * 19.0f)));
        for (int i = 0; i < n; ++i) { L[i] *= makeup; R[i] *= makeup; }
        return;
    }

    for (int i = 0; i < n; ++i)
    {
        const float inL = L[i], inR = R[i];
        if (! frozen) { bl[w] = inL; br[w] = inR; w = (w + 1) % size; }
        mix += ((on ? 1.0f : 0.0f) - mix) * 0.003f;
        if (mix < 0.0005f && ! on) { frozen = false; continue; }
        float oL = inL, oR = inR;
        float lp, bp, hp;
        switch (type)
        {
            case fxLooper:
            {
                static const double lens[] = { 0.125, 0.25, 0.5, 1.0, 2.0, 4.0 };
                const double len = juce::jmax (64.0, lens[juce::jlimit (0, 5, (int) (c1 * 5.999f))] * beat);
                const bool loopOn = on && c3 > 0.5f;
                if (loopOn && ! frozen) { frozen = true; loopStart = (int) (w - len); phase = 0; }
                if (! loopOn) frozen = false;
                if (frozen)
                {
                    const double speed = c2 < 0.5f ? 0.5 + c2 : 1.0 + (c2 - 0.5) * 2.0;
                    const float edge = (float) juce::jmin (1.0, juce::jmin (phase, len - phase) / 64.0);
                    oL = rd (bl, loopStart + phase) * edge; oR = rd (br, loopStart + phase) * edge;
                    phase += speed; if (phase >= len) phase -= len;
                }
                break;
            }
            case fxChromPS:
            {
                // two pitch shifters (delay-line, two crossfaded taps each)
                auto shift = [&] (const float* b, float semis, double& ph) {
                    const double ratio = std::pow (2.0, semis / 12.0), win = 0.06 * sr;
                    ph += (1.0 - ratio) / win; ph -= std::floor (ph);
                    const double d1 = ph * win + 2, d2 = std::fmod (ph + 0.5, 1.0) * win + 2;
                    const float g1 = std::sin ((float) ph * juce::MathConstants<float>::pi), g2 = std::sin ((float) std::fmod (ph + 0.5, 1.0) * juce::MathConstants<float>::pi);
                    return rd (b, w - d1) * g1 + rd (b, w - d2) * g2; };
                const float p1 = std::round ((c1 - 0.5f) * 24.0f), p2 = std::round ((c2 - 0.5f) * 24.0f);
                double ph1 = phase, ph2 = rp;
                const float aL = shift (bl, p1, ph1), aR = shift (br, p1, phase);
                const float bL = shift (bl, p2, ph2), bR = shift (br, p2, rp);
                oL = aL * (1.0f - c3) + bL * c3; oR = aR * (1.0f - c3) + bR * c3;
                break;
            }
            case fxSyncDelay:
            {
                static const double divs[] = { 0.25, 0.375, 0.5, 0.75, 1.0, 1.5, 2.0 };
                const double d = divs[juce::jlimit (0, 6, (int) (c1 * 6.999f))] * beat;
                const float wl = rd (bl, w - 1 - d), wr = rd (br, w - 1 - d);
                bl[(w - 1 + size) % size] += wr * c2 * 0.9f; br[(w - 1 + size) % size] += wl * c2 * 0.9f;  // ping-pong feedback
                oL = inL + wl * c3; oR = inR + wr * c3;
                break;
            }
            case fxFilterDrive:
            {
                const float g = p12::svfG (40.0f * std::pow (400.0f, c1), sr), k = 2.0f - c2 * 1.9f, dr = 1.0f + c3 * 20.0f;
                fL.process (inL, g, k, lp, bp, hp); oL = std::tanh (lp * dr) / std::sqrt (dr);
                fR.process (inR, g, k, lp, bp, hp); oR = std::tanh (lp * dr) / std::sqrt (dr);
                break;
            }
            case fxScatter:
            {
                const double step = beat / (c3 < 0.33f ? 2.0 : c3 < 0.66f ? 4.0 : 8.0);
                if (t >= step || t == 0) { t = 0; scatterSlot = rnd.nextFloat() < c2 ? 1 + (int) (rnd.nextFloat() * (2 + c1 * 3)) : 0; }
                const double inStep = t; t += 1.0;
                switch (scatterSlot)
                {
                    case 1: oL = rd (bl, w - step - 1 + inStep); oR = rd (br, w - step - 1 + inStep); break;                    // repeat previous slice
                    case 2: oL = rd (bl, w - 1 - inStep * 2); oR = rd (br, w - 1 - inStep * 2); break;                          // reverse
                    case 3: oL = rd (bl, w - 1 - inStep * 0.5); oR = rd (br, w - 1 - inStep * 0.5); break;                      // half speed
                    case 4: if (inStep > step * 0.5) { oL = oR = 0; } break;                                                     // gate
                    default: break;
                }
                break;
            }
            case fxIsolator:
            {
                const float gl = p12::svfG (250.0f, sr), gh = p12::svfG (2500.0f, sr);
                auto band = [&] (float x, p12::SVF& a, p12::SVF& b) { float l1, b1, h1, l2, b2, h2; a.process (x, gl, 1.4f, l1, b1, h1); b.process (x, gh, 1.4f, l2, b2, h2);
                    const float mid = x - l1 - h2; auto gn = [] (float c) { return c < 0.5f ? c * 2.0f : 1.0f + (c - 0.5f) * 2.0f; };
                    return l1 * gn (c1) + mid * gn (c2) + h2 * gn (c3); };
                oL = band (inL, fL, f2L); oR = band (inR, fR, f2R);
                break;
            }
            case fxResonator:
            {
                const double root = 440.0 * std::pow (2.0, ((36 + c1 * 36) - 69) / 12.0);
                const double ratios[3] = { 1.0, 1.4983, 2.0 };
                float sL = 0, sR = 0;
                for (int k = 0; k < 3; ++k)
                {
                    const double d = sr / (root * ratios[k]);
                    const float yl = rd (bl, w - 1 - d), yr = rd (br, w - 1 - d);
                    combL[k] += (yl - combL[k]) * (0.2f + c2 * 0.8f); combR[k] += (yr - combR[k]) * (0.2f + c2 * 0.8f);
                    sL += combL[k]; sR += combR[k];
                }
                bl[(w - 1 + size) % size] += sL * c3 * 0.3f; br[(w - 1 + size) % size] += sR * c3 * 0.3f;
                oL = inL * 0.5f + sL * 0.6f; oR = inR * 0.5f + sR * 0.6f;
                break;
            }
            case fxStopper:
            {
                const double cycle = beat * (c2 < 0.33f ? 1.0 : c2 < 0.66f ? 2.0 : 4.0);
                const double pos = std::fmod (t, cycle); t += 1.0;
                const double stopLen = cycle * (0.2 + c1 * 0.75);
                if (pos < 1.0) { rp = 0; rate = 1; }
                const double startStop = cycle - stopLen;
                if (pos > startStop) rate = juce::jmax (0.0, 1.0 - (pos - startStop) / stopLen);
                rp += 1.0 - rate;
                oL = rd (bl, w - 1 - rp) * (float) juce::jmin (1.0, rate * 3.0); oR = rd (br, w - 1 - rp) * (float) juce::jmin (1.0, rate * 3.0);
                if (c3 > 0.05f) { const float g = p12::svfG (200.0f + (float) rate * 8000.0f, sr); fL.process (oL, g, 2.0f - c3 * 1.8f, lp, bp, hp); oL = lp; fR.process (oR, g, 2.0f - c3 * 1.8f, lp, bp, hp); oR = lp; }
                break;
            }
            case fxSuperFilter:
            {
                const float g = p12::svfG (30.0f * std::pow (600.0f, c1), sr), k = 2.0f - c2 * 1.95f;
                fL.process (inL, g, k, lp, bp, hp); oL = c3 < 0.33f ? lp : c3 < 0.66f ? bp * 1.5f : hp;
                fR.process (inR, g, k, lp, bp, hp); oR = c3 < 0.33f ? lp : c3 < 0.66f ? bp * 1.5f : hp;
                break;
            }
            case fxVinyl:
            case fxCassette:
            {
                lfo += (type == fxVinyl ? 0.55 : 0.9) / sr;
                const float wob = (type == fxVinyl ? c3 : c3 * 0.8f) * (float) (std::sin (lfo * 6.2831853) * 0.002 * sr + std::sin (lfo * 41.0) * 0.0004 * sr);
                float l = rd (bl, w - 1 - 0.004 * sr - wob), r = rd (br, w - 1 - 0.004 * sr - wob);
                const float bw = type == fxVinyl ? 1.0f - c1 : c1;
                const float g = p12::svfG (type == fxVinyl ? 12000.0f - bw * 9000.0f : 2000.0f + bw * 12000.0f, sr);
                fL.process (l, g, 1.2f, lp, bp, hp); l = lp; fR.process (r, g, 1.2f, lp, bp, hp); r = lp;
                if (type == fxVinyl) { f2L.process (l, p12::svfG (60.0f + bw * 300.0f, sr), 1.0f, lp, bp, hp); l = hp; f2R.process (r, p12::svfG (60.0f + bw * 300.0f, sr), 1.0f, lp, bp, hp); r = hp; }
                const float nz = (rnd.nextFloat() * 2 - 1) * c2 * (type == fxVinyl ? 0.02f : 0.04f);
                const float crack = type == fxVinyl && rnd.nextFloat() < c2 * 0.0006f ? (rnd.nextFloat() * 2 - 1) * 0.6f : 0.0f;
                if (type == fxCassette) { const float sat = 1.0f + c3 * 3.0f; l = std::tanh (l * sat) / sat; r = std::tanh (r * sat) / sat; }
                oL = l + nz + crack; oR = r + nz + crack;
                break;
            }
            case fxLofi:
            case fxCrusher:
            {
                const int div = 1 + (int) ((type == fxLofi ? c2 : c2) * 30.0f);
                if (hold++ % div == 0)
                {
                    const float steps = type == fxLofi ? 8.0f + (1.0f - c2) * 200.0f : 4.0f + (1.0f - c2) * 60.0f;
                    float l = inL, r = inR;
                    if (type == fxLofi) { const float g = p12::svfG (500.0f + (1.0f - c1) * 15000.0f, sr); fL.process (l, g, 1.0f, lp, bp, hp); l = lp; fR.process (r, g, 1.0f, lp, bp, hp); r = lp; }
                    holdL = std::round (l * steps) / steps; holdR = std::round (r * steps) / steps;
                }
                float l = holdL, r = holdR;
                const float tone = type == fxLofi ? c3 : c1;
                const float g = p12::svfG (800.0f + tone * 15000.0f, sr);
                f2L.process (l, g, 1.0f, lp, bp, hp); l = lp; f2R.process (r, g, 1.0f, lp, bp, hp); r = lp;
                const float bal = type == fxCrusher ? c3 : 1.0f;
                oL = inL * (1.0f - bal) + l * bal; oR = inR * (1.0f - bal) + r * bal;
                break;
            }
            case fxChorus:
            case fxFlanger:
            {
                lfo += (0.1 + c2 * c2 * 6.0) / sr;
                const double base = type == fxChorus ? 0.015 * sr : (0.0005 + c3 * 0.006) * sr;
                const double dep = (type == fxChorus ? 0.006 : 0.004) * sr * c1;
                const double dL = base + dep * (1.0 + std::sin (lfo * 6.2831853)) * 0.5, dR = base + dep * (1.0 + std::sin (lfo * 6.2831853 + 1.6)) * 0.5;
                const float wl = rd (bl, w - 1 - dL), wr = rd (br, w - 1 - dR);
                if (type == fxFlanger) { bl[(w - 1 + size) % size] += wl * 0.6f; br[(w - 1 + size) % size] += wr * 0.6f; }
                const float bal = type == fxChorus ? c3 : 0.5f;
                oL = inL * (1.0f - bal) + wl * bal * 1.2f; oR = inR * (1.0f - bal) + wr * bal * 1.2f;
                break;
            }
            case fxPhaser:
            {
                lfo += (0.05 + c2 * c2 * 4.0) / sr;
                const float m = (float) (0.5 + 0.5 * std::sin (lfo * 6.2831853));
                const float f = 200.0f * std::pow (20.0f, juce::jlimit (0.0f, 1.0f, c3 * 0.7f + m * c1 * 0.6f));
                const float a = (1.0f - std::tan (juce::MathConstants<float>::pi * f / (float) sr)) / (1.0f + std::tan (juce::MathConstants<float>::pi * f / (float) sr));
                float x[2] = { inL + holdL * 0.5f, inR + holdR * 0.5f };
                for (int c = 0; c < 2; ++c)
                    for (int s = 0; s < 6; ++s) { const float y = -a * x[c] + ap[c][s]; ap[c][s] = x[c] + a * y; x[c] = y; }
                holdL = x[0]; holdR = x[1];
                oL = (inL + x[0]) * 0.6f; oR = (inR + x[1]) * 0.6f;
                break;
            }
            case fxTremolo:
            {
                static const double rates[] = { 0.25, 0.5, 1.0, 2.0, 4.0 };
                lfo += rates[juce::jlimit (0, 4, (int) (c2 * 4.999f))] * 4.0 / beat;
                const float m = (float) std::sin (lfo * 6.2831853);
                if (c3 < 0.5f) { const float g = 1.0f - c1 * (0.5f + 0.5f * m); oL = inL * g; oR = inR * g; }
                else { const float p = m * c1; oL = inL * (1.0f - juce::jmax (0.0f, p)); oR = inR * (1.0f + juce::jmin (0.0f, p)); }
                break;
            }
            case fxRingMod:
            {
                env += (std::abs (inL) - env) * 0.001f;
                lfo += (20.0 + c1 * c1 * 2000.0 + env * c2 * 3000.0) / sr;
                const float m = (float) std::sin (lfo * 6.2831853);
                oL = inL * (1.0f - c3) + inL * m * c3; oR = inR * (1.0f - c3) + inR * m * c3;
                break;
            }
            default: break;
        }
        L[i] = inL + (oL - inL) * mix;
        R[i] = inR + (oR - inR) * mix;
    }
    juce::ignoreUnused (pi2);
}
} // namespace g6
