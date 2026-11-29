#include "Host/Separate.h"
#include "Core/Os.h"
#include "Engine/Assets.h"
#include "Host/StemNet.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <juce_dsp/juce_dsp.h>
#include <vector>

namespace lb
{
const char* stemName (Stem s)
{
    static const char* const names[] = { "Vocals", "Drums", "Bass", "Other" };
    return names[std::min ((int) s, 3)];
}

juce::File bundledFourModel()
{
    return os::shippedWith (juce::File::getSpecialLocation (juce::File::currentExecutableFile)).getChildFile ("Models").getChildFile ("four.onnx");
}

juce::File bundledStemModel()
{
    return os::shippedWith (juce::File::getSpecialLocation (juce::File::currentExecutableFile)).getChildFile ("Models").getChildFile ("vocals.onnx");
}

// ================================================================ the transform
struct StemFft::Impl
{
    using C = std::complex<float>;
    juce::dsp::FFT fft { 10 };
    std::vector<C> w = std::vector<C> (5120), part = std::vector<C> (1024), done = std::vector<C> (5120), full = std::vector<C> (5120);
    Impl()
    {
        for (int i = 0; i < 5120; ++i) w[(size_t) i] = std::polar (1.0f, (float) (-juce::MathConstants<double>::twoPi * i / 5120));
    }
    // complex, forwards
    void run (const std::vector<C>& from, std::vector<C>& out)
    {
        for (int r = 0; r < 5; ++r)
        {
            for (int m = 0; m < 1024; ++m) part[(size_t) m] = from[(size_t) (5 * m + r)];
            fft.perform (part.data(), done.data() + r * 1024, false);
        }
        for (int k = 0; k < 5120; ++k)
        {
            C s = done[(size_t) (k & 1023)];
            for (int r = 1; r < 5; ++r) s += w[(size_t) (r * k % 5120)] * done[(size_t) (r * 1024 + (k & 1023))];
            out[(size_t) k] = s;
        }
    }
    std::vector<C> in = std::vector<C> (5120);
};

StemFft::StemFft() : impl (std::make_unique<Impl>()) {}
StemFft::~StemFft() = default;

void StemFft::forward (const float* x, float* re, float* im)
{
    auto& m = *impl;
    for (int i = 0; i < kSize; ++i) m.in[(size_t) i] = { x[i], 0 };
    m.run (m.in, m.full);
    for (int k = 0; k < kBins; ++k)
    {
        re[k] = m.full[(size_t) k].real();
        im[k] = m.full[(size_t) k].imag();
    }
}

void StemFft::inverse (const float* re, const float* im, float* out)
{
    auto& m = *impl;
    // the conjugate forwards is the inverse
    for (int k = 0; k < kBins; ++k) m.in[(size_t) k] = { re[k], -im[k] };
    for (int k = kBins; k < kSize; ++k) m.in[(size_t) k] = { re[kSize - k], im[kSize - k] };
    m.in[0] = { re[0], 0 };
    m.in[(size_t) kSize / 2] = { re[kSize / 2], 0 };
    m.run (m.in, m.full);
    for (int i = 0; i < kSize; ++i) out[i] = m.full[(size_t) i].real() / (float) kSize;
}

namespace
{
struct Stopped
{
};

// ================================================================ the network that takes voices out
// It is given the complex spectra of both sides in pieces of 256 frames, and gives back the music without the voices.
class VoiceNet final : public StemNet
{
public:
    static constexpr int kHop = 1024, kFrames = 256, kDim = 2560, kChunk = kHop * (kFrames - 1);
    VoiceNet (const juce::File& file, bool gpu) : StemNet (file, gpu, { 1, 4, kDim, kFrames }, (size_t) 4 * kDim * kFrames) {}
    VoiceNet (const juce::File& file, bool gpu, std::vector<int64_t> inputShape, size_t answer) : StemNet (file, gpu, std::move (inputShape), answer) {}
};

// Drums, bass, the rest and voices at once, straight from the sound.
constexpr int kFourSegment = 343980;
std::array<juce::AudioBuffer<float>, 4> takeApart (VoiceNet& net, const juce::AudioBuffer<float>& in, const std::function<void (float)>& progress)
{
    const int n = in.getNumSamples(), seg = kFourSegment, step = seg * 3 / 4;
    std::array<juce::AudioBuffer<float>, 4> out;      // drums, bass, other, vocals
    for (auto& o : out)
    {
        o.setSize (2, n);
        o.clear();
    }
    // it was trained on music of one loudness
    double sum = 0, sq = 0;
    for (int i = 0; i < n; ++i)
    {
        const double m = 0.5 * (in.getSample (0, i) + in.getSample (1, i));
        sum += m;
        sq += m * m;
    }
    const float mean = (float) (sum / n), dev = (float) std::sqrt (std::max (1e-10, sq / n - (sum / n) * (sum / n)));
    std::vector<float> x ((size_t) 2 * seg), y, weight ((size_t) n), fade ((size_t) seg);
    for (int i = 0; i < seg; ++i) fade[(size_t) i] = (float) std::min (i + 1, seg - i) / (float) (seg / 2);
    const int pieces = std::max (1, (n - seg / 4 + step - 1) / step);
    for (int p = 0; p < pieces; ++p)
    {
        progress ((float) p / (float) pieces);
        // a short one, or the last, is put in the middle of silence
        const int start = pieces == 1 && n < seg ? -(seg - n) / 2 : p * step;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < seg; ++i)
            {
                const int k = start + i;
                x[(size_t) (c * seg + i)] = k >= 0 && k < n ? (in.getReadPointer (c)[k] - mean) / dev : 0.0f;
            }
        net.run (x, y);
        for (int i = 0; i < seg; ++i)
        {
            const int k = start + i;
            if (k < 0 || k >= n) continue;
            const float w = fade[(size_t) i];
            weight[(size_t) k] += w;
            for (size_t s = 0; s < 4; ++s)
                for (int c = 0; c < 2; ++c) out[s].getWritePointer (c)[k] += w * y[(s * 2 + (size_t) c) * (size_t) seg + (size_t) i];
        }
    }
    for (auto& o : out)
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) o.getWritePointer (c)[i] = o.getReadPointer (c)[i] / std::max (1e-6f, weight[(size_t) i]) * dev + mean * 0.25f;
    return out;
}

// in and out are 44.1 kHz, two channels.
juce::AudioBuffer<float> withoutVoices (VoiceNet& net, const juce::AudioBuffer<float>& in, const std::function<void (float)>& progress)
{
    constexpr int N = StemFft::kSize, hop = VoiceNet::kHop, frames = VoiceNet::kFrames, chunk = VoiceNet::kChunk, dim = VoiceNet::kDim, pad = N / 2;
    const int n = in.getNumSamples();
    juce::AudioBuffer<float> out (2, n);
    out.clear();
    std::vector<float> weight ((size_t) n), window ((size_t) N), spec ((size_t) 4 * dim * frames), back, re ((size_t) StemFft::kBins), im ((size_t) StemFft::kBins), x ((size_t) N),
        y ((size_t) N);
    for (int i = 0; i < N; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) N);
    StemFft fft;
    // pieces overlap by a quarter on each side of a joint, and are faded into each other
    const int step = chunk * 3 / 4, pieces = std::max (1, (n + step - 1) / step);
    std::vector<float> line ((size_t) (chunk + 2 * pad)), sum ((size_t) (chunk + 2 * pad)), norm ((size_t) (chunk + 2 * pad));
    for (int p = 0; p < pieces; ++p)
    {
        progress ((float) p / (float) pieces);
        const int start = p * step - chunk / 8;
        const auto at = [&] (int c, int i) { return i >= 0 && i < n ? in.getReadPointer (c)[i] : 0.0f; };
        for (int c = 0; c < 2; ++c)
            for (int t = 0; t < frames; ++t)
            {
                for (int i = 0; i < N; ++i)
                {
                    // the frame is centred; the ends are mirrored
                    int k = t * hop - pad + i;
                    if (k < 0) k = -k;
                    if (k >= chunk) k = 2 * (chunk - 1) - k;
                    x[(size_t) i] = at (c, start + k) * window[(size_t) i];
                }
                fft.forward (x.data(), re.data(), im.data());
                for (int b = 0; b < dim; ++b)
                {
                    spec[(size_t) ((c * 2 * dim + b) * frames + t)] = b < 3 ? 0.0f : re[(size_t) b];
                    spec[(size_t) (((c * 2 + 1) * dim + b) * frames + t)] = b < 3 ? 0.0f : im[(size_t) b];
                }
            }
        net.run (spec, back);
        for (int c = 0; c < 2; ++c)
        {
            std::fill (sum.begin(), sum.end(), 0.0f);
            std::fill (norm.begin(), norm.end(), 0.0f);
            for (int t = 0; t < frames; ++t)
            {
                for (int b = 0; b < StemFft::kBins; ++b)
                {
                    re[(size_t) b] = b < dim ? back[(size_t) ((c * 2 * dim + b) * frames + t)] : 0.0f;
                    im[(size_t) b] = b < dim ? back[(size_t) (((c * 2 + 1) * dim + b) * frames + t)] : 0.0f;
                }
                fft.inverse (re.data(), im.data(), y.data());
                for (int i = 0; i < N; ++i)
                {
                    sum[(size_t) (t * hop + i)] += y[(size_t) i] * window[(size_t) i];
                    norm[(size_t) (t * hop + i)] += window[(size_t) i] * window[(size_t) i];
                }
            }
            for (int i = 0; i < chunk; ++i)
            {
                const int k = start + i;
                if (k < 0 || k >= n) continue;
                const int edge = chunk / 4, near_ = std::min (i, chunk - 1 - i);
                const float fade = near_ >= edge ? 1.0f : 0.001f + 0.999f * 0.5f * (1 - std::cos (juce::MathConstants<float>::pi * (float) near_ / (float) edge));
                const float v = sum[(size_t) (i + pad)] / std::max (1e-6f, norm[(size_t) (i + pad)]) * 1.01f;      // what its makers measured it to lose
                out.getWritePointer (c)[k] += v * fade;
                if (c == 0) weight[(size_t) k] += fade;
            }
        }
    }
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i) out.getWritePointer (c)[i] /= std::max (1e-4f, weight[(size_t) i]);
    return out;
}

float medianOf (float* v, int n)
{
    std::nth_element (v, v + n / 2, v + n);
    return v[n / 2];
}
}

// What is struck is a short, broad line in the picture of the sound; what is held is a long, thin one.
void splitInstrumental (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& drums, juce::AudioBuffer<float>& bass, juce::AudioBuffer<float>& other,
                        const std::function<bool (float)>& progress)
{
    constexpr int order = 12, N = 1 << order, hop = N / 4, bins = N / 2 + 1, kTime = 17, kFreq = 17;
    const int n = in.getNumSamples(), frames = n / hop + 5;
    drums.setSize (2, n);
    bass.setSize (2, n);
    other.setSize (2, n);
    drums.clear();
    bass.clear();
    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) N), data ((size_t) N * 2);
    for (int i = 0; i < N; ++i) window[(size_t) i] = std::sqrt (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) N));
    // magnitudes of both sides together, kept for as many frames as the median needs; spectra too
    struct Frame
    {
        std::vector<float> spec[2], mag;
    };
    std::vector<Frame> ring ((size_t) kTime);
    for (auto& f : ring)
    {
        for (auto& s : f.spec) s.assign ((size_t) N * 2, 0);
        f.mag.assign ((size_t) bins, 0);
    }
    const auto load = [&] (int t, Frame& f)
    {
        for (int c = 0; c < 2; ++c)
        {
            auto& s = f.spec[c];
            std::fill (s.begin(), s.end(), 0.0f);
            for (int i = 0; i < N; ++i)
            {
                const int k = (t - 3) * hop + i;
                if (k >= 0 && k < n) s[(size_t) i] = in.getReadPointer (c)[k] * window[(size_t) i];
            }
            fft.performRealOnlyForwardTransform (s.data());
        }
        for (int b = 0; b < bins; ++b)
        {
            float e = 0;
            for (auto& s : f.spec) e += s[(size_t) b * 2] * s[(size_t) b * 2] + s[(size_t) b * 2 + 1] * s[(size_t) b * 2 + 1];
            f.mag[(size_t) b] = std::sqrt (e);
        }
    };
    const auto bin = [&] (double hz) { return hz * N / kStemRate; };
    const int half = kTime / 2;
    for (int t = 0; t < half; ++t) load (t, ring[(size_t) (t % kTime)]);
    std::vector<float> held ((size_t) bins), struck ((size_t) bins), tmp ((size_t) std::max (kTime, kFreq)), low ((size_t) bins);
    // bass: below about 200 Hz, letting go gradually
    for (int b = 0; b < bins; ++b) low[(size_t) b] = (float) juce::jlimit (0.0, 1.0, (bin (260) - b) / (bin (260) - bin (150)));
    for (int t = 0; t < frames; ++t)
    {
        if (t % 64 == 0 && progress && ! progress ((float) t / (float) frames)) return;
        load (t + half, ring[(size_t) ((t + half) % kTime)]);
        const auto& now = ring[(size_t) (t % kTime)];
        for (int b = 0; b < bins; ++b)
        {
            for (int k = 0; k < kTime; ++k) tmp[(size_t) k] = ring[(size_t) k].mag[(size_t) b];
            held[(size_t) b] = medianOf (tmp.data(), kTime);
            // broader towards the top, where there is more room between notes
            int count = 0;
            for (int k = std::max (0, b - kFreq / 2); k <= std::min (bins - 1, b + kFreq / 2); ++k) tmp[(size_t) count++] = now.mag[(size_t) k];
            struck[(size_t) b] = medianOf (tmp.data(), count);
        }
        for (int c = 0; c < 2; ++c)
        {
            for (int part = 0; part < 2; ++part)
            {
                std::fill (data.begin(), data.end(), 0.0f);
                for (int b = 0; b < bins; ++b)
                {
                    const float h = held[(size_t) b] * held[(size_t) b], s = struck[(size_t) b] * struck[(size_t) b] * 1.2f;
                    const float drum = s / (s + h + 1e-12f);
                    const float m = part == 0 ? drum : (1 - drum) * low[(size_t) b];
                    data[(size_t) b * 2] = now.spec[c][(size_t) b * 2] * m;
                    data[(size_t) b * 2 + 1] = now.spec[c][(size_t) b * 2 + 1] * m;
                }
                fft.performRealOnlyInverseTransform (data.data());
                auto* out = (part == 0 ? drums : bass).getWritePointer (c);
                for (int i = 0; i < N; ++i)
                {
                    const int k = (t - 3) * hop + i;
                    if (k >= 0 && k < n) out[k] += data[(size_t) i] * window[(size_t) i] * 0.5f;
                }
            }
        }
    }
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i) other.setSample (c, i, in.getSample (c, i) - drums.getSample (c, i) - bass.getSample (c, i));
}

Separated separate (const juce::AudioBuffer<float>& in, double rate, const SeparateOptions& o)
{
    Separated r;
    if (in.getNumSamples() < 2048 || in.getNumChannels() < 1 || ! (rate > 4000))
    {
        r.error = "There is too little of it to take apart";
        return r;
    }
    const auto tell = [&] (float p, const char* what)
    {
        if (o.progress && ! o.progress (p, what)) throw Stopped();
    };
    try
    {
        tell (0, "Starting");
        juce::AudioBuffer<float> both (2, in.getNumSamples());
        for (int c = 0; c < 2; ++c)
        {
            both.copyFrom (c, 0, in, std::min (c, in.getNumChannels() - 1), 0, in.getNumSamples());
            auto* d = both.getWritePointer (c);
            for (int i = 0; i < both.getNumSamples(); ++i)
                if (! std::isfinite (d[i])) d[i] = 0;
        }
        const auto mix = rate == kStemRate ? both : resampleAudio (both, rate / kStemRate, (int) ((double) both.getNumSamples() * kStemRate / rate));
        const bool network = o.four && o.fourModel.existsAsFile();
        const float share = network ? 0.45f : o.four ? 0.85f : 1.0f;
        if (! o.model.existsAsFile())
        {
            r.error = "The voice network is missing from Loopblade's Models folder";
            return r;
        }
        const StemNetThread thread;
        {
            tell (0.01f, "Loading the network");
            VoiceNet net (o.model, o.useGpu);
            r.engine = net.onGpu ? "graphics card" : "processor";
            r.instrumental = withoutVoices (net, mix, [&] (float p) { tell (0.03f + p * (share - 0.03f), "Taking the vocals out"); });
        }
        auto& vocals = r.stems[(size_t) Stem::vocals];
        vocals.makeCopyOf (mix);
        for (int c = 0; c < 2; ++c) vocals.addFrom (c, 0, r.instrumental, c, 0, mix.getNumSamples(), -1.0f);
        if (network)
        {
            tell (share, "Loading the four-stem network");
            VoiceNet net (o.fourModel, o.useGpu, { 1, 2, kFourSegment }, (size_t) 4 * 2 * kFourSegment);
            // way 0: of the music without its voices; 1: of the whole; 2: of the whole, and its own voices; 3: of the whole, and both sets of voices
            auto four = takeApart (net, o.way == 0 ? r.instrumental : mix, [&] (float p) { tell (share + p * (0.99f - share), "Drums, bass and the rest"); });
            r.engine = net.onGpu ? "graphics card" : "processor";
            if (o.way == 2) vocals.makeCopyOf (four[3]);
            if (o.way == 3)
            {
                vocals.applyGain (0.5f);
                for (int c = 0; c < 2; ++c) vocals.addFrom (c, 0, four[3], c, 0, mix.getNumSamples(), 0.5f);
            }
            if (o.way >= 2)
                for (int c = 0; c < 2; ++c)
                {
                    r.instrumental.copyFrom (c, 0, mix, c, 0, mix.getNumSamples());
                    r.instrumental.addFrom (c, 0, vocals, c, 0, mix.getNumSamples(), -1.0f);
                }
            r.stems[(size_t) Stem::drums] = std::move (four[0]);
            r.stems[(size_t) Stem::bass] = std::move (four[1]);
            // the rest is what is left, so that nothing is lost and the four are the song again
            auto& rest = r.stems[(size_t) Stem::other];
            rest.makeCopyOf (mix);
            for (auto s : { Stem::vocals, Stem::drums, Stem::bass })
                for (int c = 0; c < 2; ++c) rest.addFrom (c, 0, r.stems[(size_t) s], c, 0, mix.getNumSamples(), -1.0f);
        }
        else if (o.four)
            splitInstrumental (r.instrumental, r.stems[(size_t) Stem::drums], r.stems[(size_t) Stem::bass], r.stems[(size_t) Stem::other],
                               [&] (float p)
                               {
                                   tell (share + p * (1 - share), "Drums and bass");
                                   return true;
                               });
        tell (1, "Done");
    }
    catch (const Stopped&)
    {
        r.error = "Stopped";
    }
    catch (const StemNetError& e)
    {
        r.error = e.text;
    }
    catch (const std::exception& e)
    {
        r.error = e.what();
    }
    return r;
}
}
