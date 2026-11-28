#include "Engine.h"

namespace p12
{
const char* MasterFx::typeName (int t)
{
    static const char* n[kTypes] = { "DLY", "RVB", "DST", "CHO", "FLT", "CMP" };
    return n[juce::jlimit (0, kTypes - 1, t)];
}

void MasterFx::prepare (double s, int maxBlock)
{
    sr = s;
    dly.setSize (2, (int) (sr * 4.0) + 8);
    dly.clear();
    dlyW = 0;
    dlySmooth = (float) (sr * 0.25);
    reverb.setSampleRate (sr);
    reverb.reset();
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (1, maxBlock), 2 };
    chorus.prepare (spec);
    chorus.reset();
    comp.prepare (spec);
    comp.reset();
    fL.reset(); fR.reset();
    toneL = toneR = 0;
}

void MasterFx::process (juce::AudioBuffer<float>& send, juce::AudioBuffer<float>& out, int n, int type, float x, float y, double bpm, bool addToOut)
{
    float* sl = send.getWritePointer (0);
    float* sr2 = send.getWritePointer (1);
    if (type != lastType)
    {
        reverb.reset(); chorus.reset(); comp.reset(); dly.clear(); fL.reset(); fR.reset();
        lastType = type;
    }

    switch (type)
    {
        case 0: // ping-pong tempo delay
        {
            static const double divs[] = { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0 };
            const double beats = divs[juce::jlimit (0, 5, (int) (x * 5.999f))];
            const float target = (float) juce::jlimit (16.0, (double) dly.getNumSamples() - 4, beats * 60.0 / bpm * sr);
            const float fb = y * 0.92f;
            const int size = dly.getNumSamples();
            float* bl = dly.getWritePointer (0);
            float* br = dly.getWritePointer (1);
            for (int i = 0; i < n; ++i)
            {
                dlySmooth += (target - dlySmooth) * 0.0005f;
                double rp = dlyW - dlySmooth;
                while (rp < 0) rp += size;
                const int i0 = (int) rp; const float fr = (float) (rp - i0);
                const int i1 = (i0 + 1) % size;
                const float dl = bl[i0] + fr * (bl[i1] - bl[i0]);
                const float dr = br[i0] + fr * (br[i1] - br[i0]);
                bl[dlyW] = (sl[i] + sr2[i]) * 0.5f + dr * fb;
                br[dlyW] = dl * fb;
                dlyW = (dlyW + 1) % size;
                sl[i] = dl; sr2[i] = dr;
            }
            break;
        }
        case 1:
        {
            juce::Reverb::Parameters p;
            p.roomSize = 0.3f + 0.69f * x;
            p.damping = y;
            p.wetLevel = 1.0f; p.dryLevel = 0.0f; p.width = 1.0f;
            reverb.setParameters (p);
            reverb.processStereo (sl, sr2, n);
            break;
        }
        case 2:
        {
            const float drive = 1.0f + x * x * 60.0f;
            const float comp2 = 1.0f / std::sqrt (drive);
            const float a = 0.02f + y * y * 0.98f;
            for (int i = 0; i < n; ++i)
            {
                const float l = std::tanh (sl[i] * drive) * comp2 * 1.5f;
                const float r = std::tanh (sr2[i] * drive) * comp2 * 1.5f;
                toneL += a * (l - toneL); toneR += a * (r - toneR);
                sl[i] = toneL; sr2[i] = toneR;
            }
            break;
        }
        case 3:
        {
            chorus.setRate (0.1f + x * 4.9f);
            chorus.setDepth (0.1f + y * 0.9f);
            chorus.setCentreDelay (7.0f);
            chorus.setFeedback (0.2f);
            chorus.setMix (1.0f);
            juce::dsp::AudioBlock<float> blk (send.getArrayOfWritePointers(), 2, (size_t) n);
            chorus.process (juce::dsp::ProcessContextReplacing<float> (blk));
            break;
        }
        case 4:
        {
            const float g = svfG (40.0f * std::pow (400.0f, x), sr);
            const float k = 2.0f - 1.9f * y;
            float lp, bp, hp;
            for (int i = 0; i < n; ++i)
            {
                fL.process (sl[i], g, k, lp, bp, hp); sl[i] = lp;
                fR.process (sr2[i], g, k, lp, bp, hp); sr2[i] = lp;
            }
            break;
        }
        case 5:
        {
            comp.setThreshold (-40.0f * x);
            comp.setRatio (1.0f + y * 19.0f);
            comp.setAttack (2.0f);
            comp.setRelease (80.0f);
            juce::dsp::AudioBlock<float> blk (send.getArrayOfWritePointers(), 2, (size_t) n);
            comp.process (juce::dsp::ProcessContextReplacing<float> (blk));
            const float makeup = juce::Decibels::decibelsToGain (x * 40.0f * (1.0f - 1.0f / (1.0f + y * 19.0f)) * 0.6f);
            send.applyGain (0, n, makeup);
            break;
        }
        default: break;
    }

    if (! addToOut) return;
    out.addFrom (0, 0, send, 0, 0, n);
    out.addFrom (1, 0, send, 1, 0, n);
}

//==============================================================================
const char* PunchFx::name (int pad)
{
    // indexed by pad: . 0 ENTER 1 2 3 4 5 6 7 8 9
    static const char* n[kCount] = { "TAPE STOP", "REVERSE", "GATE 1/16", "LPF SWEEP", "HPF SWEEP", "CRUSH",
                                     "LOOP 1/32", "LOOP 1/8T", "LOOP 1/16T", "LOOP 1/4", "LOOP 1/8", "LOOP 1/16" };
    return pad >= 0 && pad < kCount ? n[pad] : "";
}

void PunchFx::prepare (double s)
{
    sr = s;
    size = (int) (sr * 8.0);
    buf.setSize (2, size);
    buf.clear();
    w = 0; current = -1; requested = -1; mix = 0; frozen = false;
}

void PunchFx::setActive (int pad, float amt) { requested = pad; amount = juce::jlimit (0.0f, 1.0f, amt); }

static double loopBeatsFor (int pad)
{
    switch (pad)
    {
        case 9: return 1.0;
        case 10: return 0.5;
        case 11: return 0.25;
        case 6: return 0.125;
        case 7: return 1.0 / 3.0;
        case 8: return 1.0 / 6.0;
        case 1: return 1.0;
        default: return 0.0;
    }
}

void PunchFx::process (float* L, float* R, int n, double bpm)
{
    const double beat = 60.0 / bpm * sr;
    float* bl = buf.getWritePointer (0);
    float* br = buf.getWritePointer (1);

    // engage a new effect
    if (requested >= 0 && requested != current)
    {
        current = requested;
        phase = 0; t = 0; rate = 1;
        readPos = w;
        const double lb = loopBeatsFor (current);
        frozen = lb > 0.0;
        if (frozen)
        {
            const int len = (int) juce::jmax (64.0, lb * beat);
            loopStart = ((w - len) % size + size) % size;
        }
        sL.reset(); sR.reset();
    }

    for (int i = 0; i < n; ++i)
    {
        const float inL = L[i], inR = R[i];
        if (! frozen)
        {
            bl[w] = inL; br[w] = inR;
            w = (w + 1) % size;
        }

        const float target = requested >= 0 ? amount : 0.0f;
        mix += (target - mix) * 0.004f;
        if (requested < 0 && mix < 0.0005f && current >= 0)
        {
            mix = 0; current = -1; frozen = false;
        }
        if (current < 0) continue;

        float wl = inL, wr = inR;
        const double lb = loopBeatsFor (current);
        if (lb > 0.0)
        {
            const double len = juce::jmax (64.0, lb * beat);
            const int ph = (int) phase;
            const float edge = (float) juce::jmin (1.0, juce::jmin ((double) ph, len - ph) / 48.0);
            int idx = current == 1 ? loopStart + (int) len - 1 - ph : loopStart + ph;
            idx = ((idx % size) + size) % size;
            wl = bl[idx] * edge; wr = br[idx] * edge;
            phase += 1.0;
            if (phase >= len) phase = 0;
        }
        else if (current == 0) // tape stop
        {
            rate = juce::jmax (0.0, rate - 1.0 / (beat * 1.5));
            readPos += rate;
            double rp = readPos - 1.0;
            while (rp < 0) rp += size;
            while (rp >= size) rp -= size;
            const int i0 = (int) rp; const float fr = (float) (rp - i0); const int i1 = (i0 + 1) % size;
            wl = (bl[i0] + fr * (bl[i1] - bl[i0])) * (float) juce::jmin (1.0, rate * 4.0);
            wr = (br[i0] + fr * (br[i1] - br[i0])) * (float) juce::jmin (1.0, rate * 4.0);
        }
        else if (current == 3 || current == 4) // filter sweeps over 2 beats
        {
            const float k = (float) juce::jmin (1.0, t / (beat * 2.0));
            t += 1.0;
            float lp, bp, hp;
            if (current == 3)
            {
                const float g = svfG (18000.0f * std::pow (0.01f, k), sr);
                sL.process (inL, g, 0.5f, lp, bp, hp); wl = lp;
                sR.process (inR, g, 0.5f, lp, bp, hp); wr = lp;
            }
            else
            {
                const float g = svfG (30.0f * std::pow (200.0f, k), sr);
                sL.process (inL, g, 0.5f, lp, bp, hp); wl = hp;
                sR.process (inR, g, 0.5f, lp, bp, hp); wr = hp;
            }
        }
        else if (current == 5) // crush
        {
            if ((crushCount++ % 10) == 0)
            {
                crushL = std::round (inL * 7.0f) / 7.0f;
                crushR = std::round (inR * 7.0f) / 7.0f;
            }
            wl = crushL; wr = crushR;
        }
        else if (current == 2) // gate 1/16
        {
            const double per = beat * 0.25;
            const double ph = std::fmod (t, per) / per;
            t += 1.0;
            const float g = ph < 0.45 ? 1.0f : (ph < 0.5 ? (float) ((0.5 - ph) / 0.05) : 0.0f);
            wl = inL * g; wr = inR * g;
        }

        L[i] = inL + (wl - inL) * mix;
        R[i] = inR + (wr - inR) * mix;
    }
}

//==============================================================================
void DjFilter::process (float* L, float* R, int n, float pos, double sr)
{
    if (pos > 0.47f && pos < 0.53f) { l.reset(); r.reset(); return; }
    float lp, bp, hp;
    if (pos <= 0.47f)
    {
        const float k = pos / 0.47f; // 0 = closed
        const float g = svfG (60.0f * std::pow (330.0f, k), sr);
        for (int i = 0; i < n; ++i)
        {
            l.process (L[i], g, 0.7f, lp, bp, hp); L[i] = lp;
            r.process (R[i], g, 0.7f, lp, bp, hp); R[i] = lp;
        }
    }
    else
    {
        const float k = (pos - 0.53f) / 0.47f;
        const float g = svfG (20.0f * std::pow (300.0f, k), sr);
        for (int i = 0; i < n; ++i)
        {
            l.process (L[i], g, 0.7f, lp, bp, hp); L[i] = hp;
            r.process (R[i], g, 0.7f, lp, bp, hp); R[i] = hp;
        }
    }
}
} // namespace p12
