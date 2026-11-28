// The tune section of Vocals: a voice pulled to the notes of a key, and what finds that key.
#include "App/Pages.h"
#include "Engine/DeckWords.h"
#include "Engine/Tune.h"
#include "Host/Loopback.h"
#include <thread>

namespace lb
{
namespace
{
class TunePanel final : public juce::Component, public DropHints, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget, private juce::Timer
{
public:
    TunePanel (Studio& s, Shell& sh) : studio (s), shell (sh)
    {
        const auto button = [this] (juce::TextButton& b, const juce::String& tip, std::function<void()> f)
        {
            b.setTooltip (tip);
            b.onClick = std::move (f);
            addAndMakeVisible (b);
        };
        button (onOff, "Puts tuning on this voice, or takes it off", [this] { toggle(); });
        static const char* const names[] = { "Natural", "Pop", "Tight", "Robot" };
        static const char* const tips[] = { "Gentle: helps, and nobody notices", "Clean and modern", "Every note straight", "Hard steps: the effect everyone knows" };
        for (int i = 0; i < 4; ++i)
        {
            presets[i].setButtonText (names[i]);
            button (presets[i], tips[i], [this, i] { preset (i); });
        }
        for (int i = 0; i < 12; ++i) key.addItem (noteName (i), i + 1);
        key.setTitle ("Key");
        key.setTooltip ("The key to sing in: set it by hand, or let it be found below");
        key.onChange = [this] { set (kTuneKey, (float) key.getSelectedItemIndex()); };
        for (auto& c : juce::StringArray::fromTokens (kindInfo (DeviceKind::tune).params[kTuneScale].choices, "|", "")) scale.addItem (c, scale.getNumItems() + 1);
        scale.setTitle ("Scale");
        scale.setTooltip ("Which notes are allowed");
        scale.onChange = [this] { set (kTuneScale, (float) scale.getSelectedItemIndex()); };
        addAndMakeVisible (key);
        addAndMakeVisible (scale);
        static constexpr int params[] = { kTuneSpeed, kTuneHuman, kTuneFlex, kTuneAmount, kTuneVibrato, kTuneShift, kTuneFormant, kTuneMix };
        static const char* const words[] = { "How quickly a note is pulled into place. 0 is at once: the robot. 50 and more keeps slides and vibrato",
                                             "Held notes are pulled more slowly, so that they live",
                                             "Leaves alone what is far from any note: bends and slides",
                                             "How far notes are pulled: 100% all the way",
                                             "Adds a vibrato to held notes",
                                             "Higher or lower, in semitones",
                                             "The size of the voice: lower sounds bigger, higher smaller. The notes stay",
                                             "How much is the tuned voice, how much the voice as it was" };
        for (int i = 0; i < 8; ++i)
        {
            const auto& info = kindInfo (DeviceKind::tune).params[(size_t) params[i]];
            auto k = std::make_unique<Item>();
            k->param = params[i];
            k->name = info.name;
            k->knob = std::make_unique<Knob> (info.name, 0, 1, info.toNorm (info.def));
            k->knob->setTooltip (words[i]);
            auto* raw = k.get();
            k->knob->onValueChange = [this, raw] { set (raw->param, kindInfo (DeviceKind::tune).params[(size_t) raw->param].fromNorm ((float) raw->knob->getValue())); };
            addAndMakeVisible (*k->knob);
            knobs.push_back (std::move (k));
        }
        for (int i = 0; i < 12; ++i)
        {
            notes[i].setTitle ("Note " + noteName (i));
            notes[i].setTooltip (noteName (i) + ": click to leave this note out, or let it in again");
            notes[i].onClick = [this, i] { set (kTuneNotes + i, value (kTuneNotes + i) > 0.5f ? 0.0f : 1.0f); };
            notes[i].paint_ = [this, i] (juce::Graphics& g, juce::Rectangle<float> r, bool over) { paintNote (g, r, i, over); };
            addAndMakeVisible (notes[i]);
        }
        // ---- the key finder
        button (song, "Listens to what Loopblade plays: press it, then play your song", [this] { listen (1); });
        button (others, "Listens to other programs: a beat on YouTube, a player", [this] { listen (2); });
        button (file, "Finds the key of a file. You can also drop one here, or an audio clip", [this] { choose(); });
        button (send, "Gives the key to every tuner in this song: Loopblade's own, and pitch plug-ins whose controls are called Key and Scale", [this] { sendAll(); });
        button (tempo, "Gives the tempo that was found to your song", [this] { useTempo(); });
        button (changes, "Writes the changes of key into the song, so that this voice follows them. They begin at the playhead", [this] { writeChanges(); });
        button (relative, "The other key with the same notes", [this] { useRelative(); });
        send.setColour (juce::TextButton::buttonColourId, col::green);
        setTitle ("Tune");
        startTimerHz (20);
    }
    ~TunePanel() override
    {
        stopTimer();
        studio.audio.songTap.stop();
        ear.stop();
        quit = true;
        if (worker.joinable()) worker.join();
    }
    void setLane (Id l)
    {
        if (l == lane) return;
        lane = l;
        trail.clear();
        repaint();
    }
    void refresh() { repaint(); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 8);
        auto top = r.removeFromTop (36);
        fitRow (top, { { &onOff, 110 }, { &key, 66 }, { &scale, 150 } }, { { &presets[3], 72 }, { &presets[2], 72 }, { &presets[1], 72 }, { &presets[0], 76 } });
        auto find = r.removeFromBottom (juce::jlimit (84, 104, r.getHeight() / 4));
        r.removeFromBottom (6);
        findBox = find;
        find = find.reduced (8, 6);
        auto row = find.removeFromBottom (34);
        fitRow (row, { { &song, 92 }, { &others, 110 }, { &file, 74 } }, { { &send, 120 }, { &changes, 110 }, { &tempo, 90 }, { &relative, 84 } });
        findText = find;
        auto kb = r.removeFromBottom (juce::jlimit (34, 60, r.getHeight() / 5));
        const int w = kb.getWidth() / 12;
        for (int i = 0; i < 12; ++i) notes[i].setBounds (kb.removeFromLeft (i == 11 ? kb.getWidth() : w).reduced (2, 4));
        auto low = r.removeFromBottom (juce::jlimit (70, 92, r.getHeight() / 2));
        const int n = (int) knobs.size(), kw = low.getWidth() / n;
        for (auto& k : knobs)
        {
            auto c = low.removeFromLeft (kw);
            k->label = c.removeFromBottom (15);
            k->text = c.removeFromBottom (14);
            const int size = std::max (20, std::min ({ c.getWidth(), c.getHeight(), 56 }));
            k->knob->setBounds (c.withSizeKeepingCentre (size, size));
        }
        graph = r.withTrimmedBottom (4).withTrimmedTop (4);
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 8);
        const auto* m = model();
        paintGraph (g, m != nullptr);
        g.setFont (uiFont (12));
        for (auto& k : knobs)
        {
            const auto& info = kindInfo (DeviceKind::tune).params[(size_t) k->param];
            g.setColour (m != nullptr ? col::text : col::textSoft);
            g.drawFittedText (k->name, k->label, juce::Justification::centred, 1, 0.6f);
            g.setColour (col::textSoft);
            g.drawFittedText (info.text (value (k->param)), k->text, juce::Justification::centred, 1, 0.6f);
        }
        // ---- what was heard
        drawInset (g, findBox.toFloat(), 6);
        g.setColour (col::text);
        g.setFont (uiFont (16, true));
        juce::String t, small;
        if (working)
            t = "Listening to it...";
        else if (heard.key.key >= 0)
        {
            t = keyWords (heard.key.key, heard.key.minor) + "   " + juce::String (juce::roundToInt (heard.key.sure * 100)) + "% sure";
            small = "Same notes: " + keyWords ((heard.key.key + (heard.key.minor ? 3 : 9)) % 12, ! heard.key.minor) + "     or " +
                    keyWords (heard.key.second, heard.key.secondMinor) + (heard.bpm > 0 ? "     " + juce::String (heard.bpm, 1) + " BPM" : juce::String()) +
                    "     tuned to A = " + juce::String (heard.ref, 1) + " Hz";
            if (heard.parts.size() > 1) small << "     " << juce::String ((int) heard.parts.size() - 1) << (heard.parts.size() == 2 ? " change of key" : " changes of key");
        }
        else
            t = mode != 0 ? "Listening. Play something for ten seconds or more" : "Which key? Let it listen, drop a file here, or set it by hand above";
        if (mode != 0 && seconds() > 0) t << "   (" << juce::String (juce::roundToInt (std::min (99.0, seconds()))) << " s heard)";
        auto area = findText;
        g.drawFittedText (t, area.removeFromTop (area.getHeight() / 2), juce::Justification::centredLeft, 1, 0.7f);
        g.setColour (col::textSoft);
        g.setFont (uiFont (13));
        g.drawFittedText (small, area, juce::Justification::centredLeft, 1, 0.6f);
    }
    // ---- files
    bool isInterestedInFileDrag (const juce::StringArray& f) override { return f.size() == 1 && isSoundFile (f[0]); }
    void filesDropped (const juce::StringArray& f, int, int) override { hearFile (juce::File (f[0])); }
    bool isInterestedInDragSource (const SourceDetails& d) override { return isDrop (d.description, "file clip slot"); }
    void itemDropped (const SourceDetails& d) override
    {
        const auto f = readDrop (studio, d.description).files;
        if (! f.isEmpty()) hearFile (juce::File (f[0]));
    }
    juce::String dropHint (const juce::String& what, juce::Point<int>) override { return readDrop (studio, what).files.isEmpty() ? juce::String() : juce::String ("Find its key"); }
    void hearFile (const juce::File& f)
    {
        stopListening();
        name = f.getFileName();
        start (
            [f, this]
            {
                juce::AudioFormatManager fm;
                fm.registerBasicFormats();
                const auto a = AssetPool::decode (fm, f, 44100, 44100 * 60 * 15);
                return a != nullptr && ! quit ? hearSong (*a, true) : KeyHeard();
            },
            true);
    }
    const KeyHeard& result() const { return heard; }
    bool isWorking() const { return working; }
    void give (const KeyHeard& h) { heard = h; }      // for tests

private:
    struct Item
    {
        int param = 0;
        juce::String name;
        std::unique_ptr<Knob> knob;
        juce::Rectangle<int> label, text;
    };
    struct NoteKey final : juce::Button
    {
        NoteKey() : juce::Button ({}) {}
        std::function<void (juce::Graphics&, juce::Rectangle<float>, bool)> paint_;
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            if (paint_) paint_ (g, getLocalBounds().toFloat(), over);
        }
    };
    struct Spot
    {
        float in = 0, out = 0;
    };
    Id track() const
    {
        const auto* l = studio.doc.get().lane (lane);
        return l != nullptr && l->track != 1 ? l->track : 0;
    }
    const DeviceModel* model() const
    {
        if (const auto* t = studio.doc.get().track (track()))
            for (auto& d : t->fx)
                if (d.kind == DeviceKind::tune) return &d;
        return nullptr;
    }
    float value (int param) const
    {
        const auto* m = model();
        return m != nullptr && param < (int) m->params.size() ? m->params[(size_t) param] : kindInfo (DeviceKind::tune).params[(size_t) param].def;
    }
    static void put (DeviceModel& d, int param, float v)
    {
        if (param < (int) d.params.size()) d.params[(size_t) param] = v;
    }
    void change (const juce::String& what, const std::function<void (DeviceModel&)>& f, const juce::String& merge = {})
    {
        if (model() == nullptr && ! add()) return;
        const Id id = model()->id;
        studio.doc.edit (
            what,
            [&] (Project& p)
            {
                if (auto* d = p.device (id)) f (*d);
            },
            merge);
        repaint();
    }
    void set (int param, float v)
    {
        change ("Tune", [=] (DeviceModel& d) { put (d, param, v); }, "tune" + juce::String (param));
    }
    bool add()
    {
        const Id t = track();
        if (t == 0)
        {
            studio.toast ("Press Set me up first, so that there is a voice to tune");
            return false;
        }
        studio.doc.edit ("Tune",
                         [&] (Project& p)
                         {
                             if (auto* x = p.track (t))
                             {
                                 // before everything else: it wants the plain voice; in the key of the song
                                 auto d = p.makeDevice (DeviceKind::tune);
                                 if (p.key >= 0)
                                 {
                                     put (d, kTuneKey, (float) p.key);
                                     put (d, kTuneScale, p.minor ? 1.0f : 0.0f);
                                 }
                                 x->fx.insert (x->fx.begin(), d);
                             }
                         });
        return model() != nullptr;
    }
    void toggle()
    {
        if (const auto* m = model())
            removeEffect (studio, m->id);
        else if (add())
            studio.toast ("This voice is tuned now. Set the key, or let it be found");
        repaint();
    }
    void preset (int i)
    {
        static constexpr float v[4][4] = { { 90, 0.5f, 0.4f, 0.8f }, { 35, 0.25f, 0.1f, 1 }, { 10, 0.1f, 0, 1 }, { 0, 0, 0, 1 } };
        change ("Tune sound",
                [i] (DeviceModel& d)
                {
                    put (d, kTuneSpeed, v[i][0]);
                    put (d, kTuneHuman, v[i][1]);
                    put (d, kTuneFlex, v[i][2]);
                    put (d, kTuneAmount, v[i][3]);
                    put (d, kTuneMix, 1);
                });
    }
    void paintNote (juce::Graphics& g, juce::Rectangle<float> r, int i, bool over)
    {
        const bool in = (tuneMask ((int) value (kTuneKey), (int) value (kTuneScale)) >> i & 1) != 0, on = value (kTuneNotes + i) > 0.5f;
        const bool sung = now > 0 && ((int) std::lround (now) % 12 + 12) % 12 == i;
        const auto c = sung ? col::white : in && on ? col::greenLight : col::silverDark;
        g.setColour (c.withAlpha (sung ? 0.9f : in && on ? (over ? 0.5f : 0.32f) : 0.12f));
        g.fillRoundedRectangle (r, 4);
        g.setColour (c.withAlpha (in && on ? 1.0f : 0.5f));
        g.drawRoundedRectangle (r.reduced (0.5f), 4, 1.4f);
        g.setColour (sung ? col::black : in && on ? col::white : col::textSoft);
        g.setFont (uiFont (14, true));
        g.drawFittedText (noteName (i), r.toNearestInt(), juce::Justification::centred, 1, 0.6f);
        if (in && ! on)
        {
            g.setColour (col::bad);
            g.drawLine (r.getX() + 4, r.getBottom() - 4, r.getRight() - 4, r.getY() + 4, 1.6f);
        }
    }
    void paintGraph (juce::Graphics& g, bool on)
    {
        g.setColour (col::themed (0xff05080d));
        g.fillRect (graph);
        if (graph.getHeight() < 30) return;
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (graph);
        const float span = 14;
        const auto y = [&] (float m) { return (float) graph.getCentreY() - (m - middle) / span * (float) graph.getHeight(); };
        const int mask = tuneMask ((int) value (kTuneKey), (int) value (kTuneScale));
        for (int k = (int) (middle - span / 2) - 1; k <= (int) (middle + span / 2) + 1; ++k)
        {
            if ((mask >> ((k % 12 + 12) % 12) & 1) == 0 || value (kTuneNotes + (k % 12 + 12) % 12) < 0.5f) continue;
            g.setColour (col::greenLight.withAlpha (0.16f));
            g.fillRect ((float) graph.getX(), y ((float) k) - 1, (float) graph.getWidth(), 2.0f);
            g.setColour (col::textSoft);
            g.setFont (uiFont (11));
            g.drawText (noteName (k) + juce::String (k / 12 - 1), graph.getX() + 4, (int) y ((float) k) - 14, 40, 13, juce::Justification::centredLeft);
        }
        if (! on || trail.empty())
        {
            g.setColour (col::textSoft);
            g.setFont (uiFont (15));
            g.drawFittedText (on ? "Sing, or play a recorded voice: grey is what came in, pink is what comes out" : "Press Tune this voice, or choose a sound", graph.reduced (10),
                              juce::Justification::centred, 2);
            return;
        }
        const float dx = (float) graph.getWidth() / (float) kTrail;
        for (bool out : { false, true })
        {
            g.setColour (out ? col::themed (0xffff5ac8) : col::silverDark.brighter (0.4f));
            for (size_t i = 1; i < trail.size(); ++i)
            {
                const float a = out ? trail[i - 1].out : trail[i - 1].in, b = out ? trail[i].out : trail[i].in;
                if (a <= 0 || b <= 0 || std::abs (a - b) > 3) continue;
                const float x = (float) graph.getRight() - (float) (trail.size() - i) * dx;
                g.drawLine (x - dx, y (a), x, y (b), out ? 3.0f : 1.6f);
            }
        }
    }
    // ---- the key finder
    double seconds() const
    {
        return mode == 1   ? (double) studio.audio.songTap.heard() / std::max (1.0, studio.engine.getRate())
               : mode == 2 ? (double) (ear.memory.end() - ear.memory.start()) / SoundMemory::kRate
                           : 0.0;
    }
    void stopListening()
    {
        studio.audio.songTap.stop();
        ear.stop();
        mode = 0;
    }
    void listen (int m)
    {
        const bool off = mode == m;
        stopListening();
        if (off) return;
        heard = {};
        name = {};
        if (m == 1)
            studio.audio.songTap.start();
        else if (const auto e = ear.start(); e.isNotEmpty())
        {
            studio.toast (e, true);
            return;
        }
        else
            ear.memory.clear();
        mode = m;
        lastLook = juce::Time::getMillisecondCounter();
    }
    void choose()
    {
        chooser = std::make_unique<juce::FileChooser> ("A song or a beat", juce::File(), "*.wav;*.mp3;*.flac;*.aif;*.aiff;*.m4a;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<TunePanel> (this)] (const juce::FileChooser& c)
                              {
                                  if (safe != nullptr && c.getResult().existsAsFile()) safe->hearFile (c.getResult());
                              });
    }
    void start (std::function<KeyHeard()> f, bool told)
    {
        if (working) return;
        if (worker.joinable()) worker.join();
        working = true;
        tell = told;
        worker = std::thread (
            [this, f = std::move (f)]
            {
                fresh = f();
                done = true;
            });
    }
    void look()
    {
        juce::AudioBuffer<float> x;
        double rate = SoundMemory::kRate;
        if (mode == 1)
        {
            rate = studio.engine.getRate();
            x = studio.audio.songTap.last ((int) (rate * 45));
        }
        else
        {
            const auto e = ear.memory.end();
            x = ear.memory.get (std::max (ear.memory.start(), e - (juce::int64) rate * 45), e);
        }
        if (x.getNumSamples() < rate * 6 || x.getMagnitude (0, x.getNumSamples()) < 0.002f) return;
        auto a = std::make_shared<AudioAsset>();
        a->rate = rate;
        a->audio = std::move (x);
        start ([a] { return hearSong (*a, false); }, false);
    }
    void timerCallback() override
    {
        if (done.exchange (false))
        {
            if (worker.joinable()) worker.join();
            working = false;
            if (fresh.key.key >= 0 || tell) heard = fresh;
            if (tell && fresh.key.key < 0) studio.toast ("No key was found in " + name, true);
        }
        if (mode != 0 && ! working && juce::Time::getMillisecondCounter() - lastLook > 3000)
        {
            lastLook = juce::Time::getMillisecondCounter();
            look();
        }
        const auto* m = model();
        now = 0;
        if (m != nullptr)
            if (const auto* t = dynamic_cast<const Tune*> (studio.engine.builder.device (m->id)))
            {
                now = t->sung;
                trail.push_back ({ t->heard, t->sung });
                if ((int) trail.size() > kTrail) trail.erase (trail.begin());
                if (now > 0 && std::abs (now - middle) > 4) middle += (now - middle) * 0.1f;
                bool any = false;
                for (auto& x : trail) any = any || x.in > 0;
                if (! any) trail.clear();
            }
        if (! isShowing()) return;
        onOff.setButtonText (m != nullptr ? "Tuning is on" : "Tune this voice");
        onOff.setToggleState (m != nullptr, juce::dontSendNotification);
        key.setSelectedItemIndex ((int) value (kTuneKey), juce::dontSendNotification);
        scale.setSelectedItemIndex ((int) value (kTuneScale), juce::dontSendNotification);
        for (auto& k : knobs)
            if (! k->knob->isMouseButtonDown()) k->knob->setValue (kindInfo (DeviceKind::tune).params[(size_t) k->param].toNorm (value (k->param)), juce::dontSendNotification);
        song.setToggleState (mode == 1, juce::dontSendNotification);
        others.setToggleState (mode == 2, juce::dontSendNotification);
        const bool known = heard.key.key >= 0;
        send.setEnabled (known);
        relative.setEnabled (known);
        tempo.setEnabled (heard.bpm > 0);
        changes.setEnabled (known && heard.parts.size() > 1 && m != nullptr);
        repaint();
    }
    void useRelative()
    {
        if (heard.key.key < 0) return;
        heard.key.key = (heard.key.key + (heard.key.minor ? 3 : 9)) % 12;
        heard.key.minor = ! heard.key.minor;
        repaint();
    }
    void useTempo()
    {
        if (heard.bpm <= 0) return;
        const double b = std::abs (heard.bpm - std::round (heard.bpm)) < 0.06 ? std::round (heard.bpm) : heard.bpm;
        studio.doc.edit ("Tempo", [b] (Project& p) { p.bpm = juce::jlimit (20.0, 400.0, b); });
        studio.toast ("The song is at " + juce::String (b, 1) + " BPM now");
    }
    void sendAll()
    {
        if (heard.key.key < 0) return;
        if (model() == nullptr && track() != 0) add();
        int own = 0, plugins = 0;
        const auto h = heard;
        studio.doc.edit ("Key to the tuners",
                         [&] (Project& p)
                         {
                             p.key = h.key.key;      // the key of the song, for all sections
                             p.minor = h.key.minor;
                             for (auto& t : p.tracks)
                                 for (auto& d : t.fx)
                                     if (d.kind == DeviceKind::tune)
                                     {
                                         put (d, kTuneKey, (float) h.key.key);
                                         put (d, kTuneScale, h.key.minor ? 1.0f : 0.0f);
                                         // a recording that is sharp or flat as a whole takes its singer along
                                         put (d, kTuneRef, std::abs (h.ref - 440) < 1.5 ? 440.0f : (float) juce::jlimit (425.0, 455.0, h.ref));
                                         ++own;
                                     }
                         });
        for (auto& t : studio.doc.get().tracks)
            for (auto& d : t.fx)
                if (auto* pd = studio.pluginDevice (d.id))
                    if (lb::keyToPlugin (pd->plugin(), h.key.key, h.key.minor)) ++plugins;
        studio.toast (own + plugins == 0 ? "The song is in " + keyWords (h.key.key, h.key.minor) + " now. There is no tuner in it yet"
                                         : keyWords (h.key.key, h.key.minor) + " went to " + juce::String (own) + (own == 1 ? " tuner" : " tuners") +
                                               (plugins > 0 ? " and " + juce::String (plugins) + (plugins == 1 ? " plug-in" : " plug-ins") : juce::String()));
        repaint();
    }
    // Any plug-in with a control for the key whose values say notes.
    void writeChanges()
    {
        const auto* m = model();
        if (m == nullptr || heard.parts.size() < 2) return;
        const Id id = m->id;
        const auto parts = heard.parts;
        const double beats = studio.doc.get().bpm / 60;
        const auto& info = kindInfo (DeviceKind::tune).params;
        studio.doc.edit ("Changes of key",
                         [&] (Project& p)
                         {
                             const Tick from = (Tick) std::floor (studio.engine.getBeat() / p.beatsPerBar + 0.01) * p.barLength();
                             for (int which : { (int) kTuneKey, (int) kTuneScale })
                             {
                                 Clip c;
                                 c.id = p.newId();
                                 c.type = ClipType::automation;
                                 c.name = which == kTuneKey ? "Key" : "Scale";
                                 c.start = from;
                                 c.length = std::max<Tick> (kPpq, (Tick) std::llround (parts.back().to * beats * kPpq));
                                 c.target = { Target::Kind::device, id, which };
                                 float last = -1;
                                 for (auto& x : parts)
                                 {
                                     // at the beginning of the nearest bar, at once
                                     Tick at = (Tick) std::llround (x.from * beats * kPpq / (double) p.barLength()) * p.barLength();
                                     at = juce::jlimit<Tick> (0, c.length, at);
                                     const float v = info[(size_t) which].toNorm (which == kTuneKey ? (float) x.key : x.minor ? 1.0f : 0.0f);
                                     if (last >= 0) c.points.push_back ({ at, last, 0 });
                                     c.points.push_back ({ at, v, 0 });
                                     last = v;
                                 }
                                 c.points.push_back ({ c.length, last, 0 });
                                 auto& l = p.addLane (which == kTuneKey ? "Tune key" : "Tune scale");
                                 l.clips.push_back (std::move (c));
                             }
                         });
        studio.toast ("The changes of key are at the bottom of the playlist");
    }
    static constexpr int kTrail = 160;
    Studio& studio;
    [[maybe_unused]] Shell& shell;
    Id lane = 0;
    juce::TextButton onOff { "Tune this voice" }, presets[4], song { "My song" }, others { "Other sound" }, file { "File..." }, send { "Send to tuners" }, tempo { "Use BPM" },
        changes { "Key changes" }, relative { "Relative" };
    juce::ComboBox key, scale;
    std::vector<std::unique_ptr<Item>> knobs;
    NoteKey notes[12];
    juce::Rectangle<int> graph, findBox, findText;
    std::vector<Spot> trail;
    float middle = 60, now = 0;
    Loopback ear;
    int mode = 0;
    juce::uint32 lastLook = 0;
    std::thread worker;
    std::atomic<bool> working { false }, done { false }, quit { false };
    bool tell = false;
    KeyHeard heard, fresh;
    juce::String name;
    std::unique_ptr<juce::FileChooser> chooser;
};
}

std::unique_ptr<juce::Component> makeTunePanel (Studio& s, Shell& sh)
{
    return std::make_unique<TunePanel> (s, sh);
}
void tunePanelLane (juce::Component& c, Id lane)
{
    if (auto* p = dynamic_cast<TunePanel*> (&c)) p->setLane (lane);
}
void tunePanelHear (juce::Component& c, const juce::File& f)
{
    if (auto* p = dynamic_cast<TunePanel*> (&c)) p->hearFile (f);
}
int tunePanelKey (juce::Component& c)
{
    auto* p = dynamic_cast<TunePanel*> (&c);
    return p == nullptr || p->isWorking() || p->result().key.key < 0 ? -1 : p->result().key.key * 2 + (p->result().key.minor ? 1 : 0);
}
}
