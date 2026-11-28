// Filters, EQ bands, spectral stage, pitch tracker, loudness. Original code.
#pragma once
#include "Params.h"
#include <juce_dsp/juce_dsp.h>
#include <complex>
#include <vector>
#include <array>

constexpr double kPi = 3.14159265358979323846;
inline double dbToLin (double d) { return std::pow (10.0, d * 0.05); }
inline double linToDb (double x) { return 20.0 * std::log10 (std::max (1e-9, x)); }
inline double onePole (double ms, double fs) { return ms <= 0 ? 0.0 : std::exp (-1.0 / (ms * 0.001 * fs)); }

// ---------------------------------------------------------------- biquad
struct Coef
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    std::complex<double> at (double w) const
    {
        const std::complex<double> z1 (std::cos (w), -std::sin (w)), z2 = z1 * z1;
        return (b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2);
    }
    double mag (double w) const { return std::abs (at (w)); }
};
struct BQ
{
    double s1 = 0, s2 = 0;
    inline double run (const Coef& c, double x) { const double y = c.b0 * x + s1; s1 = c.b1 * x - c.a1 * y + s2; s2 = c.b2 * x - c.a2 * y; return y; }
    void reset() { s1 = s2 = 0; }
};

namespace design
{
    // analogue prototype (n2 p^2 + n1 p + n0) / (p^2 + p/Q + 1), p = jw/w0. Poles are mapped exactly and the
    // numerator is solved so the magnitude equals the analogue one at DC, w0 and Nyquist: no cramping near Nyquist.
    inline double analog2 (double n2, double n1, double n0, double d1, double r)
    {
        const double r2 = r * r, nr = n0 - n2 * r2, ni = n1 * r, dr = 1 - r2, di = d1 * r;
        return (nr * nr + ni * ni) / std::max (1e-30, dr * dr + di * di);
    }
    inline Coef bilinear (double n2, double n1, double n0, double d1, double w0)
    {
        const double k = std::tan (0.5 * std::min (w0, 0.97 * kPi)), k2 = k * k, n = 1.0 / (1 + d1 * k + k2);
        return { (n2 + n1 * k + n0 * k2) * n, 2 * (n0 * k2 - n2) * n, (n2 - n1 * k + n0 * k2) * n, 2 * (k2 - 1) * n, (1 - d1 * k + k2) * n };
    }
    inline void poles (double d1, double w0, double& a1, double& a2)
    {
        const double z = 0.5 * d1, e = std::exp (-z * w0);
        a2 = e * e;
        if (z <= 1) a1 = -2 * e * std::cos (w0 * std::sqrt (1 - z * z));
        else { const double s = w0 * std::sqrt (z * z - 1); a1 = -(std::exp (s - z * w0) + std::exp (-s - z * w0)); }
    }
    inline Coef matched (double n2, double n1, double n0, double d1, double w0)
    {
        w0 = std::min (w0, 0.95 * kPi);
        Coef c; poles (d1, w0, c.a1, c.a2);
        const double A0 = (1 + c.a1 + c.a2) * (1 + c.a1 + c.a2), A1 = (1 - c.a1 + c.a2) * (1 - c.a1 + c.a2), A2 = -4 * c.a2;
        const double f1 = std::pow (std::sin (w0 * 0.5), 2), f0 = 1 - f1, f2 = 4 * f0 * f1;
        const double B0 = A0 * n0 * n0, B1 = A1 * analog2 (n2, n1, n0, d1, kPi / w0);
        const double B2 = ((A0 * f0 + A1 * f1 + A2 * f2) * analog2 (n2, n1, n0, d1, 1.0) - B0 * f0 - B1 * f1) / f2;
        const double r0 = std::sqrt (B0), r1 = std::sqrt (B1), W = 0.5 * (r0 + r1), d = W * W + B2;
        if (! (d >= 0) || ! (f2 > 1e-14)) return bilinear (n2, n1, n0, d1, w0);
        c.b0 = 0.5 * (W + std::sqrt (d)); c.b1 = 0.5 * (r0 - r1); c.b2 = c.b0 > 1e-12 ? -B2 / (4 * c.b0) : 0;
        if (! std::isfinite (c.b0 + c.b1 + c.b2) || c.b0 < 1e-12) return bilinear (n2, n1, n0, d1, w0);
        return c;
    }
    inline Coef bell (double w0, double db, double q) { const double A = std::pow (10.0, db / 40); return matched (1, A / q, 1, 1 / (A * q), w0); }
    inline Coef lowShelf (double w0, double db, double q) { const double A = std::pow (10.0, db / 40); return matched (1, A / q, A * A, 1 / q, w0 / std::sqrt (A)); }
    inline Coef highShelf (double w0, double db, double q) { const double A = std::pow (10.0, db / 40); return matched (A * A, A / q, 1, 1 / q, w0 * std::sqrt (A)); }
    inline Coef lowPass (double w0, double q) { return matched (0, 0, 1, 1 / q, w0); }
    inline Coef highPass (double w0, double q)
    {
        w0 = std::min (w0, 0.95 * kPi);
        Coef c; poles (1 / q, w0, c.a1, c.a2);
        const double A0 = (1 + c.a1 + c.a2) * (1 + c.a1 + c.a2), A1 = (1 - c.a1 + c.a2) * (1 - c.a1 + c.a2), A2 = -4 * c.a2;
        const double f1 = std::pow (std::sin (w0 * 0.5), 2), f0 = 1 - f1, f2 = 4 * f0 * f1;
        c.b0 = q * std::sqrt (std::max (0.0, A0 * f0 + A1 * f1 + A2 * f2)) / (4 * f1);
        c.b1 = -2 * c.b0; c.b2 = c.b0; return c;
    }
    inline Coef bandPass (double w0, double q) { return matched (0, 1 / q, 0, 1 / q, w0); }
    inline Coef notch (double w0, double q) { return bilinear (1, 0, 1, 1 / q, w0); }
    inline Coef allPass (double w0, double q) { return bilinear (1, -1 / q, 1, 1 / q, w0); }
    inline Coef allPass1 (double w0) { const double k = std::tan (0.5 * std::min (w0, 0.97 * kPi)), a = (k - 1) / (k + 1); return { a, 1, 0, a, 0 }; }
    inline Coef lowPass1 (double w0)
    {
        Coef c; c.a1 = -std::exp (-w0); const double h2 = 1 / (1 + std::pow (kPi / w0, 2));
        const double r0 = 1 + c.a1, r1 = (1 - c.a1) * std::sqrt (h2); c.b0 = 0.5 * (r0 + r1); c.b1 = 0.5 * (r0 - r1); return c;
    }
    inline Coef highPass1 (double w0)
    {
        Coef c; c.a1 = -std::exp (-w0); const double r = kPi / w0;
        c.b0 = 0.5 * (1 - c.a1) * r / std::sqrt (1 + r * r); c.b1 = -c.b0; return c;
    }
}

constexpr int kMaxSec = 8;
struct SecList { Coef c[kMaxSec]; int n = 0; };
inline int slopeOrder (int s) { static const int o[8] = { 1, 2, 3, 4, 6, 8, 12, 16 }; return o[juce::jlimit (0, 7, s)]; }

inline void designBand (SecList& o, int shape, double freq, double gain, double q, int slope, double fs)
{
    const double w0 = juce::jlimit (1e-4, 0.95 * kPi, 2 * kPi * freq / fs);
    q = juce::jlimit (0.05, 40.0, q);
    o.n = 1;
    switch (shape)
    {
        case sBell:      o.c[0] = design::bell (w0, gain, q); break;
        case sLowShelf:  o.c[0] = design::lowShelf (w0, gain, std::min (q, 4.0) * 0.7071); break;
        case sHighShelf: o.c[0] = design::highShelf (w0, gain, std::min (q, 4.0) * 0.7071); break;
        case sNotch:     o.c[0] = design::notch (w0, q); break;
        case sBandPass:  o.c[0] = design::bandPass (w0, q); break;
        case sTilt:
        {
            auto c = design::highShelf (w0, gain, 0.35); const double k = dbToLin (-0.5 * gain);
            c.b0 *= k; c.b1 *= k; c.b2 *= k; o.c[0] = c; break;
        }
        case sAllPass: o.c[0] = slope == 0 ? design::allPass1 (w0) : design::allPass (w0, q); break;
        default:
        {
            const int ord = slopeOrder (slope); int n = 0;
            if (ord & 1) o.c[n++] = shape == sLowCut ? design::highPass1 (w0) : design::lowPass1 (w0);
            const int pairs = ord / 2;
            for (int k = 0; k < pairs; ++k)
            {
                const double th = kPi * (2 * k + 1) / (2.0 * ord) + (ord & 1 ? kPi / (2.0 * ord) : 0);
                double qq = 1.0 / (2 * std::cos (th));
                if (k == pairs - 1) qq *= juce::jlimit (0.3, 6.0, q);      // Q knob shapes the corner of the sharpest section
                o.c[n++] = shape == sLowCut ? design::highPass (w0, qq) : design::lowPass (w0, qq);
            }
            o.n = n;
        }
    }
}

// ---------------------------------------------------------------- plain delay
struct Delay
{
    std::vector<float> b; int w = 0, d = 0;
    void prepare (int maxLen) { b.assign ((size_t) juce::nextPowerOfTwo (maxLen + 2), 0.f); w = 0; }
    void reset() { std::fill (b.begin(), b.end(), 0.f); }
    inline float push (float x) { const int m = (int) b.size() - 1; b[(size_t) w] = x; const float y = b[(size_t) ((w - d) & m)]; w = (w + 1) & m; return y; }
};

// ---------------------------------------------------------------- transient mask (0 sustain .. 1 transient)
struct TransMask
{
    double f = 0, s = 0, m = 0, kf = 0, ks = 0, ka = 0, kr = 0;
    void prepare (double fs) { kf = onePole (1.5, fs); ks = onePole (45, fs); ka = onePole (0.4, fs); kr = onePole (35, fs); f = s = m = 0; }
    inline double run (double x)
    {
        x = x * x + 1e-12;
        f = x > f ? x + 0.3 * (f - x) : x + kf * (f - x);
        s = x + ks * (s - x);
        const double t = juce::jlimit (0.0, 1.0, (f / (s + 1e-12) - 2.0) / 8.0);
        m = t > m ? t + ka * (m - t) : t + kr * (m - t);
        return m;
    }
};

// ---------------------------------------------------------------- monophonic pitch tracker (zero-latency control signal)
struct Pitch
{
    int dec = 6, cnt = 0, w = 0, hop = 0; double acc = 0, fsd = 8000, f0 = 0, conf = 0;
    std::array<float, 1024> r {};
    void prepare (double fs) { dec = std::max (1, (int) std::round (fs / 8000)); fsd = fs / dec; r.fill (0); f0 = conf = 0; cnt = w = hop = 0; acc = 0; }
    inline void push (double x)
    {
        acc += x;
        if (++cnt < dec) return;
        r[(size_t) w] = (float) (acc / dec); w = (w + 1) & 1023; acc = 0; cnt = 0;
        if (++hop >= 256) { hop = 0; analyse(); }
    }
    void analyse()
    {
        float t[768]; double e0 = 0;
        for (int i = 0; i < 768; ++i) t[i] = r[(size_t) ((w + 256 + i) & 1023)];
        for (int i = 0; i < 512; ++i) e0 += t[i] * t[i];
        if (e0 < 1e-5) { conf = 0; return; }
        const int lo = std::max (6, (int) (fsd / 1100)), hi = std::min (250, (int) (fsd / 45));
        double ac[256] {}; double e = 0;
        for (int i = 0; i < 512; ++i) e += t[i + lo] * t[i + lo];
        double best = 0;
        for (int l = lo; l <= hi; ++l)
        {
            double s = 0; for (int i = 0; i < 512; ++i) s += t[i] * t[i + l];
            ac[l] = s / std::sqrt (e0 * e + 1e-12);
            best = std::max (best, ac[l]);
            e += t[l + 512] * t[l + 512] - t[l] * t[l];
        }
        conf = best; if (best < 0.8) return;
        for (int l = lo + 1; l < hi; ++l)
            if (ac[l] > 0.92 * best && ac[l] >= ac[l - 1] && ac[l] >= ac[l + 1])
            {
                const double d = ac[l - 1] - 2 * ac[l] + ac[l + 1], p = std::abs (d) > 1e-9 ? 0.5 * (ac[l - 1] - ac[l + 1]) / d : 0;
                f0 = fsd / (l + p); break;
            }
    }
};

// ---------------------------------------------------------------- K-weighted loudness, slow window, ungated-by-silence
struct Loud
{
    Coef c1, c2; BQ q[2][2]; double ms = 0, k = 0, gate = 0, kg = 0; bool first = true;
    void prepare (double fs)
    {
        {   const double K = std::tan (kPi * 1681.974450955533 / fs), Q = 0.7071752369554196, Vh = std::pow (10.0, 3.999843853973347 / 20), Vb = std::pow (Vh, 0.4996667741545416), a0 = 1 + K / Q + K * K;
            c1 = { (Vh + Vb * K / Q + K * K) / a0, 2 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0, 2 * (K * K - 1) / a0, (1 - K / Q + K * K) / a0 }; }
        {   const double K = std::tan (kPi * 38.13547087602444 / fs), Q = 0.5003270373238773, a0 = 1 + K / Q + K * K;
            c2 = { 1, -2, 1, 2 * (K * K - 1) / a0, (1 - K / Q + K * K) / a0 }; }
        k = onePole (2500, fs); kg = onePole (100, fs); reset();
    }
    void reset() { for (auto& a : q) for (auto& b : a) b.reset(); ms = gate = 0; first = true; }
    inline double kw (int ch, double x) { return q[ch][1].run (c2, q[ch][0].run (c1, x)); }
    inline void run (double l, double r, bool active)
    {
        l = kw (0, l); r = kw (1, r); const double p = l * l + r * r;
        if (active) ms = p + k * (ms - p);
    }
    double lufs() const { return -0.691 + 10 * std::log10 (std::max (1e-10, ms)); }
};

// ---------------------------------------------------------------- saturation. Level-compensated, unity small-signal gain.
inline double saturate (int mode, double x, double drive)
{
    const double g = dbToLin (drive);
    double v = x * g;
    switch (mode)
    {
        case 1: v = v + 0.35 * (std::tanh (v) - v) * std::min (1.0, v * v); if (std::abs (v) > 4) v = std::copysign (4.0, v); break;   // Warm: gentle odd
        case 2: { const double bias = 0.22; v = (std::tanh (0.9 * v + bias) - std::tanh (bias)) / (0.9 * (1 - std::tanh (bias) * std::tanh (bias))); break; } // Tube: asymmetric
        case 3: v = v / std::pow (1 + std::pow (std::abs (v), 2.5), 0.4); break;                                                          // Crunch
        default: return x;
    }
    return v / g;
}

// ---------------------------------------------------------------- EQ band
struct Band
{
    double fs = 48000; SecList sec; BQ st[2][kMaxSec]; int lastN = 0;
    double f = 0, g = 0, q = 0, wet = 0, dyn = 0, slow = -60, env = 0; int lastShape = -1, lastSlope = -1, lastPlace = -1;
    double cf = -1, cg = -1, cq = -1;
    Coef det; BQ dst[2]; double detF = -1; int detShape = -1;
    std::atomic<float> shownGain { 0 }, shownFreq { 0 };

    void prepare (double sr) { fs = sr; reset(); }
    void reset() { for (auto& a : st) for (auto& b : a) b.reset(); for (auto& d : dst) d.reset(); f = 0; wet = 0; dyn = 0; slow = -60; env = 0; cf = detF = -1; lastShape = -1; }

    // processes n <= 16 samples
    void run (const float* v, double gscale, double shift, const Pitch& pitch, double* L, double* R, const double* tm, const float* kL, const float* kR, int n)
    {
        const int mode = (int) v[bMode], shape = (int) v[bShape], slope = (int) v[bSlope], place = (int) v[bPlace];
        const bool on = v[bOn] > 0.5f && mode != 2;
        if (! on && wet < 1e-4) { if (wet != 0) { reset(); } shownGain = 0; return; }
        double tf = juce::jlimit (10.0, 20000.0, v[bFreq] * shift);
        if (v[bTrack] > 0.5f && pitch.conf > 0.8 && pitch.f0 > 0) { const double h = std::max (1.0, std::round (tf / pitch.f0)); tf = juce::jlimit (10.0, 20000.0, h * pitch.f0); }
        const double tg = v[bGain] * gscale, kc = std::exp (-n / (0.012 * fs));
        if (f <= 0) { f = tf; g = tg; q = v[bQ]; }
        f = std::exp (std::log (tf) + kc * (std::log (f) - std::log (tf))); g = tg + kc * (g - tg); q = v[bQ] + kc * (q - v[bQ]);
        if (shape != lastShape || slope != lastSlope || place != lastPlace) { for (auto& a : st) for (auto& b : a) b.reset(); lastShape = shape; lastSlope = slope; lastPlace = place; cf = -1; wet = 0; }

        if (mode == 1)
        {
            if (std::abs (detF - f) > f * 0.001 || detShape != shape)
            {
                detF = f; detShape = shape; const double w = std::min (0.9 * kPi, 2 * kPi * f / fs);
                det = shape == sLowShelf || shape == sHighCut ? design::lowPass (w, 0.7071) : shape == sHighShelf || shape == sLowCut ? design::highPass (w, 0.7071) : design::bandPass (w, juce::jlimit (0.3, 12.0, q));
            }
            const bool ext = v[bExt] > 0.5f && kL != nullptr;
            double p = 0;
            for (int i = 0; i < n; ++i)
            {
                double a = ext ? kL[i] : L[i], b = ext ? kR[i] : R[i];
                if (place == 1) b = a; else if (place == 2) a = b; else if (place == 3) a = b = 0.5 * (a + b); else if (place == 4) { a = 0.5 * (a - b); b = -a; }
                a = dst[0].run (det, a); b = dst[1].run (det, b); p = std::max (p, std::max (a * a, b * b));
            }
            const double pk = std::exp (-n / (0.005 * fs)); env = std::max (p, env * pk);
            const double lv = 0.5 * linToDb (env);
            if (lv > -75) slow += (lv - slow) * (1 - std::exp (-n / (1.5 * fs)));
            const double thr = v[bAutoThr] > 0.5f ? slow + 1.5 + (v[bThr] + 30) * 0.3 : v[bThr];
            const double over = std::max (0.0, lv - thr) * (1 - 1.0 / v[bRatio]), rng = std::abs (v[bRange]);
            const double t = rng < 0.01 ? 0.0 : std::min (over, rng) / rng;
            const double k = std::exp (-n / ((t > dyn ? v[bAtk] : v[bRel]) * 0.001 * fs));
            dyn = t + k * (dyn - t);
        }
        else dyn = 0;
        const double eg = juce::jlimit (-36.0, 36.0, g + (mode == 1 ? v[bRange] * gscale * dyn : 0.0));
        if (std::abs (eg - cg) > 0.004 || std::abs (f - cf) > f * 1e-5 || std::abs (q - cq) > q * 1e-4)
        {
            cf = f; cg = eg; cq = q; designBand (sec, shape, f, eg, q, slope, fs);
            for (int s = sec.n; s < lastN; ++s) { st[0][s].reset(); st[1][s].reset(); }
            lastN = sec.n;
        }
        shownGain = (float) eg; shownFreq = (float) f;
        const double wt = on ? 1.0 : 0.0, kw = std::exp (-1.0 / (0.006 * fs)); const int focus = (int) v[bFocus];
        for (int i = 0; i < n; ++i)
        {
            double a = L[i], b = R[i]; const bool ms = place >= 3;
            if (ms) { const double m = 0.5 * (a + b), s = 0.5 * (a - b); a = m; b = s; }
            const bool doA = place == 0 || place == 1 || place == 3, doB = place == 0 || place == 2 || place == 4;
            wet = wt + kw * (wet - wt); if (wt > 0.5 && wet > 0.99999) wet = 1;
            const double w = focus == 0 ? wet : focus == 1 ? wet * tm[i] : wet * (1 - tm[i]);
            if (doA) { double y = a; for (int s = 0; s < sec.n; ++s) y = st[0][s].run (sec.c[s], y); a += w * (y - a); }
            if (doB) { double y = b; for (int s = 0; s < sec.n; ++s) y = st[1][s].run (sec.c[s], y); b += w * (y - b); }
            if (ms) { L[i] = a + b; R[i] = a - b; } else { L[i] = a; R[i] = b; }
        }
    }
};

// ---------------------------------------------------------------- spectral dynamics
// Latency modes: STFT (perfect reconstruction when idle, latency = N). Zero mode: the same analysis steers 8 tracking notches.
struct Spectral
{
    double fs = 48000; int N = 0, hop = 0, order = 0; bool zero = true;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> win, inL, inR, outL, outR, bufL, bufR, red[5], mag[2], logm, pre, weight[kBands];
    std::vector<int> loB, hiB;
    float wkey[kBands][6] {};
    int pos = 0, cnt = 0;
    struct Notch { double f = 0, g = 0, tg = 0, q = 8; BQ a, b; Coef c; };
    Notch nt[8];
    std::atomic<float> maxRed { 0 };

    void prepare (double sr, int latMode)      // 0 zero, 1 low, 2 mix
    {
        fs = sr; zero = latMode == 0;
        order = latMode == 1 ? 9 : 11; if (fs > 60000) ++order; if (fs > 120000) ++order;
        N = 1 << order; hop = N / 4;
        fft = std::make_unique<juce::dsp::FFT> (order);
        win.resize ((size_t) N); for (int i = 0; i < N; ++i) win[(size_t) i] = (float) std::sin (kPi * (i + 0.5) / N);   // sqrt-Hann both ways, 4x overlap sums to 2
        for (auto* p : { &inL, &inR, &outL, &outR }) p->assign ((size_t) N, 0.f);
        bufL.assign ((size_t) N * 2, 0.f); bufR = bufL;
        const size_t H = (size_t) N / 2 + 1;
        for (auto& r : red) r.assign (H, 0.f);
        for (auto& m : mag) m.assign (H, 0.f);
        logm.assign (H, 0.f); pre.assign (H + 1, 0.f);
        for (auto& w : weight) w.assign (H, 0.f);
        for (auto& k : wkey) for (auto& x : k) x = -999;
        loB.resize (H); hiB.resize (H);
        for (int i = 0; i < (int) H; ++i) { const int d = std::max (4, (int) (i * 0.22)); loB[(size_t) i] = std::max (1, i - d); hiB[(size_t) i] = std::min ((int) H - 1, i + d); }
        pos = cnt = 0; for (auto& n : nt) n = Notch();
    }
    int latency() const { return zero ? 0 : N; }

    void updateWeights (const float* v, double shift)
    {
        for (int b = 0; b < kBands; ++b)
        {
            const float* p = v + b * kBF;
            if (p[bOn] < 0.5f || (int) p[bMode] != 2) continue;
            const float key[6] = { p[bShape], (float) (p[bFreq] * shift), p[bQ], p[bSlope], 0, 0 };
            if (std::equal (key, key + 6, wkey[b])) continue;
            std::copy (key, key + 6, wkey[b]);
            SecList s; const int sh = (int) p[bShape];
            const int use = sh == sLowShelf || sh == sHighShelf ? sh : sh == sLowCut ? (int) sHighShelf : sh == sHighCut ? (int) sLowShelf : (int) sBell;
            designBand (s, use, juce::jlimit (10.0, 20000.0, p[bFreq] * shift), 6.0, p[bQ], 1, fs);
            for (int i = 0; i <= N / 2; ++i) weight[b][(size_t) i] = (float) juce::jlimit (0.0, 1.0, linToDb (s.c[0].mag (2 * kPi * i / N)) / 6.0);
        }
    }

    // reduction for channel set "place" from power spectrum m, smoothing over time with state red[place]
    void compute (const float* v, double gscale, int place, const std::vector<float>& pw)
    {
        const int H = N / 2 + 1; auto& r = red[place];
        bool any = false; for (int b = 0; b < kBands; ++b) any |= v[b * kBF + bOn] > 0.5f && (int) v[b * kBF + bMode] == 2 && (int) v[b * kBF + bPlace] == place;
        if (! any) { for (auto& x : r) x *= 0.8f; return; }
        for (int i = 0; i < H; ++i) logm[(size_t) i] = 10.f * std::log10 (pw[(size_t) i] + 1e-12f);
        pre[0] = 0; for (int i = 0; i < H; ++i) pre[(size_t) i + 1] = pre[(size_t) i] + logm[(size_t) i];
        const double dt = hop / fs;
        for (int i = 1; i < H; ++i)
        {
            const float base = (pre[(size_t) hiB[(size_t) i] + 1] - pre[(size_t) loB[(size_t) i]]) / (float) (hiB[(size_t) i] - loB[(size_t) i] + 1);
            const float lev = std::max (logm[(size_t) i], std::max (logm[(size_t) i - 1], logm[(size_t) std::min (i + 1, H - 1)]) - 3.f);
            double t = 0; double atk = 8, rel = 120;
            if (lev > -75 + 20 * std::log10 ((float) N / 8))
                for (int b = 0; b < kBands; ++b)
                {
                    const float* p = v + b * kBF;
                    if (p[bOn] < 0.5f || (int) p[bMode] != 2 || (int) p[bPlace] != place) continue;
                    const double sens = p[bAutoThr] > 0.5f ? 7.0 : juce::jlimit (2.0, 24.0, 7.0 + (p[bThr] + 30) * 0.3);
                    const double ex = (lev - base - sens) * (1 - 1.0 / p[bRatio]);
                    if (ex > 0) { const double rr = std::min (ex, (double) std::abs (p[bRange])) * weight[b][(size_t) i]; if (rr > std::abs (t)) { t = p[bRange] < 0 ? -rr : rr; atk = p[bAtk]; rel = p[bRel]; } }
                }
            t *= juce::jlimit (0.0, 2.0, gscale);
            const double k = std::exp (-dt * 1000 / (std::abs (t) > std::abs (r[(size_t) i]) ? atk : rel));
            r[(size_t) i] = (float) (t + k * (r[(size_t) i] - t));
        }
    }

    void frame (const float* v, double gscale)
    {
        const int H = N / 2 + 1;
        for (int i = 0; i < N; ++i) { const int j = (pos + i) & (N - 1); bufL[(size_t) i] = inL[(size_t) j] * win[(size_t) i]; bufR[(size_t) i] = inR[(size_t) j] * win[(size_t) i]; }
        fft->performRealOnlyForwardTransform (bufL.data()); fft->performRealOnlyForwardTransform (bufR.data());
        bool used[5] {}; for (int b = 0; b < kBands; ++b) if (v[b * kBF + bOn] > 0.5f && (int) v[b * kBF + bMode] == 2) used[(int) v[b * kBF + bPlace]] = true;
        auto power = [&] (int place) {
            for (int i = 0; i < H; ++i)
            {
                const float lr = bufL[(size_t) (2 * i)], li = bufL[(size_t) (2 * i + 1)], rr = bufR[(size_t) (2 * i)], ri = bufR[(size_t) (2 * i + 1)];
                float p = 0;
                if (place == 0) p = std::max (lr * lr + li * li, rr * rr + ri * ri); else if (place == 1) p = lr * lr + li * li; else if (place == 2) p = rr * rr + ri * ri;
                else { const float s = place == 3 ? 1.f : -1.f; const float a = 0.5f * (lr + s * rr), b = 0.5f * (li + s * ri); p = a * a + b * b; }
                mag[0][(size_t) i] = p;
            } };
        float mx = 0;
        for (int p = 0; p < 5; ++p) { if (used[p]) power (p); compute (v, gscale, p, mag[0]); for (float x : red[p]) mx = std::max (mx, std::abs (x)); }
        maxRed = mx;
        if (zero) { steer(); return; }
        if (mx > 0.001f)
            for (int i = 0; i < H; ++i)
            {
                const size_t k = (size_t) i * 2;
                const float gl = (float) dbToLin (red[0][(size_t) i] + red[1][(size_t) i]), gr = (float) dbToLin (red[0][(size_t) i] + red[2][(size_t) i]);
                const float gm = (float) dbToLin (red[3][(size_t) i]), gs = (float) dbToLin (red[4][(size_t) i]);
                for (size_t c = k; c < k + 2; ++c)
                {
                    const float a = bufL[c] * gl, b = bufR[c] * gr, m = 0.5f * (a + b) * gm, s = 0.5f * (a - b) * gs;
                    bufL[c] = m + s; bufR[c] = m - s;
                }
            }
        fft->performRealOnlyInverseTransform (bufL.data()); fft->performRealOnlyInverseTransform (bufR.data());
        for (int i = 0; i < N; ++i) { const int j = (pos + i) & (N - 1); outL[(size_t) j] += bufL[(size_t) i] * win[(size_t) i] * 0.5f; outR[(size_t) j] += bufR[(size_t) i] * win[(size_t) i] * 0.5f; }
    }

    void steer()     // zero latency: the 8 deepest local extremes become smoothed narrow bells
    {
        struct Pk { double f, g; } pk[8]; int np = 0; const auto& r = red[0];
        for (int i = 2; i < N / 2 - 1; ++i)
        {
            const double a = std::abs (r[(size_t) i]);
            if (a < 0.5 || a < std::abs (r[(size_t) i - 1]) || a <= std::abs (r[(size_t) i + 1])) continue;
            if (np == 8 && a <= std::abs (pk[7].g)) continue;
            int j = np < 8 ? np++ : 7;
            while (j > 0 && std::abs (pk[j - 1].g) < a) { pk[j] = pk[j - 1]; --j; }
            pk[j] = { i * fs / N, (double) r[(size_t) i] };
        }
        bool claimed[8] {};
        for (auto& n : nt) n.tg = 0;
        for (int p = 0; p < np; ++p)
        {
            int best = -1; double bd = 0.12;
            for (int k = 0; k < 8; ++k) if (! claimed[k] && nt[k].f > 0 && std::abs (std::log2 (nt[k].f / pk[p].f)) < bd) { bd = std::abs (std::log2 (nt[k].f / pk[p].f)); best = k; }
            if (best < 0) for (int k = 0; k < 8; ++k) if (! claimed[k] && std::abs (nt[k].g) < 0.05) { best = k; nt[k].f = pk[p].f; nt[k].g = 0; nt[k].a.reset(); nt[k].b.reset(); break; }
            if (best < 0) continue;
            claimed[best] = true; nt[best].tg = pk[p].g; nt[best].f += 0.5 * (pk[p].f - nt[best].f);
            nt[best].q = juce::jlimit (3.0, 14.0, nt[best].f / (3.0 * fs / N));
        }
    }

    void run (const float* v, double gscale, double shift, float* L, float* R, int n)
    {
        updateWeights (v, shift);
        for (int i = 0; i < n; ++i)
        {
            inL[(size_t) pos] = L[i]; inR[(size_t) pos] = R[i];
            if (! zero) { L[i] = outL[(size_t) pos]; R[i] = outR[(size_t) pos]; outL[(size_t) pos] = outR[(size_t) pos] = 0; }
            pos = (pos + 1) & (N - 1);
            if (++cnt >= hop) { cnt = 0; frame (v, gscale); }
        }
        if (! zero) return;
        for (auto& k : nt)
        {
            if (k.f <= 0 || (std::abs (k.g) < 0.01 && k.tg == 0)) { k.g = 0; continue; }
            for (int s = 0; s < n; s += 16)
            {
                const int m = std::min (16, n - s); k.g += (k.tg - k.g) * (1 - std::exp (-m / (0.01 * fs)));
                k.c = design::bell (2 * kPi * k.f / fs, k.g, k.q);
                for (int i = s; i < s + m; ++i) { L[i] = (float) k.a.run (k.c, L[i]); R[i] = (float) k.b.run (k.c, R[i]); }
            }
        }
    }
};
