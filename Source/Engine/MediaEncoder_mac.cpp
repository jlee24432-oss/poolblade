// Engine/MediaEncoder.h on a Mac. M4A is written, and whatever the Mac can read is read, by Apple's own AudioToolbox.
// Apple has no MP3 encoder, so MP3 is written by LAME when the build found it (`brew install lame`, then configure
// again) and refused in plain words when it did not.
#include "Engine/MediaEncoder.h"
#include "Engine/Assets.h"
#include <AudioToolbox/AudioToolbox.h>
#include <algorithm>
#include <cmath>
#include <vector>
#if LB_WITH_LAME
#include <lame/lame.h>
#endif

namespace lb
{
namespace
{
CFURLRef urlOf (const juce::File& f)
{
    const auto path = f.getFullPathName();
    return CFURLCreateFromFileSystemRepresentation (kCFAllocatorDefault, reinterpret_cast<const UInt8*> (path.toRawUTF8()), (CFIndex) path.getNumBytesAsUTF8(), false);
}

// two channels of floats, a left and a right in turn: how sound goes to and comes from Apple here
AudioStreamBasicDescription plain (double rate)
{
    AudioStreamBasicDescription d {};
    d.mSampleRate = rate;
    d.mFormatID = kAudioFormatLinearPCM;
    d.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
    d.mChannelsPerFrame = 2;
    d.mBitsPerChannel = 32;
    d.mBytesPerFrame = 8;
    d.mBytesPerPacket = 8;
    d.mFramesPerPacket = 1;
    return d;
}

juce::Result bad (const char* step, OSStatus status)
{
    return juce::Result::fail (juce::String ("This Mac could not write this format (") + step + " " + juce::String ((int) status) + ").");
}

juce::Result writeM4a (const juce::AudioBuffer<float>& audio, double rate, const juce::File& file, int kbps)
{
    AudioStreamBasicDescription aac {};
    aac.mSampleRate = rate;
    aac.mFormatID = kAudioFormatMPEG4AAC;
    aac.mChannelsPerFrame = 2;
    const auto url = urlOf (file);
    if (url == nullptr) return bad ("name", -1);
    ExtAudioFileRef out = nullptr;
    OSStatus s = ExtAudioFileCreateWithURL (url, kAudioFileM4AType, &aac, nullptr, kAudioFileFlags_EraseFile, &out);
    CFRelease (url);
    if (s != noErr || out == nullptr) return bad ("open", s);
    const auto pcm = plain (rate);
    s = ExtAudioFileSetProperty (out, kExtAudioFileProperty_ClientDataFormat, sizeof (pcm), &pcm);
    if (s != noErr)
    {
        ExtAudioFileDispose (out);
        return bad ("format", s);
    }
    // the rate asked for, or the nearest the encoder offers; left at Apple's own choice when it will not say
    AudioConverterRef encoder = nullptr;
    UInt32 size = sizeof (encoder);
    if (ExtAudioFileGetProperty (out, kExtAudioFileProperty_AudioConverter, &size, &encoder) == noErr && encoder != nullptr)
    {
        double wish = kbps * 1000.0, best = 0;
        UInt32 bytes = 0;
        if (AudioConverterGetPropertyInfo (encoder, kAudioConverterApplicableEncodeBitRates, &bytes, nullptr) == noErr && bytes >= sizeof (AudioValueRange))
        {
            std::vector<AudioValueRange> offered (bytes / sizeof (AudioValueRange));
            if (AudioConverterGetProperty (encoder, kAudioConverterApplicableEncodeBitRates, &bytes, offered.data()) == noErr)
                for (size_t i = 0; i < bytes / sizeof (AudioValueRange); ++i)
                {
                    const double near = std::clamp (wish, offered[i].mMinimum, offered[i].mMaximum);
                    if (best == 0 || std::abs (near - wish) < std::abs (best - wish)) best = near;
                }
        }
        if (best > 0)
        {
            const auto bits = (UInt32) best;
            if (AudioConverterSetProperty (encoder, kAudioConverterEncodeBitRate, sizeof (bits), &bits) == noErr)
            {
                CFArrayRef again = nullptr;      // told to look at its encoder afresh
                ExtAudioFileSetProperty (out, kExtAudioFileProperty_ConverterConfig, sizeof (again), &again);
            }
        }
    }
    const int frames = audio.getNumSamples(), right = std::min (1, audio.getNumChannels() - 1);
    constexpr int kAtOnce = 8192;
    std::vector<float> both ((size_t) kAtOnce * 2);
    for (int at = 0; at < frames && s == noErr; at += kAtOnce)
    {
        const int n = std::min (kAtOnce, frames - at);
        for (int i = 0; i < n; ++i)
        {
            both[(size_t) i * 2] = audio.getSample (0, at + i);
            both[(size_t) i * 2 + 1] = audio.getSample (right, at + i);
        }
        AudioBufferList list;
        list.mNumberBuffers = 1;
        list.mBuffers[0].mNumberChannels = 2;
        list.mBuffers[0].mDataByteSize = (UInt32) n * 8;
        list.mBuffers[0].mData = both.data();
        s = ExtAudioFileWrite (out, (UInt32) n, &list);
    }
    const OSStatus closed = ExtAudioFileDispose (out);
    if (s != noErr) return bad ("write", s);
    if (closed != noErr) return bad ("finish", closed);
    return juce::Result::ok();
}

#if LB_WITH_LAME
juce::Result writeMp3 (const juce::AudioBuffer<float>& audio, double rate, const juce::File& file, int kbps)
{
    const auto fail = [] (const char* step) { return juce::Result::fail (juce::String ("The MP3 encoder could not write this (") + step + ")."); };
    lame_t lame = lame_init();
    if (lame == nullptr) return fail ("start");
    lame_set_in_samplerate (lame, (int) std::lround (rate));
    lame_set_num_channels (lame, 2);
    lame_set_brate (lame, kbps);      // LAME takes the nearest rate it has
    lame_set_quality (lame, 2);
    lame_set_bWriteVbrTag (lame, 0);      // no table at the front: the file is written from start to end, once
    if (lame_init_params (lame) < 0)
    {
        lame_close (lame);
        return fail ("format");
    }
    file.deleteFile();
    juce::FileOutputStream out (file);
    bool good = out.openedOk();
    const int frames = audio.getNumSamples(), right = std::min (1, audio.getNumChannels() - 1);
    constexpr int kAtOnce = 1152 * 8;
    std::vector<unsigned char> packed ((size_t) (kAtOnce * 5 / 4 + 7200));
    for (int at = 0; at < frames && good; at += kAtOnce)
    {
        const int n = std::min (kAtOnce, frames - at);
        const int made = lame_encode_buffer_ieee_float (lame, audio.getReadPointer (0, at), audio.getReadPointer (right, at), n, packed.data(), (int) packed.size());
        good = made >= 0 && (made == 0 || out.write (packed.data(), (size_t) made));
    }
    if (good)
    {
        const int made = lame_encode_flush (lame, packed.data(), (int) packed.size());
        good = made >= 0 && (made == 0 || out.write (packed.data(), (size_t) made));
        out.flush();
        good = good && out.getStatus().wasOk();
    }
    lame_close (lame);
    return good ? juce::Result::ok() : fail (out.openedOk() ? "write" : "open");
}
#endif
}

juce::Result encodeMedia (const juce::AudioBuffer<float>& audio, double rate, const juce::File& file, int kbps)
{
    if (audio.getNumChannels() < 1) return juce::Result::fail ("There is no sound to write.");
    // these encoders know 44.1 and 48 kHz
    juce::AudioBuffer<float> resampled;
    const juce::AudioBuffer<float>* source = &audio;
    double out = std::round (rate);
    if (out != 44100 && out != 48000)
    {
        resampled = resampleAudio (audio, rate / 48000.0, (int) std::ceil (audio.getNumSamples() * 48000.0 / rate));
        source = &resampled;
        out = 48000;
    }
    if (file.hasFileExtension ("mp3"))
    {
#if LB_WITH_LAME
        return writeMp3 (*source, out, file, kbps);
#else
        return juce::Result::fail ("This copy of Loopblade was made without an MP3 encoder (a Mac has none of its own). Use M4A, FLAC or WAV instead.");
#endif
    }
    return writeM4a (*source, out, file, kbps);
}

juce::AudioBuffer<float> decodeMedia (const juce::File& file, double& rate, juce::int64 maxFrames)
{
    const auto url = urlOf (file);
    if (url == nullptr) return {};
    ExtAudioFileRef in = nullptr;
    const OSStatus opened = ExtAudioFileOpenURL (url, &in);
    CFRelease (url);
    if (opened != noErr || in == nullptr) return {};
    AudioStreamBasicDescription is {};
    UInt32 size = sizeof (is);
    std::vector<float> l, r;
    if (ExtAudioFileGetProperty (in, kExtAudioFileProperty_FileDataFormat, &size, &is) == noErr && is.mSampleRate >= 1000 && is.mSampleRate <= 1000000)
    {
        const auto pcm = plain (is.mSampleRate);
        if (ExtAudioFileSetProperty (in, kExtAudioFileProperty_ClientDataFormat, sizeof (pcm), &pcm) == noErr)
        {
            rate = is.mSampleRate;
            constexpr UInt32 kAtOnce = 8192;
            std::vector<float> both ((size_t) kAtOnce * 2);
            while ((juce::int64) l.size() < maxFrames)
            {
                AudioBufferList list;
                list.mNumberBuffers = 1;
                list.mBuffers[0].mNumberChannels = 2;
                list.mBuffers[0].mDataByteSize = kAtOnce * 8;
                list.mBuffers[0].mData = both.data();
                UInt32 frames = kAtOnce;
                if (ExtAudioFileRead (in, &frames, &list) != noErr || frames == 0) break;
                for (UInt32 i = 0; i < frames; ++i)
                {
                    l.push_back (both[(size_t) i * 2]);
                    r.push_back (both[(size_t) i * 2 + 1]);
                }
            }
        }
    }
    ExtAudioFileDispose (in);
    juce::AudioBuffer<float> out (2, (int) std::min<juce::int64> ((juce::int64) l.size(), maxFrames));
    if (out.getNumSamples() == 0) return {};
    out.copyFrom (0, 0, l.data(), out.getNumSamples());
    out.copyFrom (1, 0, r.data(), out.getNumSamples());
    return out;
}
}
