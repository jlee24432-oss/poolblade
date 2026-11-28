#include "Engine/MediaEncoder.h"
#include "Engine/Assets.h"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <vector>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mf.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

namespace lb
{
namespace
{
using Microsoft::WRL::ComPtr;

struct Com
{
    const HRESULT com = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
    const HRESULT mf = MFStartup (MF_VERSION, MFSTARTUP_LITE);
    Com() = default;
    Com (const Com&) = delete;
    Com& operator= (const Com&) = delete;
    ~Com()
    {
        if (SUCCEEDED (mf)) MFShutdown();
        if (SUCCEEDED (com)) CoUninitialize();
    }
};

// the encoder's own list of what it can make, closest to what is wanted
ComPtr<IMFMediaType> chooseType (REFGUID format, UINT32 rate, UINT32 bytesPerSecond)
{
    ComPtr<IMFCollection> types;
    if (FAILED (MFTranscodeGetAudioOutputAvailableTypes (format, MFT_ENUM_FLAG_ALL, nullptr, &types))) return {};
    DWORD n = 0;
    types->GetElementCount (&n);
    ComPtr<IMFMediaType> best;
    UINT32 bestGap = ~0u;
    for (DWORD i = 0; i < n; ++i)
    {
        ComPtr<IUnknown> u;
        ComPtr<IMFMediaType> t;
        if (FAILED (types->GetElement (i, &u)) || FAILED (u.As (&t))) continue;
        UINT32 r = 0, ch = 0, b = 0;
        t->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &r);
        t->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &ch);
        t->GetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, &b);
        if (r != rate || ch != 2) continue;
        // an AAC stream in an .m4a must be the raw payload
        UINT32 payload = 0;
        if (SUCCEEDED (t->GetUINT32 (MF_MT_AAC_PAYLOAD_TYPE, &payload)) && payload != 0) continue;
        const UINT32 gap = b > bytesPerSecond ? b - bytesPerSecond : bytesPerSecond - b;
        if (gap < bestGap)
        {
            bestGap = gap;
            best = t;
        }
    }
    return best;
}

juce::Result bad (const char* step, HRESULT hr)
{
    return juce::Result::fail (juce::String ("Windows could not write this format (") + step + " " + juce::String::toHexString ((int) hr) + ").");
}
}

juce::Result encodeMedia (const juce::AudioBuffer<float>& audio, double rate, const juce::File& file, int kbps)
{
    const Com com;
    if (FAILED (com.mf)) return bad ("start", com.mf);
    // these encoders know 44.1 and 48 kHz
    juce::AudioBuffer<float> resampled;
    const juce::AudioBuffer<float>* source = &audio;
    auto out = (UINT32) std::lround (rate);
    if (out != 44100 && out != 48000)
    {
        resampled = resampleAudio (audio, rate / 48000.0, (int) std::ceil (audio.getNumSamples() * 48000.0 / rate));
        source = &resampled;
        out = 48000;
    }
    const bool mp3 = file.hasFileExtension ("mp3");
    const auto type = chooseType (mp3 ? MFAudioFormat_MP3 : MFAudioFormat_AAC, out, (UINT32) kbps * 125);
    if (! type) return juce::Result::fail (mp3 ? "This Windows has no MP3 encoder. Use FLAC or WAV instead." : "This Windows has no AAC encoder. Use FLAC or WAV instead.");

    file.deleteFile();
    ComPtr<IMFSinkWriter> writer;
    HRESULT hr = MFCreateSinkWriterFromURL (file.getFullPathName().toWideCharPointer(), nullptr, nullptr, &writer);
    if (FAILED (hr)) return bad ("open", hr);
    DWORD stream = 0;
    hr = writer->AddStream (type.Get(), &stream);
    if (FAILED (hr)) return bad ("format", hr);
    ComPtr<IMFMediaType> pcm;
    MFCreateMediaType (&pcm);
    pcm->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    pcm->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_PCM);
    pcm->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, 2);
    pcm->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, out);
    pcm->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    pcm->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    pcm->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, out * 4);
    pcm->SetUINT32 (MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    hr = writer->SetInputMediaType (stream, pcm.Get(), nullptr);
    if (FAILED (hr)) return bad ("input", hr);
    hr = writer->BeginWriting();
    if (FAILED (hr)) return bad ("begin", hr);
    const int total = source->getNumSamples();
    juce::Random dither (1);
    for (int at = 0; at < total;)
    {
        const int n = std::min (8192, total - at);
        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IMFSample> sample;
        hr = MFCreateMemoryBuffer ((DWORD) n * 4, &buffer);
        if (FAILED (hr)) return bad ("buffer", hr);
        BYTE* raw = nullptr;
        hr = buffer->Lock (&raw, nullptr, nullptr);
        if (FAILED (hr)) return bad ("lock", hr);
        auto* s = reinterpret_cast<juce::int16*> (raw);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
                *s++ = (juce::int16) juce::jlimit (-32768, 32767, (int) std::lround (source->getSample (c, at + i) * 32767.0f + dither.nextFloat() - dither.nextFloat()));
        buffer->Unlock();
        buffer->SetCurrentLength ((DWORD) n * 4);
        MFCreateSample (&sample);
        sample->AddBuffer (buffer.Get());
        sample->SetSampleTime ((LONGLONG) at * 10000000 / out);
        sample->SetSampleDuration ((LONGLONG) n * 10000000 / out);
        hr = writer->WriteSample (stream, sample.Get());
        if (FAILED (hr)) return bad ("write", hr);
        at += n;
    }
    hr = writer->Finalize();
    return FAILED (hr) ? bad ("finish", hr) : juce::Result::ok();
}

juce::AudioBuffer<float> decodeMedia (const juce::File& file, double& rate, juce::int64 maxFrames)
{
    const Com com;
    ComPtr<IMFSourceReader> reader;
    if (FAILED (com.mf) || FAILED (MFCreateSourceReaderFromURL (file.getFullPathName().toWideCharPointer(), nullptr, &reader))) return {};
    constexpr auto stream = (DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    reader->SetStreamSelection ((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
    reader->SetStreamSelection (stream, TRUE);
    ComPtr<IMFMediaType> want;
    MFCreateMediaType (&want);
    want->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    want->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_Float);
    if (FAILED (reader->SetCurrentMediaType (stream, nullptr, want.Get()))) return {};
    ComPtr<IMFMediaType> got;
    UINT32 channels = 0, hz = 0;
    if (FAILED (reader->GetCurrentMediaType (stream, &got)) || FAILED (got->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &channels)) ||
        FAILED (got->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &hz)))
        return {};
    if (channels < 1 || channels > 32 || hz < 1000 || hz > 1000000) return {};
    rate = hz;
    std::vector<float> l, r;
    while ((juce::int64) l.size() < maxFrames)
    {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        if (FAILED (reader->ReadSample (stream, 0, nullptr, &flags, nullptr, &sample)) || (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) != 0) break;
        if (! sample) continue;
        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED (sample->ConvertToContiguousBuffer (&buffer))) break;
        BYTE* raw = nullptr;
        DWORD size = 0;
        if (FAILED (buffer->Lock (&raw, nullptr, &size))) break;
        const auto* f = reinterpret_cast<const float*> (raw);
        const size_t frames = size / sizeof (float) / channels;
        for (size_t i = 0; i < frames; ++i, f += channels)
        {
            l.push_back (f[0]);
            r.push_back (f[channels > 1 ? 1 : 0]);
        }
        buffer->Unlock();
    }
    juce::AudioBuffer<float> out (2, (int) std::min<juce::int64> ((juce::int64) l.size(), maxFrames));
    if (out.getNumSamples() == 0) return {};
    out.copyFrom (0, 0, l.data(), out.getNumSamples());
    out.copyFrom (1, 0, r.data(), out.getNumSamples());
    return out;
}
}