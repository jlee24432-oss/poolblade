#include "Engine/AutoMix.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace lb
{
namespace
{
constexpr float kFader = 0.8f, kRange = 0.16f;
}

void planSong (MixSong& s, int beats)
{
    s.in = 0;
    s.beats = juce::jlimit (8, 128, beats);
    if (s.bpm <= 0)
    {
        // no beat to go by: the last eight seconds fade
        s.beats = 0;
        s.out = std::max (s.seconds * 0.5, s.seconds - 8);
        return;
    }
    const double beat = 60 / s.bpm, bar = beat * 4;
    s.in = std::fmod (std::max (0.0, s.first), bar);
    const double usable = s.seconds - 0.2 - s.in;
    while (s.beats > 8 && usable < s.beats * beat * 3) s.beats /= 2;
    int at = (int) std::floor (usable / bar) - s.beats / 4;
    // at the beginning of eight bars, where songs change
    if (at >= 32) at -= at % 8;
    s.out = s.in + std::max (0, at) * bar;
}

bool canBeat (double bpm, double other, double& tempo)
{
    if (bpm <= 0 || other <= 0) return false;
    tempo = other / bpm;
    if (tempo > 1.5) tempo /= 2;
    if (tempo < 0.67) tempo *= 2;
    return std::abs (tempo - 1) <= 0.1;
}

AutoMix::AutoMix (Decks& d, std::vector<MixSong> s, int b) : decks (d), list (std::move (s)), beats (b)
{
    decks.crossfader = 0.5f;
    for (int i = 0; i < kDecks; ++i)
    {
        reset (i);
        if (decks.view[i].playing) decks.send (i, DeckAct::playOn, 0);
    }
}

void AutoMix::reset (int d)
{
    auto& s = decks.deck[d];
    s.low = s.mid = s.high = s.filter = s.trim = 0.5f;
    s.fader = kFader;
    s.shift = 0;
}

void AutoMix::begin (int d, int song, bool match)
{
    auto& s = decks.deck[d];
    reset (d);
    s.range = kRange;
    s.tempo = 0;
    s.keyLock = true;
    double tempo = 1;
    matched = match && canBeat (list[(size_t) song].bpm, decks.bpmNow (1 - d), tempo);
    if (decks.view[d].synced != matched) decks.send (d, DeckAct::sync);
    if (matched) s.tempo = (float) ((tempo - 1) / kRange);
    decks.send (d, DeckAct::seek, list[(size_t) song].in);
    decks.send (d, DeckAct::playOn, 1);
    settle = 4;
}

void AutoMix::stop()
{
    if (state == State::mixing)
    {
        decks.send (deckNow, DeckAct::playOn, 0);
        reset (deckNow);
        reset (1 - deckNow);
    }
    state = State::over;
}

bool AutoMix::step (double dt)
{
    if (settle > 0) --settle;
    const auto ask = [&] (int d, int song)
    {
        if (asked[d] == song) return;
        asked[d] = song;
        has[d] = false;
        load (d, song);
    };
    const auto come = [&] (int d, int song)
    {
        if (asked[d] == song && ! has[d])
        {
            has[d] = ready (d, song, list[(size_t) song]);
            if (has[d]) planSong (list[(size_t) song], beats);
        }
        return asked[d] == song && has[d];
    };
    const int n = (int) list.size();
    if (state == State::over) return false;
    if (state == State::waiting)
    {
        if (cur >= n)
        {
            state = State::over;
            return false;
        }
        ask (deckNow, cur);
        if (come (deckNow, cur))
        {
            begin (deckNow, cur, false);
            next = cur + 1;
            state = State::playing;
        }
        else if (failed (deckNow, cur))
            ++cur;
        return true;
    }
    const int other = 1 - deckNow;
    const auto& v = decks.view[deckNow];
    const auto& now = list[(size_t) cur];
    const bool ended = settle == 0 && (! v.playing || v.position >= now.seconds - 0.03);
    if (state == State::playing)
    {
        // back to its own tempo, slower than anyone hears
        if (! v.synced)
        {
            auto& t = decks.deck[deckNow].tempo;
            const float by = (float) (0.0015 / kRange * dt), x = t;
            t = std::abs (x) <= by ? 0.0f : x - std::copysign (by, x);
        }
        bool have = false;
        if (next < n && settle == 0)
        {
            ask (other, next);
            have = come (other, next);
            if (! have && failed (other, next))
            {
                ++next;
                return true;
            }
        }
        if (have && ended)
        {
            deckNow = other;
            cur = next++;
            begin (deckNow, cur, false);
        }
        else if (have && v.position >= now.out)
        {
            begin (other, next, true);
            decks.deck[other].fader = 0;
            decks.deck[other].low = matched ? 0.0f : 0.5f;
            mixFrom = v.position;
            const double length = now.beats > 0 && matched ? now.beats * 60 / now.bpm : 8;
            mixLength = std::max (0.5, std::min (length, now.seconds - 0.1 - mixFrom));
            state = State::mixing;
        }
        else if (ended && next >= n)
        {
            state = State::over;
            return false;
        }
        return true;
    }
    // both are heard
    const double p = ended ? 1.0 : juce::jlimit (0.0, 1.0, (v.position - mixFrom) / mixLength);
    const auto half = juce::MathConstants<double>::halfPi;
    decks.deck[other].fader = kFader * (float) std::sqrt (std::sin (std::min (1.0, p * 1.6) * half));
    decks.deck[deckNow].fader = kFader * (float) std::sqrt (std::max (0.0, std::cos (std::max (0.0, (p - 0.375) / 0.625) * half)));
    if (matched)
    {
        // one bass at a time: they change places in the middle
        const auto x = (float) juce::jlimit (0.0, 1.0, (p - 0.47) / 0.06);
        decks.deck[other].low = 0.5f * x;
        decks.deck[deckNow].low = 0.5f * (1 - x);
    }
    if (p >= 1)
    {
        decks.send (deckNow, DeckAct::playOn, 0);
        if (matched)      // it goes on by itself at the tempo it has
        {
            decks.deck[other].tempo = (float) juce::jlimit (-1.0, 1.0, (decks.view[other].tempo - 1) / kRange);
            decks.send (other, DeckAct::sync);
        }
        decks.deck[other].fader = kFader;
        decks.deck[other].low = 0.5f;
        decks.deck[deckNow].fader = 0;
        deckNow = other;
        cur = next++;
        state = State::playing;
        settle = 4;
    }
    return true;
}

MixDone renderMix (const std::vector<MixSong>& songs, int beats, const juce::File& wav, std::atomic<float>& progress, const std::atomic<bool>& stop, double rate)
{
    MixDone done;
    progress = 0;
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    auto decks = std::make_unique<Decks>();
    decks->prepare (rate);
    AutoMix mix (*decks, songs, beats);
    std::vector<char> bad (songs.size(), 0);
    mix.load = [&] (int d, int i)
    {
        const auto a = AssetPool::decode (fm, juce::File (songs[(size_t) i].path), rate, (juce::int64) (rate * 60 * 30));
        if (a == nullptr || a->stream || a->audio.getNumSamples() < rate)
        {
            bad[(size_t) i] = 1;
            ++done.skipped;
            return;
        }
        auto g = BeatGrid { songs[(size_t) i].bpm, songs[(size_t) i].first };
        if (g.bpm <= 0) g = findGrid (*a);
        auto t = std::make_unique<DeckTrack> (a);
        t->bpm = g.bpm;
        t->first = g.first;
        decks->load (d, std::move (t));
    };
    mix.ready = [&] (int d, int i, MixSong& s)
    {
        if (bad[(size_t) i] != 0 || decks->track (d) == nullptr) return false;
        s.bpm = decks->track (d)->bpm;
        s.first = decks->track (d)->first;
        s.seconds = decks->track (d)->seconds();
        return true;
    };
    mix.failed = [&] (int, int i) { return bad[(size_t) i] != 0; };
    auto stream = std::make_unique<juce::FileOutputStream> (wav);
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatWriter> w;
    if (stream->openedOk() && stream->setPosition (0) && stream->truncate().wasOk()) w.reset (format.createWriterFor (stream.get(), rate, 2, 24, {}, 0));
    if (w == nullptr)
    {
        done.problem = "The file could not be written";
        return done;
    }
    stream.release();
    constexpr int kBlock = 256;
    juce::AudioBuffer<float> out (2, kBlock);
    juce::int64 frames = 0;
    int last = -1, after = 0;
    const auto most = (juce::int64) (rate * 3600 * 12);
    while (frames < most)
    {
        if (stop)
        {
            done.problem = "Stopped";
            break;
        }
        const bool on = mix.step (kBlock / rate);
        if (! on && ++after > 60) break;
        out.clear();
        decks->process (out.getArrayOfWritePointers(), 2, kBlock);
        if (frames == 0 && on && ! decks->anyPlaying()) continue;      // the first is not in yet
        const int heard = mix.mixing() ? mix.following() : mix.song();
        if (on && heard > last && heard < (int) songs.size())
        {
            last = heard;
            done.starts.push_back ({ (double) frames / rate, songs[(size_t) last].path });
        }
        if (! w->writeFromAudioSampleBuffer (out, 0, kBlock))
        {
            done.problem = "The disk is full, or went away";
            break;
        }
        frames += kBlock;
        if ((frames / kBlock) % 64 == 0)
        {
            decks->collect();
            progress = (float) juce::jlimit (0.0, 1.0, (mix.song() + 0.5) / (double) std::max<size_t> (1, songs.size()));
        }
    }
    w.reset();
    done.seconds = (double) frames / rate;
    if (done.problem.isEmpty() && done.starts.empty()) done.problem = "None of the songs could be read";
    if (done.problem.isNotEmpty()) wav.deleteFile();      // the one just begun
    progress = 1;
    return done;
}
}
