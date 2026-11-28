#include "Host/Loopback.h"
#include <windows.h>

#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#pragma comment(lib, "mmdevapi.lib")
#pragma comment(lib, "ole32.lib")

namespace lb
{
// ================================================================ Windows
namespace
{
using Microsoft::WRL::ComPtr;

// Everything that is played but what this program and its helpers play (Windows 10 2004 and later).
class Asked final
    : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, Microsoft::WRL::FtmBase, IActivateAudioInterfaceCompletionHandler>
{
public:
    HANDLE ready = CreateEventW (nullptr, TRUE, FALSE, nullptr);
    HRESULT result = E_FAIL;
    ComPtr<IAudioClient> client;
    ~Asked() override { CloseHandle (ready); }
    STDMETHOD (ActivateCompleted) (IActivateAudioInterfaceAsyncOperation* op) override
    {
        ComPtr<IUnknown> thing;
        HRESULT inner = E_FAIL;
        result = op->GetActivateResult (&inner, &thing);
        if (SUCCEEDED (result)) result = inner;
        if (SUCCEEDED (result)) result = thing.As (&client);
        SetEvent (ready);
        return S_OK;
    }
};
}

Loopback::~Loopback()
{
    stop();
}

juce::String Loopback::error() const
{
    const std::lock_guard l (lock);
    return problem;
}

juce::String Loopback::start()
{
    if (on) return {};
    stop();
    quit = false;
    started = 0;
    {
        const std::lock_guard l (lock);
        problem = {};
    }
    thread = std::thread ([this] { run(); });
    for (int i = 0; i < 300 && started == 0; ++i) juce::Thread::sleep (10);
    if (started == 1) return {};
    stop();
    const auto e = error();
    return e.isNotEmpty() ? e : juce::String ("Windows did not answer in time");
}

void Loopback::stop()
{
    quit = true;
    if (thread.joinable()) thread.join();
    on = false;
}

void Loopback::run()
{
    const bool com = SUCCEEDED (CoInitializeEx (nullptr, COINIT_MULTITHREADED));
    const auto fail = [this] (const juce::String& what, HRESULT r)
    {
        const std::lock_guard l (lock);
        problem = what + " (" + juce::String::toHexString ((int) r) + ")";
        started = -1;
    };
    {
        AUDIOCLIENT_ACTIVATION_PARAMS p {};
        p.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
        p.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;
        p.ProcessLoopbackParams.TargetProcessId = GetCurrentProcessId();
        PROPVARIANT v {};
        v.vt = VT_BLOB;
        v.blob.cbSize = sizeof (p);
        v.blob.pBlobData = reinterpret_cast<BYTE*> (&p);
        auto asked = Microsoft::WRL::Make<Asked>();
        ComPtr<IActivateAudioInterfaceAsyncOperation> op;
        HRESULT r = ActivateAudioInterfaceAsync (VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof (IAudioClient), &v, asked.Get(), &op);
        if (SUCCEEDED (r) && WaitForSingleObject (asked->ready, 2500) == WAIT_OBJECT_0) r = asked->result;
        auto client = SUCCEEDED (r) ? asked->client : nullptr;
        ComPtr<IAudioCaptureClient> capture;
        HANDLE event = CreateEventW (nullptr, FALSE, FALSE, nullptr);
        if (client)
        {
            WAVEFORMATEX f {};
            f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
            f.nChannels = 2;
            f.nSamplesPerSec = SoundMemory::kRate;
            f.wBitsPerSample = 32;
            f.nBlockAlign = 8;
            f.nAvgBytesPerSec = SoundMemory::kRate * 8;
            r = client->Initialize (AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, 2000000, 0, &f,
                                    nullptr);
            if (SUCCEEDED (r)) r = client->GetService (IID_PPV_ARGS (&capture));
            if (SUCCEEDED (r)) r = client->SetEventHandle (event);
            if (SUCCEEDED (r)) r = client->Start();
        }
        if (! client || FAILED (r))
            fail ("This Windows does not let Loopblade hear other programs", r);
        else
        {
            on = true;
            started = 1;
            auto began = juce::Time::getMillisecondCounterHiRes();
            juce::int64 heard = 0;
            while (! quit)
            {
                WaitForSingleObject (event, 50);
                UINT32 packet = 0;
                while (! quit && SUCCEEDED (capture->GetNextPacketSize (&packet)) && packet > 0)
                {
                    BYTE* data = nullptr;
                    UINT32 frames = 0;
                    DWORD flags = 0;
                    r = capture->GetBuffer (&data, &frames, &flags, nullptr, nullptr);
                    if (FAILED (r)) break;
                    memory.add ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 ? nullptr : reinterpret_cast<const float*> (data), (int) frames);
                    heard += frames;
                    capture->ReleaseBuffer (frames);
                }
                // when nothing plays, nothing comes: time goes on in silence, so that bars stay bars
                const auto due = (juce::int64) ((juce::Time::getMillisecondCounterHiRes() - began) * SoundMemory::kRate / 1000);
                if (due - heard > SoundMemory::kRate / 2)
                {
                    const int gap = (int) std::min<juce::int64> (due - heard, SoundMemory::kRate);
                    memory.add (nullptr, gap);
                    heard += gap;
                }
                if (heard > due + SoundMemory::kRate)      // its clock is a little quicker than ours
                {
                    began = juce::Time::getMillisecondCounterHiRes();
                    heard = 0;
                }
                if (r == AUDCLNT_E_DEVICE_INVALIDATED)
                {
                    fail ("The sound card changed. Press Listen again", r);
                    break;
                }
            }
            client->Stop();
        }
        CloseHandle (event);
    }
    on = false;
    if (com) CoUninitialize();
}
}
