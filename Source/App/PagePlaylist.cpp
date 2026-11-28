// The playlist (arrangement) and the session grid.
#include "Core/MidiIO.h"
#include "App/Grid.h"
#include "App/Pages.h"

namespace lb
{
juce::String clipLabel (const Studio& s, const Clip& c)
{
    if (c.type == ClipType::pattern)
        if (auto p = s.doc.get().pattern (c.pattern)) return p->name;
    if (c.type == ClipType::automation) return s.targetName (c.target);
    return c.name;
}

void drawClip (juce::Graphics& g, const Studio& s, const Clip& c, juce::Rectangle<float> r, juce::Colour laneColour, bool selected, double ppt)
{
    auto colour = laneColour;
    PatternPtr pat;
    if (c.type == ClipType::pattern)
    {
        pat = s.doc.get().pattern (c.pattern);
        if (pat) colour = col::themed (pat->colour);
    }
    if (c.mute) colour = colour.withMultipliedSaturation (0.2f);
    if (c.type == ClipType::automation)
    {
        g.setColour (col::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r, 2);
    }
    else
        drawGloss (g, r, 6, colour.withMultipliedBrightness (0.85f), selected);
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (r.getSmallestIntegerContainer());
    const auto body = r.withTrimmedTop (std::min (16.0f, r.getHeight() * 0.35f)).reduced (2, 3);
    if (pat && ppt > 0)
    {
        g.setColour (col::white.withAlpha (0.75f));
        int lo = 127, hi = 0;
        for (auto& [ch, l] : pat->notes)
            for (auto& n : l)
            {
                lo = std::min (lo, n.key);
                hi = std::max (hi, n.key);
            }
        int row = 0;
        const bool flat = hi - lo < 1;
        for (auto& [ch, l] : pat->notes)
        {
            ++row;
            for (Tick rep = -(c.offset % pat->length); rep < c.length; rep += pat->length)
            {
                if ((float) ((double) rep * ppt) > r.getWidth()) break;
                for (auto& n : l)
                {
                    const Tick at = rep + n.start;
                    if (at < 0 || at >= c.length || n.start >= pat->length) continue;
                    const float y = flat ? body.getY() + body.getHeight() * (float) row / (float) (pat->notes.size() + 1)
                                         : body.getBottom() - 2 - body.getHeight() * 0.9f * (float) (n.key - lo) / (float) std::max (1, hi - lo);
                    g.fillRect (r.getX() + (float) ((double) at * ppt), y, std::max (1.5f, (float) ((double) n.length * ppt) - 1), 2.0f);
                }
            }
        }
    }
    if (c.type == ClipType::audio)
    {
        const auto a = const_cast<Studio&> (s).engine.assets.find (c.audio.file);
        if (a && ! a->peaks.empty() && ppt > 0)
        {
            AudioPlan map;
            map.asset = a;
            map.warp = c.audio.warp && c.audio.markers.size() >= 2;
            map.pitch = map.warp ? 1 : std::exp2 (c.audio.semitones / 12.0);
            for (auto& m : c.audio.markers) map.markers.push_back ({ m.beat, m.seconds * a->rate });
            g.setColour (col::white.withAlpha (0.8f));
            const auto clip = g.getClipBounds();
            for (int x = std::max (clip.getX(), (int) r.getX()); x < std::min (clip.getRight(), (int) r.getRight()); ++x)
            {
                double beat = ((x - r.getX()) / ppt) / kPpq;
                if (c.loopLength > 0) beat = std::fmod (beat, (double) c.loopLength / kPpq);
                beat += (double) c.offset / kPpq;
                const double f0 = map.frameAt (beat, s.doc.get().bpm), f1 = map.frameAt (beat + 1 / (ppt * kPpq), s.doc.get().bpm);
                int k0 = (int) (f0 / AudioAsset::kPeakSize), k1 = std::max (k0 + 1, (int) (f1 / AudioAsset::kPeakSize));
                const int total = (int) a->peaks.size() / 2;
                if (c.audio.reverse)
                {
                    const int q = total - 1 - k0;
                    k0 = q;
                    k1 = q + 1;
                }
                float lo = 0, hi = 0;
                if (k1 - k0 > AudioAsset::kCoarse && ! a->coarse.empty())
                {
                    const int most = (int) a->coarse.size() / 2;
                    for (int k = std::max (0, k0 / AudioAsset::kCoarse); k < std::min (most, std::min (k1 / AudioAsset::kCoarse + 1, k0 / AudioAsset::kCoarse + 64)); ++k)
                    {
                        lo = std::min (lo, a->coarse[(size_t) k * 2]);
                        hi = std::max (hi, a->coarse[(size_t) k * 2 + 1]);
                    }
                }
                for (int k = std::max (0, k0); k < std::min (k1, std::min (total, k0 + 64)); ++k)
                {
                    lo = std::min (lo, a->peaks[(size_t) k * 2]);
                    hi = std::max (hi, a->peaks[(size_t) k * 2 + 1]);
                }
                const float mid = body.getCentreY(), half = body.getHeight() * 0.48f * std::min (1.0f, c.audio.gain);
                if (hi - lo > 0.002f) g.fillRect ((float) x, mid - hi * half, 1.0f, std::max (1.0f, (hi - lo) * half));
            }
        }
        else if (const_cast<Studio&> (s).engine.assets.failed (c.audio.file))
        {
            g.setColour (col::white);
            g.setFont (uiFont (12));
            g.drawText ("Missing: " + juce::File::createFileWithoutCheckingPath (c.audio.file).getFileName(), body, juce::Justification::centred);
        }
    }
    if (c.type == ClipType::audio && ppt > 0 && (c.fadeIn > 0 || c.fadeOut > 0))
    {
        juce::Path shade, line;
        const auto curve = [&] (float from, float width, bool in, float bend)
        {
            if (width < 1) return;
            const float outer = in ? from : from + width;
            shade.startNewSubPath (outer, body.getY());
            for (float x = 0; x <= 1.0001f; x += 1.0f / 24)
            {
                const float px = in ? from + x * width : from + width - x * width, py = body.getBottom() - fadeShape (x, bend) * body.getHeight();
                shade.lineTo (px, py);
                x == 0 ? line.startNewSubPath (px, py) : line.lineTo (px, py);
            }
            shade.closeSubPath();
        };
        curve (r.getX(), (float) ((double) c.fadeIn * ppt), true, c.fadeInBend);
        curve (r.getRight() - (float) ((double) c.fadeOut * ppt), (float) ((double) c.fadeOut * ppt), false, c.fadeOutBend);
        g.setColour (col::black.withAlpha (0.45f));
        g.fillPath (shade);
        g.setColour (col::white);
        g.strokePath (line, juce::PathStrokeType (1.5f));
    }
    if (c.type == ClipType::automation && ! c.points.empty() && ppt > 0)
    {
        juce::Path p;
        const auto in = r.reduced (0, 6);
        for (float x = 0; x <= r.getWidth(); x += 2)
        {
            const float y = in.getBottom() - evaluate (c.points, (Tick) (x / ppt) + c.offset) * in.getHeight();
            x == 0 ? p.startNewSubPath (r.getX(), y) : p.lineTo (r.getX() + x, y);
        }
        g.setColour (laneColour.brighter (0.5f));
        g.strokePath (p, juce::PathStrokeType (2));
        for (auto& pt : c.points) g.fillEllipse (r.getX() + (float) ((double) (pt.at - c.offset) * ppt) - 4, in.getBottom() - pt.value * in.getHeight() - 4, 8, 8);
        g.setColour (selected ? col::greenLight : laneColour);
        g.drawRoundedRectangle (r.reduced (0.5f), 2, 1);
    }
    g.setColour (col::white);
    g.setFont (uiFont (12, true));
    g.drawText (clipLabel (s, c), r.reduced (5, 1).removeFromTop (16), juce::Justification::centredLeft);
}

namespace
{
// ================================================================ playlist
class PlaylistView final : public juce::Component, public NavClient, public DropHints, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget
{
public:
    enum class Tool
    {
        draw,
        select,
        cut
    };
    // from the top: the whole song, locators and scrubbing, the loop, beats; minutes and seconds at the bottom
    static constexpr int kSide = 168, kOverview = 30, kLocators = 24, kLoopRow = 22, kBeats = 36, kRuler = kOverview + kLocators + kLoopRow + kBeats, kTime = 22;
    static constexpr int kLocatorY = kOverview, kLoopY = kOverview + kLocators, kBeatY = kLoopY + kLoopRow;
    PlaylistView (Studio& s, Shell& sh) : selected (s.clip), studio (s), shell (sh)
    {
        markNav (*this);
        getProperties().set ("navFirst", true);
        setTitle ("Playlist");
        setInfo (*this, "The playlist: the song along time. Click to place the chosen pattern, drag clips and their edges, right-click to delete.");
        setWantsKeyboardFocus (true);
    }
    Tool tool = Tool::draw;
    double ppt = 0.02;
    Tick scrollX = 0;
    Grid grid;
    std::function<void()> onGrid;      // the grid or the zoom changed
    int scrollY = 0, laneH = 58;
    bool follow = true;
    Id& selected;      // the one the clip section shows

    int xOf (Tick t) const { return kSide + (int) std::lround ((double) (t - scrollX) * ppt); }
    Tick tickAt (int x) const { return std::max<Tick> (0, (Tick) ((x - kSide) / ppt) + scrollX); }
    int yOf (int lane) const { return kRuler + lane * laneH - scrollY; }
    int laneAt (int y) const { return y < kRuler ? -1 : (y - kRuler + scrollY) / laneH; }
    int lanes() const { return (int) studio.doc.get().lanes.size(); }
    juce::Rectangle<int> rectOf (int lane, const Clip& c) const { return { xOf (c.start), yOf (lane) + 2, std::max (5, (int) ((double) c.length * ppt)), laneH - 4 }; }
    // where a fade's handle is, kept clear of the edges that resize
    int fadeX (const Clip& c, juce::Rectangle<int> r, bool in) const
    {
        return in ? juce::jlimit (r.getX() + 12, r.getRight() - 24, r.getX() + (int) ((double) c.fadeIn * ppt))
                  : juce::jlimit (r.getX() + 24, r.getRight() - 14, r.getRight() - (int) ((double) c.fadeOut * ppt));
    }
    Tick bar() const { return studio.doc.get().barLength(); }
    Tick snapped (Tick t, bool fine) const { return fine ? t : grid.floorTo (t, bar(), ppt); }
    Tick nearest (Tick t, bool fine) const { return std::max<Tick> (0, fine ? t : grid.roundTo (t, bar(), ppt)); }
    Tick unit() const { return std::max<Tick> (1, grid.snapping ? (Tick) std::llround (grid.step (bar(), ppt)) : kStep); }
    int bottom() const { return getHeight() - kTime; }
    void gridChanged()
    {
        studio.settings.setValue ("grid.playlist", grid.toString());
        if (onGrid) onGrid();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 8);
        const auto& p = studio.doc.get();
        const Tick bar = p.barLength();
        {
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (kSide, kRuler, getWidth() - kSide, bottom() - kRuler);
            for (int i = 0; i < lanes(); ++i)
            {
                g.setColour (i % 2 == 0 ? col::themed (0xff0d1117) : col::themed (0xff11171f));
                g.fillRect (kSide, yOf (i), getWidth(), laneH - 1);
            }
            // every other four bars a little lighter, then the lines
            const Tick wide = bar * 4, lastTick = tickAt (getWidth());
            if ((double) wide * ppt > 16)
                for (Tick x = scrollX / (wide * 2) * (wide * 2) + wide; x <= lastTick + wide; x += wide * 2)
                {
                    g.setColour (col::white.withAlpha (0.018f));
                    g.fillRect (xOf (x), kRuler, (int) ((double) wide * ppt), getHeight());
                }
            grid.lines (scrollX, lastTick, bar, ppt,
                        [&] (Tick x, int strength)
                        {
                            const float alpha[] = { 0.055f, 0.10f, 0.20f, 0.34f };
                            g.setColour (col::white.withAlpha (alpha[strength]));
                            g.fillRect (xOf (x), kRuler, 1, getHeight());
                        });
            for (int i = 0; i < lanes(); ++i)
            {
                if (yOf (i) > getHeight() || yOf (i) + laneH < kRuler) continue;
                const auto& l = p.lanes[(size_t) i];
                auto* rt = studio.engine.builder.lane (l.id);
                for (auto& c : l.clips)
                {
                    const auto r = rectOf (i, c);
                    if (r.getRight() < kSide || r.getX() > getWidth()) continue;
                    drawClip (g, studio, c, r.toFloat(), col::themed (l.colour), c.id == selected, ppt);
                    if (c.id == selected)
                    {
                        if (c.type == ClipType::audio && r.getWidth() > 40)
                        {
                            g.setColour (col::warn);
                            for (const int x : { fadeX (c, r, true), fadeX (c, r, false) })
                                g.fillEllipse (juce::Rectangle<float> (9, 9).withCentre ({ (float) x, (float) r.getY() + 6 }));
                        }
                        g.setColour (col::greenLight);
                        g.drawRoundedRectangle (r.toFloat(), 2, 2);
                    }
                }
                if (l.mute || (rt != nullptr && rt->uiSession))
                {
                    g.setColour (col::black.withAlpha (0.5f));
                    g.fillRect (kSide, yOf (i), getWidth(), laneH - 1);
                    if (rt != nullptr && rt->uiSession)
                    {
                        g.setColour (col::warn);
                        g.setFont (uiFont (12, true));
                        g.drawText ("Playing from the session", kSide + 8, yOf (i) + laneH - 20, 200, 16, juce::Justification::centredLeft);
                    }
                }
            }
            for (size_t i = 0; i < p.locators.size(); ++i)
            {
                g.setColour (markerColour (i).withAlpha (0.35f));
                g.fillRect (xOf (p.locators[i].at), kRuler, 1, getHeight());
            }
            if (p.loop)
            {
                g.setColour (col::green.withAlpha (0.10f));
                g.fillRect (xOf (p.loopStart), kRuler, (int) ((double) (p.loopEnd - p.loopStart) * ppt), getHeight());
                g.setColour (col::greenLight.withAlpha (0.6f));
                for (const Tick t : { p.loopStart, p.loopEnd }) g.fillRect (xOf (t), kRuler, 1, getHeight());
            }
            if (dropLane >= 0)
            {
                g.setColour (col::greenLight.withAlpha (0.5f));
                g.fillRoundedRectangle (juce::Rectangle<int> (xOf (dropAt), yOf (dropLane) + 2, 90, laneH - 4).toFloat(), 2);
            }
        }
        paintTimeline (g);
        // lane heads
        g.setColour (col::themed (0xff0f141b));
        g.fillRect (0, kRuler, kSide, bottom() - kRuler);
        {
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (0, kRuler, kSide, bottom() - kRuler);
            for (int i = 0; i < lanes(); ++i)
            {
                const auto& l = p.lanes[(size_t) i];
                auto r = juce::Rectangle<int> (2, yOf (i) + 1, kSide - 4, laneH - 3);
                drawGloss (g, r.toFloat(), 7, l.id == studio.lane ? col::green : col::themed (0xff44566b), l.id == studio.lane);
                g.setColour (col::themed (l.colour));
                g.fillRoundedRectangle (r.removeFromLeft (6).toFloat(), 2);
                auto name = r.removeFromTop (laneH / 2 - 2).reduced (6, 0);
                g.setColour (l.mute ? col::textSoft : col::white);
                g.setFont (uiFont (15, true));
                g.drawFittedText (l.name, name, juce::Justification::centredLeft, 1, 0.8f);
                r = r.reduced (4, 1);
                const char* tags[] = { "M", "S", "R" };
                const bool on[] = { l.mute, l.solo, studio.isArmed (l.id) };
                const juce::Colour cols[] = { col::warn, col::themed (0xff00c2ff), col::bad };
                for (int k = 0; k < 3; ++k)
                {
                    const auto b = r.removeFromLeft (26).reduced (2, 1);
                    g.setColour (on[k] ? cols[k] : col::black.withAlpha (0.35f));
                    g.fillRoundedRectangle (b.toFloat(), 2);
                    g.setColour (col::white);
                    g.setFont (uiFont (12, true));
                    g.drawText (tags[k], b, juce::Justification::centred);
                }
                auto* t = p.track (l.track);
                g.setColour (col::white.withAlpha (0.8f));
                g.setFont (uiFont (11));
                juce::String to = t != nullptr ? juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x92 ")) + t->name : juce::String();
                if (t != nullptr && t->fx.size() == 1) to << " + " << t->fx[0].label();
                if (t != nullptr && t->fx.size() > 1) to << " + " << (int) t->fx.size() << " fx";
                g.drawFittedText (to, r.reduced (3, 0), juce::Justification::centredLeft, 1, 0.7f);
            }
            g.setColour (col::text);
            g.setFont (uiFont (14, true));
            g.drawText ("+ Lane", 10, yOf (lanes()) + 4, 100, 24, juce::Justification::centredLeft);
        }
        if (studio.isSongMode() || ! studio.engine.isPlaying())
        {
            const int x = xOf ((Tick) (studio.engine.getBeat() * kPpq));
            if (x >= kSide)
            {
                g.setColour (col::greenLight);
                g.fillRect (x, kBeatY, 2, getHeight() - kBeatY);
                juce::Path t;
                t.addTriangle ((float) x - 9, (float) kBeatY, (float) x + 11, (float) kBeatY, (float) x + 1, (float) kBeatY + 15);
                g.fillPath (t);
                g.setColour (col::greenLight.withAlpha (0.18f));
                g.fillRect (x - 3, kBeatY, 8, getHeight() - kBeatY);
            }
        }
        if (studio.doc.get().songLength() == 0)
        {
            g.setColour (col::textSoft);
            g.setFont (uiFont (18));
            g.drawText ("Click to place the selected pattern, or drop audio files here", getLocalBounds().withTrimmedLeft (kSide), juce::Justification::centred);
        }
        if (drag == Drag::comp && compLane >= 0 && compLane < lanes())
        {
            // the part of the take that will be used
            const auto r = rectOf (compLane, original);
            const int a = xOf (std::min (compFrom, compTo)), b = xOf (std::max (compFrom, compTo));
            g.setColour (col::warn.withAlpha (0.35f));
            g.fillRect (a, r.getY(), std::max (2, b - a), r.getHeight());
            g.setColour (col::warn);
            g.drawRect (a, r.getY(), std::max (2, b - a), r.getHeight(), 2);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        drag = Drag::none;
        if (e.y >= bottom()) return;
        if (e.y < kRuler)
        {
            if (e.x >= kSide) timelineDown (e);
            return;
        }
        const int li = laneAt (e.y);
        if (e.x < kSide)
        {
            headClick (li, e);
            return;
        }
        if (li < 0 || li >= lanes()) return;
        curLane = li;
        curTick = snapped (tickAt (e.x), false);
        const auto& lane = studio.doc.get().lanes[(size_t) li];
        studio.lane = lane.id;
        const Clip* hit = clipAt (li, e.x);
        if (hit != nullptr) selected = hit->id;
        if (e.mods.isRightButtonDown())
        {
            if (hit != nullptr && hit->type == ClipType::automation && pointAt (*hit, li, e.getPosition()) >= 0)
                removePoint (*hit, pointAt (*hit, li, e.getPosition()));
            else if (hit != nullptr && tool == Tool::draw && ! e.mods.isCtrlDown())
            {
                drag = Drag::erase;
                eraseClip (hit->id);
            }
            else
                clipMenu (hit != nullptr ? hit->id : 0, li, e.getPosition());
            return;
        }
        if (hit != nullptr)
        {
            if (tool == Tool::cut)
            {
                split (hit->id, snapped (tickAt (e.x), e.mods.isAltDown()));
                return;
            }
            if (e.mods.isShiftDown() && Studio::isTake (*hit))
            {
                // comping: Shift-drag across a take, and just that part of it is used
                original = *hit;
                compLane = li;
                compFrom = compTo = snapped (tickAt (e.x), e.mods.isAltDown());
                drag = Drag::comp;
                repaint();
                return;
            }
            const auto r = rectOf (li, *hit);
            original = *hit;
            fromLane = li;
            if (hit->type == ClipType::automation && r.getWidth() > 20 && e.x < r.getRight() - 8)
            {
                point = pointAt (*hit, li, e.getPosition());
                if (point < 0) point = addPoint (*hit, li, e.getPosition());
                drag = Drag::point;
                return;
            }
            if (hit->type == ClipType::audio && r.getWidth() > 40 && e.y < r.getY() + 13)
            {
                const bool in = std::abs (e.x - fadeX (*hit, r, true)) < 7, out = std::abs (e.x - fadeX (*hit, r, false)) < 7;
                if (in || out)
                {
                    drag = in ? Drag::fadeIn : Drag::fadeOut;
                    repaint();
                    return;
                }
            }
            drag = e.x > r.getRight() - 9 ? Drag::right : e.x < r.getX() + 7 && r.getWidth() > 30 ? Drag::left : Drag::move;
            if (e.mods.isCtrlDown() && drag == Drag::move)
            {
                // copy, then move the copy
                Id made = 0;
                studio.doc.edit ("Copy clip",
                                 [&] (Project& p)
                                 {
                                     Clip c = original;
                                     c.id = p.newId();
                                     made = c.id;
                                     p.lanes[(size_t) li].clips.push_back (c);
                                 });
                original.id = made;
                selected = made;
            }
        }
        else if (tool == Tool::draw)
        {
            place (li, curTick);
            if (auto* c = studio.doc.get().clip (selected))
            {
                original = *c;
                fromLane = li;
                drag = Drag::move;
            }
        }
        else
            selected = 0;
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const Tick at = snapped (tickAt (e.x), e.mods.isAltDown());
        switch (drag)
        {
            case Drag::comp:
                compTo = at;
                repaint();
                break;
            case Drag::seek: studio.engine.seek ((double) at / kPpq); break;
            case Drag::overview: overviewDrag (e); break;
            case Drag::ruler: rulerDrag (e); break;
            case Drag::locator: moveLocator (dragLocator, nearest (tickAt (e.x), e.mods.isAltDown())); break;
            case Drag::loopStart: setLoop (std::min (at, studio.doc.get().loopEnd - kPpq), studio.doc.get().loopEnd); break;
            case Drag::loopEnd: setLoop (studio.doc.get().loopStart, std::max (at, studio.doc.get().loopStart + kPpq)); break;
            case Drag::loopMove:
            {
                const Tick len = loopAt.second - loopAt.first, to = nearest (loopAt.first + (Tick) (e.getDistanceFromDragStartX() / ppt), e.mods.isAltDown());
                setLoop (to, to + len);
                break;
            }
            case Drag::loopNew:
                if (std::abs (at - anchor) >= kPpq) setLoop (std::min (anchor, at), std::max (anchor, at));
                break;
            case Drag::erase:
                if (const int li = laneAt (e.y); li >= 0 && li < lanes())
                    if (auto* c = clipAt (li, e.x)) eraseClip (c->id);
                break;
            case Drag::move:
            {
                if (e.getDistanceFromDragStart() < 4) break;
                if (! getLocalBounds().expanded (16).contains (e.getPosition()))
                {
                    // out of the playlist: it goes back, and a copy goes along to wherever it is let go
                    studio.doc.edit (
                        "Move clip",
                        [&] (Project& p)
                        {
                            for (auto& l : p.lanes) std::erase_if (l.clips, [&] (auto& c) { return c.id == original.id; });
                            if (fromLane < (int) p.lanes.size()) p.lanes[(size_t) fromLane].clips.push_back (original);
                        },
                        "move" + juce::String (original.id));
                    studio.doc.endJoin();
                    drag = Drag::none;
                    startDrag (studio, *this, "clip:" + juce::String (original.id));
                    break;
                }
                const Tick shift = (Tick) (e.getDistanceFromDragStartX() / ppt);
                const Tick start = nearest (original.start + shift, e.mods.isAltDown());
                const int to = juce::jlimit (0, lanes() - 1, laneAt (std::max (kRuler, e.y)));
                studio.doc.edit (
                    "Move clip",
                    [&] (Project& p)
                    {
                        Clip c;
                        bool found = false;
                        for (auto& l : p.lanes)
                            for (size_t i = 0; i < l.clips.size(); ++i)
                                if (l.clips[i].id == original.id)
                                {
                                    c = l.clips[i];
                                    found = true;
                                    l.clips.erase (l.clips.begin() + (std::ptrdiff_t) i);
                                    break;
                                }
                        if (! found) return;
                        c.start = start;
                        p.lanes[(size_t) to].clips.push_back (c);
                    },
                    "move" + juce::String (original.id));
                break;
            }
            case Drag::right:
            case Drag::left:
            {
                const bool right = drag == Drag::right;
                const Tick least = std::max<Tick> (kStep, e.mods.isAltDown() ? 60 : std::min<Tick> (unit(), kPpq));
                const Tick target = nearest (tickAt (e.x), e.mods.isAltDown());
                studio.doc.edit (
                    "Resize clip",
                    [&] (Project& p)
                    {
                        auto* c = p.clip (original.id);
                        if (c == nullptr) return;
                        if (right)
                            c->length = std::max (least, target - original.start);
                        else
                        {
                            Tick s = std::min (target, original.start + original.length - least);
                            s = std::max (s, original.start - original.offset);
                            s = std::max<Tick> (0, s);
                            c->start = s;
                            c->length = original.length + original.start - s;
                            c->offset = std::max<Tick> (0, original.offset + s - original.start);
                        }
                    },
                    "size" + juce::String (original.id));
                break;
            }
            case Drag::fadeIn:
            case Drag::fadeOut:
            {
                if (e.getDistanceFromDragStart() < 3) break;
                const bool in = drag == Drag::fadeIn;
                const Tick t = e.mods.isAltDown() ? tickAt (e.x) : (Tick) std::llround ((double) tickAt (e.x) / (kStep / 2)) * (kStep / 2);
                studio.doc.edit (
                    in ? "Fade in" : "Fade out",
                    [&] (Project& p)
                    {
                        auto* c = p.clip (original.id);
                        if (c == nullptr) return;
                        if (in)
                            c->fadeIn = juce::jlimit<Tick> (0, c->length - c->fadeOut, t - c->start);
                        else
                            c->fadeOut = juce::jlimit<Tick> (0, c->length - c->fadeIn, c->start + c->length - t);
                    },
                    "fade" + juce::String (original.id));
                break;
            }
            case Drag::point:
            {
                const auto r = rectOf (fromLane, original).reduced (0, 6);
                const float v = juce::jlimit (0.0f, 1.0f, (float) (r.getBottom() - e.y) / (float) r.getHeight());
                const Tick t =
                    std::max<Tick> (0, (e.mods.isAltDown() ? tickAt (e.x) : (Tick) std::llround ((double) tickAt (e.x) / kStep) * kStep) - original.start + original.offset);
                studio.doc.edit (
                    "Automation",
                    [&] (Project& p)
                    {
                        auto* c = p.clip (original.id);
                        if (c == nullptr || point < 0 || point >= (int) c->points.size()) return;
                        const Tick lo = point > 0 ? c->points[(size_t) point - 1].at + 1 : 0,
                                   hi = point + 1 < (int) c->points.size() ? c->points[(size_t) point + 1].at - 1 : c->length;
                        c->points[(size_t) point].value = v;
                        c->points[(size_t) point].at = lo <= hi ? juce::jlimit (lo, hi, t) : c->points[(size_t) point].at;
                    },
                    "point" + juce::String (original.id));
                break;
            }
            case Drag::none: break;
        }
        repaint();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (drag == Drag::ruler && e.getDistanceFromDragStart() < 4) studio.engine.seek ((double) snapped (tickAt (e.x), e.mods.isAltDown()) / kPpq);
        if (drag == Drag::ruler || drag == Drag::overview) setMouseCursor (juce::MouseCursor::NormalCursor);
        if (drag == Drag::comp)
        {
            const Tick a = std::min (compFrom, compTo), b = std::max (compFrom, compTo);
            if (b - a >= kStep / 4 && studio.compTake (original.id, a, b)) studio.toast ("That part of the take is used; the whole take is still kept");
            compLane = -1;
            repaint();
        }
        drag = Drag::none;
        studio.doc.endJoin();
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        auto c = juce::MouseCursor::NormalCursor;
        if (e.x >= kSide && e.y < kRuler)
        {
            if (e.y < kOverview)
                c = juce::MouseCursor::DraggingHandCursor;
            else if (e.y >= kBeatY)
                c = juce::MouseCursor::UpDownLeftRightResizeCursor;
            else if (e.y >= kLoopY && (std::abs (e.x - xOf (studio.doc.get().loopStart)) < 7 || std::abs (e.x - xOf (studio.doc.get().loopEnd)) < 7))
                c = juce::MouseCursor::LeftRightResizeCursor;
        }
        setMouseCursor (c);
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.x >= kSide && e.y < kRuler)
        {
            if (e.y < kOverview || e.y >= kBeatY)
                fitAll();
            else if (e.y < kLoopY)
            {
                if (const Id l = locatorAt (e.x); l != 0)
                    renameLocator (l);
                else
                    addLocator (nearest (tickAt (e.x), e.mods.isAltDown()));
            }
            return;
        }
        const int li = laneAt (e.y);
        if (e.x < kSide || li < 0 || li >= lanes()) return;
        if (auto* c = clipAt (li, e.x)) openClip (studio, shell, c->id);
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (e.mods.isAltDown())
        {
            // taller or shorter rows, round the one under the mouse
            const double at = (double) (e.y - kRuler + scrollY) / laneH;
            setLaneHeight (laneH + (int) std::lround (w.deltaY * 40));
            scrollY = juce::jlimit (0, std::max (0, (lanes() + 1) * laneH - bottom() + kRuler), (int) (at * laneH) - e.y + kRuler);
        }
        else if (e.mods.isCtrlDown())
            zoom (std::exp (w.deltaY * 0.6), e.x);
        else if (e.mods.isShiftDown() || w.deltaX != 0)
            scrollX = std::max<Tick> (0, scrollX - (Tick) ((w.deltaY + w.deltaX) * 300 / ppt));
        else
            scrollY = juce::jlimit (0, std::max (0, (lanes() + 1) * laneH - bottom() + kRuler), scrollY - (int) (w.deltaY * 160));
        repaint();
    }
    void zoom (double f, int x)
    {
        const Tick at = tickAt (x);
        ppt = juce::jlimit (0.0004, 0.8, ppt * f);
        scrollX = std::max<Tick> (0, at - (Tick) ((x - kSide) / ppt));
        if (onGrid) onGrid();
        repaint();
    }
    void fitAll()
    {
        const Tick len = std::max<Tick> (studio.doc.get().songLength(), studio.doc.get().barLength() * 8);
        ppt = juce::jlimit (0.0004, 0.8, (getWidth() - kSide - 30) / (double) len);
        scrollX = 0;
        if (onGrid) onGrid();
        repaint();
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if ((k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) && selected != 0)
        {
            eraseClip (selected);
            return true;
        }
        if (grid.key (k, bar(), ppt))
        {
            gridChanged();
            return true;
        }
        if (k == juce::KeyPress ('l', juce::ModifierKeys::ctrlModifier, 0) && loopSelection()) return true;
        if (k.getTextCharacter() == '[' || k.getTextCharacter() == ']')
        {
            scaleLoop (k.getTextCharacter() == ']');
            return true;
        }
        if (k.getTextCharacter() == '{' || k.getTextCharacter() == '}')
        {
            nudgeLoop (k.getTextCharacter() == '}' ? 1 : -1);
            return true;
        }
        if (k == juce::KeyPress ('d', juce::ModifierKeys::ctrlModifier, 0) && selected != 0)
        {
            duplicate (selected);
            return true;
        }
        return false;
    }
    bool navAction (NavAction a) override
    {
        const Tick unit = this->unit();
        switch (a)
        {
            case NavAction::left:
                if (curTick == 0) return false;
                curTick = std::max<Tick> (0, curTick - unit);
                break;
            case NavAction::right: curTick += unit; break;
            case NavAction::up:
                if (curLane == 0) return false;
                --curLane;
                break;
            case NavAction::down:
                if (curLane + 1 >= lanes()) return false;
                ++curLane;
                break;
            case NavAction::accept:
                if (auto* c = clipAtTick (curLane, curTick))
                    openClip (studio, shell, c->id);
                else
                    place (curLane, curTick);
                break;
            case NavAction::alt:
                if (auto* c = clipAtTick (curLane, curTick)) eraseClip (c->id);
                break;
            case NavAction::menu:
            {
                auto* c = clipAtTick (curLane, curTick);
                if (c != nullptr) selected = c->id;
                clipMenu (c != nullptr ? c->id : 0, curLane, { xOf (curTick), yOf (curLane) + laneH });
                break;
            }
            case NavAction::more: zoom (1.04, xOf (curTick)); break;
            case NavAction::less: zoom (1 / 1.04, xOf (curTick)); break;
            default: return false;
        }
        studio.lane = studio.doc.get().lanes.empty() ? 0 : studio.doc.get().lanes[(size_t) juce::jlimit (0, lanes() - 1, curLane)].id;
        if (xOf (curTick) < kSide) scrollX = curTick;
        if (xOf (curTick + unit) > getWidth()) scrollX = curTick + unit - (Tick) ((getWidth() - kSide) / ppt);
        if (yOf (curLane) < kRuler) scrollY = curLane * laneH;
        if (yOf (curLane) + laneH > bottom()) scrollY = (curLane + 1) * laneH - bottom() + kRuler;
        repaint();
        return true;
    }
    juce::Rectangle<int> navBounds() const override
    {
        if (auto* c = clipAtTick (curLane, curTick))
            return rectOf (curLane, *c).getIntersection (getLocalBounds().withTrimmedLeft (kSide).withTrimmedTop (kRuler).withTrimmedBottom (kTime));
        return { xOf (curTick), yOf (curLane) + 1, std::max (10, (int) ((double) unit() * ppt)), laneH - 2 };
    }
    juce::String navHint() const override { return "A Place / open   X Delete   Y Menu   Right stick Zoom"; }

    bool isInterestedInDragSource (const SourceDetails& d) override { return isDrop (d.description, "file plugin clip slot pattern"); }
    juce::String dropHint (const juce::String& what, juce::Point<int> p) override
    {
        const auto d = readDrop (studio, what);
        const int l = laneAt (p.y);
        const bool on = l >= 0 && l < lanes();
        if (d.plugin || d.kind != DeviceKind::none)
            return d.instrument() ? juce::String ("Add as a new instrument") : on ? "Add to the track of " + studio.doc.get().lanes[(size_t) l].name : juce::String();
        if (! d.any()) return {};
        if (! on || p.x < kSide) return "Put on a new lane";
        return "Put on " + studio.doc.get().lanes[(size_t) l].name + ", bar " + placeName (std::max<Tick> (0, snapped (tickAt (p.x), false)), false);
    }
    void itemDragMove (const SourceDetails& d) override { hover (d.localPosition); }
    void itemDragExit (const SourceDetails&) override { hover ({ -1, -1 }); }
    void itemDropped (const SourceDetails& d) override { dropItem (readDrop (studio, d.description), d.localPosition); }
    bool isInterestedInFileDrag (const juce::StringArray& f) override
    {
        return std::any_of (f.begin(), f.end(), [] (auto& x) { return isDropFile (x); });
    }
    void fileDragMove (const juce::StringArray&, int x, int y) override { hover ({ x, y }); }
    void fileDragExit (const juce::StringArray&) override { hover ({ -1, -1 }); }
    void filesDropped (const juce::StringArray& f, int x, int y) override { drop (f, { x, y }); }

    void tick()
    {
        if (studio.engine.isPlaying())
        {
            const int x = xOf ((Tick) (studio.engine.getBeat() * kPpq));
            if (follow && studio.isSongMode() && (x > getWidth() - 30 || x < kSide)) scrollX = std::max<Tick> (0, (Tick) (studio.engine.getBeat() * kPpq) - (Tick) (60 / ppt));
            repaint();
        }
        else if (lastBeat != studio.engine.getBeat())
            repaint();
        lastBeat = studio.engine.getBeat();
    }

    void setLaneHeight (int h)
    {
        laneH = juce::jlimit (26, 180, h);
        studio.settings.setValue ("laneHeight", laneH);
        repaint();
    }
    // ---- the loop
    bool loopSelection()
    {
        for (auto& l : studio.doc.get().lanes)
            for (auto& c : l.clips)
                if (c.id == selected)
                {
                    setLoop (c.start, c.start + c.length);
                    return true;
                }
        return false;
    }
    void scaleLoop (bool up)
    {
        const auto& p = studio.doc.get();
        const Tick len = juce::jlimit<Tick> (kStep, bar() * 1024, up ? (p.loopEnd - p.loopStart) * 2 : (p.loopEnd - p.loopStart) / 2);
        setLoop (p.loopStart, p.loopStart + len);
    }
    void nudgeLoop (int by)      // by its own length
    {
        const auto& p = studio.doc.get();
        const Tick len = p.loopEnd - p.loopStart, a = std::max<Tick> (0, p.loopStart + len * by);
        setLoop (a, a + len);
    }
    // between the markers round the playhead
    bool loopPart()
    {
        const auto here = (Tick) (studio.engine.getBeat() * kPpq);
        Tick a = 0, b = std::max (studio.doc.get().songLength(), bar());
        for (auto& l : studio.doc.get().locators)
        {
            if (l.at <= here) a = l.at;
            if (l.at > here)
            {
                b = l.at;
                break;
            }
        }
        if (b <= a) return false;
        setLoop (a, b);
        return true;
    }
    Tick placeFrom (const juce::String& text) const      // "5", "5.2" or "5.2.3"
    {
        const auto w = juce::StringArray::fromTokens (text.trim(), ".: ", "");
        Tick t = (std::max (1, w[0].getIntValue()) - 1) * bar();
        if (w.size() > 1) t += (juce::jlimit (1, 64, w[1].getIntValue()) - 1) * kPpq;
        if (w.size() > 2) t += (juce::jlimit (1, 4, w[2].getIntValue()) - 1) * kStep;
        return t;
    }
    void setLoop (Tick a, Tick b)
    {
        studio.doc.edit (
            "Loop",
            [=] (Project& p)
            {
                p.loopStart = std::max<Tick> (0, a);
                p.loopEnd = b;
                p.loop = true;
            },
            "loop");
    }
    void addLocator (Tick at)
    {
        studio.doc.edit ("Add locator",
                         [=] (Project& p)
                         {
                             p.locators.push_back ({ p.newId(), at, juce::String ((int) p.locators.size() + 1) });
                             std::stable_sort (p.locators.begin(), p.locators.end(), [] (auto& a, auto& b) { return a.at < b.at; });
                         });
    }
    // What a place in the song is called: bars, beats and sixteenths.
    juce::String placeName (Tick t, bool full) const
    {
        const Tick b = bar(), beat = t % b / kPpq, six = t % kPpq / kStep;
        auto s = juce::String ((int) (t / b) + 1);
        if (full || beat != 0 || six != 0) s << "." << (int) beat + 1;
        if (full || six != 0) s << "." << (int) six + 1;
        return s;
    }
    double secondsAt (Tick t) const
    {
        // the tempo may be automated: added up beat by beat, and kept until the song changes
        if (timesFor != studio.doc.getRevision())
        {
            timesFor = studio.doc.getRevision();
            times.clear();
            const auto& p = studio.doc.get();
            std::vector<const Clip*> tempo;
            for (auto& l : p.lanes)
                if (! l.mute)
                    for (auto& c : l.clips)
                        if (c.type == ClipType::automation && c.target.kind == Target::Kind::tempo && ! c.mute) tempo.push_back (&c);
            if (! tempo.empty())
            {
                std::sort (tempo.begin(), tempo.end(), [] (auto* a, auto* b) { return a->start < b->start; });
                double bpm = p.bpm, sum = 0;
                const auto beats = std::min<Tick> (40000, p.songLength() / kPpq + 400);
                size_t k = 0;
                for (Tick i = 0; i < beats; ++i)
                {
                    times.push_back (sum);
                    const Tick at = i * kPpq + kPpq / 2;
                    while (k + 1 < tempo.size() && tempo[k + 1]->start <= at) ++k;
                    if (const auto* c = tempo[k]; c->start <= at) bpm = normToBpm (evaluate (c->points, std::min (at, c->start + c->length) - c->start + c->offset));
                    sum += 60 / bpm;
                }
            }
        }
        const double beat = (double) t / kPpq;
        if (times.empty()) return beat * 60 / studio.doc.get().bpm;
        const auto i = std::min (times.size() - 1, (size_t) std::max (0.0, beat));
        const double per = i + 1 < times.size() ? times[i + 1] - times[i] : 60 / studio.doc.get().bpm;
        return times[i] + (beat - (double) i) * per;
    }
    static juce::String clock (double s, bool hundredths)
    {
        const int whole = (int) std::floor (s);
        auto t = juce::String (whole / 60) + ":" + juce::String (whole % 60).paddedLeft ('0', 2);
        if (hundredths) t << "." << juce::String ((int) ((s - whole) * 100)).paddedLeft ('0', 2);
        return t;
    }

private:
    Tick overviewLength() const { return std::max ({ studio.doc.get().songLength() + bar() * 4, bar() * 16, scrollX + (Tick) ((getWidth() - kSide) / ppt) }); }
    double overviewScale() const { return (double) (getWidth() - kSide - 4) / (double) overviewLength(); }
    juce::Rectangle<int> overviewWindow() const
    {
        const double k = overviewScale();
        return { kSide + 2 + (int) ((double) scrollX * k), 1, std::max (8, (int) ((getWidth() - kSide) / ppt * k)), kOverview - 2 };
    }
    void paintTimeline (juce::Graphics& g)
    {
        const auto& p = studio.doc.get();
        const int w = getWidth() - kSide;
        g.setColour (col::themed (0xff070a0e));
        g.fillRect (kSide, 0, w, kRuler);
        g.fillRect (0, 0, kSide, kRuler);
        // ---- the corner: where the playhead is
        g.setColour (col::text);
        g.setFont (uiFont (30, true));
        const auto here = (Tick) (studio.engine.getBeat() * kPpq);
        g.drawFittedText (placeName (here, true), 12, 4, kSide - 20, 34, juce::Justification::centredLeft, 1, 0.7f);
        g.setColour (col::textSoft);
        g.setFont (uiFont (14));
        g.drawText (clock (secondsAt (here), true) + "    " + juce::String (p.beatsPerBar) + "/4", 12, 38, kSide - 20, 18, juce::Justification::centredLeft);
        // what each row is
        g.setFont (uiFont (11, true));
        g.setColour (col::warn);
        g.drawText ("MARKERS", 12, kLocatorY, kSide - 22, kLocators, juce::Justification::centredRight);
        g.setColour (p.loop ? col::greenLight : col::textSoft);
        g.drawText ("LOOP", 12, kLoopY, kSide - 22, kLoopRow, juce::Justification::centredRight);
        g.setColour (col::textSoft);
        g.drawText ("BARS", 12, kBeatY, kSide - 22, kBeats, juce::Justification::centredRight);
        g.setColour (col::greenLight.withAlpha (0.25f));
        for (const int y : { kLocatorY, kLoopY, kBeatY }) g.fillRect (kSide - 60, y, 60, 1);
        {
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (kSide, 0, w, kRuler);
            // ---- the whole song
            g.setColour (col::themed (0xff040608));
            g.fillRect (kSide, 0, w, kOverview);
            const double k = overviewScale();
            const float row = (float) (kOverview - 4) / (float) std::max (1, lanes());
            for (int i = 0; i < lanes(); ++i)
                for (auto& c : p.lanes[(size_t) i].clips)
                {
                    g.setColour (col::themed (p.lanes[(size_t) i].colour).withAlpha (c.mute ? 0.3f : 0.9f));
                    g.fillRect ((float) kSide + 2 + (float) ((double) c.start * k), 2 + (float) i * row, std::max (1.0f, (float) ((double) c.length * k)),
                                std::max (1.0f, row - 0.5f));
                }
            for (size_t i = 0; i < p.locators.size(); ++i)
            {
                // each part of the song in its own colour
                const auto& l = p.locators[i];
                const Tick end = i + 1 < p.locators.size() ? p.locators[i + 1].at : overviewLength();
                g.setColour (markerColour (i).withAlpha (0.16f));
                g.fillRect (kSide + 2 + (int) ((double) l.at * k), 0, (int) ((double) (end - l.at) * k), kOverview);
                g.setColour (markerColour (i));
                g.fillRect (kSide + 2 + (int) ((double) l.at * k), 0, 2, kOverview);
            }
            if (p.loop)
            {
                g.setColour (col::greenLight);
                g.fillRect (kSide + 2 + (int) ((double) p.loopStart * k), kOverview - 3, std::max (2, (int) ((double) (p.loopEnd - p.loopStart) * k)), 3);
            }
            g.setColour (col::white);
            g.fillRect (kSide + 2 + (int) (studio.engine.getBeat() * kPpq * k), 0, 1, kOverview);
            const auto window = overviewWindow();
            g.setColour (col::white.withAlpha (0.10f));
            g.fillRect (window);
            g.setColour (col::greenLight);
            g.drawRect (window, 1);
            // ---- locators, over the row for scrubbing
            g.setColour (col::themed (0xff0d131a));
            g.fillRect (kSide, kLocatorY, w, kLocators);
            for (size_t i = 0; i < p.locators.size(); ++i)
            {
                // a numbered flag, as long as its name, cut short by the next
                const auto& l = p.locators[i];
                const int x = xOf (l.at);
                const int next = i + 1 < p.locators.size() ? xOf (p.locators[i + 1].at) : getWidth() + 400;
                if (next < kSide || x > getWidth()) continue;
                const auto number = juce::String ((int) i + 1);
                const auto name = l.name == number ? juce::String() : l.name;
                g.setFont (uiFont (13, true));
                const int wide = juce::jlimit (22, 220, 26 + (name.isEmpty() ? 0 : juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), name) + 12));
                const auto r = juce::Rectangle<int> (x, kLocatorY + 2, std::min (wide, std::max (22, next - x - 2)), kLocators - 4);
                const auto colour = l.id == dragLocator ? col::white : markerColour (i);
                g.setColour (colour.withAlpha (0.22f));
                g.fillPath (cutCorners (r.toFloat(), 7));
                g.setColour (colour);
                g.strokePath (cutCorners (r.toFloat().reduced (0.5f), 7), juce::PathStrokeType (1));
                g.fillRect (r.withWidth (20));
                g.setColour (col::themed (0xff070a0e));
                g.drawText (number, r.withWidth (20), juce::Justification::centred);
                g.setColour (col::white);
                if (r.getWidth() > 34) g.drawFittedText (name, r.withTrimmedLeft (26).withTrimmedRight (4), juce::Justification::centredLeft, 1, 0.8f);
                g.setColour (colour);
                g.fillRect (x, kLocatorY, 2, kRuler - kLocatorY);
            }
            // ---- the loop
            g.setColour (col::themed (0xff06090c));
            g.fillRect (kSide, kLoopY, w, kLoopRow);
            if (p.loopEnd > p.loopStart)
            {
                const auto r = juce::Rectangle<int> (xOf (p.loopStart), kLoopY + 2, std::max (4, (int) ((double) (p.loopEnd - p.loopStart) * ppt)), kLoopRow - 4);
                const auto edge = p.loop ? col::greenLight : col::silverDark;
                g.setColour (edge.withAlpha (p.loop ? 0.28f : 0.12f));
                g.fillRect (r);
                g.setColour (edge);
                g.drawRect (r, 1);
                // handles wide enough to take hold of, with an arrow on each
                for (const bool left : { true, false })
                {
                    const auto h = left ? r.withWidth (std::min (9, r.getWidth() / 2)) : r.withLeft (r.getRight() - std::min (9, r.getWidth() / 2));
                    g.setColour (edge);
                    g.fillRect (h);
                    g.setColour (col::themed (0xff070a0e));
                    juce::Path t;
                    const auto c = h.toFloat().reduced (2, 5);
                    if (left)
                        t.addTriangle (c.getRight(), c.getY(), c.getRight(), c.getBottom(), c.getX(), c.getCentreY());
                    else
                        t.addTriangle (c.getX(), c.getY(), c.getX(), c.getBottom(), c.getRight(), c.getCentreY());
                    g.fillPath (t);
                }
                // what it says stays in sight while any of it is
                const auto seen = r.getIntersection ({ kSide, 0, w, kRuler }).reduced (14, 0);
                g.setFont (uiFont (13, true));
                g.setColour (p.loop ? col::white : col::textSoft);
                const auto bars = juce::String ((double) (p.loopEnd - p.loopStart) / (double) bar(), 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
                const auto much = placeName (p.loopStart, false) + " to " + placeName (p.loopEnd, false) + "   " + bars + (bars == "1" ? " bar" : " bars");
                if (seen.getWidth() > 130)
                    g.drawFittedText (much, seen, juce::Justification::centred, 1, 0.8f);
                else if (seen.getWidth() > 20)
                    g.drawFittedText (bars, seen, juce::Justification::centred, 1, 0.7f);
                g.setFont (uiFont (10, true));
                g.setColour (col::bad);
                if (p.punchIn && xOf (p.loopStart) >= kSide) g.drawText ("IN", xOf (p.loopStart) - 18, kLoopY, 16, kLoopRow, juce::Justification::centredRight);
                if (p.punchOut) g.drawText ("OUT", xOf (p.loopEnd) + 3, kLoopY, 26, kLoopRow, juce::Justification::centredLeft);
            }
            // ---- beats: as many names as there is room for
            g.setColour (col::themed (0xff10161e));
            g.fillRect (kSide, kBeatY, w, kBeats);
            const Tick b = bar();
            const Tick steps[] = { b * 64, b * 32, b * 16, b * 8, b * 4, b * 2, b, kPpq, kStep };
            Tick name = steps[0];
            for (const Tick s : steps)
                if ((double) s * ppt >= (s < kPpq ? 62 : s < b ? 50 : 44)) name = s;
            // every other bar a shade lighter, so that they can be counted
            if ((double) b * ppt > 10)
                for (Tick t = scrollX / (b * 2) * (b * 2); xOf (t) < getWidth(); t += b * 2)
                {
                    g.setColour (col::white.withAlpha (0.035f));
                    g.fillRect (xOf (t), kBeatY, (int) ((double) b * ppt), kBeats);
                }
            for (Tick t = scrollX / name * name; xOf (t) < getWidth(); t += name)
            {
                const bool big = t % b == 0, four = t % (b * 4) == 0;
                g.setColour (four ? col::greenLight : big ? col::white : col::textSoft);
                g.fillRect (xOf (t), kBeatY + (big ? 2 : 16), four ? 2 : 1, kBeats);
                g.setFont (uiFont (four ? 20.0f : big ? 17.0f : 13.0f, big));
                g.drawText (placeName (t, false), xOf (t) + 5, kBeatY + 1, 80, 22, juce::Justification::centredLeft);
            }
            grid.lines (scrollX, tickAt (getWidth()), b, ppt,
                        [&] (Tick t, int strength)
                        {
                            const int tall[] = { 5, 8, 12, 14 };
                            g.setColour (strength > 1 ? col::greenLight.withAlpha (0.8f) : col::white.withAlpha (strength == 1 ? 0.5f : 0.28f));
                            g.fillRect (xOf (t), kRuler - tall[strength], 1, tall[strength]);
                        });
        }
        g.setColour (col::greenLight.withAlpha (0.5f));
        g.fillRect (0, kRuler - 1, getWidth(), 1);
        // ---- minutes and seconds
        g.setColour (col::themed (0xff070a0e));
        g.fillRect (0, bottom(), getWidth(), kTime);
        juce::Graphics::ScopedSaveState save (g);
        g.setColour (col::textSoft);
        g.setFont (uiFont (14));
        g.drawText ("Grid " + grid.name (bar(), ppt), 12, bottom(), kSide - 16, kTime, juce::Justification::centredLeft);
        g.reduceClipRegion (kSide, bottom(), w, kTime);
        const double from = secondsAt (scrollX), span = std::max (0.01, secondsAt (tickAt (getWidth())) - from), perPixel = span / std::max (1, w);
        const double nice[] = { 0.1, 0.25, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 1200, 3600 };
        double every = 3600;
        for (int i = 14; i >= 0; --i)
            if (nice[i] / perPixel >= 74) every = nice[i];
        // the tempo may move, so places are found by walking along
        double nextTime = std::ceil (from / every - 1e-6) * every;
        for (int x = kSide; x < getWidth(); x += 1)
            if (secondsAt (tickAt (x)) >= nextTime)
            {
                g.fillRect (x, bottom(), 1, 8);
                g.drawText (clock (nextTime, every < 1), x + 4, bottom(), 60, kTime, juce::Justification::centredLeft);
                while (nextTime <= secondsAt (tickAt (x))) nextTime += every;
            }
    }
    void timelineDown (const juce::MouseEvent& e)
    {
        const auto& p = studio.doc.get();
        if (e.mods.isRightButtonDown() && (e.y < kLoopY || e.y >= kBeatY))
        {
            timelineMenu (e);
            return;
        }
        if (e.y < kOverview)
        {
            drag = Drag::overview;
            if (! overviewWindow().contains (e.getPosition()))
            {
                // the view jumps to where it was clicked
                const auto shown = (Tick) ((getWidth() - kSide) / ppt);
                scrollX = std::max<Tick> (0, (Tick) ((e.x - kSide - 2) / overviewScale()) - shown / 2);
            }
            grabbedScroll = scrollX;
            grabbedPpt = ppt;
            overviewDrag (e);
        }
        else if (e.y < kLoopY)
        {
            if (const Id l = locatorAt (e.x); l != 0)
            {
                dragLocator = l;
                drag = Drag::locator;
                for (auto& x : p.locators)
                    if (x.id == l) studio.engine.seek ((double) x.at / kPpq);
            }
            else
            {
                drag = Drag::seek;
                studio.engine.seek ((double) snapped (tickAt (e.x), e.mods.isAltDown()) / kPpq);
            }
        }
        else if (e.y < kBeatY)
        {
            const int a = xOf (p.loopStart), b = xOf (p.loopEnd);
            if (! e.mods.isRightButtonDown() && e.x >= a - 6 && e.x <= a + 10)
                drag = Drag::loopStart;
            else if (! e.mods.isRightButtonDown() && e.x >= b - 10 && e.x <= b + 6)
                drag = Drag::loopEnd;
            else if (! e.mods.isRightButtonDown() && ! e.mods.isShiftDown() && e.x > a && e.x < b)
            {
                drag = Drag::loopMove;
                loopAt = { p.loopStart, p.loopEnd };
            }
            else
            {
                drag = Drag::loopNew;
                anchor = snapped (tickAt (e.x), false);
            }
        }
        else if (e.mods.isShiftDown())
        {
            drag = Drag::loopNew;
            anchor = snapped (tickAt (e.x), false);
        }
        else
        {
            // along it scrolls, up and down it zooms round where it was taken
            drag = Drag::ruler;
            grabbedScroll = tickAt (e.x);
            grabbedPpt = ppt;
        }
        repaint();
    }
    void rulerDrag (const juce::MouseEvent& e)
    {
        if (e.getDistanceFromDragStart() < 4) return;
        ppt = juce::jlimit (0.0004, 0.8, grabbedPpt * std::exp (e.getDistanceFromDragStartY() * 0.012));
        scrollX = std::max<Tick> (0, grabbedScroll - (Tick) ((e.x - kSide) / ppt));
        if (onGrid) onGrid();
    }
    void overviewDrag (const juce::MouseEvent& e)
    {
        const double k = overviewScale();
        const auto middle = (double) grabbedScroll + (getWidth() - kSide) / grabbedPpt / 2 + e.getDistanceFromDragStartX() / k;
        ppt = juce::jlimit (0.0004, 0.8, grabbedPpt * std::exp (e.getDistanceFromDragStartY() * 0.012));
        scrollX = std::max<Tick> (0, (Tick) (middle - (getWidth() - kSide) / ppt / 2));
        if (onGrid) onGrid();
        repaint();
    }
    static juce::Colour markerColour (size_t i)
    {
        static const juce::uint32 c[] = { 0xffffb000, 0xffff2e97, 0xff00d9ff, 0xff9dff00, 0xffb14cff, 0xffff6a00 };
        return col::themed (c[i % 6]);
    }
    Id locatorAt (int x) const
    {
        for (auto& l : studio.doc.get().locators)
            if (const int lx = xOf (l.at); x >= lx - 3 && x < lx + 22) return l.id;
        return 0;
    }
    void moveLocator (Id id, Tick to)
    {
        studio.doc.edit (
            "Move locator",
            [=] (Project& p)
            {
                for (auto& l : p.locators)
                    if (l.id == id) l.at = to;
                std::stable_sort (p.locators.begin(), p.locators.end(), [] (auto& a, auto& b) { return a.at < b.at; });
            },
            "locator" + juce::String (id));
    }
    void renameLocator (Id id)
    {
        juce::String now;
        for (auto& l : studio.doc.get().locators)
            if (l.id == id) now = l.name;
        shell.askText ("Locator name", now,
                       [this, id] (juce::String s)
                       {
                           studio.doc.edit ("Rename locator",
                                            [=] (Project& p)
                                            {
                                                for (auto& l : p.locators)
                                                    if (l.id == id) l.name = s;
                                            });
                       });
    }
    void timelineMenu (const juce::MouseEvent& e) { timelineMenu (e.x, e.y >= kLocatorY && e.y < kLoopY ? locatorAt (e.x) : 0, e.getPosition()); }
    void timelineMenu (int x, Id locator, juce::Point<int> where)
    {
        const Tick at = nearest (tickAt (x), false);
        const auto& p = studio.doc.get();
        juce::PopupMenu m, sig;
        if (locator != 0)
        {
            m.addItem (1, "Rename locator...");
            m.addItem (2, "Delete locator");
            m.addItem (3, "Loop from here to the next locator");
            m.addSeparator();
        }
        m.addItem (4, "Add locator at " + placeName (at, false));
        m.addItem (5, "Show the whole song");
        for (int i = 2; i <= 9; ++i) sig.addItem (20 + i, juce::String (i) + "/4", true, p.beatsPerBar == i);
        m.addSubMenu ("Time signature", sig);
        m.addSeparator();
        grid.addTo (m, 100);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (where.x, where.y, 1, 1))).withDeletionCheck (*this),
                         [this, locator, at] (int r)
                         {
                             if (gridChoice (r)) return;
                             if (r == 1) renameLocator (locator);
                             if (r == 2)
                                 studio.doc.edit ("Delete locator", [locator] (Project& q) { std::erase_if (q.locators, [locator] (auto& l) { return l.id == locator; }); });
                             if (r == 3)
                             {
                                 Tick a = -1, b = studio.doc.get().songLength();
                                 for (auto& l : studio.doc.get().locators)
                                 {
                                     if (a >= 0 && l.at > a)
                                     {
                                         b = l.at;
                                         break;
                                     }
                                     if (l.id == locator) a = l.at;
                                 }
                                 if (a >= 0 && b > a) setLoop (a, b);
                             }
                             if (r == 4) addLocator (at);
                             if (r == 5) fitAll();
                             if (r >= 22 && r <= 29) studio.doc.edit ("Time signature", [r] (Project& q) { q.beatsPerBar = r - 20; });
                         });
    }

public:
    bool gridChoice (int r)
    {
        if (r == 100 + Grid::kCustomId)
        {
            shell.askText ("How many grid lines to a bar?", juce::String (grid.divisions),
                           [this] (juce::String s)
                           {
                               if (const int n = s.getIntValue(); n >= 1 && n <= 256)
                               {
                                   grid.kind = Grid::Kind::custom;
                                   grid.divisions = n;
                                   grid.snapping = true;
                                   gridChanged();
                               }
                           });
            return true;
        }
        if (! grid.choose (r, 100)) return false;
        gridChanged();
        return true;
    }

private:
    mutable std::vector<double> times;
    mutable juce::uint64 timesFor = 0;
    Tick grabbedScroll = 0;
    double grabbedPpt = 0.02;
    Id dragLocator = 0;
    std::pair<Tick, Tick> loopAt;
    enum class Drag
    {
        none,
        seek,
        loopStart,
        loopEnd,
        loopNew,
        move,
        left,
        right,
        erase,
        point,
        fadeIn,
        fadeOut,
        overview,
        ruler,
        locator,
        loopMove,
        comp
    };
    Tick compFrom = 0, compTo = 0;
    int compLane = -1;
    const Clip* clipAt (int li, int x) const
    {
        const auto& l = studio.doc.get().lanes[(size_t) li];
        for (int i = (int) l.clips.size(); --i >= 0;)
        {
            const auto r = rectOf (li, l.clips[(size_t) i]);
            if (x >= r.getX() && x < r.getRight()) return &l.clips[(size_t) i];
        }
        return nullptr;
    }
    const Clip* clipAtTick (int li, Tick t) const
    {
        if (li < 0 || li >= lanes()) return nullptr;
        for (auto& c : studio.doc.get().lanes[(size_t) li].clips)
            if (c.start <= t && c.start + c.length > t) return &c;
        return nullptr;
    }
    int pointAt (const Clip& c, int li, juce::Point<int> p) const
    {
        const auto r = rectOf (li, c).reduced (0, 6);
        for (size_t i = 0; i < c.points.size(); ++i)
        {
            const juce::Point<double> q (xOf (c.start + c.points[i].at - c.offset), r.getBottom() - c.points[i].value * (float) r.getHeight());
            if (q.getDistanceFrom (p.toDouble()) < 9) return (int) i;
        }
        return -1;
    }
    int addPoint (const Clip& c, int li, juce::Point<int> pos)
    {
        const auto r = rectOf (li, c).reduced (0, 6);
        const Tick t = std::max<Tick> (0, tickAt (pos.x) - c.start + c.offset);
        const float v = juce::jlimit (0.0f, 1.0f, (float) (r.getBottom() - pos.y) / (float) r.getHeight());
        int index = 0;
        const Id id = c.id;
        studio.doc.edit ("Automation point",
                         [&] (Project& p)
                         {
                             auto* x = p.clip (id);
                             if (x == nullptr) return;
                             auto it = std::upper_bound (x->points.begin(), x->points.end(), t, [] (Tick a, const Point& b) { return a < b.at; });
                             index = (int) (it - x->points.begin());
                             x->points.insert (it, { t, v, 0 });
                         });
        return index;
    }
    void removePoint (const Clip& c, int k)
    {
        if (c.points.size() < 2) return;
        const Id id = c.id;
        studio.doc.edit ("Remove point",
                         [=] (Project& p)
                         {
                             if (auto* x = p.clip (id)) x->points.erase (x->points.begin() + k);
                         });
    }
    void place (int li, Tick at)
    {
        if (li < 0 || li >= lanes() || studio.pattern == 0) return;
        Id made = 0;
        studio.doc.edit ("Place pattern",
                         [&] (Project& p)
                         {
                             auto c = p.makePatternClip (studio.pattern, at);
                             made = c.id;
                             p.lanes[(size_t) li].clips.push_back (c);
                         });
        selected = made;
        repaint();
    }
    void eraseClip (Id id)
    {
        studio.doc.edit ("Delete clip",
                         [id] (Project& p)
                         {
                             for (auto& l : p.lanes) std::erase_if (l.clips, [id] (auto& c) { return c.id == id; });
                         });
        if (selected == id) selected = 0;
        repaint();
    }
    void split (Id id, Tick at)
    {
        studio.doc.edit ("Split clip",
                         [=] (Project& p)
                         {
                             for (auto& l : p.lanes)
                                 for (size_t i = 0; i < l.clips.size(); ++i)
                                     if (l.clips[i].id == id && at > l.clips[i].start && at < l.clips[i].start + l.clips[i].length)
                                     {
                                         Clip right = l.clips[i];
                                         right.id = p.newId();
                                         right.offset += at - right.start;
                                         right.length -= at - right.start;
                                         right.start = at;
                                         right.fadeIn = 0;
                                         l.clips[i].fadeOut = 0;
                                         l.clips[i].length = at - l.clips[i].start;
                                         l.clips.push_back (right);
                                         return;
                                     }
                         });
        repaint();
    }
    // The clip on top starts earlier, or the one below lasts longer, until they overlap; the fade-in of the one on top is the crossfade.
    void crossfade (Id below, Id top)
    {
        studio.doc.edit ("Crossfade",
                         [=] (Project& p)
                         {
                             auto *a = p.clip (below), *b = p.clip (top);
                             if (a == nullptr || b == nullptr) return;
                             Tick overlap = a->start + a->length - b->start;
                             if (overlap < kPpq / 16)
                             {
                                 const Tick more = std::min ({ kPpq / 2, b->length / 2, a->length / 2 });
                                 a->length += more;
                                 overlap += more;
                             }
                             b->fadeIn = juce::jlimit<Tick> (0, b->length - b->fadeOut, overlap);
                             a->fadeOut = 0;
                         });
        repaint();
    }
    void duplicate (Id id)
    {
        Id made = 0;
        studio.doc.edit ("Duplicate clip",
                         [&] (Project& p)
                         {
                             for (auto& l : p.lanes)
                                 for (auto& c : l.clips)
                                     if (c.id == id)
                                     {
                                         Clip n = c;
                                         n.id = p.newId();
                                         n.start += c.length;
                                         made = n.id;
                                         l.clips.push_back (n);
                                         return;
                                     }
                         });
        selected = made;
        repaint();
    }
    void hover (juce::Point<int> p)
    {
        dropLane = p.x >= kSide && laneAt (p.y) < lanes() ? laneAt (p.y) : -1;
        dropAt = snapped (tickAt (p.x), false);
        repaint();
    }
    void drop (const juce::StringArray& files, juce::Point<int> p)
    {
        const auto d = droppedFiles (studio, files);
        dropItem (d, p);
    }
    void dropItem (const Dropped& d, juce::Point<int> p)
    {
        hover (p);
        if (d.plugin || d.kind != DeviceKind::none)
        {
            const int l = laneAt (p.y);
            if (d.instrument())
                dropOnChannel (studio, d, 0);
            else if (l >= 0 && l < lanes())
                dropOnTrack (studio, d, studio.doc.get().lanes[(size_t) l].track);
        }
        if (! d.any() || d.plugin || d.kind != DeviceKind::none)
        {
            hover ({ -1, -1 });
            return;
        }
        // under the last lane, or on the names: a lane of its own
        if (dropLane < 0 || dropLane >= lanes())
            studio.doc.edit ("New lane", [&] (Project& pr) { pr.addLane (d.files.isEmpty() ? juce::String ("Lane") : juce::File (d.files[0]).getFileNameWithoutExtension()); });
        const Id to = dropLane >= 0 && dropLane < lanes() ? studio.doc.get().lanes[(size_t) dropLane].id : studio.doc.get().lanes.back().id;
        const Tick at = p.x >= kSide ? dropAt : playheadBar (studio);
        dropOnLane (studio, d, to, at);
        dropLane = -1;
        repaint();
    }
    void headClick (int li, const juce::MouseEvent& e)
    {
        if (li == lanes())
        {
            studio.doc.edit ("Add lane", [] (Project& p) { p.addLane ("Lane " + juce::String ((int) p.lanes.size() + 1)); });
            return;
        }
        if (li < 0 || li > lanes()) return;
        const Id id = studio.doc.get().lanes[(size_t) li].id;
        studio.lane = id;
        const auto local = e.y - yOf (li);
        if (! e.mods.isRightButtonDown() && local > laneH / 2 && e.x >= 12 && e.x < 12 + 78)
        {
            const int k = (e.x - 12) / 26;
            if (k == 2)
                studio.armLane (id);
            else
                studio.doc.edit (k == 0 ? "Mute lane" : "Solo lane",
                                 [=] (Project& p)
                                 {
                                     auto* l = p.lane (id);
                                     (k == 0 ? l->mute : l->solo) = ! (k == 0 ? l->mute : l->solo);
                                 });
        }
        else if (e.mods.isRightButtonDown() || (local > laneH / 2 && e.x > 90))
            laneMenu (id);
        repaint();
    }
    void laneMenu (Id id)
    {
        juce::PopupMenu m, tracks;
        for (auto& t : studio.doc.get().tracks) tracks.addItem (1000 + (int) t.id, t.name, true, studio.doc.get().lane (id)->track == t.id);
        m.addSubMenu ("Send audio to", tracks);
        m.addItem (1, "Rename...");
        m.addItem (2, "Clear playlist clips");
        m.addItem (3, "Delete lane", lanes() > 1);
        m.addSeparator();
        addEffectsMenu (m, studio, shell, studio.doc.get().lane (id)->track, *this);
        addFreezeMenu (m, studio, studio.doc.get().lane (id)->track, 60);
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this),
                         [this, id] (int r)
                         {
                             if (const auto* l0 = studio.doc.get().lane (id); l0 != nullptr && chooseFreeze (studio, shell, l0->track, r, 60)) return;
                             if (r >= 1000) studio.doc.edit ("Route lane", [=] (Project& p) { p.lane (id)->track = (Id) (r - 1000); });
                             if (r == 1 && studio.doc.get().lane (id) != nullptr)
                                 shell.askText ("Lane name", studio.doc.get().lane (id)->name,
                                                [=, this] (juce::String s)
                                                {
                                                    studio.doc.edit ("Rename lane",
                                                                     [=] (Project& p)
                                                                     {
                                                                         if (auto* l = p.lane (id)) l->name = s;
                                                                     });
                                                });
                             if (r == 2) studio.doc.edit ("Clear lane", [=] (Project& p) { p.lane (id)->clips.clear(); });
                             if (r == 3) studio.doc.edit ("Delete lane", [=] (Project& p) { std::erase_if (p.lanes, [id] (auto& l) { return l.id == id; }); });
                         });
    }
    // Every pattern clip that sounds while this one does, as one pattern on its lane; the others are muted, not lost.
    void combineAt (Id id)
    {
        const auto* c = studio.doc.get().clip (id);
        if (c == nullptr || c->type != ClipType::pattern) return;
        const Tick from = c->start, to = c->start + c->length;
        std::vector<Layer> layers;
        std::vector<Id> used;
        for (auto& l : studio.doc.get().lanes)
            for (auto& x : l.clips)
                if (x.type == ClipType::pattern && ! x.mute && x.start < to && x.start + x.length > from)
                {
                    const Tick a = std::max (from, x.start), b = std::min (to, x.start + x.length);
                    layers.push_back ({ x.pattern, x.offset + (a - x.start), a, b - a });
                    used.push_back (x.id);
                }
        if (layers.size() < 2)
        {
            studio.toast ("Nothing else plays at the same time");
            return;
        }
        Id made = 0;
        studio.doc.edit ("Combine clips",
                         [&] (Project& p)
                         {
                             const auto pid = combinePatterns (p, layers, "Combined");
                             for (auto& l : p.lanes)
                                 for (auto& x : l.clips)
                                     if (std::find (used.begin(), used.end(), x.id) != used.end()) x.mute = true;
                             for (auto& l : p.lanes)
                                 for (auto& x : l.clips)
                                     if (x.id == id)
                                     {
                                         auto n = p.makePatternClip (pid, from);
                                         n.length = to - from;
                                         made = n.id;
                                         l.clips.push_back (n);
                                         return;
                                     }
                         });
        selected = made;
        studio.toast (juce::String ((int) layers.size()) + " clips are one now; the ones they came from are muted");
    }
    void clipMenu (Id id, int li, juce::Point<int> at)
    {
        juce::PopupMenu m;
        const auto* c = studio.doc.get().clip (id);
        m.addItem (1, "Open", c != nullptr && c->type != ClipType::automation);
        m.addItem (12, "Audio to notes", c != nullptr && c->type == ClipType::audio && ! studio.isListening());
        if (c != nullptr && c->type == ClipType::audio) addSendTo (m, studio);
        m.addItem (17, "Combine with what plays with it", c != nullptr && c->type == ClipType::pattern);
        m.addItem (18, "Save as a MIDI file...", c != nullptr && c->type == ClipType::pattern);
        m.addItem (15, "Bounce to audio", c != nullptr && c->type != ClipType::automation);
        m.addItem (16, "Bounce to a new sampler", c != nullptr && c->type != ClipType::automation);
        m.addItem (13, "Keep its groove", c != nullptr && c->type != ClipType::automation);
        m.addItem (2, "Duplicate", c != nullptr);
        m.addItem (3, "Delete", c != nullptr);
        m.addItem (4, c != nullptr && c->mute ? "Unmute" : "Mute", c != nullptr);
        m.addItem (5, "Copy to the session", c != nullptr && c->type != ClipType::automation);
        const bool audio = c != nullptr && c->type == ClipType::audio;
        const Clip* before = nullptr;
        if (audio)
            for (auto& x : studio.doc.get().lanes[(size_t) li].clips)
                if (x.type == ClipType::audio && x.id != id && x.start < c->start && x.start + x.length >= c->start && (before == nullptr || x.start > before->start)) before = &x;
        m.addItem (8, "Crossfade with the clip before", before != nullptr);
        m.addItem (9, "Short fades at both ends", audio);
        m.addItem (10, "Remove fades", audio && (c->fadeIn > 0 || c->fadeOut > 0));
        m.addSeparator();
        juce::PopupMenu gridMenu;
        grid.addTo (gridMenu, 100);
        m.addSubMenu ("Grid", gridMenu);
        m.addItem (11, "Add locator here");
        m.addItem (6, "Automate the tempo here");
        m.addItem (7, "Automate the last touched control" + (studio.lastTouch.param >= 0 ? " (" + studio.lastTouch.name + ")" : juce::String()), studio.lastTouch.param >= 0);
        const Id lane = studio.doc.get().lanes[(size_t) li].id, beforeId = before != nullptr ? before->id : 0;
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (at.x, at.y, 1, 1))).withDeletionCheck (*this),
                         [this, id, lane, beforeId, place = nearest (tickAt (at.x), false)] (int r)
                         {
                             if (gridChoice (r)) return;
                             if (const auto* x = studio.doc.get().clip (id); x != nullptr && x->type == ClipType::audio && sendTo (studio, shell, juce::File (x->audio.file), r))
                                 return;
                             switch (r)
                             {
                                 case 11: addLocator (place); break;
                                 case 12: studio.toNotes (id, Listen::automatic); break;
                                 case 14:
                                     if (auto* x = studio.doc.get().clip (id))
                                     {
                                         studio.workFile = x->audio.file;
                                         shell.showPage ("Sampler");
                                     }
                                     break;
                                 case 15: bounceClip (studio, shell, id, false); break;
                                 case 17: combineAt (id); break;
                                 case 18:
                                     if (const auto* x = studio.doc.get().clip (id); x != nullptr)
                                         if (const auto f = midiOf (studio, x->pattern); f.existsAsFile()) f.revealToUser();
                                     break;
                                 case 16: bounceClip (studio, shell, id, true); break;
                                 case 13: studio.keepGroove (studio.grooveFromClip (id)); break;
                                 case 8: crossfade (beforeId, id); break;
                                 case 9:
                                 case 10:
                                     studio.doc.edit (r == 9 ? "Short fades" : "Remove fades",
                                                      [=] (Project& p)
                                                      {
                                                          if (auto* x = p.clip (id)) x->fadeIn = x->fadeOut = r == 10 ? 0 : std::min<Tick> (x->length / 4, kPpq / 8);
                                                      });
                                     break;
                                 case 1: openClip (studio, shell, id); break;
                                 case 2: duplicate (id); break;
                                 case 3: eraseClip (id); break;
                                 case 4:
                                     studio.doc.edit ("Mute clip",
                                                      [=] (Project& p)
                                                      {
                                                          if (auto* x = p.clip (id)) x->mute = ! x->mute;
                                                      });
                                     break;
                                 case 5:
                                     studio.doc.edit ("Copy to session",
                                                      [=] (Project& p)
                                                      {
                                                          auto* l = p.lane (lane);
                                                          auto* x = p.clip (id);
                                                          if (l == nullptr || x == nullptr) return;
                                                          Clip copy = *x;
                                                          copy.id = p.newId();
                                                          copy.start = 0;
                                                          for (auto& s : l->slots)
                                                              if (! s)
                                                              {
                                                                  s = copy;
                                                                  return;
                                                              }
                                                      });
                                     break;
                                 case 6: studio.automate ({ Target::Kind::tempo, 0, 0 }); break;
                                 case 7: studio.automate ({ Target::Kind::device, studio.lastTouch.device, studio.lastTouch.param }); break;
                                 default: break;
                             }
                         });
    }
    Studio& studio;
    Shell& shell;
    Drag drag = Drag::none;
    Clip original;
    int fromLane = 0, point = -1, curLane = 0, dropLane = -1;
    Tick anchor = 0, curTick = 0, dropAt = 0;
    double lastBeat = -1;
};

// The loop, in numbers, with everything that can be done to it.
class LoopBar final : public juce::Component
{
public:
    LoopBar (Studio& s, Shell& sh, PlaylistView& v) : studio (s), shell (sh), view (v)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &on, &from, &to, &half, &twice, &back, &forth, &clip, &part, &in, &out, &marker }) addAndMakeVisible (c);
        on.setClickingTogglesState (true);
        on.setColour (juce::TextButton::buttonOnColourId, col::green);
        on.setTooltip ("Go round between the loop's two ends (Ctrl+L)");
        on.onClick = [this] { studio.doc.edit ("Loop", [x = on.getToggleState()] (Project& p) { p.loop = x; }); };
        from.setTooltip ("Where the loop starts. Click to type it: bar, or bar.beat");
        to.setTooltip ("Where the loop ends. Click to type it: bar, or bar.beat");
        from.onClick = [this]
        {
            shell.askText ("Loop starts at bar.beat", view.placeName (studio.doc.get().loopStart, false),
                           [this] (juce::String t)
                           {
                               const auto& p = studio.doc.get();
                               const Tick a = view.placeFrom (t);
                               view.setLoop (a, std::max (p.loopEnd, a + kPpq));
                           });
        };
        to.onClick = [this]
        {
            shell.askText ("Loop ends at bar.beat", view.placeName (studio.doc.get().loopEnd, false),
                           [this] (juce::String t)
                           {
                               const auto& p = studio.doc.get();
                               view.setLoop (p.loopStart, std::max (p.loopStart + kPpq, view.placeFrom (t)));
                           });
        };
        half.setTooltip ("Half as long ([)");
        twice.setTooltip ("Twice as long (])");
        back.setTooltip ("Back by its own length (Shift+[)");
        forth.setTooltip ("On by its own length (Shift+])");
        half.onClick = [this] { view.scaleLoop (false); };
        twice.onClick = [this] { view.scaleLoop (true); };
        back.onClick = [this] { view.nudgeLoop (-1); };
        forth.onClick = [this] { view.nudgeLoop (1); };
        clip.setTooltip ("Loop the selected clip");
        clip.onClick = [this]
        {
            if (! view.loopSelection()) studio.toast ("Select a clip first");
        };
        part.setTooltip ("Loop the part between the markers round the playhead");
        part.onClick = [this] { view.loopPart(); };
        in.setClickingTogglesState (true);
        out.setClickingTogglesState (true);
        in.setColour (juce::TextButton::buttonOnColourId, col::bad);
        out.setColour (juce::TextButton::buttonOnColourId, col::bad);
        in.setTooltip ("Punch in: what is recorded on a lane begins where the loop starts");
        out.setTooltip ("Punch out: what is recorded on a lane ends where the loop does");
        in.onClick = [this] { studio.doc.edit ("Punch in", [x = in.getToggleState()] (Project& p) { p.punchIn = x; }); };
        out.onClick = [this] { studio.doc.edit ("Punch out", [x = out.getToggleState()] (Project& p) { p.punchOut = x; }); };
        marker.setTooltip ("Adds a marker at the playhead");
        marker.onClick = [this] { view.addLocator ((Tick) (std::round (studio.engine.getBeat() * 4) * kStep)); };
    }
    void show()
    {
        const auto& p = studio.doc.get();
        on.setToggleState (p.loop, juce::dontSendNotification);
        in.setToggleState (p.punchIn, juce::dontSendNotification);
        out.setToggleState (p.punchOut, juce::dontSendNotification);
        from.setButtonText (view.placeName (p.loopStart, false));
        to.setButtonText (view.placeName (p.loopEnd, false));
        repaint();
    }
    void resized() override
    {
        fitRow (getLocalBounds(),
                { { &on, 70 }, { &from, 64 }, { nullptr, 14 }, { &to, 64 }, { &half, 38 }, { &twice, 38 }, { &back, 34 }, { &forth, 34 }, { &clip, 60 }, { &part, 60 } },
                { { &marker, 90 }, { &out, 50 }, { &in, 44 } });
        dash = from.getBounds().withLeft (from.getRight()).withRight (to.getX());
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (col::ink);
        g.setFont (uiFont (14, true));
        g.drawText ("-", dash, juce::Justification::centred);
    }

private:
    Studio& studio;
    Shell& shell;
    PlaylistView& view;
    juce::TextButton on { "Loop" }, from, to, half { "/2" }, twice { "x2" }, back { "<" }, forth { ">" }, clip { "Clip" }, part { "Part" }, in { "In" }, out { "Out" },
        marker { "+ Marker" };
    juce::Rectangle<int> dash;
};

class PlaylistPage final : public Page
{
public:
    PlaylistPage (Studio& s, Shell& sh) : Page (s, sh, "Playlist", Icon::list, 0xffffc400), view (s, sh), loops (s, sh, view), dock (s, sh)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &patterns, &drawTool, &selectTool, &cutTool, &snap, &zoomIn, &zoomOut, &fit, &follow, &loops, &browse, &back,
                                                                 &view, &dock.button, dock.panel.get() })
            addAndMakeVisible (c);
        int i = 0;
        for (auto* b : { &drawTool, &selectTool, &cutTool })
        {
            b->setClickingTogglesState (true);
            b->setRadioGroupId (9);
            b->onClick = [this, i] { view.tool = (PlaylistView::Tool) i; };
            ++i;
        }
        drawTool.setToggleState (true, juce::dontSendNotification);
        patterns.setTitle ("Pattern to place");
        patterns.setTooltip ("The pattern that Draw places");
        patterns.onChange = [this]
        {
            if (patterns.getSelectedId() > 0) studio.selectPattern ((Id) patterns.getSelectedId());
        };
        view.grid.fromString (studio.settings.getValue ("grid.playlist"));
        view.laneH = juce::jlimit (26, 180, studio.settings.getIntValue ("laneHeight", 58));
        snap.setTooltip ("The grid: its size, triplets, and whether things snap to it");
        snap.onClick = [this]
        {
            juce::PopupMenu m;
            view.grid.addTo (m, 100);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (snap).withDeletionCheck (*this), [this] (int r) { view.gridChoice (r); });
        };
        view.onGrid = [this] { showGrid(); };
        rows.setTitle ("Row height");
        rows.setTooltip ("How tall the rows are. Alt and the wheel do the same");
        rows.setSliderStyle (juce::Slider::LinearHorizontal);
        rows.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        rows.setRange (26, 180, 1);
        rows.setDoubleClickReturnValue (true, 58);
        rows.setValue (view.laneH, juce::dontSendNotification);
        rows.onValueChange = [this] { view.setLaneHeight ((int) rows.getValue()); };
        addAndMakeVisible (rows);
        zoomIn.onClick = [this] { view.zoom (1.4, view.getWidth() / 2); };
        zoomOut.onClick = [this] { view.zoom (1 / 1.4, view.getWidth() / 2); };
        fit.onClick = [this] { view.fitAll(); };
        follow.setClickingTogglesState (true);
        follow.setToggleState (true, juce::dontSendNotification);
        follow.onClick = [this] { view.follow = follow.getToggleState(); };
        dock.onLayout = [this] { resized(); };
        browse.onClick = [this] { shell.showBrowser (true); };
        back.onClick = [this] { studio.engine.backToArrangement(); };
        back.setTooltip ("Give every lane back to the playlist");
        refresh();
    }
    juce::String help() const override
    {
        return "Click to place patterns, drop audio files, drag the edges. Right-click deletes. Ctrl+wheel zooms, Alt+wheel makes rows taller. Drag the beat ruler to scroll and "
               "zoom.";
    }
    void refresh() override
    {
        patterns.clear (juce::dontSendNotification);
        for (auto& x : studio.doc.get().patterns) patterns.addItem (x->name.isEmpty() ? juce::String ("Pattern") : x->name, (int) x->id);
        patterns.setSelectedId ((int) studio.pattern, juce::dontSendNotification);
        loops.show();
        showGrid();
        dock.show();
        view.repaint();
    }
    void tick() override
    {
        view.tick();
        dock.tick();
        bool any = false;
        for (auto& l : studio.doc.get().lanes)
            if (auto* rt = studio.engine.builder.lane (l.id)) any = any || rt->uiSession;
        back.setEnabled (any);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 8);
        auto top = r.removeFromTop (40);
        const bool narrow = getWidth() < 900;
        back.setButtonText (narrow ? "Back" : "Back to arrangement");
        fitRow (top,
                { { &patterns, narrow ? 110 : 170 },
                  { &drawTool, 66 },
                  { &selectTool, 66 },
                  { &cutTool, 66 },
                  { &snap, 104 },
                  { &zoomOut, 38 },
                  { &zoomIn, 38 },
                  { &fit, 54 },
                  { &follow, 70 },
                  { &rows, 70 } },
                { { &browse, narrow ? 84 : 100 }, { &dock.button, 60 }, { &back, narrow ? 60 : 170 } });
        loops.setBounds (r.removeFromTop (34));
        r.removeFromTop (4);
        dock.place (r);
        view.setBounds (r);
        if (! fitted && r.getWidth() > 200)
        {
            fitted = true;
            view.fitAll();
        }
    }

private:
    void showGrid()
    {
        snap.setButtonText ("Grid " + view.grid.name (studio.doc.get().barLength(), view.ppt));
        snap.setToggleState (view.grid.snapping, juce::dontSendNotification);
        if ((int) rows.getValue() != view.laneH) rows.setValue (view.laneH, juce::dontSendNotification);
    }
    juce::ComboBox patterns;
    juce::TextButton snap;
    juce::Slider rows;
    juce::TextButton drawTool { "Draw" }, selectTool { "Select" }, cutTool { "Cut" }, zoomIn { "+" }, zoomOut { "-" }, fit { "Fit" }, follow { "Follow" }, browse { "Samples" },
        back { "Back to arrangement" };
    PlaylistView view;
    LoopBar loops;
    ClipDock dock;
    bool fitted = false;
};

// ================================================================ session
class SessionGrid final : public juce::Component, public NavClient, public DropHints, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget
{
public:
    static constexpr int kHeadH = 44, kScene = 150, kStop = 34;
    SessionGrid (Studio& s, Shell& sh) : studio (s), shell (sh)
    {
        markNav (*this);
        getProperties().set ("navFirst", true);
        setTitle ("Session");
        setInfo (*this, "The session: click a clip to launch it on the next bar, a scene on the right to launch a whole row.");
    }
    int cols() const { return (int) studio.doc.get().lanes.size(); }
    int rows() const { return (int) studio.doc.get().scenes.size(); }
    int colW() const { return std::max (112, (viewWidth - kScene) / std::max (1, std::max (cols(), 4))); }
    int rowH() const { return juce::jlimit (44, 84, (viewHeight - kHeadH - kStop - 40) / std::max (1, rows())); }
    int viewWidth = 800, viewHeight = 400;
    int neededW() const { return colW() * cols() + kScene + 4; }
    int neededH() const { return kHeadH + rowH() * rows() + kStop + 40; }
    juce::Rectangle<int> cell (int c, int r) const
    {
        if (c >= cols()) return juce::Rectangle<int> (cols() * colW(), kHeadH + r * rowH(), kScene, rowH()).reduced (3);
        if (r >= rows()) return juce::Rectangle<int> (c * colW(), kHeadH + rows() * rowH(), colW(), kStop).reduced (3);
        return juce::Rectangle<int> (c * colW(), kHeadH + r * rowH(), colW(), rowH()).reduced (3);
    }
    const Clip* slot (int c, int r) const
    {
        if (c < 0 || r < 0 || c >= cols() || r >= rows()) return nullptr;
        const auto& s = studio.doc.get().lanes[(size_t) c].slots[(size_t) r];
        return s ? &*s : nullptr;
    }
    void paint (juce::Graphics& g) override
    {
        const auto& p = studio.doc.get();
        const bool flash = juce::Time::getMillisecondCounter() / 160 % 2 == 0;
        for (int c = 0; c < cols(); ++c)
        {
            const auto& l = p.lanes[(size_t) c];
            auto* rt = studio.engine.builder.lane (l.id);
            const auto head = juce::Rectangle<int> (c * colW(), 2, colW(), kHeadH - 4).reduced (3, 0);
            drawGloss (g, head.toFloat(), 8, l.id == studio.lane ? col::green : col::themed (0xff44566b));
            g.setColour (col::themed (l.colour));
            g.fillRoundedRectangle (head.toFloat().removeFromBottom (5), 2);
            g.setColour (col::white);
            g.setFont (uiFont (16, true));
            g.drawFittedText (l.name, head.reduced (8, 2), juce::Justification::centred, 1, 0.8f);
            const Id playing = rt != nullptr ? rt->uiPlaying.load() : 0, queued = rt != nullptr ? rt->uiQueued.load() : 0;
            for (int r = 0; r < rows(); ++r)
            {
                const auto b = cell (c, r).toFloat();
                const auto* clip = slot (c, r);
                if (clip == nullptr)
                {
                    g.setColour (col::black.withAlpha (0.18f));
                    g.fillRoundedRectangle (b, 2);
                    g.setColour (col::themed (0xff2a3848));
                    g.drawRect (b, 1.0f);
                    continue;
                }
                drawClip (g, studio, *clip, b, col::themed (l.colour), clip->id == playing, b.getWidth() / (double) std::max<Tick> (1, clip->length));
                auto icon = b.withTrimmedTop (b.getHeight() * 0.45f).removeFromLeft (26).withSizeKeepingCentre (17, 17).translated (4, 0);
                g.setColour (col::black.withAlpha (0.45f));
                g.fillEllipse (icon.expanded (4));
                drawIcon (g, Icon::play, icon, clip->id == playing ? col::greenLight : col::white);
                if (clip->followA != Follow::none || clip->followB != Follow::none)
                {
                    // a follow action: an arrow in the corner
                    const auto corner = b.withTrimmedTop (b.getHeight() * 0.45f).removeFromRight (26).withSizeKeepingCentre (18, 14).translated (-4, 0);
                    g.setColour (col::black.withAlpha (0.45f));
                    g.fillRoundedRectangle (corner.expanded (3), 4);
                    g.setColour (col::warn);
                    g.setFont (uiFont (13, true));
                    g.drawText (clip->followA == Follow::stop ? "[]" : "->", corner, juce::Justification::centred);
                }
                if (clip->envelopes.size() > 0)
                {
                    g.setColour (col::greenLight.withAlpha (0.8f));
                    g.fillEllipse (b.getRight() - 10, b.getY() + 5, 5, 5);      // it moves something by itself
                }
                if (clip->id == playing)
                {
                    g.setColour (col::greenLight);
                    g.drawRoundedRectangle (b, 2, 3);
                    g.fillRect (b.getX() + 4, b.getBottom() - 6, (b.getWidth() - 8) * rt->uiProgress.load(), 3.0f);
                }
                if (clip->id == queued && flash)
                {
                    g.setColour (col::white);
                    g.drawRoundedRectangle (b, 2, 3);
                }
            }
            const auto stop = cell (c, rows()).toFloat();
            const bool active = rt != nullptr && rt->uiSession;
            drawGloss (g, stop, 7, active ? (rt->uiStopping && flash ? col::warn : col::themed (0xff5a6f85)) : col::themed (0xff44566b).withAlpha (0.6f));
            drawIcon (g, Icon::stop, stop.withSizeKeepingCentre (18, 18), col::white);
        }
        for (int r = 0; r < rows(); ++r)
        {
            const auto b = cell (cols(), r).toFloat();
            drawGloss (g, b, 10, col::greenDark);
            drawIcon (g, Icon::play, b.withWidth (34).withSizeKeepingCentre (18, 18), col::white);
            g.setColour (col::white);
            g.setFont (uiFont (16, true));
            g.drawFittedText (p.scenes[(size_t) r], b.withTrimmedLeft (34).toNearestInt(), juce::Justification::centredLeft, 2, 0.8f);
        }
        const auto all = cell (cols(), 0).withY (cell (0, rows()).getY()).withHeight (kStop - 6).toFloat();
        drawGloss (g, all, 8, col::themed (0xff5a6f85));
        g.setColour (col::white);
        g.setFont (uiFont (14, true));
        g.drawText ("Stop all clips", all, juce::Justification::centred);
        g.setColour (col::ink);
        g.drawText ("+ Scene", cell (cols(), 0).withY ((int) all.getBottom() + 6).withHeight (26), juce::Justification::centred);
        g.drawText ("+ Lane", juce::Rectangle<int> (cell (0, 0).getX(), (int) all.getBottom() + 6, 100, 26), juce::Justification::centredLeft);
        if (dropC >= 0)
        {
            g.setColour (col::greenLight);
            g.drawRoundedRectangle (cell (dropC, dropR).toFloat(), 2, 4);
        }
    }
    void press (int c, int r)
    {
        if (c >= cols() && r < rows())
            studio.launchScene (r);
        else if (c >= cols())
            stopAll();
        else if (r >= rows())
            studio.engine.launch (studio.doc.get().lanes[(size_t) c].id, 0);
        else if (auto* s = slot (c, r))
        {
            studio.lane = studio.doc.get().lanes[(size_t) c].id;
            studio.clip = s->id;
            studio.engine.launch (studio.lane, s->id);
        }
        else
            fill (c, r);
    }
    void stopAll()
    {
        for (auto& l : studio.doc.get().lanes) studio.engine.launch (l.id, 0);
    }
    void fill (int c, int r)
    {
        studio.doc.edit ("Place pattern", [&] (Project& p) { p.lanes[(size_t) c].slots[(size_t) r] = p.makePatternClip (studio.pattern, 0); });
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int c = std::min (cols(), e.x / std::max (1, colW())), r = e.y < kHeadH ? -1 : (e.y - kHeadH) / std::max (1, rowH());
        downC = -1;
        if (e.y > kHeadH + rows() * rowH() + kStop)
        {
            if (c >= cols())
                studio.doc.edit ("Add scene", [] (Project& p) { p.addScene(); });
            else if (c == 0)
                studio.doc.edit ("Add lane", [] (Project& p) { p.addLane ("Lane " + juce::String ((int) p.lanes.size() + 1)); });
            return;
        }
        if (r < 0)
        {
            if (c < cols())
            {
                studio.lane = studio.doc.get().lanes[(size_t) c].id;
                studio.selectTrack (studio.doc.get().lanes[(size_t) c].track);
                if (e.mods.isRightButtonDown())
                {
                    juce::PopupMenu m;
                    addEffectsMenu (m, studio, shell, studio.doc.get().lanes[(size_t) c].track, *this);
                    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this));
                }
            }
            return;
        }
        curC = c;
        curR = std::min (r, rows());
        if (const auto* s = slot (c, r)) studio.clip = s->id;
        if (e.mods.isRightButtonDown())
            menu (c, r);
        else
        {
            downC = c;
            downR = curR;
        }
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        // out of the grid: it goes along to wherever it is let go
        if (downC < 0 || getLocalBounds().expanded (12).contains (e.getPosition())) return;
        if (const auto* s = slot (downC, downR); s != nullptr && startDrag (studio, *this, "slot:" + juce::String (s->id))) downC = -1;
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (downC < 0) return;
        const auto p = e.getPosition();
        if (e.getDistanceFromDragStart() > 10 && slot (downC, downR) != nullptr)
        {
            // dragged to another slot: move, or copy with Ctrl
            const int c = p.x / std::max (1, colW()), r = (p.y - kHeadH) / std::max (1, rowH());
            if (c >= 0 && c < cols() && r >= 0 && r < rows() && (c != downC || r != downR))
            {
                const bool copy = e.mods.isCtrlDown();
                const int fc = downC, fr = downR;
                studio.doc.edit (copy ? "Copy clip" : "Move clip",
                                 [=] (Project& pr)
                                 {
                                     auto& from = pr.lanes[(size_t) fc].slots[(size_t) fr];
                                     Clip x = *from;
                                     if (copy)
                                         x.id = pr.newId();
                                     else
                                         from.reset();
                                     pr.lanes[(size_t) c].slots[(size_t) r] = x;
                                 });
            }
        }
        else if (e.getDistanceFromDragStart() <= 10)
            press (downC, downR);
        downC = -1;
        repaint();
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int c = e.x / std::max (1, colW()), r = (e.y - kHeadH) / std::max (1, rowH());
        if (auto* s = slot (c, r)) openClip (studio, shell, s->id);
    }
    bool navAction (NavAction a) override
    {
        switch (a)
        {
            case NavAction::left:
                if (curC == 0) return false;
                --curC;
                break;
            case NavAction::right:
                if (curC >= cols()) return false;
                ++curC;
                break;
            case NavAction::up:
                if (curR == 0) return false;
                --curR;
                break;
            case NavAction::down:
                if (curR >= rows()) return false;
                ++curR;
                break;
            case NavAction::accept: press (curC, curR); break;
            case NavAction::alt:
                if (curC < cols()) studio.engine.launch (studio.doc.get().lanes[(size_t) curC].id, 0);
                break;
            case NavAction::menu: menu (curC, curR); break;
            default: return false;
        }
        if (auto* vp = findParentComponentOfClass<juce::Viewport>())
        {
            const auto r = navBounds();
            auto pos = vp->getViewPosition();
            pos.x = juce::jlimit (std::max (0, r.getRight() - vp->getViewWidth()), std::max (0, r.getX()), pos.x);
            pos.y = juce::jlimit (std::max (0, r.getBottom() - vp->getViewHeight()), std::max (0, r.getY()), pos.y);
            vp->setViewPosition (pos);
        }
        repaint();
        return true;
    }
    juce::Rectangle<int> navBounds() const override
    {
        return curC >= cols() && curR >= rows() ? cell (cols(), 0).withY (cell (0, rows()).getY()).withHeight (kStop - 6) : cell (std::min (curC, cols()), std::min (curR, rows()));
    }
    juce::String navHint() const override { return "A Launch   X Stop lane   Y Menu   Start Play/stop"; }

    bool isInterestedInDragSource (const SourceDetails& d) override { return isDrop (d.description, "file plugin clip slot pattern"); }
    void itemDragMove (const SourceDetails& d) override { hover (d.localPosition); }
    void itemDragExit (const SourceDetails&) override { hover ({ -1, -1 }); }
    void itemDropped (const SourceDetails& d) override { dropItem (readDrop (studio, d.description), d.localPosition); }
    juce::String dropHint (const juce::String& what, juce::Point<int> p) override
    {
        const auto d = readDrop (studio, what);
        const int c = p.x / std::max (1, colW());
        if (d.plugin || d.kind != DeviceKind::none)
            return d.instrument()         ? juce::String ("Add as a new instrument")
                   : c >= 0 && c < cols() ? "Add to the track of " + studio.doc.get().lanes[(size_t) c].name
                                          : juce::String();
        const int r = (p.y - kHeadH) / std::max (1, rowH());
        return d.any() && p.y > kHeadH && c < cols() && r < rows() ? "Put on " + studio.doc.get().lanes[(size_t) c].name + ", scene " + juce::String (r + 1) : juce::String();
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override
    {
        return std::any_of (f.begin(), f.end(), [] (auto& x) { return isDropFile (x); });
    }
    void fileDragMove (const juce::StringArray&, int x, int y) override { hover ({ x, y }); }
    void fileDragExit (const juce::StringArray&) override { hover ({ -1, -1 }); }
    void filesDropped (const juce::StringArray& f, int x, int y) override { drop (f, { x, y }); }

private:
    void hover (juce::Point<int> p)
    {
        dropC = p.x >= 0 && p.y > kHeadH ? p.x / std::max (1, colW()) : -1;
        dropR = (p.y - kHeadH) / std::max (1, rowH());
        if (dropC >= cols() || dropR >= rows()) dropC = -1;
        repaint();
    }
    void drop (const juce::StringArray& files, juce::Point<int> p)
    {
        hover (p);
        const auto d = droppedFiles (studio, files);
        dropItem (d, p);
    }
    void dropItem (const Dropped& d, juce::Point<int> p)
    {
        hover (p);
        if (d.plugin || d.kind != DeviceKind::none)
        {
            const int c = p.x / std::max (1, colW());
            if (d.instrument())
                dropOnChannel (studio, d, 0);
            else if (c >= 0 && c < cols())
                dropOnTrack (studio, d, studio.doc.get().lanes[(size_t) c].track);
        }
        else if (dropC >= 0 && d.any() && ! d.plugin && d.kind == DeviceKind::none)
            dropInSlot (studio, d, studio.doc.get().lanes[(size_t) dropC].id, dropR);
        dropC = -1;
        repaint();
    }
    void menu (int c, int r)
    {
        juce::PopupMenu m;
        const auto* s = slot (c, r);
        if (c >= cols() && r < rows())
        {
            m.addItem (10, "Rename scene...");
            m.addItem (11, "Capture what is playing here");
            m.addItem (12, "Delete scene", rows() > 1);
        }
        else
        {
            m.addItem (1, "Open", s != nullptr);
            m.addItem (2, "Duplicate below", s != nullptr && r + 1 < rows());
            m.addItem (3, "Delete", s != nullptr);
            if (s != nullptr)
            {
                // what it does once it has played: A, or B by chance, after its own length or a number of bars
                static const char* const names[] = { "Nothing", "Again", "Next", "Previous", "First", "Last", "Any", "Any other", "Stop" };
                juce::PopupMenu follow, a, b, chance, after;
                for (int i = 0; i <= (int) Follow::stop; ++i)
                {
                    a.addItem (2000 + i, names[i], true, (int) s->followA == i);
                    b.addItem (2100 + i, names[i], true, (int) s->followB == i);
                }
                for (int pct : { 100, 90, 75, 50, 25, 10 }) chance.addItem (2200 + pct, juce::String (pct) + "% A, the rest B", true, std::lround (s->followChance * 100) == pct);
                after.addItem (2400, "When it has played once", true, s->followAfter == 0);
                for (int bars : { 1, 2, 4, 8, 16 })
                    after.addItem (2400 + bars, juce::String (bars) + (bars == 1 ? " bar" : " bars"), true, s->followAfter == studio.doc.get().barLength() * bars);
                follow.addSubMenu ("A", a);
                follow.addSubMenu ("B", b);
                follow.addSubMenu ("Chance", chance);
                follow.addSubMenu ("After", after);
                m.addSubMenu ("Follow action" + (s->followA != Follow::none || s->followB != Follow::none ? juce::String (": ") + names[(int) s->followA] : juce::String()), follow);
            }
            juce::PopupMenu pats;
            for (auto& p : studio.doc.get().patterns) pats.addItem (1000 + (int) p->id, p->name);
            m.addSubMenu ("Put a pattern here", pats, r < rows() && c < cols());
            m.addItem (4, "New pattern here", r < rows() && c < cols());
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (cell (c, r))).withDeletionCheck (*this),
                         [this, c, r] (int x)
                         {
                             if (x >= 2000 && x < 2500)
                             {
                                 if (const auto* s2 = slot (c, r)) setFollow (s2->id, x);
                                 return;
                             }
                             if (x >= 1000) studio.doc.edit ("Place pattern", [=] (Project& p) { p.lanes[(size_t) c].slots[(size_t) r] = p.makePatternClip ((Id) (x - 1000), 0); });
                             if (x == 1 && slot (c, r) != nullptr) openClip (studio, shell, slot (c, r)->id);
                             if (x == 2)
                                 studio.doc.edit ("Duplicate clip",
                                                  [=] (Project& p)
                                                  {
                                                      auto& l = p.lanes[(size_t) c];
                                                      Clip k = *l.slots[(size_t) r];
                                                      k.id = p.newId();
                                                      l.slots[(size_t) r + 1] = k;
                                                  });
                             if (x == 3) studio.doc.edit ("Delete clip", [=] (Project& p) { p.lanes[(size_t) c].slots[(size_t) r].reset(); });
                             if (x == 4)
                             {
                                 Id id = 0;
                                 studio.doc.edit ("New pattern",
                                                  [&] (Project& p)
                                                  {
                                                      id = p.addPattern ("Pattern " + juce::String ((int) p.patterns.size() + 1)).id;
                                                      p.lanes[(size_t) c].slots[(size_t) r] = p.makePatternClip (id, 0);
                                                  });
                                 studio.selectPattern (id);
                                 shell.showPage ("Rack");
                             }
                             if (x == 10)
                                 shell.askText ("Scene name", studio.doc.get().scenes[(size_t) r],
                                                [=, this] (juce::String s2)
                                                {
                                                    studio.doc.edit ("Rename scene",
                                                                     [=] (Project& p)
                                                                     {
                                                                         if (r < (int) p.scenes.size()) p.scenes[(size_t) r] = s2;
                                                                     });
                                                });
                             if (x == 11)
                                 studio.doc.edit ("Capture scene",
                                                  [=, this] (Project& p)
                                                  {
                                                      for (auto& l : p.lanes)
                                                      {
                                                          auto* rt = studio.engine.builder.lane (l.id);
                                                          const Id playing = rt != nullptr ? rt->uiPlaying.load() : 0;
                                                          l.slots[(size_t) r].reset();
                                                          for (size_t k = 0; k < l.slots.size(); ++k)
                                                              if (l.slots[k] && l.slots[k]->id == playing && (int) k != r)
                                                              {
                                                                  Clip q = *l.slots[k];
                                                                  q.id = p.newId();
                                                                  l.slots[(size_t) r] = q;
                                                                  break;
                                                              }
                                                      }
                                                  });
                             if (x == 12)
                                 studio.doc.edit ("Delete scene",
                                                  [=] (Project& p)
                                                  {
                                                      p.scenes.erase (p.scenes.begin() + r);
                                                      for (auto& l : p.lanes) l.slots.erase (l.slots.begin() + r);
                                                  });
                         });
    }
public:
    // a choice from the slot menu's Follow action (2000 A, 2100 B, 2200 chance, 2400 after)
    void setFollow (Id clip, int choice)
    {
        const Tick bar = studio.doc.get().barLength();
        studio.doc.edit ("Follow action",
                         [=] (Project& p)
                         {
                             auto* k = p.clip (clip);
                             if (k == nullptr) return;
                             if (choice >= 2000 && choice < 2100) k->followA = (Follow) (choice - 2000);
                             if (choice >= 2100 && choice < 2200) k->followB = (Follow) (choice - 2100);
                             if (choice >= 2200 && choice <= 2300) k->followChance = (float) (choice - 2200) / 100;
                             if (choice >= 2400 && choice < 2500) k->followAfter = bar * (choice - 2400);
                         });
    }

private:
    Studio& studio;
    Shell& shell;
    int curC = 0, curR = 0, downC = -1, downR = 0, dropC = -1, dropR = 0;
};

class SessionPage final : public Page
{
public:
    SessionPage (Studio& s, Shell& sh) : Page (s, sh, "Session", Icon::play, 0xffb14cff), grid (s, sh), dock (s, sh)
    {
        view.setViewedComponent (&grid, false);
        for (auto* c : std::initializer_list<juce::Component*> { &view, &patterns, &quantum, &record, &back, &browse, &dock.button, dock.panel.get() }) addAndMakeVisible (c);
        dock.onLayout = [this] { resized(); };
        patterns.setTooltip ("The pattern an empty slot gets when clicked");
        patterns.setTitle ("Pattern to place");
        patterns.onChange = [this]
        {
            if (patterns.getSelectedId() > 0) studio.selectPattern ((Id) patterns.getSelectedId());
        };
        const char* names[] = { "Launch: now", "Launch: 1/4", "Launch: 1 bar", "Launch: 2 bars", "Launch: 4 bars" };
        for (int i = 0; i < 5; ++i) quantum.addItem (names[i], i + 1);
        quantum.setTooltip ("When a launched clip starts");
        quantum.onChange = [this]
        {
            const Tick bar = studio.doc.get().barLength();
            const Tick v[] = { 0, kPpq, bar, bar * 2, bar * 4 };
            const Tick q = v[juce::jlimit (0, 4, quantum.getSelectedId() - 1)];
            studio.doc.edit ("Launch timing", [q] (Project& p) { p.launchQuantum = q; });
        };
        record.setColour (juce::TextButton::buttonOnColourId, col::bad);
        record.setTooltip ("Writes what you launch into the playlist");
        record.onClick = [this] { studio.recordSession (! studio.engine.isSessionRecording()); };
        back.onClick = [this] { studio.engine.backToArrangement(); };
        browse.onClick = [this] { shell.showBrowser (true); };
        refresh();
    }
    juce::String help() const override { return "Click a clip to launch it on the next bar, a scene to launch a row. Double-click opens. Drop audio into slots."; }
    void refresh() override
    {
        patterns.clear (juce::dontSendNotification);
        for (auto& x : studio.doc.get().patterns) patterns.addItem (x->name.isEmpty() ? juce::String ("Pattern") : x->name, (int) x->id);
        patterns.setSelectedId ((int) studio.pattern, juce::dontSendNotification);
        const Tick bar = studio.doc.get().barLength(), q = studio.doc.get().launchQuantum;
        quantum.setSelectedId (q == 0 ? 1 : q == kPpq ? 2 : q == bar * 2 ? 4 : q == bar * 4 ? 5 : 3, juce::dontSendNotification);
        record.setToggleState (studio.engine.isSessionRecording(), juce::dontSendNotification);
        record.setButtonText (studio.engine.isSessionRecording() ? "Recording to playlist" : "Record to playlist");
        layoutGrid();
        dock.show();
        grid.repaint();
    }
    void tick() override
    {
        grid.repaint();
        dock.tick();
        bool any = false;
        for (auto& l : studio.doc.get().lanes)
            if (auto* rt = studio.engine.builder.lane (l.id)) any = any || rt->uiSession;
        back.setEnabled (any);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 8);
        auto top = r.removeFromTop (40);
        fitRow (top, { { &patterns, 180 }, { &quantum, 150 } }, { { &browse, 100 }, { &dock.button, 56 }, { &back, 170 }, { &record, 180 } });
        r.removeFromTop (6);
        dock.place (r);
        view.setBounds (r);
        layoutGrid();
    }

private:
    void layoutGrid()
    {
        grid.viewWidth = view.getWidth() - 20;
        grid.viewHeight = view.getHeight() - 20;
        grid.setSize (std::max (view.getWidth() - 20, grid.neededW()), std::max (view.getHeight() - 20, grid.neededH()));
    }
    juce::Viewport view;
    SessionGrid grid;
    ClipDock dock;
    juce::ComboBox patterns, quantum;
    juce::TextButton record { "Record to playlist" }, back { "Back to arrangement" }, browse { "Samples" };
};

}

std::unique_ptr<Page> makePlaylistPage (Studio& s, Shell& sh)
{
    return std::make_unique<PlaylistPage> (s, sh);
}
std::unique_ptr<Page> makeSessionPage (Studio& s, Shell& sh)
{
    return std::make_unique<SessionPage> (s, sh);
}
}
