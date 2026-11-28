// Scores the stem engine against MUSDB7's true stems (test only). usage: StemTest model.bin wavFolder count [firstName]
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Source/StemNet.h"
using namespace juce;
int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    if (argc < 4) return 1;
    StemNet net;
    std::string err;
    std::cout << "avx2 " << StemNet::supported() << std::endl;
    const double t0 = Time::getMillisecondCounterHiRes();
    if (! net.load (argv[1], err))
    {
        std::cout << err << std::endl;
        return 1;
    }
    std::cout << "load " << (int) (Time::getMillisecondCounterHiRes() - t0) << " ms" << std::endl;
    AudioFormatManager fm;
    fm.registerBasicFormats();
    auto rd = [&] (const File& f, AudioBuffer<float>& b)
    {
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
        if (! r) return false;
        b.setSize (2, (int) r->lengthInSamples);
        r->read (&b, 0, b.getNumSamples(), 0, true, true);
        if (r->numChannels == 1) b.copyFrom (1, 0, b, 0, 0, b.getNumSamples());
        return true;
    };
    auto mixes = File (argv[2]).findChildFiles (File::findFiles, false, "*_T__s0.wav");
    mixes.sort();
    const int want = String (argv[3]).getIntValue();
    double sum[4] {}, base[4] {};
    int cnt[4] {}, n = 0;
    std::vector<double> all[4];
    for (auto& f : mixes)
    {
        if (n++ >= want) break;
        AudioBuffer<float> m;
        if (! rd (f, m)) continue;
        std::vector<float> out[8];
        const double a = Time::getMillisecondCounterHiRes();
        if (! net.separate (m.getReadPointer (0), m.getReadPointer (1), m.getNumSamples(), out, SystemStats::getNumPhysicalCpus(), [] (float) { return true; })) return 1;
        const double ms = Time::getMillisecondCounterHiRes() - a;
        String line = f.getFileNameWithoutExtension() + " " + String (m.getNumSamples() / 44100.0, 1) + " s in " + String (ms / 1000, 2) + " s  SDR";
        const char* nm[4] = { "drums", "bass", "other", "vocals" };
        const int file[4] = { 1, 2, 3, 4 };
        for (int s = 0; s < 4; ++s)
        {
            AudioBuffer<float> t;
            if (! rd (f.getSiblingFile (f.getFileName().replace ("__s0", "__s" + String (file[s]))), t)) continue;
            double sig = 1e-9, e = 1e-9, e0 = 1e-9;
            const int N = jmin (t.getNumSamples(), m.getNumSamples());
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < N; ++i)
                {
                    const double x = t.getSample (c, i), y = out[s * 2 + c][(size_t) i];
                    sig += x * x;
                    e += (x - y) * (x - y);
                    e0 += (x - m.getSample (c, i)) * (x - m.getSample (c, i));
                }
            if (sig / N < 1e-5)
            {
                line << "  " << nm[s] << " (silent)";
                continue;
            }
            const double d = 10 * std::log10 (sig / e);
            line << "  " << nm[s] << " " << String (d, 1);
            sum[s] += d;
            base[s] += 10 * std::log10 (sig / e0);
            ++cnt[s];
            all[s].push_back (d);
        }
        std::cout << line << std::endl;
    }
    for (int s = 0; s < 4; ++s)
        if (cnt[s])
        {
            std::sort (all[s].begin(), all[s].end());
            std::cout << "stem " << s << " mean SDR " << String (sum[s] / cnt[s], 2) << " dB, median " << String (all[s][all[s].size() / 2], 2) << " (unseparated mix scores "
                      << String (base[s] / cnt[s], 2) << ") over " << cnt[s] << std::endl;
        }
    return 0;
}
