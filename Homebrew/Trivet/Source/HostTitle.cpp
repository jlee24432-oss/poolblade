// Live only passes a plugin its track's name after a rename, but it always titles the plugin's own window "Device/Track".
// This reads the title of the window TRIVET is already sitting in, and nothing else.
#include <juce_core/juce_core.h>
#if ! JUCE_WINDOWS
// Elsewhere the name is left as the host gave it.
juce::String hostWindowTitle (void*) { return {}; }
#else
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>

juce::String hostWindowTitle (void* nativeHandle)
{
    if (nativeHandle == nullptr) return {};
    HWND root = GetAncestor ((HWND) nativeHandle, GA_ROOT); DWORD pid = 0;
    if (root == nullptr || root == (HWND) nativeHandle) return {};
    GetWindowThreadProcessId (root, &pid); if (pid != GetCurrentProcessId()) return {};
    wchar_t t[512] {}; GetWindowTextW (root, t, 511); return juce::String (t);
}
#endif
