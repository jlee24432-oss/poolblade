#include "Engine/Stretch.h"
#include <algorithm>
#include <juce_dsp/juce_dsp.h>

namespace lb
{
double AudioPlan::frameAt (double beat, double bpm) const
{
    if (! warp || markers.size() < 2) return frameOffset + beat * 60.0 / bpm * asset->rate * pitch;
    size_t i = 1;
    while (i + 1 < markers.size() && markers[i].beat < beat) ++i;
    const auto& m0 = markers[i - 1];
    const auto& m1 = markers[i];
    return m0.frame + (beat - m0.beat) * (m1.frame - m0.frame) / (m1.beat - m0.beat);
}

void AudioPlan::span (double fromBeat, double toBeat, double bpm, juce::int64& first, juce::int64& last) const
{
    constexpr juce::int64 margin = 4096;      // grains slide, overlap and look back
    auto a = (juce::int64) juce::jlimit (-1e15, 1e15, frameAt (fromBeat, bpm)), b = (juce::int64) juce::jlimit (-1e15, 1e15, frameAt (toBeat, bpm));
    if (reverse)
    {
        a = asset->length() - 1 - a;
        b = asset->length() - 1 - b;
    }
    first = std::min (a, b) - margin;
    last = std::max (a, b) + margin + (juce::int64) (pitch > 1 ? margin * pitch : 0);
}

float Stretcher::read (const AudioAsset& s, int ch, double pos, bool reverse)
{
    const int n = s.length();
    if (reverse) pos = n - 1 - pos;
    if (! (pos >= -2 && pos <= n + 1)) return 0;
    const int i = (int) std::floor (pos);
    const float f = (float) (pos - i);
    if (s.stream)
    {
        if (f == 0) return s.stream->at (ch, i);
        const float y0 = s.stream->at (ch, i - 1), y1 = s.stream->at (ch, i), y2 = s.stream->at (ch, i + 1), y3 = s.stream->at (ch, i + 2);
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2 * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }
    const auto* d = s.audio.getReadPointer (ch);
    auto g = [d, n] (int k) { return k >= 0 && k < n ? d[k] : 0.0f; };
    if (f == 0) return g (i);
    const float y0 = g (i - 1), y1 = g (i), y2 = g (i + 1), y3 = g (i + 2);
    const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2 * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * f + c2) * f + c1) * f + y1;
}

void Stretcher::start (const AudioPlan& p)
{
    hop = p.tonal ? 1024 : 512;
    joint = hop;
    restartAt = -1;
    at = 0;
    fresh = true;
    freeStarted = false;
    specAt = 0;
    specFresh = true;
    phaseFresh = true;
}

namespace
{
// Made by the first Stretcher, on the window's thread, never on the audio thread. Not at program start: then JUCE's FFT
// has not yet listed its engines, and an FFT made that early does nothing at all.
struct Spectral
{
    juce::dsp::FFT fft { 11 };
    float window[Stretcher::kN];
    Spectral()
    {
        static_assert (Stretcher::kN == 1 << 11);
        for (int j = 0; j < Stretcher::kN; ++j) window[j] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) j / (float) Stretcher::kN);
    }
};
const Spectral& tables()
{
    static const Spectral made;
    return made;
}
constexpr float kOverlapGain = 1.0f / 1.5f;      // a Hann window twice, four times over, adds to 1.5
}

Stretcher::Stretcher()
{
    tables();
}

// One frame of the output, centred on that frame of the file, added to what is being built.
void Stretcher::spectralFrame (const AudioPlan& p, double centre)
{
    constexpr int bins = kN / 2 + 1;
    const auto& spectral = tables();
    const auto& s = *p.asset;
    const auto& w = spectral.window;
    const double dp = kH * p.pitch;      // how far the sound moves in one hop at its own speed
    // an attack between the last frame and this one: the phases start again from the sound itself
    const auto& on = s.onsets;
    if (! p.reverse && ! on.empty() && centre > lastCentre)
    {
        auto it = std::upper_bound (on.begin(), on.end(), (int) std::floor (lastCentre));
        if (it != on.end() && *it <= centre && centre - lastCentre < 4 * kN) phaseFresh = true;
    }
    lastCentre = centre;
    const bool restart = phaseFresh;
    phaseFresh = false;
    for (int ch = 0; ch < 2; ++ch)
    {
        for (int j = 0; j < kN; ++j)
        {
            const double pos = centre + (j - kN / 2) * p.pitch;
            fftA[j] = read (s, ch, pos, p.reverse) * w[j];
            fftB[j] = restart ? 0.0f : read (s, ch, pos - dp, p.reverse) * w[j];
        }
        spectral.fft.performRealOnlyForwardTransform (fftA, true);
        if (! restart) spectral.fft.performRealOnlyForwardTransform (fftB, true);
        auto* ph = phase[ch];
        for (int k = 0; k < bins; ++k)
        {
            const float re = fftA[2 * k], im = fftA[2 * k + 1];
            mag[k] = std::sqrt (re * re + im * im);
            arg[k] = std::atan2 (im, re);
        }
        if (restart)
            for (int k = 0; k < bins; ++k) ph[k] = arg[k];
        else
        {
            // peaks move on as the sound would have over one hop; the bins around each keep their place against it
            int peak = -1, regionStart = 0;
            const auto advancePeak = [&] (int k)
            {
                const float before = std::atan2 (fftB[2 * k + 1], fftB[2 * k]);
                ph[k] = std::remainder (ph[k] + (arg[k] - before), juce::MathConstants<float>::twoPi);
            };
            const auto lockRegion = [&] (int from, int to, int pk)
            {
                for (int k = from; k < to; ++k)
                    if (k != pk) ph[k] = ph[pk] + arg[k] - arg[pk];
            };
            for (int k = 0; k < bins; ++k)
            {
                const bool isPeak = mag[k] > 1e-9f && (k == 0 || mag[k] > mag[k - 1]) && (k == bins - 1 || mag[k] >= mag[k + 1]) &&
                                    (k < 2 || mag[k] > mag[k - 2]) && (k > bins - 3 || mag[k] >= mag[k + 2]);
                if (! isPeak) continue;
                advancePeak (k);
                if (peak >= 0)
                {
                    // the boundary is the quietest bin between the two peaks
                    int low = peak;
                    for (int q = peak + 1; q < k; ++q)
                        if (mag[q] < mag[low]) low = q;
                    lockRegion (regionStart, low, peak);
                    regionStart = low;
                }
                peak = k;
            }
            if (peak >= 0)
                lockRegion (regionStart, bins, peak);
            else
                for (int k = 0; k < bins; ++k) ph[k] = arg[k];
        }
        for (int k = 0; k < bins; ++k)
        {
            fftA[2 * k] = mag[k] * std::cos (ph[k]);
            fftA[2 * k + 1] = mag[k] * std::sin (ph[k]);
        }
        spectral.fft.performRealOnlyInverseTransform (fftA);
        auto* out = acc[ch];
        for (int j = 0; j < kN; ++j) out[j] += fftA[j] * w[j] * kOverlapGain;
    }
}

void Stretcher::renderSpectral (const AudioPlan& p, float* l, float* r, int n, double beat, double step, double bpm, float level, float gainStep, const float* fade)
{
    const auto shift = [this]
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            std::memmove (acc[ch], acc[ch] + kH, sizeof (float) * (kN - kH));
            std::fill (acc[ch] + kN - kH, acc[ch] + kN, 0.0f);
        }
    };
    for (int i = 0; i < n; ++i)
    {
        if (specAt == 0)
        {
            // the frame that starts here is centred half a frame ahead
            if (specFresh)
            {
                for (auto& a : acc) std::fill (a, a + kN, 0.0f);
                phaseFresh = true;
                lastCentre = p.frameAt (beat + (i + kN / 2 - 3 * kH) * step, bpm);
                for (int k = 3; k >= 1; --k)
                {
                    spectralFrame (p, p.frameAt (beat + (i + kN / 2 - k * kH) * step, bpm));
                    shift();
                }
                specFresh = false;
            }
            spectralFrame (p, p.frameAt (beat + (i + kN / 2) * step, bpm));
        }
        const float gain = fade != nullptr ? level * fade[i] : level;
        l[i] += gain * acc[0][specAt];
        r[i] += gain * acc[1][specAt];
        level += gainStep;
        if (++specAt == kH)
        {
            shift();
            specAt = 0;
        }
    }
}

// When a struck sound begins inside the coming grain, the grain is cut there and reading starts again
// exactly at the attack, so hits stay sharp and in time.
void Stretcher::planRestart (const AudioPlan& p, double wanted, double slope)
{
    restartAt = -1;
    guard = 1e18;
    nominal = wanted;
    advance = slope;
    const auto& on = p.asset->onsets;
    if (p.tonal || p.reverse || on.empty() || ! (slope > 0.01)) return;
    auto it = std::lower_bound (on.begin(), on.end(), wanted - slope, [] (int o, double w) { return o <= w; });
    if (it == on.end()) return;
    guard = *it;
    if (*it >= wanted + hop * slope) return;
    const double exact = (*it - wanted) / slope;
    restartAt = std::max (0, (int) std::ceil (exact));
    restartFrame = *it;      // a whole frame, so the attack is not blurred by interpolation
    if (restartAt >= hop) restartAt = -1;
}

void Stretcher::nextGrain (const AudioPlan& p, double wanted)
{
    if (fresh)
    {
        const double r = std::round (wanted);
        grain = std::abs (wanted - r) < 1e-3 ? r : wanted;
        previous = grain - hop * p.pitch;
        fresh = false;
        return;
    }
    const double natural = grain + hop * p.pitch;
    previous = grain;
    if (std::abs (wanted - natural) < 1.0)
    {
        grain = natural;
        return;
    }
    // slide the next grain to where it best continues the last one
    const int reach = p.tonal ? 800 : 320, len = hop;
    const auto& s = *p.asset;
    const int n = s.length();
    const auto* l = s.stream ? nullptr : s.audio.getReadPointer (0);
    const auto* r = s.stream ? nullptr : s.audio.getReadPointer (1);
    auto mono = [&] (int k)
    {
        if (p.reverse) k = n - 1 - k;
        if (s.stream) return s.stream->at (0, k) + s.stream->at (1, k);
        return k >= 0 && k < n ? l[k] + r[k] : 0.0f;
    };
    if (! (std::abs (natural) < 1e9 && std::abs (wanted) < 1e9))
    {
        grain = std::abs (wanted) < 1e9 ? wanted : 0;
        return;
    }
    const int from = (int) std::lround (natural), base = (int) std::lround (wanted);
    // Both stretches once, every fourth and every second sample of them side by side, so that each comparison is one
    // straight run through memory.
    constexpr int kReach = 800, kPad = 8;
    float x2[kMaxHop / 2], x4[kMaxHop / 4], whole[kMaxHop + 2 * (kReach + kPad)], y2[2][kMaxHop / 2 + kReach + kPad], y4[kMaxHop / 4 + (kReach + kPad) / 2];
    for (int i = 0; i < len / 2; ++i) x2[i] = mono (from + 2 * i);
    for (int i = 0; i < len / 4; ++i) x4[i] = x2[2 * i];
    const int first = base - reach - kPad, total = len + 2 * (reach + kPad);
    for (int i = 0; i < total; ++i) whole[i] = mono (first + i);
    for (int i = 0; i < total / 2; ++i)
    {
        y2[0][i] = whole[2 * i];
        y2[1][i] = whole[2 * i + 1];
    }
    for (int i = 0; i < total / 4; ++i) y4[i] = whole[4 * i];
    const auto compare = [reach] (const float* x, const float* y, int count, int d)
    {
        __m128 xy0 = _mm_setzero_ps(), xy1 = xy0, yy0 = xy0, yy1 = xy0;
        for (int i = 0; i + 8 <= count; i += 8)
        {
            const __m128 a0 = _mm_loadu_ps (y + i), a1 = _mm_loadu_ps (y + i + 4);
            xy0 = _mm_add_ps (xy0, _mm_mul_ps (_mm_loadu_ps (x + i), a0));
            xy1 = _mm_add_ps (xy1, _mm_mul_ps (_mm_loadu_ps (x + i + 4), a1));
            yy0 = _mm_add_ps (yy0, _mm_mul_ps (a0, a0));
            yy1 = _mm_add_ps (yy1, _mm_mul_ps (a1, a1));
        }
        float xs[4], ys[4];
        _mm_storeu_ps (xs, _mm_add_ps (xy0, xy1));
        _mm_storeu_ps (ys, _mm_add_ps (yy0, yy1));
        const float xy = xs[0] + xs[1] + xs[2] + xs[3], yy = ys[0] + ys[1] + ys[2] + ys[3] + 1e-9f;
        const float off = (float) d / (float) reach;
        const float c = xy / std::sqrt (yy);
        return c - 0.15f * std::abs (c) * off * off;
    };
    const auto coarse = [&] (int d) { return compare (x4, y4 + (d + reach + kPad) / 4, len / 4, d); };
    const auto fine = [&] (int d) { return compare (x2, y2[(d + reach + kPad) & 1] + (d + reach + kPad) / 2, len / 2, d); };
    int best = 0;
    float bestScore = coarse (0);
    for (int d = -reach; d <= reach; d += 8)
        if (const float c = coarse (d); c > bestScore)
        {
            bestScore = c;
            best = d;
        }
    const int centre = best;
    bestScore = fine (best);
    for (int d = centre - 7; d <= centre + 7; ++d)
        if (const float c = fine (d); c > bestScore)
        {
            bestScore = c;
            best = d;
        }
    grain = p.pitch == 1.0 ? (double) (base + best) : wanted + best;
    if (std::abs (grain - natural) < 1.5) grain = natural;
}

void Stretcher::render (const AudioPlan& p, float* l, float* r, int n, double beat, double step, double bpm, float level, float gainStep, const float* fade)
{
    const auto& s = *p.asset;
    if (! p.warp || p.markers.size() < 2)
    {
        if (! freeStarted)
        {
            freePos = p.frameAt (beat, bpm);
            if (std::abs (freePos - std::round (freePos)) < 1e-3) freePos = std::round (freePos);
            freeStarted = true;
        }
        for (int i = 0; i < n; ++i)
        {
            const float gain = fade != nullptr ? level * fade[i] : level;
            l[i] += gain * read (s, 0, freePos, p.reverse);
            r[i] += gain * read (s, 1, freePos, p.reverse);
            freePos += p.pitch;
            level += gainStep;
        }
        return;
    }
    if (p.complex)
    {
        renderSpectral (p, l, r, n, beat, step, bpm, level, gainStep, fade);
        return;
    }
    for (int i = 0; i < n; ++i)
    {
        const float gain = fade != nullptr ? level * fade[i] : level;
        if (at == 0)
        {
            const double wanted = p.frameAt (beat + i * step, bpm);
            nextGrain (p, wanted);
            joint = hop;
            planRestart (p, wanted, (p.frameAt (beat + (i + 64) * step, bpm) - wanted) / 64);
        }
        if (at == restartAt)
        {
            const double here = grain + at * p.pitch;
            restartAt = -1;
            const bool settled = at >= joint || previous + hop * p.pitch == grain;
            auto after = std::upper_bound (p.asset->onsets.begin(), p.asset->onsets.end(), (int) std::ceil (restartFrame));
            guard = after != p.asset->onsets.end() ? *after : 1e18;
            // already in the right place: keep reading, but put the next joint well after the attack
            if (settled && std::abs (here - restartFrame) < 1.5) restartFrame = here;
            previous = here - hop * p.pitch;
            grain = restartFrame;
            at = 0;
            joint = 48;
        }
        const double x = at * p.pitch;
        const double tail = previous + hop * p.pitch + x, head = grain + x;
        // how much of a reading is let through: nothing that has run ahead into the next attack
        auto open = [&] (double pos)
        {
            if (pos < guard - 32 || pos - nominal < 24) return 1.0f;
            return (float) juce::jlimit (0.0, 1.0, (guard - pos) / 32);
        };
        if (tail == head || at >= joint)
        {
            const float g = gain * open (head);
            l[i] += g * read (s, 0, head, p.reverse);
            r[i] += g * read (s, 1, head, p.reverse);
        }
        else
        {
            const float w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) at / (float) joint);
            const float a = gain * (1 - w) * open (tail), b = gain * w * open (head);
            l[i] += a * read (s, 0, tail, p.reverse) + b * read (s, 0, head, p.reverse);
            r[i] += a * read (s, 1, tail, p.reverse) + b * read (s, 1, head, p.reverse);
        }
        nominal += advance;
        if (++at >= hop) at = 0;
        level += gainStep;
    }
}

AssetPtr stretchedTo (const AssetPtr& a, double fromBpm, double toBpm, double mostSeconds)
{
    if (a == nullptr || a->stream != nullptr || ! (fromBpm > 0) || ! (toBpm > 0) || a->seconds() > mostSeconds || a->length() < 64) return nullptr;
    const double beats = a->seconds() * fromBpm / 60;
    auto out = std::make_shared<AudioAsset>();
    out->file = a->file;
    out->rate = out->fileRate = a->rate;
    out->bpm = toBpm;
    const int n = (int) std::ceil (beats * 60 / toBpm * a->rate);
    out->audio.setSize (2, n);
    out->audio.clear();
    AudioPlan plan;
    plan.asset = a;
    plan.warp = true;
    plan.markers = { { 0, 0 }, { beats, (double) a->length() } };
    Stretcher s;
    s.start (plan);
    const double step = toBpm / (60 * a->rate);
    for (int at = 0; at < n; at += 512)
    {
        const int m = std::min (512, n - at);
        s.render (plan, out->audio.getWritePointer (0, at), out->audio.getWritePointer (1, at), m, at * step, step, toBpm, 1, 0);
    }
    return out;
}

void ClipPlayer::beginFade (double step, double bpm)
{
    if (playing == 0) return;
    b = a;
    heldOld = held;
    oldBeat = nextBeat;
    oldStep = step;
    oldBpm = bpm;
    oldLevel = level;
    fading = kFade;
    playing = 0;
}

void ClipPlayer::render (const AudioPlan* plan, Id clip, float* l, float* r, int n, double beat, double step, double bpm, bool jumped, const float* fade)
{
    if (playing != 0 && std::abs (beat - nextBeat) > 8 * step) jumped = true;      // a loop or a seek
    if (plan == nullptr || clip != playing || jumped) beginFade (step, bpm);
    if (fading > 0)
    {
        const int m = std::min (n, fading);
        const float g = heldOld->gain * oldLevel / kFade;
        b.render (*heldOld, l, r, m, oldBeat, oldStep, oldBpm, g * (float) fading, -g);
        oldBeat += m * oldStep;
        fading -= m;
    }
    if (plan == nullptr) return;
    if (playing == 0)
    {
        a.start (*plan);
        playing = clip;
        rising = std::abs (beat) > 1e-4 ? 64 : 0;      // a clip's own first transient is left alone
    }
    held = plan;
    oldStep = step;
    oldBpm = bpm;
    nextBeat = beat + n * step;
    level = fade != nullptr ? fade[n - 1] : 1.0f;
    if (rising > 0)
    {
        const int m = std::min (n, rising);
        const float g = plan->gain / 64;
        a.render (*plan, l, r, m, beat, step, bpm, g * (float) (64 - rising), g, fade);
        rising -= m;
        if (fade != nullptr) fade += m;
        l += m;
        r += m;
        n -= m;
        beat += m * step;
    }
    if (n > 0) a.render (*plan, l, r, n, beat, step, bpm, plan->gain, 0, fade);
}
}
