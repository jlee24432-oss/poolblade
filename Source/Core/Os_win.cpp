#include "Core/Os.h"
#include <string>
#include <vector>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <avrt.h>

#pragma comment(lib, "avrt.lib")

namespace lb::os
{
void endNow (int code)
{
    TerminateProcess (GetCurrentProcess(), (UINT) code);
    for (;;) Sleep (1000);      // never reached: TerminateProcess does not come back
}

void paceThisThread (Pace p)
{
    SetThreadPriority (GetCurrentThread(), p == Pace::lowest ? THREAD_PRIORITY_LOWEST : p == Pace::belowNormal ? THREAD_PRIORITY_BELOW_NORMAL : THREAD_PRIORITY_ABOVE_NORMAL);
}

juce::File userData() { return juce::File::getSpecialLocation (juce::File::windowsLocalAppData); }

juce::File shippedWith (const juce::File& program) { return program.getParentDirectory(); }

juce::File userPlugins (const juce::String& kind) { return userData().getChildFile ("Programs").getChildFile ("Common").getChildFile (kind); }

juce::StringArray sharedPlugins (const juce::String& kind)
{
    juce::StringArray out;
    out.add (juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("Common Files").getChildFile (kind).getFullPathName());
    out.addIfNotAlreadyThere ("C:\\Program Files\\Common Files\\" + kind);
    return out;
}

juce::StringArray oldVst2Folders()
{
    return { "C:\\Program Files\\VstPlugins", "C:\\Program Files\\Steinberg\\VstPlugins", "C:\\Program Files\\Common Files\\VST2", "C:\\Program Files\\VSTPlugins" };
}

bool exists (const juce::String& path)
{
    return GetFileAttributesW (path.toWideCharPointer()) != INVALID_FILE_ATTRIBUTES;
}

bool inCloud (const juce::String& path)
{
    const auto a = GetFileAttributesW (path.toWideCharPointer());
    return a != INVALID_FILE_ATTRIBUTES && (a & (FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_OFFLINE)) != 0;
}

juce::Array<juce::File> removableDrives()
{
    juce::Array<juce::File> found;
    const auto mask = GetLogicalDrives();
    for (int i = 2; i < 26; ++i)
        if ((mask >> i & 1) != 0)
        {
            const juce::String root = juce::String::charToString ((juce::juce_wchar) ('A' + i)) + ":\\";
            if (GetDriveTypeW (root.toWideCharPointer()) == DRIVE_REMOVABLE) found.add (juce::File (root));
        }
    return found;
}

bool list (const juce::String& folder, const juce::StringArray& endings, const std::function<bool (const Entry&)>& each)
{
    std::vector<std::wstring> ends;
    for (auto& e : endings) ends.emplace_back (e.toWideCharPointer());
    // names are compared before anything is made of them: most files on a computer are not wanted
    const auto wanted = [&ends] (const wchar_t* n, size_t len)
    {
        if (len >= 2 && n[0] == L'.' && n[1] == L'_') return false;
        for (auto& e : ends)
            if (len > e.size() && _wcsicmp (n + len - e.size(), e.c_str()) == 0) return true;
        return false;
    };
    WIN32_FIND_DATAW d;
    const auto pattern = (folder.startsWith ("\\\\") ? juce::String() : juce::String ("\\\\?\\")) + folder + "\\*";
    const HANDLE h = FindFirstFileExW (pattern.toWideCharPointer(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return false;
    do
    {
        Entry e;
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            e.folder = true;
            e.elsewhere = (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (d.dwReserved0 == IO_REPARSE_TAG_SYMLINK || d.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);
        }
        else
        {
            if (! wanted (d.cFileName, wcslen (d.cFileName))) continue;
            e.size = ((juce::int64) d.nFileSizeHigh << 32) | d.nFileSizeLow;
            e.time = (((juce::int64) d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime) / 10000;
            e.cloud = (d.dwFileAttributes & (FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_RECALL_ON_OPEN)) != 0;
        }
        e.name = juce::String (d.cFileName);
        if (! each (e)) break;
    } while (FindNextFileW (h, &d));
    FindClose (h);
    return true;
}

void* makeSemaphore (int most)
{
    return CreateSemaphoreW (nullptr, 0, most, nullptr);
}

void freeSemaphore (void* s)
{
    CloseHandle (s);
}

void wake (void* s, int howMany)
{
    ReleaseSemaphore (s, (LONG) howMany, nullptr);
}

void sleepOn (void* s)
{
    WaitForSingleObject (s, INFINITE);
}

void* beginAudioWork()
{
    DWORD task = 0;
    const auto handle = AvSetMmThreadCharacteristicsW (L"Pro Audio", &task);
    if (handle != nullptr) AvSetMmThreadPriority (handle, AVRT_PRIORITY_HIGH);
    return handle;
}

void endAudioWork (void* handle)
{
    if (handle != nullptr) AvRevertMmThreadCharacteristics (handle);
}
}
