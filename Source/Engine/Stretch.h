// Plays an audio clip at any tempo and pitch. WSOLA: overlapping grains, each slid to match the one before it.
#pragma once
#include "Core/Model.h"
#include "Engine/Assets.h"
#include "Engine/Rt.h"

namespace lb
{
// What the audio thread needs to know of an audio clip.
struct AudioPlan
{
    AssetPtr asset;
    bool warp = true, tonal = false, reverse = false, complex = false;
    float gain = 1;
    double pitch = 1;            // read speed
    double loopBeats = 0;        // 0 = plays once
    double frameOffset = 0;      // unwarped clips: where reading starts, before the beat offset
    struct Marker
    {
        double beat, frame;
    };
    std::vector<Marker> markers;
    double frameAt (double beat, double bpm) const;
    // What of a streamed file is needed to play from one clip beat to another, as frames of the file.
    void span (double fromBeat, double toBeat, double bpm, juce::int64& first, juce::int64& last) const;
    static constexpr double kAheadSeconds = 2.5;
};

class Stretcher
{
public:
    static constexpr int kMaxHop = 1024;
    Stretcher();
    void start (const AudioPlan&);
    // adds n samples. beat is the local clip beat of the first, step the beats per sample
    void render (const AudioPlan&, float* l, float* r, int n, double beat, double step, double bpm, float gain, float gainStep, const float* fade = nullptr);

private:
    void nextGrain (const AudioPlan&, double wanted);
    static float read (const AudioAsset&, int ch, double pos, bool reverse);

    void planRestart (const AudioPlan&, double wanted, double slope);
    int hop = 512, at = 0, joint = 512, restartAt = -1;
    double restartFrame = 0, nominal = 0, advance = 1, guard = 1e18;      // guard: the next attack, not to be read before its time
    double grain = 0, previous = 0;
    bool fresh = true;
    double freePos = 0;      // unwarped
    bool freeStarted = false;

    // complex: a phase vocoder. Each hop, a frame is read where the song needs it and given the phase the sound would have
    // had there, so everything keeps its pitch and nothing repeats or jumps; peaks carry the bins around them (phase locking),
    // and the phases start again at each attack so hits stay sharp.
public:
    static constexpr int kN = 2048, kH = 512;

private:
    void renderSpectral (const AudioPlan&, float* l, float* r, int n, double beat, double step, double bpm, float level, float gainStep, const float* fade);
    void spectralFrame (const AudioPlan&, double centre);
    float acc[2][kN] {};
    float phase[2][kN / 2 + 1] {};
    float fftA[2 * kN] {}, fftB[2 * kN] {}, mag[kN / 2 + 1] {}, arg[kN / 2 + 1] {};
    int specAt = 0;
    bool specFresh = true, phaseFresh = true;
    double lastCentre = 0;
};

// A recording at one tempo made into a new one at another, the same pitch, for hearing a loop at the song's tempo before it
// is used. Not for the audio thread. Null for a streamed file, a tempo not known, or one longer than most seconds.
AssetPtr stretchedTo (const AssetPtr&, double fromBpm, double toBpm, double mostSeconds = 40);

// A stretcher that fades out what it was playing whenever it has to jump.
// It points into the plan; the engine keeps one plan more alive than it uses, so a fade can finish.
class ClipPlayer
{
public:
    static constexpr int kFade = 160;
    // plan may be null: whatever was playing fades out
    // fade: a gain for each sample, or null
    void render (const AudioPlan* plan, Id clip, float* l, float* r, int n, double beat, double step, double bpm, bool jumped, const float* fade = nullptr);
    Id playingClip() const { return playing; }
    void forget()
    {
        playing = 0;
        fading = 0;
    }
    bool isIdle() const { return playing == 0 && fading == 0; }

    // After a plan swap: find returns the same clip in the new plan, or null when it is gone.
    template <typename F>
    void rebind (F&& find)
    {
        fading = 0;
        if (playing == 0) return;
        if (const AudioPlan* p = find (playing))
            held = p;
        else
            beginFade (oldStep, oldBpm);
    }

private:
    void beginFade (double step, double bpm);
    Stretcher a, b;
    Id playing = 0;
    const AudioPlan* held = nullptr;
    const AudioPlan* heldOld = nullptr;
    double nextBeat = 0, oldBeat = 0, oldStep = 0, oldBpm = 120;
    int fading = 0, rising = 0;
    float level = 1, oldLevel = 1;      // where the clip's own fade had got to
};
}
