// One song after another, mixed: heard live on the decks, or made into a file. The same hands do both.
#pragma once
#include "Engine/Decks.h"
#include <functional>

namespace lb
{
struct MixSong
{
    juce::String path;
    double bpm = 0, first = 0, seconds = 0;
    double in = 0, out = 0;      // seconds: where it begins, and where the next one comes in
    int beats = 0;               // how long that takes
};
void planSong (MixSong&, int beats);                         // from its tempo, first beat and length
bool canBeat (double bpm, double other, double& tempo);      // the tempo that makes it meet the other, if that is not too far

class AutoMix
{
public:
    AutoMix (Decks&, std::vector<MixSong>, int beats);
    std::function<void (int deck, int song)> load;                 // begins to
    std::function<bool (int deck, int song, MixSong&)> ready;      // has; fills in what is known about it
    std::function<bool (int deck, int song)> failed;               // will not come: it is left out
    bool step (double seconds);                                    // often; false: it is over
    void stop();                                                   // the decks stay as they are, with their knobs put back
    int song() const { return cur; }
    int following() const { return next; }
    int songs() const { return (int) list.size(); }
    bool mixing() const { return state == State::mixing; }
    const std::vector<MixSong>& all() const { return list; }

private:
    enum class State
    {
        waiting,
        playing,
        mixing,
        over
    };
    void begin (int deck, int song, bool match);
    void reset (int deck);
    Decks& decks;
    std::vector<MixSong> list;
    const int beats;
    State state = State::waiting;
    int cur = 0, next = 1, asked[kDecks] { -1, -1 }, deckNow = 0, settle = 0;
    double mixFrom = 0, mixLength = 1;
    bool matched = false, has[kDecks] {};
};

struct MixDone
{
    juce::String problem;
    double seconds = 0;
    std::vector<std::pair<double, juce::String>> starts;      // when, and which song
    int skipped = 0;
};
MixDone renderMix (const std::vector<MixSong>&, int beats, const juce::File& wav, std::atomic<float>& progress, const std::atomic<bool>& stop, double rate = 44100);
}
