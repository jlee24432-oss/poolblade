// The Loopblade look for the Homebrew plug-ins: every colour they draw goes through tone(), which keeps what each
// colour means (a surface, writing, a light, a group colour) and moves it into Loopblade's dark glass and neon.
// Each plug-in names its own light (LB_SKIN_HUE, 0..1) and whether it was drawn light (LB_SKIN_LIGHT).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <atomic>
#include <cmath>

#ifndef LB_SKIN_HUE
 #define LB_SKIN_HUE 0.52f
#endif
#ifndef LB_SKIN_LIGHT
 #define LB_SKIN_LIGHT 0
#endif

namespace lbskin
{
constexpr float kHue = LB_SKIN_HUE;
constexpr bool kLight = LB_SKIN_LIGHT != 0;

inline juce::Colour toneUncached (juce::Colour c)
{
    const float h = c.getHue(), s = c.getSaturationHSL(), l = c.getLightness();
    const auto a = c.getAlpha();
    const bool surface = s < 0.3f || l < (kLight ? 0.3f : 0.16f) || (kLight && l > 0.7f) || l > 0.93f;
    if (surface)
    {
        // panels go dark blue-black, writing goes white with a cool edge
        float v = kLight ? 1.0f - l : l;
        if (! kLight && v < 0.6f) v *= 0.4f + 0.6f * (v / 0.6f) * (v / 0.6f);
        v = 0.035f + 0.93f * v;
        const float sat = v < 0.5f ? 0.55f * (1.0f - v * 1.4f) : 0.25f;
        return juce::Colour::fromHSL (0.555f, juce::jlimit (0.0f, 1.0f, sat), v, a);
    }
    // lights: warm brand colours become this plug-in's own light; the rest keep their hue and turn neon
    const bool warm = h < 0.175f || h > 0.94f;
    const float hue = warm ? kHue : h;
    return juce::Colour::fromHSL (hue, juce::jlimit (0.78f, 1.0f, s * 1.25f), juce::jlimit (0.5f, 0.68f, l), a);
}

// colours repeat every frame: a small table keeps it cheap (15 bits of colour, alpha kept as is)
inline juce::Colour tone (juce::Colour c)
{
    static std::array<std::atomic<juce::uint32>, 32768> table {};
    const auto rgb = c.getARGB();
    const int key = (int) (((rgb >> 9) & 0x7c00) | ((rgb >> 6) & 0x3e0) | ((rgb >> 3) & 0x1f));
    auto v = table[(size_t) key].load (std::memory_order_relaxed);
    if (v == 0)
    {
        v = toneUncached (c.withAlpha ((juce::uint8) 255)).getARGB() | 0xff000000u;
        table[(size_t) key].store (v, std::memory_order_relaxed);
    }
    return juce::Colour (v).withAlpha (c.getAlpha());
}
inline juce::Colour tone (juce::uint32 argb) { return tone (juce::Colour (argb)); }
inline juce::Colour tone (int argb) { return tone (juce::Colour ((juce::uint32) argb)); }

// pictures in the plug-ins (panels, knobs) get the same treatment once, when they load
inline juce::Image toneImage (juce::Image src)
{
    if (! src.isValid()) return src;
    auto img = src.convertedToFormat (juce::Image::ARGB);
    img.duplicateIfShared();
    juce::Image::BitmapData d (img, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < d.height; ++y)
        for (int x = 0; x < d.width; ++x)
        {
            const auto p = d.getPixelColour (x, y);
            if (p.getAlpha() == 0) continue;
            d.setPixelColour (x, y, tone (p.withAlpha ((juce::uint8) 255)).withAlpha (p.getAlpha()));
        }
    return img;
}

// The frame Loopblade draws around its own panels: cut corners and a thin line of light. It sits on top of the
// plug-in's window and never takes a click.
class Frame final : public juce::Component, private juce::ComponentListener
{
public:
    explicit Frame (juce::Component& owner) : who (owner)
    {
        setInterceptsMouseClicks (false, false);
        setAlwaysOnTop (true);
        owner.addAndMakeVisible (this);
        owner.addComponentListener (this);
        fit();
    }
    ~Frame() override
    {
        if (! gone) who.removeComponentListener (this);
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        const float cut = juce::jmin (14.0f, r.getWidth() * 0.03f);
        // the corners are cut away
        g.setColour (juce::Colour (0xff05080c));
        for (int i = 0; i < 4; ++i)
        {
            juce::Path t;
            const float x = (i & 1) ? r.getRight() : r.getX(), y = (i & 2) ? r.getBottom() : r.getY();
            const float dx = (i & 1) ? -cut : cut, dy = (i & 2) ? -cut : cut;
            t.addTriangle (x, y, x + dx, y, x, y + dy);
            g.fillPath (t);
        }
        juce::Path edge;
        edge.startNewSubPath (r.getX() + cut, r.getY() + 0.75f);
        edge.lineTo (r.getRight() - cut, r.getY() + 0.75f);
        edge.lineTo (r.getRight() - 0.75f, r.getY() + cut);
        edge.lineTo (r.getRight() - 0.75f, r.getBottom() - cut);
        edge.lineTo (r.getRight() - cut, r.getBottom() - 0.75f);
        edge.lineTo (r.getX() + cut, r.getBottom() - 0.75f);
        edge.lineTo (r.getX() + 0.75f, r.getBottom() - cut);
        edge.lineTo (r.getX() + 0.75f, r.getY() + cut);
        edge.closeSubPath();
        const auto light = juce::Colour::fromHSL (kHue, 1.0f, 0.6f, 1.0f);
        g.setColour (light.withAlpha (0.18f));
        g.strokePath (edge, juce::PathStrokeType (4.0f));
        g.setColour (light.withAlpha (0.85f));
        g.strokePath (edge, juce::PathStrokeType (1.3f));
    }

private:
    void componentMovedOrResized (juce::Component&, bool, bool) override { fit(); }
    void componentBeingDeleted (juce::Component&) override
    {
        gone = true;
        delete this;
    }
    bool gone = false;
    void componentChildrenChanged (juce::Component&) override { toFront (false); }
    void fit()
    {
        setBounds (who.getLocalBounds());
        toFront (false);
    }
    juce::Component& who;
};

// The plug-in windows call this as they open.
template <typename Editor>
Editor* framed (Editor* e)
{
    if (e != nullptr) new Frame (*e);
    return e;
}
}
