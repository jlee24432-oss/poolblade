// Moving around without a mouse. The same actions come from a controller and from the keyboard.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace lb
{
enum class NavAction
{
    up,
    down,
    left,
    right,
    accept,      // A, Enter
    back,        // B, Escape
    alt,         // X
    menu,        // Y
    more,        // right stick up / down: adjust
    less
};

// A component with its own cursor: grids, the piano roll, the playlist.
class NavClient
{
public:
    virtual ~NavClient() = default;
    virtual bool navAction (NavAction) = 0;                            // false lets focus move on
    virtual juce::Rectangle<int> navBounds() const { return {}; }      // what to outline, or empty for the whole component
    virtual juce::String navHint() const { return {}; }                // "A Toggle   X Delete"
};

inline void markNav (juce::Component& c)
{
    c.getProperties().set ("nav", true);
}

class Navigator
{
public:
    explicit Navigator (juce::Component& r) : root (r) {}
    void setScope (juce::Component* c) { scope = c; }      // an overlay takes over
    juce::Component* focused() const;
    void focus (juce::Component*);
    void focusFirst();
    void act (NavAction);
    juce::Rectangle<int> focusBounds() const;      // in root coordinates
    juce::String hint() const;
    bool holdable() const { return dynamic_cast<juce::Slider*> (focused()) != nullptr && ! adjusting; }
    bool hold (bool);      // while held, directions change the value; letting go tells whether any did
    bool isHolding() const { return holding; }
    bool visible = false;      // shown once a pad or key has been used
    std::function<void()> onMoved;
    std::function<void()> onBack;
    static std::vector<juce::Component*> candidates (juce::Component&);

private:
    void move (int dx, int dy);
    juce::Component& area() const { return scope != nullptr ? *scope : root; }
    juce::Component& root;
    juce::Component::SafePointer<juce::Component> scope, current;
    bool adjusting = false, holding = false, heldMoved = false;
};
}
