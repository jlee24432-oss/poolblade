// Motion: automation made for you. Shapes in time with the song for any one control, whole musical moves (a build, a
// drop, a wobble...) over every control of a track that fits, and morphs from one sound of a device to another.
// Everything here is worked out on the message thread and becomes ordinary automation clips: what plays it is the same
// sample-accurate automation as always, and each move is one step to undo.
#pragma once
#include "Core/Model.h"

namespace lb::motion
{
// What a control does, read from its name (and the device it is on).
enum class Role
{
    other,
    brightness,      // cutoff, tone, filter frequency, EQ bands
    resonance,
    space,           // reverb and delay amounts, room size, sends
    dirt,            // drive, distortion, crush, fold
    width,           // width, spread, detune, unison
    level,           // volume, gain, output: only ever turned down
    pitch,
    rate,            // speeds of LFOs and effects
    envelope,        // attack, decay, sustain, release
    pan,
    feedback,
    timbre,          // wavetable position, morph, warp, formant, shape
    macro,
    count
};
Role roleOf (const juce::String& param, const juce::String& device = {});
const char* roleName (Role);
// Switches, programs, modes, MIDI channels, bypass: never moved by Motion.
bool unsafe (const juce::String& param);

enum class Shape
{
    rise,
    fall,
    swell,       // up and back down
    sine,
    triangle,
    sawUp,
    sawDown,
    square,
    steps,       // a new random value each step, held
    drift,       // a slow, smooth random walk
    gate,        // on and off in a Euclidean rhythm
    pump,        // ducks on each beat and comes back, as a side-chain does
    bounce,      // swings and settles
    count
};
const char* shapeName (Shape);

struct Settings
{
    Shape shape = Shape::sine;
    Tick from = 0, to = kPpq * 16;      // song ticks
    Tick rate = kPpq;                   // one cycle, step or beat
    float centre = 0.5f;                // where the control stands
    float depth = 0.3f;                 // how far it moves, of the whole range
    float curve = 0;                    // -1..1: how ramps and edges bend
    float phase = 0;                    // 0..1 of a cycle
    bool grow = false;                  // from nothing to the whole depth across the span
    bool speedUp = false;               // up to four times as fast by the end
    int pulses = 3, stepsPerCycle = 8;  // gate: so many hits spread over so many steps
    juce::uint32 seed = 1;
};
// The points of a shape, in song ticks from from to to, every value within 0..1. At most a few thousand.
std::vector<Point> shape (const Settings&);
// Euclidean rhythm: pulses spread as evenly as they go over steps.
std::vector<bool> euclid (int pulses, int steps);

// A control Motion may move.
struct Control
{
    Target target;
    juce::String name, device;
    float value = 0.5f;      // where it stands now, 0..1
    Role role = Role::other;
};
Control control (const Target&, const juce::String& name, const juce::String& device, float value);

// One control's automation over a span.
struct Move
{
    Target target;
    juce::String name;
    std::vector<Point> points;      // song ticks
    float after = 0.5f;             // where it is left after the span: where it stood, or where a morph ends
};

enum class Gesture
{
    build,      // filters open, space and resonance rise, the sound narrows: up to the drop
    drop,       // everything wide, open and dirty at once
    wobble,     // the filter swings in time
    pump,       // ducks on every beat
    evolve,     // slow, separate drifts: a pad that never stands still
    glitch,     // stepped jumps and chopped gates
    tension,    // an LFO that grows and speeds up, resonance and drive rising
    openUp,
    darken,
    count
};
const char* gestureName (Gesture);
const char* gestureBlurb (Gesture);
// The moves of a gesture over the controls given, from from to to. amount 0..1 scales every depth. beat is a beat in ticks.
std::vector<Move> gesture (Gesture, const std::vector<Control>&, Tick from, Tick to, float amount, juce::uint32 seed);
// A gesture would move this control.
bool moves (Gesture, Role);

// Sound design between two states of a device: a new value for each control, as far as amount (0..1) lets it wander,
// most for tone and timbre, least for pitch, never for level.
std::vector<float> mutate (const std::vector<Control>&, float amount, juce::uint32 seed);
// From a to b over the span, each control that differs.
std::vector<Move> morph (const std::vector<Control>&, const std::vector<float>& a, const std::vector<float>& b, Tick from, Tick to, float curve);

// Into the song: when an automation clip of the control covers the span, its points there are replaced; otherwise a clip
// of the span is made on the control's own Motion lane (made when there is none). After the span the control goes back to
// where it stood. Tempo and clip gain are not moved.
void place (Project&, const Move&, Tick from, Tick to);
}
