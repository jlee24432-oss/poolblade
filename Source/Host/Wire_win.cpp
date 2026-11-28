#include "Host/Wire.h"
#include <windows.h>

namespace lb::remote
{
namespace
{
juce::int64 nowMs()
{
    return (juce::int64) juce::Time::getMillisecondCounterHiRes();
}
juce::String pipeName (const juce::String& n)
{
    return "\\\\.\\pipe\\" + n;
}
}

Wire::~Wire()
{
    close();
    for (void* h : { pipe, stop, readEvent, writeEvent })
        if (h != nullptr) CloseHandle (h);
}

bool Wire::listen (const juce::String& name)
{
    stop = CreateEventW (nullptr, TRUE, FALSE, nullptr);
    readEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);
    writeEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);
    const HANDLE h = CreateNamedPipeW (pipeName (name).toWideCharPointer(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                       PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 65536, 65536, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    pipe = h;
    return stop != nullptr && readEvent != nullptr && writeEvent != nullptr;
}

bool Wire::accept (void* other, int timeoutMs)
{
    peer = other;
    OVERLAPPED o {};
    o.hEvent = readEvent;
    ResetEvent (readEvent);
    if (ConnectNamedPipe (pipe, &o) != 0) return true;
    const auto e = GetLastError();
    if (e == ERROR_PIPE_CONNECTED) return true;
    if (e != ERROR_IO_PENDING) return false;
    const HANDLE both[] = { readEvent, peer };
    const bool good = WaitForMultipleObjects (2, both, FALSE, (DWORD) timeoutMs) == WAIT_OBJECT_0;
    DWORD n = 0;
    if (! good) CancelIoEx (pipe, &o);
    return GetOverlappedResult (pipe, &o, &n, TRUE) != 0 && good;
}

bool Wire::connect (const juce::String& name, void* other)
{
    peer = other;
    stop = CreateEventW (nullptr, TRUE, FALSE, nullptr);
    readEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);
    writeEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);
    const HANDLE h = CreateFileW (pipeName (name).toWideCharPointer(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    pipe = h;
    return stop != nullptr && readEvent != nullptr && writeEvent != nullptr;
}

void Wire::start (std::function<void (juce::MemoryBlock&&)> m, std::function<void()> l)
{
    message = std::move (m);
    lostCall = std::move (l);
    thread = std::thread ([this] { run(); });
}

void Wire::close()
{
    lost = true;
    if (stop != nullptr) SetEvent (stop);
    if (thread.joinable()) thread.join();
}

bool Wire::transfer (bool write, void* data, juce::uint32 n, void* event, juce::int64 deadline)
{
    auto* p = static_cast<char*> (data);
    while (n > 0)
    {
        const DWORD part = std::min<DWORD> (n, 1u << 20);
        OVERLAPPED o {};
        o.hEvent = event;
        ResetEvent (event);
        DWORD did = 0;
        const BOOL at = write ? WriteFile (pipe, p, part, nullptr, &o) : ReadFile (pipe, p, part, nullptr, &o);
        if (at == 0 && GetLastError() != ERROR_IO_PENDING) return false;
        const HANDLE all[] = { event, stop, peer };
        const auto left = deadline == 0 ? (juce::int64) INFINITE : std::max<juce::int64> (0, deadline - nowMs());
        const bool good = WaitForMultipleObjects (3, all, FALSE, (DWORD) left) == WAIT_OBJECT_0;
        // the buffer is ours again only when Windows says so
        if (! good) CancelIoEx (pipe, &o);
        if (GetOverlappedResult (pipe, &o, &did, TRUE) == 0 || did == 0) return false;
        p += did;
        n -= did;
        if (! good && n > 0) return false;
    }
    return true;
}

bool Wire::send (const juce::MemoryBlock& b, int timeoutMs)
{
    if (lost || pipe == nullptr || b.getSize() > kMaxMessage) return false;
    const std::lock_guard<std::mutex> l (writeLock);
    const auto deadline = nowMs() + timeoutMs;
    auto size = (juce::uint32) b.getSize();
    if (transfer (true, &size, 4, writeEvent, deadline) && transfer (true, const_cast<void*> (b.getData()), size, writeEvent, deadline)) return true;
    lost = true;      // half a message may have gone: nothing after it would make sense
    return false;
}

void Wire::run()
{
    for (;;)
    {
        juce::uint32 size = 0;
        if (! transfer (false, &size, 4, readEvent, 0) || size > kMaxMessage) break;
        juce::MemoryBlock b ((size_t) size);
        if (size > 0 && ! transfer (false, b.getData(), size, readEvent, 0)) break;
        message (std::move (b));
    }
    const bool ours = WaitForSingleObject (stop, 0) == WAIT_OBJECT_0;
    lost = true;
    if (! ours && lostCall) lostCall();
}
}
