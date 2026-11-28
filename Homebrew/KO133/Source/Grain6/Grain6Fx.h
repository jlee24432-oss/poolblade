#pragma once
// GRAIN-6 multi-effect: 20 types, three CTRL knobs each (names follow the P-6 manual's MFX table).
#include "../Engine.h"

namespace g6
{
enum MfxType { fxLooper, fxChromPS, fxSyncDelay, fxFilterDrive, fxScatter, fxIsolator, fxResonator, fxStopper, fxSuperFilter,
               fxVinyl, fxCassette, fxLofi, fxReverb, fxChorus, fxFlanger, fxPhaser, fxTremolo, fxRingMod, fxCrusher, fxCompressor, kNumMfx };

const char* mfxName (int t);        // long name
const char* mfxShort (int t);       // 4-char 7-seg name
const char* mfxCtrl (int t, int k); // CTRL1..3 label

struct Mfx
{
    void prepare (double sr);
    void reset();
    // process in place; c1..c3 = CTRL knobs 0..1; on = effect engaged
    void process (float* L, float* R, int n, int type, float c1, float c2, float c3, bool on, double bpm);

    double sr = 44100;
    int lastType = -1;
    juce::AudioBuffer<float> buf;   // 4 s circular buffer
    int size = 0, w = 0;
    double rp = 0, phase = 0, t = 0, rate = 1, lfo = 0;
    int loopStart = 0, scatterSlot = 0;
    float mix = 0, env = 0, holdL = 0, holdR = 0, gainSm = 1;
    int hold = 0;
    p12::SVF fL, fR, f2L, f2R, f3L, f3R;
    float ap[2][6] {}, combL[6] {}, combR[6] {};
    juce::Random rnd;
    juce::Reverb reverb;
    juce::dsp::Compressor<float> comp;
    bool frozen = false;
};
} // namespace g6
