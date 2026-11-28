#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <vector>

// Plays up to sixteen pieces of a song in time with the host, whatever tempo either one runs at.
namespace smp
{
constexpr int kPads = 16;

struct Clip
{
    std::vector<float> l, r;      // at 44.1 kHz; may run past the loop end so stretching can look ahead
    int length = 0;               // samples that belong to the clip
    double beats = 4;             // how many beats those samples last
    int group = 0;                // clips in one group cut each other off; -1 never cuts
};

struct Bank
{
    std::array<std::shared_ptr<const Clip>, kPads> clip;
};

struct PadSettings
{
    float gain = 0.75f;      // 0.75 is unity
    int semitones = 0;
    bool loop = true;      // pressing the pad toggles a loop; otherwise it plays once
};

struct Clock
{
    double ppq = 0, bpm = 120;
    bool running = false;
};

class Player
{
public:
    Player();
    ~Player();
    void prepare (double sampleRate);

    // message thread
    void setBank (std::unique_ptr<Bank>);
    void collectGarbage();
    void requestStop() { stopRequested = true; }

    // audio thread
    void trigger (int pad, float velocity, bool loopUntilStopped);
    void launch (int pad, float velocity);      // loops wait for the next bar while the transport runs
    void release (int pad);
    void stopAll();
    void process (float* left, float* right, int numSamples, const Clock&, const std::array<PadSettings, kPads>&, int transpose, float unfold, float gain);

    std::array<std::atomic<float>, kPads> level, position;      // for the display; position is -1 when silent
    std::array<std::atomic<bool>, kPads> waiting;

private:
    struct Voice;
    void startVoice (int pad, float velocity, bool loop, bool launched);
    std::array<std::unique_ptr<Voice>, kPads> voices;
    std::array<bool, kPads> pending {};
    std::array<float, kPads> pendingVelocity {};
    std::atomic<bool> stopRequested { false };
    std::atomic<Bank*> incoming { nullptr }, outgoing { nullptr };
    std::unique_ptr<Bank> bank;
    double sampleRate = 44100;
    bool wasRunning = false;
    unsigned seed = 1;
};
}
