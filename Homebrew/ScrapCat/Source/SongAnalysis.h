#pragma once
#include <atomic>
#include <string>
#include <vector>

// Finds the beat, the key and the parts of a song worth sampling. Pure maths: no files, no threads, no JUCE.
namespace song
{
enum Part
{
    drums,
    bass,
    other,
    vocals,
    mix,
    kParts
};      // matches StemNet's order, plus the whole song
extern const char* const kPartNames[kParts];

struct Stereo
{
    std::vector<float> l, r;
    int size() const { return (int) l.size(); }
};

struct Info
{
    double bpm = 0;
    std::vector<double> beats;      // seconds; beats[0] starts a bar
    int key = 0;                    // 0 = C
    bool minor = true;
    double tempoConfidence = 0, keyConfidence = 0;
    bool steady = true;      // one constant tempo throughout
};

struct Sample
{
    int part = mix;
    int beat = 0, beats = 8;      // position on the beat grid
    bool loop = true;
    float score = 0;
    std::string label;
};

constexpr int kPads = 16;
Info analyse (const Stereo&, double rate, const std::atomic<bool>* cancel = nullptr);

// Candidates per pad row, best first. parts[] are the separated stems; parts[mix] is always the full song.
struct Candidates
{
    std::vector<Sample> row[kParts];
};
Candidates findSamples (const Info&, const Stereo (&parts)[kParts], double rate, bool separated);

// Deals 16 pads: four vocals, four drums, four music, two basses, one hook and one hit.
std::vector<Sample> dealPads (const Candidates&);
}
