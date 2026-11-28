#include "LoopbladeSkin.h"
#include "EditorStyle.h"

void Punch12Editor::drawBody (juce::Graphics& g)
{
    const Rectangle<float> body (0, 0, W, H);
    g.setGradientFill (juce::ColourGradient (kBodyTop, 0, 280, kBody, 0, H, false));
    g.fillRect (body);

    // top edge connector strip
    g.setColour (kStrip);
    g.fillRect (0.0f, 0.0f, W, 20.0f);
    g.setColour (juce::Colour (0xff1f4a5e));
    g.drawHorizontalLine (19, 0, W);
    auto tab = [&] (float x, float w, Colour c, Colour t, const char* s)
    {
        g.setColour (c);
        g.fillRect (x, 1.0f, w, 18.0f);
        g.setColour (t);
        g.setFont (font (6.5f));
        g.drawText (s, Rectangle<float> (x, 8, w, 10), juce::Justification::centred);
    };
    tab (20, 44, juce::Colour (0xff14232e), kInk, "OUTPUT");
    g.setColour (juce::Colour (0xff2a4a5a)); g.drawRect (20.0f, 1.0f, 44.0f, 18.0f, 0.6f);
    tab (110, 44, kOrange, lbskin::tone (juce::Colours::white), "INPUT");
    g.setColour (kBlack); g.fillRect (175.0f, 1.0f, 110.0f, 18.0f);
    g.setColour (lbskin::tone (juce::Colours::white)); g.setFont (font (6.5f));
    g.drawText ("SYNC", Rectangle<float> (180, 8, 50, 10), juce::Justification::centred);
    g.drawText ("MIDI", Rectangle<float> (230, 8, 50, 10), juce::Justification::centred);
    g.setFont (font (4.5f));
    g.drawText ("I   O", Rectangle<float> (195, 2, 20, 6), juce::Justification::centred);
    g.drawText ("I   O", Rectangle<float> (245, 2, 20, 6), juce::Justification::centred);
    tab (349, 44, lbskin::tone (0xff6f6f6f), lbskin::tone (juce::Colours::white), "USB");
    g.setColour (kOrange); g.fillRect (440.0f, 0.0f, 7.0f, 6.0f);
    g.setColour (kInk); g.setFont (font (6.0f));
    g.drawText ("POWER", Rectangle<float> (420, 9, 46, 9), juce::Justification::centred);

    // label plate
    // full-width name plate (no speaker)
    g.setColour (kLabel);
    g.fillRect (0.0f, 20.0f, W, kDispTop - 20.0f);
    g.setColour (juce::Colour (0xff1f4a5e));
    g.drawHorizontalLine ((int) kDispTop - 1, 0, W);
    g.setColour (juce::Colour (0xff2c5a70));
    for (auto pt : { juce::Point<float> (8, 28), juce::Point<float> (W - 8, 28), juce::Point<float> (8, kDispTop - 8), juce::Point<float> (W - 8, kDispTop - 8) })
        g.drawEllipse (pt.x - 3.5f, pt.y - 3.5f, 7, 7, 0.8f);

    g.setColour (kInk);
    g.setFont (juce::Font (juce::FontOptions (28.0f, juce::Font::plain)).withHorizontalScale (1.05f));
    g.drawText ("PUNCH-12", Rectangle<float> (22, 26, 220, 32), juce::Justification::centredLeft);
    g.setColour (kOrange);
    g.setFont (font (13.0f));
    g.drawText ("groovebox", Rectangle<float> (23, 56, 150, 16), juce::Justification::centredLeft);
    g.setColour (kInk.withAlpha (0.55f));
    g.setFont (font (7.5f));
    g.drawText ("48 PAD SAMPLER COMPOSER", Rectangle<float> (23, 78, 200, 12), juce::Justification::centredLeft);

    // display glass (taller screen)
    const float dh = kDispBot - kDispTop;
    g.setGradientFill (juce::ColourGradient (lbskin::tone (0xff141414), 0, kDispTop, lbskin::tone (0xff070707), 0, kDispBot, false));
    g.fillRect (0.0f, kDispTop, W, dh);
    g.setColour (lbskin::tone (0x08ffffff));
    g.fillRect (0.0f, kDispTop, W, dh * 0.25f);
    g.setColour (lbskin::tone (0xff6fa6cf));
    g.drawHorizontalLine ((int) kDispBot, 0, W);
}

void Punch12Editor::draw7Seg (juce::Graphics& g, const juce::String& text, float x, float y, float w, float h, float pitch)
{
    // parse into up to 4 cells with optional trailing dots
    struct Cell { juce::juce_wchar c = ' '; bool dot = false; };
    Cell cells[4];
    std::vector<Cell> parsed;
    for (auto ch : text)
    {
        if (ch == '.' && ! parsed.empty() && ! parsed.back().dot) parsed.back().dot = true;
        else parsed.push_back ({ ch, false });
    }
    const int nCells = (int) parsed.size();
    for (int i = 0; i < juce::jmin (4, nCells); ++i) cells[4 - juce::jmin (4, nCells) + i] = parsed[(size_t) (nCells - juce::jmin (4, nCells) + i)];

    const float t = w * 0.16f;
    const Colour on (lbskin::tone (0xfff6f5f0)), off (lbskin::tone (0xff1c1c1c));
    for (int i = 0; i < 4; ++i)
    {
        const float cx = x + i * pitch;
        const int bits = segBits (cells[i].c);
        auto seg = [&] (int bit, Rectangle<float> r)
        {
            g.setColour ((bits & bit) ? on : off);
            g.fillRoundedRectangle (r, t * 0.45f);
        };
        const float hh = h * 0.5f;
        seg (1, { cx + t * 0.6f, y, w - t * 1.2f, t });
        seg (2, { cx + w - t, y + t * 0.6f, t, hh - t * 0.9f });
        seg (4, { cx + w - t, y + hh + t * 0.3f, t, hh - t * 0.9f });
        seg (8, { cx + t * 0.6f, y + h - t, w - t * 1.2f, t });
        seg (16, { cx, y + hh + t * 0.3f, t, hh - t * 0.9f });
        seg (32, { cx, y + t * 0.6f, t, hh - t * 0.9f });
        seg (64, { cx + t * 0.6f, y + hh - t * 0.5f, w - t * 1.2f, t });
        g.setColour (cells[i].dot ? on : off);
        g.fillEllipse (cx + w + 1.0f, y + h - t, t, t);
    }
}

void Punch12Editor::drawCap (juce::Graphics& g, Rectangle<float> r, const juce::String& text, Colour c, Colour t, bool down)
{
    if (! down)
    {
        g.setColour (lbskin::tone (0x55000000));
        g.fillRoundedRectangle (r.translated (0, 1.6f), 2.5f);
    }
    else r = r.translated (0, 1.0f);
    g.setGradientFill (juce::ColourGradient (c.brighter (0.08f), r.getX(), r.getY(), c.darker (0.12f), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 2.5f);
    g.setColour (t);
    g.setFont (font (7.0f));
    g.drawText (text, r, juce::Justification::centred);
}

void Punch12Editor::drawPair (juce::Graphics& g, float x, float y, const juce::String& top, const juce::String& bottom,
                              Colour topC, Colour topT, Colour botC, Colour botT, int id)
{
    const bool down = pressed.id == id;
    const float o = down ? 1.0f : 0.0f;
    const auto all = pairAll (x, y);
    if (! down)
    {
        g.setColour (lbskin::tone (0x55000000));
        g.fillRoundedRectangle (all.translated (0, 1.8f), 2.5f);
    }
    g.setColour (juce::Colour (0xff23506a));
    g.fillRoundedRectangle (all.translated (0, o).expanded (0.4f), 2.6f);
    auto tr = pairTop (x, y).translated (0, o);
    auto br = pairBot (x, y).translated (0, o);
    g.setGradientFill (juce::ColourGradient (topC.brighter (0.1f), 0, tr.getY(), topC.darker (0.1f), 0, tr.getBottom(), false));
    g.fillRoundedRectangle (tr, 2.2f);
    g.setGradientFill (juce::ColourGradient (botC.brighter (0.05f), 0, br.getY(), botC.darker (0.06f), 0, br.getBottom(), false));
    g.fillRoundedRectangle (br, 2.2f);
    g.setFont (font (7.0f));
    g.setColour (topT);
    g.drawText (top, tr, juce::Justification::centred);
    g.setColour (botT);
    g.drawText (bottom, br, juce::Justification::centred);
}

void Punch12Editor::drawPad (juce::Graphics& g, Rectangle<float> r, const juce::String& label, bool light, bool down, Colour face, Colour text)
{
    if (face.isTransparent()) face = light ? kLightKey : lbskin::tone (0xff262626);
    if (text.isTransparent()) text = light ? juce::Colour (0xff9fc4d4) : lbskin::tone (0xffd8d8d4);

    // shadow
    g.setColour (lbskin::tone (0x66000000));
    g.fillRoundedRectangle (r.translated (0.8f, down ? 1.2f : 3.0f), 4.0f);
    if (down) r = r.translated (0, 1.4f);
    g.setColour (face.darker (0.35f));
    g.fillRoundedRectangle (r, 4.0f);
    auto top = r.reduced (1.2f).withTrimmedBottom (1.5f);
    g.setGradientFill (juce::ColourGradient (face.brighter (light ? 0.05f : 0.12f), top.getX(), top.getY(),
                                             face.darker (down ? 0.25f : 0.08f), top.getX(), top.getBottom(), false));
    g.fillRoundedRectangle (top, 3.4f);
    g.setColour (lbskin::tone ((juce::uint32) (light ? 0x30ffffff : 0x18ffffff)));
    g.drawRoundedRectangle (top.reduced (0.4f), 3.2f, 0.7f);
    g.setColour (text);
    g.setFont (font (label.length() > 2 ? 7.5f : 12.5f));
    g.drawText (label, top.reduced (5, 3), juce::Justification::topLeft);
}

void Punch12Editor::drawKnob (juce::Graphics& g, juce::Point<float> c, float r, Colour body, Colour ring, float norm)
{
    g.setColour (lbskin::tone (0x55000000));
    g.fillEllipse (c.x - r + 1, c.y - r + 3, 2 * r, 2 * r);
    g.setColour (ring);
    g.fillEllipse (c.x - r, c.y - r, 2 * r, 2 * r);
    const float ir = r * 0.72f;
    g.setGradientFill (juce::ColourGradient (body.brighter (0.25f), c.x - ir * 0.5f, c.y - ir * 0.7f, body.darker (0.15f), c.x + ir * 0.5f, c.y + ir, true));
    g.fillEllipse (c.x - ir, c.y - ir, 2 * ir, 2 * ir);
    g.setColour (lbskin::tone (0x30ffffff));
    g.drawEllipse (c.x - ir, c.y - ir, 2 * ir, 2 * ir, 0.7f);
    // value indicator
    const float a = juce::jmap (juce::jlimit (0.0f, 1.0f, norm), -2.35f, 2.35f);
    const juce::Point<float> d (std::sin (a), -std::cos (a));
    g.setColour (body.getPerceivedBrightness() > 0.6f ? lbskin::tone (0xff6a6a6a) : lbskin::tone (0xddffffff));
    g.fillEllipse (c.x + d.x * (r - 3.2f) - 1.4f, c.y + d.y * (r - 3.2f) - 1.4f, 2.8f, 2.8f);
}

void Punch12Editor::drawLed (juce::Graphics& g, float x, float y, bool lit)
{
    if (lit)
    {
        g.setColour (lbskin::tone (0x55ff3010));
        g.fillEllipse (x - 4.5f, y - 4.5f, 9, 9);
        g.setColour (lbskin::tone (0xffff2a10));
    }
    else g.setColour (lbskin::tone (0xff747472));
    g.fillEllipse (x - 2.3f, y - 2.3f, 4.6f, 4.6f);
}

