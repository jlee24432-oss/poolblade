// Compiled with /arch:AVX2. A from-scratch inference engine for the HTDemucs network.
#include "StemNet.h"
#if ! (defined(__x86_64__) || defined(_M_X64))
// No AVX2 on this processor (Apple Silicon): stems are not offered, and the model is never loaded.
struct StemNet::Impl
{
};
StemNet::StemNet() : p (std::make_unique<Impl>()) {}
StemNet::~StemNet() = default;
bool StemNet::supported() { return false; }
bool StemNet::loaded() const { return false; }
bool StemNet::load (const std::string&, std::string& error)
{
    error = "Splitting stems needs an Intel or AMD processor.";
    return false;
}
bool StemNet::separate (const float*, const float*, int, std::vector<float> (&)[8], int, const std::function<bool (float)>&) { return false; }
#else
#include <immintrin.h>
#ifdef _MSC_VER
#include <intrin.h>
#endif
#include <algorithm>
#include <cmath>
#include <complex>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_map>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace
{
using V = std::vector<float>;
// ------------------------------------------------------------ threads
struct Pool
{
    std::vector<std::thread> th;
    std::mutex m;
    std::condition_variable cv, done;
    const std::function<void (int)>* job = nullptr;
    std::atomic<int> next { 0 };
    int total = 0, active = 0, gen = 0;
    bool quit = false;
    explicit Pool (int n)
    {
        for (int i = 1; i < n; ++i)
            th.emplace_back (
                [this]
                {
#ifdef _WIN32
                    SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
                    int seen = 0;
                    for (;;)
                    {
                        {
                            std::unique_lock<std::mutex> l (m);
                            cv.wait (l, [&] { return quit || gen != seen; });
                            if (quit) return;
                            seen = gen;
                        }
                        work();
                        {
                            std::lock_guard<std::mutex> l (m);
                            if (--active == 0) done.notify_one();
                        }
                    }
                });
    }
    ~Pool()
    {
        {
            std::lock_guard<std::mutex> l (m);
            quit = true;
        }
        cv.notify_all();
        for (auto& t : th) t.join();
    }
    void work()
    {
        for (;;)
        {
            const int i = next++;
            if (i >= total) return;
            (*job) (i);
        }
    }
    void run (int n, const std::function<void (int)>& f)
    {
        if (n <= 1 || th.empty())
        {
            for (int i = 0; i < n; ++i) f (i);
            return;
        }
        {
            std::lock_guard<std::mutex> l (m);
            job = &f;
            total = n;
            next = 0;
            active = (int) th.size();
            ++gen;
        }
        cv.notify_all();
        work();
        std::unique_lock<std::mutex> l (m);
        done.wait (l, [&] { return active == 0; });
    }
};
thread_local V tlPackA, tlPackB, tlCol, tlTmp, tlTmp2;
float* need (V& v, size_t n)
{
    if (v.size() < n) v.resize (n);
    return v.data();
}

// ------------------------------------------------------------ C = A * B, row major, one thread
constexpr int MR = 6, NR = 16, KC = 320, MC = 96, NC = 1024;
void kernel (int k, const float* a, const float* b, float* c, int ldc, int mr, int nr, bool add)
{
    __m256 r[MR][2];
    for (int i = 0; i < MR; ++i) r[i][0] = r[i][1] = _mm256_setzero_ps();
    for (int p = 0; p < k; ++p)
    {
        const __m256 b0 = _mm256_loadu_ps (b), b1 = _mm256_loadu_ps (b + 8);
        b += NR;
        for (int i = 0; i < MR; ++i)
        {
            const __m256 x = _mm256_broadcast_ss (a + i);
            r[i][0] = _mm256_fmadd_ps (x, b0, r[i][0]);
            r[i][1] = _mm256_fmadd_ps (x, b1, r[i][1]);
        }
        a += MR;
    }
    if (mr == MR && nr == NR)
    {
        for (int i = 0; i < MR; ++i)
        {
            float* q = c + (size_t) i * ldc;
            if (add)
            {
                r[i][0] = _mm256_add_ps (r[i][0], _mm256_loadu_ps (q));
                r[i][1] = _mm256_add_ps (r[i][1], _mm256_loadu_ps (q + 8));
            }
            _mm256_storeu_ps (q, r[i][0]);
            _mm256_storeu_ps (q + 8, r[i][1]);
        }
        return;
    }
    alignas (32) float t[NR];
    for (int i = 0; i < mr; ++i)
    {
        _mm256_store_ps (t, r[i][0]);
        _mm256_store_ps (t + 8, r[i][1]);
        float* q = c + (size_t) i * ldc;
        for (int j = 0; j < nr; ++j) q[j] = add ? q[j] + t[j] : t[j];
    }
}
void gemm (int m, int n, int k, const float* A, size_t lda, const float* B, size_t ldb, float* C, size_t ldc)
{
    float* pa = need (tlPackA, (size_t) (MC + MR) * KC);
    float* pb = need (tlPackB, (size_t) (NC + NR) * KC);
    for (int jc = 0; jc < n; jc += NC)
    {
        const int nc = std::min (NC, n - jc);
        for (int pc = 0; pc < k; pc += KC)
        {
            const int kc = std::min (KC, k - pc);
            float* q = pb;
            for (int j = 0; j < nc; j += NR)
            {
                const int nr = std::min (NR, nc - j);
                for (int p = 0; p < kc; ++p)
                {
                    const float* s = B + (size_t) (pc + p) * ldb + jc + j;
                    if (nr == NR)
                    {
                        _mm256_storeu_ps (q, _mm256_loadu_ps (s));
                        _mm256_storeu_ps (q + 8, _mm256_loadu_ps (s + 8));
                    }
                    else
                    {
                        for (int x = 0; x < NR; ++x) q[x] = x < nr ? s[x] : 0;
                    }
                    q += NR;
                }
            }
            for (int ic = 0; ic < m; ic += MC)
            {
                const int mc = std::min (MC, m - ic);
                float* w = pa;
                for (int i = 0; i < mc; i += MR)
                {
                    const int mr = std::min (MR, mc - i);
                    for (int p = 0; p < kc; ++p)
                    {
                        for (int x = 0; x < MR; ++x) w[x] = x < mr ? A[(size_t) (ic + i + x) * lda + pc + p] : 0;
                        w += MR;
                    }
                }
                for (int j = 0; j < nc; j += NR)
                    for (int i = 0; i < mc; i += MR)
                        kernel (kc, pa + (size_t) i * kc, pb + (size_t) j * kc, C + (size_t) (ic + i) * ldc + jc + j, (int) ldc, std::min (MR, mc - i), std::min (NR, nc - j),
                                pc > 0);
            }
        }
    }
}
// ------------------------------------------------------------ small maths
__m256 exp8 (__m256 x)
{
    x = _mm256_max_ps (_mm256_min_ps (x, _mm256_set1_ps (88.0f)), _mm256_set1_ps (-87.0f));
    const __m256 f = _mm256_round_ps (_mm256_mul_ps (x, _mm256_set1_ps (1.44269504f)), _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC);
    __m256 r = _mm256_fnmadd_ps (f, _mm256_set1_ps (0.693359375f), x);
    r = _mm256_fnmadd_ps (f, _mm256_set1_ps (-2.12194440e-4f), r);
    __m256 p = _mm256_set1_ps (1.9875691500e-4f);
    for (float c : { 1.3981999507e-3f, 8.3334519073e-3f, 4.1665795894e-2f, 1.6666665459e-1f, 5.0000001201e-1f }) p = _mm256_fmadd_ps (p, r, _mm256_set1_ps (c));
    p = _mm256_add_ps (_mm256_fmadd_ps (p, _mm256_mul_ps (r, r), r), _mm256_set1_ps (1));
    return _mm256_mul_ps (p, _mm256_castsi256_ps (_mm256_slli_epi32 (_mm256_add_epi32 (_mm256_cvtps_epi32 (f), _mm256_set1_epi32 (127)), 23)));
}
struct Gelu
{
    static constexpr int N = 8192;
    static constexpr float R = 6;
    float t[N + 2];
    Gelu()
    {
        for (int i = 0; i < N + 2; ++i)
        {
            const double x = -R + 2.0 * R * i / N;
            t[i] = (float) (x * 0.5 * (1 + std::erf (x / std::sqrt (2.0))));
        }
    }
    void run (float* x, size_t n) const
    {
        const float s = N / (2 * R);
        for (size_t i = 0; i < n; ++i)
        {
            const float v = x[i];
            if (v >= R) continue;
            if (v <= -R)
            {
                x[i] = 0;
                continue;
            }
            const float p = (v + R) * s;
            const int k = (int) p;
            x[i] = t[k] + (p - (float) k) * (t[k + 1] - t[k]);
        }
    }
};
const Gelu gelu;

struct T3
{
    int c = 0, f = 1, t = 0;
    V d;
    void size (int C, int F, int T)
    {
        c = C;
        f = F;
        t = T;
        d.resize ((size_t) C * F * T);
    }
    size_t plane() const { return (size_t) f * t; }
    float* ch (int i) { return d.data() + i * plane(); }
    const float* ch (int i) const { return d.data() + i * plane(); }
};
struct W
{
    std::vector<int> s;
    V d;
};

struct Fft
{
    int n;
    std::vector<std::complex<float>> tw;
    std::vector<int> rev;
    explicit Fft (int N) : n (N), tw ((size_t) N / 2), rev ((size_t) N)
    {
        for (int i = 0; i < N / 2; ++i) tw[(size_t) i] = std::polar (1.0f, (float) (-6.283185307179586 * i / N));
        int b = 0;
        while ((1 << b) < N) ++b;
        for (int i = 0; i < N; ++i)
        {
            int r = 0;
            for (int k = 0; k < b; ++k)
                if (i >> k & 1) r |= 1 << (b - 1 - k);
            rev[(size_t) i] = r;
        }
    }
    void run (std::complex<float>* x, bool inv) const
    {
        for (int i = 0; i < n; ++i)
            if (i < rev[(size_t) i]) std::swap (x[i], x[rev[(size_t) i]]);
        for (int len = 2; len <= n; len <<= 1)
        {
            const int h = len / 2, st = n / len;
            for (int i = 0; i < n; i += len)
                for (int k = 0; k < h; ++k)
                {
                    auto w = tw[(size_t) (k * st)];
                    if (inv) w = std::conj (w);
                    const auto a = x[i + k], b = x[i + k + h];
                    const std::complex<float> q (b.real() * w.real() - b.imag() * w.imag(), b.real() * w.imag() + b.imag() * w.real());
                    x[i + k] = a + q;
                    x[i + k + h] = a - q;
                }
        }
    }
};
}

struct StemNet::Impl
{
    std::unordered_map<std::string, W> w;
    std::unique_ptr<Pool> pool;
    Fft fft { 4096 };
    std::vector<float> hann;
    std::unordered_map<std::string, V> tr;      // transposed weights
    Impl()
    {
        hann.resize (4096);
        for (int i = 0; i < 4096; ++i) hann[(size_t) i] = (float) (0.5 - 0.5 * std::cos (6.283185307179586 * i / 4096));
    }
    const W& g (const std::string& n) const { return w.at (n); }

    // --- convolution: frequency axis (kernel, stride, pad) and time axis (kernel, stride, pad, dilation)
    void conv (const T3& x, T3& y, const std::string& nm, int sF, int sT, int pF, int pT, int dT = 1)
    {
        const auto& wt = g (nm + ".weight");
        const auto& bs = g (nm + ".bias");
        const bool two = wt.s.size() == 4;
        const int co = wt.s[0], ci = wt.s[1], kF = two ? wt.s[2] : 1, kT = two ? wt.s[3] : wt.s[2];
        const int fo = (x.f + 2 * pF - kF) / sF + 1, to = (x.t + 2 * pT - dT * (kT - 1) - 1) / sT + 1;
        y.size (co, fo, to);
        const int block = 512, perRow = (to + block - 1) / block;
        const bool plain = kF == 1 && kT == 1 && sF == 1 && sT == 1;
        pool->run (fo * perRow,
                   [&] (int job)
                   {
                       const int row = job / perRow, t0 = (job % perRow) * block, n = std::min (block, to - t0), K = ci * kF * kT;
                       float* out = y.d.data() + (size_t) row * to + t0;
                       if (plain)
                           gemm (co, n, ci, wt.d.data(), (size_t) ci, x.d.data() + (size_t) row * x.t + t0, x.plane(), out, y.plane());
                       else
                       {
                           float* col = need (tlCol, (size_t) K * n);
                           float* q = col;
                           for (int c = 0; c < ci; ++c)
                               for (int a = 0; a < kF; ++a)
                               {
                                   const int fi = row * sF - pF + a;
                                   for (int b = 0; b < kT; ++b, q += n)
                                   {
                                       if (fi < 0 || fi >= x.f)
                                       {
                                           std::memset (q, 0, sizeof (float) * (size_t) n);
                                           continue;
                                       }
                                       const float* s = x.ch (c) + (size_t) fi * x.t;
                                       const int off = b * dT - pT;
                                       if (sT == 1)
                                       {
                                           const int lo = std::max (0, std::min (n, -(t0 + off))), hi = std::max (lo, std::min (n, x.t - (t0 + off)));
                                           if (lo) std::memset (q, 0, sizeof (float) * (size_t) lo);
                                           std::memcpy (q + lo, s + t0 + off + lo, sizeof (float) * (size_t) (hi - lo));
                                           if (hi < n) std::memset (q + hi, 0, sizeof (float) * (size_t) (n - hi));
                                       }
                                       else
                                           for (int i = 0; i < n; ++i)
                                           {
                                               const int p = (t0 + i) * sT + off;
                                               q[i] = p >= 0 && p < x.t ? s[p] : 0;
                                           }
                                   }
                               }
                           gemm (co, n, K, wt.d.data(), (size_t) K, col, (size_t) n, out, y.plane());
                       }
                       for (int c = 0; c < co; ++c)
                       {
                           const float b = bs.d[(size_t) c];
                           float* o = out + (size_t) c * y.plane();
                           for (int i = 0; i < n; ++i) o[i] += b;
                       }
                   });
    }
    // --- transposed convolution, kernel 8 stride 4, along frequency or time
    void convTr (const T3& x, T3& y, const std::string& nm, bool freq, int outLen)
    {
        const auto& wt = g (nm + ".weight");
        const auto& bs = g (nm + ".bias");
        const int ci = wt.s[0], co = wt.s[1], k = wt.s[2], K = co * k;
        auto& t = tr[nm];
        if (t.empty())
        {
            t.resize ((size_t) K * ci);
            for (int i = 0; i < ci; ++i)
                for (int o = 0; o < co; ++o)
                    for (int a = 0; a < k; ++a) t[(size_t) (o * k + a) * ci + i] = wt.d[((size_t) i * co + o) * k + a];
        }
        if (freq)
        {
            y.size (co, x.f * 4, x.t);
            std::fill (y.d.begin(), y.d.end(), 0.0f);
            for (int odd = 0; odd < 2; ++odd)
                pool->run ((x.f + 1 - odd) / 2,
                           [&] (int j)
                           {
                               const int fi = 2 * j + odd;
                               if (fi >= x.f) return;
                               float* tmp = need (tlTmp, (size_t) K * x.t);
                               gemm (K, x.t, ci, t.data(), (size_t) ci, x.d.data() + (size_t) fi * x.t, x.plane(), tmp, (size_t) x.t);
                               for (int o = 0; o < co; ++o)
                                   for (int a = 0; a < k; ++a)
                                   {
                                       const int fo = fi * 4 + a - 2;
                                       if (fo < 0 || fo >= y.f) continue;
                                       float* d = y.ch (o) + (size_t) fo * y.t;
                                       const float* s = tmp + (size_t) (o * k + a) * x.t;
                                       for (int i = 0; i < x.t; ++i) d[i] += s[i];
                                   }
                           });
        }
        else
        {
            y.size (co, 1, outLen);
            std::fill (y.d.begin(), y.d.end(), 0.0f);
            const int B = 512, nb = (x.t + B - 1) / B;
            for (int odd = 0; odd < 2; ++odd)
                pool->run ((nb + 1 - odd) / 2,
                           [&] (int j)
                           {
                               const int b = 2 * j + odd;
                               if (b >= nb) return;
                               const int t0 = b * B, n = std::min (B, x.t - t0);
                               float* tmp = need (tlTmp, (size_t) K * n);
                               gemm (K, n, ci, t.data(), (size_t) ci, x.d.data() + t0, x.plane(), tmp, (size_t) n);
                               for (int o = 0; o < co; ++o)
                               {
                                   float* d = y.ch (o);
                                   for (int a = 0; a < k; ++a)
                                   {
                                       const float* s = tmp + (size_t) (o * k + a) * n;
                                       for (int i = 0; i < n; ++i)
                                       {
                                           const int p = (t0 + i) * 4 + a - 2;
                                           if (p >= 0 && p < outLen) d[p] += s[i];
                                       }
                                   }
                               }
                           });
        }
        pool->run (co,
                   [&] (int c)
                   {
                       const float b = bs.d[(size_t) c];
                       float* o = y.ch (c);
                       for (size_t i = 0; i < y.plane(); ++i) o[i] += b;
                   });
    }
    void act (T3& x)
    {
        pool->run (x.c, [&] (int c) { gelu.run (x.ch (c), x.plane()); });
    }
    void glu (const T3& x, T3& y)
    {
        y.size (x.c / 2, x.f, x.t);
        pool->run (y.c,
                   [&] (int c)
                   {
                       const float* a = x.ch (c);
                       const float* b = x.ch (c + y.c);
                       float* o = y.ch (c);
                       const __m256 one = _mm256_set1_ps (1);
                       size_t i = 0;
                       const size_t n = y.plane();
                       for (; i + 8 <= n; i += 8)
                           _mm256_storeu_ps (o + i,
                                             _mm256_div_ps (_mm256_loadu_ps (a + i), _mm256_add_ps (one, exp8 (_mm256_sub_ps (_mm256_setzero_ps(), _mm256_loadu_ps (b + i))))));
                       for (; i < n; ++i) o[i] = a[i] / (1 + std::exp (-b[i]));
                   });
    }
    // group norm with one group; in the frequency branch each row is its own item
    void gnorm (T3& x, const std::string& nm)
    {
        const auto& a = g (nm + ".weight");
        const auto& b = g (nm + ".bias");
        pool->run (x.f,
                   [&] (int f)
                   {
                       double m = 0, s = 0;
                       const double n = (double) x.c * x.t;
                       for (int c = 0; c < x.c; ++c)
                       {
                           const float* q = x.ch (c) + (size_t) f * x.t;
                           for (int i = 0; i < x.t; ++i) m += q[i];
                       }
                       m /= n;
                       for (int c = 0; c < x.c; ++c)
                       {
                           const float* q = x.ch (c) + (size_t) f * x.t;
                           for (int i = 0; i < x.t; ++i)
                           {
                               const double d = q[i] - m;
                               s += d * d;
                           }
                       }
                       const float iv = (float) (1.0 / std::sqrt (s / n + 1e-5)), mm = (float) m;
                       for (int c = 0; c < x.c; ++c)
                       {
                           float* q = x.ch (c) + (size_t) f * x.t;
                           const float k = iv * a.d[(size_t) c], o = b.d[(size_t) c];
                           for (int i = 0; i < x.t; ++i) q[i] = (q[i] - mm) * k + o;
                       }
                   });
    }
    void dconv (T3& x, const std::string& nm)
    {
        T3 a, b, c;
        for (int d = 0; d < 2; ++d)
        {
            const auto l = nm + ".dconv.layers." + std::to_string (d);
            conv (x, a, l + ".0", 1, 1, 0, 1 << d, 1 << d);
            gnorm (a, l + ".1");
            act (a);
            conv (a, b, l + ".3", 1, 1, 0, 0);
            gnorm (b, l + ".4");
            glu (b, c);
            const auto& s = g (l + ".6.scale");
            pool->run (x.c,
                       [&] (int k)
                       {
                           const float q = s.d[(size_t) k];
                           float* o = x.ch (k);
                           const float* z = c.ch (k);
                           for (size_t i = 0; i < x.plane(); ++i) o[i] += q * z[i];
                       });
        }
    }
    void encode (T3& x, const std::string& nm, bool freq)
    {
        T3 y, z;
        if (! freq && x.t % 4)
        {
            T3 longer;
            longer.size (x.c, 1, x.t + 4 - x.t % 4);
            for (int c = 0; c < x.c; ++c) std::memcpy (longer.ch (c), x.ch (c), sizeof (float) * (size_t) x.t);
            x = std::move (longer);
        }
        if (freq)
            conv (x, y, nm + ".conv", 4, 1, 2, 0);
        else
            conv (x, y, nm + ".conv", 1, 4, 0, 2);
        act (y);
        dconv (y, nm);
        conv (y, z, nm + ".rewrite", 1, 1, 0, 0);
        glu (z, x);
    }
    void decode (T3& x, const T3& skip, const std::string& nm, bool freq, int len, bool last)
    {
        T3 y, z;
        for (size_t i = 0; i < x.d.size(); ++i) x.d[i] += skip.d[i];
        conv (x, z, nm + ".rewrite", 1, 1, freq ? 1 : 0, 1);
        glu (z, y);
        dconv (y, nm);
        convTr (y, x, nm + ".conv_tr", freq, len);
        if (! last) act (x);
    }
    // --- transformer; x is [tokens][512]
    static constexpr int D = 512, H = 8, HD = 64;
    void lnorm (const V& x, V& y, int n, const std::string& nm)
    {
        const auto& a = g (nm + ".weight");
        const auto& b = g (nm + ".bias");
        y.resize (x.size());
        pool->run ((n + 63) / 64,
                   [&] (int j)
                   {
                       for (int t = j * 64; t < std::min (n, j * 64 + 64); ++t)
                       {
                           const float* q = x.data() + (size_t) t * D;
                           float* o = y.data() + (size_t) t * D;
                           float m = 0, s = 0;
                           for (int i = 0; i < D; ++i) m += q[i];
                           m /= D;
                           for (int i = 0; i < D; ++i) s += (q[i] - m) * (q[i] - m);
                           const float iv = 1 / std::sqrt (s / D + 1e-5f);
                           for (int i = 0; i < D; ++i) o[i] = (q[i] - m) * iv * a.d[(size_t) i] + b.d[(size_t) i];
                       }
                   });
    }
    void gnormOut (V& x, int n, const std::string& nm)
    {
        const auto& a = g (nm + ".weight");
        const auto& b = g (nm + ".bias");
        double m = 0, s = 0;
        for (float v : x) m += v;
        m /= (double) x.size();
        for (float v : x) s += (v - m) * (v - m);
        const float iv = (float) (1 / std::sqrt (s / (double) x.size() + 1e-5)), mm = (float) m;
        for (int t = 0; t < n; ++t)
            for (int i = 0; i < D; ++i)
            {
                float& q = x[(size_t) t * D + i];
                q = (q - mm) * iv * a.d[(size_t) i] + b.d[(size_t) i];
            }
    }
    const V& transposed (const std::string& nm, int row0 = 0, int rows = 0)
    {
        auto& t = tr[nm + "@" + std::to_string (row0)];
        if (t.empty())
        {
            const auto& q = g (nm);
            const int in = q.s[1], out = rows ? rows : q.s[0];
            t.resize ((size_t) in * out);
            for (int o = 0; o < out; ++o)
                for (int i = 0; i < in; ++i) t[(size_t) i * out + o] = q.d[(size_t) (row0 + o) * in + i];
        }
        return t;
    }
    void linear (const float* x, V& y, int n, int in, int out, const V& wt, const float* bias)
    {
        y.resize ((size_t) n * out);
        pool->run ((n + 95) / 96,
                   [&] (int j)
                   {
                       const int t0 = j * 96, m = std::min (96, n - t0);
                       gemm (m, out, in, x + (size_t) t0 * in, (size_t) in, wt.data(), (size_t) out, y.data() + (size_t) t0 * out, (size_t) out);
                       for (int t = t0; t < t0 + m; ++t)
                           for (int i = 0; i < out; ++i) y[(size_t) t * out + i] += bias[i];
                   });
    }
    void attention (const V& q, int nq, const V& kv, int nk, const std::string& nm, V& out)
    {
        const auto& bias = g (nm + ".in_proj_bias");
        V Q, K, Vv;
        const auto ipw = nm + ".in_proj_weight";
        linear (q.data(), Q, nq, D, D, transposed (ipw, 0, D), bias.d.data());
        linear (kv.data(), K, nk, D, D, transposed (ipw, D, D), bias.d.data() + D);
        linear (kv.data(), Vv, nk, D, D, transposed (ipw, 2 * D, D), bias.d.data() + 2 * D);
        V KT ((size_t) D * nk);
        pool->run (H,
                   [&] (int h)
                   {
                       for (int s = 0; s < nk; ++s)
                           for (int i = 0; i < HD; ++i) KT[((size_t) h * HD + i) * nk + s] = K[(size_t) s * D + h * HD + i];
                   });
        V O ((size_t) nq * D);
        const int B = 96, nb = (nq + B - 1) / B;
        const __m256 sc = _mm256_set1_ps (1.0f / std::sqrt ((float) HD));
        pool->run (H * nb,
                   [&] (int job)
                   {
                       const int h = job / nb, t0 = (job % nb) * B, m = std::min (B, nq - t0);
                       float* S = need (tlTmp, (size_t) m * (nk + 8));
                       const size_t ls = (size_t) nk + 8;
                       gemm (m, nk, HD, Q.data() + (size_t) t0 * D + h * HD, D, KT.data() + (size_t) h * HD * nk, (size_t) nk, S, ls);
                       for (int t = 0; t < m; ++t)
                       {
                           float* s = S + t * ls;
                           float mx = -1e30f;
                           for (int i = 0; i < nk; ++i) mx = std::max (mx, s[i]);
                           const __m256 mv = _mm256_set1_ps (mx);
                           __m256 sum = _mm256_setzero_ps();
                           for (int i = nk; i < nk + 8; ++i) s[i] = -1e30f;
                           for (int i = 0; i < nk; i += 8)
                           {
                               const __m256 e = exp8 (_mm256_mul_ps (_mm256_sub_ps (_mm256_loadu_ps (s + i), mv), sc));
                               _mm256_storeu_ps (s + i, e);
                           }
                           float tot = 0;
                           for (int i = 0; i < nk; ++i) tot += s[i];
                           const __m256 iv = _mm256_set1_ps (1 / tot);
                           for (int i = 0; i < nk; i += 8) _mm256_storeu_ps (s + i, _mm256_mul_ps (_mm256_loadu_ps (s + i), iv));
                           (void) sum;
                       }
                       gemm (m, HD, nk, S, ls, Vv.data() + h * HD, D, O.data() + (size_t) t0 * D + h * HD, D);
                   });
        linear (O.data(), out, nq, D, D, transposed (nm + ".out_proj.weight"), g (nm + ".out_proj.bias").d.data());
    }
    void addScaled (V& x, const V& y, const std::string& nm, int n)
    {
        const auto& s = g (nm + ".scale");
        for (int t = 0; t < n; ++t)
            for (int i = 0; i < D; ++i) x[(size_t) t * D + i] += s.d[(size_t) i] * y[(size_t) t * D + i];
    }
    void feed (V& x, int n, const std::string& nm, const std::string& norm)
    {
        V a, b, c;
        lnorm (x, a, n, norm);
        linear (a.data(), b, n, D, 2048, transposed (nm + ".linear1.weight"), g (nm + ".linear1.bias").d.data());
        pool->run ((n + 63) / 64, [&] (int j) { gelu.run (b.data() + (size_t) j * 64 * 2048, (size_t) (std::min (n, j * 64 + 64) - j * 64) * 2048); });
        linear (b.data(), c, n, 2048, D, transposed (nm + ".linear2.weight"), g (nm + ".linear2.bias").d.data());
        addScaled (x, c, nm + ".gamma_2", n);
    }
    void selfLayer (V& x, int n, const std::string& nm)
    {
        V a, b;
        lnorm (x, a, n, nm + ".norm1");
        attention (a, n, a, n, nm + ".self_attn", b);
        addScaled (x, b, nm + ".gamma_1", n);
        feed (x, n, nm, nm + ".norm2");
        gnormOut (x, n, nm + ".norm_out");
    }
    void crossLayer (V& x, int n, const V& k, int nk, const std::string& nm)
    {
        V a, b, c;
        lnorm (x, a, n, nm + ".norm1");
        lnorm (k, b, nk, nm + ".norm2");
        attention (a, n, b, nk, nm + ".cross_attn", c);
        addScaled (x, c, nm + ".gamma_1", n);
        feed (x, n, nm, nm + ".norm3");
        gnormOut (x, n, nm + ".norm_out");
    }
    void transformer (T3& x, T3& xt)
    {
        const int F = x.f, T = x.t, n = F * T, nt = xt.t;
        V a ((size_t) n * D), b ((size_t) nt * D), q;
        pool->run (T,
                   [&] (int t)
                   {
                       for (int f = 0; f < F; ++f)
                           for (int c = 0; c < D; ++c) a[((size_t) t * F + f) * D + c] = x.d[((size_t) c * F + f) * T + t];
                   });
        pool->run (nt,
                   [&] (int t)
                   {
                       for (int c = 0; c < D; ++c) b[(size_t) t * D + c] = xt.d[(size_t) c * nt + t];
                   });
        lnorm (a, q, n, "crosstransformer.norm_in");
        a.swap (q);
        lnorm (b, q, nt, "crosstransformer.norm_in_t");
        b.swap (q);
        const int hd = D / 2;
        std::vector<double> div ((size_t) hd / 2);
        for (int i = 0; i < hd / 2; ++i) div[(size_t) i] = std::exp (2 * i * -(std::log (10000.0) / hd));
        for (int t = 0; t < T; ++t)
            for (int f = 0; f < F; ++f)
            {
                float* o = a.data() + ((size_t) t * F + f) * D;
                for (int i = 0; i < hd / 2; ++i)
                {
                    o[2 * i] += (float) std::sin (t * div[(size_t) i]);
                    o[2 * i + 1] += (float) std::cos (t * div[(size_t) i]);
                    o[hd + 2 * i] += (float) std::sin (f * div[(size_t) i]);
                    o[hd + 2 * i + 1] += (float) std::cos (f * div[(size_t) i]);
                }
            }
        for (int t = 0; t < nt; ++t)
            for (int i = 0; i < hd; ++i)
            {
                const double ph = t / std::pow (10000.0, (double) i / (hd - 1));
                b[(size_t) t * D + i] += (float) std::cos (ph);
                b[(size_t) t * D + hd + i] += (float) std::sin (ph);
            }
        for (int l = 0; l < 5; ++l)
        {
            const auto A = "crosstransformer.layers." + std::to_string (l), Bn = "crosstransformer.layers_t." + std::to_string (l);
            if (l % 2 == 0)
            {
                selfLayer (a, n, A);
                selfLayer (b, nt, Bn);
            }
            else
            {
                const V old = a;
                crossLayer (a, n, b, nt, A);
                crossLayer (b, nt, old, n, Bn);
            }
        }
        pool->run (T,
                   [&] (int t)
                   {
                       for (int f = 0; f < F; ++f)
                           for (int c = 0; c < D; ++c) x.d[((size_t) c * F + f) * T + t] = a[((size_t) t * F + f) * D + c];
                   });
        pool->run (nt,
                   [&] (int t)
                   {
                       for (int c = 0; c < D; ++c) xt.d[(size_t) c * nt + t] = b[(size_t) t * D + c];
                   });
    }
    // --- one 7.8 s segment; mix[2][kSegment] -> out[8][kSegment]
    bool segment (const V (&mix)[2], std::vector<V>& out, const std::function<bool (float)>& tick)
    {
        const int L = kSegment, hop = 1024, N = 4096, pad = 1536, le = (L + hop - 1) / hop, Fq = 2048;
        T3 x;
        x.size (4, Fq, le);
        const float nrm = 1.0f / 64.0f;      // sqrt (4096)
        for (int c = 0; c < 2; ++c)
        {
            const int total = pad + le * hop + pad;
            V padded ((size_t) total);
            auto refl = [&] (int i)
            {
                if (i < 0) i = -i;
                if (i >= L) i = 2 * L - 2 - i;
                return mix[c][(size_t) std::max (0, std::min (L - 1, i))];
            };
            for (int i = 0; i < total; ++i) padded[(size_t) i] = refl (i - pad);
            pool->run (le,
                       [&] (int t)
                       {
                           std::vector<std::complex<float>> z ((size_t) N);
                           const int start = (t + 2) * hop - N / 2;
                           for (int i = 0; i < N; ++i)
                           {
                               int q = start + i;
                               if (q < 0) q = -q;
                               if (q >= total) q = 2 * total - 2 - q;
                               z[(size_t) i] = padded[(size_t) q] * hann[(size_t) i];
                           }
                           fft.run (z.data(), false);
                           for (int f = 0; f < Fq; ++f)
                           {
                               x.d[((size_t) (2 * c) * Fq + f) * le + t] = z[(size_t) f].real() * nrm;
                               x.d[((size_t) (2 * c + 1) * Fq + f) * le + t] = z[(size_t) f].imag() * nrm;
                           }
                       });
        }
        auto stats = [] (const V& d, double& m, double& s)
        {
            m = 0;
            s = 0;
            for (float v : d) m += v;
            m /= (double) d.size();
            for (float v : d) s += (v - m) * (v - m);
            s = std::sqrt (s / (double) (d.size() - 1));
        };
        double m, s, mt, st;
        stats (x.d, m, s);
        for (auto& v : x.d) v = (float) ((v - m) / (1e-5 + s));
        T3 xt;
        xt.size (2, 1, L);
        for (int c = 0; c < 2; ++c) std::memcpy (xt.ch (c), mix[c].data(), sizeof (float) * (size_t) L);
        stats (xt.d, mt, st);
        for (auto& v : xt.d) v = (float) ((v - mt) / (1e-5 + st));
        std::vector<T3> sv, svt;
        std::vector<int> lt;
        for (int i = 0; i < 4; ++i)
        {
            lt.push_back (xt.t);
            encode (xt, "tencoder." + std::to_string (i), false);
            svt.push_back (xt);
            encode (x, "encoder." + std::to_string (i), true);
            if (i == 0)
            {
                const auto& e = g ("freq_emb.embedding.weight");
                for (int c = 0; c < x.c; ++c)
                    for (int f = 0; f < x.f; ++f)
                    {
                        const float v = 0.2f * 10.0f * e.d[(size_t) f * x.c + c];
                        float* o = x.ch (c) + (size_t) f * x.t;
                        for (int t = 0; t < x.t; ++t) o[t] += v;
                    }
            }
            sv.push_back (x);
            if (! tick (0.05f * (float) (i + 1))) return false;
        }
        {
            T3 u, ut;
            conv (x, u, "channel_upsampler", 1, 1, 0, 0);
            conv (xt, ut, "channel_upsampler_t", 1, 1, 0, 0);
            transformer (u, ut);
            conv (u, x, "channel_downsampler", 1, 1, 0, 0);
            conv (ut, xt, "channel_downsampler_t", 1, 1, 0, 0);
        }
        if (! tick (0.6f)) return false;
        for (int i = 0; i < 4; ++i)
        {
            decode (x, sv.back(), "decoder." + std::to_string (i), true, 0, i == 3);
            sv.pop_back();
            decode (xt, svt.back(), "tdecoder." + std::to_string (i), false, lt.back(), i == 3);
            svt.pop_back();
            lt.pop_back();
            if (! tick (0.6f + 0.09f * (float) (i + 1))) return false;
        }
        out.assign (8, V ((size_t) L));
        pool->run (8, [&] (int k) {      // k = stem * 2 + channel; spectrogram channels are (stem, ch, re/im)
            const int tot = hop * le + 2 * pad, frames = le + 4; V y ((size_t) (tot + 2 * N), 0.0f), wsum ((size_t) (tot + 2 * N), 0.0f); std::vector<std::complex<float>> z ((size_t) N);
            for (int t = 0; t < frames; ++t)
            {
                const int src = t - 2; std::fill (z.begin(), z.end(), std::complex<float>()); if (src >= 0 && src < le) for (int f = 0; f < Fq; ++f) { const float re = (float) (x.d[((size_t) (k * 2) * Fq + f) * le + src] * s + m), im = (float) (x.d[((size_t) (k * 2 + 1) * Fq + f) * le + src] * s + m); z[(size_t) f] = { re, f ? im : 0.0f }; if (f) z[(size_t) (N - f)] = { re, -im }; }
                fft.run (z.data(), true); const int at = t * hop; for (int i = 0; i < N; ++i) { y[(size_t) (at + i)] += z[(size_t) i].real() * (1.0f / 64.0f) * hann[(size_t) i]; wsum[(size_t) (at + i)] += hann[(size_t) i] * hann[(size_t) i]; }
            }
            for (int i = 0; i < L; ++i) { const int q = N / 2 + pad + i; out[(size_t) k][(size_t) i] = (wsum[(size_t) q] > 1e-8f ? y[(size_t) q] / wsum[(size_t) q] : 0) + (float) (xt.d[(size_t) k * L + i] * st + mt); }
        });
        return tick (1.0f);
    }
};

StemNet::StemNet() : p (std::make_unique<Impl>()) {}
StemNet::~StemNet() = default;
bool StemNet::supported()
{
#ifndef _MSC_VER
    return __builtin_cpu_supports ("avx2") && __builtin_cpu_supports ("fma");
#else
    int r[4];
    __cpuid (r, 0);
    if (r[0] < 7) return false;
    __cpuid (r, 1);
    const bool fma = r[2] & (1 << 12), osx = r[2] & (1 << 27);
    __cpuidex (r, 7, 0);
    return fma && osx && (r[1] & (1 << 5)) && (_xgetbv (0) & 6) == 6;
#endif
}
bool StemNet::loaded() const
{
    return ! p->w.empty();
}
static float half (uint16_t h)
{
    const uint32_t s = (uint32_t) (h & 0x8000) << 16, e = (h >> 10) & 31, m = h & 1023;
    uint32_t v;
    if (e == 0)
    {
        if (m == 0)
            v = s;
        else
        {
            float f = (float) m / 16777216.0f;
            return s ? -f : f;
        }
    }
    else if (e == 31)
        v = s | 0x7f800000 | (m << 13);
    else
        v = s | ((e + 112) << 23) | (m << 13);
    float f;
    std::memcpy (&f, &v, 4);
    return f;
}
bool StemNet::load (const std::string& path, std::string& err)
{
#ifdef _WIN32
    const int wn = MultiByteToWideChar (CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring wp ((size_t) wn, 0);
    MultiByteToWideChar (CP_UTF8, 0, path.c_str(), -1, wp.data(), wn);
    FILE* f = nullptr;
    if (_wfopen_s (&f, wp.c_str(), L"rb") != 0 || f == nullptr)
#else
    FILE* f = fopen (path.c_str(), "rb");
    if (f == nullptr)
#endif
    {
        err = "The stem model file is missing.";
        return false;
    }
    std::vector<uint8_t> b;
    long n = -1;
    if (fseek (f, 0, SEEK_END) == 0) n = ftell (f);
    const bool rewound = n > 0 && fseek (f, 0, SEEK_SET) == 0;
    if (rewound) b.resize ((size_t) n);
    const size_t got = rewound ? fread (b.data(), 1, b.size(), f) : 0;
    (void) fclose (f);
    size_t q = 0;
    auto u32 = [&]
    {
        uint32_t v = 0;
        if (q + 4 <= b.size()) std::memcpy (&v, b.data() + q, 4);
        q += 4;
        return v;
    };
    if (got != b.size() || b.size() < 16 || std::memcmp (b.data(), "SCHT", 4) != 0)
    {
        err = "The stem model file is damaged.";
        return false;
    }
    q = 4;
    const uint32_t ver = u32(), cnt = u32();
    if (ver != 1 || cnt > 5000)
    {
        err = "The stem model file has an unknown version.";
        return false;
    }
    std::unordered_map<std::string, W> w;
    for (uint32_t i = 0; i < cnt; ++i)
    {
        const uint32_t kl = u32();
        if (kl > 300 || q + kl > b.size())
        {
            err = "The stem model file is damaged.";
            return false;
        }
        std::string k ((const char*) b.data() + q, kl);
        q += kl;
        const uint32_t sz = u32(), nd = u32();
        if (nd > 6 || (sz != 2 && sz != 4))
        {
            err = "The stem model file is damaged.";
            return false;
        }
        W x;
        size_t num = 1;
        for (uint32_t d = 0; d < nd; ++d)
        {
            x.s.push_back ((int) u32());
            num *= (size_t) x.s.back();
        }
        q = (q + 15) & ~(size_t) 15;
        if (num > 20000000 || q + num * sz > b.size())
        {
            err = "The stem model file is damaged.";
            return false;
        }
        x.d.resize (num);
        if (sz == 4)
            std::memcpy (x.d.data(), b.data() + q, num * 4);
        else
        {
            const auto* h = (const uint16_t*) (b.data() + q);
            for (size_t j = 0; j < num; ++j) x.d[j] = half (h[j]);
        }
        q += num * sz;
        w[k] = std::move (x);
    }
    for (auto* must : { "encoder.0.conv.weight", "tdecoder.3.conv_tr.weight", "crosstransformer.layers_t.4.gamma_2.scale", "channel_downsampler_t.bias" })
        if (! w.count (must))
        {
            err = "The stem model file is not the expected model.";
            return false;
        }
    p->w = std::move (w);
    p->tr.clear();
    return true;
}
bool StemNet::separate (const float* l, const float* r, int n, std::vector<float> (&out)[8], int threads, const std::function<bool (float)>& progress)
{
    if (! loaded() || n < 1) return false;
    p->pool = std::make_unique<Pool> (std::max (1, threads));
    double mean = 0, var = 0;
    for (int i = 0; i < n; ++i) mean += 0.5 * (l[i] + r[i]);
    mean /= n;
    for (int i = 0; i < n; ++i)
    {
        const double d = 0.5 * (l[i] + r[i]) - mean;
        var += d * d;
    }
    const float sd = (float) std::sqrt (var / std::max (1, n - 1)) + 1e-8f, mn = (float) mean;
    for (auto& o : out) o.assign ((size_t) n, 0.0f);
    V wsum ((size_t) n, 0.0f), weight ((size_t) kSegment);
    for (int i = 0; i < kSegment; ++i) weight[(size_t) i] = (float) std::min (i + 1, kSegment - i) / (float) (kSegment / 2);
    const int stride = (int) (0.75 * kSegment);
    int parts = 0;
    for (int o = 0; o < n; o += stride) ++parts;
    int k = 0;
    bool ok = true;
    std::vector<V> res;
    for (int off = 0; off < n && ok; off += stride, ++k)
    {
        const int len = std::min (kSegment, n - off), start = off - (kSegment - len) / 2;
        V mix[2] = { V ((size_t) kSegment), V ((size_t) kSegment) };
        for (int i = 0; i < kSegment; ++i)
        {
            const int q = start + i;
            const bool in = q >= 0 && q < n;
            mix[0][(size_t) i] = in ? (l[q] - mn) / sd : 0;
            mix[1][(size_t) i] = in ? (r[q] - mn) / sd : 0;
        }
        ok = p->segment (mix, res, [&] (float x) { return progress (((float) k + x) / (float) parts); });
        if (! ok) break;
        const int d = off - start;
        for (int i = 0; i < len; ++i)
        {
            const float w = weight[(size_t) i];
            wsum[(size_t) (off + i)] += w;
            for (int c = 0; c < 8; ++c) out[c][(size_t) (off + i)] += w * res[(size_t) c][(size_t) (d + i)];
        }
    }
    p->pool.reset();
    if (! ok) return false;
    for (auto& o : out)
        for (int i = 0; i < n; ++i) o[(size_t) i] = o[(size_t) i] / std::max (1e-9f, wsum[(size_t) i]) * sd + mn;
    return true;
}
#endif
