// The contents of each page: what the controls are and what they show.
#include "LoopbladeSkin.h"
#include "Editor.h"
using namespace juce;
using namespace skin;

namespace
{
String percent (float v)
{
    return String (roundToInt (v * 100));
}
String decibels (float control)
{
    const float g = ScrapCatProcessor::masterGain (control);
    return g <= 0 ? String ("OFF") : String (Decibels::gainToDecibels (g), 1) + " dB";
}
String signedPercent (float v)
{
    const int p = roundToInt ((v - 0.5f) * 200);
    return p == 0 ? String ("0") : (p > 0 ? "+" : "") + String (p);
}
}

// ------------------------------------------------------------------ header, on every page
void ScrapCatEditor::buildHeader()
{
    static const char* const names[kTabs] = { "DECK", "FX CORE", "RIPPER" };
    static const char* const tips[kTabs] = { "Chords, patterns and sounds", "Six effects per pattern", "Cut a whole song into samples" };
    const Colour colours[kTabs] = { cyan, magenta, acid };
    for (int i = 0; i < kTabs; ++i)
        addButton ({ 226.0f + 122.0f * (float) i, 14, 114, 42 }, -1, names[i], colours[i], [this, i] { showTab (i); }, [this, i] { return tab == i; }).tip = tips[i];

    addButton (
        { 606, 14, 76, 42 }, -1, "PLAY", cyan, [this] { proc.doAction (tPlay); }, [this] { return proc.running.load(); }, tPlay,
        [this] { return String (proc.running ? "STOP" : "PLAY"); })
        .tip = "Plays without the DAW. While following the DAW, stops following it.";
    addButton ({ 690, 14, 70, 42 }, -1, "REC", red, [this] { proc.doAction (tRec); }, [this] { return proc.rec.load(); }, tRec).tip = "Records pads into the playing pattern";
    auto& undo = addButton ({ 768, 14, 74, 42 }, -1, "UNDO", amber, [this] { proc.undo(); }, {}, tUndo);
    undo.tip = "Right-click for redo";
    undo.context = [this]
    {
        PopupMenu m;
        m.addItem (9, "Redo", proc.bank.canRedo());
        m.addSeparator();
        addLearnItems (m, tUndo);
        Component::SafePointer<ScrapCatEditor> safe (this);
        m.showMenuAsync (menuOptions(),
                         [safe] (int r)
                         {
                             if (safe == nullptr) return;
                             if (r == 9)
                                 safe->proc.redo();
                             else
                                 safe->learnPicked (r, tUndo);
                         });
    };
    addButton (
        { 850, 14, 74, 42 }, -1, "MAP", acid,
        [this]
        {
            if (mapMode)
            {
                mapMode = false;
                proc.midi.learning = -1;
            }
            else
                mapMenu();
        },
        [this] { return mapMode; }, -1, [this] { return String (mapMode ? "DONE" : "MAP"); })
        .tip = "MIDI controllers";

    addKnob (-1, { 1042, 35 }, 25, pMaster, amber, [] { return String(); }, decibels);
    auto& read = add ({ 934, 16, 70, 40 });
    read.tip = "Master volume of the whole plugin. Double-click the knob for 0 dB.";
    read.key = [this] { return Hash().addF (proc.val (pMaster)).h; };
    read.paint = [this] (Graphics& g, Rect r, bool)
    {
        text (g, "MASTER", r.removeFromTop (20), 16, pale, Justification::centredRight);
        text (g, decibels (proc.val (pMaster)), r, 14, amber, Justification::centredRight, 0.6f);
    };
    // the neon under the header breathes with the music
    auto& neon = add ({ 0, 62, (float) W, 16 });
    neon.margin = 0;
    neon.key = [this] { return Hash().add (roundToInt (24 * jmin (1.0f, jmax (masterShown[0], masterShown[1])))).add (frame % 97 < 2).h; };
    neon.paint = [this] (Graphics& g, Rect r, bool)
    {
        const float level = jmin (1.0f, jmax (masterShown[0], masterShown[1])), flicker = frame % 97 < 2 ? 0.35f : 1.0f;
        g.setGradientFill (ColourGradient (magenta.withAlpha (0.0f), 0, r.getY(), magenta.withAlpha (0.55f * level * flicker), 0, r.getCentreY(), false));
        g.fillRect (r.withHeight (8));
        g.setGradientFill (ColourGradient (magenta.withAlpha (0.55f * level * flicker), 0, r.getCentreY(), magenta.withAlpha (0.0f), 0, r.getBottom(), false));
        g.fillRect (r.withTop (r.getY() + 8));
        g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.65f * level * flicker));
        g.fillRect (14.0f, 69.4f, (float) W - 28, 1.4f);
    };
    auto& m = add ({ 1084, 22, 100, 26 });
    m.margin = 2;
    m.key = [this] { return Hash().add (roundToInt (Decibels::gainToDecibels (masterShown[0], -60.0f))).add (roundToInt (Decibels::gainToDecibels (masterShown[1], -60.0f))).h; };
    m.paint = [this] (Graphics& g, Rect r, bool)
    {
        meter (g, r.removeFromTop (11), masterShown[0], 24);
        meter (g, r.removeFromBottom (11), masterShown[1], 24);
    };
}

// ------------------------------------------------------------------ the sixteen pads, on every page
void ScrapCatEditor::buildPads()
{
    for (int i = 0; i < kPads; ++i)
    {
        const Rect r (19.0f + (float) i * 72.7f, 655, 68, 112);
        auto& chord = add (r, -1, tPad0 + i);
        chord.visible = [this] { return ! showsSamples(); };
        chord.tip = "Click to play, right-click to choose the exact chord";
        chord.press = [this, i] (Point<float>) { proc.pressPad (i, true); };
        chord.release = [this, i] { proc.pressPad (i, false); };
        chord.context = [this, i] { padMenu (i); };
        chord.key = [this, i] { return Hash().add (proc.bank.pads[i]).add (proc.padDown[i]).add (proc.running && flashPad == i).add (proc.selPad == i).h; };
        chord.paint = [this, i] (Graphics& g, Rect r2, bool down)
        {
            const auto c = proc.bank.padChord (i);
            const int rr = proc.rarity (c);
            const bool on = proc.padDown[i] || (proc.running && flashPad == i);
            plate (g, r2, rarity[rr], on, on || down, *art, 10);
            if (proc.selPad == i) glow (g, cut (r2.reduced (4), 8), rarity[rr], 0.55f);
            const auto name = proc.chordName (c);
            text (g, name, r2.reduced (2).withTrimmedTop (30).withHeight (34), jmin (24.0f, 108.0f / (float) jmax (4, name.length())), on ? lbskin::tone (juce::Colours::white) : pale,
                  Justification::centred, on ? 1.0f : 0.0f);
            screenText (g, String (i + 1), r2.reduced (7, 6), 12, rarity[rr].withAlpha (0.9f), Justification::topLeft);
            lamp (g, r2.getRight() - 17, r2.getY() + 8, 9, screenGreen, proc.inKey (c));
            for (int k = 0; k <= rr; ++k)
            {
                g.setColour (rarity[rr]);
                g.fillRect (r2.getX() + 9 + (float) k * 9, r2.getBottom() - 15, 6.5f, 4.0f);
            }
        };

        auto& sample = add (r, -1, tSample0 + i);
        sample.visible = [this] { return showsSamples(); };
        sample.tip = "Click to play. Loops start on the next bar and stop when clicked again. Right-click for options.";
        sample.press = [this, i] (Point<float>) { proc.pressSample (i, true); };
        sample.release = [this, i] { proc.pressSample (i, false); };
        sample.context = [this, i] { samplePadMenu (i); };
        sample.key = [this, i]
        {
            const auto& s = proc.bank.samples[(size_t) i];
            return Hash()
                .add (s.part)
                .add (s.beats)
                .add (s.beat)
                .add (proc.bank.sampleLoop[i])
                .add (proc.selSample == i)
                .add (proc.player.waiting[i] ? 1 + frame / 5 % 2 : 0)
                .addF (proc.player.level[i] * 0.03f)
                .add (roundToInt (proc.player.position[i] * 64))
                .h;
        };
        sample.paint = [this, i] (Graphics& g, Rect r2, bool down)
        {
            const auto& s = proc.bank.samples[(size_t) i];
            const bool filled = s.beats > 0, on = proc.player.position[i] >= 0, waiting = proc.player.waiting[i] && frame / 5 % 2 == 0;
            const Colour c = filled ? part[s.part] : dim;
            plate (g, r2, c, on || waiting, on || down, *art, 10);
            if (proc.selSample == i) glow (g, cut (r2.reduced (4), 8), c, 0.55f);
            screenText (g, String (i + 1), r2.reduced (7, 6), 12, c, Justification::topLeft);
            if (! filled) return;
            text (g, String (s.label), r2.reduced (2).withTrimmedTop (28).withHeight (22), 16, on ? lbskin::tone (juce::Colours::white) : pale, Justification::centred, on ? 0.8f : 0.0f);
            screenText (g, (proc.bank.sampleLoop[i] ? "LOOP " : "ONCE ") + String (s.beats), r2.reduced (2).withTrimmedTop (50).withHeight (14), 10.5f, c.withAlpha (0.8f),
                        Justification::centred);
            const Rect bar (r2.getX() + 8, r2.getBottom() - 28, r2.getWidth() - 16, 14);
            g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.6f));
            g.fillRect (bar);
            g.setColour (c.withAlpha (0.75f));
            g.fillRect (bar.reduced (1.5f).withWidth ((bar.getWidth() - 3) * jmin (1.0f, proc.player.level[i].load())));
            if (on)
            {
                g.setColour (lbskin::tone (juce::Colours::white));
                g.fillRect (bar.getX() + bar.getWidth() * proc.player.position[i], bar.getY(), 1.6f, bar.getHeight());
            }
        };
    }
}

// ------------------------------------------------------------------ shared pieces
void ScrapCatEditor::addStepGrid (int onTab, bool samples)
{
    struct Drag
    {
        int cell = -1, startLength = 4;
        float moved = 0;
        bool existed = false;
    };
    auto state = std::make_shared<Drag>();
    for (int i = 0; i < 16; ++i)
    {
        auto& w = add ({ 30.0f + (float) (i % 4) * 58.5f, 323.0f + (float) (i / 4) * 56.5f, 53, 51 }, onTab);
        w.tip = samples ? "Click to place the selected sample" : "Click to place the selected chord, drag sideways for its length";
        w.key = [this, i, samples]
        {
            const int cell = proc.cellAt (page, i), pad = proc.bank.steps[cell];
            return Hash()
                .add (pad)
                .add (proc.bank.lens[cell])
                .add (proc.bank.sampleSteps[cell])
                .add (proc.playCell == cell)
                .add (pad >= 0 ? (int64_t) proc.bank.pads[pad] : 0)
                .add (samples ? (int) proc.selSample : 0)
                .h;
        };
        w.press = [this, i, samples, state] (Point<float>)
        {
            const int cell = proc.cellAt (page, i);
            proc.bank.pushUndo();
            *state = {};
            state->cell = cell;
            if (samples)
            {
                proc.bank.sampleSteps[cell].fetch_xor (1 << proc.selSample);
                return;
            }
            state->existed = proc.bank.steps[cell] >= 0;
            if (! state->existed)
            {
                proc.bank.steps[cell] = proc.selPad.load();
                proc.bank.lens[cell] = 4;
            }
            state->startLength = proc.bank.lens[cell];
        };
        if (! samples)
        {
            w.drag = [this, state] (Point<float>, Point<float> moved, bool)
            {
                state->moved += moved.x;
                if (std::abs (state->moved) > 8) proc.bank.lens[state->cell] = jlimit (1, 16, state->startLength + (int) (state->moved / 14));
            };
            w.release = [this, state]
            {
                if (state->existed && std::abs (state->moved) <= 8) proc.bank.steps[state->cell] = -1;
            };
        }
        w.paint = [this, i, samples] (Graphics& g, Rect r, bool down)
        {
            const int cell = proc.cellAt (page, i), pad = proc.bank.steps[cell], mask = proc.bank.sampleSteps[cell];
            const bool here = proc.playCell == cell;
            if (samples)
            {
                const int selected = proc.selSample;
                const bool mine = mask >> selected & 1;
                const auto& s = proc.bank.samples[(size_t) selected];
                plate (g, r, mine ? part[s.part] : here ? pale : steel, mine || here, down, *art, 6);
                int shown = 0;
                for (int k = 0; k < kPads; ++k)
                    if (mask >> k & 1 && shown < 10)
                    {
                        g.setColour (part[proc.bank.samples[(size_t) k].part].withAlpha (k == selected ? 1.0f : 0.75f));
                        g.fillRect (r.getX() + 7 + (float) (shown % 5) * 8.2f, r.getBottom() - 14 + (float) (shown / 5) * 6 - 4, 6.0f, 4.0f);
                        ++shown;
                    }
                if (mine) text (g, String (selected + 1), r.translated (0, -5), 22, lbskin::tone (juce::Colours::white), Justification::centred, 0.6f);
            }
            else
            {
                const Colour c = pad >= 0 ? chordColour (proc.bank.padChord (pad)) : here ? pale : steel;
                plate (g, r, c, pad >= 0 || here, down || here, *art, 6);
                if (pad >= 0)
                {
                    text (g, String (pad + 1), r.translated (0, -6), 23, lbskin::tone (juce::Colours::white), Justification::centred, 0.6f);
                    const Rect bar (r.getX() + 7, r.getBottom() - 12, r.getWidth() - 14, 5);
                    g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.7f));
                    g.fillRect (bar);
                    g.setColour (c);
                    g.fillRect (bar.withWidth (bar.getWidth() * (float) proc.bank.lens[cell] / 16));
                }
                if (mask != 0) lamp (g, r.getRight() - 12, r.getY() + 5, 7, acid, true);
            }
            if (here) glow (g, cut (r.reduced (1.5f), 6), lbskin::tone (juce::Colours::white), 0.5f);
        };
    }
    for (int i = 0; i < kPages; ++i)
    {
        auto& w = add ({ 270.0f + (float) (i % 4) * 29.5f, 323.0f + (float) (i / 4) * 44, 26, 39 }, onTab);
        w.tip = "Bar " + String (i + 1) + " of the pattern";
        w.key = [this, i]
        {
            return Hash()
                .add (page == i)
                .add (i < proc.bank.length[proc.pattern()])
                .add (proc.playCell >= 0 && proc.playCell / kSteps == proc.pattern() && proc.playCell % kSteps / 16 == i)
                .h;
        };
        w.press = [this, i] (Point<float>)
        {
            page = i;
            if (i >= proc.bank.length[proc.pattern()])
            {
                proc.bank.pushUndo();
                proc.bank.length[proc.pattern()] = i + 1;
            }
        };
        w.paint = [this, i] (Graphics& g, Rect r, bool down)
        {
            const bool inUse = i < proc.bank.length[proc.pattern()];
            plate (g, r, amber, page == i, down, *art, 5);
            text (g, String (i + 1), r, 17, inUse ? pale : dim);
            if (proc.running && proc.playCell >= 0 && proc.playCell / kSteps == proc.pattern() && proc.playCell % kSteps / 16 == i)
                lamp (g, r.getRight() - 10, r.getY() + 4, 6, red, true);
        };
    }
    addButton ({ 270, 414, 115, 40 }, onTab, "END HERE", amber,
               [this]
               {
                   if (proc.bank.length[proc.pattern()] == page + 1) return;
                   proc.bank.pushUndo();
                   proc.bank.length[proc.pattern()] = page + 1;
               })
        .tip = "The pattern ends after this bar";
    addButton (
        { 270, 460, 115, 40 }, onTab, "", steel, [this] { proc.setNorm (pDir, (float) ((proc.ival (pDir) + 1) % 4) / 3.0f); }, {}, pDir,
        [this] { return proc.par[pDir]->getCurrentValueAsText(); })
        .tip = "Direction the steps play in";
    addButton ({ 270, 506, 115, 40 }, onTab, "CLEAR BAR", red, [this, samples] { proc.bank.clearPage (proc.pattern(), page, samples); });
}

void ScrapCatEditor::addPatternTiles (Rect area, int columns, int onTab, const std::function<bool()>& visible)
{
    const int rows = kPatterns / columns;
    const float w = area.getWidth() / (float) columns, h = area.getHeight() / (float) rows;
    for (int i = 0; i < kPatterns; ++i)
    {
        auto& t = add ({ area.getX() + (float) (i % columns) * w, area.getY() + (float) (i / columns) * h, w - 4, h - 4 }, onTab, tPat0 + i);
        t.visible = visible;
        t.tip = "Pattern " + String (i + 1) + ". Right-click for copy, paste and clear.";
        t.press = [this, i] (Point<float>)
        {
            proc.selectPattern (i);
            page = 0;
        };
        t.context = [this, i] { patternMenu (i); };
        t.key = [this, i]
        {
            const bool live = proc.running && proc.playPattern == i, selected = proc.pattern() == i;
            return Hash()
                .add (proc.bank.used (i))
                .add (selected)
                .add (live)
                .add (proc.bank.length[i])
                .add (! proc.bank.rackState (i).neutral())
                .add (selected && proc.running && ! proc.chainActive() && ! live ? 1 + frame / 6 % 2 : 0)
                .h;
        };
        t.paint = [this, i] (Graphics& g, Rect r, bool down)
        {
            const bool live = proc.running && proc.playPattern == i, selected = proc.pattern() == i, used = proc.bank.used (i);
            const bool waiting = selected && proc.running && ! proc.chainActive() && ! live && frame / 6 % 2 == 0;
            plate (g, r, live ? cyan : waiting ? acid : used ? amber : steel, live || waiting || selected, down, *art, 5);
            text (g, String (i + 1), r.translated (0, r.getHeight() > 30 ? -4.0f : 0.0f), 17, used || selected ? lbskin::tone (juce::Colours::white) : dim);
            for (int k = 0; k < proc.bank.length[i]; ++k)
            {
                g.setColour ((used ? amber : dim).withAlpha (0.9f));
                g.fillRect (r.getX() + 5 + (float) k * 5.2f, r.getBottom() - 7, 3.8f, 3.0f);
            }
            if (! proc.bank.rackState (i).neutral()) lamp (g, r.getRight() - 11, r.getY() + 4, 6, magenta, true);
        };
    }
}

// ------------------------------------------------------------------ DECK
void ScrapCatEditor::buildDeck()
{
    auto& cat = add ({ 26, 92, 224, 194 }, deck);
    cat.margin = 0;
    cat.paint = [this] (Graphics& g, Rect r, bool) { paintCat (g, r); };
    cat.key = [this] { return Hash().add (frame / (bounce > 0.2f || glitch > 0 ? 1 : 2)).h; };

    auto& info = add ({ 272, 96, 254, 186 }, deck);
    info.margin = 0;
    info.paint = [this] (Graphics& g, Rect r, bool) { paintInfo (g, r); };
    info.key = [this]
    {
        return Hash()
            .add (proc.shown)
            .add ((int64_t) proc.noteBits[0].load())
            .add ((int64_t) proc.noteBits[1].load())
            .add (proc.xp)
            .add (roundToInt (proc.bpmShown * 10))
            .add (proc.running)
            .add (proc.rec)
            .add (proc.playPattern)
            .add (proc.pattern())
            .add (midiLight > 0)
            .add (proc.midi.lastCc)
            .add (roundToInt (bounce * 12))
            .add (roundToInt (glitch * 8))
            .h;
    };

    // ---- loot
    const auto loot = [this] { return ! songView; };
    auto& lootTitle = add ({ 538, 96, 628, 36 }, deck);
    lootTitle.visible = loot;
    lootTitle.margin = 0;
    lootTitle.key = [this] { return Hash().add (proc.lootFrom).add (proc.selPad).h; };
    lootTitle.paint = [this] (Graphics& g, Rect r, bool)
    {
        screenText (g, "SALVAGE THAT FOLLOWS " + proc.chordName (Chord::unpack (proc.lootFrom)) + "  >>  PAD " + String (proc.selPad + 1), r.removeFromTop (20), 14, screenGreen);
        screenText (g, "CLICK A CARD TO HEAR IT. EQUIP KEEPS IT AND ROLLS THE NEXT SET.", r, 11, screenGreen.withAlpha (0.55f));
    };
    for (int i = 0; i < kLoot; ++i)
    {
        auto& w = add ({ 540.0f + (float) i * 157, 136, 149, 96 }, deck, tLoot0 + i);
        w.visible = loot;
        w.press = [this, i] (Point<float>) { proc.audition (i); };
        w.key = [this, i] { return Hash().add (proc.loot[i]).add (proc.lootFit[i]).add (proc.lootSel == i).h; };
        w.paint = [this, i] (Graphics& g, Rect r, bool down)
        {
            const auto c = Chord::unpack (proc.loot[i]);
            const int rr = proc.rarity (c);
            const bool selected = proc.lootSel == i;
            plate (g, r, rarity[rr], selected, down, *art, 12);
            g.setColour (rarity[rr].withAlpha (0.9f));
            g.fillRect (r.getX() + 1, r.getY() + 14, 3.0f, r.getHeight() - 16);
            text (g, proc.chordName (c), r.withTrimmedTop (8).withHeight (40), 30, lbskin::tone (juce::Colours::white), Justification::centred, 0.5f);
            screenText (g, kRarityNames[rr], r.withTrimmedTop (48).withHeight (16), 12, rarity[rr], Justification::centred);
            lamp (g, r.getRight() - 18, r.getY() + 8, 9, screenGreen, proc.inKey (c));
            const Rect bar (r.getX() + 14, r.getBottom() - 22, 92, 8);
            g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.7f));
            g.fillRect (bar);
            g.setColour (rarity[rr]);
            g.fillRect (bar.withWidth (bar.getWidth() * (float) proc.lootFit[i] / 100));
            screenText (g, String (proc.lootFit[i].load()) + "%", { bar.getRight() + 4, bar.getY() - 4, 40, 16 }, 12, pale);
        };
    }
    addButton ({ 540, 242, 306, 36 }, deck, "ROLL SALVAGE", amber, [this] { proc.roll(); }, {}, tRoll).visible = loot;
    addButton ({ 854, 242, 306, 36 }, deck, "EQUIP TO PAD", cyan, [this] { proc.equip(); }, {}, tEquip).visible = loot;

    // ---- song
    const auto song = [this] { return songView; };
    auto& songTitle = add ({ 538, 96, 628, 22 }, deck);
    songTitle.visible = song;
    songTitle.margin = 0;
    songTitle.key = [this]
    {
        return Hash()
            .add (proc.pattern())
            .add (proc.playPattern)
            .add (proc.running)
            .add (proc.bank.chainLength)
            .add (proc.bank.chainBars())
            .add (proc.chainActive())
            .add (copied > 0)
            .add (proc.bank.length[proc.pattern()])
            .h;
    };
    songTitle.paint = [this] (Graphics& g, Rect r, bool)
    {
        const int q = proc.pattern(), bars = proc.bank.length[q], chain = proc.bank.chainBars();
        const bool waiting = proc.running && ! proc.chainActive() && proc.playPattern != q;
        const String s = copied > 0 ? "PATTERN " + String (q + 1) + " COPIED. PICK ANOTHER AND PASTE."
                         : waiting  ? "PATTERN " + String (q + 1) + " STARTS ON THE NEXT BAR"
                                    : "PATTERN " + String (q + 1) + "  " + String (bars) + (bars == 1 ? " BAR" : " BARS") +
                                         (chain > 0 ? "     CHAIN " + String (chain) + " BARS" + (proc.chainActive() ? "" : " (OFF)") : String ("     NO CHAIN YET"));
        screenText (g, s, r, 14, screenGreen);
    };
    addPatternTiles ({ 540, 120, 624, 78 }, 8, deck, song);
    for (int i = 0; i < kChain; ++i)
    {
        auto& w = add ({ 540.0f + (float) i * 39, 202, 35, 36 }, deck);
        w.visible = song;
        w.tip = "Click for more repeats, right-click to move or remove";
        w.press = [this, i] (Point<float>)
        {
            if (i < proc.bank.chainLength) proc.bank.chainSetRepeat (i, proc.bank.chainRepeat[i] + 1);
        };
        w.context = [this, i]
        {
            if (i < proc.bank.chainLength) blockMenu (i);
        };
        w.key = [this, i]
        {
            return Hash()
                .add (i < proc.bank.chainLength)
                .add (proc.bank.chainPattern[i])
                .add (proc.bank.chainRepeat[i])
                .add (proc.running && proc.playBlock == i)
                .add (proc.chainActive())
                .h;
        };
        w.paint = [this, i] (Graphics& g, Rect r, bool down)
        {
            if (i >= proc.bank.chainLength)
            {
                g.setColour (screenGreen.withAlpha (0.14f));
                g.drawRect (r.reduced (3), 1.2f);
                return;
            }
            const bool live = proc.running && proc.playBlock == i;
            plate (g, r, live ? cyan : proc.chainActive() ? amber : steel, live, down, *art, 5);
            text (g, String (proc.bank.chainPattern[i] + 1), r.withTrimmedBottom (12), 18, lbskin::tone (juce::Colours::white));
            screenText (g, "x" + String (proc.bank.chainRepeat[i].load()), r.withTop (r.getBottom() - 15), 11, pale, Justification::centred);
        };
    }
    addToggle ({ 540, 244, 110, 34 }, deck, "CHAIN", cyan, pChain).visible = song;
    addButton ({ 656, 244, 150, 34 }, deck, "+ ADD TO CHAIN", amber, [this] { proc.doAction (tChainAdd); }, {}, tChainAdd).visible = song;
    addButton ({ 812, 244, 130, 34 }, deck, "CLEAR CHAIN", red,
               [this]
               {
                   if (proc.bank.chainLength > 0) proc.bank.chainClear();
               })
        .visible = song;
    addButton ({ 948, 244, 100, 34 }, deck, "COPY", steel,
               [this]
               {
                   proc.bank.copyPattern (proc.pattern());
                   copied = 45;
               })
        .visible = song;
    addButton ({ 1054, 244, 106, 34 }, deck, "PASTE", steel, [this] { proc.bank.pastePattern (proc.pattern()); }).visible = song;

    addStepGrid (deck, false);

    // ---- sound
    const Colour knobColours[8] = { amber, amber, cyan, cyan, magenta, magenta, acid, acid };
    for (int i = 0; i < 8; ++i)
        addKnob (
            deck, { 453.0f + (float) (i % 4) * 94, 364.0f + (float) (i / 4) * 116 }, 27, i, knobColours[i],
            [this, i] { return i == pColor ? String (kColorNames[jlimit (0, kSounds - 1, proc.ival (pSound))]) : String (kParamNames[i]).toUpperCase(); },
            [this, i] (float v) { return i == pColor && proc.ival (pSound) == 8 ? String (kWobbleNames[jlimit (0, 5, (int) (v * 6))]) : percent (v); });

    // ---- XY pad
    auto& xy = add ({ 802, 322, 264, 226 }, deck);
    xy.tip = "Drag to play the effect. HOLD keeps it on.";
    xy.key = [this]
    {
        const int m = proc.xyMode;
        return Hash().add (m).addF (proc.val (pArpOn + 3 * m)).addF (proc.val (pArpX + 3 * m)).addF (proc.val (pArpY + 3 * m)).h;
    };
    xy.paint = [this] (Graphics& g, Rect r, bool) { paintXy (g, r); };
    auto mode = std::make_shared<int> (0);
    const auto move = [this, mode] (Point<float> p)
    {
        const Rect r (816, 336, 236, 198);
        proc.par[pArpX + 3 * *mode]->setValueNotifyingHost (jlimit (0.0f, 1.0f, (p.x - r.getX()) / r.getWidth()));
        proc.par[pArpY + 3 * *mode]->setValueNotifyingHost (jlimit (0.0f, 1.0f, (r.getBottom() - p.y) / r.getHeight()));
    };
    xy.press = [this, mode, move] (Point<float> p)
    {
        *mode = proc.xyMode;
        proc.setNorm (pArpOn + 3 * *mode, 1);
        for (int k : { 0, 1 }) proc.par[pArpX + 3 * *mode + k]->beginChangeGesture();
        move (p);
    };
    xy.drag = [move] (Point<float> p, Point<float>, bool) { move (p); };
    xy.release = [this, mode]
    {
        for (int k : { 0, 1 }) proc.par[pArpX + 3 * *mode + k]->endChangeGesture();
        if (! hold) proc.setNorm (pArpOn + 3 * *mode, 0);
    };
    xy.context = [this] { learnMenu (tXyX); };
    addButton ({ 1078, 322, 98, 50 }, deck, "HOLD", steel, [this] { hold = ! hold; }, [this] { return hold; });
    static const char* const modes[3] = { "ARP", "DELAY", "DUCKER" };
    const Colour modeColours[3] = { amber, cyan, magenta };
    for (int i = 0; i < 3; ++i)
    {
        auto& b = addButton (
            { 1078, 380.0f + (float) i * 57, 98, 50 }, deck, modes[i], modeColours[i],
            [this, i]
            {
                if (proc.xyMode == i)
                    proc.setNorm (pArpOn + 3 * i, proc.on (pArpOn + 3 * i) ? 0.0f : 1.0f);
                else
                {
                    proc.xyMode = i;
                    proc.setNorm (pArpOn + 3 * i, 1);
                }
            },
            [this, i] { return proc.on (pArpOn + 3 * i); }, pArpOn + 3 * i);
        const auto base = b.paint;
        const auto baseKey = b.key;
        b.key = [this, i, baseKey] { return Hash().add ((int64_t) baseKey()).add (proc.xyMode == i).h; };
        b.paint = [this, i, base, modeColours] (Graphics& g, Rect r, bool down)
        {
            base (g, r, down);
            if (proc.xyMode == i) lamp (g, r.getRight() - 14, r.getY() + 6, 8, modeColours[i], true);
        };
    }

    // ---- bottom row
    addButton (
        { 104, 580, 92, 48 }, deck, "SONG", acid,
        [this]
        {
            songView = ! songView;
            repaint();
        },
        [this] { return songView; })
        .tip = "Patterns and chain";
    addList ({ 202, 580, 86, 48 }, deck, "KEY", pKey);
    addList ({ 294, 580, 150, 48 }, deck, "SCALE", pScale);
    addList ({ 450, 580, 176, 48 }, deck, "SOUND", pSound);
    addButton ({ 632, 580, 96, 48 }, deck, "DECKS", amber, [this] { deckMenu(); }).tip = "Replace all sixteen chords";
    addToggle ({ 734, 580, 124, 48 }, deck, "LOW KEYS", cyan, pKeyPads).tip = "Notes 36 to 51 play the pads";
    addToggle ({ 864, 580, 104, 48 }, deck, "DAW SYNC", cyan, pSync);
    addToggle ({ 974, 580, 92, 48 }, deck, "SYNTH", cyan, pSynthOn).tip = "Off sends MIDI only";
    auto& out = addButton ({ 1072, 580, 112, 48 }, deck, "DRAG MIDI", acid, [] {});
    out.tip = "Drag into the DAW: the chain when it is on, otherwise this pattern";
    out.drag = [this] (Point<float>, Point<float>, bool)
    {
        if (active == nullptr) return;
        active = nullptr;
        DragAndDropContainer::performExternalDragDropOfFiles ({ proc.writeMidiFile().getFullPathName() }, false, this);
    };
}

// ------------------------------------------------------------------ FX CORE
void ScrapCatEditor::buildEffects()
{
    addKnob (effects, { 138, 172 }, 60, pFxCore, magenta, [] { return String ("CORE"); }, percent);

    auto& rig = add ({ 262, 96, 500, 150 }, effects);
    rig.margin = 0;
    rig.paint = [this] (Graphics& g, Rect r, bool) { paintRig (g, r); };
    rig.key = [this] { return Hash().add (proc.shownRig()).add (proc.fxPattern()).add (proc.on (pFxShared)).add (frame / 2).h; };
    rig.press = [this] (Point<float> p)
    {
        if (p.x < 320)
            proc.doAction (tRigPrev);
        else if (p.x > 704)
            proc.doAction (tRigNext);
        else
            rigMenu();
    };
    rig.tip = "Click the arrows to step through rigs, or the name to pick one";

    addToggle ({ 778, 96, 124, 42 }, effects, "FX ON", magenta, pFxOn);
    addToggle ({ 908, 96, 140, 42 }, effects, "ALL PATTERNS", cyan, pFxShared).tip = "On: every pattern shares pattern 1's rack. Off: each pattern has its own.";
    addButton ({ 1054, 96, 122, 42 }, effects, "EMPTY RACK", red,
               [this]
               {
                   proc.bank.pushUndo();
                   proc.bank.setRack (proc.fxPattern(), {});
               });
    addPatternTiles ({ 778, 146, 400, 104 }, 8, effects, {});

    const Colour slotColours[fx::kSlots] = { amber, magenta, cyan, acid, magenta, cyan };
    for (int s = 0; s < fx::kSlots; ++s)
    {
        const float x = 14.0f + (float) s * 196.2f, cx = x + 94;
        const Colour c = slotColours[s];
        const auto type = [this, s] { return (int) proc.bank.rack[proc.fxPattern()][s * fx::kFieldsPerSlot].load(); };
        const auto field = [this, s] (int f) { return proc.bank.rack[proc.fxPattern()][s * fx::kFieldsPerSlot + f].load(); };

        auto& view = add ({ x + 10, 284, 168, 58 }, effects);
        view.margin = 0;
        view.paint = [this, s] (Graphics& g, Rect r, bool) { paintVisual (g, r, s); };
        view.key = [this, s, type, field]
        { return Hash().add (type()).addF (field (1)).addF (field (2)).addF (field (3)).add (proc.rack.activity[(size_t) s] > 0.002f || field (4) > 0.5f ? frame / 2 : 0).h; };
        view.press = [this, s] (Point<float>) { effectMenu (s); };

        auto& name = add ({ x + 8, 347, 172, 26 }, effects);
        name.tip = "Click the name for the list, or the arrows to step through";
        name.key = [type] { return Hash().add (type()).h; };
        name.paint = [type, c] (Graphics& g, Rect r, bool)
        {
            const int t = type();
            text (g, "<", r.withWidth (22), 20, c);
            text (g, ">", r.withLeft (r.getRight() - 22), 20, c);
            text (g, fx::kInfo[t].name, r, 18, t ? lbskin::tone (juce::Colours::white) : dim, Justification::centred, t ? 0.4f : 0.0f);
        };
        name.press = [this, s, x, type] (Point<float> p)
        {
            if (p.x > x + 34 && p.x < x + 154)
            {
                effectMenu (s);
                return;
            }
            proc.bank.pushUndo();
            proc.setFx (s, 0, (float) ((type() + (p.x < x + 94 ? fx::kNumEffects - 1 : 1)) % fx::kNumEffects));
        };

        addValueKnob (
            effects, { cx, 416 }, 29, c, [field] { return field (1); }, [this, s] (float v) { proc.setFx (s, 1, v); }, [type] { return String (type() ? "AMOUNT" : ""); }, percent,
            tFxAmount0 + s, false, 9, 13);
        addValueKnob (
            effects, { cx - 58, 430 }, 13.5f, c, [field] { return field (2); }, [this, s] (float v) { proc.setFx (s, 2, v); },
            [type] { return String (type() ? fx::kInfo[type()].paramA : ""); }, percent, -1, false, 8, 11);
        addValueKnob (
            effects, { cx + 58, 430 }, 13.5f, c, [field] { return field (3); }, [this, s] (float v) { proc.setFx (s, 3, v); },
            [type] { return String (type() ? fx::kInfo[type()].paramB : ""); }, percent, -1, false, 8, 11);

        auto& pad = add ({ x + 10, 478, 122, 36 }, effects, tFxTrigger0 + s);
        pad.tip = "Effects: click for on or off. Performance effects: hold to play.";
        pad.key = [this, s, type, field] { return Hash().add (type()).addF (field (4)).add (proc.fxHeld >> s & 1).add (proc.rack.activity[(size_t) s] > 0.01f).h; };
        pad.press = [this, s, type, field] (Point<float>)
        {
            if (type() == fx::none) return;
            if (fx::kInfo[type()].performance && field (4) < 0.5f)
                proc.holdFx (s, true);
            else
            {
                proc.bank.pushUndo();
                proc.setFx (s, 4, field (4) > 0.5f ? 0.0f : 1.0f);
            }
        };
        pad.release = [this, s] { proc.holdFx (s, false); };
        pad.context = [this, s, type, field]
        {
            PopupMenu m;
            m.addItem (9, "Stay on", type() != fx::none, field (4) > 0.5f);
            m.addSeparator();
            addLearnItems (m, tFxTrigger0 + s);
            Component::SafePointer<ScrapCatEditor> safe (this);
            m.showMenuAsync (menuOptions(),
                             [safe, s, on = field (4) > 0.5f] (int r)
                             {
                                 if (safe == nullptr) return;
                                 if (r == 9)
                                     safe->proc.setFx (s, 4, on ? 0.0f : 1.0f);
                                 else
                                     safe->learnPicked (r, tFxTrigger0 + s);
                             });
        };
        pad.paint = [this, s, type, field, c] (Graphics& g, Rect r, bool down)
        {
            const int t = type();
            const bool held = proc.fxHeld >> s & 1, lit = t != fx::none && (held || field (4) > 0.5f);
            plate (g, r, c, lit, down || held, *art, 8);
            text (g,
                  t == fx::none              ? "EMPTY"
                  : fx::kInfo[t].performance ? (field (4) > 0.5f ? "LATCHED" : "HOLD")
                                             : (field (4) > 0.5f ? "ON" : "OFF"),
                  r, 16, lit ? lbskin::tone (juce::Colours::white) : steel, Justification::centred, lit ? 0.6f : 0.0f);
        };
        auto& link = add ({ x + 137, 478, 41, 36 }, effects);
        link.tip = "Linked effects follow the CORE dial";
        link.key = [field] { return Hash().addF (field (5)).h; };
        link.press = [this, s, field] (Point<float>) { proc.setFx (s, 5, field (5) > 0.5f ? 0.0f : 1.0f); };
        link.paint = [this, field] (Graphics& g, Rect r, bool down)
        {
            const bool on = field (5) > 0.5f;
            plate (g, r, magenta, on, down, *art, 6);
            text (g, "CORE", r, 12, on ? lbskin::tone (juce::Colours::white) : dim);
        };

        auto& lane = add ({ x + 10, 520, 168, 34 }, effects);
        lane.tip = "Light steps to make the effect play in rhythm. With none lit it is always on.";
        lane.key = [this, field] { return Hash().addF (field (6)).add (proc.running && proc.playCell >= 0 ? proc.playCell % 16 : -1).h; };
        auto paintOn = std::make_shared<bool> (true);
        const auto stepAt = [x] (Point<float> p) { return jlimit (0, 7, (int) ((p.x - x - 10) / 21)) + (p.y > 537 ? 8 : 0); };
        lane.press = [this, s, field, stepAt, paintOn] (Point<float> p)
        {
            proc.bank.pushUndo();
            const int mask = (int) field (6), bit = 1 << stepAt (p);
            *paintOn = (mask & bit) == 0;
            proc.setFx (s, 6, (float) (mask ^ bit));
        };
        lane.drag = [this, s, field, stepAt, paintOn] (Point<float> p, Point<float>, bool)
        {
            const int mask = (int) field (6), bit = 1 << stepAt (p);
            proc.setFx (s, 6, (float) (*paintOn ? mask | bit : mask & ~bit));
        };
        lane.paint = [this, field, c] (Graphics& g, Rect r, bool)
        {
            const int mask = (int) field (6), now = proc.running && proc.playCell >= 0 ? proc.playCell % 16 : -1;
            for (int i = 0; i < 16; ++i)
            {
                const Rect b (r.getX() + (float) (i % 8) * 21, r.getY() + (float) (i / 8) * 18, 18.5f, 15);
                const bool on = mask >> i & 1;
                g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.75f));
                g.fillRect (b);
                g.setColour (on ? c : i % 4 == 0 ? c.withMultipliedBrightness (0.28f) : c.withMultipliedBrightness (0.16f));
                g.fillRect (b.reduced (2));
                if (on)
                {
                    g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.45f));
                    g.fillRect (b.reduced (5));
                }
                if (i == now)
                {
                    g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.8f));
                    g.drawRect (b, 1.5f);
                }
            }
        };
    }

    static const char* const stripNames[fx::kStripFields] = { "IN", "FILTER", "WIDTH", "TONE", "MIX", "OUT" };
    for (int i = 0; i < fx::kStripFields; ++i)
    {
        const bool gain = i == 0 || i == 5, bipolar = i != 4;
        addValueKnob (
            effects, { 120.0f + (float) i * 176, 604 }, 18, i == 4 ? cyan : amber,
            [this, i] { return proc.bank.rack[proc.fxPattern()][fx::kSlots * fx::kFieldsPerSlot + i].load(); }, [this, i] (float v) { proc.setFxStrip (i, v); },
            [i] { return String (stripNames[i]); },
            [i, gain] (float v)
            {
                if (gain) return String ((v - 0.5f) * 36, 1) + " dB";
                if (i == 1) return v < 0.49f ? String ("LOW PASS") : v > 0.51f ? String ("HIGH PASS") : String ("OPEN");
                if (i == 4) return percent (v);
                return signedPercent (v);
            },
            -1, bipolar, -1, 15, i == 4 ? 1.0f : 0.5f);
    }
}

// ------------------------------------------------------------------ RIPPER
void ScrapCatEditor::buildRipper()
{
    auto& jack = add ({ 34, 100, 152, 178 }, ripper);
    jack.tip = "Pick a song. SCRAPCAT splits it, finds samples, fills the pads and writes patterns.";
    jack.key = [this] { return Hash().add (proc.songBusy()).add (proc.songBusy() || dropHover ? frame / 2 : 0).add (dropHover).h; };
    jack.press = [this] (Point<float>)
    {
        if (proc.songBusy())
            proc.cancelSong();
        else
            chooseSong();
    };
    jack.paint = [this] (Graphics& g, Rect r, bool down)
    {
        const bool busy = proc.songBusy();
        plate (g, r, busy ? red : acid, busy || dropHover, down, *art, 22);
        const auto c = Point<float> (r.getCentreX(), r.getY() + 68);
        const float spin = busy ? (float) frame * 0.12f : 0;
        for (int ring = 0; ring < 3; ++ring)
        {
            Path arc;
            arc.addCentredArc (c.x, c.y, 24.0f + 9 * (float) ring, 24.0f + 9 * (float) ring, spin * (ring == 1 ? -1.0f : 0.7f), 0.2f, 5.6f - 0.6f * (float) ring, true);
            glow (g, arc, busy ? red : acid, 0.5f);
        }
        text (g, busy ? "X" : "+", Rect (c.x - 20, c.y - 22, 40, 42), 34, lbskin::tone (juce::Colours::white), Justification::centred, 0.8f);
        text (g, busy ? "CANCEL" : "JACK IN", r.withTop (r.getBottom() - 64).withHeight (34), 27, lbskin::tone (juce::Colours::white), Justification::centred, 0.8f);
        screenText (g, busy ? "WORKING" : "DROP A SONG HERE", r.withTop (r.getBottom() - 32).withHeight (18), 11, busy ? red : acid, Justification::centred);
    };

    auto& song = add ({ 206, 92, 970, 194 }, ripper);
    song.margin = 0;
    song.paint = [this] (Graphics& g, Rect r, bool) { paintSong (g, r); };
    song.key = [this]
    {
        Hash h;
        h.add (proc.library.stage)
            .add (roundToInt (proc.library.progress * 500))
            .add (dropHover)
            .add ((int64_t) (pointer_sized_int) proc.currentSong().get())
            .add (proc.songBusy() ? frame / 2 : 0)
            .add (proc.selSample);
        for (int i = 0; i < kPads; ++i) h.add (proc.bank.samples[(size_t) i].beat).add (roundToInt (proc.player.position[i] * 200));
        return h.h;
    };

    addStepGrid (ripper, true);

    auto& clip = add ({ 420, 322, 348, 84 }, ripper);
    clip.margin = 0;
    clip.paint = [this] (Graphics& g, Rect r, bool) { paintClip (g, r); };
    clip.key = [this]
    {
        const int i = proc.selSample;
        const auto& s = proc.bank.samples[(size_t) i];
        return Hash()
            .add (i)
            .add (s.part)
            .add (s.beat)
            .add (s.beats)
            .add (roundToInt (proc.player.position[i] * 300))
            .add ((int64_t) (pointer_sized_int) proc.currentSong().get())
            .h;
    };
    addValueKnob (
        ripper, { 476, 466 }, 24, amber, [this] { return proc.bank.sampleGain[proc.selSample].load(); }, [this] (float v) { proc.bank.sampleGain[proc.selSample] = v; },
        [] { return String ("GAIN"); }, percent, -1, false, 10, 14, 0.75f);
    addValueKnob (
        ripper, { 576, 466 }, 24, cyan, [this] { return ((float) proc.bank.sampleSemitones[proc.selSample] + 12) / 24; },
        [this] (float v) { proc.bank.sampleSemitones[proc.selSample] = roundToInt (v * 24) - 12; }, [] { return String ("PITCH"); },
        [] (float v)
        {
            const int s = roundToInt (v * 24) - 12;
            return (s > 0 ? "+" : "") + String (s);
        },
        -1, true, 10, 14);
    addButton (
        { 632, 418, 136, 40 }, ripper, "", cyan,
        [this]
        {
            proc.bank.pushUndo();
            const int i = proc.selSample;
            proc.bank.sampleLoop[i] = ! proc.bank.sampleLoop[i];
        },
        [this] { return proc.bank.sampleLoop[proc.selSample].load(); }, -1, [this] { return String (proc.bank.sampleLoop[proc.selSample] ? "LOOPS" : "PLAYS ONCE"); })
        .tip = "Loops toggle on the bar; otherwise the pad plays once";
    addButton ({ 632, 464, 136, 40 }, ripper, "NEXT SAMPLE", acid, [this] { proc.nextSample (proc.selSample); }).tip = "Swap this pad for the next best find";
    addButton ({ 632, 510, 136, 40 }, ripper, "CLEAR STEPS", red,
               [this]
               {
                   proc.bank.pushUndo();
                   const int bit = 1 << proc.selSample;
                   for (int i = 0; i < kSteps; ++i) proc.bank.sampleSteps[proc.pattern() * kSteps + i].fetch_and (~bit);
               });

    addKnob (ripper, { 876, 408 }, 44, pUnfold, magenta, [] { return String ("UNFOLD"); }, percent);
    addKnob (ripper, { 1060, 400 }, 28, pSampleLevel, amber, [] { return String ("SAMPLE LEVEL"); }, percent);
    addToggle ({ 804, 498, 92, 48 }, ripper, "MATCH KEY", cyan, pKeyMatch).tip = "Moves the song into SCRAPCAT's key";
    addButton (
        { 902, 498, 110, 48 }, ripper, "PADS: SAMPLES", acid, [this] { proc.setNorm (pPadTarget, proc.ival (pPadTarget) == 1 ? 0.0f : 1.0f); },
        [this] { return proc.ival (pPadTarget) == 1; }, pPadTarget)
        .tip = "Your controller's pads play samples instead of chords";
    addButton ({ 1018, 498, 76, 48 }, ripper, "RE-DEAL", amber, [this] { proc.dealSong(); }).tip = "Deal the pads and patterns again";
    addButton ({ 1100, 498, 76, 48 }, ripper, "STOP ALL", red, [this] { proc.player.requestStop(); });

    addPatternTiles ({ 22, 576, 960, 60 }, 16, ripper, {});
    addToggle ({ 988, 576, 92, 56 }, ripper, "CHAIN", cyan, pChain).tip = "Play the patterns in order";
    addButton ({ 1086, 576, 92, 56 }, ripper, "+ CHAIN", amber, [this] { proc.doAction (tChainAdd); }, {}, tChainAdd);
}
