#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <vector>

// A copy of SCRAPCAT's rack. A six-slot effects rack. Every pattern owns one RackState; the Rack itself holds the audio state.
namespace rackfx
{
enum Type
{
    none,
    crush,
    lowRes,
    tube,
    fuzz,
    fold,      // grit
    ladder,
    highpass,
    vowel,      // filters
    phaser,
    flanger,
    chorus,
    ring,      // movement
    chopper,
    pump,
    squash,
    widen,      // dynamics and width
    echo,
    pingPong,
    room,
    hall,
    shimmer,      // space
    stutter,
    tapeStop,
    halfTime,
    reverse,
    vinyl,      // time
    kNumEffects
};

struct TypeInfo
{
    const char* name;
    const char* paramA;
    const char* paramB;
    int category;          // index into kCategories, 0 for none
    bool performance;      // meant to be held rather than left on
};

constexpr int kSlots = 6, kNumCategories = 7, kFieldsPerSlot = 7, kStripFields = 6;
constexpr int kRackFields = kSlots * kFieldsPerSlot + kStripFields, kNumRigs = 20;
extern const TypeInfo kInfo[kNumEffects];
extern const char* const kCategories[kNumCategories];
extern const char* const kRigNames[kNumRigs];

struct SlotState
{
    int type = none;
    float amount = 0.5f, a = 0.5f, b = 0.5f;
    bool on = true, linked = true;      // linked: follows the CORE dial
    int steps = 0;                      // 16 bits; zero means "always", otherwise only on those steps
};

struct RackState
{
    std::array<SlotState, kSlots> slot;
    float in = 0.5f, filter = 0.5f, width = 0.5f, tone = 0.5f, mix = 1.0f, out = 0.5f;

    float get (int field) const;      // flat access, for storage and editing
    void set (int field, float value);
    bool neutral() const;      // true when the rack cannot change the sound
};

RackState factoryRig (int index);
int findRig (const RackState&, int preferred);      // the factory rig with these effects, or -1

struct Clock
{
    double ppq = 0, bpm = 120;
    bool running = false;
    int step = -1;      // 0..15 within the bar, -1 when stopped
};

class Rack
{
public:
    Rack();
    ~Rack();
    void prepare (double sampleRate);
    void reset();
    // Processes in place. macro is the CORE dial (0..1, 0.5 neutral), held is a bit mask of trigger pads being held down.
    void process (float* left, float* right, int numSamples, const RackState&, float macro, bool enabled, int held, const Clock&);

    std::array<std::atomic<float>, kSlots> activity;      // 0..1, for the display

private:
    struct Unit;
    struct Strip;
    std::array<std::unique_ptr<Unit>, kSlots> units;
    std::unique_ptr<Strip> strip;
    double sampleRate = 44100;
    float enableGain = 0;
    bool idle = true;
};
}
