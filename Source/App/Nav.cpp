#include "App/Nav.h"
#include "App/TempoBox.h"
#include <cmath>
#include <functional>
#include <limits>

namespace lb
{
namespace
{
bool isTarget (juce::Component& c)
{
    return c.getProperties().contains ("nav") || dynamic_cast<juce::Button*> (&c) != nullptr || dynamic_cast<juce::Slider*> (&c) != nullptr ||
           dynamic_cast<juce::ComboBox*> (&c) != nullptr || dynamic_cast<juce::TextEditor*> (&c) != nullptr;
}

juce::KeyPress keyFor (NavAction a)
{
    switch (a)
    {
        case NavAction::up: return juce::KeyPress (juce::KeyPress::upKey);
        case NavAction::down: return juce::KeyPress (juce::KeyPress::downKey);
        case NavAction::left: return juce::KeyPress (juce::KeyPress::leftKey);
        case NavAction::right: return juce::KeyPress (juce::KeyPress::rightKey);
        case NavAction::accept: return juce::KeyPress (juce::KeyPress::returnKey);
        default: return juce::KeyPress (juce::KeyPress::escapeKey);
    }
}
}

std::vector<juce::Component*> Navigator::candidates (juce::Component& c)
{
    std::vector<juce::Component*> out;
    for (auto* child : c.getChildren())
    {
        if (! child->isVisible() || ! child->isEnabled() || child->getProperties().contains ("nonav")) continue;
        if (isTarget (*child))
            out.push_back (child);
        else
        {
            const auto inner = candidates (*child);
            out.insert (out.end(), inner.begin(), inner.end());
        }
    }
    return out;
}

juce::Component* Navigator::focused() const
{
    if (current == nullptr || ! current->isShowing() || ! current->isEnabled()) return nullptr;
    if (scope != nullptr && ! scope->isParentOf (current)) return nullptr;
    return current;
}

void Navigator::focus (juce::Component* c)
{
    adjusting = false;
    current = c;
    if (c != nullptr)
        if (auto* vp = c->findParentComponentOfClass<juce::Viewport>())
        {
            const auto r = vp->getViewedComponent()->getLocalArea (c, c->getLocalBounds());
            auto pos = vp->getViewPosition();
            if (r.getBottom() > pos.y + vp->getViewHeight()) pos.y = r.getBottom() - vp->getViewHeight() + 8;
            if (r.getY() < pos.y) pos.y = std::max (0, r.getY() - 8);
            if (r.getRight() > pos.x + vp->getViewWidth()) pos.x = r.getRight() - vp->getViewWidth() + 8;
            if (r.getX() < pos.x) pos.x = std::max (0, r.getX() - 8);
            vp->setViewPosition (pos);
        }
    if (onMoved) onMoved();
}

void Navigator::focusFirst()
{
    juce::Component* best = nullptr;
    float score = std::numeric_limits<float>::max();
    for (auto* c : candidates (area()))
    {
        const auto r = root.getLocalArea (c, c->getLocalBounds());
        const float s = (float) r.getY() * 3 + (float) r.getX() - (c->getProperties().contains ("navFirst") ? 1e6f : 0.0f);
        if (s < score)
        {
            score = s;
            best = c;
        }
    }
    focus (best);
}

juce::Rectangle<int> Navigator::focusBounds() const
{
    auto* c = focused();
    if (c == nullptr) return {};
    auto r = c->getLocalBounds();
    if (auto* n = dynamic_cast<NavClient*> (c))
        if (const auto inner = n->navBounds(); ! inner.isEmpty()) r = inner;
    return root.getLocalArea (c, r);
}

juce::String Navigator::hint() const
{
    if (auto* n = dynamic_cast<NavClient*> (focused()))
        if (const auto h = n->navHint(); h.isNotEmpty()) return h;
    if (dynamic_cast<juce::Slider*> (focused()) != nullptr) return adjusting ? "A Done   Left/Right Change" : "Hold A and push to change   Right stick Nudge";
    return "A Select   B Back   LB RB Blades   Start Play   Back Stop, hold to record";
}

void Navigator::move (int dx, int dy)
{
    auto* from = focused();
    if (from == nullptr)
    {
        focusFirst();
        return;
    }
    const auto here = focusBounds().toFloat();
    juce::Component* best = nullptr;
    float score = std::numeric_limits<float>::max();
    for (auto* c : candidates (area()))
    {
        if (c == from) continue;
        const auto r = root.getLocalArea (c, c->getLocalBounds()).toFloat();
        const auto d = r.getCentre() - here.getCentre();
        const float along = dx != 0 ? d.x * (float) dx : d.y * (float) dy;
        if (along <= 1) continue;
        // gaps between edges matter more than centres, so wide things are reachable
        const float gap = dx != 0 ? std::max (0.0f, dx > 0 ? r.getX() - here.getRight() : here.getX() - r.getRight())
                                  : std::max (0.0f, dy > 0 ? r.getY() - here.getBottom() : here.getY() - r.getBottom());
        const float side =
            dx != 0 ? std::max ({ 0.0f, r.getY() - here.getBottom(), here.getY() - r.getBottom() }) : std::max ({ 0.0f, r.getX() - here.getRight(), here.getX() - r.getRight() });
        const float off = std::abs (dx != 0 ? d.y : d.x);
        const float s = gap + along * 0.2f + side * 3 + off * 0.35f + (side > 0 ? 220.0f : 0.0f);      // what is straight ahead comes first
        if (s < score)
        {
            score = s;
            best = c;
        }
    }
    if (best != nullptr) focus (best);
}

bool Navigator::hold (bool on)
{
    holding = on;
    const bool was = heldMoved;
    heldMoved = false;
    return was;
}

void Navigator::act (NavAction a)
{
    visible = true;
    // menus and dialogs are driven with the keys they already understand
    if (auto* modal = juce::Component::getCurrentlyModalComponent())
    {
        modal->keyPressed (keyFor (a));
        return;
    }
    auto* c = focused();
    if (c == nullptr && a != NavAction::back)
    {
        focusFirst();
        return;
    }
    if (auto* n = dynamic_cast<NavClient*> (c))
        if (n->navAction (a))
        {
            if (onMoved) onMoved();
            return;
        }
    if (auto* s = dynamic_cast<juce::Slider*> (c))
    {
        const double step = s->getInterval() > 0 ? s->getInterval() : (s->getMaximum() - s->getMinimum()) / 50;
        const bool mine = adjusting || holding;
        const bool grow = a == NavAction::more || (mine && (a == NavAction::right || a == NavAction::up));
        const bool shrink = a == NavAction::less || (mine && (a == NavAction::left || a == NavAction::down));
        if (grow || shrink)
        {
            heldMoved = heldMoved || holding;
            if (auto* t = dynamic_cast<TempoBox*> (s))
            {
                t->step (grow ? 1 : -1);
                return;
            }
            s->setValue (s->getValue() + (grow ? step : -step), juce::sendNotificationSync);
            return;
        }
        if (a == NavAction::accept || (adjusting && a == NavAction::back))
        {
            adjusting = ! adjusting;
            if (onMoved) onMoved();
            return;
        }
        if (a == NavAction::alt)
        {
            s->setValue (s->getDoubleClickReturnValue(), juce::sendNotificationSync);
            return;
        }
    }
    if (auto* b = dynamic_cast<juce::ComboBox*> (c))
        if (a == NavAction::accept)
        {
            b->showPopup();
            return;
        }
    if (auto* t = dynamic_cast<juce::TextEditor*> (c))
        if (a == NavAction::accept)
        {
            t->grabKeyboardFocus();
            return;
        }
    switch (a)
    {
        case NavAction::up: move (0, -1); break;
        case NavAction::down: move (0, 1); break;
        case NavAction::left: move (-1, 0); break;
        case NavAction::right: move (1, 0); break;
        case NavAction::accept:
            if (auto* b = dynamic_cast<juce::Button*> (c)) b->triggerClick();
            break;
        case NavAction::back:
            if (onBack) onBack();
            break;
        default: break;
    }
}
}
