#pragma once
// Shared drawing helpers for the compact groovebox plugins (BEAT-8, GRAIN-6): black rubber-key panels,
// red 7-segment display, knobs with coloured rings, 16-key step row.
#include "LoopbladeSkin.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace aira
{
using juce::Colour;
using juce::Rectangle;

const Colour kPanel (lbskin::tone (0xff1b1c1e)), kPanelHi (lbskin::tone (0xff26282b)), kInk (lbskin::tone (0xffd8d8d8)), kInkDim (lbskin::tone (0xff8a8c90));
const Colour kOrange (lbskin::tone (0xffff6a1a)), kOrangeHi (lbskin::tone (0xffff8a3a)), kRedSeg (lbskin::tone (0xffff2a2a)), kKeyBase (lbskin::tone (0xff2b2d31));

inline juce::Font font (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
}

inline int segBits (juce::juce_wchar c)
{
    switch (c)
    {
        case '0': case 'O': return 63; case '1': case 'I': return 6; case '2': return 91; case '3': return 79;
        case '4': return 102; case '5': case 'S': case 's': return 109; case '6': return 125; case '7': return 7;
        case '8': case 'B': return 127; case '9': return 111; case '-': return 64; case '_': return 8;
        case 'A': case 'a': return 119; case 'b': return 124; case 'C': return 57; case 'c': return 88;
        case 'd': case 'D': return 94; case 'E': case 'e': return 121; case 'F': case 'f': return 113;
        case 'G': case 'g': return 61; case 'H': return 118; case 'h': return 116; case 'L': case 'l': return 56;
        case 'n': case 'N': return 84; case 'o': return 92; case 'P': case 'p': return 115; case 'r': case 'R': return 80;
        case 't': case 'T': return 120; case 'U': case 'u': case 'V': case 'v': return 62; case 'y': case 'Y': return 110;
        case 'i': return 4; case 'J': case 'j': return 30; case 'q': case 'Q': return 103;
        default: return 0;
    }
}

// red LED 7-segment display, `cells` digits, right-aligned, '.' attaches to the previous digit
inline void draw7Seg (juce::Graphics& g, Rectangle<float> r, const juce::String& text, int cells = 4)
{
    g.setColour (lbskin::tone (0xff0d0d0f));
    g.fillRoundedRectangle (r, 3.0f);
    struct Cell { juce::juce_wchar c = ' '; bool dot = false; };
    std::vector<Cell> parsed;
    for (auto ch : text)
    {
        if (ch == '.' && ! parsed.empty() && ! parsed.back().dot) parsed.back().dot = true;
        else parsed.push_back ({ ch, false });
    }
    std::vector<Cell> c ((size_t) cells);
    const int n = (int) parsed.size();
    for (int i = 0; i < juce::jmin (cells, n); ++i) c[(size_t) (cells - juce::jmin (cells, n) + i)] = parsed[(size_t) (n - juce::jmin (cells, n) + i)];

    const float pad = r.getHeight() * 0.16f, h = r.getHeight() - pad * 2, pitch = (r.getWidth() - pad * 2) / cells, w = pitch * 0.72f, t = w * 0.17f;
    for (int i = 0; i < cells; ++i)
    {
        const float x = r.getX() + pad + i * pitch + pitch * 0.08f, y = r.getY() + pad, hh = h * 0.5f;
        const int bits = segBits (c[(size_t) i].c);
        auto seg = [&] (int bit, Rectangle<float> s)
        {
            g.setColour ((bits & bit) ? kRedSeg : lbskin::tone (0xff2a0c0c));
            g.fillRoundedRectangle (s, t * 0.45f);
        };
        seg (1, { x + t * 0.6f, y, w - t * 1.2f, t });
        seg (2, { x + w - t, y + t * 0.6f, t, hh - t * 0.9f });
        seg (4, { x + w - t, y + hh + t * 0.3f, t, hh - t * 0.9f });
        seg (8, { x + t * 0.6f, y + h - t, w - t * 1.2f, t });
        seg (16, { x, y + hh + t * 0.3f, t, hh - t * 0.9f });
        seg (32, { x, y + t * 0.6f, t, hh - t * 0.9f });
        seg (64, { x + t * 0.6f, y + hh - t * 0.5f, w - t * 1.2f, t });
        g.setColour (c[(size_t) i].dot ? kRedSeg : lbskin::tone (0xff2a0c0c));
        g.fillEllipse (x + w + t * 0.4f, y + h - t, t, t);
    }
}

// black knob with optional coloured ring and value pointer; norm in 0..1
inline void drawKnob (juce::Graphics& g, juce::Point<float> c, float r, float norm, Colour ring = Colour(), const juce::String& label = {})
{
    if (! ring.isTransparent())
    {
        g.setColour (ring);
        g.drawEllipse (c.x - r - 4, c.y - r - 4, (r + 4) * 2, (r + 4) * 2, 2.6f);
    }
    // value arc
    juce::Path arc;
    const float a0 = -2.4f, a1 = a0 + 4.8f * juce::jlimit (0.0f, 1.0f, norm);
    arc.addCentredArc (c.x, c.y, r + 1.5f, r + 1.5f, 0.0f, a0, a1, true);
    g.setColour (kOrange.withAlpha (0.55f));
    g.strokePath (arc, juce::PathStrokeType (1.6f));
    g.setColour (lbskin::tone (0x66000000));
    g.fillEllipse (c.x - r + 1.5f, c.y - r + 3, r * 2, r * 2);
    g.setGradientFill (juce::ColourGradient (lbskin::tone (0xff3a3c40), c.x - r * 0.4f, c.y - r * 0.6f, lbskin::tone (0xff0e0f10), c.x + r * 0.5f, c.y + r, true));
    g.fillEllipse (c.x - r, c.y - r, r * 2, r * 2);
    g.setColour (lbskin::tone (0x30ffffff));
    g.drawEllipse (c.x - r, c.y - r, r * 2, r * 2, 0.8f);
    const float a = a0 + 4.8f * juce::jlimit (0.0f, 1.0f, norm);
    g.setColour (lbskin::tone (0xffeeeeee));
    g.drawLine (c.x + std::sin (a) * r * 0.35f, c.y - std::cos (a) * r * 0.35f, c.x + std::sin (a) * r * 0.85f, c.y - std::cos (a) * r * 0.85f, 2.0f);
    if (label.isNotEmpty())
    {
        g.setColour (kInk);
        g.setFont (font (8.5f, true));
        g.drawText (label, Rectangle<float> (c.x - 40, c.y + r + 6, 80, 11), juce::Justification::centred);
    }
}

// rubber button: dark cap, label in orange or white, optional lit glow, optional small label below (shift function)
inline void drawButton (juce::Graphics& g, Rectangle<float> r, const juce::String& text, bool lit, bool down,
                        Colour textCol = kOrange, const juce::String& below = {}, Colour face = lbskin::tone (0xff2a2c30))
{
    if (! down)
    {
        g.setColour (lbskin::tone (0x80000000));
        g.fillRoundedRectangle (r.translated (0, 2.5f), 4.0f);
    }
    else r = r.translated (0, 1.5f);
    if (lit) face = face.interpolatedWith (kOrange, 0.25f);
    g.setGradientFill (juce::ColourGradient (face.brighter (0.12f), 0, r.getY(), face.darker (0.2f), 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (lbskin::tone (0x22ffffff));
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 0.8f);
    g.setColour (lit ? kOrangeHi : textCol);
    g.setFont (font (juce::jlimit (7.0f, 10.0f, r.getHeight() * 0.36f), true));
    g.drawFittedText (text, r.reduced (3, 2).toNearestInt(), juce::Justification::centred, 2, 0.8f);
    if (below.isNotEmpty())
    {
        g.setColour (kInk);
        g.setFont (font (8.0f, true));
        g.drawText (below, Rectangle<float> (r.getX() - 10, r.getBottom() + 4, r.getWidth() + 20, 10), juce::Justification::centred);
    }
}

// rubber step key: translucent cap that glows orange (lit) or white (playhead)
inline void drawKey (juce::Graphics& g, Rectangle<float> r, const juce::String& text, int state, bool down)
{
    // state: 0 off, 1 lit orange, 2 white (playhead / special), 3 dim orange
    g.setColour (lbskin::tone (0x90000000));
    g.fillRoundedRectangle (r.translated (0, down ? 1.0f : 3.0f), 3.0f);
    if (down) r = r.translated (0, 1.5f);
    g.setColour (lbskin::tone (0xff111214));
    g.fillRoundedRectangle (r, 3.0f);
    auto cap = r.reduced (3.0f).withTrimmedBottom (r.getHeight() * 0.28f);
    Colour c = state == 1 ? kOrange : state == 2 ? lbskin::tone (0xfff4f4f0) : state == 3 ? kOrange.withAlpha (0.35f) : lbskin::tone (0xff3a3d42);
    g.setGradientFill (juce::ColourGradient (c.brighter (0.15f), 0, cap.getY(), c.darker (0.15f), 0, cap.getBottom(), false));
    g.fillRoundedRectangle (cap, 2.5f);
    if (state == 1 || state == 2)
    {
        g.setColour (c.withAlpha (0.25f));
        g.fillRoundedRectangle (cap.expanded (3.0f), 4.0f);
    }
    auto lab = cap.withSizeKeepingCentre (cap.getWidth() * 0.62f, cap.getHeight() * 0.52f);
    g.setColour (lbskin::tone (0xff141414));
    g.fillRect (lab);
    g.setColour (state == 2 ? lbskin::tone (0xffffffff) : lbskin::tone (0xffe8e8e8));
    g.setFont (font (8.5f, true));
    g.drawText (text, lab, juce::Justification::centred);
}

inline void drawBody (juce::Graphics& g, float W, float H, Colour stripe, const juce::String& name, const juce::String& sub)
{
    g.fillAll (lbskin::tone (0xff0b0b0c));
    const Rectangle<float> body (6, 6, W - 12, H - 12);
    g.setColour (stripe);
    g.fillRoundedRectangle (body, 18.0f);
    g.setColour (stripe.darker (0.25f));
    g.fillRoundedRectangle (body.withTrimmedTop (body.getHeight() - 30), 18.0f);
    const auto top = body.withTrimmedBottom (34);
    g.setGradientFill (juce::ColourGradient (kPanelHi, 0, top.getY(), kPanel, 0, top.getBottom(), false));
    g.fillRoundedRectangle (top, 18.0f);
    g.setColour (lbskin::tone (0x18ffffff));
    g.drawRoundedRectangle (top.reduced (1.0f), 18.0f, 1.0f);
    // brand-free name plate
    g.setColour (lbskin::tone (0xffeeeeee));
    g.setFont (juce::Font (juce::FontOptions (22.0f, juce::Font::bold)).withHorizontalScale (1.1f));
    g.drawText (name, Rectangle<float> (34, 16, 220, 26), juce::Justification::centredLeft);
    g.setColour (kInkDim);
    g.setFont (font (8.5f, true));
    g.drawText (sub, Rectangle<float> (36, 40, 220, 11), juce::Justification::centredLeft);
}
} // namespace aira
