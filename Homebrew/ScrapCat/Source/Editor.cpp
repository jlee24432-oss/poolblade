// The window: widgets, mouse handling, redrawing and animation.
#include "LoopbladeSkin.h"
#include "Editor.h"
using namespace juce;
using namespace skin;

ScrapCatEditor::ScrapCatEditor (ScrapCatProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setOpaque (true);
    buildHeader();
    buildDeck();
    buildEffects();
    buildRipper();
    buildPads();
    Random r (3);
    for (int i = 0; i < 46; ++i) rain.push_back ({ r.nextFloat(), r.nextFloat(), 0.4f + 0.6f * r.nextFloat(), 7 + r.nextFloat() * 14 });
    scope.assign (96, 0.0f);
    setResizable (true, true);
    setResizeLimits (720, 468, 2400, 1560);
    getConstrainer()->setFixedAspectRatio ((double) W / H);
    setSize (W, H);
    startTimerHz (30);
}

ScrapCatEditor::~ScrapCatEditor()
{
    stopTimer();
    proc.fxHeld = 0;
}

void ScrapCatEditor::showTab (int t)
{
    if (t != tab) tear = 1;
    tab = t;
    active = hovered = nullptr;
    repaint();
}

// ------------------------------------------------------------------ widgets
Widget& ScrapCatEditor::add (Rect r, int onTab, int target)
{
    auto w = std::make_unique<Widget>();
    w->r = r;
    w->tab = onTab;
    w->target = target;
    widgets.push_back (std::move (w));
    return *widgets.back();
}

void ScrapCatEditor::addKnob (int onTab, Point<float> c, float radius, int param, Colour colour, const std::function<String()>& label, const std::function<String (float)>& value,
                              bool bipolar)
{
    const float reach = radius + jmax (8.0f, radius * 0.32f), labelHeight = radius > 40 ? 22.0f : 18.0f;
    auto& w = add ({ c.x - reach, c.y - reach, 2 * reach, 2 * reach }, onTab, param);
    w.margin = 20;
    w.tip = String (kParamNames[param]);
    w.key = [this, param] { return Hash().addF (proc.par[param]->getValue()).add (param == pColor ? proc.ival (pSound) : 0).h; };
    w.press = [this, param] (Point<float>) { proc.par[param]->beginChangeGesture(); };
    w.drag = [this, param] (Point<float>, Point<float> moved, bool fine)
    { proc.par[param]->setValueNotifyingHost (jlimit (0.0f, 1.0f, proc.par[param]->getValue() - moved.y / (fine ? 900.0f : 180.0f))); };
    w.release = [this, param] { proc.par[param]->endChangeGesture(); };
    w.wheel = [this, param] (float d) { proc.setNorm (param, proc.par[param]->getValue() + d * 0.1f); };
    w.context = [this, param] { learnMenu (param); };
    w.paint = [this, param, c, radius, colour, label, value, bipolar, reach, labelHeight] (Graphics& g, Rect, bool down)
    {
        const float v = proc.par[param]->getValue();
        skin::knob (g, c, radius, v, colour, *art, bipolar, radius > 40 ? 41 : 25);
        const auto s = down && value ? value (v) : label();
        if (s.isNotEmpty())
            text (g, s, { c.x - 70, c.y + reach - (radius > 40 ? 10.0f : 4.0f), 140, labelHeight }, radius > 40 ? 18.0f : 15.0f, down ? colour : pale, Justification::centred,
                  down ? 0.6f : 0.0f);
        else if (value && radius > 40)
            text (g, value (v), { c.x - 40, c.y - 10, 80, 20 }, 16, pale);
    };
}

void ScrapCatEditor::addValueKnob (int onTab, Point<float> c, float radius, Colour colour, const std::function<float()>& get, const std::function<void (float)>& set,
                                   const std::function<String()>& label, const std::function<String (float)>& value, int target, bool bipolar, float labelGap, float labelSize,
                                   float defaultValue)
{
    const float reach = radius + jmax (6.0f, radius * 0.3f);
    auto& w = add ({ c.x - reach, c.y - reach, 2 * reach, 2 * reach }, onTab, target);
    w.margin = labelGap < 0 ? 100.0f : 22.0f;
    auto live = std::make_shared<float> (defaultValue);
    w.key = [get, label] { return Hash().addF (get()).add (label().hashCode64()).h; };
    w.press = [this, get, live] (Point<float>)
    {
        proc.bank.pushUndo();
        *live = get();
    };
    w.drag = [set, live] (Point<float>, Point<float> moved, bool fine)
    {
        *live = jlimit (0.0f, 1.0f, *live - moved.y / (fine ? 900.0f : 170.0f));
        set (*live);
    };
    w.wheel = [get, set] (float d) { set (jlimit (0.0f, 1.0f, get() + d * 0.1f)); };
    w.tip = "Double-click to reset";
    w.paint = [this, c, radius, colour, get, label, value, bipolar, reach, labelGap, labelSize] (Graphics& g, Rect, bool down)
    {
        const float v = get();
        skin::knob (g, c, radius, v, colour, *art, bipolar, radius < 16 ? 15 : 25);
        if (labelGap < 0)      // label beside the knob, with its value underneath
        {
            text (g, label(), { c.x + reach + 4, c.y - 19, 90, 18 }, labelSize, pale, Justification::centredLeft);
            screenText (g, value (v), { c.x + reach + 4, c.y, 96, 16 }, 12, colour);
        }
        else
            text (g, down ? value (v) : label(), { c.x - 46, c.y + reach + labelGap - 8, 92, 16 }, labelSize, down ? colour : pale, Justification::centred, down ? 0.6f : 0.0f);
    };
    // a double click goes back to the default
    auto last = std::make_shared<uint32> (0);
    const auto press = w.press;
    w.press = [press, set, live, last, defaultValue] (Point<float> p)
    {
        press (p);
        const auto now = Time::getMillisecondCounter();
        if (now - *last < 350) set (*live = defaultValue);
        *last = now;
    };
}

Widget& ScrapCatEditor::addButton (Rect r, int onTab, const String& label, Colour colour, const std::function<void()>& action, const std::function<bool()>& lit, int target,
                                   const std::function<String()>& dynamicLabel)
{
    auto& w = add (r, onTab, target);
    w.press = [action] (Point<float>) { action(); };
    if (target >= 0) w.context = [this, target] { learnMenu (target); };
    const bool undo = target == tUndo;
    w.key = [this, lit, dynamicLabel, undo] { return Hash().add (lit && lit()).add (dynamicLabel ? dynamicLabel().hashCode64() : 0).add (undo && proc.bank.canUndo()).h; };
    w.paint = [this, label, colour, lit, dynamicLabel, undo] (Graphics& g, Rect b, bool down)
    {
        const bool on = lit && lit();
        plate (g, b, colour, on, down, *art, b.getHeight() > 36 ? 9.0f : 6.0f);
        const bool faded = undo && ! proc.bank.canUndo();
        const auto s = dynamicLabel ? dynamicLabel() : label;
        const float size = jlimit (11.0f, 19.0f, jmin (b.getHeight() * 0.46f, b.getWidth() * 1.75f / (float) jmax (4, s.length())));
        text (g, s, b.reduced (3, 0).translated (0, down ? 1.0f : 0.0f), size, faded ? dim : on ? lbskin::tone (juce::Colours::white) : pale, Justification::centred, on ? 0.7f : 0.0f);
    };
    return w;
}

Widget& ScrapCatEditor::addToggle (Rect r, int onTab, const String& label, Colour colour, int param)
{
    return addButton (r, onTab, label, colour, [this, param] { proc.setNorm (param, proc.on (param) ? 0.0f : 1.0f); }, [this, param] { return proc.on (param); }, param);
}

Widget& ScrapCatEditor::addList (Rect r, int onTab, const String& label, int param)
{
    auto& w = add (r, onTab, param);
    w.press = [this, param] (Point<float>) { listMenu (param); };
    w.context = [this, param] { learnMenu (param); };
    w.wheel = [this, param] (float d)
    {
        const float step = 1.0f / (float) jmax (1, proc.par[param]->getNumSteps() - 1);
        proc.setNorm (param, proc.par[param]->getValue() + (d > 0 ? -step : step));
    };
    w.key = [this, param] { return Hash().addF (proc.par[param]->getValue()).h; };
    w.paint = [this, param, label] (Graphics& g, Rect b, bool down)
    {
        plate (g, b, amber, false, down, *art, 9);
        screenText (g, label, b.reduced (9, 5), 10, amber, Justification::topLeft);
        text (g, proc.par[param]->getCurrentValueAsText(), b.withTrimmedTop (15).reduced (4, 2), 20, lbskin::tone (juce::Colours::white));
    };
    return w;
}

Widget* ScrapCatEditor::widgetAt (Point<float> p)
{
    for (auto& w : widgets)
        if (isVisible (*w) && w->r.contains (p)) return w.get();
    return nullptr;
}

// ------------------------------------------------------------------ painting
void ScrapCatEditor::paint (Graphics& g)
{
    // the panel is kept at the exact size it is shown at, so a small redraw only copies pixels
    const float px = g.getInternalContext().getPhysicalPixelScaleFactor();
    const int bw = roundToInt ((float) getWidth() * px), bh = roundToInt ((float) getHeight() * px);
    if (background.getWidth() != bw || background.getHeight() != bh || backgroundTab != tab)
    {
        background = art->panel[tab].rescaled (jmax (1, bw), jmax (1, bh), Graphics::highResamplingQuality);
        backgroundTab = tab;
    }
    g.setOpacity (1.0f);
    g.drawImage (background, getLocalBounds().toFloat());
    g.addTransform (AffineTransform::scale (scale()));

    if (g.clipRegionIntersects ({ 0, 0, 224, 72 }))
    {
        text (g, "SCRAPCAT", { 24, 2, 200, 46 }, 46, pale, Justification::centredLeft, 0.0f);
        g.setColour (magenta.withAlpha (0.9f));
        g.fillRect (26.0f, 50.0f, 120.0f, 1.6f);
        screenText (g, "CHORD SALVAGE UNIT // MK.2", { 26, 56, 190, 13 }, 10, cyan);
    }
    for (auto& w : widgets)
        if (isVisible (*w) && w->paint && g.clipRegionIntersects (w->r.expanded (w->margin).getSmallestIntegerContainer())) w->paint (g, w->r, active == w.get());

    if (hovered != nullptr && active == nullptr && hovered->press && isVisible (*hovered) && hovered->margin > 0)
    {
        g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.06f));
        g.fillPath (cut (hovered->r, 7));
    }
    if (mapMode)
    {
        for (auto& w : widgets)
        {
            if (! isVisible (*w) || w->target < 0) continue;
            const bool armed = proc.midi.learning == w->target;
            g.setColour ((armed ? red : acid).withAlpha (armed ? 0.40f : 0.16f));
            g.fillRect (w->r);
            g.setColour (armed ? red : acid);
            g.drawRect (w->r, 1.5f);
            const auto label = proc.midi.label (w->target, proc.on (pKeyPads), proc.ival (pPadTarget) == 1);
            if (label.isEmpty()) continue;
            const auto tag = w->r.withSizeKeepingCentre (14.0f + 7.0f * (float) label.length(), 16);
            g.setColour (ink);
            g.fillRect (tag);
            screenText (g, label, tag, 12, acid, Justification::centred);
        }
        const int learning = proc.midi.learning;
        screenText (g, learning >= 0 ? "MOVE A KNOB OR HIT A PAD  >>  " + targetName (learning).toUpperCase() : "MAP MODE: CLICK ANY CONTROL, THEN MOVE YOUR CONTROLLER",
                    { 0, 638, (float) W, 16 }, 14, acid, Justification::centred);
    }
    for (auto& s : sparks) text (g, s.text, { s.x - 80, s.y - 18, 160, 36 }, 24, s.colour.withAlpha (jlimit (0.0f, 1.0f, s.life * 2)), Justification::centred, 0.6f);
    if (tear > 0.02f)      // the picture tears and settles when the page changes
    {
        const Colour c = tab == deck ? cyan : tab == effects ? magenta : acid;
        Random rnd (frame);
        for (int i = 0; i < (int) (26 * tear); ++i)
        {
            const float y = 76 + rnd.nextFloat() * (H - 80), h = 1.5f + rnd.nextFloat() * 16 * tear;
            g.setColour ((i % 4 == 0 ? lbskin::tone (juce::Colours::white) : c).withAlpha (tear * (0.05f + 0.16f * rnd.nextFloat())));
            g.fillRect (rnd.nextFloat() * 400 - 100, y, 500 + rnd.nextFloat() * 900, h);
        }
        const float bar = 76 + (H - 76) * (1 - tear);
        g.setGradientFill (ColourGradient (c.withAlpha (0.0f), 0, bar - 60, c.withAlpha (0.35f * tear), 0, bar, false));
        g.fillRect (0.0f, bar - 60, (float) W, 60.0f);
    }
    if (dropHover)
    {
        g.setColour (acid.withAlpha (0.8f));
        g.drawRect (Rect (0, 0, W, H), 4.0f);
    }
}

// Redraws only what changed. Everything is refreshed once a second as a safety net.
void ScrapCatEditor::dirty (Rect r)
{
    repaint ((r * scale()).getSmallestIntegerContainer().expanded (1));
}

// ------------------------------------------------------------------ mouse
void ScrapCatEditor::mouseDown (const MouseEvent& e)
{
    const auto p = toLogical (e.position);
    auto* w = widgetAt (p);
    active = nullptr;
    if (w == nullptr) return;
    if (e.mods.isPopupMenu())
    {
        if (w->context)
            w->context();
        else if (w->target >= 0)
            learnMenu (w->target);
        return;
    }
    if (mapMode && w->target >= 0)
    {
        proc.midi.learning = w->target;
        repaint();
        return;
    }
    active = w;
    lastDrag = p;
    if (w->press) w->press (p);
    if (active != nullptr) dirty (w->r.expanded (w->margin));
}

void ScrapCatEditor::mouseDrag (const MouseEvent& e)
{
    if (active == nullptr || ! active->drag) return;
    const auto p = toLogical (e.position), moved = p - lastDrag;
    lastDrag = p;
    auto* w = active;
    w->drag (p, moved, e.mods.isShiftDown());
    dirty (w->r.expanded (w->margin));
}

void ScrapCatEditor::mouseUp (const MouseEvent&)
{
    if (active == nullptr) return;
    auto* w = std::exchange (active, nullptr);
    if (w->release) w->release();
    dirty (w->r.expanded (w->margin));
}

void ScrapCatEditor::mouseMove (const MouseEvent& e)
{
    auto* w = widgetAt (toLogical (e.position));
    if (w == hovered) return;
    for (auto* x : { hovered, w })
        if (x != nullptr) dirty (x->r.expanded (2));
    hovered = w;
}

void ScrapCatEditor::mouseExit (const MouseEvent&)
{
    if (hovered != nullptr) dirty (hovered->r.expanded (2));
    hovered = nullptr;
}

void ScrapCatEditor::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& wheel)
{
    if (auto* w = widgetAt (toLogical (e.position)))
        if (w->wheel && std::abs (wheel.deltaY) > 0.001f) w->wheel (wheel.isReversed ? -wheel.deltaY : wheel.deltaY);
}

String ScrapCatEditor::getTooltip()
{
    if (auto* w = widgetAt (toLogical (getMouseXYRelative().toFloat()))) return w->tip;
    return {};
}

bool ScrapCatEditor::isInterestedInFileDrag (const StringArray& files)
{
    return files.size() == 1 && File (files[0]).hasFileExtension ("mp3;wav;flac;m4a;aac;aif;aiff;wma;ogg;mp4");
}

void ScrapCatEditor::filesDropped (const StringArray& files, int, int)
{
    dropHover = false;
    showTab (ripper);
    if (files.size() == 1) proc.loadSong (File (files[0]));
}

// ------------------------------------------------------------------ animation
void ScrapCatEditor::timerCallback()
{
    ++frame;
    if (copied > 0) --copied;
    tear = tear < 0.04f ? 0.0f : tear * 0.80f;
    const int hits = proc.hits;
    if (hits != lastHits)
    {
        lastHits = hits;
        bounce = 1;
        glitch = 1;
        const int pad = proc.hitPad;
        const auto chord = Chord::unpack (proc.shown);
        if (pad >= 0 && sparks.size() < 10 && ! showsSamples()) sparks.push_back ({ 53.0f + (float) pad * 72.7f, 642, 1, proc.chordName (chord), chordColour (chord) });
    }
    const int cell = proc.playCell;
    if (cell < 0 || proc.bank.steps[cell] < 0)
        flashPad = -1;
    else if (cell != lastCell)
        flashPad = proc.bank.steps[cell];
    lastCell = cell;

    bounce *= 0.86f;
    glitch = glitch < 0.05f ? 0.0f : glitch * 0.72f;
    auto& random = Random::getSystemRandom();
    if (frame % 70 == 0) yawTarget = random.nextFloat() * 2 - 1;
    if (proc.running) yawTarget = 0.75f * std::sin ((float) frame * 0.05f);
    yaw += 0.06f * (yawTarget - yaw);
    mouth += 0.35f * (jmin (1.0f, 1.6f * proc.synth.level.load()) - mouth);
    if (blink > 0)
        blink = jmax (0.0f, blink - 0.2f);
    else if (random.nextInt (110) == 0)
        blink = 1;
    for (auto& d : rain)
    {
        d.y += 0.035f * d.speed;
        d.x -= 0.006f * d.speed;
        if (d.y > 1.05f)
        {
            d.y = -0.1f;
            d.x = random.nextFloat() * 1.15f;
        }
    }
    if (proc.midiCount != lastMidi)
    {
        lastMidi = proc.midiCount;
        midiLight = 5;
    }
    else if (midiLight > 0)
        --midiLight;
    for (int c = 0; c < 2; ++c) masterShown[c] = jmax (proc.outLevel[c].load(), masterShown[c] * 0.86f);
    if (tab == effects)
    {
        const float level = jmin (1.0f, proc.outLevel[0].load());
        scope.erase (scope.begin());
        scope.push_back (level * std::sin ((float) frame * 1.9f));
    }

    const bool hadSparks = ! sparks.empty();
    for (auto& s : sparks)
    {
        s.y -= 1.6f;
        s.life -= 0.045f;
    }
    sparks.erase (std::remove_if (sparks.begin(), sparks.end(), [] (const Spark& s) { return s.life <= 0; }), sparks.end());

    // ---- what needs redrawing
    const auto global = Hash()
                            .add (tab)
                            .add (page)
                            .add (songView)
                            .add (mapMode)
                            .add (proc.midi.learning)
                            .add (proc.midi.learnedCount)
                            .add (proc.pattern())
                            .add (proc.ival (pKey))
                            .add (proc.ival (pScale))
                            .add (proc.ival (pPadTarget))
                            .add (proc.on (pFxShared))
                            .h;
    const bool all = global != globalKey || tear > 0 || frame % 30 == 0 || (mapMode && frame % 6 == 0);
    globalKey = global;
    if (all) repaint();
    for (auto& w : widgets)
    {
        if (! isVisible (*w) || ! w->key) continue;
        const auto k = w->key();
        if (k == w->lastKey) continue;
        w->lastKey = k;
        if (! all) dirty (w->r.expanded (w->margin));
    }
    if (hadSparks && ! all) dirty ({ 0, 560, (float) W, 110 });
}

AudioProcessorEditor* ScrapCatProcessor::createEditor()
{
    return lbskin::framed (new ScrapCatEditor (*this));
}
