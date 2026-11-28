// Moving between sections: two still pictures and a blade that sweeps between them, and the name of where one has come.
#pragma once
#include "App/Theme.h"

namespace lb
{
// Opaque while it moves, so that nothing under it has to be drawn again, and nothing shows through.
class SlideCover final : public juce::Component
{
public:
    static constexpr double kSeconds = 0.26;
    SlideCover()
    {
        setOpaque (true);
        setInterceptsMouseClicks (false, false);
        setVisible (false);
    }
    // Pictures of the whole window; right: the blade comes from the right.
    void begin (juce::Image was, juce::Image now_, float pixels, bool right, float from, float to, juce::Colour c)
    {
        before = std::move (was);
        after = std::move (now_);
        scale = pixels;
        fromRight = right;
        x0 = from;
        x1 = to;
        colour = c;
        began = juce::Time::getMillisecondCounterHiRes();
        strip = {};
        setVisible (true);
        advance();
    }
    // With two blades by the edge: they turn as the section changes. shift 1: one on, -1: one back, 0: they fade across.
    void turnBlades (juce::Rectangle<float> area, float tabWidth, int shift)
    {
        strip = area;
        tab = tabWidth;
        turn = shift;
        repaint();
    }
    // false when it is over
    bool advance()
    {
        if (! isVisible()) return false;
        const double t = juce::jlimit (0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - began) / (kSeconds * 1000));
        done = (float) (1 - std::pow (1 - t, 3));
        repaint();
        return t < 1;
    }
    void end()
    {
        setVisible (false);
        before = after = {};
    }
    const juce::Image& latest() const { return after; }
    float progress() const { return done; }
    void paint (juce::Graphics& g) override
    {
        // on whole pixels of the screen, so that the pictures stay sharp
        const auto snap = [this] (float v) { return std::round (v * scale) / scale; };
        const float x = snap (x0 + (x1 - x0) * done - (float) getX()), w = (float) getWidth(), h = (float) getHeight();
        const float drift = snap ((1 - done) * 46) * (fromRight ? 1.0f : -1.0f);
        const auto place = [this] (float dx) { return juce::AffineTransform::scale (1 / scale).translated (dx - (float) getX(), (float) -getY()); };
        {
            juce::Graphics::ScopedSaveState s (g);
            if (g.reduceClipRegion (fromRight ? juce::Rectangle<float> (0, 0, x, h).getSmallestIntegerContainer()
                                              : juce::Rectangle<float> (x, 0, w - x, h).getSmallestIntegerContainer()))
                g.drawImageTransformed (before, place (0));
        }
        {
            juce::Graphics::ScopedSaveState s (g);
            const auto mine = (fromRight ? juce::Rectangle<float> (x, 0, w - x, h) : juce::Rectangle<float> (0, 0, x, h)).toNearestInt();
            if (g.reduceClipRegion (mine))
            {
                // what the drift leaves open at the far side is already as it will be
                g.drawImageTransformed (after, place (0));
                if (std::abs (drift) >= 1 / scale)
                {
                    g.reduceClipRegion (juce::Rectangle<float> (std::min (x0, x1) - (float) getX(), 0, std::abs (x1 - x0), h).toNearestInt());
                    g.drawImageTransformed (after, place (drift));
                }
            }
        }
        if (! strip.isEmpty())
        {
            // the blades go round: the old ones move along and out, the new ones come in and light up
            juce::Graphics::ScopedSaveState s (g);
            const auto local = strip.translated ((float) -getX(), (float) -getY());
            if (g.reduceClipRegion (local.getSmallestIntegerContainer()))
            {
                g.setColour (col::themed (0xff05080d));
                g.fillRect (local);
                const float along = snap (tab * (float) turn);
                g.drawImageTransformed (before, place (-along * done));
                g.setOpacity (done);
                g.drawImageTransformed (after, place (along * (1 - done)));
            }
        }
        if (done >= 1) return;
        // the blade's edge, alight, fading as it lands
        const float light = 1 - done * done;
        juce::ColourGradient glow (colour.withAlpha (0.0f), x - 26, 0, colour.withAlpha (0.0f), x + 26, 0, false);
        glow.addColour (0.5, colour.withAlpha (0.45f * light));
        g.setGradientFill (glow);
        g.fillRect (x - 26, 0.0f, 52.0f, h);
        g.setColour (colour.withAlpha (light));
        g.fillRect (x - 1, 0.0f, 2.0f, h);
    }

private:
    juce::Image before, after;
    juce::Rectangle<float> strip;
    float tab = 0;
    int turn = 0;
    float scale = 1, x0 = 0, x1 = 0, done = 1;
    bool fromRight = true;
    juce::Colour colour;
    double began = 0;
};

// Where one has come, for a second.
class SlideName final : public juce::Component
{
public:
    static constexpr double kSeconds = 1.0;
    SlideName()
    {
        setInterceptsMouseClicks (false, false);
        setAccessible (false);
        setVisible (false);
    }
    void show (const juce::String& n, Icon i, juce::Colour c)
    {
        name = n;
        icon = i;
        colour = c;
        began = juce::Time::getMillisecondCounterHiRes();
        setVisible (true);
        toFront (false);
        shown = -1;
        advance();
    }
    void advance()
    {
        if (! isVisible()) return;
        const double t = (juce::Time::getMillisecondCounterHiRes() - began) * 0.001;
        if (t >= kSeconds)
        {
            setVisible (false);
            return;
        }
        float a = (float) juce::jlimit (0.0, 1.0, std::min ((t + 0.02) / 0.1, (kSeconds - t) / 0.35));
        if (theme().reduceMotion) a = 1;
        if (a == shown) return;      // nothing to draw while it only waits
        shown = a;
        repaint();
    }
    juce::String getShown() const { return isVisible() ? name : juce::String(); }
    void place (juce::Rectangle<int> area)
    {
        const int w = std::min (340, area.getWidth() - 20);
        setBounds (area.withSizeKeepingCentre (w, 92).translated (0, -area.getHeight() / 8));
    }
    void paint (juce::Graphics& g) override
    {
        const float a = std::max (0.0f, shown);
        const auto r = getLocalBounds().toFloat().reduced (4);
        juce::Path p;
        constexpr float cut = 14;
        p.startNewSubPath (r.getX() + cut, r.getY());
        p.lineTo (r.getRight(), r.getY());
        p.lineTo (r.getRight(), r.getBottom() - cut);
        p.lineTo (r.getRight() - cut, r.getBottom());
        p.lineTo (r.getX(), r.getBottom());
        p.lineTo (r.getX(), r.getY() + cut);
        p.closeSubPath();
        g.setColour (col::themed (0xff060a10).withAlpha ((theme().highContrast ? 0.95f : 0.62f) * a));
        g.fillPath (p);
        g.setColour (colour.withAlpha (0.25f * a));
        g.strokePath (p, juce::PathStrokeType (5));
        g.setColour (colour.withAlpha (a));
        g.strokePath (p, juce::PathStrokeType (1.6f));
        g.setFont (uiFont (32, true));
        const auto words = name.toUpperCase();
        const float text = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), words), wide = std::min (r.getWidth() - 24, text + 46), x = r.getCentreX() - wide / 2;
        drawIcon (g, icon, { x, r.getCentreY() - 16, 32, 32 }, colour.interpolatedWith (col::white, 0.45f).withAlpha (a));
        g.setColour (col::white.withAlpha (a));
        g.drawFittedText (words, juce::Rectangle<float> (x + 46, r.getY(), wide - 46, r.getHeight()).toNearestInt(), juce::Justification::centredLeft, 1, 0.6f);
    }

private:
    juce::String name;
    Icon icon = Icon::note;
    juce::Colour colour;
    float shown = 0;
    double began = 0;
};
}