#pragma once
#include <array>
#include <atomic>
#include <random>
#include <vector>

// The chord synthesiser: sixteen sounds, a mono bass layer, a beat ducker and a tempo delay.
constexpr int kSounds = 16, kVoices = 28;
extern const char* const kSoundNames[kSounds];
extern const char* const kColorNames[kSounds];      // what the COLOR knob does on each sound
extern const char* const kWobbleNames[6];

struct SynthSettings
{
    int sound = 0;
    float cutoff = 0.62f, resonance = 0.15f, attack = 0.02f, release = 0.35f, color = 0.35f, bass = 0.5f, volume = 0.65f;
    bool synthOn = true;
    bool delayOn = false, duckOn = false;
    float delayTime = 0.5f, delayAmount = 0.4f, duckLength = 0.6f, duckDepth = 0.7f;
};

class Synth
{
public:
    void prepare (double sampleRate);
    void noteOn (int note, float velocity, bool bass);
    void noteOff (int note, bool bass);
    // overwrites left/right; beat is the musical position, used for anything locked to the tempo
    void render (float* left, float* right, int n, const SynthSettings&, double beat, double bpm);

    std::atomic<float> level { 0 };

private:
    struct Voice
    {
        int note = -1;
        bool held = false, bass = false, attacking = false;
        float env = 0, decay = 1, velocity = 0, pan = 0, time = 0;
        double phase[8] {};
        float l1 = 0, l2 = 0, r1 = 0, r2 = 0, formant[6] {};
        unsigned age = 0;
    };
    struct Shared;      // values every voice uses in one chunk
    void renderVoice (Voice&, float* left, float* right, int n, const Shared&);
    void renderBus (float* left, float* right, int n, const SynthSettings&, double beat, double bpm);

    std::array<Voice, kVoices> voices;
    std::minstd_rand random;
    unsigned ageCounter = 0;
    double rate = 44100;
    std::vector<float> delayL, delayR;
    int delayWrite = 0;
    float delaySamples = 10000, cutoffSmooth = 1000, volumeSmooth = 0.5f, duckSmooth = 1;
    float dcIn[2] {}, dcOut[2] {};
};
