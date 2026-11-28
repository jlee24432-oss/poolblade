// A column of labelled controls, used by every section of Settings.
#pragma once
#include "App/Help.h"
#include "App/Theme.h"

namespace lb
{
// A row that knows how tall it wants to be at a width.
struct Sized
{
    virtual ~Sized() = default;
    virtual int heightFor (int width) const = 0;
};

class Form : public juce::Component
{
public:
    Form (const juce::String& heading, const juce::String& intro) : title (heading), text (intro) {}

    template <typename C>
    C* add (std::unique_ptr<C> c, const juce::String& label, const juce::String& info, int height = 38)
    {
        auto* raw = c.get();
        if (label.isNotEmpty() && raw->getTitle().isEmpty()) raw->setTitle (label);
        if (info.isNotEmpty()) setInfo (*raw, info);
        addAndMakeVisible (*raw);
        rows.push_back ({ std::move (c), label, height });
        return raw;
    }
    juce::ToggleButton* toggle (const juce::String& label, const juce::String& info, bool on, std::function<void (bool)> f)
    {
        auto* b = add (std::make_unique<juce::ToggleButton> (label), {}, info, 32);
        b->setToggleState (on, juce::dontSendNotification);
        b->onClick = [b, f] { f (b->getToggleState()); };
        return b;
    }
    juce::TextButton* button (const juce::String& label, const juce::String& info, std::function<void()> f)
    {
        auto* b = add (std::make_unique<juce::TextButton> (label), {}, info, 40);
        b->onClick = std::move (f);
        return b;
    }
    juce::Slider* slider (const juce::String& label, const juce::String& info, double lo, double hi, double step, double v, std::function<void (double)> f)
    {
        auto* s = add (std::make_unique<juce::Slider>(), label, info);
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 24);
        s->setRange (lo, hi, step);
        s->setValue (v, juce::dontSendNotification);
        s->onValueChange = [s, f] { f (s->getValue()); };
        return s;
    }
    juce::ComboBox* choice (const juce::String& label, const juce::String& info, const juce::StringArray& items, int index, std::function<void (int)> f)
    {
        auto* c = add (std::make_unique<juce::ComboBox>(), label, info);
        c->addItemList (items, 1);
        c->setSelectedItemIndex (index, juce::dontSendNotification);
        c->onChange = [c, f] { f (c->getSelectedItemIndex()); };
        return c;
    }
    int layout (int width)
    {
        int y = 50 + (text.isEmpty() ? 0 : textHeight (width));
        for (auto& r : rows)
        {
            const int left = r.label.isEmpty() ? 16 : std::min (240, width / 3) + 16;
            int w = width - left - 16;
            if (dynamic_cast<juce::TextButton*> (r.component.get()) != nullptr) w = std::min (w, 360);
            if (dynamic_cast<juce::Slider*> (r.component.get()) != nullptr || dynamic_cast<juce::ComboBox*> (r.component.get()) != nullptr) w = std::min (w, 380);
            int h = r.height;
            if (auto* sized = dynamic_cast<const Sized*> (r.component.get())) h = sized->heightFor (w) + 6;
            r.component->setBounds (left, y, w, h - 6);
            y += h;
        }
        return y + 20;
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (col::ink);
        g.setFont (uiFont (24, true));
        g.drawText (title, 16, 10, getWidth() - 32, 34, juce::Justification::centredLeft);
        words (getWidth()).draw (g, juce::Rectangle<int> (16, 48, getWidth() - 32, 600).toFloat());
        g.setColour (col::ink);
        g.setFont (uiFont (15, true));
        for (auto& r : rows)
            if (r.label.isNotEmpty())
                g.drawFittedText (r.label, 16, r.component->getY(), std::min (240, getWidth() / 3) - 4, r.component->getHeight(), juce::Justification::centredLeft, 2, 0.8f);
    }
    virtual void tick() {}
    std::function<void()> relayout;

protected:
    struct Row
    {
        std::unique_ptr<juce::Component> component;
        juce::String label;
        int height;
    };
    std::vector<Row> rows;
    juce::String title, text;

private:
    juce::TextLayout words (int width) const
    {
        juce::AttributedString a;
        a.append (text, uiFont (15), col::inkSoft);
        juce::TextLayout l;
        l.createLayout (a, (float) width - 32);
        return l;
    }
    int textHeight (int width) const { return (int) words (width).getHeight() + 12; }
};
}
