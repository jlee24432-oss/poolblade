// The tempo: hold and drag up or down for whole steps, double-click to type any number. With a controller, hold A and push up or down.
#pragma once
#include "App/Theme.h"

namespace lb
{
class TempoBox final : public juce::Slider
{
public:
    TempoBox()
    {
        setSliderStyle (juce::Slider::RotaryVerticalDrag);      // drawn and dragged here
        setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        getProperties().set ("wholeSteps", true);      // one at a time, with keys and controllers too
        addChildComponent (edit);
        edit.setInputRestrictions (8, "0123456789.");
        edit.setJustification (juce::Justification::centred);
        edit.getProperties().set ("nonav", true);
        edit.onReturnKey = [this] { finish (true); };
        edit.onEscapeKey = [this] { finish (false); };
        edit.onFocusLost = [this] { finish (true); };
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }
    std::function<void()> onDone;      // a drag or a step is over
    // to the next whole number
    void step (int by) { setValue (by > 0 ? std::floor (getValue() + 1e-6) + by : std::ceil (getValue() - 1e-6) + by, juce::sendNotificationSync); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        from = getValue();
        if (e.mods.isRightButtonDown()) type();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (edit.isVisible() || e.mods.isRightButtonDown()) return;
        const int by = (int) std::lround (-e.getDistanceFromDragStartY() / 4.0);
        if (by == 0 && ! moved) return;
        moved = true;
        setValue (std::round (from) + by, juce::sendNotificationSync);
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        moved = false;
        if (onDone) onDone();
    }
    void mouseDoubleClick (const juce::MouseEvent&) override { type(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        if (w.deltaY != 0) step (w.deltaY > 0 ? 1 : -1);
    }
    bool isDragging() const { return moved; }
    void type()
    {
        edit.setText (text(), juce::dontSendNotification);
        edit.setVisible (true);
        edit.grabKeyboardFocus();
        edit.selectAll();
    }
    juce::String text() const { return juce::String (getValue(), 2).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); }
    void resized() override { edit.setBounds (getLocalBounds().reduced (2)); }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 6);
        auto r = getLocalBounds().reduced (8, 2);
        const auto arrows = r.removeFromRight (12).toFloat();
        for (const bool up : { true, false })
        {
            juce::Path t;
            const auto a = arrows.withSizeKeepingCentre (9, 6).translated (0, up ? -7.0f : 7.0f);
            if (up)
                t.addTriangle (a.getX(), a.getBottom(), a.getRight(), a.getBottom(), a.getCentreX(), a.getY());
            else
                t.addTriangle (a.getX(), a.getY(), a.getRight(), a.getY(), a.getCentreX(), a.getBottom());
            g.setColour (isMouseOverOrDragging() ? col::greenLight : col::textSoft);
            g.fillPath (t);
        }
        const auto words = r.removeFromRight (30);
        g.setColour (col::textSoft);
        g.setFont (uiFont (12, true));
        g.drawText ("BPM", words, juce::Justification::centred);
        g.setColour (isMouseButtonDown() ? col::greenLight : col::white);
        g.setFont (uiFont (21, true));
        g.drawFittedText (text(), r, juce::Justification::centred, 1, 0.6f);
    }

private:
    void finish (bool take)
    {
        if (! edit.isVisible()) return;
        edit.setVisible (false);
        if (const double v = edit.getText().getDoubleValue(); take && v > 0) setValue (juce::jlimit (getMinimum(), getMaximum(), v), juce::sendNotificationSync);
        if (onDone) onDone();
        repaint();
    }
    juce::TextEditor edit;
    double from = 120;
    bool moved = false;
};
}
