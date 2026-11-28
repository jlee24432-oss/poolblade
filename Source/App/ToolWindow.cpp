#include "App/ToolWindow.h"

namespace lb
{
namespace
{
// The tool on Loopblade's own backdrop, so it looks as it did on its blade, with the controller's outline over it.
class Holder final : public juce::Component
{
public:
    explicit Holder (std::unique_ptr<Page> p) : page (std::move (p))
    {
        addAndMakeVisible (*page);
        setSize (1180, 760);
        nav.onMoved = [this] { repaint(); };
    }
    void paint (juce::Graphics& g) override { drawBackdrop (g, getLocalBounds(), page->accent); }
    void paintOverChildren (juce::Graphics& g) override
    {
        if (nav.visible)
            if (const auto r = nav.focusBounds(); ! r.isEmpty()) drawFocus (g, r.toFloat().expanded (1), 8);
    }
    void resized() override { page->setBounds (getLocalBounds()); }
    void mouseDown (const juce::MouseEvent&) override { hideFocus(); }
    void hideFocus()
    {
        if (nav.visible) nav.visible = false, repaint();
    }
    std::unique_ptr<Page> page;
    Navigator nav { *this };
};
}

const std::vector<ToolPlugin>& toolPlugins()
{
    static const std::vector<ToolPlugin> all { { "House", "Chords, bass and drums that go together; listens to your song and fills its gaps" },
                                               { "Dubstep", "Bass ideas with growls and drops, then the whole song" } };
    return all;
}

std::unique_ptr<Page> makeToolPage (const juce::String& name, Studio& s, Shell& sh)
{
    if (name == "House") return makeHousePage (s, sh);
    if (name == "Dubstep") return makeDubstepPage (s, sh);
    return {};
}

ToolWindow::ToolWindow (Studio& s, std::unique_ptr<Page> p)
    : juce::DocumentWindow (p->getName(), col::panelDark, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton), studio (s)
{
    tool = p.get();
    setName (p->getName());
    setTitle (p->getName() + " (plug-in)");
    setUsingNativeTitleBar (true);
    auto* holder = new Holder (std::move (p));
    nav = &holder->nav;
    nav->onBack = [this] { closeButtonPressed(); };      // B or Escape puts it away, as it leaves a plug-in's window
    setContentOwned (holder, true);
    setResizable (true, false);
    setResizeLimits (760, 520, 3000, 2000);
    centreWithSize (getWidth(), getHeight());
    studio.addListener (this);
    tool->refresh();
    setWantsKeyboardFocus (true);
    setVisible (true);
}

ToolWindow::~ToolWindow()
{
    studio.removeListener (this);
}

bool ToolWindow::keyPressed (const juce::KeyPress& k)
{
    const int code = k.getKeyCode();
    const bool plain = ! k.getModifiers().isAnyModifierKeyDown();
    if (plain)
    {
        NavAction a {};
        bool mine = true;
        if (code == juce::KeyPress::upKey) a = NavAction::up;
        else if (code == juce::KeyPress::downKey) a = NavAction::down;
        else if (code == juce::KeyPress::leftKey) a = NavAction::left;
        else if (code == juce::KeyPress::rightKey) a = NavAction::right;
        else if (code == juce::KeyPress::returnKey) a = NavAction::accept;
        else if (code == juce::KeyPress::escapeKey) a = NavAction::back;
        else mine = false;
        if (mine)
        {
            nav->visible = true;
            nav->act (a);
            if (auto* c = getContentComponent()) c->repaint();
            return true;
        }
    }
    return onKey != nullptr && onKey (k);
}

void ToolWindow::studioChanged()
{
    if (isVisible()) tool->refresh();
}

void ToolWindow::studioTick()
{
    if (isVisible()) tool->tick();
}

void ToolWindow::libraryChanged()
{
    tool->libraryChanged();
}
}
