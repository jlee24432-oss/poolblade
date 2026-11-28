#include "LoopbladeSkin.h"
#include "Skin.h"
#include "BinaryData.h"
using namespace juce;

namespace skin
{
const Colour rarity[5] = { Colour (lbskin::tone (0xffb9c7d1)), Colour (lbskin::tone (0xff7dff4a)), Colour (lbskin::tone (0xff22b8ff)), Colour (lbskin::tone (0xffb85cff)), Colour (lbskin::tone (0xffff8f1f)) };
const Colour part[5] = { amber, Colour (lbskin::tone (0xff8a5cff)), cyan, magenta, acid };

Font font (float h, bool condensed)
{
    return Font (FontOptions ("Bahnschrift", h, Font::bold).withHorizontalScale (condensed ? 0.86f : 1.0f));
}
Font mono (float h)
{
    return Font (FontOptions ("Consolas", h, Font::bold));
}

namespace
{
// A night skyline seen through the rain, drawn once.
Image makeCity()
{
    Image img (Image::RGB, 640, 420, false);
    Graphics g (img);
    g.setGradientFill (ColourGradient (lbskin::tone (0xff05070d), 0, 0, lbskin::tone (0xff2a0c2c), 0, 420, false));
    g.fillAll();
    Random r (11);
    for (int layer = 0; layer < 3; ++layer)
    {
        const float base = 150.0f + 60.0f * (float) layer;
        const Colour body = Colour (lbskin::tone (0xff0a0f1a)).interpolatedWith (Colour (lbskin::tone (0xff35163f)), 0.6f - 0.28f * (float) layer);
        for (float x = -20; x < 660;)
        {
            const float w = 22 + r.nextFloat() * 46, h = 60 + r.nextFloat() * (170 - 20.0f * (float) layer), top = base + 120 - h;
            g.setColour (body);
            g.fillRect (x, top, w, 420 - top);
            g.setColour (body.brighter (0.25f));
            g.fillRect (x, top, 1.5f, 420 - top);
            if (r.nextInt (3) == 0)
            {
                g.setColour (body.darker (0.2f));
                g.fillRect (x + w * 0.4f, top - 18, 2.0f, 18.0f);
                g.setColour (red.withAlpha (0.8f));
                g.fillEllipse (x + w * 0.4f - 1, top - 20, 4, 4);
            }
            for (float wy = top + 7; wy < 400; wy += 9)
                for (float wx = x + 4; wx < x + w - 5; wx += 7)
                    if (r.nextFloat() < 0.16f + 0.05f * (float) layer)
                    {
                        const int k = r.nextInt (9);
                        g.setColour ((k == 0 ? magenta : k == 1 ? cyan : lbskin::tone (0xffffc46b)).withAlpha (0.16f + 0.4f * r.nextFloat()));
                        g.fillRect (wx, wy, 3.2f, 4.2f);
                    }
            x += w + r.nextFloat() * 9;
        }
        g.setGradientFill (ColourGradient (lbskin::tone (0x00ff2d8e), 0, base - 60, lbskin::tone (0x26c02a7a), 0, 420, false));
        g.fillRect (0, (int) base - 60, 640, 480);
    }
    return img;
}

Image makeGrain()
{
    Image img (Image::ARGB, 160, 160, true);
    Image::BitmapData px (img, Image::BitmapData::writeOnly);
    Random r (5);
    float streak[160];
    for (auto& s : streak) s = r.nextFloat();
    for (int y = 0; y < 160; ++y)
        for (int x = 0; x < 160; ++x)
        {
            const float v = 0.6f * streak[y] + 0.4f * r.nextFloat() - 0.5f;
            px.setPixelColour (x, y, (v > 0 ? lbskin::tone (juce::Colours::white) : lbskin::tone (juce::Colours::black)).withAlpha (std::abs (v) * 0.13f));
        }
    return img;
}
}

Art::Art()
{
    panel[0] = lbskin::toneImage (ImageCache::getFromMemory (BinaryData::panel_deck_jpg, BinaryData::panel_deck_jpgSize));
    panel[1] = lbskin::toneImage (ImageCache::getFromMemory (BinaryData::panel_fx_jpg, BinaryData::panel_fx_jpgSize));
    panel[2] = lbskin::toneImage (ImageCache::getFromMemory (BinaryData::panel_ripper_jpg, BinaryData::panel_ripper_jpgSize));
    knob = lbskin::toneImage (ImageCache::getFromMemory (BinaryData::knob_png, BinaryData::knob_pngSize));
    cat = ImageCache::getFromMemory (BinaryData::cat_png, BinaryData::cat_pngSize);
    city = makeCity();
    grain = makeGrain();
}

Path cut (Rectangle<float> r, float c)
{
    c = jmin (c, r.getWidth() * 0.4f, r.getHeight() * 0.4f);
    Path p;
    p.startNewSubPath (r.getX() + c, r.getY());
    p.lineTo (r.getRight(), r.getY());
    p.lineTo (r.getRight(), r.getBottom() - c);
    p.lineTo (r.getRight() - c, r.getBottom());
    p.lineTo (r.getX(), r.getBottom());
    p.lineTo (r.getX(), r.getY() + c);
    p.closeSubPath();
    return p;
}

void glow (Graphics& g, const Path& p, Colour c, float strength)
{
    if (strength <= 0.01f) return;
    for (int i = 0; i < 3; ++i)
    {
        g.setColour (c.withAlpha (jlimit (0.0f, 1.0f, strength * (0.10f + 0.05f * (float) i))));
        g.strokePath (p, PathStrokeType (9.0f - 3.0f * (float) i, PathStrokeType::curved));
    }
    g.setColour (c.interpolatedWith (lbskin::tone (juce::Colours::white), 0.35f).withAlpha (jmin (1.0f, strength)));
    g.strokePath (p, PathStrokeType (1.3f));
}

void text (Graphics& g, const String& s, Rectangle<float> r, float h, Colour c, Justification j, float glowAmount)
{
    g.setFont (font (h));
    if (glowAmount > 0)
    {
        g.setColour (c.withAlpha (0.22f * glowAmount));
        for (auto d : { Point<float> (-1.4f, 0), Point<float> (1.4f, 0), Point<float> (0, -1.4f), Point<float> (0, 1.4f) }) g.drawText (s, r + d, j, false);
        g.setColour (c.interpolatedWith (lbskin::tone (juce::Colours::white), 0.3f));
    }
    else
    {
        g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.7f));
        g.drawText (s, r.translated (0, 1.2f), j, false);
        g.setColour (c);
    }
    g.drawText (s, r, j, false);
}

void screenText (Graphics& g, const String& s, Rectangle<float> r, float h, Colour c, Justification j)
{
    g.setFont (mono (h));
    g.setColour (c.withAlpha (0.18f));
    g.drawText (s, r.translated (0.8f, 0.6f), j, false);
    g.setColour (c);
    g.drawText (s, r, j, false);
}

void plate (Graphics& g, Rectangle<float> r, Colour accent, bool lit, bool down, const Art& art, float corner)
{
    if (down) r = r.translated (0, 1.2f);
    const auto p = cut (r, corner);
    g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.55f));
    g.fillPath (p, AffineTransform::translation (0, down ? 1.0f : 2.6f));
    const Colour body = lit ? accent.interpolatedWith (Colour (lbskin::tone (0xff10141a)), 0.62f) : Colour (lbskin::tone (0xff20262e));
    g.setGradientFill (ColourGradient (body.brighter (down ? 0.02f : 0.22f), r.getX(), r.getY(), body.darker (0.55f), r.getX(), r.getBottom(), false));
    g.fillPath (p);
    g.saveState();
    g.reduceClipRegion (p);
    g.setTiledImageFill (art.grain, (int) r.getX(), (int) r.getY(), 1.0f);
    g.fillRect (r);
    if (lit)
    {
        g.setGradientFill (ColourGradient (accent.withAlpha (0.5f), r.getCentreX(), r.getCentreY(), accent.withAlpha (0.0f), r.getRight() + 8, r.getCentreY(), true));
        g.fillRect (r);
    }
    g.restoreState();
    g.setColour (lbskin::tone (juce::Colours::white).withAlpha (down ? 0.06f : 0.20f));
    g.drawLine (r.getX() + corner, r.getY() + 0.8f, r.getRight() - 1, r.getY() + 0.8f, 1.2f);
    g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.75f));
    g.strokePath (p, PathStrokeType (1.4f));
    if (lit)
        glow (g, cut (r.reduced (1.2f), corner), accent, 0.75f);
    else
    {
        g.setColour (accent.withAlpha (0.35f));
        g.drawLine (r.getX() + 2, r.getBottom() - 1.6f, r.getX() + jmin (22.0f, r.getWidth() * 0.35f), r.getBottom() - 1.6f, 1.6f);
    }
}

void lamp (Graphics& g, float x, float y, float s, Colour c, bool on)
{
    g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.8f));
    g.fillRect (x - 1, y - 1, s + 2, s * 0.7f + 2);
    if (on)
    {
        const float cx = x + s * 0.5f, cy = y + s * 0.35f;
        g.setGradientFill (ColourGradient (c.withAlpha (0.45f), cx, cy, c.withAlpha (0.0f), cx + s * 1.1f, cy, true));
        g.fillEllipse (cx - s * 1.1f, cy - s * 1.1f, s * 2.2f, s * 2.2f);
    }
    g.setColour (on ? c.interpolatedWith (lbskin::tone (juce::Colours::white), 0.4f) : c.withMultipliedBrightness (0.22f));
    g.fillRect (x, y, s, s * 0.7f);
}

void knob (Graphics& g, Point<float> c, float radius, float value, Colour colour, const Art& art, bool bipolar, int leds)
{
    value = jlimit (0.0f, 1.0f, value);
    // a ring of small lights
    const float ring = radius + jmax (4.0f, radius * 0.17f), dot = jmax (1.1f, radius * 0.055f);
    for (int i = 0; i < leds; ++i)
    {
        const float t = (float) i / (float) (leds - 1), a = -2.4f + 4.8f * t;
        const bool on = bipolar ? (t >= jmin (0.5f, value) - 0.001f && t <= jmax (0.5f, value) + 0.001f) : t <= value + 0.001f && value > 0.001f;
        const Point<float> p (c.x + std::sin (a) * ring, c.y - std::cos (a) * ring);
        if (on)
        {
            g.setColour (colour.withAlpha (0.22f));
            g.fillEllipse (p.x - dot * 2.6f, p.y - dot * 2.6f, dot * 5.2f, dot * 5.2f);
        }
        g.setColour (on ? colour.interpolatedWith (lbskin::tone (juce::Colours::white), 0.35f) : colour.withMultipliedBrightness (0.16f));
        g.fillEllipse (p.x - dot, p.y - dot, dot * 2, dot * 2);
    }
    const int frames = art.knob.getHeight() / jmax (1, art.knob.getWidth()), size = art.knob.getWidth();
    g.setOpacity (1.0f);
    g.drawImage (art.knob, (int) (c.x - radius), (int) (c.y - radius), (int) (2 * radius), (int) (2 * radius), 0, roundToInt (value * (float) (frames - 1)) * size, size, size);
}

void meter (Graphics& g, Rectangle<float> r, float level, int segments)
{
    const float db = level > 0.001f ? 20.0f * std::log10 (level) : -60.0f, full = jlimit (0.0f, 1.0f, (db + 48) / 48);
    const float w = r.getWidth() / (float) segments;
    for (int i = 0; i < segments; ++i)
    {
        const float t = (float) i / (float) (segments - 1);
        const Colour c = t > 0.93f ? red : t > 0.75f ? amber : cyan;
        g.setColour (t <= full && full > 0.01f ? c : c.withMultipliedBrightness (0.18f));
        g.fillRect (r.getX() + (float) i * w, r.getY(), w - 1.2f, r.getHeight());
    }
}
}
