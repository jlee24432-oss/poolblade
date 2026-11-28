// Voice chat: microphone to small packets, packets to speakers. 24 kHz mono, IMA ADPCM, about 100 kbit/s.
#pragma once
#include "App/Studio.h"
#include "Social/Crypto.h"
#include <array>
#include <thread>

namespace lb::social
{
constexpr int kVoiceRate = 24000, kVoiceFrame = 480;
constexpr size_t kVoiceBytes = 4 + kVoiceFrame / 2;

// One packet stands alone: it carries the decoder's starting point.
struct AdpcmState
{
    int predictor = 0, index = 0;
};
Bytes encodeVoice (const float* samples, AdpcmState&);                 // kVoiceFrame samples
bool decodeVoice (const void* data, size_t size, float* samples);      // false when it is not a voice packet

class VoiceChat final : public AudioHost::Extra
{
public:
    static constexpr int kSpeakers = 8;
    VoiceChat();
    ~VoiceChat() override;

    std::function<void (const Bytes&)> onPacket;      // the voice thread
    void setMicrophone (bool on) { mic = on; }
    bool isMicrophoneOn() const { return mic; }
    void setListening (bool on) { listening = on; }
    void setVolume (float v) { volume = v; }
    float level() const { return micLevel; }
    bool isTalking() const { return talking; }

    // Any thread but the audio thread. who is any stable name; unused places are taken over.
    void receive (const juce::String& who, const Bytes& packet);
    float speakerLevel (const juce::String& who) const;
    void forget (const juce::String& who);

    void extra (const float* const* in, int ins, float* const* out, int outs, int n, double rate) override;

private:
    struct Speaker
    {
        juce::String who;                      // guarded by lock
        std::array<float, 1 << 14> ring {};
        std::atomic<unsigned> write { 0 }, read { 0 };
        std::atomic<bool> used { false }, flush { false };
        std::atomic<float> level { 0 };
        juce::uint32 lastMs = 0;
        // audio thread
        double phase = 0;
        float a = 0, b = 0;
        bool playing = false;
    };
    void run();
    std::array<Speaker, kSpeakers> speakers;
    mutable juce::CriticalSection lock;      // never taken by the audio thread
    std::array<float, 1 << 14> captured {};
    std::atomic<unsigned> capWrite { 0 }, capRead { 0 };
    std::atomic<bool> mic { false }, listening { false }, quit { false }, talking { false };
    std::atomic<float> volume { 1 }, micLevel { 0 };
    double capPhase = 0;
    float lp1 = 0, lp2 = 0, last = 0;
    std::thread thread;
};
}
