// A plain window of the system's own for a CLAP plug-in to draw in, and what CLAP calls that kind of window.
// The system's own: ClapWindow_win.cpp.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace lb
{
class ClapWindow
{
public:
    static const char* api();      // "win32" on Windows
    ClapWindow (int width, int height);      // in the screen's own pixels
    ~ClapWindow();
    juce::Component& holder();      // shows the window wherever it is put
    void attach();                  // once the holder is on screen
    void* handle() const;           // what the plug-in is given as its parent

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
