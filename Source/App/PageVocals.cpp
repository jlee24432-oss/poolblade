// The vocal section, for the person who sings: one section of the song at a time, and big words.
#include "App/Pages.h"
#include "Core/InputKind.h"

namespace lb
{
namespace
{
class VocalsPage final : public Page, private juce::ListBoxModel, private juce::Timer
{
public:
    VocalsPage (Studio& s, Shell& sh) : Page (s, sh, "Vocals", Icon::mic, 0xffff5ac8)
    {
        for (auto* c : mine()) addAndMakeVisible (c);
        details = makeVocalDetails (s, sh);
        details->setName ("Vocal details");
        addChildComponent (*details);
        addAndMakeVisible (detail);
        tune = makeTunePanel (s, sh);
        addChildComponent (*tune);
        addAndMakeVisible (tuneButton);
        tuneButton.setTooltip ("Auto tune: pulls your voice to the notes of the key, and finds that key");
        tuneButton.onClick = [this]
        {
            tuning = ! tuning;
            show();
        };
        detail.setTooltip ("Every lane, input, take and effect");
        detail.onClick = [this]
        {
            detailed = ! detailed;
            show();
        };
        setThemedColour (setUp, juce::TextButton::buttonColourId, 0xffff2e97);
        setUp.setTooltip ("Finds the best microphone, makes a lane for you, and sets the level while you sing");
        setUp.onClick = [this] { begin(); };
        who.setTitle ("Singing");
        who.setTooltip ("What you are singing: the lead, a double, a harmony or ad-libs");
        who.onChange = [this] { chooseWho(); };
        list.setModel (this);
        list.setRowHeight (48);
        list.setTitle ("Sections");
        list.getProperties().set ("nav", true);
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        setInfo (list, "The sections of the song, from its markers. Choose the one to sing.");
        mark.setTooltip ("A new section that starts at the playhead");
        mark.onClick = [this]
        {
            shell.askText ("Name of the section", "Verse",
                           [safe = juce::Component::SafePointer<VocalsPage> (this)] (juce::String t)
                           {
                               if (safe == nullptr || t.trim().isEmpty()) return;
                               safe->studio.doc.edit ("Section",
                                                      [&] (Project& p)
                                                      {
                                                          const Tick at = (Tick) std::floor (safe->studio.engine.getBeat() / p.beatsPerBar + 0.01) * p.barLength();
                                                          std::erase_if (p.locators, [at] (auto& l) { return l.at == at; });
                                                          p.locators.push_back ({ p.newId(), at, t.trim() });
                                                      });
                           });
        };
        words.setMultiLine (true);
        words.setReturnKeyStartsNewLine (true);
        words.setTitle ("Lyrics");
        words.setTextToShowWhenEmpty ("Write or paste the words here. A line such as [Chorus] starts the words of the section of that name.", col::textSoft);
        words.onTextChange = [this] { studio.doc.edit ("Lyrics", [x = words.getText()] (Project& p) { p.lyrics = x; }, "lyrics"); };
        setInfo (words, "The words of the whole song.");
        edit.setTooltip ("Write or change the words");
        edit.setClickingTogglesState (true);
        edit.onClick = [this]
        {
            resized();
            repaint();
            if (edit.getToggleState() && words.isShowing()) words.grabKeyboardFocus();
        };
        record.setColour (juce::TextButton::buttonColourId, col::bad);
        record.setTooltip ("Plays the bars before, records the section, and stops by itself. R does it too. Press again to stop");
        record.getProperties().set ("navFirst", true);
        record.onClick = [this] { toggle(); };
        hear.setTooltip ("Hear it with the music (H)");
        hear.onClick = [this]
        {
            if (busy())
            {
                studio.stop();
                return;
            }
            const auto x = chosen();
            studio.hearFrom (std::max<Tick> (0, x.from - kPpq), x.to);
        };
        keep.setColour (juce::TextButton::buttonColourId, col::green);
        keep.setTooltip ("A good one: three stars, and on to the next section (K)");
        keep.onClick = [this]
        {
            if (busy()) studio.stop();
            if (const auto* c = playing()) rate (c->id, 3);
            if (list.getSelectedRow() + 1 < (int) sections.size()) list.selectRow (list.getSelectedRow() + 1);
        };
        stars.setTooltip ("How good this take is: press for one, two or three stars");
        stars.onClick = [this]
        {
            if (const auto* c = playing()) rate (c->id, (c->rating + 1) % 4);
        };
        round.setTooltip ("Goes straight on with another take, until you press Stop. For when both hands are on the microphone");
        round.setClickingTogglesState (true);
        const auto fader = [this] (juce::Slider& x, const char* name, const char* key, float start, float most, std::atomic<float>& to, const char* tip)
        {
            x.setTitle (name);
            x.setTooltip (tip);
            x.setSliderStyle (juce::Slider::LinearHorizontal);
            x.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            x.setRange (0, most, 0);
            x.setDoubleClickReturnValue (true, start);
            x.setValue (studio.settings.getDoubleValue (key, start), juce::dontSendNotification);
            to = (float) x.getValue();
            x.onValueChange = [this, &x, &to, key]
            {
                to = (float) x.getValue();
                studio.settings.setValue (key, x.getValue());
            };
        };
        fader (music, "Music", "boothMusic", 0.8f, 1.5f, s.engine.booth.music, "How loud the music is in your headphones. The mix itself stays as it is");
        fader (me, "Me", "boothMe", 1, 2, s.engine.booth.me, "How loud you hear yourself. What is recorded stays as it is");
        fader (room, "Room", "boothRoom", 0.25f, 1, s.engine.booth.room, "A room round your voice, for comfort. It is not recorded");
        hearMe.setTooltip ("Hear yourself while you sing. Only with headphones on: through speakers it can howl");
        hearMe.setClickingTogglesState (true);
        hearMe.onClick = [this]
        {
            const bool on = hearMe.getToggleState();
            if (! on) setMonitor (0);
            if (on)
            {
                hearMe.setToggleState (false, juce::dontSendNotification);
                askHeadphones();
            }
        };
        onFindKey = [safe = juce::Component::SafePointer<VocalsPage> (this)] (const juce::File& f)
        {
            if (safe == nullptr) return;
            safe->detailed = false;
            safe->tuning = true;
            safe->show();
            if (f.existsAsFile()) tunePanelHear (*safe->tune, f);
        };
        studio.onSectionDone = [safe = juce::Component::SafePointer<VocalsPage> (this)]
        {
            if (safe != nullptr) safe->done();
        };
        startTimerHz (10);
        timerCallback();
        setWantsKeyboardFocus (true);
        refresh();
        show();
    }
    ~VocalsPage() override
    {
        stopTimer();
        studio.onSectionDone = nullptr;
        onFindKey = nullptr;
        balance (false);
    }
    void visibilityChanged() override
    {
        // a level check is not carried on with behind another section
        if (! isVisible()) checking = 0;
        timerCallback();
    }
    juce::String help() const override { return "Choose a section and press Record. It plays in, stops by itself, and every take is kept. Headphones on."; }
    void refresh() override
    {
        details->refresh();
        const juce::ScopeGuard atEnd { [this] { tunePanelLane (*tune, lane); } };
        const auto& p = studio.doc.get();
        // ---- who sings
        int at = 0;
        juce::StringArray names;
        lanes.clear();
        for (auto& l : p.lanes)
            if (l.role == 2)
            {
                lanes.push_back (l.id);
                names.add (l.name);
                if (studio.isArmed (l.id) && at == 0) at = (int) lanes.size();
            }
        if (std::find (lanes.begin(), lanes.end(), lane) == lanes.end()) lane = 0;
        if (at > 0) lane = lanes[(size_t) at - 1];
        if (lane == 0 && ! lanes.empty()) lane = lanes.front();
        if (names != shownNames || who.getNumItems() == 0)
        {
            shownNames = names;
            who.clear (juce::dontSendNotification);
            for (int i = 0; i < names.size(); ++i) who.addItem (names[i], i + 1);
            who.addSeparator();
            who.addItemList ({ "New lead", "New double", "New harmony", "New ad-lib" }, 1001);
            who.setTextWhenNothingSelected ("Lead vocal");
        }
        for (size_t i = 0; i < lanes.size(); ++i)
            if (lanes[i] == lane) who.setSelectedId ((int) i + 1, juce::dontSendNotification);
        if (lanes.empty()) who.setSelectedId (0, juce::dontSendNotification);
        setUp.setButtonText (lanes.empty() ? "Set me up" : "Set up again");
        const auto* l = p.lane (lane);
        hearMe.setToggleState (l != nullptr && l->monitor > 0, juce::dontSendNotification);
        // ---- sections
        std::vector<Section> now;
        const Tick bar = p.barLength(), end = std::max (p.songLength(), bar * 8);
        auto loc = p.locators;
        std::stable_sort (loc.begin(), loc.end(), [] (auto& a, auto& b) { return a.at < b.at; });
        if (! loc.empty() && loc.front().at >= bar) now.push_back ({ "Start", 0, loc.front().at });
        for (size_t i = 0; i < loc.size(); ++i)
        {
            const Tick to = i + 1 < loc.size() ? loc[i + 1].at : std::max (end, loc[i].at + bar * 8);
            if (to - loc[i].at >= kPpq) now.push_back ({ loc[i].name, loc[i].at, to });
        }
        if (p.loopEnd - p.loopStart >= kPpq) now.push_back ({ "The loop", p.loopStart, p.loopEnd });
        now.push_back ({ "Whole song", 0, end });
        for (auto& x : now) x.takes = (int) takesIn (x).size();
        sections = now;
        list.updateContent();
        if (list.getSelectedRow() < 0 || list.getSelectedRow() >= (int) sections.size()) list.selectRow (0, false, true);
        list.repaint();
        if (! words.hasKeyboardFocus (true) && words.getText() != p.lyrics) words.setText (p.lyrics, juce::dontSendNotification);
        showTakes();
        repaint();
    }
    void tick() override
    {
        if (detailed)
        {
            details->tick();
            return;
        }
        const auto* l = studio.doc.get().lane (lane);
        float now = 0;
        if (l != nullptr)
        {
            const int first = l->input > 0 ? l->input - 1 : std::max (0, -l->input - 1);
            now = studio.audio.channelPeak (first);
            if (l->input <= 0) now = std::max (now, studio.audio.channelPeak (first + 1));
        }
        if (checking != 0)
        {
            most = std::max (most, now);
            if (juce::Time::getMillisecondCounter() > checking) levelDone();
        }
        level = std::max (l != nullptr ? now * juce::Decibels::decibelsToGain (l->inputGain) : 0.0f, level * 0.88f);
        loudest = std::max (level, loudest * 0.995f);
        repaint (meter);
        const bool on = busy();
        record.setButtonText (on && studio.isRecording() ? "Stop" : playing() != nullptr ? "Again" : "Record");
        hear.setButtonText (on && ! studio.isRecording() ? "Stop" : "Hear it");
        for (auto* b : std::initializer_list<juce::Component*> { &keep, &stars, &hear }) b->setEnabled (playing() != nullptr || (b == &hear && on));
        if (on || wasOn || checking != 0) repaint (stage);
        if (wasOn && ! on && again && round.getToggleState())
        {
            again = false;
            start();
        }
        wasOn = on;
        // the words go along with the song, when nobody is choosing
        if (on && ! studio.section().on)
            for (int i = 0; i < (int) sections.size(); ++i)
                if (const auto& x = sections[(size_t) i]; x.name != "The loop" && x.name != "Whole song" && studio.engine.getBeat() * kPpq >= (double) x.from &&
                                                          studio.engine.getBeat() * kPpq < (double) x.to && followed != i)
                {
                    followed = i;
                    repaint (stage);
                }
        if (! on) followed = -1;
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (detailed || edit.getToggleState() || k.getModifiers().isAnyModifierKeyDown()) return false;
        juce::TextButton* b = nullptr;
        switch (juce::CharacterFunctions::toLowerCase (k.getTextCharacter()))
        {
            case 'r': b = &record; break;
            case 'h': b = &hear; break;
            case 'k': b = &keep; break;
            default: return false;
        }
        if (b->isEnabled()) b->triggerClick();
        return true;
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 8);
        if (detailed)
        {
            auto bar = r.removeFromTop (34);
            detail.setBounds (bar.removeFromRight (150).reduced (2));
            details->setBounds (getLocalBounds().withTrimmedTop (40));
            return;
        }
        fitRow (r.removeFromTop (40), { { &setUp, 130 }, { &who, 150 }, { &hearMe, 110 } }, { { &detail, 90 }, { &tuneButton, 100 } });
        meter = r.removeFromTop (26).reduced (2, 3);
        r.removeFromTop (4);
        if (tuning)
        {
            tune->setBounds (r);
            return;
        }
        auto low = r.removeFromBottom (40);
        auto foot = r.removeFromBottom (64);
        r.removeFromBottom (4);
        {
            const int third = low.getWidth() / 3;
            juce::Slider* f[] = { &music, &me, &room };
            for (int i = 0; i < 3; ++i)
            {
                auto x = low.removeFromLeft (third);
                faderNames[i] = x.removeFromLeft (52);
                f[i]->setBounds (x.reduced (2, 6));
            }
        }
        record.setBounds (foot.removeFromLeft (std::min (190, foot.getWidth() * 30 / 100)).reduced (2));
        fitRow (foot.reduced (0, 8), { { &hear, 100 }, { &keep, 100 }, { &stars, 90 } }, { { &round, 110 } });
        auto side = r.removeFromLeft (juce::jlimit (140, 250, r.getWidth() * 26 / 100));
        r.removeFromLeft (8);
        mark.setBounds (side.removeFromBottom (34).reduced (1, 2));
        list.setBounds (side);
        auto strip = r.removeFromBottom (40);
        const int n = std::max (1, (int) chips.size()), w = std::min (92, strip.getWidth() / n);
        for (auto& c : chips) c->setBounds (strip.removeFromLeft (w).reduced (2, 3));
        edit.setBounds (r.getRight() - 90, r.getY() + 4, 84, 30);
        stage = r;
        words.setVisible (edit.getToggleState() && ! tuning);
        words.setFont (uiFont (19));
        words.setBounds (r.reduced (6).withTrimmedTop (34));
        edit.toFront (false);
    }
    void paint (juce::Graphics& g) override
    {
        if (detailed) return;
        // ---- the level, in words too
        g.setColour (col::black.withAlpha (0.7f));
        g.fillRect (meter);
        const float x = juce::jlimit (0.0f, 1.0f, 1 + juce::Decibels::gainToDecibels (level, -60.0f) / 60);
        juce::ColourGradient grad (col::green, (float) meter.getX(), 0, col::bad, (float) meter.getRight(), 0, false);
        grad.addColour (0.72, col::greenLight);
        grad.addColour (0.9, col::warn);
        g.setGradientFill (grad);
        g.fillRect (meter.toFloat().withWidth ((float) meter.getWidth() * x));
        g.setColour (col::white);
        g.setFont (uiFont (14, true));
        juce::String t;
        if (lane == 0)
            t = "Press Set me up, once";
        else if (studio.audio.inputCount() == 0)
            t = "There is no microphone. Press Set up again";
        else if (checking != 0)
            t = "Sing your loudest part now...  " + juce::String ((int) (checking - juce::Time::getMillisecondCounter()) / 1000 + 1);
        else
            t = loudest > 0.97f ? "Too loud: turn it down on the sound card" : loudest > 0.06f ? "Good level" : loudest > 0.01f ? "Quiet: come closer" : "Waiting for your voice";
        g.drawFittedText (t, meter.reduced (10, 0), juce::Justification::centredLeft, 1, 0.8f);
        if (tuning) return;
        g.setColour (col::ink);
        g.setFont (uiFont (14, true));
        const char* const n[] = { "Music", "Me", "Room" };
        for (int i = 0; i < 3; ++i) g.drawText (n[i], faderNames[i], juce::Justification::centred);
        drawInset (g, list.getBounds().toFloat(), 6);
        drawInset (g, stage.toFloat(), 8);
        if (edit.getToggleState()) return;
        // ---- the words
        const bool on = busy(), recording = on && studio.isRecording() && studio.section().on;
        const int row = followed >= 0 && ! recording ? followed : list.getSelectedRow();
        auto area = stage.reduced (16, 12);
        const auto name = row >= 0 && row < (int) sections.size() ? sections[(size_t) row].name : juce::String();
        g.setColour (accent);
        g.setFont (uiFont (17, true));
        g.drawText (name, area.removeFromTop (28).withTrimmedRight (90), juce::Justification::centredLeft);
        const auto text = lyricsFor (studio.doc.get().lyrics, name);
        const double beat = studio.engine.getBeat(), from = recording ? (double) studio.section().from / kPpq : 0;
        const bool before = on && studio.isRecording() && (studio.engine.isCountingIn() || (recording && beat < from));
        if (recording && ! before)
        {
            const double to = (double) studio.section().to / kPpq;
            auto bar = area.removeFromBottom (8).toFloat();
            g.setColour (col::bad.withAlpha (0.3f));
            g.fillRect (bar);
            g.setColour (col::bad);
            g.fillRect (bar.withWidth (bar.getWidth() * (float) juce::jlimit (0.0, 1.0, (beat - from) / std::max (0.25, to - from))));
            g.drawRoundedRectangle (stage.toFloat().reduced (1.5f), 8, 3);
        }
        if (before)
        {
            // how long still
            const int left = studio.engine.isCountingIn() ? studio.engine.getCountIn() : (int) std::ceil (from - beat - 1e-6);
            g.setColour (col::warn);
            g.setFont (uiFont (std::min (110.0f, (float) area.getHeight() * 0.4f), true));
            g.drawText (juce::String (std::max (1, left)), area.removeFromTop (area.getHeight() * 42 / 100), juce::Justification::centred);
        }
        g.setColour (text.isEmpty() ? col::textSoft : col::text);
        if (text.isEmpty())
        {
            g.setFont (uiFont (16));
            g.drawFittedText ("Press Words to write the lyrics. They are shown here, big, while you sing.", area, juce::Justification::centred, 4);
            return;
        }
        juce::StringArray lines;
        lines.addLines (text);
        const float size = juce::jlimit (13.0f, 34.0f, (float) area.getHeight() / (float) std::max (3, lines.size()) * 0.78f);
        g.setFont (uiFont (size, true));
        const int h = (int) (size * 1.25f);
        const int skip = std::max (0, lines.size() - area.getHeight() / std::max (1, h));
        // more words than fit: they move along with the section
        int first = 0;
        if (skip > 0 && on && row >= 0 && row < (int) sections.size())
        {
            const auto& q = sections[(size_t) row];
            const double part = (beat * kPpq - (double) q.from) / (double) std::max<Tick> (1, q.to - q.from);
            first = juce::jlimit (0, skip, (int) (part * lines.size()) - area.getHeight() / h / 3);
        }
        for (int i = first; i < lines.size() && area.getHeight() >= h; ++i) g.drawFittedText (lines[i], area.removeFromTop (h), juce::Justification::centredLeft, 1, 0.6f);
    }

private:
    struct Section
    {
        juce::String name;
        Tick from = 0, to = 0;
        int takes = 0;
    };
    void balance (bool on)
    {
        studio.engine.booth.music = on ? (float) music.getValue() : 1.0f;
        studio.engine.booth.me = on ? (float) me.getValue() : 1.0f;
        studio.engine.booth.room = on ? (float) room.getValue() : 0.0f;
    }
    void timerCallback() override { balance (isVisible() || studio.section().on); }
    std::vector<juce::Component*> mine() { return { &setUp, &who, &hearMe, &list, &mark, &words, &edit, &record, &hear, &keep, &stars, &round, &music, &me, &room }; }
    void show()
    {
        for (auto* c : mine()) c->setVisible (! detailed && (! tuning || c == &setUp || c == &who || c == &hearMe));
        for (auto& c : chips) c->setVisible (! detailed && ! tuning);
        tune->setVisible (tuning && ! detailed);
        tuneButton.setVisible (! detailed);
        tuneButton.setButtonText (tuning ? "Back to words" : "Auto tune");
        tuneButton.setToggleState (tuning, juce::dontSendNotification);
        details->setVisible (detailed);
        detail.setButtonText (detailed ? "Back to singing" : "Details");
        resized();
        repaint();
    }
    bool busy() const { return studio.engine.isPlaying() || studio.engine.isCountingIn(); }
    Section chosen() const
    {
        const int i = list.getSelectedRow();
        return i >= 0 && i < (int) sections.size() ? sections[(size_t) i] : Section { {}, 0, studio.doc.get().barLength() * 8 };
    }
    // the takes of the one who sings that are mostly in a section
    std::vector<const Clip*> takesIn (const Section& x) const
    {
        std::vector<const Clip*> out;
        const auto* home = studio.doc.get().lane (lane);
        if (home == nullptr) return out;
        for (auto& l : studio.doc.get().lanes)
            if (l.id == lane || (l.role != 2 && l.name.startsWith (home->name + " takes")))
                for (auto& c : l.clips)
                    if (Studio::isTake (c) && std::min (c.start + c.length, x.to) - std::max (c.start, x.from) > c.length / 2) out.push_back (&c);
        std::sort (out.begin(), out.end(), [] (auto* a, auto* b) { return a->id < b->id; });
        return out;
    }
    const Clip* playing() const
    {
        const Clip* best = nullptr;
        for (auto* c : takesIn (chosen()))
            if (! c->mute) best = c;
        return best;
    }
    void rate (Id id, int n)
    {
        studio.doc.edit ("Stars",
                         [id, n] (Project& p)
                         {
                             if (auto* c = p.clip (id)) c->rating = n;
                         });
    }
    void showTakes()
    {
        auto all = takesIn (chosen());
        // the newest, and whatever has stars
        while (all.size() > 8)
        {
            auto least = std::min_element (all.begin(), all.end(),
                                           [] (auto* a, auto* b) { return std::pair (a->rating + (a->mute ? 0 : 10), a->id) < std::pair (b->rating + (b->mute ? 0 : 10), b->id); });
            all.erase (least);
        }
        while (chips.size() > all.size()) chips.pop_back();
        while (chips.size() < all.size())
        {
            chips.push_back (std::make_unique<juce::TextButton>());
            chips.back()->setTooltip ("Use this take, and hear it with the music");
            addAndMakeVisible (*chips.back());
            chips.back()->setVisible (! detailed && ! tuning);
        }
        for (size_t i = 0; i < all.size(); ++i)
        {
            auto& b = *chips[i];
            const auto number = all[i]->name.fromLastOccurrenceOf (" ", false, false);
            b.setButtonText (number + (all[i]->rating > 0 ? "  " + juce::String::repeatedString ("*", all[i]->rating) : juce::String()));
            b.setTitle ("Take " + number);
            b.setToggleState (! all[i]->mute, juce::dontSendNotification);
            b.onClick = [this, id = all[i]->id]
            {
                // the button may be gone when the takes have changed
                juce::MessageManager::callAsync (
                    [safe = juce::Component::SafePointer<VocalsPage> (this), id]
                    {
                        if (safe == nullptr) return;
                        auto& v = *safe;
                        if (v.busy()) v.studio.stop();
                        v.studio.useTake (id);
                        const auto x = v.chosen();
                        v.studio.hearFrom (std::max<Tick> (0, x.from - kPpq), x.to);
                    });
            };
        }
        const auto* c = playing();
        stars.setButtonText (c == nullptr || c->rating == 0 ? juce::String ("Stars") : juce::String::repeatedString ("*", c->rating));
        resized();
    }
    void chooseWho()
    {
        const int i = who.getSelectedId();
        if (i >= 1001)
        {
            static constexpr Studio::Instrument k[] = { Studio::Instrument::lead, Studio::Instrument::twin, Studio::Instrument::harmony, Studio::Instrument::adlib };
            // the same microphone, level and headphones as before
            int input = 1, monitor = 0;
            float gain = 0;
            bool known = false;
            if (const auto* l = studio.doc.get().lane (lane))
            {
                input = l->input;
                monitor = l->monitor;
                gain = l->inputGain;
                known = true;
            }
            const Id id = studio.addInstrumentLane (k[i - 1001]);
            if (known)
                studio.doc.edit ("Input",
                                 [&] (Project& p)
                                 {
                                     if (auto* l = p.lane (id))
                                     {
                                         l->input = input;
                                         l->monitor = monitor;
                                         l->inputGain = gain;
                                     }
                                 });
            lane = id;
        }
        else if (i > 0 && i <= (int) lanes.size())
            lane = lanes[(size_t) i - 1];
        armOnly();
        refresh();
    }
    void armOnly()
    {
        for (Id id : std::set<Id> (studio.armedLanes()))
            if (id != lane) studio.armLane (id);
        if (lane != 0 && ! studio.isArmed (lane)) studio.armLane (lane);
        studio.lane = lane;
    }
    void setMonitor (int m)
    {
        studio.doc.edit ("Monitoring",
                         [&] (Project& p)
                         {
                             if (auto* l = p.lane (lane)) l->monitor = m;
                         });
    }
    void askHeadphones()
    {
        if (lane == 0) return;
        shell.confirm ("Are your headphones on? Through speakers the microphone would howl.", "They are on",
                       [safe = juce::Component::SafePointer<VocalsPage> (this)]
                       {
                           if (safe != nullptr) safe->setMonitor (1);
                       });
    }
    // ---- one button for everything
    void begin()
    {
        if (busy()) studio.stop();
        auto all = studio.audio.everyInput();
        const auto now = studio.audio.devices.getAudioDeviceSetup().inputDeviceName;
        const auto good = [] (const AudioHost::Input& i) { return suitsVoice (inputKind (i.name)); };
        const AudioHost::Input* best = nullptr;
        for (auto& i : all)
            if (good (i) > (best != nullptr ? good (*best) : 0)) best = &i;
        // what is in use stays, unless something is better
        if (studio.audio.inputCount() == 0 || (best != nullptr && good (*best) > suitsVoice (inputKind (now))))
        {
            if (best == nullptr)
            {
                studio.toast ("No microphone was found. Plug one in and press again", true);
                return;
            }
            if (const auto e = studio.audio.useInput (*best); e.isNotEmpty())
            {
                studio.toast (e, true);
                return;
            }
            studio.toast (best->name + " is in use");
        }
        if (lane == 0) lane = studio.addInstrumentLane (Studio::Instrument::lead);
        armOnly();
        refresh();
        most = 0;
        checking = juce::Time::getMillisecondCounter() + 6000;
        repaint();
    }
    void levelDone()
    {
        checking = 0;
        const auto* l = studio.doc.get().lane (lane);
        if (l == nullptr) return;
        if (most <= 0.003f)
            studio.toast ("Nothing was heard. Is the microphone switched on, and the right input chosen in Details?", true);
        else if (most >= 0.99f)
            studio.toast ("Too loud before it reaches Loopblade: turn it down on the sound card, then Set up again", true);
        else
        {
            const float gain = gainFor (most, l->inputGain);
            studio.doc.edit ("Input gain",
                             [&] (Project& p)
                             {
                                 if (auto* x = p.lane (lane)) x->inputGain = gain;
                             });
            studio.toast ("Your level is set. Choose a section and press Record");
        }
        if (l->monitor == 0) askHeadphones();
        repaint();
    }
    void toggle()
    {
        if (busy() && studio.isRecording())
        {
            again = false;
            studio.stop();
            studio.setRecording (false);
            return;
        }
        start();
    }
    void start()
    {
        if (lane == 0)
        {
            begin();
            return;
        }
        if (studio.audio.inputCount() == 0)
        {
            studio.toast ("There is no microphone. Press Set up again", true);
            return;
        }
        checking = 0;
        armOnly();
        const auto x = chosen();
        if (const auto e = studio.recordSection (x.from, x.to); e.isNotEmpty()) studio.toast (e, true);
        repaint();
    }
    void done()
    {
        again = round.getToggleState() && isShowing();
        refresh();
        if (! isShowing()) return;
        if (! again) studio.toast ("Got it. Hear it, sing it again, or keep it");
    }
    int getNumRows() override { return (int) sections.size(); }
    void selectedRowsChanged (int) override
    {
        showTakes();
        repaint();
    }
    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { record.triggerClick(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override
    {
        if (row >= (int) sections.size()) return;
        const auto& x = sections[(size_t) row];
        if (sel) drawGloss (g, juce::Rectangle<int> (w, h).toFloat().reduced (1), 6, accent.withMultipliedBrightness (0.55f));
        int best = 0;
        for (auto* c : takesIn (x)) best = std::max (best, c->rating);
        g.setColour (best >= 3 ? col::greenLight : x.takes > 0 ? col::warn : col::silverDark);
        g.fillEllipse (8, (float) h / 2 - 5, 10, 10);
        g.setColour (col::text);
        g.setFont (uiFont (16, true));
        g.drawFittedText (x.name, 26, 3, w - 30, h / 2 - 2, juce::Justification::centredLeft, 1, 0.75f);
        g.setColour (col::textSoft);
        g.setFont (uiFont (12));
        const Tick bar = studio.doc.get().barLength();
        g.drawFittedText ("Bar " + juce::String ((int) (x.from / bar) + 1) + ", " + juce::String ((int) ((x.to - x.from + bar / 2) / bar)) +
                              ((x.to - x.from + bar / 2) / bar == 1 ? " bar" : " bars") +
                              (x.takes == 0   ? juce::String()
                               : x.takes == 1 ? juce::String (", 1 take")
                                              : ", " + juce::String (x.takes) + " takes"),
                          26, h / 2, w - 30, h / 2 - 4, juce::Justification::centredLeft, 1, 0.75f);
    }
    std::unique_ptr<Page> details;
    std::unique_ptr<juce::Component> tune;
    juce::TextButton tuneButton { "Auto tune" };
    bool tuning = false;
    juce::TextButton setUp { "Set me up" }, hearMe { "Hear myself" }, detail { "Details" }, mark { "+ Section here" }, edit { "Words" }, record { "Record" }, hear { "Hear it" },
        keep { "Keep" }, stars { "Stars" }, round { "Keep going" };
    juce::ComboBox who;
    juce::Slider music, me, room;
    juce::ListBox list;
    juce::TextEditor words;
    std::vector<std::unique_ptr<juce::TextButton>> chips;
    std::vector<Section> sections;
    std::vector<Id> lanes;
    juce::StringArray shownNames;
    juce::Rectangle<int> meter, stage, faderNames[3];
    Id lane = 0;
    float level = 0, loudest = 0, most = 0;
    juce::uint32 checking = 0;
    int followed = -1;
    bool detailed = false, wasOn = false, again = false;
};
}

std::unique_ptr<Page> makeVocalsPage (Studio& s, Shell& sh)
{
    return std::make_unique<VocalsPage> (s, sh);
}
}
