#include "Analysis.h"
#include <algorithm>
#include <array>
#include <numeric>
using namespace juce;

const char* const kSourceNames[kNumSources] = { "Auto-detect", "Kick", "Bass", "Snare / percussion", "Hats / cymbals", "Drum loop", "Vocal", "Melodic (synth, guitar, keys)", "Pad / sustained", "Full mix / bus", "Not sure" };

static double pct (std::vector<double> v, double p) { if (v.empty()) return 0; std::sort (v.begin(), v.end()); return v[(size_t) jlimit (0, (int) v.size() - 1, (int) (p * (v.size() - 1)))]; }
static double ramp (double x, double a, double b) { return jlimit (0.0, 1.0, (x - a) / (b - a)); }

#include "VocalModel.h"
#include "MixModel.h"
#include "SourceModel.h"

Analysis analyse (const float* L, const float* R, int n, double fs)
{
    Analysis a; a.fs = fs;
    // ---- clean-up and gating
    for (int i = 0; i < n; ++i) if (! std::isfinite (L[i]) || ! std::isfinite (R[i])) { a.error = "The signal contains invalid samples."; return a; }
    const int hopE = std::max (1, (int) (0.02 * fs)); std::vector<double> er;
    for (int s = 0; s + hopE <= n; s += hopE) { double p = 0; for (int i = s; i < s + hopE; ++i) p += 0.5 * (L[i] * L[i] + R[i] * R[i]); er.push_back (10 * std::log10 (p / hopE + 1e-12)); }
    if (er.empty()) { a.error = "Nothing was captured."; return a; }
    const double top = *std::max_element (er.begin(), er.end()), gate = std::max (-65.0, top - 45);
    int act = 0; for (double e : er) if (e > gate) ++act;
    a.seconds = act * hopE / fs;
    if (top < -60) { a.error = "It is silent (or nearly). Play the track and press again."; return a; }
    if (a.seconds < 0.4) { a.error = "Only " + String (a.seconds, 2) + " s of sound was heard. Play a busier part and press again."; return a; }

    // ---- levels
    double pk = 0, sll = 0, srr = 0, slr = 0; int run = 0; float last = 0;
    for (int i = 0; i < n; ++i)
    {
        const double l = L[i], r = R[i]; pk = std::max (pk, std::max (std::abs (l), std::abs (r))); sll += l * l; srr += r * r; slr += l * r;
        if (std::abs (l) > 0.25 && std::abs (L[i] - last) < 1e-6f) ++run; else run = 0; last = L[i]; if (run == 2 && std::abs (l) >= 0.97 * pk) ++a.clipped;
    }
    a.peak = linToDb (pk); a.corr = (sll > 1e-9 && srr > 1e-9) ? slr / std::sqrt (sll * srr) : 1;
    const double mid = sll + srr + 2 * slr, side = sll + srr - 2 * slr; a.sideRel = 10 * std::log10 ((side + 1e-9) / (mid + 1e-9));
    // gated loudness and short-term spread
    {
        Loud ld; ld.prepare (fs); const int blk = (int) (0.4 * fs), hop = blk / 4; std::vector<double> c ((size_t) n); for (int i = 0; i < n; ++i) { const double l = ld.kw (0, L[i]), r = ld.kw (1, R[i]); c[(size_t) i] = l * l + r * r; }
        std::vector<double> st; for (int s = 0; s + blk <= n; s += hop) { double p = 0; for (int i = s; i < s + blk; ++i) p += c[(size_t) i]; st.push_back (-0.691 + 10 * std::log10 (p / blk + 1e-12)); }
        double p = 0; int k = 0; std::vector<double> g; for (double x : st) if (x > -70) { p += std::pow (10, x / 10); ++k; }
        const double rel = k ? 10 * std::log10 (p / k) - 10 : -70; p = 0; k = 0; for (double x : st) if (x > rel) { p += std::pow (10, x / 10); ++k; g.push_back (x); }
        a.lufs = k ? 10 * std::log10 (p / k) : 10 * std::log10 (std::accumulate (c.begin(), c.end(), 1e-12) / n) - 0.691;
        a.lra = g.size() > 3 ? pct (g, 0.95) - pct (g, 0.1) : 0;
    }
    double ap = 0; for (double e : er) if (e > gate) ap += std::pow (10, e / 10); a.crest = a.peak - 10 * std::log10 (ap / std::max (1, act) + 1e-12);
    { const double p95 = pct (er, 0.95); int s = 0; for (double e : er) if (e > p95 - 10) ++s; a.sustain = s / (double) er.size(); }

    // ---- spectrum
    const int ord = fs > 60000 ? 13 : 12, N = 1 << ord, H = N / 2; dsp::FFT fft (ord); std::vector<float> x ((size_t) N * 2), win ((size_t) N);
    for (int i = 0; i < N; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPi * (i + 0.5) / N));
    std::vector<double> avg ((size_t) H, 1e-14), exSum ((size_t) H, 0), prev; std::vector<int> exCnt ((size_t) H, 0), exSeen ((size_t) H, -1); int frames = 0; double flatSum = 0; std::vector<double> sib;
    double lowM = 1e-12, lowS = 1e-12;
    // 22 mel bands, 13 cepstra per frame: the shape of the spectrum and how it moves
    constexpr int kMel = 22, kCep = 13; std::vector<double> melEdge; { const double m0 = 1127 * std::log (1 + 80 / 700.0), m1 = 1127 * std::log (1 + 9000 / 700.0); for (int i = 0; i < kMel + 2; ++i) melEdge.push_back (700 * (std::exp ((m0 + (m1 - m0) * i / (kMel + 1)) / 1127) - 1)); }
    std::vector<std::array<double, kCep>> ceps;
    std::vector<float> xs ((size_t) N * 2);
    for (int s = 0; s == 0 || s + N <= n; s += N / 2)
    {
        double p = 0; const int m = std::min (N, n - s); for (int i = 0; i < m; ++i) p += L[s + i] * L[s + i] + R[s + i] * R[s + i];
        if (10 * std::log10 (0.5 * p / std::max (1, m) + 1e-12) < gate - 3) { if (m < N) break; continue; }
        std::fill (x.begin(), x.end(), 0.f); std::fill (xs.begin(), xs.end(), 0.f); for (int i = 0; i < m; ++i) { x[(size_t) i] = 0.5f * (L[s + i] + R[s + i]) * win[(size_t) i]; xs[(size_t) i] = 0.5f * (L[s + i] - R[s + i]) * win[(size_t) i]; }
        fft.performRealOnlyForwardTransform (x.data()); fft.performRealOnlyForwardTransform (xs.data());
        std::vector<double> pw ((size_t) H), lg ((size_t) H), cum ((size_t) H + 1, 0.0);
        for (int i = 0; i < H; ++i)
        {
            const double pm = x[(size_t) (2 * i)] * x[(size_t) (2 * i)] + x[(size_t) (2 * i + 1)] * x[(size_t) (2 * i + 1)], ps = xs[(size_t) (2 * i)] * xs[(size_t) (2 * i)] + xs[(size_t) (2 * i + 1)] * xs[(size_t) (2 * i + 1)];
            pw[(size_t) i] = (pm + ps) / ((double) N * N); avg[(size_t) i] += pw[(size_t) i]; lg[(size_t) i] = 10 * std::log10 (pw[(size_t) i] + 1e-14); cum[(size_t) i + 1] = cum[(size_t) i] + lg[(size_t) i];
            const double f = i * fs / N; if (f > 25 && f < 110) { lowM += pm; lowS += ps; }
        }
        {
            double mel[kMel]; double mxm = -200; for (int m2 = 0; m2 < kMel; ++m2) { const double lo = melEdge[(size_t) m2], ce = melEdge[(size_t) m2 + 1], hi = melEdge[(size_t) m2 + 2]; double e = 0; for (int i = std::max (1, (int) (lo * N / fs)); i <= std::min (H - 1, (int) (hi * N / fs) + 1); ++i) { const double f = i * fs / N; const double w = f < ce ? (f - lo) / (ce - lo) : (hi - f) / (hi - ce); if (w > 0) e += w * pw[(size_t) i]; } mel[m2] = 10 * std::log10 (e + 1e-13); mxm = std::max (mxm, mel[m2]); }
            std::array<double, kCep> c {}; for (int k = 0; k < kCep; ++k) { for (int m2 = 0; m2 < kMel; ++m2) c[(size_t) k] += std::max (mel[m2], mxm - 60) * std::cos (kPi * k * (m2 + 0.5) / kMel); c[(size_t) k] /= kMel; } ceps.push_back (c);
        }
        double fl = 0, fa = 0; int fc = 0; double sb = 1e-14, vb = 1e-14;
        for (int i = 4; i < H - 4; ++i)
        {
            const double f = i * fs / N; if (f > 14000) break;
            if (f > 200 && f < 8000) { fl += lg[(size_t) i]; fa += pw[(size_t) i]; ++fc; }
            if (f > 5000 && f < 10000) sb += pw[(size_t) i]; if (f > 300 && f < 3500) vb += pw[(size_t) i];
            if (f < 150) continue;
            const int w = std::max (6, (int) (i * 0.16)), l = std::max (1, i - w), h = std::min (H - 1, i + w); // compare with the louder side, so the last partial before a steep roll-off is not mistaken for a peak
            const double base = std::max ((cum[(size_t) i + 1] - cum[(size_t) l]) / (i - l + 1), (cum[(size_t) h + 1] - cum[(size_t) i]) / (h - i + 1));
            if (lg[(size_t) i] - base > 9 && lg[(size_t) i] >= lg[(size_t) i - 1] && lg[(size_t) i] >= lg[(size_t) i + 1]) for (int d = -1; d <= 1; ++d) if (exSeen[(size_t) (i + d)] != frames) { exSeen[(size_t) (i + d)] = frames; exSum[(size_t) (i + d)] += lg[(size_t) i] - base; ++exCnt[(size_t) (i + d)]; }   // each bin at most once per frame
        }
        if (fc) flatSum += (fl / fc) - 10 * std::log10 (fa / fc + 1e-14);
        sib.push_back (10 * std::log10 (sb / vb)); ++frames;
        if (m < N) break;
    }
    if (frames == 0) { a.error = "Not enough steady sound to analyse."; return a; }
    for (auto& v : avg) v /= frames;
    a.flat = flatSum / frames; a.sib = pct (sib, 0.95) - pct (sib, 0.4); const double sibTop = pct (sib, 0.95); if (sibTop < -14) a.sib = 0;
    a.lowSideRel = 10 * std::log10 (lowS / lowM);
    double tot = 1e-14, cen = 0; static const double edge[7] = { 20, 60, 150, 500, 2000, 6000, 17000 };
    for (int i = 1; i < H; ++i) { const double f = i * fs / N; if (f > 17000) break; tot += avg[(size_t) i]; cen += avg[(size_t) i] * std::log2 (std::max (20.0, f)); for (int k = 0; k < 6; ++k) if (f >= edge[k] && f < edge[k + 1]) a.share[k] += avg[(size_t) i]; }
    for (auto& s : a.share) s /= tot; a.centroid = std::pow (2, cen / tot);
    for (int b = 0; b < kThirds; ++b)
    {
        const double lo = thirdHz (b) * std::pow (2, -1 / 6.0), hi = thirdHz (b) * std::pow (2, 1 / 6.0); double s = 0; const double binW = fs / N;
        for (int i = std::max (1, (int) (lo / binW)); i <= std::min (H - 1, (int) (hi / binW) + 1); ++i) { const double ov = std::max (0.0, std::min (hi, (i + 0.5) * binW) - std::max (lo, (i - 0.5) * binW)) / binW; s += avg[(size_t) i] * ov; }
        a.third[b] = 10 * std::log10 (s + 1e-14);
    }
    for (int b = 0; b < kThirds; ++b) { double s = 0, w = 0; for (int d = -2; d <= 2; ++d) if (b + d >= 0 && b + d < kThirds) { const double g = 3 - std::abs (d); s += g * std::pow (10, a.third[b + d] / 10); w += g; } a.smooth[b] = 10 * std::log10 (s / w); }
    { double c = 0; a.lowEdge = 20; for (int i = 1; i < H; ++i) { c += avg[(size_t) i]; if (c > 0.004 * tot) { a.lowEdge = std::max (20.0, i * fs / N); break; } } double sub = 1e-14; for (int i = 1; i < H && i * fs / N < 19; ++i) sub += avg[(size_t) i]; a.rumble = 10 * std::log10 (sub / tot); }
    { double sx = 0, sy = 0, sxx = 0, sxy = 0; int k = 0; for (int b = 7; b < 27; ++b) { const double X = b / 3.0, Y = a.smooth[b]; sx += X; sy += Y; sxx += X * X; sxy += X * Y; ++k; } a.slope = (k * sxy - sx * sy) / (k * sxx - sx * sx); }

    // ---- pitch, onsets, decay tail
    {
        Pitch pt; pt.prepare (fs); std::vector<double> f; int tries = 0, vo = 0; const int step = pt.dec * 256;
        for (int i = 0; i < n; ++i) { pt.push (0.5 * (L[i] + R[i])); if (i > step * 4 && i % step == 0) { if (er[(size_t) std::min ((int) er.size() - 1, i / hopE)] > gate) { ++tries; if (pt.conf > 0.86 && pt.f0 > 20) { ++vo; f.push_back (12 * std::log2 (pt.f0 / 55)); } } } }
        a.voiced = tries ? vo / (double) tries : 0; if (! f.empty()) { const double m = pct (f, 0.5); a.f0 = 55 * std::pow (2, m / 12); a.f0var = pct (f, 0.9) - pct (f, 0.1); }
    }
    {
        int on = 0, lastOn = -100; const int h = std::max (1, (int) (0.005 * fs)); std::vector<double> e; for (int s = 0; s + h <= n; s += h) { double p = 0; for (int i = s; i < s + h; ++i) p += L[i] * L[i] + R[i] * R[i]; e.push_back (10 * std::log10 (p / h * 0.5 + 1e-9)); }
        for (int i = 8; i < (int) e.size(); ++i) { const double before = (e[(size_t) i - 4] + e[(size_t) i - 5] + e[(size_t) i - 6] + e[(size_t) i - 7]) / 4; if (e[(size_t) i] - before > 6 && e[(size_t) i] > top - 22 && i - lastOn > 14) { ++on; lastOn = i; } }
        a.onsets = on / std::max (0.5, a.seconds);
        // slowest steady fall after the sound stops: an estimate of reverberation already present
        std::vector<double> falls; for (size_t i = 5; i + 25 < er.size(); ++i) if (er[i] > top - 12 && er[i + 1] < er[i]) { size_t j = i; while (j + 1 < er.size() && er[j + 1] <= er[j] + 0.7 && er[j] > top - 42) ++j; const double d = er[i] - er[j]; if (d > 18 && j > i + 2) { falls.push_back (60.0 * (j - i) * 0.02 / d); i = j; } }
        a.tail = falls.empty() ? 0 : pct (falls, 0.5);
    }
    // ---- resonances: narrow, persistent, and not simply the note being played
    int dom = 1; for (int i = 1; i < H; ++i) if (avg[(size_t) i] > avg[(size_t) dom]) dom = i;
    a.dominant = dom * fs / N;
    // Chords defeat the single-pitch tracker. Collect the notes actually present (strong narrow low peaks) so their harmonics are never called faults.
    std::vector<double> notes; const bool hasNotes = a.voiced > 0.3 || a.flat < -9;
    if (hasNotes)
        for (int i = std::max (6, (int) (50 * N / fs)); i < H - 6 && i * fs / N < 1500; ++i)
        {
            const double v = avg[(size_t) i]; if (v < avg[(size_t) dom] * 1e-4) continue;
            if (v < avg[(size_t) i - 1] || v < avg[(size_t) i + 1] || v < avg[(size_t) i - 2] || v < avg[(size_t) i + 2]) continue;
            const int w = std::max (6, (int) (i * 0.16)); double m = 0; int k = 0; for (int j = std::max (1, i - w); j <= std::min (H - 1, i + w); ++j) { m += 10 * std::log10 (avg[(size_t) j] + 1e-14); ++k; }
            if (10 * std::log10 (v + 1e-14) - m / k < 5) continue;
            const double l = std::log (avg[(size_t) i - 1] + 1e-14), c = std::log (v + 1e-14), r = std::log (avg[(size_t) i + 1] + 1e-14), den = l - 2 * c + r;
            notes.push_back ((i + (den < -1e-9 ? std::clamp (0.5 * (l - r) / den, -0.5, 0.5) : 0.0)) * fs / N);
        }
    auto chordHarmonic = [&] (double f) { for (double q : notes) { const double h = std::round (f / q); if (h >= 2 && h <= 16 && std::abs (f - h * q) < std::max (0.007 * f, (1.0 + 0.15 * h) * fs / N)) return true; } return false; };
    for (int i = 5; i < H - 5; ++i)
    {
        if (a.dominant < 600 && std::abs (std::log2 (i / (double) dom)) < 0.4) continue;        // the strongest component is the sound's own body
        const double per = exCnt[(size_t) i] / (double) frames; if (frames < 20 || per < 0.8) continue;       // music changes notes; a fault does not
        if (exCnt[(size_t) i] < exCnt[(size_t) i - 1] || exCnt[(size_t) i] < exCnt[(size_t) i + 1]) continue;
        const double f = i * fs / N, ex = exSum[(size_t) i] / exCnt[(size_t) i]; bool harm = false;
        if (a.voiced > 0.3 && a.f0 > 0 && a.f0var < 2.0) { const double h = f / a.f0; harm = std::abs (h - std::round (h)) * a.f0 < std::max (12.0, 2.5 * fs / N); }
        // a moving melody puts energy around its fundamental and first harmonics: never treat that as a fault
        if (a.voiced > 0.3 && a.f0 > 0 && (f < a.f0 * 2.6 || per < 0.9)) continue;
        if (ex < 11 || (a.flat < -13 && f < 1500) || (a.flat < -18 && per < 0.95)) continue;       // tonal material: peaks are the music
        if (harm || chordHarmonic (f) || 10 * std::log10 (avg[(size_t) i] / tot) < -45) continue;
        bool dup = false; for (auto& r : a.res) if (std::abs (std::log2 (r.f / f)) < 0.12) { dup = true; if (ex * per > r.excess * r.persist) r = { f, ex, per }; } if (! dup) a.res.push_back ({ f, ex, per });
    }
    std::sort (a.res.begin(), a.res.end(), [] (auto& p, auto& q) { return p.excess * p.persist > q.excess * q.persist; });
    if (a.res.size() > 3) a.res.clear();                      // that many persistent peaks is musical content, not a fault

    // ---- vocal classifier features
    {
        int q = 0; auto put = [&] (double x) { if (q < Analysis::kFeat) a.feat[q++] = std::isfinite (x) ? x : 0; }; const double nf = std::max<size_t> (1, ceps.size());
        std::array<double, kCep> mu {}, sd {}, dl {}; for (auto& c : ceps) for (int k = 0; k < kCep; ++k) mu[(size_t) k] += c[(size_t) k] / nf; for (auto& c : ceps) for (int k = 0; k < kCep; ++k) sd[(size_t) k] += (c[(size_t) k] - mu[(size_t) k]) * (c[(size_t) k] - mu[(size_t) k]) / nf; for (size_t i = 1; i < ceps.size(); ++i) for (int k = 0; k < kCep; ++k) dl[(size_t) k] += std::abs (ceps[i][(size_t) k] - ceps[i - 1][(size_t) k]) / nf;
        for (int k = 1; k < kCep; ++k) put (mu[(size_t) k]); for (int k = 0; k < 9; ++k) put (std::sqrt (sd[(size_t) k])); for (int k = 0; k < 5; ++k) put (dl[(size_t) k]);
        put (a.voiced); put (a.f0 > 0 ? std::log2 (a.f0 / 200) : 0); put (std::min (a.f0var, 12.0)); put (a.onsets); put (a.sustain); put (a.flat); put (std::min (a.sib, 30.0)); put (std::min (a.lra, 25.0)); put (jlimit (-40.0, 0.0, a.sideRel)); put (std::log10 (a.share[0] + a.share[1] + 1e-5)); put (std::log10 (a.share[2] + 1e-5)); put (std::log10 (a.share[3] + 1e-5)); put (std::log10 (a.share[4] + a.share[5] + 1e-5)); put (std::log2 (std::max (40.0, a.centroid) / 1000)); put (std::min (a.tail, 4.0));
        a.vocalProb = vocalProbability (a.feat); a.mixProb = mixProbability (a.feat); sourceProbabilities (a.feat, a.typeProb);
    }
    // ---- source guess
    const double lows = a.share[0] + a.share[1], highs = a.share[4] + a.share[5];
    auto& s = a.score; const double perc = ramp (a.onsets, 0.5, 2), dead = 1 - ramp (a.sustain, 0.25, 0.65), pitched = ramp (a.voiced, 0.3, 0.7);
    s[srcKick]  = ramp (lows, 0.55, 0.85) * (0.35 * perc + 0.45 * dead + 0.2) * (1 - 0.7 * ramp (a.sustain, 0.45, 0.8)) * (1 - 0.6 * ramp (a.onsets, 4.5, 7)) * (1 - 0.4 * ramp (highs, 0.05, 0.15));
    s[srcBass]  = ramp (lows + 0.7 * a.share[2], 0.6, 0.88) * (0.35 + 0.4 * pitched + 0.25 * (1 - dead)) * (1 - ramp (a.f0, 160, 260)) * (1 - 0.8 * ramp (highs, 0.1, 0.3)) * (1 - 0.5 * perc * dead);
    s[srcHats]  = ramp (highs, 0.55, 0.85) * (0.55 + 0.45 * ramp (a.flat, -14, -6)) * (1 - 0.6 * pitched);
    s[srcPerc]  = perc * dead * (1 - ramp (lows, 0.35, 0.7)) * (1 - ramp (highs, 0.8, 0.95)) * (0.6 + 0.4 * ramp (a.flat, -16, -6)) * (1 - 0.6 * pitched) * (1 - 0.8 * ramp (-a.flat, 24, 38));
    s[srcDrums] = ramp (a.onsets, 1.2, 3) * ramp (a.crest, 6, 12) * ramp (lows, 0.12, 0.4) * ramp (highs, 0.004, 0.04) * (1 - 0.7 * pitched) * (1 - 0.6 * ramp (a.sustain, 0.5, 0.85));
    s[srcVocal] = ramp (a.voiced, 0.2, 0.55) * ramp (a.f0, 70, 100) * (1 - ramp (a.f0, 500, 750)) * ramp (a.f0var, 0.4, 2.5) * (1 - ramp (lows, 0.25, 0.6)) * (1 - 0.7 * ramp (a.sideRel, -20, -8)) * (0.6 + 0.2 * ramp (a.lra, 2, 6) + 0.2 * ramp (a.sib, 3, 9));
    const double tonal = std::max (pitched, 0.85 * ramp (-a.flat, 22, 38));          // chords defeat the pitch tracker but still have a very peaky spectrum
    s[srcMelodic] = tonal * (1 - ramp (lows, 0.45, 0.75)) * (0.35 + 0.3 * perc + 0.15 * ramp (a.centroid, 120, 300));
    s[srcPad]   = ramp (a.sustain, 0.7, 0.95) * (1 - ramp (a.onsets, 0.3, 1.2)) * (1 - ramp (lows, 0.4, 0.7)) * (0.5 + 0.2 * ramp (a.sideRel, -25, -10) + 0.2 * (1 - ramp (a.crest, 10, 16)));
    s[srcMix]   = ramp (lows, 0.08, 0.3) * ramp (highs, 0.002, 0.02) * ramp (a.sustain, 0.45, 0.75) * (0.55 + 0.25 * ramp (a.sideRel, -28, -14) + 0.2 * ramp (a.onsets, 0.5, 2)) * (1 - 0.5 * pitched) * (1 - 0.5 * ramp (a.crest, 17, 24)) * (1 - 0.55 * ramp (-a.flat, 14, 22));
    int bi = srcUnknown; double b1 = 0, b2 = 0; for (int i = srcKick; i <= srcMix; ++i) { if (s[i] > b1) { b2 = b1; b1 = s[i]; bi = i; } else b2 = std::max (b2, s[i]); }
    a.confidence = jlimit (0.0, 0.9, 0.9 * b1 * (0.55 + 0.45 * ramp (b1 - b2, 0, 0.3))); a.source = a.confidence < 0.33 ? srcUnknown : bi; a.ruleSource = a.source; a.ok = true;
    // One joint model decides, with the hand-written rule as a hint. The song and vocal models may settle a close call, but only in the direction the joint model already leans.
    {
        double p[9], sum = 0; for (int c = 0; c < 9; ++c) { p[c] = a.typeProb[c] * (a.ruleSource == srcKick + c ? std::exp (kRuleBeta) : 1.0); sum += p[c]; }
        int m = 0; for (int c = 1; c < 9; ++c) if (p[c] > p[m]) m = c; const double top = p[m] / sum; const int lean = srcKick + m;
        const bool tie = (lean == srcMix && a.mixProb >= 0.7) || (lean == srcVocal && a.vocalProb >= 0.9);
        if (top >= kSureAbove || tie) { a.source = lean; a.confidence = jlimit (0.35, 0.9, 0.95 * std::max (top, tie ? 0.55 : 0.0)); }
        else { a.source = srcUnknown; a.confidence = jlimit (0.05, 0.32, 0.5 * top); }
    }
    return a;
}

// ================================================================ curve fitting
static double bandDb (const FitBand& b, double hz, double fs) { SecList s; designBand (s, b.shape, b.f, b.g, b.q, 1, fs); return linToDb (s.c[0].mag (2 * kPi * std::min (hz, 0.49 * fs) / fs)); }
std::vector<FitBand> fitBands (const std::vector<double>& hz, const std::vector<double>& db, int maxBands, double fs)
{
    std::vector<FitBand> out; const int n = (int) hz.size(); if (n < 8) return out;
    std::vector<double> cur ((size_t) n, 0.0);
    auto err = [&] (const std::vector<double>& c) { double e = 0; for (int i = 0; i < n; ++i) e += (db[(size_t) i] - c[(size_t) i]) * (db[(size_t) i] - c[(size_t) i]); return e / n; };
    auto curveOf = [&] (const FitBand& b) { std::vector<double> c ((size_t) n); SecList s; designBand (s, b.shape, b.f, b.g, b.q, 1, fs); for (int i = 0; i < n; ++i) c[(size_t) i] = linToDb (s.c[0].mag (2 * kPi * std::min (hz[(size_t) i], 0.49 * fs) / fs)); return c; };
    auto refine = [&] (int passes) {
        std::vector<std::vector<double>> cs; for (auto& b : out) cs.push_back (curveOf (b));
        auto total = [&] { std::fill (cur.begin(), cur.end(), 0.0); for (auto& c : cs) for (int i = 0; i < n; ++i) cur[(size_t) i] += c[(size_t) i]; };
        total(); double best = err (cur); double sf = 0.25, sg = 1.5, sq = 0.3;
        for (int p = 0; p < passes; ++p)
        {
            bool any = false;
            for (size_t k = 0; k < out.size(); ++k) for (int m = 0; m < 6; ++m)
            {
                FitBand t = out[k]; if (m == 0) t.f *= std::pow (2, sf); if (m == 1) t.f *= std::pow (2, -sf); if (m == 2) t.g += sg; if (m == 3) t.g -= sg; if (m == 4) t.q *= 1 + sq; if (m == 5) t.q /= 1 + sq;
                t.f = jlimit (22.0, 19000.0, t.f); t.g = jlimit (-24.0, 24.0, t.g); t.q = jlimit (0.2, 8.0, t.q); if (t.shape != sBell) t.q = jlimit (0.5, 1.2, t.q);
                auto c = curveOf (t); std::vector<double> sum (cur); for (int i = 0; i < n; ++i) sum[(size_t) i] += c[(size_t) i] - cs[k][(size_t) i];
                const double e = err (sum); if (e < best - 1e-7) { best = e; out[k] = t; cs[k] = c; cur = sum; any = true; }
            }
            if (! any) { sf *= 0.5; sg *= 0.5; sq *= 0.5; if (sf < 0.004) break; }
        }
    };
    for (int b = 0; b < maxBands; ++b)
    {
        int w = 0; double mx = 0; for (int i = 0; i < n; ++i) { const double r = std::abs (db[(size_t) i] - cur[(size_t) i]); if (r > mx) { mx = r; w = i; } }
        if (mx < 0.6) break;
        const double pk = db[(size_t) w] - cur[(size_t) w]; int l = w, h = w; while (l > 0 && (db[(size_t) l] - cur[(size_t) l]) / pk > 0.5) --l; while (h < n - 1 && (db[(size_t) h] - cur[(size_t) h]) / pk > 0.5) ++h;
        FitBand f { sBell, hz[(size_t) w], pk, 1 };
        if (l == 0 && (db[0] - cur[0]) / pk > 0.5) { f.shape = sLowShelf; f.f = hz[(size_t) h]; f.q = 0.8; } else if (h == n - 1 && (db[(size_t) h] - cur[(size_t) h]) / pk > 0.5) { f.shape = sHighShelf; f.f = hz[(size_t) l]; f.q = 0.8; }
        else { const double oct = std::max (0.15, std::log2 (hz[(size_t) h] / hz[(size_t) l])); f.f = std::sqrt (hz[(size_t) h] * hz[(size_t) l]); f.q = jlimit (0.25, 8.0, 1.3 / oct); }
        out.push_back (f); refine (30);
    }
    refine (120);
    out.erase (std::remove_if (out.begin(), out.end(), [] (auto& b) { return std::abs (b.g) < 0.25; }), out.end());
    return out;
}

// ================================================================ the track's name as a hint
int sourceFromName (const String& nameIn)
{
    StringArray w; String cur; bool lastDigit = false;
    for (auto p = nameIn.getCharPointer(); ! p.isEmpty(); ++p)      // words; digits and camelCase also split ("Vocal1", "LeadVox")
    {
        const auto c = *p; const bool letter = CharacterFunctions::isLetter (c), up = letter && CharacterFunctions::isUpperCase (c);
        if (! letter || (up && cur.isNotEmpty() && CharacterFunctions::isLowerCase (cur.getLastCharacter()))) { if (cur.isNotEmpty()) w.add (cur.toLowerCase()); cur.clear(); }
        if (letter) cur += c;
    }
    ignoreUnused (lastDigit); if (cur.isNotEmpty()) w.add (cur.toLowerCase());
    if (nameIn.containsChar ('8') && nameIn.contains ("808")) w.add ("808");
    auto has = [&] (std::initializer_list<const char*> l) { for (auto& x : w) for (auto* k : l) if (x == k || x == String (k) + "s") return true; return false; };
    auto starts = [&] (std::initializer_list<const char*> l) { for (auto& x : w) for (auto* k : l) if (x.startsWith (k)) return true; return false; };
    if (has ({ "fx", "sfx", "riser", "impact", "sweep", "downlifter", "uplifter", "noise", "foley", "reverb", "delay", "return", "send", "silent" })) return srcUnknown;
    const bool drum = has ({ "drum", "break", "breakbeat", "beat", "drumloop", "drumkit" }), bassW = starts ({ "bass", "reese" }) || has ({ "sub", "808", "wobble", "growl", "subbass" });
    bool hit[kNumSources] {};
    hit[srcVocal] = starts ({ "vocal", "acap", "adlib" }) || has ({ "vox", "voc", "singer", "rap", "verse", "choir", "chant" });
    hit[srcKick] = has ({ "kick", "kik", "bd" }); hit[srcHats] = has ({ "hat", "hihat", "hh", "cymbal", "ride", "crash", "openhat" }); hit[srcPerc] = starts ({ "perc" }) || has ({ "snare", "clap", "rim", "rimshot", "tom", "conga", "bongo", "shaker", "snap", "tambourine" });
    hit[srcPad] = has ({ "pad", "atmo", "atmos", "drone", "string", "texture", "ambient" }); hit[srcMelodic] = starts ({ "synth", "melod", "chord" }) || has ({ "lead", "pluck", "arp", "key", "piano", "guitar", "gtr", "stab", "organ", "rhodes", "brass", "horn", "sax", "flute", "riff", "bell" });
    hit[srcMix] = has ({ "mix", "mixdown", "master", "main", "premaster" }); hit[srcBass] = bassW; hit[srcDrums] = drum;
    if (bassW && drum) { hit[srcBass] = hit[srcDrums] = false; if (has ({ "drum" }) && nameIn.containsIgnoreCase ("bass drum")) return srcKick; return srcUnknown; }      // "Drum & Bass" says nothing
    if (hit[srcVocal] && ! hit[srcMix] && ! hit[srcDrums] && ! hit[srcBass] && ! hit[srcPad] && ! has ({ "synth", "guitar", "piano" })) return srcVocal;                          // "Lead Vocal"
    if (hit[srcBass] && ! hit[srcKick] && ! hit[srcVocal] && ! hit[srcMix] && ! hit[srcPad]) return srcBass;                                                                      // "Synth Bass", "Bass Guitar"
    if (hit[srcDrums] && ! hit[srcMix] && ! hit[srcVocal] && ! hit[srcMelodic] && ! hit[srcPad]) return hit[srcKick] ? (int) srcKick : hit[srcHats] ? (int) srcHats : hit[srcPerc] ? (int) srcPerc : (int) srcDrums;
    int n = 0, f = srcUnknown; for (int i = srcKick; i <= srcMix; ++i) if (hit[i]) { ++n; f = i; }
    return n == 1 ? f : srcUnknown;
}
String trackFromTitle (const String& t) { const int i = t.indexOfChar ('/'); return i > 0 ? t.substring (i + 1).trim() : String(); }
void applyNameHint (Analysis& a, int named)
{
    if (! a.ok || named < srcKick || named > srcMix) return;
    if (a.source == named) { a.nameHint = 1; a.confidence = std::max (a.confidence, 0.85); return; }
    // the sound may veto: it is almost certainly a whole song, or the model is very sure of something else and sees nothing of the named kind
    int m = 0; for (int c = 1; c < 9; ++c) if (a.typeProb[c] > a.typeProb[m]) m = c;
    const bool song = named != srcMix && a.mixProb >= 0.9 && a.typeProb[8] >= 0.7, clash = a.typeProb[m] >= 0.85 && a.typeProb[named - srcKick] < 0.02;
    const bool loudSong = named != srcMix && named != srcDrums && a.lufs > -9 && a.crest < 10 && a.mixProb >= 0.6;
    // the model puts at least half its weight on one family and almost none on the named one
    static const int fam[9] = { 0, 1, 0, 0, 0, 2, 3, 3, 4 }; double g[5] {}; for (int c = 0; c < 9; ++c) g[fam[c]] += a.typeProb[c];
    const bool family = *std::max_element (g, g + 5) >= 0.5 && g[fam[named - srcKick]] < 0.05;
    // energy that this kind of part does not have (checked on 563 labelled stems, see training/name_veto.py)
    const double lows = a.share[0] + a.share[1], lowMid = lows + a.share[2], highs = a.share[4] + a.share[5]; bool odd = false;
    if (named == srcVocal) odd = lows > 0.35; else if (named == srcBass) odd = lowMid < 0.35 || highs > 0.35; else if (named == srcKick) odd = lowMid < 0.35;
    else if (named == srcHats) odd = lows > 0.25; else if (named == srcMelodic || named == srcPad) odd = lows > 0.75; else if (named == srcMix) odd = lows < 0.002 || highs < 0.00005;
    if (song || clash || loudSong || family || odd) { a.nameHint = 2; return; }
    a.source = named; a.confidence = 0.75; a.nameHint = 1;
}

// ================================================================ planning
bool planTouches (int i)
{
    if (i < kGlobal0) return true;
    switch (i - kGlobal0) { case gLat: case gOS: case gOrder: case gIn: case gOut: case gMix: case gBypass: case gAmount: case cExt: case gMatch: return false; default: return true; }
}

static String hzs (double f) { return f >= 1000 ? String (f / 1000, f >= 10000 ? 1 : 2) + " kHz" : String (roundToInt (f)) + " Hz"; }

Plan makePlan (const Analysis& a, const float* L, const float* R, int n, const float* current, int ov)
{
    Plan p; if (! a.ok) return p;
    p.source = ov > srcAuto ? ov : a.source; p.confidence = ov > srcAuto ? 1.0 : a.confidence;
    p.neutral.resize (kNumParams); for (int i = 0; i < kNumParams; ++i) p.neutral[(size_t) i] = planTouches (i) ? defaultValue (i) : current[i];
    p.target = p.neutral;
    auto& T = p.target; auto& Z = p.neutral; int slot = 0;
    auto set = [&] (int i, double v) { T[(size_t) i] = (float) v; };
    auto both = [&] (int i, double v) { T[(size_t) i] = Z[(size_t) i] = (float) v; };
    auto newBand = [&] (int shape, double f, double q) { if (slot >= kBands) return -1; const int b = slot++; set (bp (b, bOn), 1); both (bp (b, bShape), shape); both (bp (b, bFreq), f); both (bp (b, bQ), q); both (bp (b, bRange), 0); return b; };
    auto note = [&] (String w, String y) { p.notes.push_back ({ w, y }); };
    const int s = p.source; const bool master = s == srcMix && a.lufs > -11 && a.crest < 13; const bool lowSrc = s == srcKick || s == srcBass, narrow = lowSrc || s == srcHats || s == srcPerc || s == srcUnknown, bus = s == srcMix || s == srcDrums;

    // ---- 1. rumble
    {
        const double fc = bus || lowSrc || s == srcUnknown ? 22 : jlimit (25.0, 110.0, a.lowEdge * 0.75);
        double under = 0; for (int b = 0; b < kThirds; ++b) if (thirdHz (b) < fc * 0.95) under += std::pow (10, a.third[b] / 10); double all = 0; for (double t : a.third) all += std::pow (10, t / 10);
        const double rel = 10 * std::log10 (under / all + 1e-12);
        if ((fc > 24 && rel > -48) || a.rumble > -17)
        {
            const int b = newBand (sLowCut, fc, 1); both (bp (b, bSlope), 2); Z[(size_t) bp (b, bFreq)] = 10;
            note ("Low cut at " + hzs (fc), "There is energy " + String (roundToInt (-rel)) + " dB down underneath the sound's lowest useful note.");
        }
    }
    // ---- 2. broad balance: compare with the sound's own trend, correct a third of what sticks out
    {
        double mx = -200; for (double v : a.smooth) mx = std::max (mx, v);
        std::vector<int> idx; for (int b = 2; b < kThirds; ++b) if (a.smooth[b] > mx - 38 && thirdHz (b) >= a.lowEdge * 0.9) idx.push_back (b);
        if (idx.size() > 8)
        {
            double sx = 0, sy = 0, sxx = 0, sxy = 0; for (int b : idx) { sx += b; sy += a.smooth[b]; sxx += b * b; sxy += b * a.smooth[b]; } const double k = (double) idx.size(), sl = (k * sxy - sx * sy) / (k * sxx - sx * sx), ic = (sy - sl * sx) / k;
            const double dead = narrow ? 7 : s == srcMix ? 4 : 5, maxG = narrow ? 1.5 : s == srcMix ? 2.0 : 3.0; const int moves = narrow ? 1 : 3; std::vector<bool> used ((size_t) kThirds, false);
            for (int m = 0; m < moves; ++m)
            {
                int w = -1; double wd = 0; for (int b : idx) if (! used[(size_t) b]) { const double d = a.smooth[b] - (ic + sl * b); const double ad = d > 0 ? d : -d * 0.7; if (ad > dead && ad > wd) { wd = ad; w = b; } }
                if (w < 0) break;
                const double d = a.smooth[w] - (ic + sl * w); const bool fundamental = std::abs (std::log2 (thirdHz (w) / a.dominant)) < (narrow ? 0.6 : 0.2) || a.voiced > 0.3 && a.f0 > 0 && std::abs (std::log2 (thirdHz (w) / a.f0)) < 0.6;
                for (int q = w - 4; q <= w + 4; ++q) if (q >= 0 && q < kThirds) used[(size_t) q] = true;
                if (fundamental && d > 0) continue;                                    // never fight the note itself
                if (w >= kThirds - 2 || w == idx.front()) continue;                    // the ends of the range are shape, not balance
                if (d < 0 && (w == idx.front() || w == idx.back() || a.third[w] < mx - 20)) continue;   // never boost what is not really there
                if (master && d < 0) continue;
                const double g = jlimit (-maxG, maxG * 0.6, -0.35 * (d > 0 ? d - dead * 0.5 : d + dead * 0.5));
                if (std::abs (g) < 0.4) continue;
                const int b = newBand (sBell, thirdHz (w), 0.9); set (bp (b, bGain), g);
                note (String (g > 0 ? "+" : "") + String (g, 1) + " dB around " + hzs (thirdHz (w)), "This area sits " + String (std::abs (d), 1) + " dB " + (d > 0 ? "above" : "below") + " the sound's own overall tone. Only part of that is corrected.");
            }
        }
        if (s == srcMix)
        {
            const double tooDark = -5.5 - a.slope, tooBright = a.slope - 0.5;
            if (tooDark > 0 || tooBright > 0) { const double g = tooDark > 0 ? std::min (1.5, tooDark * 0.5 + 0.4) : -std::min (1.5, tooBright * 0.5 + 0.4); const int b = newBand (sHighShelf, 6000, 0.8); set (bp (b, bGain), g); note (String (g > 0 ? "+" : "") + String (g, 1) + " dB high shelf at 6 kHz", "The overall slope is " + String (a.slope, 1) + " dB per octave, outside the range most finished mixes fall in."); }
        }
    }
    // ---- 3. resonances: spectral bands only act while the peak is sticking out
    {
        int k = 0; if (! master) for (auto& r : a.res)
        {
            if (k >= 3 || lowSrc) break; const double rng = jlimit (1.5, bus ? 2.5 : 4.0, (r.excess - 7) * 0.4);
            const int b = newBand (sBell, r.f, 2.0); both (bp (b, bMode), 2); set (bp (b, bRange), -rng); ++k;
            note ("Resonance control at " + hzs (r.f) + ", up to -" + String (rng, 1) + " dB", "A narrow peak " + String (roundToInt (r.excess)) + " dB above its neighbours was there " + String (roundToInt (r.persist * 100)) + "% of the time and does not line up with the notes found.");
        }
    }
    // ---- 4. sibilance
    if (s == srcVocal && a.sib > 7)
    {
        const int b = newBand (sBell, 6800, 1.1); both (bp (b, bMode), 1); set (bp (b, bRange), -jlimit (2.0, 5.0, (a.sib - 5) * 0.5)); both (bp (b, bAtk), 2); both (bp (b, bRel), 60);
        note ("Dynamic cut near 6.8 kHz (de-ess)", "The 5-10 kHz area jumps " + String (roundToInt (a.sib)) + " dB on some syllables.");
    }
    // ---- 5. stereo bass
    if ((bus || s == srcPad || s == srcMelodic || s == srcBass) && a.lowSideRel > -10 && a.share[0] + a.share[1] > 0.08)
    {
        const int b = newBand (sLowCut, 90, 1); both (bp (b, bSlope), 1); both (bp (b, bPlace), 4); Z[(size_t) bp (b, bFreq)] = 10;
        note ("Sides low-cut at 90 Hz", "Below 110 Hz the side signal is only " + String (roundToInt (-a.lowSideRel)) + " dB under the centre, which can weaken bass on mono systems.");
    }
    // ---- 6. compression
    struct CP { int style; double ratio, atk, rel, knee, gr, crestMin; bool hp; }; static const CP cps[kNumSources] = { {},
        { 2, 3.0, 22,  90, 6, 2.5, 11, false }, { 3, 3.0, 12, 140, 10, 3.0, 8, false }, { 2, 3.0, 16, 80, 6, 2.5, 12, false }, { 6, 2.0, 5, 60, 10, 1.5, 14, false },
        { 1, 2.0, 25, 120, 8, 2.0, 13, true },  { 4, 3.0, 6, 110, 10, 4.0, 9, true }, { 3, 2.5, 12, 130, 10, 2.5, 11, false }, { 6, 1.8, 30, 250, 12, 1.5, 13, true }, { 1, 1.6, 30, 180, 10, 1.3, 11, true }, { 0, 1.8, 20, 150, 12, 1.2, 12, false } };
    const CP& c = cps[s]; const bool flat = master || a.crest < c.crestMin && a.lra < 5;
    if (! flat)
    {
        set (gp (cOn), 1); both (gp (cStyle), c.style); both (gp (cRatio), c.ratio); both (gp (cAtk), c.atk); both (gp (cRel), c.rel); both (gp (cKnee), c.knee); Z[(size_t) gp (cMix)] = 0; set (gp (cMix), 100);
        if (c.hp) { both (gp (cFilt), 1); both (gp (cHP), 90); } both (gp (cRange), c.gr * 2.2);
        double lo = -55, hi = 0; Comp comp; float g[kG]; std::vector<float> bl (512), br (512); const int len = std::min (n, (int) (4 * a.fs));
        for (int it = 0; it < 7; ++it)
        {
            const double th = 0.5 * (lo + hi); for (int i = 0; i < kG; ++i) g[i] = T[(size_t) gp (i)]; g[cThr] = (float) th; g[cExt] = 0; g[cLook] = 0; comp.prepare (a.fs, 0); std::vector<double> grs;
            for (int o = 0; o + 512 <= len; o += 512) { std::copy (L + o, L + o + 512, bl.begin()); std::copy (R + o, R + o + 512, br.begin()); double pk = 0; for (int i = 0; i < 512; ++i) pk = std::max (pk, (double) std::abs (bl[(size_t) i])); comp.run (g, 120, bl.data(), br.data(), nullptr, nullptr, 512); if (linToDb (pk) > a.peak - 30) grs.push_back (-comp.grDb.load()); }
            if (pct (grs, 0.9) > c.gr) lo = th; else hi = th;
        }
        const double th = jlimit (-58.0, -1.0, 0.5 * (lo + hi)); both (gp (cThr), th);
        note (String (pchoices (gp (cStyle))[c.style]) + " compression, " + String (c.ratio, 1) + ":1 at " + String (th, 1) + " dB", "Peaks stand " + String (roundToInt (a.crest)) + " dB over the average, loudness varies " + String (roundToInt (a.lra)) + " dB. Threshold set so loud parts drop about " + String (c.gr, 1) + " dB.");
    }
    else note ("No compression", "Already controlled (peak-to-average " + String (roundToInt (a.crest)) + " dB). More would only flatten it.");
    // ---- 7. space
    {
        struct RP { double mix, size, dec, pre, dist; }; static const RP rps[kNumSources] = { {}, {}, {}, { 7, 25, 0.6, 5, 30 }, {}, { 4, 20, 0.45, 0, 25 }, { 8, 38, 1.4, 28, 35 }, { 9, 45, 1.7, 18, 45 }, { 10, 60, 2.6, 10, 60 }, {}, {} };
        const RP& r = rps[s]; // positive evidence of dryness is required: near-mono and an audible, short decay (0 of 43 wet and 109 of 121 dry vocals passed)
        const bool unsureDry = ov <= srcAuto && ! (a.sideRel < -22 && a.tail > 0 && a.tail < 0.5), maybeSong = ov <= srcAuto && (a.mixProb >= 0.4 || (a.lufs > -11 && a.crest < 13)), wetAlready = (a.tail > 0.9 && s != srcPad) || unsureDry || maybeSong;
        if (r.mix > 0 && ! wetAlready)
        {
            set (gp (rOn), 1); Z[(size_t) gp (rMix)] = 0; set (gp (rMix), r.mix); both (gp (rSize), r.size); both (gp (rDecay), r.dec); both (gp (rPre), r.pre); both (gp (rDist), r.dist); both (gp (rLC), s == srcDrums ? 250 : 160); both (gp (rHC), 11000); both (gp (rLoX), 80); both (gp (rDuck), s == srcVocal ? 5 : 3);
            note ("Reverb at " + String (roundToInt (r.mix)) + "%, " + String (r.dec, 1) + " s", a.tail > 0 ? "The sound dies away in about " + String (a.tail, 1) + " s, so it is fairly dry. It ducks while the sound plays." : "Little audible space was found. Kept low and ducked while the sound plays.");
        }
        else note ("No reverb", r.mix <= 0 ? (s == srcUnknown ? String ("The source is uncertain, so nothing is added.") : String ("Added reverb on this kind of source usually blurs it.")) : maybeSong ? String ("This may be a finished song or a loud, finished part, so reverb is never added automatically. Choose the source yourself if it is a single part.") : unsureDry && a.sideRel >= -22 ? String ("It is already wide (stereo), so it probably has space on it. Add some with SPACE if you want more.") : unsureDry && a.tail <= 0 ? String ("No clear dry gap was heard, so it may already have reverb or delay. Add some with SPACE if you want it.") : "It already rings for about " + String (a.tail, 1) + " s.");
    }
    if (slot == 0) note ("No EQ moves", "Nothing in the tone stood out enough to justify one.");

    // ---- 8. check the result on the captured audio and back off if it does more than intended
    for (int tries = 0; tries < 4; ++tries)
    {
        auto e = std::make_unique<Engine>(); std::vector<float> v (T); v[(size_t) gp (gMatch)] = 0; v[(size_t) gp (gBypass)] = 0; v[(size_t) gp (gLat)] = 0; v[(size_t) gp (gIn)] = v[(size_t) gp (gOut)] = 0; v[(size_t) gp (gMix)] = 100; v[(size_t) gp (cExt)] = 0;
        e->prepare (a.fs, v.data()); std::vector<float> l (L, L + n), r (R, R + n); e->process (v.data(), 120, l.data(), r.data(), nullptr, nullptr, n);
        const Analysis o = analyse (l.data(), r.data(), n, a.fs); String why; double mx = -200; for (double t : a.third) mx = std::max (mx, t);
        if (! o.ok) why = "the result could not be measured";
        else
        {
            const double match = a.lufs - o.lufs; double worst = 0; for (int b = 3; b < kThirds; ++b) if (a.third[b] > mx - 30 && thirdHz (b) > a.lowEdge * 1.3) worst = std::max (worst, std::abs (o.third[b] + match - a.third[b]));
            if (worst > 4.5) why = "the tone moved more than 4.5 dB"; else if (a.crest - o.crest > 4.5) why = "it flattened the peaks too much"; else if (o.peak + match > a.peak + 3.0 && o.peak + match > -1) why = "peaks would clip after level matching"; else if (a.corr - o.corr > 0.25) why = "it widened the stereo image too much";
        }
        if (why.isEmpty()) break;
        if (tries == 3) { T = Z; p.notes.clear(); p.safety = 0; p.warnings.add ("Every version tried changed the sound too much (" + why + "), so nothing was applied."); break; }
        p.safety *= 0.6; for (int i = 0; i < kNumParams; ++i) if (pdef (i).type == 'F') T[(size_t) i] = Z[(size_t) i] + 0.6f * (T[(size_t) i] - Z[(size_t) i]);
        p.warnings.clear(); p.warnings.add ("Scaled back to " + String (roundToInt (p.safety * 100)) + "% because " + why + ". The figures below are from before that scaling.");
    }
    // ---- warnings: things settings cannot fix
    if (master) p.warnings.add ("This already sounds like a finished, loud master, so only small corrections were considered.");
    if (a.clipped > 3) p.warnings.add ("Possible clipping in the recording (" + String (a.clipped) + " flat tops). This cannot be repaired here.");
    if (a.corr < -0.2) p.warnings.add ("Left and right are partly out of phase (correlation " + String (a.corr, 2) + "). Check in mono.");
    if (a.lufs < -40) p.warnings.add ("Very quiet (" + String (roundToInt (a.lufs)) + " LUFS). Raise the input before relying on this.");
    if (a.seconds < 2.5) p.warnings.add ("Only " + String (a.seconds, 1) + " s of sound was heard. A longer, busier part gives a better reading.");
    if (a.nameHint == 2 && ov <= srcAuto) p.warnings.add ("The track's name suggests something else, but the sound clearly disagrees, so the name was ignored.");
    if (p.source == srcUnknown) p.warnings.add ("Could not tell what this is, so only the safest moves were used. Choose the source yourself for more.");
    p.summary = String (kSourceNames[p.source]) + (ov > srcAuto ? " (your choice)" : a.nameHint == 1 ? " (from the track name)" : " (" + String (roundToInt (p.confidence * 100)) + "% sure)") + "   " + String (a.lufs, 1) + " LUFS   peak " + String (a.peak, 1) + " dB   crest " + String (a.crest, 1) + " dB   side " + (a.sideRel < -60 ? String ("none (mono)") : String (roundToInt (a.sideRel)) + " dB");
    p.valid = true; return p;
}
