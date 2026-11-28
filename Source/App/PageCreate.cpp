// The dubstep suite and the house suite: ideas as notes and sounds, put straight into the song.
#include "App/Pages.h"
#include "Core/Generate.h"

namespace lb
{
namespace
{
void setByName (DeviceModel& d, const std::vector<std::pair<juce::String, float>>& values)
{
    const auto& info = kindInfo (d.kind).params;
    for (auto& [id, v] : values)
        for (size_t i = 0; i < info.size() && i < d.params.size(); ++i)
            if (id == info[i].id) d.params[i] = juce::jlimit (info[i].min, info[i].max, v);
}

juce::uint32 fresh()
{
    static juce::Random r (juce::Time::currentTimeMillis());
    return (juce::uint32) r.nextInt (0x7ffffff0) + 1;
}

void drawNotes (juce::Graphics& g, juce::Rectangle<float> r, const std::vector<Note>& notes, Tick length, juce::Colour c)
{
    g.setColour (col::black.withAlpha (0.45f));
    g.fillRect (r);
    if (length <= 0) return;
    g.setColour (col::white.withAlpha (0.08f));
    for (Tick t = kPpq * 4; t < length; t += kPpq * 4) g.fillRect (r.getX() + r.getWidth() * (float) t / (float) length, r.getY(), 1.0f, r.getHeight());
    int lo = 127, hi = 0;
    for (auto& n : notes)
    {
        lo = std::min (lo, n.key);
        hi = std::max (hi, n.key);
    }
    if (hi - lo < 4)
    {
        lo -= 2;
        hi += 2;
    }
    g.setColour (c);
    for (auto& n : notes)
        g.fillRect (r.getX() + r.getWidth() * (float) n.start / (float) length, r.getBottom() - 3 - (r.getHeight() - 6) * (float) (n.key - lo) / (float) std::max (1, hi - lo),
                    std::max (1.5f, r.getWidth() * (float) n.length / (float) length - 1), 2.5f);
}

// What is heard of the song in some bars, for chords that go with it. Drums and slices have no key.
std::vector<std::vector<std::pair<int, double>>> keysAround (const Project& p, Tick from, int bars, Id without)
{
    std::vector<std::vector<std::pair<int, double>>> out ((size_t) bars);
    const Tick bar = p.barLength();
    const auto tonal = [&] (Id ch)
    {
        const auto* c = p.channel (ch);
        return c != nullptr && ch != without && ! c->mute && c->inst.kind != DeviceKind::drums && c->inst.kind != DeviceKind::slicer;
    };
    const auto take = [&] (const Pattern& pat, Tick start, Tick length, Tick offset)
    {
        for (auto& [ch, notes] : pat.notes)
        {
            if (! tonal (ch)) continue;
            // a row that only ever plays one key is a drum, whatever plays it
            bool one = true;
            for (auto& n : notes) one = one && n.key == notes.front().key;
            if (one && notes.size() > 3) continue;
            for (Tick rep = -(offset % std::max<Tick> (1, pat.length)); rep < length; rep += std::max<Tick> (1, pat.length))
                for (auto& n : notes)
                {
                    const Tick at = start + rep + n.start;
                    if (n.start >= pat.length || rep + n.start < 0 || rep + n.start >= length) continue;
                    const auto b = (at - from) / bar;
                    if (at >= from && b < bars) out[(size_t) b].push_back ({ n.key, (double) n.length / kPpq });
                }
        }
    };
    for (auto& l : p.lanes)
        if (! l.mute)
            for (auto& c : l.clips)
                if (c.type == ClipType::pattern && ! c.mute && c.start < from + bar * bars && c.start + c.length > from)
                    if (const auto pat = p.pattern (c.pattern)) take (*pat, c.start, c.length, c.offset);
    return out;
}

// ================================================================ a row of the dubstep suite
class PartRow final : public juce::Component
{
public:
    PartRow (gen::DubPart p) : part (p)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &on, &lock, &roll, &sound }) addAndMakeVisible (c);
        on.setButtonText (gen::dubPartName (p));
        on.setToggleState (true, juce::dontSendNotification);
        on.setTooltip ("Use this part");
        lock.setClickingTogglesState (true);
        lock.setColour (juce::TextButton::buttonOnColourId, col::warn);
        lock.setTooltip ("Keep this part as it is when a new idea is thrown");
        roll.setTooltip ("Throw only this part again");
        sound.setTooltip ("Another sound for this part");
        sound.setVisible (p >= gen::DubPart::bassA && p <= gen::DubPart::bassC);
    }
    const gen::DubPart part;
    juce::ToggleButton on;
    juce::TextButton lock { "Keep" }, roll { "Notes" }, sound { "Sound" };
    std::vector<Note> notes;
    Tick length = 0;
    std::function<void()> onDrag;
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() > 8 && onDrag && ! e.mods.isRightButtonDown()) onDrag();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (2);
        on.setBounds (r.removeFromLeft (std::min (116, r.getWidth() / 4)));
        sound.setBounds (r.removeFromRight (62).reduced (1));
        roll.setBounds (r.removeFromRight (58).reduced (1));
        lock.setBounds (r.removeFromRight (54).reduced (1));
        area = r.reduced (4, 1);
    }
    void paint (juce::Graphics& g) override
    {
        static const juce::uint32 c[] = { 0xffff3b4e, 0xffff8a00, 0xffffd000, 0xff00b8ff, 0xff9dff00, 0xffff2e97, 0xffb14cff, 0xff00e0d0, 0xff8b9dff, 0xffffffff };
        drawNotes (g, area.toFloat(), on.getToggleState() ? notes : std::vector<Note>(), length, col::themed (c[(int) part]));
    }

private:
    juce::Rectangle<int> area;
};

struct DubState
{
    gen::DubWish wish;
    std::array<juce::uint32, 10> sounds {};
    std::array<Id, 10> channels {};
    Id pattern = 0;
    int song = -1;
    bool started = false;
};
DubState& dub()
{
    static DubState s;
    if (! s.started)
    {
        s.started = true;
        for (auto& x : s.wish.seeds) x = fresh();
        for (auto& x : s.sounds) x = fresh();
    }
    return s;
}

bool isMinor (gen::Scale s)
{
    return s != gen::Scale::major && s != gen::Scale::mixolydian;
}
void tellKey (Studio& s, int root, gen::Scale scale)
{
    s.setSongKey (root, isMinor (scale));
}
// true: the song has another key than this, which now has it
bool takeKey (const Studio& s, int& root, gen::Scale& scale)
{
    const auto& p = s.doc.get();
    if (p.key < 0 || (p.key == root && p.minor == isMinor (scale))) return false;
    root = p.key;
    if (p.minor != isMinor (scale)) scale = p.minor ? gen::Scale::minor : gen::Scale::major;
    return true;
}

class DubstepPage final : public Page
{
public:
    DubstepPage (Studio& s, Shell& sh) : Page (s, sh, "Dubstep", Icon::wave, 0xff9dff00)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &style, &key, &scale, &bars, &busy, &wild, &idea, &vary, &play, &fill, &build, &rack, &view })
            addAndMakeVisible (c);
        view.setViewedComponent (&holder, false);
        view.setScrollBarsShown (true, false);
        style.setTitle ("Style");
        style.setTooltip ("What kind of dubstep");
        for (int i = 0; i < (int) gen::DubStyle::count; ++i) style.addItem (gen::dubStyleName ((gen::DubStyle) i), i + 1);
        key.setTitle ("Key");
        key.setTooltip ("The key. Low E to A shake the most");
        for (int i = 0; i < 12; ++i) key.addItem (gen::keyName (i), i + 1);
        scale.setTitle ("Scale");
        scale.setTooltip ("The scale");
        for (int i = 0; i < (int) gen::Scale::count; ++i) scale.addItem (gen::scaleName ((gen::Scale) i), i + 1);
        bars.setTitle ("Bars");
        bars.setTooltip ("How long the idea is");
        for (int b : { 2, 4, 8, 16 }) bars.addItem (juce::String (b) + " bars", b);
        auto& w = dub().wish;
        style.setSelectedId ((int) w.style + 1, juce::dontSendNotification);
        key.setSelectedId (w.root + 1, juce::dontSendNotification);
        scale.setSelectedId ((int) w.scale + 1, juce::dontSendNotification);
        bars.setSelectedId (w.bars, juce::dontSendNotification);
        style.onChange = [this]
        {
            dub().wish.style = (gen::DubStyle) (style.getSelectedId() - 1);
            for (auto& x : dub().sounds) x = fresh();
            changed (true);
        };
        key.onChange = [this]
        {
            dub().wish.root = key.getSelectedId() - 1;
            tellKey (studio, dub().wish.root, dub().wish.scale);
            changed (false);
        };
        scale.onChange = [this]
        {
            dub().wish.scale = (gen::Scale) (scale.getSelectedId() - 1);
            tellKey (studio, dub().wish.root, dub().wish.scale);
            changed (false);
        };
        bars.onChange = [this] { dub().wish.bars = bars.getSelectedId(), changed (false); };
        const auto slide = [this] (juce::Slider& x, const char* name, const char* tip, float* v)
        {
            x.setTitle (name);
            x.setTooltip (tip);
            x.setSliderStyle (juce::Slider::LinearHorizontal);
            x.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            x.setRange (0, 1, 0);
            x.setValue (*v, juce::dontSendNotification);
            x.onValueChange = [this, &x, v]
            {
                *v = (float) x.getValue();
                join = "slide";
                changed (false);
                join = {};
            };
        };
        slide (busy, "Busy", "How much happens", &w.busy);
        slide (wild, "Wild", "How strange it gets: stutters, shouts and mad sounds", &w.wild);
        idea.setColour (juce::TextButton::buttonColourId, col::green);
        idea.setTooltip ("A whole new idea. Parts with Keep stay as they are");
        idea.getProperties().set ("navFirst", true);
        idea.onClick = [this] { newIdea (false); };
        vary.setTooltip ("The same drums and key, but the basses say something else");
        vary.onClick = [this] { newIdea (true); };
        play.setTooltip ("Play or stop the idea, round and round");
        play.onClick = [this]
        {
            if (isMine())
            {
                studio.stop();
                return;
            }
            if (studio.isRecording() && (studio.engine.isPlaying() || studio.engine.isCountingIn()))
            {
                studio.toast ("Something is being recorded. Stop that first");
                return;
            }
            put (true, true);
            studio.setSongMode (false);
            if (! studio.engine.isPlaying()) studio.togglePlay();
        };
        fill.setTooltip ("Copies the pattern and turns its last bar into a fill");
        fill.onClick = [this] { makeFill(); };
        setThemedColour (build, juce::TextButton::buttonColourId, 0xffff2e97);
        build.setTooltip ("A whole song: intro, build, drop, breakdown, second build, second drop and outro, with markers");
        build.onClick = [this] { shell.confirm ("Put a whole dubstep song into the playlist after what is there?", "Build it", [this] { buildSong(); }); };
        rack.setTooltip ("See and change the notes");
        rack.onClick = [this]
        {
            put (true, true);
            shell.showPage ("Rack");
        };
        for (int i = 0; i < (int) gen::DubPart::count; ++i)
        {
            rows.push_back (std::make_unique<PartRow> ((gen::DubPart) i));
            auto* r = rows.back().get();
            holder.addAndMakeVisible (*r);
            const bool quiet = i == (int) gen::DubPart::lead || i == (int) gen::DubPart::chords || i == (int) gen::DubPart::riser;
            if (quiet) r->on.setToggleState (false, juce::dontSendNotification);
            r->on.onClick = [this] { changed (false); };
            r->onDrag = [this, r]
            {
                // the idea as it is, as a pattern, to wherever it is let go
                if (auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this); dc == nullptr || dc->isDragAndDropActive()) return;
                put (false);
                startDrag (studio, *r, "pattern:" + juce::String (dub().pattern));
            };
            r->roll.onClick = [this, i]
            {
                dub().wish.seeds[(size_t) i] = fresh();
                changed (false);
            };
            r->sound.onClick = [this, i]
            {
                dub().sounds[(size_t) i] = fresh();
                changed (true);
            };
        }
        show();
    }
    juce::String help() const override { return "Press New idea until you like it. Keep what is good, throw the rest again, then Build a song or send it to the Rack."; }
    void refresh() override
    {
        // another song: what has the same numbers there is something else
        mine();
        for (auto& c : dub().channels)
            if (c != 0 && (studio.doc.get().channel (c) == nullptr)) c = 0;
        if (! studio.doc.get().pattern (dub().pattern)) dub().pattern = 0;
        // the key of the song; what is written already stays as it is
        if (takeKey (studio, dub().wish.root, dub().wish.scale))
        {
            key.setSelectedId (dub().wish.root + 1, juce::dontSendNotification);
            scale.setSelectedId ((int) dub().wish.scale + 1, juce::dontSendNotification);
            if (dub().pattern == 0) changed (false);
        }
        repaint();
    }
    void tick() override { play.setButtonText (isMine() ? "Stop" : "Play it"); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 8);
        fitRow (r.removeFromTop (38), { { &style, 120 }, { &key, 70 }, { &scale, 116 }, { &bars, 104 }, { nullptr, 46 }, { &busy, 110 }, { nullptr, 46 }, { &wild, 110 } }, {});
        labels[0] = busy.getBounds().withWidth (44).translated (-46, 0);
        labels[1] = wild.getBounds().withWidth (44).translated (-46, 0);
        r.removeFromTop (6);
        auto foot = r.removeFromBottom (46);
        fitRow (foot, { { &idea, 130 }, { &vary, 110 }, { &play, 90 }, { &fill, 100 }, { &rack, 90 } }, { { &build, 130 } });
        r.removeFromBottom (6);
        view.setBounds (r);
        const int h = std::max (34, std::min (60, r.getHeight() / (int) rows.size()));
        holder.setSize (std::max (100, r.getWidth() - (h * (int) rows.size() > r.getHeight() ? view.getScrollBarThickness() : 0)), h * (int) rows.size());
        int y = 0;
        for (auto& x : rows)
        {
            x->setBounds (0, y, holder.getWidth(), h);
            y += h;
        }
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (col::ink);
        g.setFont (uiFont (14, true));
        g.drawText ("Busy", labels[0], juce::Justification::centredRight);
        g.drawText ("Wild", labels[1], juce::Justification::centredRight);
    }

private:
    void mine()
    {
        if (dub().song == studio.songNumber) return;
        dub().song = studio.songNumber;
        dub().channels.fill (0);
        dub().pattern = 0;
    }
    bool isMine() const { return studio.engine.isPlaying() && ! studio.isSongMode() && dub().pattern != 0 && studio.pattern == dub().pattern; }
    void newIdea (bool onlyBass)
    {
        for (int i = 0; i < (int) gen::DubPart::count; ++i)
        {
            const auto p = (gen::DubPart) i;
            const bool bass = p >= gen::DubPart::bassA && p <= gen::DubPart::bassC;
            if (rows[(size_t) i]->lock.getToggleState() || (onlyBass && ! bass)) continue;
            dub().wish.seeds[(size_t) i] = fresh();
            if (bass && ! onlyBass) dub().sounds[(size_t) i] = fresh();
        }
        changed (true);
    }
    void show()
    {
        auto w = dub().wish;
        w.beatsPerBar = studio.doc.get().beatsPerBar;
        const auto all = gen::dubstep (w);
        for (int i = 0; i < (int) gen::DubPart::count; ++i)
        {
            rows[(size_t) i]->notes = all[(size_t) i];
            rows[(size_t) i]->length = studio.doc.get().barLength() * w.bars;
            rows[(size_t) i]->repaint();
        }
    }
    // what is heard follows at once, when the idea is already in the song
    void changed (bool sounds)
    {
        show();
        if (dub().pattern != 0 && studio.doc.get().pattern (dub().pattern)) put (sounds);
    }
    Id trackNamed (Project& p, const juce::String& name) const
    {
        for (auto& t : p.tracks)
            if (t.name == name) return t.id;
        return p.addTrack (name).id;
    }
    void makeChannels (Project& p, bool sounds)
    {
        auto& s = dub();
        const Id drums = trackNamed (p, "Dub drums"), bass = trackNamed (p, "Dub bass"), music = trackNamed (p, "Dub music");
        if (auto* t = p.track (bass); t != nullptr && t->fx.empty())
        {
            // out of the way of the kick and the snare
            auto c = p.makeDevice (DeviceKind::compressor);
            c.sidechain = drums;
            c.params[0] = -26;
            p.track (bass)->fx.push_back (c);
        }
        if (auto* t = p.track (music); t != nullptr && t->fx.empty())
        {
            auto v = p.makeDevice (DeviceKind::reverb);
            setByName (v, { { "mix", 0.25f } });
            p.track (music)->fx.push_back (v);
        }
        for (int i = 0; i < (int) gen::DubPart::count; ++i)
        {
            const auto part = (gen::DubPart) i;
            const bool drum = part <= gen::DubPart::hat, growl = part >= gen::DubPart::sub && part <= gen::DubPart::bassC;
            auto* c = p.channel (s.channels[(size_t) i]);
            const bool made = c == nullptr;
            if (made)
            {
                c = &p.addChannel (drum ? DeviceKind::drums : growl ? DeviceKind::growl : DeviceKind::synth, "Dub " + gen::dubPartName (part).toLowerCase());
                s.channels[(size_t) i] = c->id;
                c->track = drum ? drums : growl ? bass : music;
                if (drum)
                {
                    static constexpr float type[] = { 0, 1, 3 }, gain[] = { 0.85f, 0.75f, 0.3f };
                    c->inst.params[0] = type[i];
                    c->gain = gain[i];
                    if (part == gen::DubPart::snare) setByName (c->inst, { { "decay", 1.6f }, { "drive", 0.35f } });
                }
                else if (growl)
                    c->gain = part == gen::DubPart::sub ? 0.7f : 0.55f;
                else if (part == gen::DubPart::riser)
                {
                    c->inst.params = { 0, 0, 0.5f, 12, 40, 5, 0, 0.6f, 6000, 0.3f, 0.9f, 4000, 3000, 400, 1, 200, 0, 0, 0.4f };
                    c->gain = 0.3f;
                }
                else
                {
                    c->inst.params = {
                        0, 0, 0.5f, part == gen::DubPart::lead ? 12.0f : 0.0f, 18, 5, 0, 0, part == gen::DubPart::lead ? 6000.0f : 3500.0f, 0.15f, 0.3f, 400, 3, 400, 0.6f, 250,
                        0, 0, 0.5f
                    };
                    c->gain = 0.4f;
                }
            }
            // a synth somebody has put in its place is left alone
            if (growl && (made || sounds) && c->inst.kind == DeviceKind::growl) setByName (c->inst, gen::growlSound (part, s.wish.style, s.sounds[(size_t) i], s.wish.wild));
        }
    }
    void write (Project& p, Id pattern, const gen::DubIdea& idea_, int count, const std::function<bool (gen::DubPart)>& use)
    {
        auto* x = p.editPattern (pattern);
        if (x == nullptr) return;
        x->length = p.barLength() * count;
        for (int i = 0; i < (int) gen::DubPart::count; ++i)
        {
            const Id ch = dub().channels[(size_t) i];
            if (use ((gen::DubPart) i))
                x->notes[ch] = idea_[(size_t) i];
            else
                x->notes.erase (ch);
        }
    }
    void put (bool sounds, bool choose = false)
    {
        mine();
        auto& s = dub();
        auto w = s.wish;
        const bool first = s.pattern == 0;
        studio.doc.edit (
            "Dubstep idea",
            [&] (Project& p)
            {
                w.beatsPerBar = p.beatsPerBar;
                if (first && p.songLength() == 0) p.bpm = 140;
                makeChannels (p, sounds || first);
                if (s.pattern == 0 || ! p.pattern (s.pattern)) s.pattern = p.addPattern ("Dubstep idea").id;
                write (p, s.pattern, gen::dubstep (w), w.bars, [this] (gen::DubPart q) { return rows[(size_t) q]->on.getToggleState(); });
            },
            join);
        if (choose && studio.pattern != s.pattern) studio.selectPattern (s.pattern);      // only then: something else may be playing
    }
    void makeFill()
    {
        put (false);
        const auto from = studio.doc.get().pattern (dub().pattern);
        if (! from) return;
        Id made = 0;
        studio.doc.edit ("Fill",
                         [&] (Project& p)
                         {
                             auto& x = p.addPattern ("Dubstep fill");
                             made = x.id;
                             x.length = from->length;
                             x.notes = from->notes;
                             const Tick last = from->length - p.barLength() / 2;
                             auto w = dub().wish;
                             for (auto& q : w.seeds) q = fresh();
                             w.busy = 0.9f;
                             w.wild = 0.9f;
                             w.bars = 4;
                             w.beatsPerBar = p.beatsPerBar;
                             const auto mad = gen::dubstep (w);
                             for (int i = 0; i < (int) gen::DubPart::count; ++i)
                             {
                                 const Id ch = dub().channels[(size_t) i];
                                 const auto part = (gen::DubPart) i;
                                 if (! x.notes.contains (ch) || part == gen::DubPart::chords || part == gen::DubPart::riser) continue;
                                 auto& l = x.notes[ch];
                                 std::erase_if (l, [last] (auto& n) { return n.start >= last; });
                                 for (auto n : mad[(size_t) i])
                                     if (n.start >= p.barLength() * 4 - p.barLength() / 2)
                                     {
                                         n.start = n.start - (p.barLength() * 4 - p.barLength() / 2) + last;
                                         if (n.start < x.length) l.push_back (n);
                                     }
                                 sortNotes (l);
                             }
                         });
        studio.selectPattern (made);
        studio.toast ("A copy with a fill at its end. The idea itself is as it was");
    }
    void buildSong()
    {
        mine();
        auto& s = dub();
        const auto w0 = s.wish;
        studio.doc.edit ("Build a dubstep song",
                         [&] (Project& p)
                         {
                             if (p.songLength() == 0) p.bpm = 140;
                             makeChannels (p, true);
                             const Tick bar = p.barLength();
                             auto w = w0;
                             w.bars = 8;
                             w.beatsPerBar = p.beatsPerBar;
                             const auto pattern = [&] (const char* name, const gen::DubIdea& idea_, const std::function<bool (gen::DubPart)>& use)
                             {
                                 const Id id = p.addPattern (name).id;
                                 write (p, id, idea_, 8, use);
                                 return id;
                             };
                             using P = gen::DubPart;
                             const auto a = gen::dubstep (w);
                             // the second drop: the same drums and key, other basses
                             auto w2 = w;
                             for (auto q : { P::bassA, P::bassB, P::bassC, P::lead }) w2.seeds[(size_t) q] = fresh();
                             w2.wild = std::min (1.0f, w.wild + 0.2f);
                             const auto b = gen::dubstep (w2);
                             const Id intro = pattern ("Dub intro", a, [] (P q) { return q == P::chords || q == P::hat; });
                             Id up = pattern ("Dub build", a, [] (P q) { return q == P::chords || q == P::lead || q == P::riser; });
                             {
                                 // a snare that gets faster and faster
                                 auto* x = p.editPattern (up);
                                 auto& l = x->notes[s.channels[(size_t) P::snare]];
                                 const Tick steps[] = { kPpq, kPpq, kPpq / 2, kPpq / 2, kPpq / 4, kPpq / 4, kPpq / 8, kPpq / 8 };
                                 for (int k = 0; k < 8; ++k)
                                     for (Tick t = 0; t < bar; t += steps[k])
                                         if (k < 7 || t < bar / 2) l.push_back ({ k * bar + t, steps[k] / 2, 60, std::min (1.0f, 0.35f + 0.08f * (float) k) });
                                 sortNotes (l);
                             }
                             const bool melodic = w.style == gen::DubStyle::melodic;
                             const auto drop = [melodic] (P q) { return q != P::riser && (melodic || (q != P::lead && q != P::chords)); };
                             const Id one = pattern ("Dub drop 1", a, drop), two = pattern ("Dub drop 2", b, [&] (P q) { return drop (q) || q == P::lead; });
                             const Id down = pattern ("Dub breakdown", a, [] (P q) { return q == P::chords || q == P::lead; });
                             const Id out = pattern ("Dub outro", a, [] (P q) { return q == P::kick || q == P::snare || q == P::hat || q == P::sub; });
                             Tick at = (p.songLength() + bar - 1) / bar * bar;
                             auto& lane = p.addLane ("Dubstep");
                             const Id laneId = lane.id;
                             const std::tuple<const char*, Id, int> plan[] = { { "Intro", intro, 1 },     { "Build", up, 1 },        { "Drop", one, 2 }, { "Breakdown", down, 1 },
                                                                               { "Second build", up, 1 }, { "Second drop", two, 2 }, { "Outro", out, 1 } };
                             for (auto& [name, id, times] : plan)
                             {
                                 p.locators.push_back ({ p.newId(), at, name });
                                 auto c = p.makePatternClip (id, at);
                                 c.length = bar * 8 * times;
                                 p.lane (laneId)->clips.push_back (c);
                                 at += c.length;
                             }
                         });
        studio.setSongMode (true);
        studio.toast ("A song of 72 bars is in the playlist. Make it yours");
        shell.showPage ("Playlist");
    }
    juce::String join;      // a slider on its way is one step of undo
    juce::ComboBox style, key, scale, bars;
    juce::Slider busy, wild;
    juce::TextButton idea { "New idea" }, vary { "Other basses" }, play { "Play it" }, fill { "With a fill" }, build { "Build a song" }, rack { "To the rack" };
    juce::Viewport view;
    juce::Component holder;
    std::vector<std::unique_ptr<PartRow>> rows;
    juce::Rectangle<int> labels[2];
};

// ================================================================ the house suite
struct HouseState
{
    gen::HouseWish wish;
    std::array<bool, 5> use { true, true, false, false, true };      // chords, bass, tune, arpeggio, drums
    std::array<Id, 8> channels {};                                   // chords, bass, tune, arpeggio, kick, clap, hat, open
    Id pattern = 0;
    int song = -1;
    bool started = false, listening = false;
    juce::String heard;
};
HouseState& hs()
{
    static HouseState s;
    if (! s.started)
    {
        s.started = true;
        s.wish.seed = fresh();
    }
    return s;
}

class ChordCard final : public juce::Button
{
public:
    ChordCard() : juce::Button ("chord") {}
    gen::Chord chord;
    bool kept = false;
    int bar = 0;
    std::vector<int> keys;
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (3);
        drawGloss (g, r, 8, kept ? col::warn.withMultipliedBrightness (0.5f) : col::panelLight, over || down);
        g.setColour (col::textSoft);
        g.setFont (uiFont (11));
        g.drawText (juce::String (bar + 1) + (kept ? "  kept" : ""), r.reduced (7, 3), juce::Justification::topLeft);
        g.setColour (col::white);
        g.setFont (uiFont (juce::jlimit (13.0f, 26.0f, r.getHeight() * 0.28f), true));
        g.drawFittedText (chord.name(), r.reduced (4, 14).toNearestInt(), juce::Justification::centred, 1, 0.6f);
        // a little keyboard: two octaves and a half from C3
        const auto k = r.reduced (6, 5).removeFromBottom (std::min (18.0f, r.getHeight() * 0.22f));
        for (int i = 48; i < 84; ++i)
        {
            const bool on = std::find (keys.begin(), keys.end(), i) != keys.end();
            g.setColour (on ? col::greenLight : juce::MidiMessage::isMidiNoteBlack (i) ? col::black : col::white.withAlpha (0.25f));
            g.fillRect (k.getX() + k.getWidth() * (float) (i - 48) / 36, k.getY(), k.getWidth() / 36 - 0.7f, k.getHeight());
        }
    }
};

class HousePage final : public Page, private juce::Timer
{
public:
    HousePage (Studio& s, Shell& sh) : Page (s, sh, "House", Icon::note, 0xff00d9ff)
    {
        for (auto* c :
             std::initializer_list<juce::Component*> { &style, &key, &scale, &rhythm, &voicing, &size, &bars, &busy, &surprise, &idea, &listen, &play, &gaps, &rack, &midi, &song })
            addAndMakeVisible (c);
        const auto& w = hs().wish;
        style.setTitle ("Style");
        style.setTooltip ("What kind of house");
        for (int i = 0; i < (int) gen::HouseStyle::count; ++i) style.addItem (gen::houseStyleName ((gen::HouseStyle) i), i + 1);
        key.setTitle ("Key");
        key.setTooltip ("The key");
        for (int i = 0; i < 12; ++i) key.addItem (gen::keyName (i), i + 1);
        scale.setTitle ("Scale");
        scale.setTooltip ("The scale");
        for (int i = 0; i < (int) gen::Scale::count; ++i) scale.addItem (gen::scaleName ((gen::Scale) i), i + 1);
        rhythm.setTitle ("Rhythm");
        rhythm.setTooltip ("How the chords are struck");
        for (int i = 0; i < (int) gen::Rhythm::count; ++i) rhythm.addItem (gen::rhythmName ((gen::Rhythm) i), i + 1);
        voicing.setTitle ("Voicing");
        voicing.setTooltip ("How the notes of a chord are spread");
        for (int i = 0; i < (int) gen::Voicing::count; ++i) voicing.addItem (gen::voicingName ((gen::Voicing) i), i + 1);
        size.setTitle ("Richness");
        size.setTooltip ("How many notes to a chord");
        size.addItemList ({ "Triads", "Sevenths", "Ninths", "Elevenths" }, 1);
        bars.setTitle ("Bars");
        bars.setTooltip ("How long the progression is");
        for (int b : { 2, 4, 8, 16 }) bars.addItem (juce::String (b) + " bars", b);
        style.setSelectedId ((int) w.style + 1, juce::dontSendNotification);
        key.setSelectedId (w.root + 1, juce::dontSendNotification);
        scale.setSelectedId ((int) w.scale + 1, juce::dontSendNotification);
        rhythm.setSelectedId ((int) w.rhythm + 1, juce::dontSendNotification);
        voicing.setSelectedId ((int) w.voicing + 1, juce::dontSendNotification);
        size.setSelectedId (w.size - 2, juce::dontSendNotification);
        bars.setSelectedId (w.bars, juce::dontSendNotification);
        style.onChange = [this] { hs().wish.style = (gen::HouseStyle) (style.getSelectedId() - 1), changed(); };
        key.onChange = [this]
        {
            hs().wish.root = key.getSelectedId() - 1;
            tellKey (studio, hs().wish.root, hs().wish.scale);
            newKey();
        };
        scale.onChange = [this]
        {
            hs().wish.scale = (gen::Scale) (scale.getSelectedId() - 1);
            tellKey (studio, hs().wish.root, hs().wish.scale);
            newKey();
        };
        rhythm.onChange = [this] { hs().wish.rhythm = (gen::Rhythm) (rhythm.getSelectedId() - 1), changed(); };
        voicing.onChange = [this] { hs().wish.voicing = (gen::Voicing) (voicing.getSelectedId() - 1), changed(); };
        size.onChange = [this] { hs().wish.size = size.getSelectedId() + 2, changed(); };
        bars.onChange = [this] { hs().wish.bars = bars.getSelectedId(), changed(); };
        const auto slide = [this] (juce::Slider& x, const char* name, const char* tip, float* v)
        {
            x.setTitle (name);
            x.setTooltip (tip);
            x.setSliderStyle (juce::Slider::LinearHorizontal);
            x.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            x.setRange (0, 1, 0);
            x.setValue (*v, juce::dontSendNotification);
            x.onValueChange = [this, &x, v]
            {
                *v = (float) x.getValue();
                join = "slide";
                changed();
                join = {};
            };
        };
        slide (busy, "Busy", "How much happens", &hs().wish.busy);
        slide (surprise, "Surprise", "How far it strays from the usual", &hs().wish.surprise);
        idea.setColour (juce::TextButton::buttonColourId, col::green);
        idea.setTooltip ("Another idea. Chords that are kept stay");
        idea.getProperties().set ("navFirst", true);
        idea.onClick = [this]
        {
            hs().wish.seed = fresh();
            changed();
        };
        listen.setClickingTogglesState (true);
        listen.setColour (juce::TextButton::buttonOnColourId, col::warn);
        listen.setToggleState (hs().listening, juce::dontSendNotification);
        listen.setTooltip ("Finds the key of your song, and chooses chords that go with the notes at the playhead");
        listen.onClick = [this]
        {
            hs().listening = listen.getToggleState();
            if (hs().listening)
                hear();
            else
                hs().wish.around.clear();
            changed();
        };
        play.setTooltip ("Play or stop the idea, round and round");
        play.onClick = [this]
        {
            if (isMine())
            {
                studio.stop();
                return;
            }
            if (studio.isRecording() && (studio.engine.isPlaying() || studio.engine.isCountingIn()))
            {
                studio.toast ("Something is being recorded. Stop that first");
                return;
            }
            put (true);
            studio.setSongMode (false);
            if (! studio.engine.isPlaying()) studio.togglePlay();
        };
        setThemedColour (gaps, juce::TextButton::buttonColourId, 0xffff2e97);
        gaps.setTooltip ("Finds the bars of your song with nothing but drums, and fills them with chords and bass in the key of your song");
        gaps.onClick = [this] { fillGaps(); };
        rack.setTooltip ("See and change the notes");
        rack.onClick = [this]
        {
            put (true);
            shell.showPage ("Rack");
        };
        setThemedColour (song, juce::TextButton::buttonColourId, 0xffff2e97);
        song.setTooltip ("Lays the idea out as a song in parts: a club song, drops, pop, short, or like the song on a deck of CD Blade");
        song.onClick = [this]
        {
            juce::PopupMenu m;
            addShapes (m, studio, 1);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (song).withDeletionCheck (*this),
                             [this] (int r)
                             {
                                 if (r == 0) return;
                                 put (true);
                                 buildFrom (studio, shell, hs().pattern, r - 1);
                             });
        };
        midi.setTooltip ("Saves the idea as a MIDI file, for any other program");
        midi.onClick = [this] { saveMidi(); };
        const char* const names[] = { "Chords", "Bass", "Tune", "Arpeggio", "Drums" };
        for (int i = 0; i < 5; ++i)
        {
            uses[i].setButtonText (names[i]);
            uses[i].setTooltip ("Use this part");
            uses[i].setToggleState (hs().use[(size_t) i], juce::dontSendNotification);
            uses[i].onClick = [this, i]
            {
                hs().use[(size_t) i] = uses[i].getToggleState();
                changed();
            };
            addAndMakeVisible (uses[i]);
        }
        show();
    }
    ~HousePage() override { quiet(); }
    juce::String help() const override { return "Click a chord to hear and keep it, right-click to choose another. Fill gaps writes chords where your song has none."; }
    void refresh() override
    {
        mine();
        for (auto& c : hs().channels)
            if (c != 0 && studio.doc.get().channel (c) == nullptr) c = 0;
        if (! studio.doc.get().pattern (hs().pattern)) hs().pattern = 0;
        if (takeKey (studio, hs().wish.root, hs().wish.scale))
        {
            key.setSelectedId (hs().wish.root + 1, juce::dontSendNotification);
            scale.setSelectedId ((int) hs().wish.scale + 1, juce::dontSendNotification);
            if (hs().pattern == 0) newKey();
        }
    }
    void tick() override { play.setButtonText (isMine() ? "Stop" : "Play it"); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 8);
        fitRow (r.removeFromTop (36), { { &style, 130 }, { &key, 66 }, { &scale, 120 }, { &size, 104 }, { &bars, 84 } }, { { &listen, 150 } });
        fitRow (r.removeFromTop (36), { { &rhythm, 160 }, { &voicing, 140 }, { nullptr, 46 }, { &busy, 100 }, { nullptr, 70 }, { &surprise, 100 } }, {});
        labels[0] = busy.getBounds().withWidth (44).translated (-46, 0);
        labels[1] = surprise.getBounds().withWidth (68).translated (-70, 0);
        status = r.removeFromTop (20);
        auto foot = r.removeFromBottom (46);
        fitRow (foot, { { &idea, 130 }, { &play, 90 }, { &rack, 96 }, { &midi, 96 } }, { { &song, 130 }, { &gaps, 110 } });
        r.removeFromBottom (4);
        auto parts = r.removeFromBottom (std::max (110, r.getHeight() * 42 / 100));
        r.removeFromBottom (6);
        const int n = (int) cards.size(),
                  cols = n <= 4   ? std::max (1, n)
                         : n <= 8 ? 4
                                  : 8,
                  rowsN = std::max (1, (n + cols - 1) / cols), w = r.getWidth() / std::max (1, cols), h = r.getHeight() / rowsN;
        for (int i = 0; i < n; ++i) cards[(size_t) i]->setBounds (r.getX() + i % cols * w, r.getY() + i / cols * h, w, h);
        const int each = parts.getHeight() / 5;
        for (int i = 0; i < 5; ++i)
        {
            auto row = parts.removeFromTop (each);
            uses[i].setBounds (row.removeFromLeft (110));
            lanes[i] = row.reduced (2);
        }
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (col::ink);
        g.setFont (uiFont (14, true));
        g.drawText ("Busy", labels[0], juce::Justification::centredRight);
        g.drawText ("Surprise", labels[1], juce::Justification::centredRight);
        g.setFont (uiFont (13));
        g.setColour (hs().listening ? col::warn : col::textSoft);
        g.drawFittedText (hs().listening ? hs().heard : juce::String ("Click a chord to hear and keep it; right-click for another."), status, juce::Justification::centredLeft, 1,
                          0.8f);
        const Tick length = studio.doc.get().barLength() * hs().wish.bars;
        std::vector<Note> drums;
        for (auto& [l, k] : { std::pair (&now.kick, 60), { &now.clap, 64 }, { &now.hat, 68 }, { &now.open, 72 } })
            for (auto n : *l)
            {
                n.key = k;
                drums.push_back (n);
            }
        const std::vector<Note>* all[] = { &now.chordNotes, &now.bass, &now.melody, &now.arp, &drums };
        static const juce::uint32 c[] = { 0xff00d9ff, 0xff9dff00, 0xffff2e97, 0xffb14cff, 0xffffb000 };
        for (int i = 0; i < 5; ++i) drawNotes (g, lanes[i].toFloat(), *all[i], length, col::themed (c[i]).withAlpha (hs().use[(size_t) i] ? 1.0f : 0.25f));
    }

private:
    void mine()
    {
        if (hs().song == studio.songNumber) return;
        hs().song = studio.songNumber;
        hs().channels.fill (0);
        hs().pattern = 0;
        hs().wish.around.clear();
        hs().wish.kept.clear();
        for (auto& c : cards) c->kept = false;
        hs().listening = false;
        listen.setToggleState (false, juce::dontSendNotification);
    }
    bool isMine() const { return studio.engine.isPlaying() && ! studio.isSongMode() && hs().pattern != 0 && studio.pattern == hs().pattern; }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 8 || e.mods.isRightButtonDown()) return;
        for (auto& l : lanes)
            if (l.contains (e.getMouseDownPosition()))
            {
                if (auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this); dc == nullptr || dc->isDragAndDropActive()) return;
                put();
                startDrag (studio, *this, "pattern:" + juce::String (hs().pattern));
                return;
            }
    }
    void newKey()
    {
        // chords that were kept belong to the old key
        hs().wish.kept.clear();
        changed();
    }
    void changed()
    {
        show();
        if (hs().pattern != 0 && studio.doc.get().pattern (hs().pattern)) put();
    }
    void show()
    {
        auto& w = hs().wish;
        w.beatsPerBar = studio.doc.get().beatsPerBar;
        now = gen::house (w);
        const auto keys = gen::voice (now.chords, w.voicing);
        while (cards.size() > now.chords.size()) cards.pop_back();
        while (cards.size() < now.chords.size())
        {
            cards.push_back (std::make_unique<ChordCard>());
            auto* c = cards.back().get();
            c->setTooltip ("Click to hear and keep it, again to let it go. Right-click to choose another chord");
            c->onClick = [this, c]
            {
                if (juce::ModifierKeys::currentModifiers.isRightButtonDown())
                {
                    chordMenu (*c);
                    return;
                }
                playKeys (c->keys);
                auto& k = hs().wish.kept;
                if (k.size() <= (size_t) c->bar) k.resize ((size_t) c->bar + 1);
                if (k[(size_t) c->bar])
                    k[(size_t) c->bar].reset();
                else
                    k[(size_t) c->bar] = c->chord;
                c->kept = k[(size_t) c->bar].has_value();
                c->repaint();
            };
            addAndMakeVisible (*c);
        }
        for (size_t i = 0; i < cards.size(); ++i)
        {
            cards[i]->bar = (int) i;
            cards[i]->chord = now.chords[i];
            cards[i]->keys = keys[i];
            cards[i]->kept = i < w.kept.size() && w.kept[i].has_value();
            cards[i]->setTitle (now.chords[i].name());
            cards[i]->repaint();
        }
        resized();
        repaint();
    }
    void chordMenu (ChordCard& c)
    {
        juce::PopupMenu m, rich;
        const auto& w = hs().wish;
        std::vector<gen::Chord> choice;
        for (int d = 0; d < 7; ++d) choice.push_back (gen::chordOn (d, w.root, w.scale, w.size));
        for (int d = 0; d < 7; ++d)
            for (int n = 3; n <= 6; ++n) choice.push_back (gen::chordOn (d, w.root, w.scale, n));
        // and some from outside: the major and the minor on every note
        juce::PopupMenu outside;
        for (int k = 0; k < 12; ++k)
            for (bool minor : { false, true })
            {
                choice.push_back ({ k, minor ? std::vector<int> { 0, 3, 7, 10 } : std::vector<int> { 0, 4, 7, 11 } });
                outside.addItem ((int) choice.size(), choice.back().name());
            }
        for (int i = 0; i < 7; ++i) m.addItem (i + 1, choice[(size_t) i].name());
        for (int i = 7; i < 35; ++i) rich.addItem (i + 1, choice[(size_t) i].name());
        m.addSubMenu ("Plainer and richer", rich);
        m.addSubMenu ("From outside the key", outside);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (c),
                         [safe = juce::Component::SafePointer<HousePage> (this), choice, bar = c.bar] (int r)
                         {
                             if (safe == nullptr || r <= 0 || r > (int) choice.size()) return;
                             auto& k = hs().wish.kept;
                             if (k.size() <= (size_t) bar) k.resize ((size_t) bar + 1);
                             k[(size_t) bar] = choice[(size_t) r - 1];
                             safe->changed();
                             if (bar < (int) safe->cards.size()) safe->playKeys (safe->cards[(size_t) bar]->keys);
                         });
    }
    void timerCallback() override { quiet(); }
    void quiet()
    {
        for (int k : sounding) studio.engine.noteOff (heardOn, k);
        sounding.clear();
        stopTimer();
    }
    void playKeys (const std::vector<int>& keys)
    {
        quiet();
        if (hs().channels[0] == 0) put();
        heardOn = hs().channels[0];
        for (int k : keys) studio.engine.noteOn (heardOn, k, 0.7f);
        sounding = keys;
        startTimer (700);      // also when another section is shown meanwhile
    }
    // ---- the song as it is
    void hear()
    {
        const auto& p = studio.doc.get();
        std::vector<std::pair<int, double>> all;
        const int songBars = (int) juce::jlimit<Tick> (1, 400, (p.songLength() + p.barLength() - 1) / p.barLength());
        for (auto& b : keysAround (p, 0, songBars, hs().channels[0])) all.insert (all.end(), b.begin(), b.end());
        // nothing in the playlist yet: the pattern that is open
        auto around = keysAround (p, (Tick) (studio.engine.getBeat() / p.beatsPerBar) * p.barLength(), hs().wish.bars, hs().channels[0]);
        if (all.empty())
            if (const auto pat = studio.selectedPattern(); pat && pat->id != hs().pattern)
                for (auto& [ch, notes] : pat->notes)
                {
                    const auto* c = p.channel (ch);
                    if (c == nullptr || c->inst.kind == DeviceKind::drums || c->inst.kind == DeviceKind::slicer) continue;
                    for (auto& n : notes)
                    {
                        all.push_back ({ n.key, (double) n.length / kPpq });
                        for (size_t b = 0; b < around.size(); ++b)
                            if ((n.start / p.barLength()) % std::max<Tick> (1, pat->length / p.barLength()) == (Tick) b % std::max<Tick> (1, pat->length / p.barLength()))
                                around[b].push_back (all.back());
                    }
                }
        const auto k = gen::findKey (all);
        if (k.root < 0)
        {
            hs().heard = "There are no notes in your song yet, so there is nothing to go by.";
            hs().wish.around.clear();
            return;
        }
        hs().wish.root = k.root;
        hs().wish.scale = k.scale;
        hs().wish.around = around;
        hs().wish.kept.clear();
        key.setSelectedId (k.root + 1, juce::dontSendNotification);
        scale.setSelectedId ((int) k.scale + 1, juce::dontSendNotification);
        tellKey (studio, k.root, k.scale);
        hs().heard = "Your song sounds like " + gen::keyName (k.root) + " " + gen::scaleName (k.scale).toLowerCase() + (k.sure < 0.25f ? " (not very sure)" : "") +
                     ". The chords are chosen to go with it from the playhead on.";
    }
    Id trackNamed (Project& p, const juce::String& name) const
    {
        for (auto& t : p.tracks)
            if (t.name == name) return t.id;
        return p.addTrack (name).id;
    }
    void makeChannels (Project& p)
    {
        auto& s = hs();
        const Id drums = trackNamed (p, "House drums"), bass = trackNamed (p, "House bass"), music = trackNamed (p, "House chords");
        if (auto* t = p.track (music); t != nullptr && t->fx.empty())
        {
            auto c = p.makeDevice (DeviceKind::compressor);
            c.sidechain = drums;
            c.params[0] = -26;
            auto v = p.makeDevice (DeviceKind::reverb);
            setByName (v, { { "mix", 0.2f } });
            p.track (music)->fx = { c, v };
        }
        struct New
        {
            const char* name;
            DeviceKind kind;
            Id track;
            float gain;
            std::vector<float> params;
        };
        const New all[] = { { "House chords", DeviceKind::synth, music, 0.42f, { 0, 0, 0.5f, 0, 14, 3, 0, 0, 2200, 0.12f, 0.35f, 300, 2, 350, 0.35f, 220, 0, 0, 0.5f } },
                            { "House bass", DeviceKind::synth, bass, 0.6f, { 1, 3, 0.4f, 0, 4, 1, 0.5f, 0, 600, 0.2f, 0.35f, 180, 1, 250, 0.4f, 60, 0, 1, 0.8f } },
                            { "House tune", DeviceKind::synth, music, 0.35f, { 2, 0, 0.3f, 12, 8, 2, 0, 0, 4500, 0.15f, 0.3f, 250, 3, 300, 0.4f, 260, 0, 0, 0.5f } },
                            { "House arpeggio", DeviceKind::synth, music, 0.3f, { 1, 0, 0.4f, 0, 6, 1, 0, 0, 3000, 0.3f, 0.5f, 120, 1, 140, 0.1f, 120, 0, 0, 0.5f } },
                            { "House kick", DeviceKind::drums, drums, 0.8f, {} },
                            { "House clap", DeviceKind::drums, drums, 0.5f, {} },
                            { "House hat", DeviceKind::drums, drums, 0.3f, {} },
                            { "House open hat", DeviceKind::drums, drums, 0.32f, {} } };
        static constexpr float type[] = { 0, 2, 3, 4 };
        for (size_t i = 0; i < 8; ++i)
        {
            if (p.channel (s.channels[i]) != nullptr) continue;
            auto& c = p.addChannel (all[i].kind, all[i].name);
            c.track = all[i].track;
            c.gain = all[i].gain;
            if (all[i].kind == DeviceKind::drums)
                c.inst.params[0] = type[i - 4];
            else if (all[i].params.size() == c.inst.params.size())
                c.inst.params = all[i].params;
            s.channels[i] = c.id;
        }
    }
    void write (Project& p, Id pattern, const gen::HouseIdea& idea_, int count, const std::array<bool, 5>& use)
    {
        auto* x = p.editPattern (pattern);
        if (x == nullptr) return;
        x->length = p.barLength() * count;
        const std::vector<Note>* all[] = { &idea_.chordNotes, &idea_.bass, &idea_.melody, &idea_.arp, &idea_.kick, &idea_.clap, &idea_.hat, &idea_.open };
        for (size_t i = 0; i < 8; ++i)
        {
            const Id ch = hs().channels[i];
            if (use[std::min<size_t> (4, i)])
                x->notes[ch] = *all[i];
            else
                x->notes.erase (ch);
        }
    }
    void put (bool choose = false)
    {
        mine();
        auto& s = hs();
        const bool first = s.pattern == 0;
        studio.doc.edit (
            "House idea",
            [&] (Project& p)
            {
                if (first && p.songLength() == 0) p.bpm = 124;
                makeChannels (p);
                if (s.pattern == 0 || ! p.pattern (s.pattern)) s.pattern = p.addPattern ("House idea").id;
                write (p, s.pattern, now, s.wish.bars, s.use);
            },
            join);
        if (choose && studio.pattern != s.pattern) studio.selectPattern (s.pattern);      // only then: something else may be playing
    }
    void fillGaps()
    {
        mine();
        const auto& p0 = studio.doc.get();
        const Tick bar = p0.barLength();
        const int songBars = (int) std::min<Tick> (400, p0.songLength() / bar);
        if (songBars < 1)
        {
            studio.toast ("The playlist is empty, so there is nothing to fill. Press Play it for an idea instead");
            return;
        }
        auto around = keysAround (p0, 0, songBars, 0);
        // audio may be music too: its bars are left alone
        std::vector<bool> taken ((size_t) songBars);
        for (auto& l : p0.lanes)
            for (auto& c : l.clips)
                if (c.type == ClipType::audio && ! c.mute && ! l.mute && ! Studio::isTake (c))
                    for (Tick b = c.start / bar; b < std::min<Tick> (songBars, (c.start + c.length + bar - 1) / bar); ++b) taken[(size_t) std::max<Tick> (0, b)] = true;
        std::vector<std::pair<int, double>> all;
        for (auto& b : around) all.insert (all.end(), b.begin(), b.end());
        auto w = hs().wish;
        if (const auto k = gen::findKey (all); k.root >= 0)
        {
            w.root = k.root;
            w.scale = k.scale;
        }
        w.kept.clear();
        w.around.clear();
        std::vector<std::pair<int, int>> runs;      // bar, length
        for (int b = 0; b < songBars; ++b)
            if (around[(size_t) b].empty() && ! taken[(size_t) b])
            {
                if (! runs.empty() && runs.back().first + runs.back().second == b && runs.back().second < 16)
                    ++runs.back().second;
                else
                    runs.push_back ({ b, 1 });
            }
        if (runs.empty())
        {
            studio.toast ("There are no gaps: every bar of the song has notes or audio in it");
            return;
        }
        int filled = 0;
        studio.doc.edit ("Fill gaps",
                         [&] (Project& p)
                         {
                             makeChannels (p);
                             auto& lane = p.addLane ("House ideas");
                             const Id laneId = lane.id;
                             for (auto& [from, length] : runs)
                             {
                                 w.bars = length;
                                 w.beatsPerBar = p.beatsPerBar;
                                 auto idea_ = gen::house (w);
                                 const Id id = p.addPattern ("House fill " + juce::String (from + 1)).id;
                                 write (p, id, idea_, length, { true, true, hs().use[2], hs().use[3], false });
                                 p.lane (laneId)->clips.push_back (p.makePatternClip (id, from * bar));
                                 filled += length;
                                 // the next gap goes on from here, with another turn
                                 ++w.seed;
                             }
                         });
        studio.setSongMode (true);
        studio.toast (juce::String (filled) + (filled == 1 ? " bar" : " bars") + " filled, in " + gen::keyName (w.root) + " " + gen::scaleName (w.scale).toLowerCase() +
                      ". They are on the lane House ideas");
        shell.showPage ("Playlist");
    }
    void saveMidi()
    {
        juce::MidiFile f;
        f.setTicksPerQuarterNote ((int) kPpq);
        const std::pair<const char*, const std::vector<Note>*> all[] = { { "Chords", &now.chordNotes }, { "Bass", &now.bass }, { "Tune", &now.melody }, { "Arpeggio", &now.arp } };
        int ch = 1;
        for (auto& [name, notes] : all)
        {
            juce::MidiMessageSequence s;
            s.addEvent (juce::MidiMessage::textMetaEvent (3, name));
            if (ch == 1) s.addEvent (juce::MidiMessage::tempoMetaEvent ((int) (60000000.0 / studio.doc.get().bpm)));
            for (auto& n : *notes)
            {
                s.addEvent (juce::MidiMessage::noteOn (ch, n.key, n.velocity), (double) n.start);
                s.addEvent (juce::MidiMessage::noteOff (ch, n.key), (double) (n.start + n.length));
            }
            s.updateMatchedPairs();
            f.addTrack (s);
            ++ch;
        }
        chooser = std::make_unique<juce::FileChooser> ("Save the idea as MIDI", studio.projectFolder().getChildFile ("House idea.mid"), "*.mid");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe = juce::Component::SafePointer<HousePage> (this), f] (const juce::FileChooser& c)
                              {
                                  if (safe == nullptr || c.getResult() == juce::File()) return;
                                  const auto file = c.getResult().withFileExtension ("mid");
                                  juce::TemporaryFile temp (file);
                                  bool good = false;
                                  {
                                      juce::FileOutputStream out (temp.getFile());
                                      good = out.openedOk() && f.writeTo (out);
                                  }
                                  good = good && temp.overwriteTargetFileWithTemporary();
                                  safe->studio.toast (good ? "Saved " + file.getFileName() : juce::String ("It could not be saved there"), ! good);
                              });
    }
    juce::String join;      // a slider on its way is one step of undo
    juce::ComboBox style, key, scale, rhythm, voicing, size, bars;
    juce::Slider busy, surprise;
    juce::TextButton idea { "New idea" }, listen { "Listen to my song" }, play { "Play it" }, gaps { "Fill gaps" }, rack { "To the rack" }, midi { "Save MIDI" },
        song { "Build a song" };
    juce::ToggleButton uses[5];
    std::vector<std::unique_ptr<ChordCard>> cards;
    gen::HouseIdea now;
    juce::Rectangle<int> labels[2], status, lanes[5];
    std::vector<int> sounding;
    Id heardOn = 0;
    std::unique_ptr<juce::FileChooser> chooser;
};
}

std::unique_ptr<Page> makeDubstepPage (Studio& s, Shell& sh)
{
    return std::make_unique<DubstepPage> (s, sh);
}
std::unique_ptr<Page> makeHousePage (Studio& s, Shell& sh)
{
    return std::make_unique<HousePage> (s, sh);
}
}
