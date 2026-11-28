#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <memory>
#include <vector>

namespace p12
{
constexpr int kGroups = 4, kPads = 12, kVoices = 32;
constexpr int kPatterns = 99, kScenes = 99, kSongMax = 99, kProjects = 9, kMaxBars = 99;
constexpr int kTPQ = 96, kTicksPer16 = 24, kTicksPerBar = 384;
constexpr int kPage1 = 12;   // params printed on the panel (one per pad)
constexpr int kParams = 24;  // + 12 on the second EDIT page

// Page 1 (panel labels): 7 LEVEL 8 PITCH 9 TIME / 4 LPF 5 HPF 6 FX / 1 ATK 2 REL 3 PAN / . TUNE 0 VEL ENTER MOD
// Page 2 (SHIFT+SOUND = EDIT): 7 MODE 8 LOOP LEN 9 SLIDE / 4 START 5 END 6 MIDI CH / 1 SC SEND 2 SC DUCK 3 INS AMT
//                              . F.ENV AMT 0 F.ENV DECAY ENTER INSERT FX
enum Param { pLevel, pPitch, pTime, pLpf, pHpf, pSend, pAtk, pRel, pPan, pTune, pVel, pMod,
             pMode, pLoopLen, pSlide, pStart, pEnd, pMidiCh, pScSend, pScDuck,
             pFEnvAmt, pFEnvDec, pInsType, pInsAmt };
enum InsertType { insOff = 0, insDrive, insCrush, insRing, kInsertTypes };
enum PlayMode { modeOneShot = 0, modeKey = 1, modeLoop = 2 };

const char* paramName (int p);
float paramDefault (int p);
float paramMin (int p);
float paramMax (int p);
bool paramIsStepped (int p);
juce::String formatParam (int p, float v);

// Pads are indexed in MIDI order: 0='.', 1='0', 2=ENTER, 3='1' ... 11='9'
inline int padAtGrid (int row, int col) { return (3 - row) * 3 + col; }
const char* padLabel (int pad);
int paramForPad (int pad, int page);   // -1 if the pad has no param on that page
int padDigit (int pad);                // '1'..'9' -> 1..9, '0' -> 0, others -> -1

struct Sample
{
    juce::AudioBuffer<float> buf;
    double rate = 44100.0;
    juce::String name;
    juce::String path; // empty = built-in
    std::vector<float> peaks; // 256 display peaks
    void computePeaks();
};
using SamplePtr = std::shared_ptr<const Sample>;

namespace kit
{
    SamplePtr get (int group, int pad); // cached built-in sound
    SamplePtr makeBuiltin (int group, int pad);
}

SamplePtr loadSampleFile (const juce::File& f);
std::vector<int> detectOnsets (const Sample& s, int maxSlices);

struct SVF
{
    float ic1 = 0, ic2 = 0;
    void reset() { ic1 = ic2 = 0; }
    inline void process (float x, float g, float k, float& lp, float& bp, float& hp) noexcept
    {
        const float a1 = 1.0f / (1.0f + g * (g + k));
        const float a2 = g * a1;
        const float a3 = g * a2;
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        lp = v2; bp = v1; hp = x - k * v1 - v2;
    }
};

inline float svfG (float fc, double sr)
{
    fc = juce::jlimit (10.0f, (float) (sr * 0.45), fc);
    return (float) std::tan (juce::MathConstants<double>::pi * fc / sr);
}

struct VoiceParams
{
    float p[kParams];
    float vel = 1.0f;
    float semis = 0.0f;
    float groupGain = 1.0f;
    float groupSend = 0.0f;
};

struct Voice
{
    bool active = false;
    int group = -1, pad = -1, key = 0;
    bool stereo = false;
    SamplePtr s;
    double pos = 0, inc = 1, endPos = 0, regionEnd = 0, loopStart = 0, loopLen = 0;
    int mode = modeOneShot;
    float gainL = 1, gainR = 1, send = 0, duckAmt = 0;
    float env = 0, atkInc = 1, relMul = 0.99f;
    int stage = 0;
    bool fading = false;
    float fade = 1, fadeStep = 0;
    bool useLp = false, useHp = false;
    float gLp = 0, gHp = 0;
    SVF lpL, lpR, hpL, hpR;
    int decim = 1, decimCount = 0;
    float holdL = 0, holdR = 0;
    uint64_t age = 0;
    // filter envelope
    float lpfBase = 1.0f, fenvAmt = 0.0f, fenv = 0.0f, fenvMul = 0.999f;
    int fenvCount = 0;
    double sampleRate = 44100.0;
    // insert fx
    int insType = insOff;
    float insAmt = 0.0f, ringPh = 0.0f, ringInc = 0.0f, crushL = 0, crushR = 0;
    int crushCount = 0, crushDiv = 1;

    void start (SamplePtr smp, int g, int p, int noteKey, const VoiceParams& vp, double sr, uint64_t a);
    void release() { if (stage < 2) stage = 2; }
    void kill (double sr) { fading = true; fadeStep = (float) (1.0 / (0.003 * sr)); }
    void render (float& outL, float& outR, float& sendL, float& sendR, float duck) noexcept;
};

struct MasterFx
{
    static constexpr int kTypes = 6;
    static const char* typeName (int t);
    void prepare (double sr, int maxBlock);
    void process (juce::AudioBuffer<float>& send, juce::AudioBuffer<float>& out, int n, int type, float x, float y, double bpm, bool addToOut = true);

    double sr = 44100;
    juce::AudioBuffer<float> dly;
    int dlyW = 0;
    float dlySmooth = 0;
    juce::Reverb reverb;
    juce::dsp::Chorus<float> chorus;
    juce::dsp::Compressor<float> comp;
    SVF fL, fR;
    float toneL = 0, toneR = 0;
    int lastType = -1;
};

struct PunchFx
{
    static constexpr int kCount = 12;
    static const char* name (int pad);
    void prepare (double sr);
    void setActive (int pad, float amount);
    void process (float* L, float* R, int n, double bpm);

    double sr = 44100;
    juce::AudioBuffer<float> buf;
    int size = 0, w = 0;
    int requested = -1, current = -1;
    float amount = 1.0f;
    bool frozen = false;
    int loopStart = 0;
    double phase = 0, rate = 1, readPos = 0, t = 0;
    float mix = 0;
    SVF sL, sR;
    float crushL = 0, crushR = 0; int crushCount = 0;
};

struct DjFilter
{
    SVF l, r;
    void process (float* L, float* R, int n, float pos, double sr);
};
} // namespace p12
