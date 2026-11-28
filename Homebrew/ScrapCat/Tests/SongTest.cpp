// Checks tempo and key detection against tags. usage: SongTest list.tsv   (path, bpm, key)
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Source/SongAnalysis.h"
using namespace juce;

static int keyFromTag (String t, bool& minor)
{
    t = t.trim().trimCharactersAtStart ("0");
    if (t.isEmpty()) return -1;
    if (CharacterFunctions::isDigit (t[0]))      // Camelot: 8A = A minor, 8B = C major
    {
        const int n = t.getIntValue();
        if (n < 1 || n > 12) return -1;
        minor = t.endsWithIgnoreCase ("A");
        return (((minor ? 9 : 0) + (n - 8) * 7) % 12 + 12) % 12;
    }
    const String notes = "C D EF G A B";
    const int base = notes.indexOfChar (CharacterFunctions::toUpperCase (t[0]));
    if (base < 0) return -1;
    int k = base + (t[1] == '#' ? 1 : t[1] == 'b' ? -1 : 0);
    minor = t.containsChar ('m') && ! t.containsIgnoreCase ("maj");
    return (k + 12) % 12;
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    if (argc < 2) return 1;
    AudioFormatManager fm;
    fm.registerBasicFormats();
    StringArray lines;
    File (String (CharPointer_UTF8 (argv[1]))).readLines (lines);
    int n = 0, exact = 0, octave = 0, keys = 0, keyRight = 0, keyNear = 0;
    double worstTime = 0;
    for (auto& line : lines)
    {
        auto c = StringArray::fromTokens (line, "\t", "");
        if (c.size() < 2) continue;
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (File (c[0])));
        if (r == nullptr)
        {
            std::cout << "cannot open " << File (c[0]).getFileName() << std::endl;
            continue;
        }
        AudioBuffer<float> b (2, (int) jmin (r->lengthInSamples, (int64) (r->sampleRate * 600)));
        r->read (&b, 0, b.getNumSamples(), 0, true, true);
        if (r->numChannels == 1) b.copyFrom (1, 0, b, 0, 0, b.getNumSamples());
        song::Stereo s;
        s.l.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
        s.r.assign (b.getReadPointer (1), b.getReadPointer (1) + b.getNumSamples());
        const double t0 = Time::getMillisecondCounterHiRes();
        const auto info = song::analyse (s, r->sampleRate);
        const double ms = Time::getMillisecondCounterHiRes() - t0, want = c[1].getDoubleValue();
        worstTime = jmax (worstTime, ms);
        const double ratio = info.bpm / want;
        const bool ok = std::abs (ratio - 1) < 0.012, oct = ok || std::abs (ratio - 2) < 0.024 || std::abs (ratio - 0.5) < 0.006;
        bool minor = false;
        const int key = keyFromTag (c[2], minor);
        String kt;
        if (key >= 0)
        {
            ++keys;
            const bool right = key == info.key && minor == info.minor;
            const int relative = minor ? (key + 3) % 12 : (key + 9) % 12;
            const bool near =
                right || (info.key == relative && info.minor != minor) || (info.minor == minor && ((info.key - key + 12) % 12 == 7 || (info.key - key + 12) % 12 == 5));
            keyRight += right;
            keyNear += near;
            kt = String (right  ? " key ok"
                         : near ? " key near"
                                : " key no") +
                 " got " + String ((info.key - key + 12) % 12) + (info.minor ? "m" : "M") + (minor ? " vs m" : " vs M");
        }
        ++n;
        exact += ok;
        octave += oct;
        std::cout << (ok    ? "ok   "
                      : oct ? "half "
                            : "MISS ")
                  << String (info.bpm, 2) << " tag " << c[1] << (info.steady ? "" : " (drifting)") << " conf " << String (info.tempoConfidence, 2) << kt << "  " << (int) ms
                  << " ms  " << File (c[0]).getFileName().substring (0, 48) << std::endl;
    }
    std::cout << "tempo right " << exact << ", right or half/double " << octave << " of " << n << "; key right " << keyRight << ", right or neighbour " << keyNear << " of " << keys
              << "; slowest " << (int) worstTime << " ms" << std::endl;
    return 0;
}
