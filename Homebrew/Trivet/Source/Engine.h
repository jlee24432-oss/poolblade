// Compressor, multiband expander, reverb, and the Engine that chains them. Original code.
#pragma once
#include "Dsp.h"

// ================================================================ compressor
struct CompStyle { double rmsMs, kneeAdd, atkMul, relMul, dual, opto, linRel, ratioSoft; };
inline const CompStyle& compStyle (int s)
{
    static const CompStyle t[8] = {
        //  rms  knee  atk  rel  dual opto lin  soft
        {   0,   0,   1.0, 1.0, 0.0, 0.0, 0.0, 0.0 },   // Clean: peak detector, does what the numbers say
        {   4,   6,   1.0, 1.0, 0.6, 0.0, 0.0, 0.0 },   // Glue: RMS, wide knee, two-stage release
        {  12,   2,   1.6, 0.8, 0.0, 0.0, 0.0, 0.0 },   // Punch: slow averaging lets the hit through
        {   8,  10,   1.2, 1.3, 0.3, 1.0, 0.0, 0.0 },   // Opto: release stretches the longer it has been compressing
        {   6,   8,   0.8, 1.0, 0.5, 0.3, 0.0, 0.4 },   // Vocal: level riding plus gentle catch
        {   0,   0,   0.3, 1.0, 0.0, 0.0, 1.0, 0.0 },   // Pump: instant grab, straight-line release
        {  25,  14,   1.5, 1.8, 0.4, 0.0, 0.0, 0.3 },   // Smooth: slow, wide, transparent
        {   2,   6,   1.0, 0.7, 0.2, 0.0, 0.0, 0.0 } }; // Stack: per band, down and up together
    return t[juce::jlimit (0, 7, s)];
}

struct GainCell     // detector + gain computer for one channel or band
{
    double ms = 0, gr = 0, slowGr = 0, mem = 0, hold = 0, longMs = -100, up = 0;
    void reset() { ms = gr = slowGr = mem = hold = up = 0; longMs = -100; }
    struct K { double thr, ratio, knee, range, atkMs, relMs, holdMs, upThr, upAmt, protect; bool autoThr; CompStyle st;
               double kAtk, kPk, kRms, kUpA, kUpR, kLong, fs; };
    static void finish (K& k, double fs)
    {
        k.fs = fs; k.kAtk = onePole (k.atkMs * k.st.atkMul, fs); k.kRms = k.st.rmsMs > 0 ? onePole (k.st.rmsMs, fs) : 0;
        k.kPk = onePole (juce::jmin (25.0, 2 + k.relMs * 0.25), fs); k.kUpA = onePole (25, fs); k.kUpR = onePole (5, fs); k.kLong = onePole (2500, fs); k.knee += k.st.kneeAdd;
    }
    double effThr = 0;
    static double curve (const K& k, double x, double thr)     // dB reduction (positive)
    {
        const double o = x - thr, slope = 1 - 1 / k.ratio;
        double r = k.knee > 0 && std::abs (o) < k.knee * 0.5 ? slope * (o + k.knee * 0.5) * (o + k.knee * 0.5) / (2 * k.knee) : o > 0 ? slope * o : 0;
        if (k.st.ratioSoft > 0) r = r * (1 - 0.35 * k.st.ratioSoft * r / (r + 12));
        return std::min (r, k.range);
    }
    // returns gain in dB
    inline double run (const K& k, double x, double tm)
    {
        const double p = x * x;
        if (k.kRms > 0) ms = p + k.kRms * (ms - p); else ms = p > ms ? p : p + k.kPk * (ms - p);     // peak detector has a short fall so it does not ripple inside a cycle
        const double lv = 10 * std::log10 (std::max (k.kRms > 0 ? 2 * ms : ms, 1e-12));
        if (lv > -65) { if (longMs < -90) longMs = lv; longMs = lv + k.kLong * (longMs - lv); }
        effThr = k.autoThr ? juce::jlimit (-70.0, 0.0, longMs + (k.thr + 24)) : k.thr;
        double t = curve (k, lv, effThr);
        if (k.protect > 0) t *= 1 - k.protect * tm;
        if (t >= gr) { gr = t + k.kAtk * (gr - t); hold = k.holdMs * 0.001 * k.fs; }
        else if (hold > 0) hold -= 1;
        else
        {
            double rel = k.relMs * k.st.relMul * (1 + 3.5 * k.st.opto * mem);
            if (k.st.linRel > 0) gr = std::max (t, gr - 12.0 / (rel * 0.001 * k.fs));
            else gr = t + std::exp (-1.0 / (rel * 0.001 * k.fs)) * (gr - t);
        }
        mem += (juce::jmin (1.0, gr / 6.0) - mem) * (1.0 / (0.6 * k.fs));
        double g = gr;
        if (k.st.dual > 0)
        {
            slowGr = gr > slowGr ? slowGr + (gr - slowGr) / (0.25 * k.fs) : slowGr + (gr - slowGr) / (std::max (0.4, k.relMs * 0.006) * k.fs);
            g = std::max (gr, slowGr * k.st.dual);
        }
        double u = 0;
        if (k.upAmt > 0 && lv < k.upThr) u = std::min (k.upAmt, (k.upThr - lv) * 0.6) * juce::jlimit (0.0, 1.0, (lv + 78) / 14);   // never lifts the noise floor
        up = u + (u > up ? k.kUpA : k.kUpR) * (up - u);
        return up - g;
    }
};

struct LR4 { Coef lp, hp; BQ s[2][4]; void set (double f, double fs) { const double w = std::min (0.9 * kPi, 2 * kPi * f / fs), Q = 0.70710678; lp = design::bilinear (0, 0, 1, 1 / Q, w); hp = design::bilinear (1, 0, 0, 1 / Q, w); }
    void reset() { for (auto& a : s) for (auto& b : a) b.reset(); }
    inline void run (int c, double x, double& l, double& h) { l = s[c][1].run (lp, s[c][0].run (lp, x)); h = s[c][3].run (hp, s[c][2].run (hp, x)); } };

struct Comp
{
    double fs = 48000; GainCell cell[3][2], exc[3]; LR4 x1, x2; double lastX1 = 0, lastX2 = 0;
    BQ key[2][3]; Coef kh, kl, kb; double kk[4] { -1, -1, -1, -1 }; Delay dl[2], dk[2]; TransMask tm; double split = 0, wet = 0, exw = 0, avg = 0, mk = 0, mkT = 0;
    double exEnv[3] {}, exG[3] {}; BQ dcb[2]; Coef dc;
    std::atomic<float> grDb { 0 }, upDb { 0 }, thrShown { 0 }, inDb { -100 }, exShown[3];

    void prepare (double sr, int lookSamples)
    {
        fs = sr; for (auto& d : dl) { d.prepare (lookSamples + 1); d.d = lookSamples; } for (auto& d : dk) { d.prepare (lookSamples + 1); d.d = 0; }
        look = lookSamples; tm.prepare (fs); dc = design::bilinear (1, 0, 0, 1.4142, 2 * kPi * 5 / fs); reset();
    }
    int look = 0;
    void reset()
    {
        for (auto& a : cell) for (auto& c : a) c.reset(); for (auto& d : dl) d.reset(); for (auto& d : dk) d.reset(); x1.reset(); x2.reset(); apx.reset();
        for (auto& a : key) for (auto& b : a) b.reset(); lastX1 = 0; wet = exw = avg = split = 0; for (auto& c : exEnv) c = 0; for (auto& c : exG) c = 0; for (auto& d : dcb) d.reset(); mk = 0;
    }

    // L/R processed in place; kL/kR external key or nullptr
    void run (const float* v, double bpm, float* L, float* R, const float* kL, const float* kR, int n)
    {
        const bool on = v[cOn] > 0.5f, ex = v[mOn] > 0.5f; const int style = (int) v[cStyle];
        GainCell::K k {}; k.thr = v[cThr]; k.ratio = std::max (1.0f, v[cRatio]); k.knee = v[cKnee]; k.range = v[cRange]; k.atkMs = v[cAtk]; k.relMs = v[cRel];
        if ((int) v[cSync] > 0) { static const double beats[10] = { 0, .125, .25, 1 / 3.0, .5, .75, 1, 1.5, 2, 4 }; k.relMs = beats[(int) v[cSync]] * 60000 / bpm; }
        k.holdMs = v[cHold]; k.upThr = v[cUpThr]; k.upAmt = v[cUpAmt]; k.protect = v[cProtect] * 0.01; k.autoThr = v[cAuto] > 0.5f; k.st = compStyle (style);
        GainCell::finish (k, fs);
        GainCell::K kbnd[3] { k, k, k };
        const bool stack = style == 7 && on;
        if (stack) for (int b = 0; b < 3; ++b)
        {
            const double off[3] = { 0, -4, -8 }, rt[3] = { 1.6, 1.0, 0.6 };
            kbnd[b].thr += off[b]; kbnd[b].relMs *= rt[b]; kbnd[b].atkMs *= rt[b]; kbnd[b].knee = v[cKnee]; kbnd[b].upThr += off[b];
            if (kbnd[b].upAmt <= 0) kbnd[b].upAmt = 6; GainCell::finish (kbnd[b], fs);
        }
        const double nx[2] = { v[mX1], std::max (v[mX1] * 2.0f, v[mX2]) };
        if (nx[0] != lastX1 || nx[1] != lastX2) { x1.set (nx[0], fs); x2.set (nx[1], fs); lastX1 = nx[0]; lastX2 = nx[1]; }
        if (v[cHP] != kk[0]) { kk[0] = v[cHP]; kh = design::highPass (2 * kPi * kk[0] / fs, 0.7071); }
        if (v[cLP] != kk[1]) { kk[1] = v[cLP]; kl = design::lowPass (2 * kPi * kk[1] / fs, 0.7071); }
        if (v[cBF] != kk[2] || v[cBG] != kk[3]) { kk[2] = v[cBF]; kk[3] = v[cBG]; kb = design::bell (2 * kPi * kk[2] / fs, kk[3], 1.0); }
        const int la = juce::jlimit (0, look, juce::roundToInt (v[cLook] * 0.001 * fs));
        for (auto& d : dk) d.d = look - la;
        const int chan = (int) v[cChan]; const bool ms = chan > 0, ext = v[cExt] > 0.5f && kL != nullptr, filt = v[cFilt] > 0.5f, listen = v[cListen] > 0.5f && on;
        const double link = v[cLink] * 0.01, mixv = v[cMix] * 0.01, make = v[cMake], kw = onePole (6, fs), kmk = onePole (400, fs);
        const double drive = v[cDrive]; const int chr = (int) v[cChar];
        const double needSplit = stack || ex ? 1 : 0; double grMin = 0, upMax = 0, inMax = 0;
        const double exA = onePole (v[mAtk], fs), exR = onePole (v[mRel], fs), kAvg = onePole (3000, fs);
        for (int i = 0; i < n; ++i)
        {
            double a = L[i], b = R[i];
            double ka = ext ? kL[i] : a, kbb = ext ? kR[i] : b;
            if (ms) { double m = 0.5 * (a + b), s = 0.5 * (a - b); a = m; b = s; m = 0.5 * (ka + kbb); s = 0.5 * (ka - kbb); ka = m; kbb = s; }
            a = dl[0].push ((float) a); b = dl[1].push ((float) b); ka = dk[0].push ((float) ka); kbb = dk[1].push ((float) kbb);
            if (filt) { ka = key[0][2].run (kb, key[0][1].run (kl, key[0][0].run (kh, ka))); kbb = key[1][2].run (kb, key[1][1].run (kl, key[1][0].run (kh, kbb))); }
            wet = (on ? 1.0 : 0.0) + kw * (wet - (on ? 1.0 : 0.0)); if (wet < 1e-6) wet = 0;
            exw = (ex ? 1.0 : 0.0) + kw * (exw - (ex ? 1.0 : 0.0)); split = needSplit + kw * (split - needSplit); if (split < 1e-6) split = exw = 0;
            const double t = tm.run (0.5 * (std::abs (ka) + std::abs (kbb)));
            double oa = a, ob = b;
            if (split > 0 || needSplit > 0)
            {
                double lo[2], mi[2], hi[2]; double src[2] = { a, b };
                for (int c = 0; c < 2; ++c)
                {
                    double rest; x1.run (c, src[c], lo[c], rest); x2.run (c, rest, mi[c], hi[c]); lo[c] = apLow (c, lo[c]);
                }
                double sumA = 0, sumB = 0;
                for (int bnd = 0; bnd < 3; ++bnd)
                {
                    double& xa = bnd == 0 ? lo[0] : bnd == 1 ? mi[0] : hi[0]; double& xb = bnd == 0 ? lo[1] : bnd == 1 ? mi[1] : hi[1];
                    double g = 0;
                    {   // expander: negative range pushes quiet parts down, positive range lifts what rises above threshold
                        const double p = std::max (xa * xa, xb * xb); exEnv[bnd] = p > exEnv[bnd] ? p + exA * (exEnv[bnd] - p) : p + exR * (exEnv[bnd] - p);
                        const double lv = 10 * std::log10 (exEnv[bnd] + 1e-12), rng = v[mR0 + bnd], thr = v[mT0 + bnd];
                        const double tg = rng < 0 ? -std::min ((double) -rng, std::max (0.0, thr - lv)) : std::min ((double) rng, 0.5 * std::max (0.0, lv - thr));
                        exG[bnd] = tg + (tg > exG[bnd] ? exA : exR) * (exG[bnd] - tg); g += exG[bnd] * exw;
                    }
                    if (stack)
                    {
                        const double ca = cell[bnd][0].run (kbnd[bnd], std::max (std::abs (xa), std::abs (xb)), t);
                        g += ca * wet * mixv; grMin = std::min (grMin, ca); upMax = std::max (upMax, ca);
                    }
                    const double gl = dbToLin (g); sumA += xa * gl; sumB += xb * gl;
                }
                oa += split * (sumA - a); ob += split * (sumB - b);
            }
            if (wet > 0 && ! stack)
            {
                inMax = std::max (inMax, std::max (std::abs (ka), std::abs (kbb)));
                const bool doA = chan != 2, doB = chan != 1;
                double ga, gb;
                if (! ms && link > 0.999) { ga = gb = cell[0][0].run (k, std::max (std::abs (ka), std::abs (kbb)), t); }
                else { ga = cell[0][0].run (k, ka, t); gb = cell[0][1].run (k, kbb, t); if (! ms) { const double m = std::min (ga, gb); ga += link * (m - ga); gb += link * (m - gb); } }
                if (! doA) ga = 0; if (! doB) gb = 0;
                const double gm = std::min (ga, gb); grMin = std::min (grMin, gm); upMax = std::max (upMax, std::max (ga, gb));
                avg = gm + kAvg * (avg - gm);
                double ya = oa * dbToLin (ga), yb = ob * dbToLin (gb);
                if (chr > 0) { ya = dcb[0].run (dc, saturate (chr, ya, drive)); yb = dcb[1].run (dc, saturate (chr, yb, drive)); }
                oa += wet * mixv * (ya - oa); ob += wet * mixv * (yb - ob);
            }
            else if (wet > 0 && chr > 0) { oa += wet * mixv * (dcb[0].run (dc, saturate (chr, oa, drive)) - oa); ob += wet * mixv * (dcb[1].run (dc, saturate (chr, ob, drive)) - ob); }
            const double tmk = make + (v[cAutoMk] > 0.5f && ! stack ? -avg * mixv * 0.9 : 0.0);
            mk = tmk + kmk * (mk - tmk);
            const double mg = wet > 0 ? 1 + wet * (dbToLin (mk) - 1) : 1;
            oa *= mg; ob *= mg;
            if (listen) { oa = ka; ob = kbb; }
            if (ms) { L[i] = (float) (oa + ob); R[i] = (float) (oa - ob); } else { L[i] = (float) oa; R[i] = (float) ob; }
        }
        grDb = (float) grMin; upDb = (float) upMax; inDb = (float) linToDb (inMax); thrShown = (float) (stack ? k.thr : cell[0][0].effThr);
        for (int b = 0; b < 3; ++b) exShown[b] = (float) exG[b];
    }
    // the low band must see the same phase rotation as the upper split, so run it through LP+HP of the x2 crossover
    LR4 apx; double apF = 0;
    inline double apLow (int c, double x) { if (apF != lastX2) { apx.set (lastX2, fs); apF = lastX2; } double l, h; apx.run (c, x, l, h); return l + h; }
};

// ================================================================ reverb
struct Reverb
{
    static constexpr int NL = 16, NER = 14;
    double fs = 48000;
    std::vector<float> line[NL]; int lmask = 0, lw = 0; double len[NL] {}, tgt[NL] {};
    std::vector<float> pd[2]; int pmask = 0, pw = 0; double pdel = 0;
    std::vector<float> dif[2][4]; int dmask = 0, dw = 0; int dlen[2][4] {};
    Coef lo[NL], md[NL], hi[NL]; BQ sl[NL], sm[NL], sh[NL]; double gn[NL] {};
    double key[8] { -1,-1,-1,-1,-1,-1,-1,-1 }, norm = 1, ph = 0, mod = 0, frz = 0, wet = 0, lastMix = 0;
    double denv = 0, dpk = 1e-6, dgr = 0, genv = 0, gg = 1, ghold = 0, erg[NER][2] {}; double ert[NER][2] {};
    Coef air; BQ airS[2], airE[2]; double airF = -1; Coef pe[4]; BQ ps[2][4], php[2], plp[2]; double pk2[8] { -1,-1,-1,-1,-1,-1,-1,-1 }; Coef dc; BQ dcs[2];
    std::atomic<float> duckShown { 0 }, level { 0 };

    void prepare (double sr)
    {
        fs = sr; const int L = juce::nextPowerOfTwo ((int) (0.34 * fs) + 64); lmask = L - 1; for (auto& l : line) l.assign ((size_t) L, 0.f);
        const int P = juce::nextPowerOfTwo ((int) (4.5 * fs)); pmask = P - 1; for (auto& p : pd) p.assign ((size_t) P, 0.f);
        const int D = juce::nextPowerOfTwo ((int) (0.04 * fs)); dmask = D - 1; for (auto& a : dif) for (auto& d : a) d.assign ((size_t) D, 0.f);
        static const double dm[2][4] = { { 4.77, 3.59, 12.73, 9.30 }, { 4.91, 3.43, 13.11, 8.87 } };
        for (int c = 0; c < 2; ++c) for (int k = 0; k < 4; ++k) dlen[c][k] = (int) (dm[c][k] * 0.001 * fs);
        dc = design::bilinear (1, 0, 0, 1.4142, 2 * kPi * 8 / fs); reset();
    }
    void reset()
    {
        for (auto& l : line) std::fill (l.begin(), l.end(), 0.f); for (auto& p : pd) std::fill (p.begin(), p.end(), 0.f); for (auto& a : dif) for (auto& d : a) std::fill (d.begin(), d.end(), 0.f);
        for (int i = 0; i < NL; ++i) { sl[i].reset(); sm[i].reset(); sh[i].reset(); } for (auto& s : airS) s.reset(); for (auto& s : airE) s.reset(); for (auto& a : ps) for (auto& b : a) b.reset();
        for (auto& b : php) b.reset(); for (auto& b : plp) b.reset(); for (auto& b : dcs) b.reset(); key[0] = -1; wet = frz = denv = dgr = genv = 0; gg = 1; ghold = 0; dpk = 1e-6; len[0] = 0; pdel = -1;
    }
    double effDecay (const float* v, double bpm) const
    {
        static const double beats[6] = { 0, 1, 2, 4, 8, 16 }; const int s = (int) v[rDecSync];
        return juce::jlimit (0.1, 30.0, s > 0 ? beats[s] * 60.0 / bpm : (double) v[rDecay]);
    }
    void design_ (const float* v, double T)
    {
        const double k[8] = { v[rSize], T, v[rLoF], v[rLoX], v[rMdF], v[rMdX], v[rHiF], v[rHiX] };
        if (std::equal (k, k + 8, key)) return;
        const bool first = key[0] < 0; const bool sz = k[0] != key[0] || first; std::copy (k, k + 8, key);
        const double s = v[rSize] * 0.01;
        if (sz)
        {
            // 16 delays spread geometrically, jittered away from simple ratios; room (about 8 ms) to cathedral (about 130 ms)
            static const double jit[NL] = { 0, .021, -.017, .013, .029, -.023, .009, -.031, .019, -.011, .027, -.007, .033, -.019, .015, -.003 };
            const double mn = 0.0095 * std::pow (3.9, s), mx = 0.030 * std::pow (5.0, s);
            for (int i = 0; i < NL; ++i) { int d = (int) (fs * mn * std::pow (mx / mn, i / 15.0) * (1 + jit[i])) | 1; while (d % 3 == 0 || d % 5 == 0 || d % 7 == 0) d += 2; tgt[i] = d; if (first && len[0] <= 0) len[i] = d; }
            juce::Random r (4711); const double spread = 0.012 * std::pow (7.5, s);
            for (int i = 0; i < NER; ++i) for (int c = 0; c < 2; ++c)
            {
                const double x = (i + 0.35 + 0.6 * r.nextDouble()) / NER; ert[i][c] = fs * (0.0012 + spread * x);
                erg[i][c] = (r.nextBool() ? 1 : -1) * 0.5 * std::exp (-2.1 * x) * (i == 0 && c == 1 ? 0.9 : 1);
            }
        }
        const double wl = 2 * kPi * v[rLoF] / fs, wm = 2 * kPi * v[rMdF] / fs, wh = std::min (0.9 * kPi, 2 * kPi * v[rHiF] / fs);
        double mean = 0;
        for (int i = 0; i < NL; ++i)
        {
            const double base = -60.0 * tgt[i] / (fs * T); mean += tgt[i] / NL;
            const double dl_ = base * (100.0 / v[rLoX] - 1), dm_ = base * (100.0 / v[rMdX] - 1), dh_ = base * (100.0 / v[rHiX] - 1);
            lo[i] = design::bilinear (1, std::pow (10, dl_ / 40) * 1.4142, std::pow (10, dl_ / 20), 1.4142, wl / std::sqrt (std::pow (10, dl_ / 40)));
            md[i] = design::bell (wm, dm_, 0.8); hi[i] = design::highShelf (wh, juce::jmax (-60.0, dh_), 0.7071);
            double pk = -1e9;
            for (int q = 0; q < 40; ++q) { const double w = 2 * kPi * 15 * std::pow (0.48 * fs / 15, q / 39.0) / fs; pk = std::max (pk, base + linToDb (lo[i].mag (w)) + linToDb (md[i].mag (w)) + linToDb (hi[i].mag (w))); }
            const double lim = -60.0 * tgt[i] / (fs * 60.0);                 // never longer than 60 s anywhere: guarantees decay
            gn[i] = dbToLin (base - std::max (0.0, pk - lim));
        }
        const double gm = dbToLin (-60.0 * mean / (fs * T)); norm = std::sqrt (std::max (1e-4, 1 - gm * gm)) * 0.9;
    }
    static inline void hadamard (double* x) { for (int h = 1; h < NL; h *= 2) for (int i = 0; i < NL; i += h * 2) for (int j = i; j < i + h; ++j) { const double a = x[j], b = x[j + h]; x[j] = a + b; x[j + h] = a - b; } for (int i = 0; i < NL; ++i) x[i] *= 0.25; }

    void run (const float* v, double bpm, float* L, float* R, int n)
    {
        const bool on = v[rOn] > 0.5f;
        if (! on && wet < 1e-5) { if (wet != 0) reset(); level = 0; return; }
        const double T = effDecay (v, bpm); design_ (v, T);
        static const double beats[10] = { 0, .125, .25, 1 / 3.0, .5, .75, 1, 1.5, 2, 4 };
        const double ptarget = juce::jlimit (0.0, pmask - 8.0, fs * ((int) v[rPreSync] > 0 ? beats[(int) v[rPreSync]] * 60.0 / bpm : v[rPre] * 0.001));
        if (pdel < 0) pdel = std::round (ptarget);
        const double dist = v[rDist] * 0.01, af = 20000 * std::pow (0.35, dist);
        if (af != airF) { airF = af; air = design::lowPass1 (std::min (0.9 * kPi, 2 * kPi * af / fs)); }
        const double q[8] = { v[rLC], v[rHC], v[rP1F], v[rP1G], v[rP2F], v[rP2G], 0, 0 };
        if (! std::equal (q, q + 8, pk2)) { std::copy (q, q + 8, pk2); pe[0] = design::highPass (2 * kPi * q[0] / fs, 0.7071); pe[1] = design::lowPass (std::min (0.95 * kPi, 2 * kPi * q[1] / fs), 0.7071); pe[2] = design::bell (2 * kPi * q[2] / fs, q[3], 0.9); pe[3] = design::bell (2 * kPi * q[4] / fs, q[5], 0.9); }
        const bool freeze = v[rFreeze] > 0.5f, gate = v[rGate] > 0.5f, peq = v[rPEQ] > 0.5f;
        const double md_ = v[rModD] * 0.01 * 0.00035 * fs, inc = 2 * kPi * v[rModR] / fs, width = v[rWidth] * 0.01;
        const double erL = dbToLin (v[rER]) * (1 - 0.65 * dist), ltL = 0.7 + 0.3 * dist, m = v[rMix] * 0.01, kf = onePole (30, fs), kw = onePole (15, fs);
        const double da = onePole (v[rDuckA], fs), dr = onePole (v[rDuckR], fs), de = onePole (30, fs), dpkk = onePole (4000, fs), gr = onePole (v[rGateR], fs), ga = onePole (2, fs), gth = dbToLin (v[rGateT]);
        const int p1 = (int) v[rP1P], p2 = (int) v[rP2P]; double pk = 0;
        for (int i = 0; i < n; ++i)
        {
            const double dl_ = L[i], dr_ = R[i], in = std::max (std::abs (dl_), std::abs (dr_));
            wet += (1 - kw) * ((on ? 1 : 0) - wet); frz += (1 - kf) * ((freeze ? 1 : 0) - frz);
            mod += (1 - kf) * ((freeze ? 0 : md_) - mod); lastMix += (1 - kw) * (m - lastMix);
            // ---- predelay (slews rather than jumps)
            pd[0][(size_t) pw] = (float) dl_; pd[1][(size_t) pw] = (float) dr_;
            if (std::abs (ptarget - pdel) > 0.5) pdel += juce::jlimit (-0.3, 0.3, ptarget - pdel); else pdel = std::round (ptarget);
            double x[2]; for (int c = 0; c < 2; ++c) { const int d = (int) pdel; const double f = pdel - d; x[c] = pd[c][(size_t) ((pw - d) & pmask)] * (1 - f) + pd[c][(size_t) ((pw - d - 1) & pmask)] * f; }
            // ---- early reflections read straight from the predelay line
            double e[2] = { 0, 0 };
            for (int t = 0; t < NER; ++t) for (int c = 0; c < 2; ++c) e[c] += erg[t][c] * pd[(size_t) ((t & 3) == 3 ? 1 - c : c)][(size_t) ((pw - (int) pdel - (int) ert[t][c]) & pmask)];
            pw = (pw + 1) & pmask;
            // ---- input diffusion
            for (int c = 0; c < 2; ++c) for (int k = 0; k < 4; ++k)
            {
                auto& b = dif[c][k]; const double z = b[(size_t) ((dw - dlen[c][k]) & dmask)], g = k < 2 ? 0.7 : 0.6; const double w = x[c] + g * z; b[(size_t) dw] = (float) w; x[c] = z - g * w;
            }
            dw = (dw + 1) & dmask;
            // ---- feedback delay network
            ph += inc; if (ph > 2 * kPi) ph -= 2 * kPi;
            double y[NL], oL = 0, oR = 0; const double inG = 1 - frz;
            for (int l = 0; l < NL; ++l)
            {
                if (std::abs (tgt[l] - len[l]) > 0.6) len[l] += juce::jlimit (-0.4, 0.4, tgt[l] - len[l]); else len[l] = tgt[l];
                const double d = len[l] + ((l & 1) ? mod * (1 + std::sin (ph * (1 + 0.07 * l) + l)) : 0.0); const int di = (int) d; const double f = d - di; auto& b = line[l];
                double s;
                if (f < 1e-9) s = b[(size_t) ((lw - di) & lmask)];
                else
                {
                    const double ym = b[(size_t) ((lw - di + 1) & lmask)], y0 = b[(size_t) ((lw - di) & lmask)], y1 = b[(size_t) ((lw - di - 1) & lmask)], y2 = b[(size_t) ((lw - di - 2) & lmask)];
                    const double c1 = 0.5 * (y1 - ym), c2 = ym - 2.5 * y0 + 2 * y1 - 0.5 * y2, c3 = 0.5 * (y2 - ym) + 1.5 * (y0 - y1); s = ((c3 * f + c2) * f + c1) * f + y0;
                }
                (l & 1 ? oR : oL) += ((l >> 1) ^ (l >> 3)) & 1 ? -s : s;
                const double at = sh[l].run (hi[l], sm[l].run (md[l], sl[l].run (lo[l], s * gn[l])));
                y[l] = at + frz * (s - at);
            }
            hadamard (y);
            for (int l = 0; l < NL; ++l) { double w = y[l] + inG * 0.35 * (l & 1 ? x[1] : x[0]) * (l & 4 ? -1 : 1); if (std::abs (w) < 1e-15) w = 0; line[l][(size_t) lw] = (float) juce::jlimit (-64.0, 64.0, w); }
            lw = (lw + 1) & lmask;
            const double late = norm * ltL * 2.15;
            double wl = e[0] * erL * inG + oL * late, wr = e[1] * erL * inG + oR * late;
            wl = dcs[0].run (dc, airS[0].run (air, wl)); wr = dcs[1].run (dc, airS[1].run (air, wr));
            if (peq)
            {
                if (q[0] > 11) { wl = ps[0][0].run (pe[0], wl); wr = ps[1][0].run (pe[0], wr); }
                if (q[1] < 19900) { wl = ps[0][1].run (pe[1], wl); wr = ps[1][1].run (pe[1], wr); }
                auto bell = [&] (int s, int place) { if (place == 0) { wl = ps[0][s].run (pe[s], wl); wr = ps[1][s].run (pe[s], wr); }
                    else { double M = 0.5 * (wl + wr), S = 0.5 * (wl - wr); if (place == 1) M = ps[0][s].run (pe[s], M); else S = ps[1][s].run (pe[s], S); wl = M + S; wr = M - S; } };
                if (q[3] != 0) bell (2, p1); if (q[5] != 0) bell (3, p2);
            }
            { const double M = 0.5 * (wl + wr), S = 0.5 * (wl - wr) * width; wl = M + S; wr = M - S; }
            // ---- ducking, relative to the programme's own recent peak so it works at any input level
            denv = in > denv ? in : in + de * (denv - in); dpk = std::max (denv, dpk * dpkk); if (dpk < 1e-5) dpk = 1e-5;
            const double dt = denv > 1e-4 ? juce::jlimit (0.0, 1.0, 1 + linToDb (denv / dpk) / 26) * v[rDuck] : 0.0;
            dgr = dt + (dt > dgr ? da : dr) * (dgr - dt);
            genv = in > genv ? in : in + de * (genv - in); if (genv > gth) ghold = v[rGateH] * 0.001 * fs; else if (ghold > 0) ghold -= 1;
            const double gt = ! gate || ghold > 0 ? 1.0 : 0.0; gg = gt + (gt > gg ? ga : gr) * (gg - gt);
            const double wg = dbToLin (-dgr) * gg * wet * std::min (1.0, 2 * lastMix), dg = 1 + wet * (std::min (1.0, 2 * (1 - lastMix)) - 1);
            pk = std::max (pk, std::max (std::abs (wl), std::abs (wr)));
            L[i] = (float) (dl_ * dg + wl * wg); R[i] = (float) (dr_ * dg + wr * wg);
        }
        duckShown = (float) dgr; level = (float) pk;
    }
};

// ================================================================ engine
struct Engine
{
    static constexpr int kMax = 512;
    double fs = 48000; Band band[kBands]; Spectral spec; Pitch pitch; TransMask tm; Comp comp; Reverb rev; Loud lin, lout;
    std::unique_ptr<juce::dsp::Oversampling<float>> os[2]; int osLat[2] {}, latMode = 0, osMode = 0, total = 0, osReserve = 0, lookN = 0; Delay pad[2], dry[2], keyD[2], inD[2];
    std::vector<float> sL, sR, kL, kR, dL, dR; std::vector<float> uL, uR; double gi = 1, go = 1, gm = 1, byp = 0, matchDb = 0, matchPkIn = 0, matchPkOut = 0, matchAgeIn = 0, matchAgeOut = 0, eqw = 1; float v[kNumParams] {}; double charW = 0; BQ cdc[2]; Coef cd;
    std::atomic<bool> matchLimited { false }; std::atomic<float> shownMatch { 0 }, lufsIn { -100 }, lufsOut { -100 }; std::atomic<int> nanTrips { 0 };
    bool holdSeed = false; float holdVal = 0; double actEnv = 0;

    static int lookMs (int lat) { return lat == 0 ? 0 : lat == 1 ? 2 : 10; }
    void prepare (double sr, const float* params)
    {
        fs = sr; std::copy (params, params + kNumParams, v);
        latMode = (int) v[gp (gLat)]; osMode = latMode == 0 ? 0 : (int) v[gp (gOS)];
        for (int i = 0; i < 2; ++i) { os[i] = std::make_unique<juce::dsp::Oversampling<float>> (2, i + 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true); os[i]->initProcessing (kMax); osLat[i] = juce::roundToInt (os[i]->getLatencyInSamples()); }
        osReserve = latMode == 0 ? 0 : std::max (osLat[0], osLat[1]);
        spec.prepare (fs, latMode);
        lookN = juce::roundToInt (lookMs (latMode) * 0.001 * fs);
        total = spec.latency() + lookN + osReserve;
        const int ofac = 1 << osMode;
        comp.prepare (fs * ofac, lookN * ofac);
        for (auto& p : pad) { p.prepare (osReserve + 1); p.d = osReserve - (osMode ? osLat[osMode - 1] : 0); }
        for (auto& p : dry) { p.prepare (total + 1); p.d = total; } for (auto& p : inD) { p.prepare (total + 1); p.d = total; }
        for (auto& p : keyD) { p.prepare (spec.latency() + 1); p.d = (int) v[gp (gOrder)] == 0 ? spec.latency() : 0; }
        for (auto& b : band) b.prepare (fs);
        pitch.prepare (fs); tm.prepare (fs); rev.prepare (fs); lin.prepare (fs); lout.prepare (fs);
        for (auto* b : { &sL, &sR, &kL, &kR, &dL, &dR }) b->assign (kMax, 0.f); uL.assign (kMax * 4, 0.f); uR = uL;
        cd = design::bilinear (1, 0, 0, 1.4142, 2 * kPi * 5 / fs); for (auto& c : cdc) c.reset();
        gi = dbToLin (v[gp (gIn)]); go = dbToLin (v[gp (gOut)]); gm = v[gp (gMix)] * 0.01; byp = v[gp (gBypass)] > 0.5f; eqw = v[gp (gEqOn)] > 0.5f;
        matchDb = (int) v[gp (gMatch)] == 2 ? holdVal : 0;
    }
    void softReset() { for (auto& b : band) b.reset(); spec.prepare (fs, latMode); comp.reset(); rev.reset(); lin.reset(); lout.reset(); for (auto& o : os) o->reset(); for (auto& p : pad) p.reset(); for (auto& p : dry) p.reset(); for (auto& p : inD) p.reset(); for (auto& c : cdc) c.reset(); matchDb = 0; matchPkIn = matchPkOut = matchAgeIn = matchAgeOut = 0; }

    void eqStage (float* L, float* R, const float* k0, const float* k1, int n)
    {
        const double sc = v[gp (gScale)] * 0.01, sh = std::pow (2.0, v[gp (gShift)] / 12); const bool on = v[gp (gEqOn)] > 0.5f;
        double a[16], b[16], t[16]; float tmpv[kBands * kBF];
        std::copy (v, v + kBands * kBF, tmpv);
        if (! on) for (int i = 0; i < kBands; ++i) tmpv[i * kBF + bOn] = 0;
        for (int s = 0; s < n; s += 16)
        {
            const int m = std::min (16, n - s);
            for (int i = 0; i < m; ++i) { a[i] = L[s + i]; b[i] = R[s + i]; t[i] = tm.run (0.5 * (std::abs (a[i]) + std::abs (b[i]))); pitch.push (0.5 * (a[i] + b[i])); }
            for (int i = 0; i < kBands; ++i) band[i].run (tmpv + i * kBF, sc, sh, pitch, a, b, t, k0 ? k0 + s : nullptr, k1 ? k1 + s : nullptr, m);
            for (int i = 0; i < m; ++i) { L[s + i] = (float) a[i]; R[s + i] = (float) b[i]; }
        }
        spec.run (tmpv, sc, sh, L, R, n);
    }
    void nonlinear (float* L, float* R, int n, bool character)
    {
        const int ch = character ? (int) v[gp (gChar)] : 0; if (ch == 0) return;
        for (int i = 0; i < n; ++i) { L[i] = (float) saturate (ch, L[i], v[gp (gDrive)]); R[i] = (float) saturate (ch, R[i], v[gp (gDrive)]); }
    }
    void compStage (float* L, float* R, const float* k0, const float* k1, int n, double bpm)
    {
        const float* g = v + kGlobal0;
        if (osMode == 0) { nonlinear (L, R, n, true); comp.run (g, bpm, L, R, k0, k1, n); }
        else
        {
            float* p[2] = { L, R }; juce::dsp::AudioBlock<float> blk (p, 2, (size_t) n); auto& o = *os[osMode - 1]; auto up = o.processSamplesUp (blk); const int f = 1 << osMode;
            if (k0) for (int i = 0; i < n * f; ++i) { uL[(size_t) i] = k0[i / f]; uR[(size_t) i] = k1[i / f]; }
            nonlinear (up.getChannelPointer (0), up.getChannelPointer (1), n * f, true);
            comp.run (g, bpm, up.getChannelPointer (0), up.getChannelPointer (1), k0 ? uL.data() : nullptr, k0 ? uR.data() : nullptr, n * f);
            o.processSamplesDown (blk);
        }
        for (int i = 0; i < n; ++i) { L[i] = pad[0].push (L[i]); R[i] = pad[1].push (R[i]); }
        if ((int) v[gp (gChar)] == 2) for (int i = 0; i < n; ++i) { L[i] = (float) cdc[0].run (cd, L[i]); R[i] = (float) cdc[1].run (cd, R[i]); }
    }

    // in place, n <= kMax. key may be null.
    void chunk (const float* params, double bpm, float* L, float* R, const float* key0, const float* key1, int n)
    {
        std::copy (params, params + kNumParams, v);
        const int order = (int) v[gp (gOrder)]; const bool bypassed = v[gp (gBypass)] > 0.5f;
        bool bad = false;
        for (int i = 0; i < n; ++i) { if (! std::isfinite (L[i]) || std::abs (L[i]) > 1e6f) { L[i] = 0; bad = true; } if (! std::isfinite (R[i]) || std::abs (R[i]) > 1e6f) { R[i] = 0; bad = true; } }
        const float* k0 = nullptr; const float* k1 = nullptr;
        const double tgi = dbToLin (v[gp (gIn)]), kg = onePole (8, fs);
        for (int i = 0; i < n; ++i)
        {
            dL[(size_t) i] = dry[0].push (L[i]); dR[(size_t) i] = dry[1].push (R[i]);
            gi = tgi + kg * (gi - tgi); L[i] *= (float) gi; R[i] *= (float) gi;
        }
        if (key0)
        {
            for (int i = 0; i < n; ++i) { kL[(size_t) i] = std::isfinite (key0[i]) ? key0[i] : 0; kR[(size_t) i] = std::isfinite (key1[i]) ? key1[i] : 0; }
            k0 = kL.data(); k1 = kR.data();
        }
        if (order == 0)
        {
            eqStage (L, R, k0, k1, n);
            if (k0) for (int i = 0; i < n; ++i) { kL[(size_t) i] = keyD[0].push (kL[(size_t) i]); kR[(size_t) i] = keyD[1].push (kR[(size_t) i]); }
            compStage (L, R, k0, k1, n, bpm);
        }
        else { compStage (L, R, k0, k1, n, bpm); eqStage (L, R, k0, k1, n); }
        rev.run (v + kGlobal0, bpm, L, R, n);
        // ---- loudness match against the latency-aligned input
        const int match = (int) v[gp (gMatch)];
        for (int i = 0; i < n; ++i)
        {
            const double pk = std::max (std::abs (dL[(size_t) i]), std::abs (dR[(size_t) i])); actEnv = std::max (pk, actEnv * 0.9998); const bool act = actEnv > 0.0018;
            lin.run (dL[(size_t) i], dR[(size_t) i], act); lout.run (dL[(size_t) i] + gm * (L[i] - dL[(size_t) i]), dR[(size_t) i] + gm * (R[i] - dR[(size_t) i]), act);
        }
        lufsIn = (float) lin.lufs(); lufsOut = (float) lout.lufs();
        double tmatch = matchDb;
        if (match == 0) tmatch = 0;
        else if (match == 2) tmatch = holdVal;
        else if (lin.lufs() > -60 && lout.lufs() > -80) tmatch = juce::jlimit (-18.0, 18.0, lin.lufs() - lout.lufs());
        matchDb += (tmatch - matchDb) * (1 - std::exp (-n / (0.25 * fs)));
        // never let matching push peaks past full scale (or past the input's own peak when that is already higher)
        bool lim = false;
        if (match != 0 && ! bypassed)
        {
            double pi = 0, po = 0; for (int i = 0; i < n; ++i) { pi = std::max (pi, (double) std::max (std::abs (dL[(size_t) i]), std::abs (dR[(size_t) i]))); po = std::max (po, (double) std::max (std::abs (dL[(size_t) i] + gm * (L[i] - dL[(size_t) i])), std::abs (dR[(size_t) i] + gm * (R[i] - dR[(size_t) i])))); }
            // remember peaks for 12 s, then let go slowly (0.4 dB per second), so the gain does not breathe between hits
            auto keep = [&] (double& pk, double& age, double x) { if (x >= pk * 0.97) { pk = std::max (pk, x); age = 0; } else if ((age += n / fs) > 12.0) pk = std::max (x, pk * dbToLin (-0.4 * n / fs)); };
            keep (matchPkIn, matchAgeIn, pi); keep (matchPkOut, matchAgeOut, po);
            const double cap = std::max (matchPkIn, 0.966) / std::max (matchPkOut, 1e-6), capDb = linToDb (cap);
            if (matchDb > capDb) { matchDb = capDb; lim = true; }
            const double now = go * po / std::max (1e-9, dbToLin (v[gp (gOut)])), ceil = std::max (matchPkIn, 0.966);
            if (now > ceil) { go *= ceil / now; lim = true; }          // this block would already be over: move now instead of gliding
        }
        else matchPkIn = matchPkOut = matchAgeIn = matchAgeOut = 0;
        matchLimited = lim || (match != 0 && matchLimited.load() && tmatch > matchDb + 0.3);
        if (match == 1) holdVal = (float) matchDb;
        shownMatch = (float) matchDb;
        const double tgo = dbToLin (v[gp (gOut)] + matchDb), tm_ = v[gp (gMix)] * 0.01, tb = bypassed ? 1 : 0;
        for (int i = 0; i < n; ++i)
        {
            go = tgo + kg * (go - tgo); gm = tm_ + kg * (gm - tm_); byp = tb + kg * (byp - tb); if (tb > 0.5 && byp > 0.9999) byp = 1;
            double l = dL[(size_t) i] + gm * (L[i] - dL[(size_t) i]), r = dR[(size_t) i] + gm * (R[i] - dR[(size_t) i]);
            l *= go; r *= go;
            L[i] = (float) (byp >= 1 ? dL[(size_t) i] : l + byp * (dL[(size_t) i] - l)); R[i] = (float) (byp >= 1 ? dR[(size_t) i] : r + byp * (dR[(size_t) i] - r));
            if (! std::isfinite (L[i]) || ! std::isfinite (R[i]) || std::abs (L[i]) > 1e6f || std::abs (R[i]) > 1e6f) bad = true;
        }
        if (bad)
        {
            bool outBad = false; for (int i = 0; i < n; ++i) if (! std::isfinite (L[i]) || ! std::isfinite (R[i]) || std::abs (L[i]) > 1e6f || std::abs (R[i]) > 1e6f) outBad = true;
            ++nanTrips;
            if (outBad) { std::fill (L, L + n, 0.f); std::fill (R, R + n, 0.f); softReset(); }
        }
    }
    void process (const float* params, double bpm, float* L, float* R, const float* k0, const float* k1, int n)
    {
        for (int s = 0; s < n; s += kMax) { const int m = std::min (kMax, n - s); chunk (params, bpm, L + s, R + s, k0 ? k0 + s : nullptr, k0 ? k1 + s : nullptr, m); }
    }
};
