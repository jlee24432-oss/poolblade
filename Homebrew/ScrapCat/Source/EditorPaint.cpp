// The animated displays.
#include "LoopbladeSkin.h"
#include "Editor.h"
using namespace juce;
using namespace skin;

namespace
{
constexpr int kCatFrames = 20, kCatSize = 384;

// Where the cat's eyes land in the rendered frame, mirroring the camera in tools/RenderArt.cpp.
Point<float> eyePosition (int frame, float side)
{
    const float a = -0.42f + 0.84f * (float) frame / (float) (kCatFrames - 1), pitch = 0.05f * std::cos (a * 4);
    const float ox = 0.325f * side, oy = 0.10f, oz = 0.66f;
    const float qx = std::cos (a) * ox + std::sin (a) * oz, qz = -std::sin (a) * ox + std::cos (a) * oz;
    const float py = std::cos (pitch) * oy + std::sin (pitch) * qz, pz = -std::sin (pitch) * oy + std::cos (pitch) * qz;
    const float u = qx / (4.6f - pz) / 0.30f, v = (py - 0.02f) / (4.6f - pz) / 0.30f - 0.10f;
    return { (u + 1) * 0.5f, (1 - v) * 0.5f };
}

void scanlines (Graphics& g, Rectangle<float> r, float alpha)
{
    g.setColour (lbskin::tone (juce::Colours::black).withAlpha (alpha));
    for (int line = 0; line * 3 < (int) r.getHeight(); ++line) g.fillRect (r.getX(), r.getY() + (float) (line * 3), r.getWidth(), 1.0f);
}
}

void ScrapCatEditor::paintCat (Graphics& g, Rect r)
{
    const Colour tint = chordColour (Chord::unpack (proc.shown));
    g.saveState();
    g.reduceClipRegion (cut (r.reduced (1), 6));
    // skyline drifting behind the head
    g.setOpacity (1.0f);
    g.drawImage (art->city, Rect (r.getX() - 34 - yaw * 26, r.getY() - 8, 320, 210));
    g.setGradientFill (ColourGradient (tint.withAlpha (0.05f + 0.30f * bounce), r.getCentreX(), r.getCentreY() + 20, tint.withAlpha (0.0f), r.getCentreX(), r.getY() - 10, true));
    g.fillRect (r);
    // light bars sweep past when chords land
    if (bounce > 0.05f)
        for (int i = 0; i < 5; ++i)
        {
            const float x = r.getX() + std::fmod ((float) frame * 9 + (float) i * 61, r.getWidth() + 60) - 30;
            Path bar;
            bar.addQuadrilateral (x, r.getBottom(), x + 5, r.getBottom(), x + 45, r.getY(), x + 40, r.getY());
            g.setColour (tint.withAlpha (0.16f * bounce));
            g.fillPath (bar);
        }
    for (auto& d : rain)
    {
        g.setColour (lbskin::tone (0xff9fd8ff).withAlpha (0.10f + 0.10f * d.speed));
        g.drawLine (r.getX() + d.x * r.getWidth(), r.getY() + d.y * r.getHeight(), r.getX() + d.x * r.getWidth() - d.length * 0.22f, r.getY() + d.y * r.getHeight() + d.length,
                    0.9f);
    }

    const int yawFrame = jlimit (0, kCatFrames - 1, roundToInt ((yaw * 0.5f + 0.5f) * (kCatFrames - 1))), mouthFrame = jlimit (0, 2, roundToInt (mouth * 2));
    const float size = 226, x = r.getCentreX() - size / 2, y = r.getBottom() - size + 22 - bounce * 5 + std::sin ((float) frame * 0.055f) * 1.6f;
    const auto drawSlice = [&] (float dx, float top, float height, Colour wash)
    {
        g.saveState();
        g.reduceClipRegion (Rect (r.getX(), y + top, r.getWidth(), height).toNearestInt());
        g.setOpacity (wash.getFloatAlpha());
        g.drawImage (art->cat, roundToInt (x + dx), roundToInt (y), roundToInt (size), roundToInt (size), yawFrame * kCatSize, mouthFrame * kCatSize, kCatSize, kCatSize);
        g.restoreState();
    };
    if (glitch > 0.02f)      // the signal tears for a few frames after a hit
    {
        Random rnd (frame);
        for (float top = 0; top < size;)
        {
            const float h = 8 + rnd.nextFloat() * 34, shift = (rnd.nextFloat() - 0.5f) * 26 * glitch;
            drawSlice (shift, top, h, lbskin::tone (juce::Colours::white));
            top += h;
        }
        g.setColour (cyan.withAlpha (0.16f * glitch));
        g.fillRect (r.getX(), r.getY() + rnd.nextFloat() * r.getHeight(), r.getWidth(), 3.0f);
        g.setColour (magenta.withAlpha (0.16f * glitch));
        g.fillRect (r.getX(), r.getY() + rnd.nextFloat() * r.getHeight(), r.getWidth(), 2.0f);
    }
    else
        drawSlice (0, 0, size, lbskin::tone (juce::Colours::white));

    // eyes burn in the colour of the last chord
    const float level = jmin (1.0f, proc.synth.level.load()), power = (blink > 0 ? 0.08f : 0.55f) + 0.45f * jmax (level, bounce);
    for (float side : { -1.0f, 1.0f })
    {
        const auto e = eyePosition (yawFrame, side);
        const Point<float> p (x + e.x * size, y + e.y * size);
        for (float rad : { 22.0f, 12.0f, 6.0f })
        {
            g.setGradientFill (ColourGradient (tint.withAlpha (0.34f * power), p.x, p.y, tint.withAlpha (0.0f), p.x + rad * (1 + bounce), p.y, true));
            g.fillEllipse (p.x - rad * 2, p.y - rad * 2, rad * 4, rad * 4);
        }
        g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.85f * power));
        g.fillEllipse (p.x - 2.0f, p.y - 2.0f, 4, 4);
        if (blink > 0)
        {
            g.setColour (lbskin::tone (0xff0b0e12).withAlpha (0.85f));
            g.fillRect (p.x - 16, p.y - 15 + 14 * (1 - blink), 32.0f, 15.0f);
        }
    }
    scanlines (g, r, 0.16f);
    const float sweep = r.getY() + std::fmod ((float) frame * 1.1f, r.getHeight() + 40) - 20;
    g.setGradientFill (ColourGradient (lbskin::tone (juce::Colours::white).withAlpha (0.0f), 0, sweep, lbskin::tone (juce::Colours::white).withAlpha (0.05f), 0, sweep + 18, false));
    g.fillRect (r.getX(), sweep, r.getWidth(), 18.0f);
    screenText (g, "UNIT MK.2", r.reduced (9, 7), 10, screenGreen.withAlpha (0.7f), Justification::topLeft);
    screenText (g, proc.running ? "LIVE" : "IDLE", r.reduced (9, 7), 10, (proc.running ? red : dim).withAlpha (frame / 15 % 2 || ! proc.running ? 1.0f : 0.3f),
                Justification::topRight);
    g.restoreState();
}

void ScrapCatEditor::paintInfo (Graphics& g, Rect r)
{
    const Chord c = Chord::unpack (proc.shown);
    const int rr = proc.rarity (c);
    if (glitch > 0.1f)      // chromatic split
    {
        text (g, proc.chordName (c), r.withHeight (54).translated (-2.5f * glitch, 0), 48, cyan.withAlpha (0.7f), Justification::centredLeft);
        text (g, proc.chordName (c), r.withHeight (54).translated (2.5f * glitch, 0), 48, magenta.withAlpha (0.7f), Justification::centredLeft);
    }
    text (g, proc.chordName (c), r.withHeight (54), 48, rarity[rr], Justification::centredLeft, 0.8f);
    screenText (g, kRarityNames[rr], { r.getX() + 2, r.getY() + 54, 160, 16 }, 13, rarity[rr]);

    const uint64_t low = proc.noteBits[0], high = proc.noteBits[1];
    const auto lit = [&] (int n) { return n < 64 ? (low >> n & 1) : (high >> (n - 64) & 1); };
    static const bool white[12] = { true, false, true, false, true, true, false, true, false, true, false, true };
    const float w = 8.6f, top = r.getY() + 78;
    int k = 0;
    for (int n = 36; n < 84; ++n)
        if (white[n % 12])
        {
            const bool on = lit (n);
            g.setColour (on ? rarity[rr] : lbskin::tone (0xff2b333b));
            g.fillRect (r.getX() + 2 + (float) k * w, top, w - 1.2f, 34.0f);
            ++k;
        }
    k = 0;
    for (int n = 36; n < 84; ++n)
    {
        if (white[n % 12])
        {
            ++k;
            continue;
        }
        const bool on = lit (n);
        g.setColour (on ? lbskin::tone (juce::Colours::white) : lbskin::tone (0xff0a0d11));
        g.fillRect (r.getX() + 2 + (float) k * w - 3.0f, top, 5.6f, 21.0f);
    }
    const int xp = proc.xp, level = 1 + (int) std::sqrt ((float) xp / 40.0f), from = (level - 1) * (level - 1) * 40, to = level * level * 40;
    screenText (g, "LVL " + String (level) + "   XP " + String (xp), { r.getX() + 2, r.getY() + 118, 240, 15 }, 12.5f, screenGreen);
    g.setColour (lbskin::tone (0xff0d1c16));
    g.fillRect (r.getX() + 2, r.getY() + 135, 240.0f, 6.0f);
    g.setColour (screenGreen);
    g.fillRect (r.getX() + 2, r.getY() + 135, 240.0f * (float) (xp - from) / (float) jmax (1, to - from), 6.0f);
    screenText (g, String (proc.bpmShown.load(), 1) + " BPM  " + (proc.running ? "RUNNING" : "IDLE") + (proc.rec ? " REC" : ""), { r.getX() + 2, r.getY() + 147, 250, 15 }, 12.5f,
                proc.rec ? red : screenGreen);
    screenText (g,
                "PAT " + String ((proc.running ? proc.playPattern.load() : proc.pattern()) + 1) + "   MIDI " + (midiLight > 0 ? "<IN>" : " -- ") + "   CC " +
                    (proc.midi.lastCc >= 0 ? String (proc.midi.lastCc.load()) : String ("-")),
                { r.getX() + 2, r.getY() + 165, 250, 15 }, 12.5f, screenGreen.withAlpha (0.8f));
}

void ScrapCatEditor::paintXy (Graphics& g, Rect r)
{
    const int m = proc.xyMode;
    const bool on = proc.on (pArpOn + 3 * m);
    const Colour c = m == 0 ? amber : m == 1 ? cyan : magenta;
    const auto shape = cut (r, 10);
    g.setColour (lbskin::tone (0xff05070a));
    g.fillPath (shape);
    g.saveState();
    g.reduceClipRegion (shape);
    const Rect in = r.reduced (14);
    const float x = in.getX() + proc.val (pArpX + 3 * m) * in.getWidth(), y = in.getBottom() - proc.val (pArpY + 3 * m) * in.getHeight();
    g.setGradientFill (ColourGradient (c.withAlpha (on ? 0.32f : 0.07f), x, y, c.withAlpha (0.0f), x + 120, y, true));
    g.fillRect (r);
    for (int i = 0; i <= 10; ++i)
    {
        const float gx = in.getX() + in.getWidth() * (float) i / 10, gy = in.getY() + in.getHeight() * (float) i / 10;
        g.setColour (c.withAlpha (i % 5 == 0 ? 0.20f : 0.08f));
        g.drawLine (gx, r.getY(), gx, r.getBottom(), 1);
        g.drawLine (r.getX(), gy, r.getRight(), gy, 1);
    }
    g.setColour (c.withAlpha (on ? 0.8f : 0.3f));
    g.drawLine (x, r.getY(), x, r.getBottom(), 1.2f);
    g.drawLine (r.getX(), y, r.getRight(), y, 1.2f);
    Path ring;
    ring.addEllipse (x - 13, y - 13, 26, 26);
    glow (g, ring, c, on ? 1.0f : 0.35f);
    g.setColour (on ? lbskin::tone (juce::Colours::white) : c);
    g.fillEllipse (x - 3, y - 3, 6, 6);
    static const char* const xs[3] = { "RATE", "TIME", "LENGTH" };
    static const char* const ys[3] = { "PATTERN", "AMOUNT", "DEPTH" };
    screenText (g, String (xs[m]) + " >", r.reduced (10, 6), 12, pale.withAlpha (0.8f), Justification::bottomRight);
    screenText (g, String ("^ ") + ys[m], r.reduced (10, 6), 12, pale.withAlpha (0.8f), Justification::topLeft);
    String v;
    if (m == 0)
    {
        static const char* const rates[6] = { "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
        static const char* const shapes[4] = { "UP", "DOWN", "UP-DOWN", "RANDOM" };
        v = String (rates[jmin (5, (int) (proc.val (pArpX) * 6))]) + " " + shapes[jmin (3, (int) (proc.val (pArpY) * 4))];
    }
    else if (m == 1)
    {
        static const char* const times[7] = { "1/16", "1/8T", "1/8", "1/8D", "1/4", "1/4D", "1/2" };
        v = times[jmin (6, (int) (proc.val (pDlyX) * 7))];
    }
    screenText (g, v, r.reduced (10, 6), 12, c, Justification::topRight);
    g.restoreState();
    g.setColour (lbskin::tone (juce::Colours::black));
    g.strokePath (shape, PathStrokeType (2));
}

void ScrapCatEditor::paintRig (Graphics& g, Rect r)
{
    g.saveState();
    g.reduceClipRegion (cut (r.reduced (2), 6));
    const int n = (int) scope.size();
    Path wave;
    for (int i = 0; i < n; ++i)
    {
        const float x = r.getX() + r.getWidth() * (float) i / (float) jmax (1, n - 1), y = r.getCentreY() + 30 - scope[(size_t) i] * 46;
        if (i == 0)
            wave.startNewSubPath (x, y);
        else
            wave.lineTo (x, y);
    }
    g.setColour (magenta.withAlpha (0.18f));
    g.strokePath (wave, PathStrokeType (5));
    g.setColour (magenta.withAlpha (0.8f));
    g.strokePath (wave, PathStrokeType (1.4f));
    const int shown = proc.shownRig();
    text (g, shown >= 0 ? fx::kRigNames[shown] : "CUSTOM RACK", r.withTrimmedTop (34).withHeight (46), 42, lbskin::tone (juce::Colours::white), Justification::centred, 0.9f);
    screenText (g, proc.on (pFxShared) ? "ONE RACK FOR EVERY PATTERN" : "RACK OF PATTERN " + String (proc.fxPattern() + 1), r.reduced (14, 9), 12, magenta, Justification::topLeft);
    screenText (g, shown >= 0 ? "RIG " + String (shown + 1).paddedLeft ('0', 2) + "/" + String (fx::kNumRigs) : String ("CUSTOM"), r.reduced (14, 9), 12, pale.withAlpha (0.7f),
                Justification::topRight);
    for (float side : { 0.0f, 1.0f })
    {
        Path arrow;
        const float cx = side > 0 ? r.getRight() - 30 : r.getX() + 30, cy = r.getY() + 58, d = side > 0 ? 9.0f : -9.0f;
        arrow.startNewSubPath (cx - d * 0.5f, cy - 13);
        arrow.lineTo (cx + d * 0.6f, cy);
        arrow.lineTo (cx - d * 0.5f, cy + 13);
        glow (g, arrow, magenta, 0.8f);
    }
    scanlines (g, r, 0.14f);
    g.restoreState();
}

void ScrapCatEditor::paintVisual (Graphics& g, Rect r, int slot)
{
    const auto& cells = proc.bank.rack[proc.fxPattern()];
    const int type = (int) cells[slot * fx::kFieldsPerSlot], category = fx::kInfo[type].category;
    const float amount = cells[slot * fx::kFieldsPerSlot + 1], a = cells[slot * fx::kFieldsPerSlot + 2], b = cells[slot * fx::kFieldsPerSlot + 3];
    const Colour colours[fx::kSlots] = { amber, magenta, cyan, acid, magenta, cyan };
    const Colour c = colours[slot];
    const float act = proc.rack.activity[(size_t) slot], t = (float) frame * 0.06f, mid = r.getCentreY();
    g.saveState();
    g.reduceClipRegion (cut (r.reduced (1), 5));
    if (type == fx::none)
    {
        screenText (g, "CLICK TO LOAD", r, 11, dim, Justification::centred);
        g.restoreState();
        return;
    }
    Path p;
    const auto plot = [&] (int points, const std::function<float (float)>& f)
    {
        for (int i = 0; i <= points; ++i)
        {
            const float x = (float) i / (float) points, y = mid - jlimit (-1.0f, 1.0f, f (x)) * r.getHeight() * 0.40f;
            if (i == 0)
                p.startNewSubPath (r.getX() + x * r.getWidth(), y);
            else
                p.lineTo (r.getX() + x * r.getWidth(), y);
        }
    };
    switch (category)
    {
        case 1:      // grit: the wave squares off
            plot (84,
                  [&] (float x)
                  {
                      const float s = std::sin (x * 14 + t * 2) * (0.5f + 0.5f * act);
                      const float d = 1 + 9 * amount;
                      const float q = std::tanh (s * d);
                      return type == fx::crush || type == fx::lowRes ? std::round (q * (9 - 7 * amount)) / (9 - 7 * amount) : type == fx::fold ? std::sin (s * d * 0.9f) : q;
                  });
            break;
        case 2:      // filters: their curve
            plot (84,
                  [&] (float x)
                  {
                      const float f = type == fx::ladder ? 1 - amount * 0.85f : amount * 0.8f + 0.1f, bump = (0.2f + 0.7f * a) * std::exp (-std::pow ((x - f) * 16, 2.0f));
                      if (type == fx::vowel)
                          return -0.6f + 1.2f * std::exp (-std::pow ((x - 0.25f - 0.2f * a) * 13, 2.0f)) + std::exp (-std::pow ((x - 0.8f + 0.25f * a) * 13, 2.0f));
                      const float slope = type == fx::ladder ? 1 / (1 + std::exp ((x - f) * 30)) : 1 / (1 + std::exp ((f - x) * 30));
                      return -0.8f + 1.1f * slope + bump;
                  });
            break;
        case 3:      // movement: a turning figure
            for (int i = 0; i <= 90; ++i)
            {
                const float q = (float) i / 90 * MathConstants<float>::twoPi, x = r.getCentreX() + std::sin (q * 2 + t * (0.3f + a)) * r.getWidth() * 0.40f,
                            y = mid + std::sin (q * 3 + t * 0.7f) * r.getHeight() * 0.36f * (0.4f + 0.6f * amount);
                if (i == 0)
                    p.startNewSubPath (x, y);
                else
                    p.lineTo (x, y);
            }
            break;
        case 4:      // dynamics: pumping bars
            for (int i = 0; i < 21; ++i)
            {
                const float phase = std::fmod ((float) i / 21 * 4 + t * 0.4f, 1.0f), gate = type == fx::chopper ? (phase < 0.5f ? 1.0f : 1 - amount)
                                                                                            : type == fx::pump
                                                                                                ? 1 - amount * (1 - phase)
                                                                                                : 0.5f + 0.5f * std::sin ((float) i * 0.8f + t) * (1 - 0.6f * amount);
                const float h = r.getHeight() * 0.8f * jmax (0.06f, gate * (0.35f + 0.65f * jmax (0.35f, act)));
                p.addRectangle (r.getX() + 5 + (float) i * 7.7f, mid - h / 2, 4.6f, h);
            }
            break;
        case 5:      // space: rings spreading out
            for (int i = 0; i < 5; ++i)
            {
                const float q = std::fmod (t * 0.18f + (float) i * 0.2f, 1.0f), rad = q * r.getWidth() * (0.3f + 0.4f * a);
                g.setColour (c.withAlpha ((1 - q) * (0.25f + 0.6f * jmax (act, amount * 0.5f))));
                g.drawEllipse (r.getCentreX() - rad, mid - rad * 0.45f, rad * 2, rad * 0.9f, 1.5f);
            }
            break;
        default:      // time: slices repeating, running back or slowing down
            for (int i = 0; i < 16; ++i)
            {
                const float step = type == fx::reverse   ? std::fmod ((float) (15 - i) + t * 3, 16.0f)
                                   : type == fx::stutter ? (float) (i % 4) * 3
                                                         : std::fmod ((float) i * (type == fx::halfTime ? 0.5f : 1.0f) + t * 2, 16.0f);
                const float h =
                    r.getHeight() * (0.15f + 0.65f * std::abs (std::sin (step * 0.9f + (type == fx::vinyl ? 0.0f : 0.3f)))) * (type == fx::tapeStop ? 1 - (float) i / 18 : 1.0f);
                p.addRectangle (r.getX() + 6 + (float) i * 10, mid - h / 2, 6.6f, h);
            }
            break;
    }
    ignoreUnused (b);
    if (category >= 4)
    {
        g.setColour (c.withAlpha (0.30f + 0.6f * jmin (1.0f, act + 0.25f)));
        g.fillPath (p);
    }
    else
    {
        g.setColour (c.withAlpha (0.18f + 0.2f * act));
        g.strokePath (p, PathStrokeType (5));
        g.setColour (c.interpolatedWith (lbskin::tone (juce::Colours::white), 0.25f).withAlpha (0.55f + 0.45f * jmin (1.0f, act + 0.2f)));
        g.strokePath (p, PathStrokeType (1.5f));
    }
    screenText (g, fx::kCategories[category], r.reduced (6, 3), 9, c.withAlpha (0.75f), Justification::topLeft);
    scanlines (g, r, 0.18f);
    g.restoreState();
}

void ScrapCatEditor::paintSong (Graphics& g, Rect r)
{
    g.saveState();
    g.reduceClipRegion (cut (r.reduced (2), 6));
    const auto song = proc.currentSong();
    const int stage = proc.library.stage;
    const bool busy = proc.songBusy();
    if (song != nullptr)
    {
        // the waveforms only change with the song, so they are drawn once
        const auto imageKey = song->folder.getFullPathName() + (song->separated ? "|stems" : "|mix");
        if (songImageKey != imageKey)
        {
            songImageKey = imageKey;
            songImage = Image (Image::ARGB, 1880, 300, true);
            Graphics q (songImage);
            const int rows = song->separated ? 4 : 1;
            for (int row = 0; row < rows; ++row)
            {
                static const int order[4] = { song::vocals, song::drums, song::other, song::bass };
                const int which = song->separated ? order[row] : (int) song::mix;
                const auto& peaks = song->peaks[(size_t) which];
                const float h = 300.0f / (float) rows, centre = h * ((float) row + 0.5f);
                float top = 0.02f;
                for (float v : peaks) top = jmax (top, v);
                Path shape;
                for (size_t i = 0; i < peaks.size(); ++i)
                {
                    const float x = 1880.0f * (float) i / (float) peaks.size(), y = jmax (0.8f, peaks[i] / top * h * 0.46f);
                    shape.addRectangle (x, centre - y, 1.15f, y * 2);
                }
                q.setColour (part[which].withAlpha (0.85f));
                q.fillPath (shape);
            }
        }
        const Rect lanes (r.getX() + 16, r.getY() + 36, r.getWidth() - 32, 148);
        g.setOpacity (busy ? 0.25f : 1.0f);
        g.drawImage (songImage, lanes);
        if (! busy)
        {
            // where each pad came from, and what is playing
            const auto xAt = [&] (double beat) { return lanes.getX() + (float) (song->beatTime (beat) / jmax (1.0, song->seconds)) * lanes.getWidth(); };
            for (int i = 0; i < kPads; ++i)
            {
                const auto& s = proc.bank.samples[(size_t) i];
                if (s.beats == 0) continue;
                static const int rowOf[5] = { 1, 3, 2, 0, -1 };
                const int row = song->separated ? rowOf[s.part] : -1;
                const float h = lanes.getHeight() / 4, y0 = row < 0 ? lanes.getY() : lanes.getY() + h * (float) row, hh = row < 0 ? lanes.getHeight() : h;
                const float x0 = xAt (s.beat), x1 = jmax (x0 + 2, xAt (s.beat + s.beats));
                const bool on = proc.player.position[i] >= 0, selected = proc.selSample == i;
                g.setColour (lbskin::tone (juce::Colours::white).withAlpha (on ? 0.45f : selected ? 0.28f : 0.12f));
                g.fillRect (x0, y0, x1 - x0, hh);
                g.setColour (part[s.part].interpolatedWith (lbskin::tone (juce::Colours::white), 0.5f).withAlpha (selected || on ? 1.0f : 0.55f));
                g.drawRect (x0, y0, x1 - x0, hh, 1.0f);
                if (on)
                {
                    g.setColour (lbskin::tone (juce::Colours::white));
                    g.fillRect (x0 + (x1 - x0) * proc.player.position[i], y0, 1.5f, hh);
                }
            }
            screenText (g, song->name.toUpperCase().substring (0, 62), r.reduced (16, 8).withHeight (20), 14, acid);
            const int shift = proc.keyShift();
            screenText (g,
                        String (song->info.bpm, 1) + " BPM   " + kNoteNames[song->info.key] + (song->info.minor ? " MINOR" : " MAJOR") +
                            (shift ? "   SHIFTED " + String (shift > 0 ? "+" : "") + String (shift) : String()) + (song->info.steady ? "" : "   LOOSE TEMPO") +
                            (song->separated ? "" : "   NO STEMS"),
                        r.reduced (16, 8).withHeight (20), 13, pale.withAlpha (0.8f), Justification::centredRight);
        }
    }
    if (busy)
    {
        const float done = proc.library.progress;
        text (g, proc.library.message(), r.withTrimmedTop (58).withHeight (34), 28, acid, Justification::centred, 0.8f);
        const Rect bar (r.getX() + 120, r.getCentreY() + 8, r.getWidth() - 240, 16);
        for (int i = 0; i < 60; ++i)
        {
            const bool on = (float) i / 60 < done;
            g.setColour (on ? acid : acid.withMultipliedBrightness (0.15f));
            g.fillRect (bar.getX() + (float) i * bar.getWidth() / 60, bar.getY(), bar.getWidth() / 60 - 2, bar.getHeight());
        }
        screenText (g, String (roundToInt (done * 100)) + "%   EVERYTHING RUNS ON THIS COMPUTER. KEEP PLAYING WHILE IT WORKS.", r.withTrimmedTop (134).withHeight (18), 12,
                    pale.withAlpha (0.7f), Justification::centred);
    }
    else if (stage == SongLibrary::failed)
        text (g, proc.library.message(), r.withTop (r.getBottom() - 46).withHeight (30), 20, red, Justification::centred, 0.6f);
    else if (song == nullptr)
    {
        text (g, dropHover ? "LET GO TO RIP IT" : "DROP A WHOLE SONG HERE", r.withTrimmedTop (54).withHeight (46), 40, acid, Justification::centred, 0.8f);
        screenText (g, "MP3, WAV, FLAC OR M4A.  SPLITS THE STEMS, FINDS THE BEST SAMPLES, FILLS THE PADS AND WRITES EIGHT PATTERNS.", r.withTrimmedTop (104).withHeight (18), 12.5f,
                    pale.withAlpha (0.75f), Justification::centred);
        screenText (g, SongLibrary::canSeparate() ? "STEM ENGINE READY" : "STEM MODEL NOT FOUND: SAMPLES WILL COME FROM THE WHOLE SONG", r.withTrimmedTop (128).withHeight (18), 12,
                    SongLibrary::canSeparate() ? screenGreen : amber, Justification::centred);
    }
    scanlines (g, r, 0.12f);
    g.restoreState();
}

void ScrapCatEditor::paintClip (Graphics& g, Rect r)
{
    g.saveState();
    g.reduceClipRegion (cut (r.reduced (2), 5));
    const int i = proc.selSample;
    const auto& s = proc.bank.samples[(size_t) i];
    const auto song = proc.currentSong();
    if (s.beats == 0 || song == nullptr)
    {
        screenText (g, "PAD " + String (i + 1) + " IS EMPTY", r, 13, dim, Justification::centred);
        g.restoreState();
        return;
    }
    const Colour c = part[s.part];
    const auto& peaks = song->peaks[(size_t) s.part];
    const double from = song->beatTime (s.beat) / jmax (1.0, song->seconds), to = song->beatTime (s.beat + s.beats) / jmax (1.0, song->seconds);
    const int bars = 86;
    for (int k = 0; k < bars && ! peaks.empty(); ++k)
    {
        const double pos = (from + (to - from) * (k + 0.5) / bars) * (double) peaks.size();
        const size_t p0 = (size_t) jlimit (0.0, (double) peaks.size() - 1, pos), p1 = jmin (peaks.size() - 1, p0 + 1);
        const float f = (float) (pos - std::floor (pos)), v = peaks[p0] * (1 - f) + peaks[p1] * f;
        const float h = jmax (2.0f, v * 56);
        g.setColour (c.withAlpha (0.8f));
        g.fillRect (r.getX() + 8 + (float) k * 3.88f, r.getCentreY() + 8 - h / 2, 2.6f, h);
    }
    for (int b = 1; b < s.beats; ++b)
    {
        g.setColour (lbskin::tone (juce::Colours::white).withAlpha (b % 4 == 0 ? 0.35f : 0.12f));
        g.fillRect (r.getX() + 8 + (r.getWidth() - 16) * (float) b / (float) s.beats, r.getY() + 20, 1.0f, r.getHeight() - 24);
    }
    const float pos = proc.player.position[i];
    if (pos >= 0)
    {
        g.setColour (lbskin::tone (juce::Colours::white));
        g.fillRect (r.getX() + 8 + (r.getWidth() - 16) * pos, r.getY() + 18, 2.0f, r.getHeight() - 22);
    }
    screenText (g, "PAD " + String (i + 1) + "  " + String (s.label), r.reduced (9, 4), 13, c, Justification::topLeft);
    screenText (g, "BAR " + String (s.beat / 4 + 1) + "  " + String (s.beats) + (s.beats == 1 ? " BEAT" : " BEATS"), r.reduced (9, 4), 12, pale.withAlpha (0.7f),
                Justification::topRight);
    scanlines (g, r, 0.14f);
    g.restoreState();
}
