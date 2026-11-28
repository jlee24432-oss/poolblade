// Loopblade's own song-making plug-ins (House and Dubstep): each opens in a window of its own, as a plug-in does,
// and keeps working on the song while it is open. Closing the window only hides it: what it was doing stays.
#pragma once
#include "App/Nav.h"
#include "App/Pages.h"

namespace lb
{
class ToolWindow final : public juce::DocumentWindow, private Studio::Watcher
{
public:
    ToolWindow (Studio&, std::unique_ptr<Page>);
    ~ToolWindow() override;
    void closeButtonPressed() override { setVisible (false); }
    Page& page() { return *tool; }
    Navigator& navigator() { return *nav; }      // the controller moves around in here while it is in front
    // keys it has no use for go to the main window, so Space, Ctrl+Z, Ctrl+K and the rest work here too
    std::function<bool (const juce::KeyPress&)> onKey;
    std::function<bool (bool)> onKeyState;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool down) override { return onKeyState != nullptr && onKeyState (down); }

private:
    void studioChanged() override;
    void studioTick() override;
    void libraryChanged() override;
    Studio& studio;
    Page* tool = nullptr;           // owned by the content
    Navigator* nav = nullptr;       // so is this
};

// The tools that are plug-ins now, by name, and what each is.
struct ToolPlugin
{
    const char* name;
    const char* blurb;
};
const std::vector<ToolPlugin>& toolPlugins();
std::unique_ptr<Page> makeToolPage (const juce::String& name, Studio&, Shell&);
}
