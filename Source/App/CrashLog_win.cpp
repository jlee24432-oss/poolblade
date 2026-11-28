// A crash is written down by a thread made for it at the start, which has been waiting ever since: the thread that
// crashed may have no stack left, and the memory it would have asked for may be what broke. So nothing here asks for
// memory once a crash has begun, and the report is plain text built in a buffer set aside for it.
#include "App/CrashLog.h"
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>
#include <atomic>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <exception>
#include <stdexcept>
#include <thread>

#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "psapi.lib")

namespace lb::crash
{
namespace
{
constexpr int kNotes = 48, kNoteSize = 240;

struct State
{
    wchar_t dir[1024] {};      // ends with a backslash
    wchar_t log[1100] {};
    wchar_t textPath[1100] {}, dumpPath[1100] {};
    wchar_t exeDir[1024] {};
    wchar_t windowsDir[MAX_PATH] {};
    char about[400] {};       // program, version, Windows, processor
    char detail[400] {};      // what a terminate handler could learn of the exception
    DWORD mainThread = 0, writerThread = 0, crashedThread = 0;
    HANDLE wake = nullptr, done = nullptr;
    EXCEPTION_POINTERS* pointers = nullptr;
    const char* why = nullptr;      // when it was not the processor that stopped it
    CONTEXT context {};
    EXCEPTION_RECORD record {};
    EXCEPTION_POINTERS made {};
    std::atomic<bool> crashing { false };
    char notes[kNotes][kNoteSize] {};
    std::atomic<int> nextNote { 0 };
    char text[48 * 1024] {};
    size_t used = 0;
};

State& state()
{
    static State s;
    return s;
}
std::atomic<bool> isInstalled { false };
juce::File& folderFile()
{
    static juce::File f;
    return f;
}
juce::CriticalSection& logLock()
{
    static juce::CriticalSection c;
    return c;
}

// ---------------------------------------------------------------- the report, in the buffer set aside
void add (const char* format, ...)
{
    auto& s = state();
    if (s.used + 2 >= sizeof (s.text)) return;
    va_list a;
    va_start (a, format);
    const int n = _vsnprintf_s (s.text + s.used, sizeof (s.text) - s.used, _TRUNCATE, format, a);
    va_end (a);
    s.used = n < 0 ? strlen (s.text) : s.used + (size_t) n;
}

void toUtf8 (const wchar_t* w, char* out, int size)
{
    if (WideCharToMultiByte (CP_UTF8, 0, w, -1, out, size, nullptr, nullptr) == 0) out[0] = 0;
}

const char* kindOf (DWORD code)
{
    switch (code)
    {
        case EXCEPTION_ACCESS_VIOLATION: return "a bad memory access";
        case EXCEPTION_STACK_OVERFLOW: return "a stack overflow (a function calling itself without end, or too much kept on the stack)";
        case EXCEPTION_ILLEGAL_INSTRUCTION: return "an instruction this processor does not have";
        case EXCEPTION_PRIV_INSTRUCTION: return "an instruction programs may not use";
        case EXCEPTION_INT_DIVIDE_BY_ZERO: return "a whole number divided by zero";
        case EXCEPTION_IN_PAGE_ERROR: return "part of a file in use could not be read (a drive went away?)";
        case EXCEPTION_DATATYPE_MISALIGNMENT: return "a value read from a place it cannot be";
        case EXCEPTION_BREAKPOINT: return "a breakpoint left in";
        case 0xE06D7363: return "a C++ exception that nothing caught";
        case 0xC0000409: return "a failed security check (a buffer written past its end)";
        case 0xC0000374: return "damaged memory (heap corruption)";
        default: return "an exception";
    }
}

// The file a code address is in, its name, and whether it is a plug-in's (not Windows', not Loopblade's own).
struct Module
{
    char name[260] {};
    DWORD64 base = 0;
    bool plugin = false, windows = false;
};
Module moduleOf (DWORD64 address)
{
    Module m;
    HMODULE h = nullptr;
    if (! GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR> (address), &h) || h == nullptr)
    {
        strcpy_s (m.name, "unknown code");
        return m;
    }
    wchar_t path[MAX_PATH] {};
    GetModuleFileNameW (h, path, MAX_PATH);
    const wchar_t* slash = wcsrchr (path, L'\\');
    toUtf8 (slash != nullptr ? slash + 1 : path, m.name, (int) sizeof (m.name));
    m.base = reinterpret_cast<DWORD64> (h);
    auto& s = state();
    const bool windows = s.windowsDir[0] != 0 && _wcsnicmp (path, s.windowsDir, wcslen (s.windowsDir)) == 0;
    const bool ours = s.exeDir[0] != 0 && _wcsnicmp (path, s.exeDir, wcslen (s.exeDir)) == 0 && wcschr (path + wcslen (s.exeDir), L'\\') == nullptr;
    m.plugin = ! windows && ! ours;
    m.windows = windows;
    return m;
}

// One line of the stack; the first that is not Windows' own is kept in cause, as where it really happened.
void addFrame (HANDLE process, DWORD64 address, bool returnAddress, char* cause, size_t causeSize)
{
    // a return address is just after the call: the call itself is a byte before
    const DWORD64 look = returnAddress && address > 0 ? address - 1 : address;
    const auto m = moduleOf (look);
    alignas (SYMBOL_INFO) char buffer[sizeof (SYMBOL_INFO) + 512] {};
    auto* sym = reinterpret_cast<SYMBOL_INFO*> (buffer);
    sym->SizeOfStruct = sizeof (SYMBOL_INFO);
    sym->MaxNameLen = 511;
    DWORD64 off = 0;
    const bool named = SymFromAddr (process, look, &off, sym) != FALSE;
    if (named)
        add ("  %-26s %s + 0x%llx", m.name, sym->Name, (unsigned long long) off);
    else
        add ("  %-26s + 0x%llx", m.name, (unsigned long long) (address - m.base));
    if (cause[0] == 0 && ! m.windows && m.base != 0)
        _snprintf_s (cause, causeSize, _TRUNCATE, "%s%s%s%s", m.name, named ? "  " : "", named ? sym->Name : "", m.plugin ? "   (a plug-in's own code)" : "");
    IMAGEHLP_LINE64 line {};
    line.SizeOfStruct = sizeof (line);
    DWORD lineOff = 0;
    if (SymGetLineFromAddr64 (process, look, &lineOff, &line) && line.FileName != nullptr)
    {
        const char* f = strrchr (line.FileName, '\\');
        add ("   (%s:%lu)", f != nullptr ? f + 1 : line.FileName, line.LineNumber);
    }
    add ("\r\n");
}

void writeFile (const wchar_t* path, const char* data, size_t size, bool append)
{
    const HANDLE f = CreateFileW (path, append ? FILE_APPEND_DATA : GENERIC_WRITE, FILE_SHARE_READ, nullptr, append ? OPEN_ALWAYS : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile (f, data, (DWORD) size, &written, nullptr);
    FlushFileBuffers (f);
    CloseHandle (f);
}

// Everything, in the order most likely to survive: the plain facts, then the minidump, then the stack with names.
void writeEverything()
{
    auto& s = state();
    const auto* rec = s.pointers->ExceptionRecord;
    const auto* ctx = s.pointers->ContextRecord;
    SYSTEMTIME t {};
    GetLocalTime (&t);
    swprintf_s (s.textPath, L"%sCrash %04u-%02u-%02u %02u-%02u-%02u.txt", s.dir, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    swprintf_s (s.dumpPath, L"%sCrash %04u-%02u-%02u %02u-%02u-%02u.dmp", s.dir, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    const DWORD64 at = reinterpret_cast<DWORD64> (rec->ExceptionAddress);
    const auto where = moduleOf (at);

    s.used = 0;
    s.text[0] = 0;
    add ("Loopblade closed because of a crash.\r\n\r\n");
    add ("When: %04u-%02u-%02u %02u:%02u:%02u\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    if (s.why != nullptr)
        add ("What: %s\r\n", s.why);
    else
        add ("What: %s (code %08lX)\r\n", kindOf (rec->ExceptionCode), rec->ExceptionCode);
    if (s.detail[0] != 0) add ("Detail: %s\r\n", s.detail);
    if (rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && rec->NumberParameters >= 2)
    {
        const auto how = rec->ExceptionInformation[0];
        add ("Detail: %s address %016llX\r\n", how == 0 ? "reading" : how == 1 ? "writing" : "running code at", (unsigned long long) rec->ExceptionInformation[1]);
    }
    add ("Where: %s + 0x%llx%s\r\n", where.name, (unsigned long long) (at - where.base),
         where.plugin ? "   (a plug-in's own code, running inside Loopblade)" : "");
    if (s.crashedThread == s.mainThread)
        add ("Thread: the main one, which draws the windows\r\n");
    else
        add ("Thread: another one (id %lu), not the one that draws the windows\r\n", s.crashedThread);
    PROCESS_MEMORY_COUNTERS_EX mem {};
    if (GetProcessMemoryInfo (GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&mem), sizeof (mem)))
        add ("Memory: %llu MB in use\r\n", (unsigned long long) (mem.PrivateUsage >> 20));
    add ("About: %s\r\n", s.about);
    add ("\r\nThe last things Loopblade did:\r\n");
    const int next = s.nextNote.load();
    bool any = false;
    for (int i = std::max (0, next - kNotes); i < next; ++i)
        if (const char* n = s.notes[i % kNotes]; n[0] != 0)
        {
            add ("  %s\r\n", n);
            any = true;
        }
    if (! any) add ("  (nothing noted)\r\n");
    writeFile (s.textPath, s.text, s.used, false);

    // for a debugger: the threads, their stacks and the memory they point at
    const HANDLE dump = CreateFileW (s.dumpPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (dump != INVALID_HANDLE_VALUE)
    {
        MINIDUMP_EXCEPTION_INFORMATION info {};
        info.ThreadId = s.crashedThread;
        info.ExceptionPointers = s.pointers;
        info.ClientPointers = FALSE;
        const auto type = (MINIDUMP_TYPE) (MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules | MiniDumpWithIndirectlyReferencedMemory);
        MiniDumpWriteDump (GetCurrentProcess(), GetCurrentProcessId(), dump, type, &info, nullptr, nullptr);
        CloseHandle (dump);
    }

    // the calls that led there, with their names where the program's symbols say them
    const HANDLE process = GetCurrentProcess();
    SymSetOptions (SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_FAIL_CRITICAL_ERRORS);
    char searchPath[2048] {};
    toUtf8 (s.exeDir, searchPath, (int) sizeof (searchPath));
    const bool symbols = SymInitialize (process, searchPath, TRUE) != FALSE;
    const size_t stackFrom = s.used;
    add ("\r\nThe calls that led there, the last first:\r\n");
    CONTEXT c = *ctx;
    STACKFRAME64 f {};
    f.AddrPC.Offset = c.Rip;
    f.AddrPC.Mode = AddrModeFlat;
    f.AddrFrame.Offset = c.Rbp;
    f.AddrFrame.Mode = AddrModeFlat;
    f.AddrStack.Offset = c.Rsp;
    f.AddrStack.Mode = AddrModeFlat;
    const HANDLE thread = OpenThread (THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, s.crashedThread);
    // a function that called itself without end is one line and a count, so what called it first is still there
    DWORD64 last = 0;
    int same = 0, shown = 0;
    char cause[600] {};
    for (int i = 0; i < 20000 && shown < 64; ++i)
    {
        if (! StackWalk64 (IMAGE_FILE_MACHINE_AMD64, process, thread != nullptr ? thread : GetCurrentThread(), &f, &c, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr))
            break;
        if (f.AddrPC.Offset == 0) break;
        if (f.AddrPC.Offset == last)
        {
            ++same;
            continue;
        }
        if (same > 0) add ("  ... the same call %d more times\r\n", same);
        same = 0;
        last = f.AddrPC.Offset;
        addFrame (process, f.AddrPC.Offset, i > 0, cause, sizeof (cause));
        ++shown;
    }
    if (same > 0) add ("  ... the same call %d more times\r\n", same);
    if (thread != nullptr) CloseHandle (thread);
    if (symbols) SymCleanup (process);
    if (cause[0] != 0) add ("\r\nCaused in: %s\r\n", cause);
    add ("\r\nThis report and the .dmp file of the same name stay on this computer. Nothing was sent anywhere.\r\n");
    writeFile (s.textPath, s.text + stackFrom, s.used - stackFrom, true);

    // and a line in the log, so it is in the story of the day
    char line[600] {};
    char name[260] {};
    const wchar_t* slash = wcsrchr (s.textPath, L'\\');
    toUtf8 (slash != nullptr ? slash + 1 : s.textPath, name, (int) sizeof (name));
    const int n = _snprintf_s (line, sizeof (line), _TRUNCATE, "%04u-%02u-%02u %02u:%02u:%02u  Crashed: %s in %s. Report: %s\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                               t.wSecond, s.why != nullptr ? s.why : kindOf (rec->ExceptionCode), where.name, name);
    if (n > 0) writeFile (s.log, line, (size_t) n, true);
}

DWORD WINAPI writer (LPVOID)
{
    auto& s = state();
    WaitForSingleObject (s.wake, INFINITE);
    writeEverything();
    SetEvent (s.done);
    return 0;
}

void report (EXCEPTION_POINTERS* e, const char* why, DWORD code)
{
    auto& s = state();
    if (s.crashing.exchange (true))
    {
        // a second one: another thread at the same moment, or the writing itself. The first report is the one.
        if (GetCurrentThreadId() != s.writerThread && s.done != nullptr) WaitForSingleObject (s.done, 30000);
        TerminateProcess (GetCurrentProcess(), code);
        return;
    }
    s.crashedThread = GetCurrentThreadId();
    s.why = why;
    if (e == nullptr)
    {
        RtlCaptureContext (&s.context);
        s.record = {};
        s.record.ExceptionCode = code;
        s.record.ExceptionAddress = reinterpret_cast<PVOID> (s.context.Rip);
        s.made.ExceptionRecord = &s.record;
        s.made.ContextRecord = &s.context;
        e = &s.made;
    }
    s.pointers = e;
    if (s.wake != nullptr && s.done != nullptr && GetCurrentThreadId() != s.writerThread)
    {
        SetEvent (s.wake);
        WaitForSingleObject (s.done, 60000);
    }
    else
        writeEverything();
    // quietly, so Windows does not offer to send it anywhere
    TerminateProcess (GetCurrentProcess(), code);
}

LONG WINAPI onException (EXCEPTION_POINTERS* e)
{
    report (e, nullptr, e != nullptr && e->ExceptionRecord != nullptr ? e->ExceptionRecord->ExceptionCode : 0xE0000000);
    return EXCEPTION_EXECUTE_HANDLER;
}

void onTerminate()
{
    auto& s = state();
    if (auto ex = std::current_exception())
    {
        try
        {
            std::rethrow_exception (ex);
        }
        catch (const std::exception& x)
        {
            _snprintf_s (s.detail, sizeof (s.detail), _TRUNCATE, "the exception said \"%s\"", x.what());
        }
        catch (...)
        {
            strcpy_s (s.detail, "an exception of a kind that says nothing");
        }
    }
    report (nullptr, "std::terminate: an exception nothing caught, or one thrown where none may be", 0xE0000001);
    std::abort();
}
void onPureCall()
{
    report (nullptr, "a pure virtual function was called (an object used after it was destroyed?)", 0xE0000002);
}
void onInvalidParameter (const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
{
    report (nullptr, "a C runtime function was given something it cannot take", 0xE0000003);
}
void onAbort (int)
{
    report (nullptr, "abort() was called", 0xE0000004);
}

}

void install (const juce::File& f, const juce::String& version)
{
    auto& s = state();
    if (isInstalled.load()) return;
    folderFile() = f;
    f.createDirectory();
    wcsncpy_s (s.dir, (f.getFullPathName() + "\\").toWideCharPointer(), _TRUNCATE);
    const auto log = logFile();
    // a long story is cut: the older half goes to a file of its own
    if (log.getSize() > 1024 * 1024)
    {
        const auto old = f.getChildFile ("Loopblade log (older).txt");
        old.deleteFile();
        log.moveFileTo (old);
    }
    wcsncpy_s (s.log, log.getFullPathName().toWideCharPointer(), _TRUNCATE);
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    wcsncpy_s (s.exeDir, (exe.getFullPathName() + "\\").toWideCharPointer(), _TRUNCATE);
    GetWindowsDirectoryW (s.windowsDir, MAX_PATH);
    (juce::String ("Loopblade ") + version + ", " + juce::SystemStats::getOperatingSystemName() + ", " + juce::SystemStats::getCpuModel() + ", " +
     juce::String (juce::SystemStats::getMemorySizeInMegabytes() / 1024) + " GB of memory")
        .copyToUTF8 (s.about, sizeof (s.about));
    s.mainThread = GetCurrentThreadId();
    s.wake = CreateEventW (nullptr, FALSE, FALSE, nullptr);
    s.done = CreateEventW (nullptr, TRUE, FALSE, nullptr);
    DWORD id = 0;
    if (const HANDLE t = CreateThread (nullptr, 1 << 20, writer, nullptr, 0, &id); t != nullptr)
    {
        s.writerThread = id;
        CloseHandle (t);
    }
    // room for the handler, should the main thread run out of stack
    ULONG guarantee = 64 * 1024;
    SetThreadStackGuarantee (&guarantee);
    SetUnhandledExceptionFilter (onException);
    std::set_terminate (onTerminate);
    _set_purecall_handler (onPureCall);
    _set_invalid_parameter_handler (onInvalidParameter);
    _set_abort_behavior (0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    signal (SIGABRT, onAbort);
    isInstalled = true;
    {
        const juce::ScopedLock l (logLock());
        log.appendText ("\n---- " + juce::String (s.about) + ", started " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S") + "\n", false, false, "\n");
    }
}

bool installed()
{
    return isInstalled.load();
}

juce::File folder()
{
    return folderFile();
}

juce::File logFile()
{
    return folderFile() == juce::File() ? juce::File() : folderFile().getChildFile ("Loopblade log.txt");
}

void keepWatching()
{
    // a plug-in may put a crash handler of its own in place of this one
    if (! isInstalled.load()) return;
    if (const auto was = SetUnhandledExceptionFilter (onException); was != onException && was != nullptr) note ("A plug-in had put its own crash handler in place of Loopblade's; Loopblade's is back");
}

void note (const juce::String& what)
{
    auto& s = state();
    const auto now = juce::Time::getCurrentTime();
    const auto line = now.formatted ("%H:%M:%S") + "  " + what.replaceCharacters ("\r\n", "  ");
    const int i = s.nextNote.fetch_add (1) % kNotes;
    line.copyToUTF8 (s.notes[i], kNoteSize);
    if (! isInstalled.load()) return;
    const juce::ScopedLock l (logLock());
    logFile().appendText (now.formatted ("%Y-%m-%d ") + line + "\n", false, false, "\n");
}

}
