// CD Blade: two decks, a mixer, the songs, and the recording of it all.
#include "App/DeckBooth.h"
#include "App/Pages.h"
#include <set>
#include "Social/Hub.h"

namespace lb
{
namespace
{
// each deck's colour, brought into the theme in use each time
juce::Colour deckColour (int deck) { return col::themed (deck == 0 ? 0xff00e5ff : 0xffff2e97); }

juce::String clock (double s)
{
    const int t = std::max (0, (int) s);
    return juce::String (t / 60) + ":" + juce::String (t % 60).paddedLeft ('0', 2);
}
juce::Colour keyColour (int key, bool minor)
{
    if (key < 0) return col::silverDark;
    const float hue = (float) openKey (key, minor).getIntValue() / 12.0f;
    return col::themed (juce::Colour::fromHSV (hue, minor ? 0.55f : 0.75f, 0.95f, 1.0f));
}

// ---------------------------------------------------------------- waveforms
class DeckWave final : public juce::Component, public juce::SettableTooltipClient
{
public:
    DeckWave (DeckBooth& b, int d, bool whole_) : booth (b), deck (d), whole (whole_)
    {
        setOpaque (true);
        setTooltip (whole ? "The whole song. Click to go there" : "Drag to move through the song, like a hand on a record");
    }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (col::themed (0xff05080d));
        g.fillRect (r);
        const auto* t = booth.decks.track (deck);
        if (t == nullptr)
        {
            g.setColour (col::textSoft);
            g.setFont (uiFont (14));
            g.drawFittedText (booth.isLoading (deck) ? "Loading..." : "Drop a song here, or choose one below and press Load", getLocalBounds(), juce::Justification::centred, 1,
                              0.7f);
            return;
        }
        const auto& a = *t->asset;
        const auto& v = booth.decks.view[deck];
        const double pos = whole ? v.position.load() : shown, length = std::max (0.01, a.seconds());
        const double span = whole ? length : 8.0 * std::max (0.3, v.tempo.load()), start = whole ? 0 : pos - span / 2;
        const double perPixel = span / std::max (1.0f, r.getWidth());
        const auto xOf = [&] (double s) { return r.getX() + (float) ((s - start) / perPixel); };
        if (v.loopEnd > v.loopStart && v.loopStart >= 0)
        {
            g.setColour (col::warn.withAlpha (v.looping ? 0.3f : 0.1f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xOf (v.loopStart), r.getY(), xOf (v.loopEnd), r.getBottom()));
        }
        const bool far = whole && ! a.coarse.empty();
        const auto& peaks = far ? a.coarse : a.peaks;
        const double frames = AudioAsset::kPeakSize * (far ? AudioAsset::kCoarse : 1);
        const int count = (int) peaks.size() / 2;
        const float mid = r.getCentreY(), half = r.getHeight() * 0.46f;
        const auto colour = deckColour (deck);
        juce::RectangleList<float> past, ahead;
        past.ensureStorageAllocated (getWidth());
        ahead.ensureStorageAllocated (getWidth());
        for (int x = 0; x < getWidth(); ++x)
        {
            const double s0 = start + x * perPixel;
            const int i0 = (int) (s0 * a.rate / frames), i1 = std::max (i0 + 1, (int) ((s0 + perPixel) * a.rate / frames));
            float lo = 0, hi = 0;
            for (int i = std::max (0, i0); i < std::min (count, i1); ++i)
            {
                lo = std::min (lo, peaks[(size_t) i * 2]);
                hi = std::max (hi, peaks[(size_t) i * 2 + 1]);
            }
            if (s0 < 0 || s0 > length) continue;
            (whole && s0 < pos ? past : ahead).addWithoutMerging ({ (float) x, mid - hi * half, 1.0f, std::max (1.0f, (hi - lo) * half) });
        }
        g.setColour (colour.withAlpha (0.35f));
        g.fillRectList (past);
        g.setColour (colour.withAlpha (0.85f));
        g.fillRectList (ahead);
        if (! whole)
            if (const auto grid = t->grid(); grid.bpm > 0)
            {
                const double b = grid.beat();
                for (auto k = (juce::int64) std::ceil ((start - grid.first) / b); grid.first + (double) k * b < start + span; ++k)
                {
                    const bool bar = ((k % 4) + 4) % 4 == 0;
                    g.setColour (col::white.withAlpha (bar ? 0.75f : 0.3f));
                    const float x = xOf (grid.first + (double) k * b);
                    g.fillRect (x, r.getY(), bar ? 2.0f : 1.0f, bar ? r.getHeight() : r.getHeight() * 0.3f);
                }
            }
        if (whole)
            for (double p : booth.on (deck).parts)
            {
                g.setColour (col::white.withAlpha (0.5f));
                g.fillRect (xOf (p), r.getBottom() - 5, 2.0f, 5.0f);
            }
        for (int c = 0; c < kHotCues; ++c)
            if (const double at = t->cues[c]; at >= 0)
            {
                g.setColour (col::themed (juce::Colour::fromHSV ((float) c / kHotCues, 0.7f, 1.0f, 1.0f)));
                g.fillRect (xOf (at), r.getY(), 2.0f, r.getHeight());
                g.setFont (uiFont (11, true));
                g.drawText (juce::String (c + 1), (int) xOf (at) + 3, 0, 14, 13, juce::Justification::centredLeft);
            }
        g.setColour (col::warn);
        juce::Path tri;
        tri.addTriangle (xOf (v.cue) - 4, r.getBottom(), xOf (v.cue) + 4, r.getBottom(), xOf (v.cue), r.getBottom() - 7);
        g.fillPath (tri);
        g.setColour (col::white);
        g.fillRect (xOf (pos) - 1, r.getY(), 2.0f, r.getHeight());
        if (! whole)
        {
            // the tempo now, and which beat of the bar
            auto box = juce::Rectangle<int> (0, 0, 118, getHeight()).reduced (4);
            g.setColour (col::black.withAlpha (0.72f));
            g.fillRect (box);
            const auto grid = t->grid();
            const double now = booth.decks.bpmNow (deck);
            auto lamps = box.removeFromBottom (std::min (9, box.getHeight() / 4)).reduced (4, 1);
            g.setColour (colour);
            g.setFont (uiFont (juce::jlimit (14.0f, 27.0f, (float) box.getHeight() * 0.8f), true));
            g.drawFittedText (now > 0 ? juce::String (now, 2) : juce::String ("no BPM"), box, juce::Justification::centred, 1, 0.6f);
            if (grid.bpm > 0)
            {
                const int beat = ((int) std::floor ((pos - grid.first) / grid.beat() + 1e-6) % 4 + 4) % 4;
                for (int k = 0; k < 4; ++k)
                {
                    g.setColour (k == beat ? (k == 0 ? col::white : colour) : colour.withAlpha (0.18f));
                    g.fillRect (lamps.removeFromLeft (lamps.getWidth() / (4 - k)).reduced (2, 0));
                }
            }
        }
        // the end is near
        if (whole && v.playing && length - pos < 30 && juce::Time::getMillisecondCounter() / 400 % 2 == 0)
        {
            g.setColour (col::bad);
            g.drawRect (r, 2);
        }
    }
    // Sixty times a second, between what the sound card says: it speaks only every few milliseconds.
    double lastGlide() const { return last; }
    void glide()
    {
        const auto& v = booth.decks.view[deck];
        const double now = juce::Time::getMillisecondCounterHiRes(), dt = juce::jlimit (0.0, 0.1, (now - last) * 0.001), real = v.position;
        last = now;
        const double before = shown;
        shown += (v.playing || v.touched ? v.speed.load() : 0.0) * dt;
        shown = std::abs (shown - real) > 0.08 ? real : shown + (real - shown) * std::min (1.0, dt * 6);
        if (! v.playing && ! v.touched) shown = real;
        const auto* t = booth.decks.track (deck);
        juce::String key;
        key << (juce::int64) (juce::pointer_sized_int) t << "," << v.cue << "," << v.loopStart << "," << v.loopEnd << "," << (int) v.looping << "," << (int) booth.isLoading (deck)
            << "," << v.tempo << "," << getWidth();
        if (t != nullptr)
        {
            key << "," << t->bpm << "," << t->first;
            for (auto& c : t->cues) key << "," << c;
        }
        if (key == lastKey && std::abs (shown - before) < 1e-6 && before == painted) return;
        lastKey = key;
        painted = shown;
        repaint();
    }
    // the whole song: where it is moves slowly
    void follow()
    {
        const auto& v = booth.decks.view[deck];
        const auto* t = booth.decks.track (deck);
        juce::String key;
        key << (juce::int64) (juce::pointer_sized_int) t << "," << (t != nullptr ? (int) (v.position / std::max (0.01, t->seconds()) * getWidth() * 2) : 0) << "," << v.cue << ","
            << v.loopStart << "," << v.loopEnd << "," << (int) v.looping << "," << (int) booth.isLoading (deck) << "," << getWidth() << "," << (int) booth.on (deck).parts.size();
        if (t != nullptr)
        {
            for (auto& c : t->cues) key << "," << c;
            if (v.playing && t->seconds() - v.position < 30) key << "," << (int) (juce::Time::getMillisecondCounter() / 400);
        }
        if (key == lastKey) return;
        lastKey = key;
        repaint();
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (booth.decks.track (deck) == nullptr) return;
        if (whole)
            mouseDrag (e);
        else
        {
            booth.decks.send (deck, DeckAct::touch, 1);
            lastX = e.x;
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto* t = booth.decks.track (deck);
        if (t == nullptr) return;
        if (whole)
            booth.decks.send (deck, DeckAct::seek, juce::jlimit (0.0, t->seconds(), (double) e.x / std::max (1, getWidth()) * t->seconds()));
        else
        {
            booth.decks.send (deck, DeckAct::turn, (double) (lastX - e.x) / std::max (1, getWidth()) * 8.0);
            lastX = e.x;
        }
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (! whole) booth.decks.send (deck, DeckAct::touch, 0);
    }

private:
    DeckBooth& booth;
    const int deck;
    const bool whole;
    int lastX = 0;
    double shown = 0, last = 0, painted = -1;
    juce::String lastKey;
};

class Platter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Platter (DeckBooth& b, int d) : booth (b), deck (d) { setTooltip ("Grab it and turn to scratch; grab the rim to push or hold back"); }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (3);
        const float s = std::min (r.getWidth(), r.getHeight());
        const auto c = r.withSizeKeepingCentre (s, s);
        const auto& v = booth.decks.view[deck];
        const auto colour = deckColour (deck);
        // a many-sided disc with a cut that turns with the music
        juce::Path edge;
        edge.addPolygon (c.getCentre(), 12, s / 2, 0.13f);
        g.setColour (col::themed (0xff0a0f16));
        g.fillPath (edge);
        g.setColour (v.touched ? col::white : colour.withAlpha (v.playing ? 1.0f : 0.45f));
        g.strokePath (edge, juce::PathStrokeType (2.2f));
        const float turn = (float) std::fmod (v.position / 1.8, 1.0) * juce::MathConstants<float>::twoPi;
        juce::Path mark;
        mark.addTriangle (-3, -s * 0.46f, 3, -s * 0.46f, 0, -s * 0.2f);
        g.setColour (colour);
        g.fillPath (mark, juce::AffineTransform::rotation (turn).translated (c.getCentreX(), c.getCentreY()));
        g.setColour (col::white);
        g.setFont (uiFont (std::max (11.0f, s * 0.15f), true));
        const double bpm = booth.decks.bpmNow (deck);
        g.drawText (bpm > 0 ? juce::String (bpm, 1) : juce::String ("--"), c.toNearestInt(), juce::Justification::centred);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        rim = e.position.getDistanceFrom (getLocalBounds().toFloat().getCentre()) > (float) std::min (getWidth(), getHeight()) * 0.4f;
        last = angle (e);
        if (! rim) booth.decks.send (deck, DeckAct::touch, 1);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const double now = angle (e);
        double by = now - last;
        if (by > juce::MathConstants<double>::pi) by -= juce::MathConstants<double>::twoPi;
        if (by < -juce::MathConstants<double>::pi) by += juce::MathConstants<double>::twoPi;
        last = now;
        booth.decks.send (deck, rim ? DeckAct::nudge : DeckAct::turn, rim ? by : by / juce::MathConstants<double>::twoPi * 1.8);
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (! rim) booth.decks.send (deck, DeckAct::touch, 0);
    }

private:
    double angle (const juce::MouseEvent& e) const
    {
        const auto c = getLocalBounds().toFloat().getCentre();
        return std::atan2 (e.position.y - c.y, e.position.x - c.x);
    }
    DeckBooth& booth;
    const int deck;
    double last = 0;
    bool rim = false;
};

// ---------------------------------------------------------------- one deck
class DeckPanel final : public juce::Component
{
public:
    DeckPanel (Studio& s, DeckBooth& b, int d) : studio (s), booth (b), deck (d), whole (b, d, true), platter (b, d)
    {
        const juce::String n (d == 0 ? "Deck A: " : "Deck B: ");
        addAndMakeVisible (whole);
        addAndMakeVisible (platter);
        const auto button = [&] (juce::TextButton& x, const juce::String& text, const juce::String& tip, std::function<void()> f)
        {
            x.setButtonText (text);
            x.setTitle (n + tip);
            x.setTooltip (tip);
            x.onClick = std::move (f);
            addAndMakeVisible (x);
        };
        button (play, "Play", "Play or pause", [this] { send (DeckAct::play); });
        button (cue, "Cue", "Standing still: sets the cue here, and plays while held. Playing: back to the cue", {});
        cue.onStateChange = [this]
        {
            if (cue.isDown() == cueHeld) return;
            cueHeld = cue.isDown();
            send (cueHeld ? DeckAct::cueDown : DeckAct::cueUp);
        };
        button (sync, "Sync", "Tempo and beats as on the other deck", [this] { send (DeckAct::sync); });
        for (int c = 0; c < kHotCues; ++c)
        {
            button (hot[c], juce::String (c + 1), "Pad " + juce::String (c + 1), {});
            hot[c].setTooltip ("Does what the chosen pad mode says, like the pads of a controller. Hot cue: click to set or jump, right-click takes it away");
            hot[c].onStateChange = [this, c]
            {
                if (hot[c].isDown() == held[c]) return;
                held[c] = hot[c].isDown();
                if (! skip) booth.midi.pad (deck, c, held[c]);
                if (! held[c]) skip = false;
            };
            hot[c].addMouseListener (this, false);
        }
        for (int i = 0; i < kModes; ++i) button (modes[i], kModeText[i], juce::String ("Pads: ") + padModeName (kMode[i]), [this, i] { booth.midi.setPadMode (deck, kMode[i]); });
        button (loopIn, "In", "The loop begins here", [this] { send (DeckAct::loopIn); });
        button (loopOut, "Out", "The loop ends here", [this] { send (DeckAct::loopOut); });
        button (reloop, "Exit", "Leaves the loop, or goes back into it", [this] { send (DeckAct::reloop); });
        button (half, "1/2", "Half the loop", [this] { send (DeckAct::scaleLoop, 0.5); });
        button (twice, "x2", "Twice the loop", [this] { send (DeckAct::scaleLoop, 2); });
        button (back, "<", "Beat jump back", [this] { send (DeckAct::beatJump, -size()); });
        button (forward, ">", "Beat jump forward", [this] { send (DeckAct::beatJump, size()); });
        button (jumpText, "4 beats", "How far a beat jump goes. Click for more, right-click for less", [this] { resize (1); });
        jumpText.addMouseListener (this, false);
        button (four, "Loop 4", "Loops 4 beats", [this] { send (DeckAct::beatLoop, 4); });
        button (range, "8%", "How far the tempo slider goes",
                [this]
                {
                    static constexpr float r[] = { 0.06f, 0.08f, 0.16f, 0.5f };
                    auto& x = booth.decks.deck[deck].range;
                    size_t i = 0;
                    while (i < 4 && std::abs (r[i] - x.load()) > 0.001f) ++i;
                    x = r[(i + 1) % 4];
                });
        button (moreB, "More", "Key lock, key, cues, beat grid, eject", [this] { moreMenu(); });
        addAndMakeVisible (tempo);
        tempo.setSliderStyle (juce::Slider::LinearVertical);
        tempo.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        tempo.setRange (-1, 1, 0);
        tempo.setDoubleClickReturnValue (true, 0);
        tempo.setTitle (n + "Tempo");
        tempo.setTooltip ("Tempo. Up is faster. Double-click: as recorded");
        tempo.onValueChange = [this] { booth.decks.deck[deck].tempo = (float) tempo.getValue(); };
        follow();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (6);
        head = r.removeFromTop (38);
        whole.setBounds (r.removeFromTop (juce::jlimit (22, 44, r.getHeight() / 8)));
        r.removeFromTop (3);
        auto side = deck == 0 ? r.removeFromLeft (46) : r.removeFromRight (46);
        range.setBounds (side.removeFromBottom (24).reduced (1));
        tempoText = side.removeFromBottom (16);
        tempo.setBounds (side);
        const int rows = 5, h = juce::jlimit (22, 36, r.getHeight() * 55 / 100 / rows);
        const auto row = [] (juce::Rectangle<int> a, std::initializer_list<juce::Component*> list)
        {
            int left = (int) list.size();
            for (auto* c : list) c->setBounds (a.removeFromLeft (a.getWidth() / left--).reduced (1));
        };
        auto lower = r.removeFromBottom (std::min (h * rows, r.getHeight() * 3 / 4));
        const int each = lower.getHeight() / rows;
        auto top = r;
        auto main = top.removeFromRight (std::max (60, top.getWidth() * 2 / 5));
        platter.setBounds (top);
        const int mh = std::max (12, main.getHeight() / 3);
        play.setBounds (main.removeFromBottom (mh).reduced (1));
        cue.setBounds (main.removeFromBottom (mh).reduced (1));
        sync.setBounds (main.reduced (1));
        row (lower.removeFromTop (each), { &modes[0], &modes[1], &modes[2], &modes[3], &modes[4], &modes[5] });
        row (lower.removeFromTop (each), { &hot[0], &hot[1], &hot[2], &hot[3] });
        row (lower.removeFromTop (each), { &hot[4], &hot[5], &hot[6], &hot[7] });
        row (lower.removeFromTop (each), { &four, &loopIn, &loopOut, &reloop, &half, &twice });
        row (lower, { &back, &jumpText, &forward, &moreB });
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 8);
        g.setColour (deckColour (deck));
        g.fillRect (0, 0, getWidth(), 3);
        const auto& s = booth.on (deck);
        const auto* t = booth.decks.track (deck);
        auto h = head;
        g.setFont (uiFont (22, true));
        g.drawText (deck == 0 ? "A" : "B", h.removeFromLeft (26), juce::Justification::centred);
        auto right = h.removeFromRight (std::min (120, h.getWidth() / 2));
        if (t != nullptr && h.getWidth() > 150)
        {
            auto big = h.removeFromRight (std::min (104, h.getWidth() / 2));
            const double now = booth.decks.bpmNow (deck);
            g.setFont (uiFont (27, true));
            g.drawFittedText (now > 0 ? juce::String (now, 2) : juce::String ("BPM ?"), big.removeFromTop (27), juce::Justification::centred, 1, 0.6f);
            g.setColour (col::textSoft);
            g.setFont (uiFont (10));
            g.drawText ("BPM", big, juce::Justification::centred);
        }
        g.setColour (col::text);
        g.setFont (uiFont (15, true));
        g.drawFittedText (t == nullptr ? (booth.isLoading (deck) ? juce::String ("Loading...") : juce::String ("Empty")) : s.name(), h.removeFromTop (20),
                          juce::Justification::centredLeft, 1, 0.7f);
        if (t == nullptr) return;
        const int shift = juce::roundToInt (booth.decks.deck[deck].shift.load());
        const int key = s.key < 0 ? -1 : ((s.key + shift) % 12 + 12) % 12;
        g.setFont (uiFont (12));
        g.setColour (col::textSoft);
        g.drawFittedText ("song " + juce::String (s.bpm, 2) + (s.energy > 0 ? "   energy " + juce::String (s.energy) : juce::String()) +
                              (shift != 0 ? "   key " + juce::String (shift > 0 ? "+" : "") + juce::String (shift) : juce::String()),
                          h, juce::Justification::centredLeft, 1, 0.7f);
        const double pos = booth.decks.view[deck].position;
        g.setColour (col::text);
        g.setFont (uiFont (15, true));
        g.drawFittedText (clock (pos) + "  -" + clock (t->seconds() - pos), right.removeFromTop (20), juce::Justification::centredRight, 1, 0.7f);
        g.setColour (keyColour (key, s.minor));
        g.setFont (uiFont (14, true));
        g.drawFittedText (key < 0 ? juce::String ("key ?") : openKey (key, s.minor) + "  " + keyWords (key, s.minor), right, juce::Justification::centredRight, 1, 0.7f);
        g.setColour (col::textSoft);
        g.setFont (uiFont (11));
        g.drawFittedText (juce::String ((booth.decks.view[deck].tempo - 1) * 100, 1) + "%", tempoText, juce::Justification::centred, 1, 0.7f);
    }
    void follow()
    {
        const auto& v = booth.decks.view[deck];
        const auto& s = booth.decks.deck[deck];
        const auto* t = booth.decks.track (deck);
        const auto lit = [] (juce::TextButton& b, bool on)
        {
            if (b.getToggleState() != on) b.setToggleState (on, juce::dontSendNotification);
        };
        lit (play, v.playing);
        play.setButtonText (v.playing ? "Pause" : "Play");
        lit (sync, v.synced);
        lit (reloop, v.looping);
        const auto mode = booth.midi.padMode (deck);
        for (int i = 0; i < kModes; ++i) lit (modes[i], kMode[i] == mode);
        for (int c = 0; c < kHotCues; ++c)
        {
            const double at = t != nullptr ? t->cues[c].load() : -1.0;
            lit (hot[c], booth.midi.padLit (deck, mode, c));
            hot[c].setButtonText (mode != PadMode::hotCue ? (mode == PadMode::sampler ? juce::String ("-") : padName (mode, c))
                                  : at >= 0               ? juce::String (c + 1) + "  " + clock (at)
                                                          : juce::String (c + 1));
            hot[c].setColour (juce::TextButton::buttonOnColourId,
                              mode == PadMode::hotCue ? col::themed (juce::Colour::fromHSV ((float) c / kHotCues, 0.75f, 0.8f, 1.0f)) : deckColour (deck).withMultipliedBrightness (0.7f));
        }
        const bool beats = t != nullptr && t->bpm > 0;
        for (auto* x : { &back, &forward, &four, &sync }) x->setEnabled (t == nullptr || beats);
        jumpText.setButtonText (juce::String ((int) size()) + (size() > 1 ? " beats" : " beat"));
        range.setButtonText (juce::String (juce::roundToInt (s.range * 100)) + "%");
        if (! tempo.isMouseButtonDown()) tempo.setValue (s.tempo, juce::dontSendNotification);
        whole.follow();
        // the rest of it only when something has changed
        juce::String key;
        key << v.position.load() << "," << (int) v.playing << (int) v.touched << "," << v.tempo.load() << "," << (int) booth.isLoading (deck) << "," << booth.version << ","
            << s.shift.load() << "," << (t != nullptr ? t->bpm.load() : 0.0);
        if (key != lastKey)
        {
            lastKey = key;
            platter.repaint();
            repaint (head);
            repaint (tempoText);
        }
    }

private:
    static constexpr int kModes = 6;
    static constexpr PadMode kMode[kModes] { PadMode::hotCue, PadMode::beatJump, PadMode::beatLoop, PadMode::padFx1, PadMode::padFx2, PadMode::keyShift };
    static constexpr const char* kModeText[kModes] { "Cues", "Jump", "Loop", "FX 1", "FX 2", "Key" };
    double size() const { return DeckMidi::kJumps[juce::jlimit (0, DeckMidi::kJumpCount - 1, booth.midi.jumpSize[deck].load())]; }
    void resize (int by) { booth.midi.jumpSize[deck] = juce::jlimit (0, DeckMidi::kJumpCount - 1, booth.midi.jumpSize[deck].load() + by); }
    void send (DeckAct a, double v = 0) { booth.decks.send (deck, a, v); }
    static void flip (std::atomic<bool>& b) { b = ! b; }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isRightButtonDown()) return;
        if (e.eventComponent == &jumpText) resize (-2);      // and the click itself adds one
        if (booth.midi.padMode (deck) != PadMode::hotCue) return;
        for (int c = 0; c < kHotCues; ++c)
            if (e.eventComponent == &hot[c])
            {
                skip = true;
                send (DeckAct::clearCue, c);
            }
    }
    void moreMenu()
    {
        auto& s = booth.decks.deck[deck];
        juce::PopupMenu m, key;
        m.addItem (1, "Key lock: the tempo changes without the pitch", true, s.keyLock);
        m.addItem (2, "Quantise: cues and loops fall on the beat", true, s.quantise);
        m.addItem (3, "Match the key to the other deck", booth.on (0).key >= 0 && booth.on (1).key >= 0);
        for (int k = 6; k >= -6; --k)
            key.addItem (100 + k, k == 0 ? juce::String ("As it is") : (k > 0 ? "+" : "") + juce::String (k) + (std::abs (k) == 1 ? " semitone" : " semitones"), true,
                         juce::roundToInt (s.shift.load()) == k);
        m.addSubMenu ("Key", key);
        m.addItem (4, "Cues where the song changes", booth.decks.track (deck) != nullptr);
        m.addItem (5, "Beat grid...", booth.decks.track (deck) != nullptr);
        m.addItem (6, "Eject", booth.decks.track (deck) != nullptr);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (moreB).withDeletionCheck (*this),
                         [this] (int r)
                         {
                             auto& x = booth.decks.deck[deck];
                             if (r == 1) flip (x.keyLock);
                             if (r == 2) flip (x.quantise);
                             if (r == 3) booth.matchKey (deck);
                             if (r == 4) booth.autoCues (deck);
                             if (r == 5) gridMenu();
                             if (r == 6) booth.eject (deck);
                             if (r > 50) x.shift = (float) (r - 100);
                         });
    }
    void gridMenu()
    {
        auto* t = booth.decks.track (deck);
        if (t == nullptr) return;
        juce::PopupMenu m;
        m.addItem (1, "A beat is exactly here");
        m.addItem (2, "Twice the tempo");
        m.addItem (3, "Half the tempo");
        m.addItem (4, "Beats a little earlier (5 ms)");
        m.addItem (5, "Beats a little later (5 ms)");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (moreB).withDeletionCheck (*this),
                         [this, t] (int r)
                         {
                             if (booth.decks.track (deck) != t) return;
                             if (r == 1) send (DeckAct::gridHere);
                             if (r == 2 && t->bpm < 200) t->bpm = t->bpm * 2;
                             if (r == 3 && t->bpm > 50) t->bpm = t->bpm / 2;
                             if (r == 4 || r == 5)
                             {
                                 const double b = std::max (0.01, t->grid().beat());
                                 t->first = std::fmod (t->first + (r == 4 ? -0.005 : 0.005) + b, b);
                             }
                         });
    }
    [[maybe_unused]] Studio& studio;
    DeckBooth& booth;
    const int deck;
    DeckWave whole;
    Platter platter;
    juce::Slider tempo;
    juce::TextButton play, cue, sync, hot[kHotCues], loopIn, loopOut, reloop, half, twice, modes[kModes], back, forward, jumpText, four, range, moreB;
    juce::Rectangle<int> head, tempoText;
    juce::String lastKey;
    bool cueHeld = false, held[kHotCues] {}, skip = false;
};

// ---------------------------------------------------------------- the mixer
class DeckMixer final : public juce::Component
{
public:
    explicit DeckMixer (DeckBooth& b) : booth (b)
    {
        for (int d = 0; d < kDecks; ++d)
        {
            auto& s = b.decks.deck[d];
            const juce::String n (d == 0 ? "Deck A " : "Deck B ");
            add (d, 0, n + "trim", "Trim: how loud the song comes in", s.trim, 0.5f);
            add (d, 1, n + "high", "High: cymbals and air. Left cuts it out", s.high, 0.5f);
            add (d, 2, n + "mid", "Mid: voices and melodies. Left cuts it out", s.mid, 0.5f);
            add (d, 3, n + "low", "Low: kick and bass. Left cuts it out", s.low, 0.5f);
            add (d, 4, n + "filter", "Filter: left takes the highs away, right the lows, the middle is off", s.filter, 0.5f);
            auto& f = fader[d];
            f.setSliderStyle (juce::Slider::LinearVertical);
            f.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            f.setRange (0, 1, 0);
            f.setTitle (n + "fader");
            f.setTooltip ("How loud this deck is");
            f.onValueChange = [this, d] { booth.decks.deck[d].fader = (float) fader[d].getValue(); };
            addAndMakeVisible (f);
            phones[d].setButtonText ("Ears");
            phones[d].setTitle (n + "in the headphones");
            phones[d].setTooltip ("Hear this deck in the headphones before it is faded in. Needs a sound card with four outputs");
            phones[d].onClick = [this, d] { booth.decks.deck[d].headphones = ! booth.decks.deck[d].headphones; };
            addAndMakeVisible (phones[d]);
        }
        cross.setSliderStyle (juce::Slider::LinearHorizontal);
        cross.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        cross.setRange (0, 1, 0);
        cross.setDoubleClickReturnValue (true, 0.5);
        cross.setTitle ("Crossfader");
        cross.setTooltip ("Crossfader: deck A to the left, deck B to the right");
        cross.onValueChange = [this] { booth.decks.crossfader = (float) cross.getValue(); };
        addAndMakeVisible (cross);
        sharp.setTooltip ("Crossfader: smooth for mixing, sharp for cutting and scratching");
        sharp.onClick = [this] { booth.decks.sharpFader = ! booth.decks.sharpFader; };
        addAndMakeVisible (sharp);
        follow();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (6);
        auto bottom = r.removeFromBottom (34);
        sharp.setBounds (bottom.removeFromRight (64).reduced (1));
        cross.setBounds (bottom);
        auto mid = r;
        auto a = mid.removeFromLeft (mid.getWidth() / 2), b = mid;
        for (int d = 0; d < kDecks; ++d)
        {
            auto c = d == 0 ? a : b;
            auto f = d == 0 ? c.removeFromRight (c.getWidth() / 2) : c.removeFromLeft (c.getWidth() / 2);
            phones[d].setBounds (f.removeFromBottom (24).reduced (1));
            meter[d] = d == 0 ? f.removeFromRight (8).reduced (0, 4) : f.removeFromLeft (8).reduced (0, 4);
            fader[d].setBounds (f);
            const int h = c.getHeight() / 5;
            for (int k = 0; k < 5; ++k) place_ (at (d, k), c.removeFromTop (h));
        }
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 8);
        static const char* const names[2][5] = { { "Trim", "High", "Mid", "Low", "Filter" }, { "Trim", "High", "Mid", "Low", "Filter" } };
        g.setColour (col::textSoft);
        g.setFont (uiFont (11));
        for (auto& k : knobs) g.drawFittedText (names[k->group][k->row], k->label, juce::Justification::centred, 1, 0.6f);
        for (int d = 0; d < kDecks; ++d)
        {
            const float p = juce::jlimit (0.0f, 1.0f, booth.decks.view[d].peak.load());
            g.setColour (col::black.withAlpha (0.6f));
            g.fillRect (meter[d]);
            g.setColour (p > 0.95f ? col::bad : deckColour (d));
            g.fillRect (meter[d].withTop (meter[d].getBottom() - (int) ((float) meter[d].getHeight() * gainToFader (p))));
        }
    }
    void follow()
    {
        for (auto& k : knobs)
            if (! k->knob.isMouseButtonDown()) k->knob.setValue (k->value.load(), juce::dontSendNotification);
        for (int d = 0; d < kDecks; ++d)
        {
            if (! fader[d].isMouseButtonDown()) fader[d].setValue (booth.decks.deck[d].fader, juce::dontSendNotification);
            phones[d].setToggleState (booth.decks.deck[d].headphones, juce::dontSendNotification);
            repaint (meter[d]);
        }

        if (! cross.isMouseButtonDown()) cross.setValue (booth.decks.crossfader, juce::dontSendNotification);
        sharp.setButtonText (booth.decks.sharpFader ? "Sharp" : "Smooth");
    }

private:
    struct Item
    {
        int group, row;
        Knob knob;
        std::atomic<float>& value;
        juce::Rectangle<int> label;
        Item (int g, int r, const juce::String& n, std::atomic<float>& v, float def) : group (g), row (r), knob (n, 0, 1, def), value (v) {}
    };
    void add (int g, int r, const juce::String& name, const juce::String& tip, std::atomic<float>& v, float def)
    {
        auto k = std::make_unique<Item> (g, r, name, v, def);
        auto* raw = k.get();
        k->knob.setTooltip (tip);
        k->knob.onValueChange = [raw] { raw->value = (float) raw->knob.getValue(); };
        addAndMakeVisible (k->knob);
        knobs.push_back (std::move (k));
    }
    Item& at (int g, int r)
    {
        for (auto& k : knobs)
            if (k->group == g && k->row == r) return *k;
        return *knobs.front();
    }
    static void place_ (Item& i, juce::Rectangle<int> a)
    {
        i.label = a.removeFromBottom (std::min (13, a.getHeight() / 3));
        const int s = std::max (12, std::min ({ a.getWidth(), a.getHeight(), 46 }));
        i.knob.setBounds (a.withSizeKeepingCentre (s, s));
    }
    DeckBooth& booth;
    std::vector<std::unique_ptr<Item>> knobs;
    juce::Slider fader[kDecks], cross;
    juce::TextButton phones[kDecks], sharp;
    juce::Rectangle<int> meter[kDecks];
};

// ---------------------------------------------------------------- effects and levels, in one row
class FxBar final : public juce::Component
{
public:
    explicit FxBar (DeckBooth& b) : booth (b)
    {
        const auto knob = [&] (Knob& k, const juce::String& tip, std::atomic<float>& v)
        {
            k.setTooltip (tip);
            auto* raw = &k;
            auto* value = &v;
            k.onValueChange = [raw, value] { *value = (float) raw->getValue(); };
            addAndMakeVisible (k);
        };
        knob (amount, "How much of the effect", b.decks.fxAmount);
        knob (level, "Level: how loud it all is. The recording is not changed by it", b.decks.level);
        knob (ears, "How loud the headphones are", b.decks.phones);
        knob (blend, "Headphones. Left: what is cued. Right: what everyone hears", b.decks.phonesMix);
        const auto step = [this] (juce::TextButton& x, const juce::String& title, int by)
        {
            x.setTitle (title);
            x.setTooltip (title);
            x.onClick = [this, by] { booth.decks.fxBeat = juce::jlimit (0, Decks::kFxBeatCount - 1, booth.decks.fxBeat + by); };
            addAndMakeVisible (x);
        };
        step (shorter, "Effect: fewer beats", -1);
        step (longer, "Effect: more beats", 1);
        for (auto& f : Decks::fxList()) kind.addItem (f.name, kind.getNumItems() + 1);
        kind.setTitle ("Effect");
        kind.setTooltip ("Which effect");
        kind.onChange = [this] { booth.decks.fxKind = kind.getSelectedItemIndex(); };
        place.addItemList ({ "A", "B", "A+B" }, 1);
        place.setTitle ("Effect on");
        place.setTooltip ("What the effect is on");
        place.onChange = [this] { booth.decks.fxTo = place.getSelectedItemIndex(); };
        fxOn.setTooltip ("Effect on or off");
        fxOn.setTitle ("Effect on or off");
        fxOn.onClick = [this] { booth.decks.fxOn = ! booth.decks.fxOn; };
        for (auto* c : std::initializer_list<juce::Component*> { &kind, &place, &fxOn }) addAndMakeVisible (c);
        follow();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (4, 3);
        const bool wide = getWidth() > 760;
        labels.clear();
        const auto knob = [&] (Knob& k, const juce::String& name)
        {
            auto c = r.removeFromRight (wide ? 84 : 38);
            k.setBounds (c.removeFromLeft (36).withSizeKeepingCentre (30, 30));
            if (wide) labels.push_back ({ c, name });
        };
        knob (blend, "Cue / mix");
        knob (ears, "Ears");
        knob (level, "Level");
        r.removeFromRight (10);
        labels.push_back ({ r.removeFromLeft (wide ? 64 : 26), wide ? "Beat FX" : "FX" });
        kind.setBounds (r.removeFromLeft (juce::jlimit (90, 150, r.getWidth() / 4)).reduced (2));
        place.setBounds (r.removeFromLeft (wide ? 84 : 66).reduced (2));
        shorter.setBounds (r.removeFromLeft (28).reduced (2));
        beatText = r.removeFromLeft (wide ? 70 : 34);
        longer.setBounds (r.removeFromLeft (28).reduced (2));
        amount.setBounds (r.removeFromLeft (38).withSizeKeepingCentre (30, 30));
        fxOn.setBounds (r.removeFromLeft (64).reduced (2));
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 8);
        g.setColour (col::textSoft);
        g.setFont (uiFont (13));
        for (auto& [r, t] : labels) g.drawFittedText (t, r, juce::Justification::centredLeft, 1, 0.7f);
        const double beats = Decks::kFxBeats[juce::jlimit (0, Decks::kFxBeatCount - 1, booth.decks.fxBeat.load())], bpm = booth.decks.fxBpm();
        auto r = beatText;
        if (bpm > 0 && r.getWidth() > 50)
        {
            g.setFont (uiFont (10));
            g.drawFittedText (juce::String (bpm, 1) + " BPM", r.removeFromBottom (12), juce::Justification::centred, 1, 0.6f);
        }
        g.setColour (booth.decks.fxOn ? col::warn : col::text);
        g.setFont (uiFont (17, true));
        g.drawFittedText (beats < 1 ? "1/" + juce::String ((int) std::lround (1 / beats)) : juce::String ((int) beats), r, juce::Justification::centred, 1, 0.6f);
    }
    void follow()
    {
        const auto at = [] (Knob& k, float v)
        {
            if (! k.isMouseButtonDown()) k.setValue (v, juce::dontSendNotification);
        };
        at (amount, booth.decks.fxAmount);
        at (level, booth.decks.level);
        at (ears, booth.decks.phones);
        at (blend, booth.decks.phonesMix);
        if (kind.getSelectedItemIndex() != booth.decks.fxKind) kind.setSelectedItemIndex (booth.decks.fxKind, juce::dontSendNotification);
        if (place.getSelectedItemIndex() != booth.decks.fxTo) place.setSelectedItemIndex (booth.decks.fxTo, juce::dontSendNotification);
        fxOn.setToggleState (booth.decks.fxOn, juce::dontSendNotification);
        fxOn.setButtonText (booth.decks.fxOn ? "On" : "Off");
        repaint (beatText);
    }

private:
    DeckBooth& booth;
    Knob amount { "Effect amount", 0, 1, 0.5 }, level { "Master level", 0, 1, 0.8 }, ears { "Headphone level", 0, 1, 0.7 }, blend { "Headphone mix", 0, 1, 0.5 };
    juce::TextButton shorter { "<" }, longer { ">" }, fxOn;
    juce::ComboBox kind, place;
    juce::Rectangle<int> beatText;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> labels;
};

// ---------------------------------------------------------------- all keys, and what goes with one
class KeyWheel final : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (int key, bool minor)> onPick;
    int key = -1;
    bool minor = false;
    int counts[12][2] {};
    KeyWheel()
    {
        setTitle ("Key wheel");
        setTooltip ("Keys next to each other sound well together. Click one to see only songs that go with it; click it again for all");
    }
    void paint (juce::Graphics& g) override
    {
        const auto c = getLocalBounds().toFloat().getCentre();
        const float s = std::min (getWidth(), getHeight()) * 0.49f;
        for (int k = 0; k < 12; ++k)
            for (bool m : { false, true })
            {
                const int at = openKey (k, m).getIntValue() - 1;
                const float a0 = juce::MathConstants<float>::twoPi * ((float) at - 0.5f) / 12, a1 = a0 + juce::MathConstants<float>::twoPi / 12;
                const float outer = m ? s * 0.68f : s, inner = m ? s * 0.36f : 0.69f * s;
                juce::Path p;
                p.addPieSegment (c.x - outer, c.y - outer, outer * 2, outer * 2, a0 + 0.012f, a1 - 0.012f, inner / outer);
                const int fits = key < 0 ? 100 : keyMatch (key, minor, k, m);
                const auto colour = keyColour (k, m);
                g.setColour (fits >= 85 ? colour.withAlpha (key < 0 ? 0.45f : 0.85f) : colour.withAlpha (0.1f));
                g.fillPath (p);
                if (k == key && m == minor)
                {
                    g.setColour (col::white);
                    g.strokePath (p, juce::PathStrokeType (2.2f));
                }
                const float mid = (a0 + a1) / 2, rad = (outer + inner) / 2;
                const auto box = juce::Rectangle<float> (s * 0.34f, s * 0.26f).withCentre ({ c.x + rad * std::sin (mid), c.y - rad * std::cos (mid) });
                g.setColour (fits >= 85 && key >= 0 ? col::black : col::white.withAlpha (fits >= 85 ? 1.0f : 0.4f));
                g.setFont (uiFont (std::max (9.0f, s * 0.085f), true));
                g.drawText (openKey (k, m), box.withTrimmedBottom (box.getHeight() / 2), juce::Justification::centredBottom);
                g.setFont (uiFont (std::max (8.0f, s * 0.062f)));
                g.drawText (counts[k][m] > 0 ? juce::String (counts[k][m]) : juce::String ("-"), box.withTrimmedTop (box.getHeight() / 2), juce::Justification::centredTop);
            }
        g.setColour (col::text);
        g.setFont (uiFont (std::max (10.0f, s * 0.1f), true));
        g.drawFittedText (key < 0 ? juce::String ("All keys") : keyWords (key, minor), juce::Rectangle<float> (s * 0.66f, s * 0.4f).withCentre (c).toNearestInt(),
                          juce::Justification::centred, 2, 0.6f);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto c = getLocalBounds().toFloat().getCentre();
        const float s = std::min (getWidth(), getHeight()) * 0.49f, d = e.position.getDistanceFrom (c);
        if (d < s * 0.34f || d > s)
        {
            choose (-1, false);
            return;
        }
        float a = std::atan2 (e.position.x - c.x, c.y - e.position.y);
        if (a < 0) a += juce::MathConstants<float>::twoPi;
        const int at = (int) std::floor (a / juce::MathConstants<float>::twoPi * 12 + 0.5f) % 12 + 1;
        const bool m = d < s * 0.685f;
        for (int k = 0; k < 12; ++k)
            if (openKey (k, m).getIntValue() == at)
            {
                if (k == key && m == minor)
                    choose (-1, false);
                else
                    choose (k, m);
                return;
            }
    }
    void choose (int k, bool m)
    {
        key = k;
        minor = m;
        if (onPick) onPick (k, m);
        repaint();
    }
};

// ---------------------------------------------------------------- the page
class CdPage final : public Page, public DropHints, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget, private juce::ListBoxModel
{
public:
    CdPage (Studio& s, Shell& sh)
        : Page (s, sh, "CD Blade", Icon::disc, 0xff00e5ff),
          booth (*s.booth),
          a (s, booth, 0),
          b (s, booth, 1),
          mixer (booth),
          fx (booth),
          near_ { { booth, 0, false }, { booth, 1, false } }
    {
        for (auto* c : std::initializer_list<juce::Component*> { &near_[0],    &near_[1], &a,     &b,     &mixer,  &fx,        &list,   &places,  &search,
                                                                 &sort,        &filter,   &loadA, &loadB, &record, &setButton, &usb,    &more,    &playView,
                                                                 &libraryView, &keysView, &wheel, &hear,  &again,  &cuePoints, &fixKey, &stopWork })
            addAndMakeVisible (c);
        int i = 0;
        for (auto* v : { &playView, &libraryView, &keysView })
        {
            v->setClickingTogglesState (false);
            v->setTitle (juce::String ("View: ") + v->getButtonText());
            v->onClick = [this, i] { setView (i); };
            ++i;
        }
        playView.setTooltip ("Both decks, the mixer and your songs");
        libraryView.setTooltip ("All the room for songs, set lists and drives");
        keysView.setTooltip ("Finds key, energy, tempo and cue points of your songs, and what goes with what");
        search.setTitle ("Search songs");
        search.setTextToShowWhenEmpty ("Search: name, bpm:120-130, key:8m, energy:7", col::textSoft);
        search.onTextChange = [this] { fill(); };
        sort.setTitle ("Sort songs by");
        sort.setTooltip ("Goes with A or B puts the songs that mix best with that deck first: key, tempo and energy");
        sort.addItemList ({ "In order", "Goes with A", "Goes with B", "Tempo", "Key", "Energy", "Name" }, 1);
        sort.setSelectedId (1, juce::dontSendNotification);
        sort.onChange = [this] { fill(); };
        filter.setTitle ("Which songs");
        filter.setTooltip ("All, your favourites, or the ones switched off");
        filter.addItemList ({ "All", "Favourites", "In key with A", "In key with B", "Switched off" }, 1);
        filter.setSelectedId (1, juce::dontSendNotification);
        filter.onChange = [this] { fill(); };
        loadA.setTooltip ("Load the chosen song on deck A");
        loadB.setTooltip ("Load the chosen song on deck B");
        loadA.onClick = [this] { loadChosen (0); };
        loadB.onClick = [this] { loadChosen (1); };
        record.setTooltip ("Records what comes out of the mixer");
        record.setColour (juce::TextButton::buttonOnColourId, col::bad);
        record.onClick = [this]
        {
            const bool on = ! booth.isRecording();
            if (const auto e = booth.record (on); e.isNotEmpty()) studio.toast (e, true);
            if (! on && booth.lastMix.existsAsFile()) mixMenu();
        };
        setButton.setTooltip ("Set lists: make one, put it in the best order, play it mixed, or make a mix of it");
        setButton.onClick = [this] { setMenu(); };
        usb.setTooltip ("USB drives and rekordbox: take playlists in, put yours on");
        usb.onClick = [this] { usbMenu(); };
        more.setTooltip ("Controller, folders, analysing, the last mix");
        more.onClick = [this] { moreMenu(); };
        hear.setTooltip ("Finds tempo, key, energy and parts of the chosen songs, or of all that are shown. It listens in the background; nothing leaves this computer");
        hear.onClick = [this]
        {
            if (booth.toAnalyse() > 0)
                booth.stopAnalysing();
            else
                booth.analyse (chosenOrAll(), false);
        };
        again.setTooltip ("Listens to the chosen songs anew, also when their key came from elsewhere");
        again.onClick = [this]
        {
            if (chosen().empty())
                studio.toast ("Choose songs in the list first");
            else
                booth.analyse (chosen(), true);
        };
        cuePoints.setTooltip ("Up to eight cue points where a song changes, for the chosen songs or all that are shown. Songs that have cues keep them");
        cuePoints.onClick = [this]
        {
            const int n = booth.cuePoints (chosenOrAll());
            studio.toast (n > 0 ? juce::String (n) + (n == 1 ? " song has" : " songs have") + " cue points now"
                                : juce::String ("These have cues already, or were not listened to yet"));
        };
        fixKey.setTooltip ("Sets the key by hand, or halves or doubles the tempo");
        fixKey.onClick = [this] { fixMenu(); };
        stopWork.setTooltip ("Stops what is being done");
        stopWork.onClick = [this] { booth.stopBusy(); };
        wheel.onPick = [this] (int, bool) { fill(); };
        for (auto* l : { &list, &places })
        {
            l->setRowHeight (l == &list ? 28 : 26);
            l->getProperties().set ("nav", true);
            l->setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        }
        list.setModel (this);
        list.setTitle ("Songs");
        list.setMultipleSelectionEnabled (true);
        setInfo (list, "Songs: double-click loads on the free deck, right-click for more, drag onto a deck, a set list, or anywhere else.");
        list.addMouseListener (this, true);
        placeModel.page = this;
        places.setModel (&placeModel);
        places.setTitle ("Where songs come from");
        setInfo (places, "Your songs, set lists, rekordbox playlists and drives. Drop songs on a set list; right-click for more.");
        booth.onBrowse = [this] (int by)
        {
            if (rows.empty()) return;
            list.selectRow (juce::jlimit (0, (int) rows.size() - 1, list.getSelectedRow() + by));
        };
        booth.onLoadPressed = [this] (int d) { loadChosen (d); };
        onDeckDrop = [this] (const juce::File& f) { booth.load (booth.freeDeck(), f); };
        frames = std::make_unique<juce::VBlankAttachment> (this,
                                                           [this] (double)
                                                           {
                                                               if (view == 0 && isShowing())
                                                                   for (auto& w : near_) w.glide();
                                                           });
        booth.rescan();
        fill();
        setView (0);
    }
    ~CdPage() override
    {
        booth.onBrowse = nullptr;
        booth.onLoadPressed = nullptr;
        onDeckDrop = nullptr;
    }
    bool wantsRoom() const override { return true; }
    juce::String help() const override
    {
        return view == 2   ? "Listen finds keys. Click the wheel to see what goes with a key"
               : view == 1 ? "Drag songs onto a set list. Right-click a playlist to take it in or put it on a drive"
                           : "Load a song on each deck, press Sync, and move the crossfader. Record keeps the mix";
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        auto top = r.removeFromTop (34);
        fitRow (top, { { &playView, 70 }, { &libraryView, 84 }, { &keysView, 70 } }, { { &more, 66 }, { &usb, 66 }, { &setButton, 74 }, { &record, 112 }, { &stopWork, 64 } });
        status = top.reduced (8, 0).withTrimmedLeft (236).withTrimmedRight (398);
        r.removeFromTop (4);
        const bool play = view == 0;
        if (play)
        {
            const int wave = juce::jlimit (26, 74, r.getHeight() / 11);
            near_[0].setBounds (r.removeFromTop (wave));
            r.removeFromTop (2);
            near_[1].setBounds (r.removeFromTop (wave));
            r.removeFromTop (4);
            auto decks = r.removeFromTop (juce::jlimit (270, 440, r.getHeight() * 60 / 100));
            fx.setBounds (decks.removeFromBottom (44).withTrimmedTop (4));
            const int mw = juce::jlimit (170, 250, decks.getWidth() * 18 / 100), dw = (decks.getWidth() - mw) / 2;
            a.setBounds (decks.removeFromLeft (dw).reduced (1));
            mixer.setBounds (decks.removeFromLeft (mw).reduced (3, 1));
            b.setBounds (decks.reduced (1));
            r.removeFromTop (4);
        }
        places.setBounds (r.removeFromLeft (juce::jlimit (130, 230, r.getWidth() / 5)));
        r.removeFromLeft (6);
        if (view == 2)
        {
            auto side = r.removeFromRight (juce::jlimit (180, 400, r.getWidth() * 34 / 100));
            r.removeFromRight (6);
            auto buttons = side.removeFromTop (34);
            fitRow (buttons, { { &hear, 92 }, { &again, 92 }, { &cuePoints, 92 }, { &fixKey, 66 } });
            auto w = side.removeFromTop (std::min (side.getWidth(), side.getHeight() * 60 / 100));
            wheel.setBounds (w.reduced (2));
            about = side.withTrimmedTop (6);
        }
        auto bar = r.removeFromTop (32);
        fitRow (bar, { { &loadA, 64 }, { &loadB, 64 } }, { { &filter, 112 }, { &sort, 112 }, { &search, 300 } });
        header = r.removeFromTop (20);
        list.setBounds (r);
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (col::textSoft);
        g.setFont (uiFont (12));
        auto h = header.withTrimmedRight (list.getVerticalScrollBar().isVisible() ? list.getVerticalScrollBar().getWidth() : 0);
        const auto c = columns (h);
        g.drawText ("Song", c.name, juce::Justification::centredLeft);
        if (! c.artist.isEmpty()) g.drawText ("Artist", c.artist, juce::Justification::centredLeft);
        g.drawText ("BPM", c.bpm, juce::Justification::centredRight);
        g.drawText ("Key", c.key, juce::Justification::centredRight);
        if (! c.second.isEmpty()) g.drawText ("Or", c.second, juce::Justification::centredRight);
        if (! c.sure.isEmpty()) g.drawText ("Sure", c.sure, juce::Justification::centredRight);
        if (! c.energy.isEmpty()) g.drawText ("Energy", c.energy, juce::Justification::centredRight);
        if (! c.cues.isEmpty()) g.drawText ("Cues", c.cues, juce::Justification::centredRight);
        g.drawText ("Time", c.time, juce::Justification::centredRight);
        if (! c.fits.isEmpty()) g.drawText ("Fits", c.fits, juce::Justification::centredRight);
        g.setColour (col::green.withAlpha (0.35f));
        g.fillRect (header.withTop (header.getBottom() - 1));
        // what is going on
        juce::String now = booth.isBusy() ? booth.busyText + "  " + juce::String (juce::roundToInt (booth.busyProgress() * 100)) + "%" : booth.setText();
        if (now.isEmpty() && booth.toAnalyse() > 0) now = "Listening: " + juce::String (booth.toAnalyse()) + " songs left";
        if (now.isEmpty() && booth.isReading()) now = "Reading the drive...";
        if (now.isEmpty()) now = juce::String ((int) rows.size()) + (rows.size() == 1 ? " song" : " songs");
        g.setColour (col::text);
        g.setFont (uiFont (14));
        g.drawFittedText (now, status, juce::Justification::centred, 1, 0.7f);
        if (view == 2) paintAbout (g);
    }
    void tick() override
    {
        if (view == 0)
        {
            a.follow();
            b.follow();
            mixer.follow();
            fx.follow();
            // a screen that does not call, such as one that is switched off
            for (auto& w : near_)
                if (juce::Time::getMillisecondCounterHiRes() - w.lastGlide() > 60) w.glide();
        }
        // songs that are listened to come one by one: the list is made anew now and then, not for each
        const auto now = juce::Time::getMillisecondCounter();
        if (booth.version != seen || (booth.heardVersion != seenHeard && now - filledAt > 1500)) fill();
        record.setToggleState (booth.isRecording(), juce::dontSendNotification);
        record.setButtonText (booth.isRecording() ? "Stop  " + clock (booth.recordedSeconds()) : juce::String ("Record mix"));
        stopWork.setVisible (booth.isBusy());
        hear.setButtonText (booth.toAnalyse() > 0 ? "Stop (" + juce::String (booth.toAnalyse()) + ")" : juce::String ("Listen"));
        more.setToggleState (booth.controllerName().isNotEmpty(), juce::dontSendNotification);
        if (++ticks % 6 == 0)
        {
            repaint (status);
            if (view == 2) repaint (about);
        }
    }

    // ---- dragging: a song onto a deck or a set list
    juce::String dropHint (const juce::String& what, juce::Point<int> p) override
    {
        if (readDrop (studio, what).files.isEmpty()) return {};
        if (const int s = setAt (p); s >= 0) return "Put in " + booth.sets[(size_t) s].name;
        if (here.kind == Place::set && list.getBounds().contains (p)) return "Put in " + booth.sets[(size_t) here.index].name + " here";
        return deckAt (p) < 0 ? juce::String ("Load on a deck") : "Load on deck " + juce::String (deckAt (p) == 0 ? "A" : "B");
    }
    bool isInterestedInDragSource (const SourceDetails& d) override { return isDrop (d.description, "file clip slot"); }
    void itemDropped (const SourceDetails& d) override
    {
        const auto f = readDrop (studio, d.description).files;
        if (! f.isEmpty()) dropped (f, d.localPosition);
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override
    {
        return std::any_of (f.begin(), f.end(), [] (auto& x) { return isSoundFile (x); });
    }
    void filesDropped (const juce::StringArray& f, int x, int y) override
    {
        juce::StringArray sounds;
        for (auto& s : f)
            if (isSoundFile (s)) sounds.add (s);
        if (! sounds.isEmpty()) dropped (sounds, { x, y });
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 8 || e.mods.isRightButtonDown()) return;
        const auto p = e.getEventRelativeTo (&list).getMouseDownPosition();
        if (! list.getLocalBounds().contains (p)) return;
        const int r = list.getRowContainingPosition (p.x, p.y);
        if (r < 0 || r >= (int) rows.size()) return;
        dragged = chosen();
        if (std::find (dragged.begin(), dragged.end(), rows[(size_t) r].path) == dragged.end()) dragged = { rows[(size_t) r].path };
        startDrag (studio, *this, "file:" + rows[(size_t) r].path);
    }

    // ---- also for tests
    void setView (int v)
    {
        view = v;
        int i = 0;
        for (auto* x : { &playView, &libraryView, &keysView }) x->setToggleState (i++ == v, juce::dontSendNotification);
        for (auto* c : std::initializer_list<juce::Component*> { &near_[0], &near_[1], &a, &b, &mixer, &fx }) c->setVisible (v == 0);
        for (auto* c : std::initializer_list<juce::Component*> { &wheel, &hear, &again, &cuePoints, &fixKey }) c->setVisible (v == 2);
        if (v != 2 && wheel.key >= 0) wheel.choose (-1, false);
        stopWork.setVisible (booth.isBusy());
        resized();
        repaint();
    }

private:
    struct Place
    {
        enum Kind
        {
            header,
            all,
            favourites,
            set,
            library,      // all of one
            list
        };
        int kind = all, library_ = -1, index = -1;      // library_: -1 the collection, or a drive
        juce::String name;
        bool operator== (const Place& o) const { return kind == o.kind && library_ == o.library_ && index == o.index && (kind != header || name == o.name); }
    };
    struct PlaceModel final : juce::ListBoxModel
    {
        CdPage* page = nullptr;
        int getNumRows() override { return (int) page->placeRows.size(); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
        {
            if (row < 0 || row >= (int) page->placeRows.size()) return;
            const auto& p = page->placeRows[(size_t) row];
            auto r = juce::Rectangle<int> (w, h).reduced (6, 0);
            if (p == page->here) drawGloss (g, juce::Rectangle<int> (w, h).toFloat().reduced (1), 4, col::green);
            if (p.kind == Place::header)
            {
                g.setColour (col::greenLight);
                g.setFont (uiFont (13, true));
                g.drawFittedText ((page->closed.contains (p.name) ? "+  " : "-  ") + p.name.toUpperCase(), r, juce::Justification::centredLeft, 1, 0.8f);
                return;
            }
            r.removeFromLeft (10);
            g.setColour (col::text);
            g.setFont (uiFont (14));
            const int n = page->countOf (p);
            auto c = r.removeFromRight (40);
            g.drawFittedText (p.name, r, juce::Justification::centredLeft, 1, 0.75f);
            g.setColour (col::textSoft);
            g.setFont (uiFont (12));
            if (n >= 0) g.drawText (juce::String (n), c, juce::Justification::centredRight);
        }
        void listBoxItemClicked (int row, const juce::MouseEvent& e) override { page->placeClicked (row, e.mods.isRightButtonDown()); }
        juce::String getTooltipForRow (int row) override { return row >= 0 && row < (int) page->placeRows.size() ? page->placeRows[(size_t) row].name : juce::String(); }
    };
    struct Columns
    {
        juce::Rectangle<int> name, artist, bpm, key, second, sure, energy, cues, time, fits;
    };
    Columns columns (juce::Rectangle<int> r) const
    {
        Columns c;
        r = r.reduced (6, 0);
        const bool keys = view == 2, wide = r.getWidth() > 520;
        const int by = sort.getSelectedId();
        if (by == 2 || by == 3) c.fits = r.removeFromRight (48);
        c.time = r.removeFromRight (48);
        if (wide) c.cues = r.removeFromRight (42);
        if (r.getWidth() > 330) c.energy = r.removeFromRight (52);
        if (keys && wide) c.sure = r.removeFromRight (46);
        if (keys && wide) c.second = r.removeFromRight (46);
        c.key = r.removeFromRight (wide ? 112 : 42);
        c.bpm = r.removeFromRight (62);
        r.removeFromLeft (24);
        if (r.getWidth() > 420) c.artist = r.removeFromRight (r.getWidth() * 2 / 5);
        c.name = r;
        return c;
    }
    std::shared_ptr<DjLibrary> libraryOf (const Place& p) const
    {
        if (p.kind != Place::library && p.kind != Place::list) return nullptr;
        if (p.library_ < 0) return booth.collection();
        return p.library_ < (int) booth.libraries().size() ? booth.libraries()[(size_t) p.library_] : nullptr;
    }
    int countOf (const Place& p) const
    {
        if (p.kind == Place::all) return (int) booth.songs().size();
        if (p.kind == Place::favourites) return (int) std::count_if (booth.songs().begin(), booth.songs().end(), [] (auto& s) { return s.star; });
        if (p.kind == Place::set) return p.index < (int) booth.sets.size() ? (int) booth.sets[(size_t) p.index].paths.size() : 0;
        const auto l = libraryOf (p);
        if (l == nullptr) return -1;
        return p.kind == Place::library ? (int) l->songs.size() : p.index < (int) l->lists.size() ? (int) l->lists[(size_t) p.index].songs.size() : -1;
    }
    void fillPlaces()
    {
        placeRows.clear();
        const auto add = [&] (int kind, int lib, int index, const juce::String& name) { placeRows.push_back ({ kind, lib, index, name }); };
        add (Place::all, -1, -1, "All my songs");
        add (Place::favourites, -1, -1, "Favourites");
        add (Place::header, -1, -1, "Set lists");
        if (! closed.contains ("Set lists"))
            for (int i = 0; i < (int) booth.sets.size(); ++i) add (Place::set, -1, i, booth.sets[(size_t) i].name);
        const auto library = [&] (const DjLibrary& l, int which, const juce::String& title)
        {
            add (Place::header, which, -1, title);
            if (closed.contains (title)) return;
            add (Place::library, which, -1, l.problem.isNotEmpty() ? l.problem : juce::String ("All songs"));
            for (int i = 0; i < (int) l.lists.size(); ++i)
                if (! l.lists[(size_t) i].songs.empty()) add (Place::list, which, i, l.lists[(size_t) i].name);
        };
        for (int i = 0; i < (int) booth.libraries().size(); ++i)
        {
            const auto& l = *booth.libraries()[(size_t) i];
            library (l, i, "Drive " + l.root.getFullPathName().substring (0, 2) + " " + l.name);
        }
        if (const auto c = booth.collection()) library (*c, -1, "rekordbox");
        // what was shown may be gone
        if (std::find (placeRows.begin(), placeRows.end(), here) == placeRows.end() && countOf (here) < 0) here = placeRows.front();
        if (here.kind == Place::set && here.index >= (int) booth.sets.size()) here = placeRows.front();
        places.updateContent();
        places.repaint();
    }
    void placeClicked (int row, bool right)
    {
        if (row < 0 || row >= (int) placeRows.size()) return;
        const auto p = placeRows[(size_t) row];
        if (p.kind == Place::header)
        {
            if (right) return;
            if (closed.contains (p.name))
                closed.removeString (p.name);
            else
                closed.add (p.name);
            fillPlaces();
            return;
        }
        here = p;
        sort.setSelectedId (1, juce::dontSendNotification);
        fill();
        list.scrollToEnsureRowIsOnscreen (0);
        if (! right) return;
        if (p.kind == Place::set) setMenu();
        if (p.kind == Place::list || p.kind == Place::library) usbMenu();
    }
    int deckAt (juce::Point<int> p) const
    {
        if (view != 0) return -1;
        for (int d = 0; d < kDecks; ++d)
            if (near_[d].getBounds().contains (p)) return d;
        return a.getBounds().contains (p) ? 0 : b.getBounds().contains (p) ? 1 : -1;
    }
    int setAt (juce::Point<int> p) const
    {
        if (! places.getBounds().contains (p)) return -1;
        const auto at = p - places.getPosition();
        const int r = places.getRowContainingPosition (at.x, at.y);
        return r >= 0 && r < (int) placeRows.size() && placeRows[(size_t) r].kind == Place::set ? placeRows[(size_t) r].index : -1;
    }
    void dropped (const juce::StringArray& files, juce::Point<int> p)
    {
        // several songs dragged together count together
        std::vector<juce::String> paths;
        if (files.size() == 1 && std::find (dragged.begin(), dragged.end(), files[0]) != dragged.end())
            paths = dragged;
        else
            for (auto& f : files) paths.push_back (f);
        dragged.clear();
        if (const int s = setAt (p); s >= 0)
        {
            auto& to = booth.sets[(size_t) s].paths;
            to.insert (to.end(), paths.begin(), paths.end());
            booth.setsChanged();
            return;
        }
        if (here.kind == Place::set && list.getBounds().contains (p) && here.index < (int) booth.sets.size())
        {
            const auto at = p - list.getPosition();
            const int row = list.getInsertionIndexForPosition (at.x, at.y);
            auto& to = booth.sets[(size_t) here.index].paths;
            size_t where = sort.getSelectedId() == 1 && row >= 0 && rows.size() == to.size() ? std::min (to.size(), (size_t) row) : to.size();
            for (auto& x : paths)
                if (const auto it = std::find (to.begin(), to.end(), x); it != to.end())      // moved within it
                {
                    if ((size_t) (it - to.begin()) < where) --where;
                    to.erase (it);
                }
            to.insert (to.begin() + (std::ptrdiff_t) where, paths.begin(), paths.end());
            booth.setsChanged();
            return;
        }
        booth.load (deckAt (p) >= 0 ? deckAt (p) : booth.freeDeck(), juce::File (paths.front()));
    }
    void loadChosen (int d)
    {
        const int r = list.getSelectedRow();
        if (r >= 0 && r < (int) rows.size())
            booth.load (d, juce::File (rows[(size_t) r].path));
        else
            studio.toast ("Choose a song in the list first");
    }
    std::vector<juce::String> chosen() const
    {
        std::vector<juce::String> out;
        const auto s = list.getSelectedRows();
        for (int i = 0; i < s.size(); ++i)
            if (s[i] >= 0 && s[i] < (int) rows.size()) out.push_back (rows[(size_t) s[i]].path);
        return out;
    }
    std::vector<juce::String> shown() const
    {
        std::vector<juce::String> out;
        for (auto& r : rows) out.push_back (r.path);
        return out;
    }
    std::vector<juce::String> chosenOrAll() const { return list.getNumSelectedRows() > 1 || (list.getNumSelectedRows() == 1 && view != 2) ? chosen() : shown(); }
    MixFacts facts (int d) const
    {
        auto m = booth.on (d).mix();
        if (booth.decks.track (d) == nullptr) return {};
        if (m.key >= 0) m.key = ((m.key + (int) std::lround (booth.decks.deck[d].shift.load())) % 12 + 12) % 12;
        if (const double now = booth.decks.bpmNow (d); now > 0) m.bpm = now;
        return m;
    }
    std::vector<SongFacts> source() const
    {
        std::vector<SongFacts> out;
        if (here.kind == Place::set)
        {
            if (here.index < (int) booth.sets.size())
                for (auto& p : booth.sets[(size_t) here.index].paths) out.push_back (booth.facts (p));
        }
        else if (const auto l = libraryOf (here))
        {
            if (here.kind == Place::library)
                for (auto& s : l->songs) out.push_back (booth.facts (s.path));
            else if (here.index < (int) l->lists.size())
                for (int i : l->lists[(size_t) here.index].songs) out.push_back (booth.facts (l->songs[(size_t) i].path));
        }
        else
            for (auto& s : booth.songs())
                if (here.kind != Place::favourites || s.star) out.push_back (booth.facts (s.path));
        return out;
    }
    void fill()
    {
        seen = booth.version;
        seenHeard = booth.heardVersion;
        filledAt = juce::Time::getMillisecondCounter();
        fillPlaces();
        const auto keep = chosen();
        rows.clear();
        juce::StringArray words;
        double lo = 0, hi = 0;
        juce::String key;
        int energy = 0;
        for (auto& w : juce::StringArray::fromTokens (search.getText(), " ", "\""))
        {
            const auto t = w.unquoted().trim().toLowerCase();
            const auto v = t.fromFirstOccurrenceOf (":", false, false);
            if (t.startsWith ("bpm:"))
            {
                lo = v.upToFirstOccurrenceOf ("-", false, false).getDoubleValue();
                hi = v.contains ("-") ? v.fromFirstOccurrenceOf ("-", false, false).getDoubleValue() : lo + 0.99;
            }
            else if (t.startsWith ("key:"))
                key = v;
            else if (t.startsWith ("energy:"))
                energy = v.getIntValue();
            else if (t.isNotEmpty())
                words.add (t);
        }
        const int which = filter.getSelectedId(), by = sort.getSelectedId();
        const MixFacts other[2] { facts (0), facts (1) };
        for (auto& c : wheel.counts) c[0] = c[1] = 0;
        for (auto& s : source())
        {
            if ((which == 5) != s.off) continue;
            if (which == 2 && ! s.star) continue;
            if (which == 3 || which == 4)
            {
                const auto& o = other[which - 3];
                if (o.key < 0 || s.key < 0 || keyMatch (o.key, o.minor, s.key, s.minor) < 85) continue;
            }
            if (lo > 0 && ! (s.bpm >= lo - 0.005 && s.bpm <= hi)) continue;
            if (energy > 0 && s.energy != energy) continue;
            if (key.isNotEmpty() && ! openKey (s.key, s.minor).equalsIgnoreCase (key) && ! keyWords (s.key, s.minor).startsWithIgnoreCase (key)) continue;
            bool all = true;
            const auto hay = words.isEmpty() ? juce::String() : (s.path + " " + s.title + " " + s.artist).toLowerCase();
            for (auto& w : words) all = all && (w.startsWith ("-") && w.length() > 1 ? ! hay.contains (w.substring (1)) : hay.contains (w));
            if (! all) continue;
            if (s.key >= 0) ++wheel.counts[s.key][s.minor];
            if (wheel.key >= 0 && (s.key < 0 || keyMatch (wheel.key, wheel.minor, s.key, s.minor) < 85)) continue;
            rows.push_back (s);
        }
        wheel.repaint();
        const bool ordered = here.kind == Place::set || here.kind == Place::list;
        if (! ordered || by != 1)
        {
            std::vector<std::pair<juce::String, size_t>> names;
            names.reserve (rows.size());
            for (size_t i = 0; i < rows.size(); ++i) names.push_back ({ rows[i].name().toLowerCase(), i });
            std::stable_sort (names.begin(), names.end(), [] (auto& x, auto& y) { return x.first < y.first; });
            std::vector<SongFacts> sorted;
            sorted.reserve (rows.size());
            for (auto& [n, i] : names) sorted.push_back (std::move (rows[i]));
            rows = std::move (sorted);
        }
        if (by == 2 || by == 3)
        {
            const auto& o = other[by - 2];
            std::stable_sort (rows.begin(), rows.end(), [&o] (auto& x, auto& y) { return (x.bpm > 0 ? mixMatch (o, x.mix()) : -1) > (y.bpm > 0 ? mixMatch (o, y.mix()) : -1); });
        }
        if (by == 4) std::stable_sort (rows.begin(), rows.end(), [] (auto& x, auto& y) { return x.bpm < y.bpm; });
        if (by == 5)
            std::stable_sort (rows.begin(), rows.end(),
                              [] (auto& x, auto& y) { return openKey (x.key, x.minor).getIntValue() * 2 + x.minor < openKey (y.key, y.minor).getIntValue() * 2 + y.minor; });
        if (by == 6) std::stable_sort (rows.begin(), rows.end(), [] (auto& x, auto& y) { return x.energy > y.energy; });
        list.updateContent();
        juce::SparseSet<int> selected;
        const std::set<juce::String> kept (keep.begin(), keep.end());
        for (int i = 0; i < (int) rows.size() && ! kept.empty(); ++i)
            if (kept.count (rows[(size_t) i].path) != 0) selected.addRange ({ i, i + 1 });
        list.setSelectedRows (selected, juce::dontSendNotification);
        list.repaint();
        repaint();
    }
    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override
    {
        if (row < 0 || row >= (int) rows.size()) return;
        const auto& s = rows[(size_t) row];
        const auto full = juce::Rectangle<int> (w, h);
        if (sel)
            drawGloss (g, full.toFloat().reduced (1), 4, col::green);
        else if (row % 2 == 1)
        {
            g.setColour (col::white.withAlpha (0.025f));
            g.fillRect (full);
        }
        const auto c = columns (full);
        drawIcon (g, s.star ? Icon::star : Icon::disc, juce::Rectangle<int> (6, 0, 18, h).withSizeKeepingCentre (14, 14).toFloat(), s.star ? col::warn : col::silverDark);
        g.setFont (uiFont (14));
        g.setColour (s.off ? col::textSoft : col::text);
        const auto title = here.kind == Place::set && sort.getSelectedId() == 1 ? juce::String (row + 1) + ".  " : juce::String();
        g.drawFittedText (title + (c.artist.isEmpty() || s.title.isEmpty() ? s.name() : s.title), c.name, juce::Justification::centredLeft, 1, 0.8f);
        g.setFont (uiFont (13));
        g.setColour (col::textSoft);
        if (! c.artist.isEmpty()) g.drawFittedText (s.artist, c.artist.reduced (4, 0), juce::Justification::centredLeft, 1, 0.8f);
        g.drawText (s.seconds > 0 ? clock (s.seconds) : juce::String(), c.time, juce::Justification::centredRight);
        if (! c.energy.isEmpty()) g.drawText (s.energy > 0 ? juce::String (s.energy) : juce::String(), c.energy, juce::Justification::centredRight);
        if (! c.cues.isEmpty())
        {
            const auto n = std::count_if (std::begin (s.cues), std::end (s.cues), [] (double x) { return x >= 0; });
            g.drawText (n > 0 ? juce::String ((int) n) : juce::String(), c.cues, juce::Justification::centredRight);
        }
        if (! c.sure.isEmpty()) g.drawText (s.keySure > 0 ? juce::String (juce::roundToInt (s.keySure * 100)) + "%" : juce::String(), c.sure, juce::Justification::centredRight);
        if (! c.second.isEmpty()) g.drawText (openKey (s.key2, s.minor2), c.second, juce::Justification::centredRight);
        g.setColour (s.bpm > 0 ? col::text : col::textSoft);
        g.drawText (s.bpm > 0 ? juce::String (s.bpm, 1) : juce::String ("..."), c.bpm, juce::Justification::centredRight);
        g.setColour (keyColour (s.key, s.minor));
        g.drawText (c.key.getWidth() > 60 ? openKey (s.key, s.minor) + "  " + keyWords (s.key, s.minor) : openKey (s.key, s.minor), c.key, juce::Justification::centredRight);
        if (! c.fits.isEmpty())
        {
            const int m = s.bpm > 0 ? mixMatch (facts (sort.getSelectedId() - 2), s.mix()) : 0;
            g.setColour (m >= 85 ? col::greenLight : m >= 70 ? col::warn : col::textSoft);
            g.setFont (uiFont (13, true));
            g.drawText (s.bpm > 0 ? juce::String (m) + "%" : juce::String(), c.fits, juce::Justification::centredRight);
        }
    }
    void paintAbout (juce::Graphics& g)
    {
        drawInset (g, about.toFloat(), 8);
        auto r = about.reduced (10, 6);
        const int row = list.getSelectedRow();
        if (row < 0 || row >= (int) rows.size())
        {
            g.setColour (col::textSoft);
            g.setFont (uiFont (14));
            g.drawFittedText ("Choose a song to see what goes with it", r, juce::Justification::centred, 2);
            return;
        }
        const auto& s = rows[(size_t) row];
        g.setColour (col::text);
        g.setFont (uiFont (15, true));
        g.drawFittedText (s.name(), r.removeFromTop (20), juce::Justification::centredLeft, 1, 0.7f);
        auto l = r.removeFromTop (30);
        g.setColour (keyColour (s.key, s.minor));
        g.setFont (uiFont (24, true));
        g.drawFittedText (s.key < 0 ? juce::String ("Key not known yet") : openKey (s.key, s.minor) + "  " + keyWords (s.key, s.minor), l.removeFromLeft (l.getWidth() * 3 / 5),
                          juce::Justification::centredLeft, 1, 0.6f);
        g.setColour (col::textSoft);
        g.setFont (uiFont (13));
        g.drawFittedText ((s.bpm > 0 ? juce::String (s.bpm, 1) + " BPM" : juce::String()) + (s.energy > 0 ? "   energy " + juce::String (s.energy) : juce::String()), l,
                          juce::Justification::centredRight, 1, 0.7f);
        if (s.bpm <= 0 || r.getHeight() < 40) return;
        g.drawText ("Goes well with it, of what is shown", r.removeFromTop (20), juce::Justification::centredLeft);
        // found again only when something has changed
        if (aboutFor != s.path || aboutSeen != seen)
        {
            aboutFor = s.path;
            aboutSeen = seen;
            fits.clear();
            for (auto& x : rows)
                if (x.path != s.path && x.bpm > 0) fits.push_back ({ mixMatch (s.mix(), x.mix()), x.name() });
            std::stable_sort (fits.begin(), fits.end(), [] (auto& x, auto& y) { return x.first > y.first; });
            fits.resize (std::min<size_t> (fits.size(), 12));
        }
        for (auto& [m, name] : fits)
        {
            if (r.getHeight() < 20) break;
            auto line = r.removeFromTop (20);
            g.setColour (m >= 85 ? col::greenLight : m >= 70 ? col::warn : col::textSoft);
            g.drawText (juce::String (m) + "%", line.removeFromLeft (44), juce::Justification::centredLeft);
            g.setColour (col::text);
            g.drawFittedText (name, line, juce::Justification::centredLeft, 1, 0.8f);
        }
    }
    juce::String getTooltipForRow (int row) override { return row >= 0 && row < (int) rows.size() ? rows[(size_t) row].path : juce::String(); }
    void selectedRowsChanged (int) override { repaint (about); }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override
    {
        if (row >= 0 && row < (int) rows.size()) booth.load (booth.freeDeck(), juce::File (rows[(size_t) row].path));
    }
    void deleteKeyPressed (int) override { takeOut(); }
    void takeOut()
    {
        if (here.kind != Place::set || here.index >= (int) booth.sets.size()) return;
        const auto gone = chosen();
        auto& p = booth.sets[(size_t) here.index].paths;
        std::erase_if (p, [&] (auto& x) { return std::find (gone.begin(), gone.end(), x) != gone.end(); });
        list.deselectAllRows();
        booth.setsChanged();
    }
    void addTo (int set, const std::vector<juce::String>& paths)
    {
        if (set < 0)
        {
            booth.sets.push_back ({ booth.freeSetName ("Set list"), paths });
            set = (int) booth.sets.size() - 1;
        }
        else if (set < (int) booth.sets.size())
        {
            auto& to = booth.sets[(size_t) set].paths;
            to.insert (to.end(), paths.begin(), paths.end());
        }
        booth.setsChanged();
        studio.toast (juce::String ((int) paths.size()) + (paths.size() == 1 ? " song in " : " songs in ") + booth.sets[(size_t) set].name);
    }
    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (row < 0 || row >= (int) rows.size() || ! e.mods.isRightButtonDown()) return;
        const auto s = rows[(size_t) row];
        const auto some = chosen();
        juce::PopupMenu m, sets;
        m.addItem (1, "Load on deck A");
        m.addItem (2, "Load on deck B");
        sets.addItem (500, "A new set list");
        for (int i = 0; i < (int) booth.sets.size(); ++i) sets.addItem (501 + i, booth.sets[(size_t) i].name);
        m.addSubMenu (some.size() > 1 ? "Put these " + juce::String ((int) some.size()) + " in a set list" : juce::String ("Put in a set list"), sets);
        if (here.kind == Place::set) m.addItem (8, "Take out of this set list");
        m.addItem (3, s.star ? "Take out of my favourites" : "Add to my favourites");
        m.addItem (4, s.off ? "Switch on again" : "Switch off (leave it out of the list)");
        m.addItem (7, "Listen again");
        addSendTo (m, studio);
        m.addItem (9, "Give its tempo and key to my song", s.bpm > 0 || s.key >= 0);
        m.addItem (6, "Show in Explorer");
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this),
                         [this, s, some] (int r)
                         {
                             if (sendTo (studio, shell, juce::File (s.path), r)) return;
                             if (r == 9)
                             {
                                 const double bpm = std::abs (s.bpm - std::round (s.bpm)) < 0.06 ? std::round (s.bpm) : s.bpm;
                                 if (bpm > 0) studio.doc.edit ("Tempo", [bpm] (Project& p) { p.bpm = juce::jlimit (20.0, 400.0, bpm); });
                                 if (s.key >= 0) studio.setSongKey (s.key, s.minor);
                                 studio.toast ("My song: " + juce::String (bpm, 1) + " BPM" + (s.key >= 0 ? ", " + studio.songKeyText() : juce::String()));
                             }
                             if (r == 1 || r == 2) booth.load (r - 1, juce::File (s.path));
                             if (r == 3) booth.setStar (s.path, ! s.star);
                             if (r == 4) booth.setOff (s.path, ! s.off);
                             if (r == 6) juce::File (s.path).revealToUser();
                             if (r == 7) booth.analyse (some, true);
                             if (r == 8) takeOut();
                             if (r >= 500) addTo (r - 501, some);
                         });
    }
    void fixMenu()
    {
        const auto some = chosen();
        if (some.empty())
        {
            studio.toast ("Choose songs in the list first");
            return;
        }
        juce::PopupMenu m, minors, majors;
        for (int k = 0; k < 12; ++k)
        {
            minors.addItem (100 + k, openKey (k, true) + "  " + keyWords (k, true));
            majors.addItem (200 + k, openKey (k, false) + "  " + keyWords (k, false));
        }
        m.addSubMenu ("Key: minor", minors);
        m.addSubMenu ("Key: major", majors);
        m.addItem (1, "Half the tempo");
        m.addItem (2, "Twice the tempo");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (fixKey).withDeletionCheck (*this),
                         [this, some] (int r)
                         {
                             for (auto& p : some)
                             {
                                 if (r == 1 || r == 2) booth.scaleTempo (p, r == 1 ? 0.5 : 2.0);
                                 if (r >= 100 && r < 112) booth.setKey (p, r - 100, true);
                                 if (r >= 200 && r < 212) booth.setKey (p, r - 200, false);
                             }
                         });
    }
    void rename (int set)
    {
        if (set < 0 || set >= (int) booth.sets.size()) return;
        shell.askText ("Name of the set list", booth.sets[(size_t) set].name,
                       [safe = juce::Component::SafePointer<CdPage> (this), set] (juce::String n)
                       {
                           n = n.trim().substring (0, 120);
                           if (safe == nullptr || n.isEmpty() || set >= (int) safe->booth.sets.size()) return;
                           auto& s = safe->booth.sets[(size_t) set];
                           if (n != s.name) s.name = safe->booth.freeSetName (n);
                           safe->booth.setsChanged();
                       });
    }
    void setMenu()
    {
        juce::PopupMenu m, lengths, drivesMenu;
        const bool mine = here.kind == Place::set && here.index < (int) booth.sets.size();
        const auto drives = DeckBooth::drives();
        const int beats = mine ? booth.sets[(size_t) here.index].beats : 64;
        const auto what = chosenOrAllForMix();
        m.addItem (1, "New set list");
        m.addItem (2, "New set list from the " + juce::String ((int) chosen().size()) + " chosen songs", ! chosen().empty());
        m.addSeparator();
        m.addSectionHeader (here.name + "   " + juce::String ((int) what.size()) + (what.size() == 1 ? " song" : " songs"));
        m.addItem (3, booth.isPlayingSet() ? "Stop the automatic mixing" : "Play it, mixed", booth.isPlayingSet() || ! what.empty());
        m.addItem (4, "Make a mix of it (a file)", ! what.empty() && ! booth.isBusy());
        for (int n : { 16, 32, 64, 128 }) lengths.addItem (1000 + n, juce::String (n / 4) + " bars", mine, n == beats);
        m.addSubMenu ("How long songs go into each other", lengths, mine);
        m.addItem (5, "Put it in the best order (key, tempo, energy)", mine && what.size() > 2);
        for (int i = 0; i < drives.size(); ++i) drivesMenu.addItem (2000 + i, drives[i].getFullPathName() + "  " + drives[i].getVolumeLabel());
        m.addSubMenu ("Copy to a drive", drivesMenu, ! drives.isEmpty() && ! what.empty() && ! booth.isBusy());
        m.addItem (8, "Save as a playlist file (M3U8)...", ! what.empty());
        m.addItem (9, "Save for rekordbox (XML)...", ! what.empty());
        m.addSeparator();
        m.addItem (6, "Rename...", mine);
        m.addItem (7, "Remove this set list (the songs stay)", mine);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (setButton).withDeletionCheck (*this),
                         [this, mine, beats, what, drives] (int r)
                         {
                             const auto name = here.name;
                             if (r == 1 || r == 2)
                             {
                                 booth.sets.push_back ({ booth.freeSetName ("Set list"), r == 2 ? chosen() : std::vector<juce::String>() });
                                 booth.setsChanged();
                                 here = { Place::set, -1, (int) booth.sets.size() - 1, booth.sets.back().name };
                                 fill();
                             }
                             if (r == 3)
                             {
                                 if (booth.isPlayingSet())
                                     booth.stopSet();
                                 else
                                     booth.playSet (what, beats);
                             }
                             if (r == 4) booth.makeMix (name.fromLastOccurrenceOf ("/", false, false), what, beats);
                             if (r == 8 || r == 9) saveList (r == 9, booth.outList (name.fromLastOccurrenceOf ("/", false, false), what));
                             if (r >= 2000 && r - 2000 < drives.size()) askCopy (drives[r - 2000], { booth.outList (name, what) });
                             if (! mine || here.index >= (int) booth.sets.size()) return;
                             auto& s = booth.sets[(size_t) here.index];
                             if (r >= 1000 && r < 2000)
                             {
                                 s.beats = r - 1000;
                                 booth.setsChanged();
                             }
                             if (r == 5)
                             {
                                 s.paths = booth.bestOrder (s.paths);
                                 sort.setSelectedId (1, juce::dontSendNotification);
                                 booth.setsChanged();
                             }
                             if (r == 6) rename (here.index);
                             if (r == 7)
                             {
                                 shell.confirm ("Remove the set list " + s.name + "? Its songs stay where they are.", "Remove it",
                                                [safe = juce::Component::SafePointer<CdPage> (this), n = s.name]
                                                {
                                                    if (safe == nullptr) return;
                                                    std::erase_if (safe->booth.sets, [&n] (auto& x) { return x.name == n; });
                                                    safe->here = {};
                                                    safe->booth.setsChanged();
                                                });
                             }
                         });
    }
    std::vector<juce::String> chosenOrAllForMix() const { return here.kind == Place::all || here.kind == Place::favourites || here.kind == Place::library ? chosen() : shown(); }
    void saveList (bool rekordbox, OutList l)
    {
        const auto docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        chooser =
            std::make_unique<juce::FileChooser> (rekordbox ? "Save for rekordbox" : "Save the playlist",
                                                 docs.getChildFile (juce::File::createLegalFileName (l.name) + (rekordbox ? ".xml" : ".m3u8")), rekordbox ? "*.xml" : "*.m3u8");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe = juce::Component::SafePointer<CdPage> (this), rekordbox, l = std::move (l)] (const juce::FileChooser& c)
                              {
                                  if (safe == nullptr || c.getResult() == juce::File()) return;
                                  const auto f = c.getResult().withFileExtension (rekordbox ? "xml" : "m3u8");
                                  const bool ok = rekordbox ? writeCollection (f, { l }) : writeM3u (f, l, [] (const DjSong& s) { return s.path; });
                                  safe->studio.toast (ok ? "Saved " + f.getFileName() : "It could not be saved", ! ok);
                              });
    }
    void askCopy (const juce::File& root, std::vector<OutList> lists)
    {
        const auto need = bytesToCopy (root, lists), room = root.getBytesFreeOnVolume();
        size_t n = 0;
        for (auto& l : lists) n += l.songs.size();
        shell.confirm ("Copy " + juce::String ((int) lists.size()) + (lists.size() == 1 ? " playlist with " : " playlists with ") + juce::String ((int) n) + " songs to " +
                           root.getFullPathName() + "? " + juce::File::descriptionOfSizeInBytes (need) + " to copy, " + juce::File::descriptionOfSizeInBytes (room) +
                           " free. It goes into a folder called Loopblade; nothing on the drive is changed or deleted.",
                       "Copy",
                       [safe = juce::Component::SafePointer<CdPage> (this), root, lists]
                       {
                           if (safe != nullptr) safe->booth.exportTo (root, lists);
                       });
    }
    void usbMenu()
    {
        juce::PopupMenu m, out;
        const auto l = libraryOf (here);
        const auto drives = DeckBooth::drives();
        if (l != nullptr)
        {
            const int n = countOf (here);
            m.addSectionHeader (l->name + ": " + here.name + "   " + juce::String (n) + " songs");
            if (here.kind == Place::list) m.addItem (1, "Make it a set list (the songs stay where they are)");
            if (here.library_ >= 0) m.addItem (2, here.kind == Place::list ? "Copy it to this computer, as a set list" : "Copy all its songs to this computer", ! booth.isBusy());
            if (here.library_ >= 0 && here.kind == Place::library) m.addItem (3, "Make set lists of all its playlists");
            m.addSeparator();
        }
        else if (drives.isEmpty())
            m.addItem (-1, "No USB drive is plugged in", false);
        for (int i = 0; i < drives.size(); ++i)
        {
            out.addItem (100 + i, "All my set lists to " + drives[i].getFullPathName() + "  " + drives[i].getVolumeLabel(), ! booth.sets.empty() && ! booth.isBusy());
            out.addItem (200 + i, "What is shown now to " + drives[i].getFullPathName() + "  " + drives[i].getVolumeLabel(), ! rows.empty() && ! booth.isBusy());
        }
        m.addSubMenu ("Put on a drive", out, ! drives.isEmpty());
        m.addItem (4, "Look at the drives again", ! booth.isReading());
        m.addSeparator();
        m.addItem (5, "Read a collection exported from rekordbox...");
        m.addItem (6, "Save all set lists for rekordbox (XML)...", ! booth.sets.empty());
        m.addItem (7, "Open a playlist file (M3U)...");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (usb).withDeletionCheck (*this),
                         [this, l, drives] (int r)
                         {
                             if (r == 1) booth.importList (l, here.index, false);
                             if (r == 2) booth.importList (l, here.kind == Place::list ? here.index : -1, true);
                             if (r == 3)
                                 for (int i = 0; i < (int) l->lists.size(); ++i)
                                     if (! l->lists[(size_t) i].songs.empty()) booth.importList (l, i, false);
                             if (r == 4) booth.lookAtDrives (true);
                             if (r == 5) chooseCollection();
                             if (r == 6) saveAllSets();
                             if (r == 7) openList();
                             if (r >= 100 && r < 200 && r - 100 < drives.size())
                             {
                                 std::vector<OutList> lists;
                                 for (auto& s : booth.sets) lists.push_back (booth.outList (s.name, s.paths));
                                 askCopy (drives[r - 100], lists);
                             }
                             if (r >= 200 && r - 200 < drives.size()) askCopy (drives[r - 200], { booth.outList (here.name, shown()) });
                         });
    }
    void saveAllSets()
    {
        const auto docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        chooser = std::make_unique<juce::FileChooser> ("Save for rekordbox", docs.getChildFile ("Loopblade set lists.xml"), "*.xml");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe = juce::Component::SafePointer<CdPage> (this)] (const juce::FileChooser& c)
                              {
                                  if (safe == nullptr || c.getResult() == juce::File()) return;
                                  std::vector<OutList> lists;
                                  for (auto& s : safe->booth.sets) lists.push_back (safe->booth.outList (s.name, s.paths));
                                  const bool ok = writeCollection (c.getResult().withFileExtension ("xml"), lists);
                                  safe->studio.toast (ok ? "Saved. In rekordbox it is imported as a collection XML" : "It could not be saved", ! ok);
                              });
    }
    void openList()
    {
        chooser = std::make_unique<juce::FileChooser> ("Open a playlist", juce::File(), "*.m3u8;*.m3u");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<CdPage> (this)] (const juce::FileChooser& c)
                              {
                                  if (safe == nullptr || ! c.getResult().existsAsFile()) return;
                                  SetList s;
                                  s.name = safe->booth.freeSetName (c.getResult().getFileNameWithoutExtension());
                                  s.paths = readM3u (c.getResult());
                                  safe->studio.toast (juce::String ((int) s.paths.size()) + " songs in " + s.name);
                                  safe->booth.sets.push_back (s);
                                  safe->booth.setsChanged();
                              });
    }
    void chooseCollection()
    {
        chooser = std::make_unique<juce::FileChooser> ("A collection exported from rekordbox", booth.rekordboxFile(), "*.xml");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<CdPage> (this)] (const juce::FileChooser& c)
                              {
                                  if (safe != nullptr && c.getResult().existsAsFile()) safe->booth.importRekordbox (c.getResult());
                              });
    }
    void moreMenu()
    {
        juce::PopupMenu m;
        m.addItem (1, booth.controllerName().isNotEmpty() ? "Controller: " + booth.controllerName() + "..." : juce::String ("Controller..."));
        m.addItem (2, "Folders with songs...");
        m.addItem (3, booth.toAnalyse() > 0 ? "Stop listening (" + juce::String (booth.toAnalyse()) + " left)" : juce::String ("Listen to all songs that are not known yet"));
        m.addItem (4, "The last mix...", booth.lastMix.existsAsFile() && ! booth.isRecording());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (more).withDeletionCheck (*this),
                         [this] (int r)
                         {
                             if (r == 1) controllerMenu();
                             if (r == 2) folderMenu();
                             if (r == 3)
                             {
                                 if (booth.toAnalyse() > 0)
                                     booth.stopAnalysing();
                                 else
                                     booth.analyseAll();
                             }
                             if (r == 4) mixMenu();
                         });
    }
    void folderMenu()
    {
        juce::PopupMenu m;
        m.addItem (1, "Add a folder...");
        m.addItem (2, "Look again", ! booth.isScanning());
        m.addSeparator();
        const auto all = booth.folders();
        for (int i = 0; i < all.size(); ++i) m.addItem (100 + i, "Leave out " + all[i]);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (more).withDeletionCheck (*this),
                         [this, all] (int r)
                         {
                             if (r == 2) booth.rescan();
                             if (r >= 100) booth.removeFolder (all[r - 100]);
                             if (r != 1) return;
                             chooser = std::make_unique<juce::FileChooser> ("A folder with songs");
                             chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                                   [safe = juce::Component::SafePointer<CdPage> (this)] (const juce::FileChooser& c)
                                                   {
                                                       if (safe != nullptr && c.getResult() != juce::File()) safe->booth.addFolder (c.getResult());
                                                   });
                         });
    }
    void mixMenu()
    {
        const auto f = booth.lastMix;
        if (! f.existsAsFile()) return;
        juce::PopupMenu m;
        m.addSectionHeader (f.getFileName());
        m.addItem (1, "Put it in the playlist, on a lane of its own");
        addSendTo (m, studio);
        m.addItem (5, "Save as MP3, 320 kbps");
        m.addItem (6, "Save as FLAC");
        m.addItem (7, "Save as WAV");
        m.addItem (3, "Show in Explorer");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (more).withDeletionCheck (*this),
                         [this, f] (int r)
                         {
                             if (sendTo (studio, shell, f, r)) return;
                             if (r == 1) toPlaylist (f);
                             if (r == 3) f.revealToUser();
                             if (r >= 5 && r <= 7) saveAs (f, r - 5);
                         });
    }
    void toPlaylist (const juce::File& f)
    {
        Id lane = 0, clip = 0;
        studio.doc.edit ("Mix to the playlist",
                         [&] (Project& p)
                         {
                             auto& l = p.addLane (f.getFileNameWithoutExtension());
                             lane = l.id;
                             auto c = studio.makeAudioClip (p, f, 0);
                             // as it was played: it does not follow the song's tempo
                             c.audio.warp = false;
                             c.length = (Tick) std::llround (studio.engine.assets.facts (f.getFullPathName()).seconds * p.bpm / 60 * kPpq);
                             clip = c.id;
                             p.lane (lane)->clips.push_back (c);
                         });
        studio.lane = lane;
        studio.clip = clip;
        shell.showPage ("Playlist");
    }
    void saveAs (const juce::File& f, int what)
    {
        static const char* const ext[] = { "mp3", "flac", "wav" };
        chooser = std::make_unique<juce::FileChooser> ("Save the mix", f.withFileExtension (ext[what]), "*." + juce::String (ext[what]));
        chooser->launchAsync (
            juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe = juce::Component::SafePointer<CdPage> (this), f, what] (const juce::FileChooser& c)
            {
                if (safe == nullptr || c.getResult() == juce::File()) return;
                const auto to = c.getResult().withFileExtension (ext[what]);
                if (to == f) return;
                auto& s = safe->studio;
                s.toast ("Saving " + to.getFileName() + "...");
                safe->saving = std::make_unique<juce::ThreadPool> (1);
                safe->saving->addJob (
                    [&s, f, to, what]
                    {
                        juce::AudioFormatManager fm;
                        fm.registerBasicFormats();
                        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
                        juce::Result result = juce::Result::fail ("The recording could not be read");
                        if (r != nullptr && r->lengthInSamples < 0x7fffffff)
                        {
                            juce::AudioBuffer<float> x (2, (int) r->lengthInSamples);
                            r->read (&x, 0, x.getNumSamples(), 0, true, true);
                            static constexpr ExportOptions::Format formats[] = { ExportOptions::Format::mp3, ExportOptions::Format::flac24, ExportOptions::Format::wav24 };
                            result = writeAudio (x, r->sampleRate, to, formats[what]);
                        }
                        juce::MessageManager::callAsync ([&s, to, result] { s.toast (result.wasOk() ? "Saved " + to.getFileName() : result.getErrorMessage(), result.failed()); });
                    });
            });
    }
    void controllerMenu()
    {
        juce::PopupMenu m, ports, teachA, teachB;
        m.addSectionHeader (booth.controllerText());
        m.addItem (-2, booth.midi.lastMessage(), false);
        m.addItem (1, "Connect");
        m.addItem (2, "Use the controller's sound card (headphones apart)");
        m.addItem (-1, "Outputs open now: " + juce::String (booth.outputs()) + (booth.outputs() < 4 ? " (headphone cue needs 4)" : ""), false);
        m.addSeparator();
        juce::StringArray names;
        for (auto& d : juce::MidiInput::getAvailableDevices()) names.add (d.name);
        ports.addItem (500, "Only a DDJ", true, booth.taughtPort().isEmpty());
        for (int i = 0; i < names.size(); ++i) ports.addItem (501 + i, names[i], true, booth.taughtPort() == names[i]);
        m.addSubMenu ("Another DJ controller", ports);
        for (int c = 0; c < (int) DeckControl::count; ++c)
        {
            teachA.addItem (1000 + c, deckControlName ((DeckControl) c));
            teachB.addItem (2000 + c, deckControlName ((DeckControl) c));
        }
        m.addSubMenu ("Teach deck A: choose, then move the control", teachA);
        m.addSubMenu ("Teach deck B: choose, then move the control", teachB);
        m.addItem (3, "Forget what was taught");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (more).withDeletionCheck (*this),
                         [this, names] (int r)
                         {
                             if (r == 1)
                             {
                                 studio.audio.openMidi();
                                 juce::Timer::callAfterDelay (2300,
                                                              [safe = juce::Component::SafePointer<CdPage> (this)]
                                                              {
                                                                  if (safe != nullptr) safe->studio.toast (safe->booth.controllerText());
                                                              });
                             }
                             if (r == 2) studio.toast (booth.useSoundCard());
                             if (r == 3)
                             {
                                 booth.midi.teach ({});
                                 studio.settings.setValue ("cdTaught", juce::String());
                             }
                             if (r == 500) booth.setPort ({});
                             if (r > 500 && r < 1000) booth.setPort (names[r - 501]);
                             if (r >= 1000)
                             {
                                 const auto c = (DeckControl) (r % 1000);
                                 booth.midi.learn (r >= 2000 ? 1 : 0, c);
                                 studio.toast ("Now move or press it: " + juce::String (deckControlName (c)));
                             }
                         });
    }
    DeckBooth& booth;
    DeckPanel a, b;
    DeckMixer mixer;
    FxBar fx;
    DeckWave near_[kDecks];
    KeyWheel wheel;
    juce::ListBox list, places;
    PlaceModel placeModel;
    TextBox search;
    juce::ComboBox sort, filter;
    juce::TextButton loadA { "Load A" }, loadB { "Load B" }, record { "Record mix" }, setButton { "Set list" }, usb { "USB" }, more { "More" }, playView { "Play" },
        libraryView { "Library" }, keysView { "Keys" }, hear { "Listen" }, again { "Again" }, cuePoints { "Cues" }, fixKey { "Fix" }, stopWork { "Stop" };
    std::vector<SongFacts> rows;
    std::vector<Place> placeRows;
    std::vector<juce::String> dragged;
    std::vector<std::pair<int, juce::String>> fits;
    juce::StringArray closed;
    Place here;
    juce::Rectangle<int> status, header, about;
    juce::uint32 filledAt = 0;
    int seenHeard = -1;
    std::unique_ptr<juce::VBlankAttachment> frames;
    int seen = -1, view = 0, ticks = 0, aboutSeen = -1;
    juce::String aboutFor;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::ThreadPool> saving;
};
}

std::unique_ptr<Page> makeCdPage (Studio& s, Shell& sh)
{
    return std::make_unique<CdPage> (s, sh);
}
}
