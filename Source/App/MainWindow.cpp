#include "App/AiHub.h"
#include "App/Palette.h"
#include "App/DeckBooth.h"
#include "App/MainWindow.h"
#include "Core/Demo.h"
#include "App/Pointer.h"
#include "Engine/Freeze.h"
#include <thread>

namespace lb
{
namespace
{
constexpr int kTop = 62, kBar = 34;

// ================================================================ small dialogs
class Dialog : public juce::Component
{
public:
    Dialog (const juce::String& t, std::function<void()> closer) : title (t), close (std::move (closer)) { setTitle (t); }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (4);
        const auto shape = cutCorners (r, 16);
        g.setColour (col::silver);
        g.fillPath (shape);
        g.setColour (col::green.withAlpha (0.25f));
        g.strokePath (shape, juce::PathStrokeType (6));
        g.setColour (col::green);
        g.strokePath (shape, juce::PathStrokeType (1.6f));
        g.setColour (col::ink);
        g.setFont (uiFont (22, true));
        g.drawFittedText (title, getLocalBounds().reduced (24, 16).removeFromTop (32), juce::Justification::centredLeft, 1, 0.8f);
    }
    juce::Rectangle<int> body() const { return getLocalBounds().reduced (24, 16).withTrimmedTop (40); }

protected:
    juce::TextButton* addButton (const juce::String& text, bool main, std::function<void()> f)
    {
        auto b = std::make_unique<juce::TextButton> (text);
        if (main)
        {
            b->setColour (juce::TextButton::buttonColourId, col::green);
            b->getProperties().set ("navFirst", true);
        }
        b->onClick = std::move (f);
        addAndMakeVisible (*b);
        buttons.push_back (std::move (b));
        return buttons.back().get();
    }
    void layoutButtons (juce::Rectangle<int> row)
    {
        const int w = std::min (170, row.getWidth() / std::max (1, (int) buttons.size()));
        for (auto& b : buttons)
            if (b->isVisible()) b->setBounds (row.removeFromRight (w).reduced (4, 2));
    }
    juce::String title;
    std::function<void()> close;
    std::vector<std::unique_ptr<juce::TextButton>> buttons;
};

class ConfirmDialog final : public Dialog
{
public:
    ConfirmDialog (const juce::String& q, const juce::String& yes, std::function<void()> f, std::function<void()> closer) : Dialog ({}, std::move (closer)), question (q)
    {
        setTitle (q);
        addButton (yes, true,
                   [this, f]
                   {
                       auto go = f;
                       close();
                       go();
                   });
        if (yes != "OK") addButton ("Cancel", false, [this] { close(); });
    }
    void resized() override { layoutButtons (getLocalBounds().reduced (24, 16).removeFromBottom (46)); }
    void paint (juce::Graphics& g) override
    {
        Dialog::paint (g);
        g.setColour (col::ink);
        g.setFont (uiFont (17));
        g.drawFittedText (question, getLocalBounds().reduced (28, 20).withTrimmedBottom (52), juce::Justification::centredLeft, 24, 0.8f);
    }

private:
    juce::String question;
};

// An AI wants to change the song: allow it, allow the rest of what it was asked, or not. Closed any other way: not.
class AiAskDialog final : public Dialog
{
public:
    AiAskDialog (const juce::String& source, const juce::String& what, std::function<void (int)> f, std::function<void()> closer)
        : Dialog (source + " wants to change the song", std::move (closer)), text (what), answer (std::move (f))
    {
        addButton ("Allow", true, [this] { finish (1); });
        addButton ("Allow the rest", false, [this] { finish (2); });
        addButton ("Don't", false, [this] { finish (0); });
    }
    ~AiAskDialog() override
    {
        if (answer) answer (0);
    }
    void resized() override { layoutButtons (getLocalBounds().reduced (24, 16).removeFromBottom (46)); }
    void paint (juce::Graphics& g) override
    {
        Dialog::paint (g);
        g.setColour (col::ink);
        g.setFont (uiFont (17));
        g.drawFittedText ("It wants to: " + text + ".\n\n\"Allow the rest\" lets it finish this request without asking again. Whatever it does is one step to undo.",
                          body().withTrimmedBottom (52), juce::Justification::topLeft, 8, 0.85f);
    }

private:
    void finish (int a)
    {
        auto f = std::move (answer);
        answer = nullptr;
        close();
        if (f) f (a);
    }
    juce::String text;
    std::function<void (int)> answer;
};

class TextDialog final : public Dialog
{
public:
    TextDialog (const juce::String& t, const juce::String& start, std::function<void (juce::String)> f, std::function<void()> closer) : Dialog (t, std::move (closer))
    {
        edit.setText (start, juce::dontSendNotification);
        edit.setTitle (t);
        edit.selectAll();
        edit.setFont (uiFont (18));
        edit.setInputRestrictions (200);
        addAndMakeVisible (edit);
        const auto ok = [this, f]
        {
            auto go = f;
            const auto s = edit.getText().trim();
            close();
            if (s.isNotEmpty()) go (s);
        };
        addButton ("OK", true, ok);
        addButton ("Cancel", false, [this] { close(); });
        edit.onReturnKey = ok;
        edit.onEscapeKey = [this] { close(); };
        juce::MessageManager::callAsync (
            [safe = juce::Component::SafePointer<TextDialog> (this)]
            {
                if (safe != nullptr && safe->isShowing()) safe->edit.grabKeyboardFocus();
            });
    }
    void resized() override
    {
        edit.setBounds (body().removeFromTop (38));
        layoutButtons (getLocalBounds().reduced (24, 16).removeFromBottom (46));
    }

private:
    TextBox edit;
};

// Export and Share both render in the background with a bar.
class RenderDialog final : public Dialog, private juce::Timer
{
public:
    RenderDialog (Studio& s, SocialHub* h, std::function<void()> closer)
        : Dialog (h != nullptr ? "Share this song" : "Export", std::move (closer)), studio (s), hub (h), share (h != nullptr)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &format, &stems, &note, &onShelf, &part, &fromBar, &toBar, &tail, &rateBox, &loud, &what, &pick, &fileName })
            addChildComponent (c);
        format.addItemList ({ "WAV, 24 bit", "WAV, 16 bit", "WAV, 32 bit float", "FLAC, 24 bit", "MP3, 320 kbps", "M4A (AAC), 256 kbps" }, 1);
        format.setSelectedItemIndex (0, juce::dontSendNotification);
        format.setTitle ("Format");
        format.setVisible (! share);
        stems.setButtonText (share ? "Include rendered tracks, so it can be heard without the plug-ins" : "Also write every mixer track as its own file");
        stems.setToggleState (share, juce::dontSendNotification);
        stems.setVisible (share);
        if (! share) setUpExport();
        note.setTextToShowWhenEmpty ("A note for whoever opens it", col::textSoft);
        note.setTitle ("Note");
        note.setVisible (share);
        onShelf.setButtonText ("Also put it on my shelf in Social, for friends to see and save");
        onShelf.setToggleState (share && hub->isOnline(), juce::dontSendNotification);
        onShelf.setVisible (share);
        goButton = addButton (share ? "Make pack" : "Export", true, [this] { choose(); });
        cancelButton = addButton ("Cancel", false,
                                  [this]
                                  {
                                      if (working)
                                          cancel = true;
                                      else
                                          close();
                                  });
    }
    ~RenderDialog() override
    {
        cancel = true;
        if (thread.joinable()) thread.join();
        if (working) studio.endExport();
    }
    void resized() override
    {
        auto r = body();
        if (! share)
        {
            const auto row = [&r] (int h = 40) { return r.removeFromTop (h).withTrimmedLeft (130).withTrimmedBottom (6); };
            fileName.setBounds (row());
            part.setBounds (row().removeFromLeft (300));
            auto b = row();
            fromBar.setBounds (b.removeFromLeft (150));
            b.removeFromLeft (50);
            toBar.setBounds (b.removeFromLeft (150));
            strip = row (58);
            lengthArea = row (30);
            what.setBounds (row().removeFromLeft (300));
            pick.setBounds (what.getBounds().translated (310, 0).withWidth (150));
            auto f = row();
            format.setBounds (f.removeFromLeft (210));
            f.removeFromLeft (10);
            rateBox.setBounds (f.removeFromLeft (150));
            tail.setBounds (row().removeFromLeft (300));
            loud.setBounds (row (34));
        }
        if (share)
        {
            r = body();
            listArea = r.removeFromTop (r.getHeight() - 186);
            note.setBounds (r.removeFromTop (34));
        }
        if (share) stems.setBounds (r.removeFromTop (36));
        if (share) onShelf.setBounds (r.removeFromTop (36));
        bar = getLocalBounds().reduced (24, 16).removeFromBottom (70).removeFromTop (16);
        layoutButtons (getLocalBounds().reduced (24, 16).removeFromBottom (46));
    }
    void paint (juce::Graphics& g) override
    {
        Dialog::paint (g);
        g.setFont (uiFont (14));
        if (share)
        {
            g.setColour (col::ink);
            juce::String t;
            const auto own = juce::StringArray::fromTokens (studio.settings.getValue ("ownVendors", "Homebrew"), ",", "");
            const auto list = pluginsOf (studio.doc.get(), studio.library);
            for (auto& p : list)
            {
                bool mine = false;
                for (auto& o : own) mine = mine || (o.trim().isNotEmpty() && o.trim().equalsIgnoreCase (p.ref.vendor));
                t << p.ref.name << " by " << p.ref.vendor << (mine ? ": travels in the pack, with an Install button" : ": a link to its maker goes along") << "\n";
            }
            if (list.empty()) t = "This song uses no plug-ins.";
            g.drawFittedText (t, listArea, juce::Justification::topLeft, 14, 0.7f);
        }
        else
            paintExport (g);
        if (working)
        {
            g.setColour (col::black.withAlpha (0.4f));
            g.fillRoundedRectangle (bar.toFloat(), 2);
            g.setColour (col::green);
            g.fillRoundedRectangle (bar.toFloat().withWidth ((float) bar.getWidth() * progress.load()), 2);
        }
    }

    // for tests
    ExportOptions chosenOptions (const juce::File& f) const
    {
        const auto& p = studio.doc.get();
        ExportOptions o;
        o.file = f;
        const ExportOptions::Format formats[] = { ExportOptions::Format::wav24,  ExportOptions::Format::wav16, ExportOptions::Format::wav32f,
                                                  ExportOptions::Format::flac24, ExportOptions::Format::mp3,   ExportOptions::Format::m4a };
        o.format = formats[juce::jlimit (0, 5, format.getSelectedItemIndex())];
        if (share)
        {
            o.stems = true;
            o.toBeat = (double) soundingLength (p) / kPpq;
            return o;
        }
        const double bpb = p.beatsPerBar;
        o.fromBeat = (fromBar.getValue() - 1) * bpb;
        o.toBeat = toBar.getValue() * bpb;      // to the end of that bar
        if (part.getSelectedId() == 2)
        {
            o.fromBeat = (double) p.loopStart / kPpq;
            o.toBeat = (double) p.loopEnd / kPpq;
        }
        const int w = what.getSelectedItemIndex();
        o.mix = w != 2;
        o.stems = w != 0;
        o.only = chosen;
        static constexpr double tails[] = { 0, 1, 2, 4, 8, 15 };
        o.tailSeconds = tails[juce::jlimit (0, 5, tail.getSelectedItemIndex())];
        static constexpr double rates[] = { 0, 44100, 48000, 96000 };
        o.fileRate = rates[juce::jlimit (0, 3, rateBox.getSelectedItemIndex())];
        o.normalise = loud.getToggleState();
        return o;
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        dragEnd = 0;
        if (share || working || ! strip.contains (e.getPosition())) return;
        const int x = barAt (e.x);
        dragEnd = std::abs (x - (int) fromBar.getValue()) <= std::abs (x - (int) toBar.getValue()) ? 1 : 2;
        mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragEnd == 0) return;
        part.setSelectedId (3, juce::dontSendNotification);
        if (dragEnd == 1)
            fromBar.setValue (std::min (barAt (e.x), (int) toBar.getValue()), juce::sendNotificationSync);
        else
            toBar.setValue (std::max (barAt (e.x), (int) fromBar.getValue()), juce::sendNotificationSync);
    }

private:
    int songBars() const
    {
        const auto& p = studio.doc.get();
        return std::max (1, (int) ((soundingLength (p) + p.barLength() - 1) / p.barLength()));
    }
    int barAt (int x) const { return juce::jlimit (1, songBars(), (int) ((double) (x - strip.getX()) / std::max (1, strip.getWidth()) * songBars()) + 1); }
    juce::String clockOf (double beats) const
    {
        const auto s = (int) std::lround (beats * 60 / studio.doc.get().bpm);
        return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
    }
    void setUpExport()
    {
        const auto& p = studio.doc.get();
        fileName.setVisible (true);
        fileName.setTitle ("Name");
        fileName.setInputRestrictions (120);
        fileName.setText (studio.doc.getFile() != juce::File() ? studio.doc.getFile().getFileNameWithoutExtension() : p.title, juce::dontSendNotification);
        fileName.setTooltip ("The name of the file. Where it goes is asked when you press Export");
        part.setVisible (true);
        part.setTitle ("Which part");
        part.addItem ("Whole song", 1);
        part.addItem ("The loop region", 2);
        part.setItemEnabled (2, p.loopEnd > p.loopStart);
        part.addItem ("From bar to bar", 3);
        for (size_t i = 0; i < p.locators.size() && i < 200; ++i) part.addItem ("From: " + p.locators[i].name, 100 + (int) i);
        part.onChange = [this] { partChanged(); };
        for (auto* s : { &fromBar, &toBar })
        {
            s->setVisible (true);
            s->setSliderStyle (juce::Slider::IncDecButtons);
            s->setTextBoxStyle (juce::Slider::TextBoxLeft, false, 80, 30);
            s->setRange (1, std::max (2, songBars() + 64), 1);
            s->onValueChange = [this, s]
            {
                if (part.getSelectedId() != 3) part.setSelectedId (3, juce::dontSendNotification);
                if (fromBar.getValue() > toBar.getValue()) (s == &fromBar ? toBar : fromBar).setValue (s->getValue(), juce::dontSendNotification);
                repaint();
            };
        }
        fromBar.setTitle ("First bar");
        toBar.setTitle ("Last bar");
        fromBar.setTooltip ("The export begins at the start of this bar. Type a number, or drag the left edge in the picture");
        toBar.setTooltip ("The export ends at the end of this bar. Type a number, or drag the right edge in the picture");
        part.setSelectedId (p.loop && p.loopEnd > p.loopStart ? 2 : 1, juce::dontSendNotification);
        what.setVisible (true);
        what.setTitle ("What to write");
        what.addItemList ({ "One file: the whole mix", "The mix and a file for each track", "Only a file for each track (stems)" }, 1);
        what.setSelectedItemIndex (0, juce::dontSendNotification);
        what.onChange = [this] { pick.setEnabled (what.getSelectedItemIndex() != 0); };
        pick.setVisible (true);
        pick.setEnabled (false);
        pick.setButtonText ("All tracks");
        pick.setTooltip ("Which tracks get a file of their own");
        pick.onClick = [this] { pickTracks(); };
        rateBox.setVisible (true);
        rateBox.setTitle ("Sample rate");
        rateBox.addItemList ({ "As now, " + juce::String (studio.engine.getRate() / 1000, 1) + " kHz", "44.1 kHz", "48 kHz", "96 kHz" }, 1);
        rateBox.setSelectedItemIndex (0, juce::dontSendNotification);
        tail.setVisible (true);
        tail.setTitle ("After the end");
        tail.addItemList ({ "Cut exactly at the end", "1 second for echoes", "2 seconds for echoes", "4 seconds for echoes", "8 seconds for echoes", "15 seconds for echoes" }, 1);
        tail.setSelectedItemIndex (3, juce::dontSendNotification);
        tail.onChange = [this] { repaint(); };
        loud.setVisible (true);
        loud.setButtonText ("Bring the loudest point up (or down) to -1 dB");
        loud.setTooltip ("Normalise. The stems change by the same amount, so that together they still make the mix");
        partChanged();
    }
    void partChanged()
    {
        const auto& p = studio.doc.get();
        const int id = part.getSelectedId();
        const double one = (double) p.barLength();
        int from = 1, to = songBars();
        if (id == 2)
        {
            from = (int) std::floor ((double) p.loopStart / one) + 1;
            to = std::max (from, (int) std::ceil ((double) p.loopEnd / one));
        }
        if (id == 3)
        {
            from = (int) fromBar.getValue();
            to = (int) toBar.getValue();
        }
        if (id >= 100 && id - 100 < (int) p.locators.size())
        {
            // to the next locator, or the end
            const Tick at = p.locators[(size_t) (id - 100)].at;
            Tick end = 0;
            for (auto& l : p.locators)
                if (l.at > at && (end == 0 || l.at < end)) end = l.at;
            from = (int) ((double) at / one) + 1;
            to = end > 0 ? std::max (from, (int) std::ceil ((double) end / one)) : std::max (from, songBars());
        }
        fromBar.setValue (from, juce::dontSendNotification);
        toBar.setValue (std::max (from, to), juce::dontSendNotification);
        if (id == 3) part.setSelectedId (3, juce::dontSendNotification);
        repaint();
    }
    void pickTracks()
    {
        juce::PopupMenu m;
        m.addItem (1, "All tracks", true, chosen.empty());
        m.addSeparator();
        for (auto& t : studio.doc.get().tracks)
            if (t.id != 1) m.addItem (1000 + (int) t.id, t.name, true, chosen.contains (t.id));
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (pick),
                         [safe = juce::Component::SafePointer<RenderDialog> (this)] (int r)
                         {
                             if (safe == nullptr || r == 0) return;
                             if (r == 1)
                                 safe->chosen.clear();
                             else if (! safe->chosen.erase ((Id) (r - 1000)))
                                 safe->chosen.insert ((Id) (r - 1000));
                             safe->pick.setButtonText (safe->chosen.empty() ? juce::String ("All tracks") : juce::String ((int) safe->chosen.size()) + " chosen");
                         });
    }
    void paintExport (juce::Graphics& g)
    {
        const auto& p = studio.doc.get();
        g.setColour (col::ink);
        g.setFont (uiFont (15, true));
        const std::pair<const juce::Component*, const char*> names[] = { { &fileName, "Name" }, { &part, "Which part" },    { &fromBar, "From bar" }, { &what, "What to write" },
                                                                         { &format, "Format" }, { &tail, "After the end" }, { &loud, "Loudness" } };
        for (auto& [c, n] : names) g.drawText (n, body().getX(), c->getY(), 124, c->getHeight(), juce::Justification::centredLeft);
        g.drawText ("to", fromBar.getRight(), fromBar.getY(), 50, fromBar.getHeight(), juce::Justification::centred);
        // the song from end to end
        const auto s = strip.toFloat();
        g.setColour (col::themed (0xff05080d));
        g.fillRect (s);
        const double len = std::max (1.0, (double) songBars() * (double) p.barLength());
        const int rows = std::max (1, (int) p.lanes.size());
        for (int i = 0; i < rows && i < (int) p.lanes.size(); ++i)
            for (auto& c : p.lanes[(size_t) i].clips)
            {
                if (c.type == ClipType::automation) continue;
                g.setColour (col::themed (p.lanes[(size_t) i].colour).withAlpha (p.lanes[(size_t) i].mute ? 0.2f : 0.75f));
                g.fillRect (s.getX() + (float) ((double) c.start / len) * s.getWidth(), s.getY() + (float) i * s.getHeight() / (float) rows,
                            std::max (1.0f, (float) ((double) c.length / len) * s.getWidth()), std::max (1.0f, s.getHeight() / (float) rows - 1));
            }
        const auto o = chosenOptions ({});
        const auto xOf = [&] (double beat) { return s.getX() + (float) juce::jlimit (0.0, 1.0, beat * kPpq / len) * s.getWidth(); };
        const float a = xOf (o.fromBeat), b = xOf (o.toBeat);
        g.setColour (col::black.withAlpha (0.65f));
        g.fillRect (s.withRight (a));
        g.fillRect (s.withLeft (b));
        g.setColour (col::greenLight);
        g.drawRect (juce::Rectangle<float> (a, s.getY(), std::max (2.0f, b - a), s.getHeight()), 2.0f);
        g.setColour (col::inkSoft);
        g.setFont (uiFont (14));
        g.drawFittedText (songBars() < 1 || p.songLength() == 0 ? juce::String ("The playlist is empty")
                                                                : "Starts at " + clockOf (o.fromBeat) + ", ends at " + clockOf (o.toBeat) + ", " + clockOf (o.toBeat - o.fromBeat) +
                                                                      " long" + (o.tailSeconds > 0 ? " and " + juce::String (o.tailSeconds) + " s for echoes" : juce::String()) +
                                                                      ". The song has " + juce::String (songBars()) + " bars. Drag the edges above.",
                          lengthArea, juce::Justification::centredLeft, 1, 0.75f);
    }
    void choose()
    {
        if (working) return;
        const auto& p = studio.doc.get();
        if (p.songLength() == 0 && ! share)
        {
            studio.toast ("The playlist is empty: place some clips first", true);
            return;
        }
        const auto base = studio.doc.getFile() != juce::File()
                              ? studio.doc.getFile()
                              : juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (juce::File::createLegalFileName (p.title));
        const juce::String ext = share                                ? "loopbladepack"
                                 : format.getSelectedItemIndex() == 3 ? "flac"
                                 : format.getSelectedItemIndex() == 4 ? "mp3"
                                 : format.getSelectedItemIndex() == 5 ? "m4a"
                                                                      : "wav";
        const auto wanted = juce::File::createLegalFileName (fileName.getText().trim());
        chooser = std::make_unique<juce::FileChooser> (title, share || wanted.isEmpty() ? base.withFileExtension (ext) : base.getSiblingFile (wanted + "." + ext), "*." + ext);
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, ext] (const juce::FileChooser& c)
                              {
                                  if (c.getResult() != juce::File()) begin (c.getResult().withFileExtension (ext));
                              });
    }
    void begin (const juce::File& f)
    {
        target = f;
        options = chosenOptions (f);
        render = true;
        if (share)
        {
            renders = juce::File::createTempFile ("");
            renders.createDirectory();
            options.file = renders.getChildFile ("mix.flac");
            options.format = ExportOptions::Format::flac24;
            options.stems = true;
            render = stems.getToggleState() && options.toBeat > 0;
        }
        studio.beginExport();
        snapshot = studio.doc.get();
        working = true;
        finished = false;
        cancel = false;
        goButton->setEnabled (false);
        thread = std::thread (
            [this]
            {
                result = juce::Result::ok();
                if (render)
                    result = exportSong (studio.engine, snapshot, options,
                                         [this] (float v)
                                         {
                                             progress = v;
                                             return ! cancel.load();
                                         });
                finished = true;
            });
        startTimerHz (20);
    }
    void timerCallback() override
    {
        repaint (bar);
        if (! finished) return;
        stopTimer();
        thread.join();
        working = false;
        studio.endExport();
        auto r = result;
        if (r.wasOk() && share)
        {
            PackOptions o;
            o.out = target;
            if (render) o.renders = renders;
            o.ownVendors = juce::StringArray::fromTokens (studio.settings.getValue ("ownVendors", "Homebrew"), ",", "");
            o.ownVendors.trim();
            o.ownVendors.removeEmptyStrings();
            o.note = note.getText();
            r = writePack (snapshot, studio.library, o);
            if (r.wasOk() && onShelf.getToggleState()) hub->putOnShelf (target, snapshot, o.note);
        }
        if (renders != juce::File()) renders.deleteRecursively();
        auto& s = studio;
        const auto f = target;
        close();
        if (r.failed())
            s.toast (r.getErrorMessage(), true);
        else
        {
            s.toast ((share ? "Pack ready: " : "Exported ") + f.getFileName());
            (f.existsAsFile() ? f : f.getParentDirectory()).revealToUser();
        }
    }
    Studio& studio;
    SocialHub* const hub;
    const bool share;
    juce::ComboBox format;
    juce::ToggleButton stems, onShelf, loud;
    TextBox note, fileName;
    juce::ComboBox part, tail, rateBox, what;
    juce::Slider fromBar, toBar;
    juce::TextButton pick;
    std::set<Id> chosen;
    juce::Rectangle<int> strip, lengthArea;
    int dragEnd = 0;
    juce::TextButton *goButton = nullptr, *cancelButton = nullptr;
    juce::Rectangle<int> bar, listArea;
    std::unique_ptr<juce::FileChooser> chooser;
    std::thread thread;
    std::atomic<bool> cancel { false }, finished { false };
    std::atomic<float> progress { 0 };
    bool working = false, render = true;
    juce::Result result { juce::Result::ok() };
    ExportOptions options;
    juce::File target, renders;
    Project snapshot;
};

// Something that takes the engine for itself for a while.
class WorkDialog final : public Dialog, private juce::Timer
{
public:
    using Job = std::function<juce::Result (const std::function<bool (float)>&)>;
    WorkDialog (Studio& s, const juce::String& t, const Project& render, Job j, std::function<void (juce::Result)> d, std::function<void()> closer)
        : Dialog (t, std::move (closer)), studio (s), job (std::move (j)), done (std::move (d))
    {
        addButton ("Cancel", false, [this] { cancel = true; });
        studio.beginExport (&render);
        thread = std::thread (
            [this]
            {
                result = job (
                    [this] (float v)
                    {
                        progress = v;
                        return ! cancel.load();
                    });
                finished = true;
            });
        startTimerHz (30);
    }
    ~WorkDialog() override
    {
        cancel = true;
        if (thread.joinable())
        {
            thread.join();
            studio.endExport();
        }
    }
    void paint (juce::Graphics& g) override
    {
        Dialog::paint (g);
        auto b = body().removeFromTop (30).reduced (0, 5).toFloat();
        g.setColour (col::black.withAlpha (0.4f));
        g.fillRect (b);
        g.setColour (col::green);
        g.fillRect (b.withWidth (b.getWidth() * progress.load()));
        g.setColour (col::inkSoft);
        g.setFont (uiFont (15));
        g.drawText ("The song is silent meanwhile.", body().withTrimmedTop (34).removeFromTop (24), juce::Justification::centredLeft);
    }

private:
    void timerCallback() override
    {
        repaint();
        if (! finished) return;
        stopTimer();
        thread.join();
        studio.endExport();
        const auto r = result;
        const auto after = done;
        close();
        after (r);
    }
    Studio& studio;
    Job job;
    std::function<void (juce::Result)> done;
    std::thread thread;
    std::atomic<bool> cancel { false }, finished { false };
    std::atomic<float> progress { 0 };
    juce::Result result { juce::Result::ok() };
};

// Everything that can be undone and redone, in order: click a line to go back (or forward) to just after it.
class HistoryDialog final : public Dialog, private juce::ListBoxModel, private Studio::Watcher
{
public:
    HistoryDialog (Studio& s, std::function<void()> closer) : Dialog ("Undo history", std::move (closer)), studio (s)
    {
        list.setRowHeight (30);
        list.setTitle ("Undo steps");
        addAndMakeVisible (list);
        addButton ("Close", true, [this] { close(); });
        studio.addListener (this);
        read();
    }
    ~HistoryDialog() override { studio.removeListener (this); }
    void resized() override
    {
        Dialog::resized();
        list.setBounds (body().withTrimmedTop (22));
    }
    void paint (juce::Graphics& g) override
    {
        Dialog::paint (g);
        g.setColour (col::inkSoft);
        g.setFont (uiFont (14));
        g.drawText ("Click a step to go back to just after it. Greyed steps were undone: click one to redo up to it.", body().removeFromTop (20), juce::Justification::centredLeft);
    }
    // rows: what can be redone (furthest first, greyed), what has been done (latest first: where the song is now),
    // and last the song as it was before any of it
    int getNumRows() override { return (int) (redo.size() + undo.size()) + 1; }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        const int r = (int) redo.size(), u = (int) undo.size();
        const bool future = row < r, now = row == r;
        if (now || selected)
        {
            g.setColour (now ? col::green.withAlpha (0.35f) : col::green.withAlpha (0.15f));
            g.fillRect (0, 0, w, h);
        }
        juce::String text;
        if (future)
            text = redo[(size_t) (r - 1 - row)];
        else if (row < r + u)
            text = undo[(size_t) (u - 1 - (row - r))];
        else
            text = "As it was opened";
        g.setFont (uiFont (15, now));
        g.setColour (future ? col::inkSoft.withAlpha (0.6f) : col::ink);
        g.drawText (text, 12, 0, w - 90, h, juce::Justification::centredLeft);
        if (now)
        {
            g.setFont (uiFont (13, true));
            g.drawText ("NOW", w - 76, 0, 64, h, juce::Justification::centredRight);
        }
    }
    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        // a greyed step: redone up to and including it; a done step: everything after it undone
        const int r = (int) redo.size();
        studio.doc.jump (row < r ? r - row : -(row - r));
    }

private:
    void studioChanged() override { read(); }
    void read()
    {
        undo = studio.doc.undoNames();
        redo = studio.doc.redoNames();
        list.updateContent();
        list.selectRow ((int) redo.size(), true, true);
        list.scrollToEnsureRowIsOnscreen ((int) redo.size());
        repaint();
    }
    Studio& studio;
    juce::ListBox list { "History", this };
    std::vector<juce::String> undo, redo;
};

// A song opening: its plug-ins one by one, with Cancel. The song before plays on until the last one is open.
class OpeningDialog final : public Dialog, private juce::Timer
{
public:
    OpeningDialog (Studio& s, const juce::String& name, std::function<void()> closer) : Dialog ("Opening " + name, std::move (closer)), studio (s)
    {
        addButton ("Cancel", false, [this] { studio.cancelOpen(); });
        startTimerHz (20);
    }
    void paint (juce::Graphics& g) override
    {
        Dialog::paint (g);
        auto b = body().removeFromTop (30).reduced (0, 5).toFloat();
        g.setColour (col::black.withAlpha (0.4f));
        g.fillRect (b);
        g.setColour (col::green);
        g.fillRect (b.withWidth (b.getWidth() * studio.openingProgress()));
        g.setColour (col::inkSoft);
        g.setFont (uiFont (15));
        g.drawText ("Opening " + studio.openingWhat() + "... The song you had plays on until this one is ready.", body().withTrimmedTop (34).removeFromTop (24),
                    juce::Justification::centredLeft);
    }

private:
    void timerCallback() override { repaint(); }
    Studio& studio;
};

// What a received pack needs, and how to get it.
class PackDialog final : public Dialog, private Studio::Watcher
{
public:
    PackDialog (Studio& s, PackInfo i, std::function<void()> closer)
        : Dialog (i.title.isEmpty() ? juce::String ("Shared song") : i.title, std::move (closer)), studio (s), info (std::move (i))
    {
        studio.addListener (this);
        hear = addButton ("Hear rendered tracks", false,
                          [this]
                          {
                              studio.doc.edit ("Use rendered tracks", [this] (Project& p)
                                               { useRenders (p, info, [this] (const juce::File& f) { return studio.engine.assets.facts (f.getFullPathName()).seconds; }); });
                              studio.setSongMode (true);
                              studio.toast ("Playing the rendered tracks. Undo brings the instruments back");
                              close();
                          });
        hear->setVisible (! info.stems.isEmpty());
        addButton ("Done", true, [this] { close(); });
        build();
    }
    ~PackDialog() override { studio.removeListener (this); }
    void resized() override
    {
        auto r = body();
        r.removeFromTop (info.note.isEmpty() ? 26 : 60);
        for (auto& row : rows)
        {
            row.area = r.removeFromTop (38);
            row.action->setBounds (row.area.withLeft (row.area.getRight() - 170).reduced (2));
        }
        layoutButtons (getLocalBounds().reduced (24, 16).removeFromBottom (46));
    }
    void paint (juce::Graphics& g) override
    {
        Dialog::paint (g);
        auto r = body();
        g.setColour (col::ink);
        g.setFont (uiFont (15));
        if (info.note.isNotEmpty()) g.drawFittedText (info.note, r.removeFromTop (34), juce::Justification::topLeft, 2, 0.8f);
        int lost = 0;
        for (auto& row : rows) lost += studio.library.find (info.plugins[row.index].ref) == nullptr;
        g.setFont (uiFont (14));
        g.setColour (col::inkSoft);
        g.drawFittedText (lost == 0 ? "You have every plug-in this song uses."
                                    : juce::String (lost) + " plug-ins are not installed. Their settings are kept and come alive once they are." +
                                          (info.stems.isEmpty() ? "" : " Until then you can hear the rendered tracks."),
                          r.removeFromTop (24), juce::Justification::centredLeft, 2, 0.8f);
        for (auto& row : rows)
        {
            const auto& p = info.plugins[row.index];
            const bool have = studio.library.find (p.ref) != nullptr;
            g.setColour (have ? col::greenDark : col::ink);
            g.setFont (uiFont (16, true));
            g.drawFittedText (p.ref.name + "  ", row.area.withTrimmedRight (180), juce::Justification::centredLeft, 1, 0.8f);
            g.setFont (uiFont (13));
            g.drawFittedText (p.ref.vendor + (p.version.isNotEmpty() ? "  " + p.version : juce::String()) +
                                  (have                     ? "  installed"
                                   : p.bundled.isNotEmpty() ? "  included"
                                                            : ""),
                              row.area.withTrimmedRight (184), juce::Justification::centredRight, 1, 0.8f);
        }
    }

private:
    void libraryChanged() override
    {
        build();
        repaint();
    }
    void build()
    {
        rows.clear();
        for (size_t i = 0; i < info.plugins.size() && i < 12; ++i)
        {
            const auto& p = info.plugins[i];
            Row row;
            row.index = i;
            const bool have = studio.library.find (p.ref) != nullptr;
            row.action = std::make_unique<juce::TextButton> (have ? "Ready" : p.bundled.isNotEmpty() ? "Install" : "Get it from its maker");
            row.action->setEnabled (! have);
            row.action->onClick = [this, i]
            {
                const auto& q = info.plugins[i];
                if (q.bundled.isEmpty())
                {
                    makerPage (q.ref).launchInDefaultBrowser();
                    return;
                }
                // a plug-in is a program: say so, and only go ahead on a second press
                if (armed != (int) i)
                {
                    armed = (int) i;
                    rows[i].action->setButtonText ("I trust the sender");
                    studio.toast (q.ref.name + " is a program from whoever made this pack. Install it only if you trust them.", true);
                    return;
                }
                const auto r = installBundled (info, q, userVst3Folder());
                studio.toast (r.wasOk() ? q.ref.name + " installed. Checking it now..." : r.getErrorMessage(), r.failed());
                studio.library.rescan (false);
            };
            addAndMakeVisible (*row.action);
            rows.push_back (std::move (row));
        }
        resized();
    }
    struct Row
    {
        size_t index = 0;
        juce::Rectangle<int> area;
        std::unique_ptr<juce::TextButton> action;
    };
    Studio& studio;
    PackInfo info;
    std::vector<Row> rows;
    juce::TextButton* hear = nullptr;
    int armed = -1;
};

class TourDialog final : public Dialog
{
public:
    TourDialog (Shell& sh, std::function<void (const juce::String&)> light_, std::function<void()> closer) : Dialog ({}, std::move (closer)), shell (sh), light (std::move (light_))
    {
        nextButton = addButton ("Next", true, [this] { go (at + 1); });
        skipButton = addButton ("Next blade", false, [this] { go (nextBlade()); });
        backButton = addButton ("Back", false, [this] { go (at - 1); });
        addButton ("Skip", false, [this] { finish(); });
        go (0);
    }
    void resized() override { layoutButtons (getLocalBounds().reduced (24, 16).removeFromBottom (46)); }
    void paint (juce::Graphics& g) override
    {
        Dialog::paint (g);
        const auto& s = tourStops()[(size_t) at];
        auto r = body().withTrimmedBottom (54);
        // how far through
        auto bar = r.removeFromTop (5).toFloat();
        g.setColour (col::ink.withAlpha (0.15f));
        g.fillRect (bar);
        g.setColour (col::green);
        g.fillRect (bar.withWidth (bar.getWidth() * (float) (at + 1) / (float) tourStops().size()));
        r.removeFromTop (8);
        if (s.tryThis.isNotEmpty())
        {
            auto tip = r.removeFromBottom (44);
            g.setColour (col::green.withAlpha (0.16f));
            g.fillRoundedRectangle (tip.toFloat(), 6);
            g.setColour (col::ink);
            g.setFont (uiFont (15, true));
            g.drawFittedText ("Try:  " + s.tryThis, tip.reduced (10, 2), juce::Justification::centredLeft, 2, 0.8f);
            r.removeFromBottom (6);
        }
        g.setColour (col::ink);
        g.setFont (uiFont (17));
        g.drawFittedText (s.text, r, juce::Justification::topLeft, 9, 0.75f);
        g.setFont (uiFont (14, true));
        g.setColour (col::inkSoft);
        g.drawText (s.page + "   " + juce::String (at + 1) + " of " + juce::String ((int) tourStops().size()), getLocalBounds().reduced (26, 18).removeFromTop (28),
                    juce::Justification::topRight);
    }

private:
    int nextBlade() const
    {
        int i = at;
        while (i < (int) tourStops().size() && tourStops()[(size_t) i].page == tourStops()[(size_t) at].page) ++i;
        return i;
    }
    void finish()
    {
        light ({});
        close();
    }
    void go (int i)
    {
        if (i >= (int) tourStops().size())
        {
            finish();
            return;
        }
        at = std::max (0, i);
        title = tourStops()[(size_t) at].title;
        shell.showPage (tourStops()[(size_t) at].page);
        light (tourStops()[(size_t) at].point);
        nextButton->setButtonText (at + 1 == (int) tourStops().size() ? "Finish" : "Next");
        skipButton->setEnabled (nextBlade() < (int) tourStops().size());
        backButton->setEnabled (at > 0);
        repaint();
    }
    Shell& shell;
    std::function<void (const juce::String&)> light;
    int at = 0;
    juce::TextButton *nextButton = nullptr, *skipButton = nullptr, *backButton = nullptr;
};
// The getting-started list. Ticks itself off as things are done.
class HelperPanel final : public juce::Component
{
public:
    HelperPanel (Studio& s, Shell& sh) : studio (s), shell (sh)
    {
        for (size_t i = 0; i < helperSteps().size(); ++i)
        {
            auto b = std::make_unique<juce::TextButton> ("Show me");
            b->setTitle ("Show me: " + helperSteps()[i].title);
            b->onClick = [this, i] { shell.showPage (helperSteps()[i].page); };
            addAndMakeVisible (*b);
            buttons.push_back (std::move (b));
        }
        addAndMakeVisible (close);
        close.onClick = [this] { shell.showHelper (false); };
        done.resize (helperSteps().size());
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        close.setBounds (r.removeFromTop (30).removeFromRight (64));
        r.removeFromTop (26);
        h = std::min (76, r.getHeight() / (int) buttons.size());
        for (auto& b : buttons) b->setBounds (r.removeFromTop (h).withSizeKeepingCentre (r.getWidth(), 28).removeFromRight (82));
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 14);
        g.setColour (col::text);
        g.setFont (uiFont (20, true));
        g.drawText ("Your first song", 14, 10, 200, 30, juce::Justification::centredLeft);
        int n = 0;
        for (bool d : done) n += d;
        g.setFont (uiFont (14));
        g.setColour (col::textSoft);
        g.drawText (juce::String (n) + " of " + juce::String ((int) done.size()) + " done", 14, 40, 200, 22, juce::Justification::centredLeft);
        for (size_t i = 0; i < done.size(); ++i)
        {
            auto r = juce::Rectangle<int> (12, 68 + (int) i * h, getWidth() - 112, h);
            auto tick = r.removeFromLeft (28).toFloat().withSizeKeepingCentre (20, 20);
            g.setColour (done[i] ? col::green : col::black.withAlpha (0.4f));
            g.fillEllipse (tick);
            if (done[i])
            {
                juce::Path p;
                p.startNewSubPath (tick.getX() + 5, tick.getCentreY());
                p.lineTo (tick.getCentreX() - 1, tick.getBottom() - 5);
                p.lineTo (tick.getRight() - 4, tick.getY() + 6);
                g.setColour (col::white);
                g.strokePath (p, juce::PathStrokeType (2.5f));
            }
            r.removeFromLeft (6);
            g.setColour (done[i] ? col::textSoft : col::text);
            g.setFont (uiFont (15, true));
            g.drawFittedText (helperSteps()[i].title, r.removeFromTop (22), juce::Justification::centredLeft, 1, 0.8f);
            g.setFont (uiFont (13));
            g.setColour (col::textSoft);
            g.drawFittedText (helperSteps()[i].how, r, juce::Justification::topLeft, 3, 0.8f);
        }
    }
    void check()
    {
        bool changed = false;
        for (size_t i = 0; i < done.size(); ++i)
        {
            const bool d = done[i] || helperSteps()[i].done (studio);
            changed = changed || d != done[i];
            done[i] = d;
        }
        if (changed) repaint();
    }

private:
    Studio& studio;
    Shell& shell;
    std::vector<std::unique_ptr<juce::TextButton>> buttons;
    std::vector<bool> done;
    juce::TextButton close { "Close" };
    int h = 70;
};
}

// ================================================================ main
MainComponent::MainComponent (Studio& s) : studio (s), nav (*this)
{
    // the theme: a file in the Themes folder, where the built-in ones are written the first time
    setThemeFolder (s.dataFolder.getChildFile ("Themes"));
    if (! loadTheme (s.settings.getValue ("themeName", "Blade"))) loadTheme ("Blade");
    look.refreshColours();
    tokensShown = themeTokens();
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    setLookAndFeel (&look);
    setWantsKeyboardFocus (true);
    setTitle ("Loopblade");
    infoOn = s.settings.getBoolValue ("infoBar", true);
    for (auto* c : std::initializer_list<juce::Component*> { &playButton, &stopButton, &recordButton, &loopButton, &undoButton, &redoButton, &clickButton, &countButton, &autoButton, &tempo,
                                                             &keyButton, &shareButton, &exportButton, &settingsButton, &fullButton, &bluetoothButton, &infoButton, &helpButton, &aiButton })
    {
        addAndMakeVisible (c);
        c->setWantsKeyboardFocus (false);
    }
    playButton.onClick = [this] { studio.togglePlay(); };
    stopButton.onClick = [this] { studio.stop(); };
    recordButton.onClick = [this] { studio.setRecording (! studio.isRecording()); };
    loopButton.onClick = [this] { studio.doc.edit ("Loop", [] (Project& p) { p.loop = ! p.loop; }); };
    undoButton.onClick = [this] { studio.doc.undo(); };
    redoButton.onClick = [this] { studio.doc.redo(); };
    // right-click either for the whole history
    undoButton.addMouseListener (&historyClicks, false);
    redoButton.addMouseListener (&historyClicks, false);
    historyClicks.onRight = [this] { showHistory(); };
    keyButton.setTitle ("Key of the song");
    keyButton.setTooltip ("The key of the song. House, Dubstep, the sample library and Auto tune all go by it");
    keyButton.onClick = [this] { keyMenu(); };
    clickButton.setTooltip ("Metronome");
    clickButton.onClick = [this] { studio.setMetronome (! studio.engine.getMetronome()); };
    countButton.setTooltip ("Count-in and metronome: how many bars are counted before recording, and how the click sounds");
    countButton.onClick = [this] { clickMenu(); };
    autoButton.setTitle ("Write automation");
    autoButton.setTooltip ("Write automation: while the song plays, every control you move writes its automation. Hold Shift while moving one to leave it alone");
    autoButton.setColour (juce::TextButton::buttonOnColourId, col::bad);
    autoButton.onClick = [this] { studio.setAutoWrite (! studio.autoWrite); };
    shareButton.setTooltip ("Make one file of this song to give to someone: samples, plug-in settings and rendered tracks included");
    shareButton.onClick = [this] { shareDialog(); };
    bluetoothButton.onClick = [this] { pairController(); };
    infoButton.setTooltip ("Info bar (F2): explains whatever you point at");
    infoButton.onClick = [this] { setInfoBar (! infoOn); };
    helpButton.setTooltip ("Help (F1)");
    aiButton.setTitle ("Copilot");
    aiButton.setTooltip ("Copilot (F4): ask an AI to make or change things in the song, or to teach you how");
    aiButton.onClick = [this] { showCopilot (copilot == nullptr && ! detached.contains ("Copilot")); };
    // an AI that must ask before it changes anything asks here
    studio.ai().ask = [this] (const juce::String& source, const juce::String& what, std::function<void (int)> answer)
    { setOverlay (std::make_unique<AiAskDialog> (source, what, std::move (answer), [this] { closeOverlay(); }), 620, 270); };
    helpButton.onClick = [this] { showPage ("Help"); };
    exportButton.setTooltip ("Export the song: which bars, which tracks, which format");
    exportButton.onClick = [this] { exportDialog(); };
    settingsButton.onClick = [this] { showPage ("Settings"); };
    fullButton.onClick = [this] { toggleFullScreen(); };
    tempo.setRange (kMinBpm, kMaxBpm, 0);
    tempo.onDone = [this] { studio.doc.endJoin(); };
    tempo.setTitle ("Tempo");
    tempo.setTooltip ("Tempo. Hold and drag up or down for whole steps; double-click to type any number. Controller: hold A and push up or down");
    tempo.onValueChange = [this]
    {
        const double v = tempo.getValue();
        if (v != studio.doc.get().bpm) studio.doc.edit ("Tempo", [v] (Project& p) { p.bpm = v; }, "tempo");
    };
    nav.onMoved = [this] { focusMoved(); };
    nav.onBack = [this]
    {
        if (overlay)
            closeOverlay();
        else if (browser)
            showBrowser (false);
        else if (currentPage() != "Home")
            showPage ("Home");
    };
    pads.onButton = [this] (PadButton b, bool down, bool repeated) { padButton (b, down, repeated); };
    setup = PadSetup::fromText (studio.settings.getValue ("padSetup"));
    ScriptRunner::Hands hands;
    hands.act = [this] (const juce::String& n) { return doThing (n); };
    hands.key = [this] (const juce::KeyPress& k)
    {
        const juce::ScopedValueSetter<bool> was (keysFromScript, true);
        keyPressed (k);
    };
    hands.bpm = [this] { return studio.doc.get().bpm; };
    hands.setBpm = [this] (double v) { studio.doc.edit ("Tempo", [v] (Project& p) { p.bpm = juce::jlimit (20.0, 400.0, v); }, "tempo"); };
    hands.beat = [this] { return studio.engine.isPlaying() ? studio.engine.getBeat() : -1.0; };
    hands.beatsPerBar = [this] { return studio.doc.get().beatsPerBar; };
    hands.say = [this] (const juce::String& w) { studio.toast (w); };
    hands.script = [this] (const juce::String& n) { return setup.script (n); };
    hands.known = [this] (const juce::String& n) { return knownThing (n); };
    scripts = std::make_unique<ScriptRunner> (std::move (hands));
    pads.onAnalog = [this] (const PadState& p, float dt) { padAnalog (p, dt); };
    pads.onConnection = [this] (const PadState& p)
    {
        studio.toast (p.connected ? p.name + " connected" : juce::String ("Controller disconnected"));
        nav.visible = p.connected;
        repaint();
    };
    pads.mayAct = [this] { return studio.settings.getBoolValue ("padRemote") || RemoteInstance::programIsInFront(); };
    if (const auto m = s.settings.getValue ("padMap"); m.isNotEmpty()) pads.setMap (padMapFrom (m, defaultPadMap (0)));
    studio.surfaces.onWindowCommand = [this] (Command c)
    {
        if (c == Command::nextBlade) step (1);
        if (c == Command::previousBlade) step (-1);
        if (c == Command::save) saveDialog (false);
    };
    addChildComponent (cover);
    addChildComponent (slideName);
    // with the screen's own frames, and by the clock: a late frame makes nothing slower
    frames = std::make_unique<juce::VBlankAttachment> (this,
                                                       [this] (double)
                                                       {
                                                           studio.perf().vblank (juce::Time::getMillisecondCounterHiRes() * 0.001, isShowing());
                                                           advanceSlide();
                                                       });
    perfShown = studio.settings.getBoolValue ("perfShown");
    addChildComponent (popup);
    popup.onClick = [this] { showPage ("Social"); };
    popup.onSound = [this] { laser(); };
    studio.onFreeze = [this] (Id track, int what)
    {
        if (what == 0) unfreezeTrack (studio, track);
        if (what == 1) freezeTrack (studio, *this, track);
        if (what == 2) flattenTrack (studio, track);
    };
    studio.addListener (this);
    hub = std::make_unique<SocialHub> (studio, studio.dataFolder.getChildFile ("Social"));
    if (studio.settings.getBoolValue ("socialAuto"))
        if (const auto e = hub->goOnline(); e.isNotEmpty()) studio.toast (e, true);
    buildPages();
    buildShortcuts();
    // a song's own layout of windows: back when it opens, taken when it is saved
    // at once, not a moment later: a page changed later would surprise whoever has moved on since
    studio.onSongOpened = [this] { applyLayout (studio.doc.get().layout); };
    studio.beforeSave = [this] { studio.rememberLayout (currentLayout()); };
    setSize (1440, 860);
    showPage (s.settings.getValue ("startPage", "Home"));
    finishAnimation();
    studioChanged();
    startTimerHz (60);
}

MainComponent::~MainComponent()
{
    studio.ai().ask = nullptr;
    studio.onSongOpened = nullptr;
    studio.beforeSave = nullptr;
    // the sections come home first: their windows do not own them
    for (auto& [what, w] : detached)
        if (auto* c = w->getContentComponent())
            while (c->getNumChildComponents() > 0) c->removeChildComponent (0);
    detached.clear();
    tools.clear();      // their windows go before the look they are drawn with
    stopTimer();
    frames.reset();
    studio.onFreeze = nullptr;
    studio.surfaces.onWindowCommand = nullptr;
    studio.removeListener (this);
    overlay.reset();
    helper.reset();
    copilot.reset();
    browser.reset();
    pages.clear();
    hub.reset();
    setLookAndFeel (nullptr);
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

void MainComponent::buildPages()
{
    const auto keep = current < (int) pages.size() && ! pages.empty() ? currentPage() : juce::String();
    pages.clear();
    using Make = std::unique_ptr<Page> (*) (Studio&, Shell&);
    // from left to right as a song is made: sounds, ideas, notes, the song, voices, the mix, the stage
    const std::pair<const char*, Make> all[] = { { "Home", makeHomePage },     { "Arsenal", makeArsenalPage },   { "Sampler", makeSamplerPage },   { "Serrated Blade", makeSerratedPage },
                                                 { "Rack", makeRackPage },         { "Playlist", makePlaylistPage }, { "Session", makeSessionPage },
                                                 { "Record", makeRecordPage }, { "Vocals", makeVocalsPage },     { "Mixer", makeMixerPage },       { "CD Blade", makeCdPage },
                                                 { "Social", makeSocialPage }, { "Settings", makeSettingsPage }, { "Help", makeHelpPage } };
    for (auto& [name, make] : all)
    {
        if (studio.settings.getBoolValue ("hide" + juce::String (name))) continue;
        pages.push_back (make (studio, *this));
        addChildComponent (*pages.back());
    }
    current = 0;
    for (int i = 0; i < (int) pages.size(); ++i)
        if (pages[(size_t) i]->getName() == keep) current = i;
    cover.end();
    layoutPages();
}

juce::StringArray MainComponent::pageNames() const
{
    juce::StringArray a;
    for (auto& p : pages) a.add (p->getName());
    return a;
}
juce::String MainComponent::currentPage() const
{
    return pages.empty() ? juce::String() : pages[(size_t) current]->getName();
}

juce::Rectangle<int> MainComponent::bladeOf (const juce::String& name) const
{
    for (int i = 0; i < (int) pages.size(); ++i)
        if (pages[(size_t) i]->getName() == name) return bladeTab (i);
    return {};
}

// ---------------------------------------------------------------- geometry
int MainComponent::tabWidth() const
{
    if (! pages.empty() && pages[(size_t) current]->wantsRoom()) return 24;
    if (compactBlades()) return 44;
    // narrower the more there are, but never too thin to hit
    return juce::jlimit (26, 44, getWidth() * 36 / 100 / std::max (1, (int) pages.size() - 1));
}

bool MainComponent::compactBlades() const
{
    return pages.size() > 3 && ! studio.settings.getBoolValue ("allBlades");
}

int MainComponent::bladeSlot (int i) const
{
    const int n = (int) pages.size();
    if (n == 0 || i == current) return -1;
    const int ahead = (i - current + n) % n;
    return ahead == 1 ? 0 : ahead == 2 ? 1 : -1;
}

void MainComponent::bladesMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Every blade");
    for (int i = 0; i < (int) pages.size(); ++i)
        m.addItem (i + 1, pages[(size_t) i]->getName() + (detached.contains (pages[(size_t) i]->getName()) ? "  (in its own window)" : ""), true, i == current);
    // any of them on another screen, and back
    juce::PopupMenu apart;
    for (int i = 0; i < (int) pages.size(); ++i)
        if (const auto n = pages[(size_t) i]->getName(); n != "Home") apart.addItem (500 + i, n, true, detached.contains (n));
    m.addSubMenu ("In a window of its own (tick again to bring back)", apart);
    m.addSeparator();
    m.addItem (1000, "Show every blade at once", true, false);
    const auto tab = bladeTab ((current + 2) % std::max (1, (int) pages.size()));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (tab)).withDeletionCheck (*this),
                     [this] (int r)
                     {
                         if (r >= 1 && r <= (int) pages.size()) showPage (pages[(size_t) r - 1]->getName());
                         if (r >= 500 && r - 500 < (int) pages.size())
                         {
                             const auto n = pages[(size_t) r - 500]->getName();
                             detached.contains (n) ? dock (n) : detach (n, {});
                         }
                         if (r == 1000)
                         {
                             studio.settings.setValue ("allBlades", true);
                             themeChanged();
                             studio.toast ("Every blade is shown. Settings > Look can make it two again");
                         }
                     });
}

void MainComponent::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    // over the blades, the wheel turns them round
    for (int i = 0; i < (int) pages.size(); ++i)
        if (i != current && bladeTab (i).contains (e.getPosition()))
        {
            // one blade a turn of the wheel, however fast it spins: a touchpad sends many
            const auto now = juce::Time::getMillisecondCounter();
            if (! overlay && std::abs (w.deltaY) > 0.01f && now - lastWheelTurn > 180)
            {
                lastWheelTurn = now;
                step (w.deltaY < 0 ? 1 : -1);
            }
            return;
        }
}

juce::Rectangle<int> MainComponent::pageArea() const
{
    auto r = getLocalBounds().withTrimmedTop (kTop).withTrimmedBottom (kBar);
    const int n = (int) pages.size();
    if (compactBlades())
    {
        r.removeFromLeft (8);
        r.removeFromRight (8 + 2 * tabWidth());
        return r;
    }
    r.removeFromLeft (8 + current * tabWidth());
    r.removeFromRight (8 + (n - 1 - current) * tabWidth());
    return r;
}

juce::Rectangle<int> MainComponent::bladeTab (int i) const
{
    const auto r = getLocalBounds().withTrimmedTop (kTop).withTrimmedBottom (kBar);
    const int n = (int) pages.size();
    if (compactBlades())
    {
        const int slot = bladeSlot (i);
        if (slot < 0) return {};
        return { r.getRight() - 4 - (2 - slot) * tabWidth(), r.getY(), tabWidth(), r.getHeight() };
    }
    if (i < current) return { 4 + i * tabWidth(), r.getY(), tabWidth(), r.getHeight() };
    if (i > current) return { r.getRight() - 4 - (n - i) * tabWidth(), r.getY(), tabWidth(), r.getHeight() };
    return {};
}

void MainComponent::layoutPages()
{
    auto area = pageArea();
    auto inner = area;
    const bool browserHere = browser && ! detached.contains ("Browser");
    if (browserHere) browser->setBounds (inner.removeFromLeft (std::min (300, inner.getWidth() / 3)).reduced (6, 6));
    const bool copilotHere = copilot && ! detached.contains ("Copilot");
    if (copilotHere) copilot->setBounds (inner.removeFromRight (std::min (430, inner.getWidth() * 2 / 5)).reduced (6, 6));
    if (helper) helper->setBounds (inner.removeFromRight (std::min (360, inner.getWidth() * 2 / 5)).reduced (6, 6));
    for (int i = 0; i < (int) pages.size(); ++i)
    {
        auto& p = *pages[(size_t) i];
        if (detached.contains (p.getName())) continue;      // in its own window
        if (i == current)
        {
            p.setVisible (true);
            p.setBounds (inner);
        }
        else
            p.setVisible (false);
    }
    if (browserHere) browser->toFront (false);
    if (helper) helper->toFront (false);
    if (copilotHere) copilot->toFront (false);
    aiButton.setToggleState (copilot != nullptr, juce::dontSendNotification);
    cover.setBounds (getLocalBounds().withTrimmedTop (kTop).withTrimmedBottom (kBar));
    cover.toFront (false);
    slideName.place (area);
    slideName.toFront (false);
    popup.toFront (false);
    if (overlay)
    {
        placeOverlay();
        overlay->toFront (false);
    }
}

void MainComponent::finishAnimation()
{
    cover.end();
    slideName.setVisible (false);
    layoutPages();
    repaint();
}

// Everything between the bars as it is now, at the resolution of the screen.
juce::Image MainComponent::picture (float scale)
{
    juce::Image im (juce::Image::RGB, juce::roundToInt (std::ceil ((float) getWidth() * scale)), juce::roundToInt (std::ceil ((float) getHeight() * scale)), false);
    juce::Graphics g (im);
    g.addTransform (juce::AffineTransform::scale (scale));
    g.reduceClipRegion (getLocalBounds().withTrimmedTop (kTop).withTrimmedBottom (kBar));
    paint (g);
    for (auto* c : std::initializer_list<juce::Component*> { pages[(size_t) current].get(), browser.get(), helper.get(), copilot && ! detached.contains ("Copilot") ? copilot.get() : nullptr })
        if (c != nullptr && c->isVisible())
        {
            juce::Graphics::ScopedSaveState s (g);
            if (! g.reduceClipRegion (c->getBounds())) continue;
            g.setOrigin (c->getPosition());
            c->paintEntireComponent (g, false);
        }
    return im;
}

void MainComponent::advanceSlide()
{
    if (cover.isVisible() && ! cover.advance())
    {
        cover.end();
        repaint();
    }
    slideName.advance();
}

void MainComponent::resized()
{
    auto r = getLocalBounds().removeFromTop (kTop).reduced (10, 9);
    playButton.setBounds (r.removeFromLeft (54).reduced (2, 0));
    stopButton.setBounds (r.removeFromLeft (48).reduced (2, 0));
    recordButton.setBounds (r.removeFromLeft (48).reduced (2, 0));
    loopButton.setBounds (r.removeFromLeft (48).reduced (2, 0));
    r.removeFromLeft (6);
    clockArea = r.removeFromLeft (getWidth() >= 1300 ? 170 : 104);
    r.removeFromLeft (6);
    const bool narrow = getWidth() < 1300;
    tempo.setBounds (r.removeFromLeft (narrow ? 110 : 130).reduced (0, 4));
    keyButton.setBounds (r.removeFromLeft (narrow ? 48 : 64).reduced (2, 3));
    clickButton.setBounds (r.removeFromLeft (narrow ? 52 : 58).reduced (2, 3));
    countButton.setBounds (r.removeFromLeft (narrow ? 62 : 70).reduced (2, 3));
    autoButton.setBounds (r.removeFromLeft (narrow ? 50 : 56).reduced (2, 3));
    undoButton.setBounds (r.removeFromLeft (narrow ? 50 : 60).reduced (2, 3));
    redoButton.setBounds (r.removeFromLeft (narrow ? 50 : 60).reduced (2, 3));
    const bool wide = getWidth() >= 1180;
    infoButton.setVisible (wide);
    helpButton.setVisible (wide);
    fullButton.setBounds (r.removeFromRight (44).reduced (2, 3));
    settingsButton.setBounds (r.removeFromRight (44).reduced (2, 3));
    helpButton.setBounds (wide ? r.removeFromRight (54).reduced (2, 3) : juce::Rectangle<int>());
    infoButton.setBounds (wide ? r.removeFromRight (54).reduced (2, 3) : juce::Rectangle<int>());
    aiButton.setBounds (r.removeFromRight (44).reduced (2, 3));
    // in a narrow window pairing a controller steps aside for the Copilot: it is in Settings > Controller too
    bluetoothButton.setVisible (wide);
    bluetoothButton.setBounds (wide ? r.removeFromRight (44).reduced (2, 3) : juce::Rectangle<int>());
    shareButton.setBounds (r.removeFromRight (62).reduced (2, 3));
    exportButton.setBounds (r.removeFromRight (66).reduced (2, 3));
    meterArea = r.reduced (12, 8);
    barArea = getLocalBounds().removeFromBottom (kBar);
    popup.place (getLocalBounds());
    layoutPages();
}

// ---------------------------------------------------------------- painting
void MainComponent::paintStill (juce::Graphics& g)
{
    const auto accent = pages.empty() ? col::green : (theme().accent == 0 ? pages[(size_t) current]->accent : col::green);
    drawBackdrop (g, getLocalBounds(), accent);
    // top strip
    auto top = getLocalBounds().removeFromTop (kTop).toFloat();
    if (theme().highContrast)
        g.setColour (col::black);
    else
        g.setGradientFill (juce::ColourGradient (col::themed (0xff121822), 0, 0, col::themed (0xff070a10), 0, top.getBottom(), false));
    g.fillRect (top);
    g.setColour (accent);
    g.fillRect (top.removeFromBottom (3));
    // blades
    const bool compact = compactBlades();
    for (int i = 0; i < (int) pages.size(); ++i)
    {
        if (i == current || bladeTab (i).isEmpty()) continue;
        const auto& p = *pages[(size_t) i];
        const auto r = bladeTab (i).toFloat();
        const bool left = ! compact && i < current;
        // the second of the two is see-through: the rest of the loop is behind it
        const bool behind = compact && bladeSlot (i) == 1;
        if (behind) g.beginTransparencyLayer (0.38f);
        // a straight blade, its inner edge cut at both ends and alight
        const float in = left ? r.getRight() - 3 : r.getX() + 3, outer = left ? r.getX() + 1 : r.getRight() - 1, sign = left ? -1.0f : 1.0f, cut = 16;
        juce::Path shape, edge;
        shape.startNewSubPath (outer, r.getY() + 4);
        shape.lineTo (in + sign * cut, r.getY() + 4);
        shape.lineTo (in, r.getY() + 4 + cut);
        shape.lineTo (in, r.getBottom() - 4 - cut * 2);
        shape.lineTo (in + sign * cut, r.getBottom() - 4);
        shape.lineTo (outer, r.getBottom() - 4);
        shape.closeSubPath();
        edge.startNewSubPath (in + sign * cut, r.getY() + 4);
        edge.lineTo (in, r.getY() + 4 + cut);
        edge.lineTo (in, r.getBottom() - 4 - cut * 2);
        edge.lineTo (in + sign * cut, r.getBottom() - 4);
        if (theme().highContrast)
            g.setColour (col::black);
        else
            g.setGradientFill (juce::ColourGradient (col::themed (0xff05080d).interpolatedWith (p.accent, 0.10f), outer, 0,
                                                     col::themed (0xff05080d).interpolatedWith (p.accent, 0.30f), in, 0, false));
        g.fillPath (shape);
        if (! theme().highContrast)
        {
            g.setColour (p.accent.withAlpha (0.22f * theme().glossiness));
            g.strokePath (edge, juce::PathStrokeType (5));
        }
        g.setColour (theme().highContrast ? col::white : p.accent);
        g.strokePath (edge, juce::PathStrokeType (1.6f));
        drawIcon (g, p.icon, { r.getX() + r.getWidth() / 2 - 11, r.getY() + 26, 20, 20 }, p.accent.interpolatedWith (col::white, 0.45f));
        {
            juce::Graphics::ScopedSaveState save (g);
            g.addTransform (juce::AffineTransform::rotation (left ? -juce::MathConstants<float>::halfPi : juce::MathConstants<float>::halfPi, r.getCentreX(), r.getCentreY()));
            g.setColour (col::white);
            g.setFont (uiFont (18, true));
            g.drawText (p.getName().toUpperCase(), juce::Rectangle<float> (r.getCentreX() - 120, r.getCentreY() - 14, 240, 28), juce::Justification::centred);
        }
        if (detached.contains (p.getName()) && ! behind)
        {
            // in a window of its own: a small window, and a click brings it to the front
            const auto box = juce::Rectangle<float> (r.getCentreX() - 9, r.getBottom() - 40, 18, 14);
            g.setColour (p.accent.interpolatedWith (col::white, 0.5f));
            g.drawRect (box, 1.5f);
            g.fillRect (box.withHeight (4));
        }
        if (behind)
        {
            g.endTransparencyLayer();
            // how many more, solid on top of it
            const int more = (int) pages.size() - 2;
            const auto badge = juce::Rectangle<float> (r.getX() + 4, r.getBottom() - 70, r.getWidth() - 8, 30);
            g.setColour (col::themed (0xff05080d).withAlpha (0.85f));
            g.fillRoundedRectangle (badge, 6);
            g.setColour (theme().highContrast ? col::white : p.accent.interpolatedWith (col::white, 0.3f));
            g.drawRoundedRectangle (badge, 6, 1.4f);
            g.setColour (col::white);
            g.setFont (uiFont (15, true));
            g.drawFittedText ("+" + juce::String (more), badge.toNearestInt(), juce::Justification::centred, 1, 0.6f);
        }
    }
}

void MainComponent::paint (juce::Graphics& g)
{
    const auto accent = pages.empty() ? col::green : (theme().accent == 0 ? pages[(size_t) current]->accent : col::green);
    {
        // the backdrop and the blades change only with the size, the section and the theme
        const auto& th = theme();
        const float scale = juce::jlimit (0.5f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        juce::String key;
        key << getWidth() << "," << getHeight() << "," << scale << "," << current << "," << (int) pages.size() << "," << th.accent << "," << (int) th.highContrast
            << (int) th.darkMode << (int) th.boldText << "," << th.glossiness << "," << th.textScale << "," << tabWidth() << "," << (int) accent.getARGB() << "," << (int) compactBlades();
        auto it = std::find_if (stills.begin(), stills.end(), [&key] (auto& x) { return x.first == key; });
        if (it == stills.end())
        {
            if (stills.size() >= 8) stills.erase (stills.begin());
            juce::Image fresh (juce::Image::RGB, std::max (1, juce::roundToInt (std::ceil ((float) getWidth() * scale))),
                               std::max (1, juce::roundToInt (std::ceil ((float) getHeight() * scale))), false);
            juce::Graphics sg (fresh);
            sg.addTransform (juce::AffineTransform::scale (scale));
            paintStill (sg);
            stills.push_back ({ key, fresh });
            it = stills.end() - 1;
        }
        g.drawImageTransformed (it->second, juce::AffineTransform::scale (1 / scale));
    }
    // clock
    drawInset (g, clockArea.toFloat(), 8);
    const double beat = studio.engine.getBeat();
    const int bpb = studio.doc.get().beatsPerBar;
    g.setColour (studio.engine.isPlaying() ? col::greenLight : col::text);
    g.setFont (uiFont (25, true));
    const int bar = (int) (beat / bpb);
    if (const int left = studio.engine.getCountIn(); left > 0)
    {
        g.setColour (col::warn);
        g.drawFittedText ("in " + juce::String (left), clockArea.reduced (8, 0), juce::Justification::centred, 1, 0.7f);
    }
    else
        g.drawFittedText (readout (bar + 1, skin().hex ? 2 : 1) + " : " + readout ((int) beat % bpb + 1) + " : " + readout ((int) (beat * 4) % 4 + 1), clockArea.reduced (8, 0),
                          juce::Justification::centred, 1, 0.7f);
    // song name and master meter
    if (meterArea.getWidth() > 60)
    {
        auto m = meterArea;
        g.setColour (col::text);
        g.setFont (uiFont (14, true));
        g.drawFittedText ((studio.doc.getFile() != juce::File() ? studio.doc.getFile().getFileNameWithoutExtension() : studio.doc.get().title) + (studio.doc.isDirty() ? " *" : ""),
                          m.removeFromTop (m.getHeight() - 10), juce::Justification::centredLeft, 1, 0.7f);
        g.setColour (col::black.withAlpha (0.5f));
        g.fillRect (m);
        if (skin().meter == Skin::Meter::bar)
        {
            g.setColour (masterLevel >= 1 ? col::bad : masterLevel > 0.8f ? col::warn : col::greenLight);
            g.fillRect (m.toFloat().withWidth ((float) m.getWidth() * gainToFader (std::min (2.0f, masterLevel))));
        }
        else
            drawMeterFill (g, m.toFloat(), gainToFader (std::min (2.0f, masterLevel)), false);
    }
    // bottom bar: what the mouse or the focus is on, or how to move
    g.setColour (theme().highContrast ? col::black : col::themed (0xff070a10));
    g.fillRect (barArea);
    g.setColour (accent.withAlpha (0.5f));
    g.fillRect (barArea.withHeight (1));
    auto b = barArea.reduced (14, 0);
    const auto& pad = pads.state();
    juce::String text = infoOn && infoShown.isNotEmpty() ? infoShown : pad.connected ? nav.hint() : pages.empty() ? juce::String() : pages[(size_t) current]->help();
    if (pad.connected && pointerActive()) text = "Pointer: left stick moves, A clicks, X right-clicks, right stick scrolls, B or left-stick press leaves";
    auto right = b.removeFromRight (pad.connected ? 250 : 210);
    g.setColour (col::text);
    g.setFont (uiFont (15));
    g.drawFittedText (text, b, juce::Justification::centredLeft, 1, 0.75f);
    g.setColour (col::textSoft);
    g.setFont (uiFont (13));
    g.drawFittedText (
        (pad.connected ? pad.name + "   " : juce::String()) + "CPU " + juce::String ((int) std::lround (studio.engine.getCpu() * 100)) + "%   " +
            (studio.engine.getLateBlocks() > 0 ? juce::String (studio.engine.getLateBlocks()) + (studio.engine.getLateBlocks() == 1 ? " dropout   " : " dropouts   ") : juce::String()) +
            (studio.library.isScanning()
                 ? "checking plug-ins"
                 : juce::String ((int) std::count_if (studio.library.entries().begin(), studio.library.entries().end(), [] (auto& x) { return ! x.hidden; })) + " plug-ins"),
        right, juce::Justification::centredRight, 1, 0.75f);
}

void MainComponent::paintOverChildren (juce::Graphics& g)
{
    if (skin().scanlines && ! theme().highContrast)
    {
        // lines over everything, as a screen of old
        g.setColour (col::black.withAlpha (0.22f * skin().textureStrength + 0.06f));
        for (int y = 0; y < getHeight(); y += 3) g.fillRect (0, y, getWidth(), 1);
    }
    if (lit != nullptr && lit->isShowing() && overlay)
    {
        const auto l = getLocalArea (lit, lit->getLocalBounds()).toFloat().expanded (5);
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (col::warn.withAlpha (0.2f));
            g.drawRoundedRectangle (l.expanded ((float) i * 2), 8, 3);
        }
        g.setColour (col::warn);
        g.drawRoundedRectangle (l, 8, 2.5f);
    }
    if (! cover.isVisible() && (nav.visible || studio.settings.getBoolValue ("alwaysFocus")))
        if (const auto r = nav.focusBounds(); ! r.isEmpty()) drawFocus (g, r.toFloat().expanded (1), 8);
    // at the bottom, the newest lowest: the controls are at the top
    int y = getHeight() - kBar - 52;
    for (int k = (int) toasts.size() - 1; k >= std::max (0, (int) toasts.size() - 3); --k)
    {
        const auto& t = toasts[(size_t) k];
        const auto f = uiFont (16, true);
        const int w = std::min (getWidth() - 80, (int) juce::GlyphArrangement::getStringWidth (f, t.text) + 60);
        const auto r = juce::Rectangle<int> ((getWidth() - w) / 2, y, w, 42).toFloat();
        drawGloss (g, r, 12, t.warning ? col::bad : col::green, true);
        g.setColour (col::white);
        g.setFont (f);
        g.drawFittedText (t.text, r.reduced (18, 2).toNearestInt(), juce::Justification::centred, 2, 0.75f);
        y -= 48;
    }
    if (perfShown) paintPerformance (g);
    studio.perf().painted();
}

// ---------------------------------------------------------------- moving between blades
// Set by hand, or found: from the notes, from what is heard, or from a file.
void MainComponent::keyMenu()
{
    juce::PopupMenu m, minors, majors;
    const auto& p = studio.doc.get();
    m.addSectionHeader (p.key < 0 ? juce::String ("The key of the song is not known yet") : "The song is in " + studio.songKeyText());
    m.addItem (1, "Find it from the notes");
    m.addItem (2, "Find it by listening, or from a file...");
    for (int k = 0; k < 12; ++k)
    {
        minors.addItem (100 + k, noteName (k) + " minor", true, p.key == k && p.minor);
        majors.addItem (200 + k, noteName (k) + " major", true, p.key == k && ! p.minor);
    }
    m.addSubMenu ("Minor", minors);
    m.addSubMenu ("Major", majors);
    m.addItem (3, "Not known", p.key >= 0);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (keyButton).withDeletionCheck (*this),
                     [this] (int r)
                     {
                         if (r == 1)
                         {
                             int key = -1;
                             bool minor = true;
                             if (keyOfNotes (studio, key, minor))
                             {
                                 studio.setSongKey (key, minor);
                                 studio.toast ("The notes sound like " + studio.songKeyText());
                             }
                             else
                                 studio.toast ("There are no notes to go by yet. Let it listen instead");
                         }
                         if (r == 2 && pageNames().contains ("Vocals"))
                         {
                             showPage ("Vocals");
                             if (onFindKey) onFindKey (juce::File());
                         }
                         if (r == 3) studio.setSongKey (-1, true);
                         if (r >= 100 && r < 112) studio.setSongKey (r - 100, true);
                         if (r >= 200 && r < 212) studio.setSongKey (r - 200, false);
                     });
}

void MainComponent::openTool (const juce::String& name)
{
    auto& w = tools[name];
    if (w == nullptr)
        if (auto p = makeToolPage (name, studio, *this))
        {
            w = std::make_unique<ToolWindow> (studio, std::move (p));
            w->onKey = [this] (const juce::KeyPress& k) { return keyPressed (k); };
            w->onKeyState = [this] (bool d) { return keyStateChanged (d); };
        }
    if (w == nullptr) return;
    w->navigator().visible = nav.visible;
    w->setVisible (true);
    w->toFront (true);
    w->page().refresh();
    frontTool = w.get();
}

void MainComponent::showPage (const juce::String& name)
{
    // what were blades are plug-ins now: they open in their own window
    for (auto& t : toolPlugins())
        if (name == t.name)
        {
            openTool (name);
            return;
        }
    frontTool = nullptr;
    if (auto* w = sectionWindow (name))
    {
        // it is in a window of its own: that window comes to the front
        w->setMinimised (false);
        w->toFront (true);
        return;
    }
    int to = -1;
    for (int i = 0; i < (int) pages.size(); ++i)
        if (pages[(size_t) i]->getName() == name) to = i;
    if (to < 0 && studio.settings.getBoolValue ("hide" + name)) studio.toast (name + " is hidden. Settings can show it again", true);
    if (to < 0 || to == current) return;
    if (name != "Home" && name != "Help" && name != "Settings" && ! overlay) studio.settings.setValue ("lastBlade", name);
    const bool move = ! theme().reduceMotion && getWidth() > 0 && isShowing();
    float pixels = 1;
    if (auto* peer = getPeer()) pixels = (float) peer->getPlatformScaleFactor() * juce::Component::getApproximateScaleFactorForComponent (this);
    // a picture that moves for a quarter of a second need not be sharp: a large one is drawn at half the size, in a quarter of the time
    if ((float) getWidth() * pixels > 1300) pixels *= 0.5f;
    // what was on its way is taken as having come
    juce::Image was;
    if (move) was = cover.isVisible() && cover.latest().isValid() ? cover.latest() : picture (pixels);
    // two at a time they go round: forward slides in from the right, back from the left
    const int n = (int) pages.size();
    const bool right = compactBlades() ? (to - current + n) % n <= n / 2 : to > current;
    const float leaving = (float) pageArea().getX(), leavingRight = (float) pageArea().getRight();
    cover.end();
    const int was_ = current;
    current = to;
    // sized for its place before it is shown
    layoutPages();
    auto& p = *pages[(size_t) current];
    p.refresh();
    if (move)
    {
        const auto area = pageArea().toFloat();
        cover.begin (was, picture (pixels), pixels, right, right ? std::max (leavingRight, area.getRight()) : std::min (leaving, area.getX()),
                     right ? std::min (leaving, area.getX()) : std::max (leavingRight, area.getRight()), p.accent);
        if (compactBlades())
        {
            // the two blades turn with it: one step on or back, else they fade across
            const int ahead = (current - was_ + n) % n;
            const auto bounds = getLocalBounds().withTrimmedTop (kTop).withTrimmedBottom (kBar);
            const auto strip = juce::Rectangle<int> (bounds.getRight() - 4 - 2 * tabWidth(), bounds.getY(), 2 * tabWidth() + 4, bounds.getHeight());
            cover.turnBlades (strip.toFloat(), (float) tabWidth(), ahead == 1 ? 1 : ahead == n - 1 ? -1 : 0);
        }
        cover.toFront (false);
    }
    slideName.show (p.getName(), p.icon, p.accent);
    popup.toFront (false);
    if (overlay) overlay->toFront (false);
    nav.setScope (overlay ? overlay.get() : nullptr);
    if (! overlay)
    {
        auto list = Navigator::candidates (p);
        juce::Component* first = list.empty() ? nullptr : list.front();
        for (auto* c : list)
            if (c->getProperties().contains ("navFirst"))
            {
                first = c;
                break;
            }
        nav.focus (first);
    }
    repaint();
}

void MainComponent::step (int by)
{
    const int n = (int) pages.size();
    if (n > 0 && ! overlay) showPage (pages[(size_t) ((current + by + n) % n)]->getName());
}

void MainComponent::mouseDown (const juce::MouseEvent& e)
{
    nav.visible = false;
    if (barArea.contains (e.getPosition()) && e.x > barArea.getRight() - 260 && ! overlay)
    {
        showPerformance (! perfShown);
        return;
    }
    for (int i = 0; i < (int) pages.size(); ++i)
        if (i != current && bladeTab (i).contains (e.getPosition()))
        {
            grabKeyboardFocus();
            if (overlay) return;
            if (e.mods.isPopupMenu())
            {
                // a section on another screen
                const auto n = pages[(size_t) i]->getName();
                juce::PopupMenu m;
                m.addItem (1, "Open " + n);
                if (detached.contains (n))
                    m.addItem (3, "Back into the main window");
                else
                    m.addItem (2, "In a window of its own (another screen)", n != "Home");
                m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (bladeTab (i))).withDeletionCheck (*this),
                                 [this, n] (int r)
                                 {
                                     if (r == 1) showPage (n);
                                     if (r == 2) detach (n, {});
                                     if (r == 3) dock (n);
                                 });
                return;
            }
            if (compactBlades() && bladeSlot (i) == 1)
                bladesMenu();      // the see-through one: all of them, to pick from
            else
                showPage (pages[(size_t) i]->getName());
            return;
        }
    grabKeyboardFocus();
}

// ---------------------------------------------------------------- overlays
void MainComponent::setOverlay (std::unique_ptr<juce::Component> c, int w, int h)
{
    closeOverlay();
    overlay = std::move (c);
    overlayW = w;
    overlayH = h;
    addAndMakeVisible (*overlay);
    overlay->getProperties().set ("overlay", true);
    for (auto& p : pages) p->setEnabled (false);
    layoutPages();
    nav.setScope (overlay.get());
    nav.focusFirst();
    repaint();
}

void MainComponent::closeOverlay()
{
    if (! overlay) return;
    lit = nullptr;
    // it may be running its own button's callback, so it is destroyed a moment later
    auto old = std::shared_ptr<juce::Component> (std::move (overlay));
    old->setVisible (false);
    removeChildComponent (old.get());
    juce::MessageManager::callAsync ([old] {});
    for (auto& p : pages) p->setEnabled (true);
    nav.setScope (nullptr);
    nav.focusFirst();
    if (isShowing()) grabKeyboardFocus();
    repaint();
}

void MainComponent::confirm (const juce::String& q, const juce::String& yes, std::function<void()> f)
{
    setOverlay (std::make_unique<ConfirmDialog> (q, yes, std::move (f), [this] { closeOverlay(); }), q.length() > 500 ? 640 : 560, q.length() > 500 ? 560 : q.length() > 160 ? 460 : 220);
}

void MainComponent::askText (const juce::String& t, const juce::String& start, std::function<void (juce::String)> f)
{
    setOverlay (std::make_unique<TextDialog> (t, start, std::move (f), [this] { closeOverlay(); }), 480, 190);
}

void MainComponent::startTour()
{
    showHelper (false);
    setOverlay (std::make_unique<TourDialog> (
                    *this, [this] (const juce::String& s) { lightUp (s); },
                    [this]
                    {
                        studio.settings.setValue ("toured", true);
                        closeOverlay();
                    }),
                640, 330);
}

namespace
{
juce::Component* shownAs (juce::Component& c, const juce::String& name)
{
    if (! c.isVisible() || c.getProperties().contains ("overlay")) return nullptr;
    if (c.getTitle() == name) return &c;
    if (auto* b = dynamic_cast<juce::Button*> (&c); b != nullptr && b->getButtonText() == name) return b;
    for (auto* x : c.getChildren())
        if (auto* f = shownAs (*x, name)) return f;
    return nullptr;
}
}

// The tour points at what it speaks of.
void MainComponent::lightUp (const juce::String& name)
{
    lit = nullptr;
    if (name.isNotEmpty()) lit = shownAs (*this, name);
    // out of the way of what is lit
    placeOverlay();
    repaint();
}

void MainComponent::placeOverlay()
{
    if (! overlay) return;
    const int w = std::min (overlayW, getWidth() - 40), h = std::min (overlayH, getHeight() - 40);
    auto r = getLocalBounds().withSizeKeepingCentre (w, h);
    if (lit != nullptr)
    {
        const auto l = getLocalArea (lit, lit->getLocalBounds());
        // in the half it is not in
        if (r.intersects (l.expanded (12))) r.setY (l.getCentreY() < getHeight() / 2 ? getHeight() - h - kBar - 20 : kTop + 20);
    }
    overlay->setBounds (r);
}

// Everything that can be gone to, or done.
void MainComponent::showPalette()
{
    auto all = things();
    for (auto& s : setup.scripts) all.push_back ({ s.name, "Script", s.shortcut + " " + s.text.substring (0, 200), [this, n = s.name] { runScript (n); } });
    setOverlay (makePalette (std::move (all), [this] { closeOverlay(); }), 680, 460);
}

juce::String MainComponent::knownThing (const juce::String& name)
{
    const auto n = name.trim();
    for (auto& t : things())
        if (t.title.equalsIgnoreCase (n)) return t.title;
    return {};
}

bool MainComponent::doThing (const juce::String& name)
{
    for (auto& t : things())
        if (t.title.equalsIgnoreCase (name.trim()))
        {
            t.go();
            return true;
        }
    return false;
}

void MainComponent::padSetupChanged()
{
    studio.settings.setValue ("padSetup", setup.toText());
}

std::vector<FoundThing> MainComponent::things()
{
    std::vector<FoundThing> all;
    const auto add = [&all] (const juce::String& title, const juce::String& kind, const juce::String& words, std::function<void()> go)
    { all.push_back ({ title, kind, words, std::move (go) }); };
    for (auto& p : pages)
    {
        const auto n = p->getName();
        add (n, "Blade", p->help(), [this, n] { showPage (n); });
        if (n != "Home")
            add (detached.contains (n) ? n + " back into the main window" : n + " in a window of its own", "Window", "detach undock monitor screen display float",
                 [this, n] { detached.contains (n) ? dock (n) : detach (n, {}); });
    }
    add (detached.contains ("Browser") ? juce::String ("Samples back into the main window") : juce::String ("Samples in a window of its own"), "Window",
         "browser detach monitor screen display float", [this] { detached.contains ("Browser") ? dock ("Browser") : detach ("Browser", {}); });
    for (auto& t : toolPlugins()) add (t.name, "Plug-in", juce::String (t.blurb) + " built in loopblade song", [this, n = juce::String (t.name)] { openTool (n); });
    add ("Play or stop", "Do", "space start", [this] { studio.togglePlay(); });
    add ("Record", "Do", "", [this] { studio.setRecording (! studio.isRecording()); });
    add ("Catch what I just played", "Do", "capture midi notes retrospective",
         [this]
         {
             if (const auto e = studio.catchPlayed(); e.isNotEmpty())
                 studio.toast (e);
             else
                 showPage ("Rack");
         });
    add ("Build a song from all patterns", "Do", "arrange arrangement structure finish",
         [this]
         {
             juce::PopupMenu m;
             addShapes (m, studio, 1);
             m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (keyButton).withDeletionCheck (*this),
                              [this] (int r)
                              {
                                  if (r > 0) buildFrom (studio, *this, 0, r - 1);
                              });
         });
    add ("Check my mix", "Do", "loudness lufs reference master balance",
         [this]
         {
             showPage ("Mixer");
             if (onShowCheck) onShowCheck();
         });
    add ("Find the key", "Do", "auto tune scale",
         [this]
         {
             showPage ("Vocals");
             if (onFindKey) onFindKey (juce::File());
         });
    add ("Auto tune", "Do", "pitch vocal voice",
         [this]
         {
             showPage ("Vocals");
             if (onFindKey) onFindKey (juce::File());
         });
    add ("Save", "Do", "", [this] { saveDialog (false); });
    add ("Save as...", "Do", "", [this] { saveDialog (true); });
    add ("Open a song...", "Do", "load", [this] { openDialog(); });
    add ("Export...", "Do", "wav flac mp3 stems render bounce", [this] { exportDialog(); });
    add ("Share...", "Do", "pack", [this] { shareDialog(); });
    add ("Undo", "Do", "", [this] { studio.doc.undo(); });
    add ("Undo history", "Do", "history steps back list go back undo many", [this] { showHistory(); });
    add ("Copilot", "Do", "ai chat claude assistant copilot ask help me make", [this] { showCopilot (true); });
    add (perfShown ? "Performance numbers off" : "Performance numbers", "Do", "fps frame rate cpu dropouts xruns memory speed slow profile startup time", [this] { showPerformance (! perfShown); });
    add ("Crash reports and the log", "Do", "crash report log bug problem error closed dump",
         [this]
         {
             const auto f = studio.dataFolder.getChildFile ("Crash reports");
             f.createDirectory();
             f.startAsProcess();
         });
    add ("Open the sample song", "Do", "demo example tutorial showcase fl ableton learn", [this] { openSampleSong(); });
    // Motion's gestures on the selected track, over the loop when it is on, else eight bars from the playhead
    for (int i = 0; i < (int) motion::Gesture::count; ++i)
    {
        const auto g = (motion::Gesture) i;
        add (juce::String ("Motion: ") + motion::gestureName (g), "Do", juce::String ("automation automate smart move sound design ") + motion::gestureBlurb (g),
             [this, g]
             {
                 const auto [from, to] = studio.motionSpan (-1);
                 studio.applyMotion (motion::gestureName (g), motion::gesture (g, studio.motionControls (studio.track), from, to, 0.7f, (juce::uint32) juce::Time::currentTimeMillis()),
                                     from, to);
             });
    }
    add ("Go to the start", "Do", "rewind home beginning", [this] { studio.engine.seek (0); });
    add ("Next blade", "Do", "page", [this] { step (1); });
    add ("Blade before", "Do", "page previous", [this] { step (-1); });
    add ("Silence everything", "Do", "panic stuck notes", [this] { studio.engine.panic(); });
    add ("Find anything", "Do", "palette search", [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe) safe->showPalette(); }); });
    add ("Stop scripts", "Do", "", [this] { scripts->stopAll(); });
    add ("Redo", "Do", "", [this] { studio.doc.redo(); });
    add ("Loop on or off", "Do", "", [this] { loopButton.triggerClick(); });
    add ("Metronome on or off", "Do", "click", [this] { studio.setMetronome (! studio.engine.getMetronome()); });
    add ("Samples", "Do", "browser library sounds", [this] { showBrowser (true); });
    add ("Full screen", "Do", "", [this] { toggleFullScreen(); });
    add ("Take the tour", "Do", "help learn", [this] { startTour(); });
    add ("Steps to a first song", "Do", "help get started", [this] { showHelper (true); });
    add ("New track in the mixer", "Do", "",
         [this]
         {
             Id id = 0;
             studio.doc.edit ("Add track", [&] (Project& p) { id = p.addTrack ("Track " + juce::String ((int) p.tracks.size())).id; });
             studio.selectTrack (id);
             showPage ("Mixer");
         });
    const auto& p = studio.doc.get();
    for (auto& c : p.channels)
        add (c.name, "Instrument", "channel rack",
             [this, id = c.id]
             {
                 studio.selectChannel (id);
                 showPage ("Rack");
             });
    for (auto& t : p.tracks)
        add (t.name, "Mixer track", "",
             [this, id = t.id]
             {
                 studio.selectTrack (id);
                 showPage ("Mixer");
             });
    for (auto& x : p.patterns)
        add (x->name, "Pattern", "",
             [this, id = x->id]
             {
                 studio.selectPattern (id);
                 showPage ("Rack");
             });
    for (auto& l : p.locators)
        add (l.name, "Place in the song", "marker locator bar " + juce::String ((int) (l.at / p.barLength()) + 1),
             [this, at = l.at]
             {
                 studio.engine.seek ((double) at / kPpq);
                 showPage ("Playlist");
             });
    for (auto& e : studio.library.entries())
        if (! e.hidden && ! e.quarantined)
            add (e.desc.name, e.desc.isInstrument ? "Add instrument" : "Add effect", e.desc.manufacturerName + " " + e.desc.category,
                 [this, ref = e.ref()] { studio.addPlugin (ref); });
    for (auto& k : allKinds())
        if (k.kind != DeviceKind::none && k.kind != DeviceKind::plugin)
            add (k.name, k.instrument ? "Add instrument" : "Add effect", juce::String (k.blurb) + " built in",
                 [this, kind = k.kind, inst = k.instrument]
                 {
                     if (inst)
                         studio.addInstrument (kind);
                     else
                         studio.addEffect (studio.track, kind);
                 });
    for (auto& s : studio.booth->sets) add (s.name, "Set list", "cd blade dj", [this] { showPage ("CD Blade"); });
    for (auto& h : helpTopics()) add (h.title, "Help", h.body.substring (0, 200), [this, page = h.page] { showPage ("Help"); });
    return all;
}

void MainComponent::work (const juce::String& title, const Project& render, std::function<juce::Result (const std::function<bool (float)>&)> job,
                          std::function<void (juce::Result)> done)
{
    if (studio.isExporting()) return;
    setOverlay (std::make_unique<WorkDialog> (studio, title, render, std::move (job), std::move (done), [this] { closeOverlay(); }), 480, 200);
}

void MainComponent::toggleFullScreen()
{
    auto* w = findParentComponentOfClass<juce::ResizableWindow>();
    auto& d = juce::Desktop::getInstance();
    if (w == nullptr) return;
    const bool on = d.getKioskModeComponent() == nullptr;
    d.setKioskModeComponent (on ? w : nullptr, false);
    if (on) studio.toast ("Full screen. F11 goes back");
}

void MainComponent::showHistory()
{
    setOverlay (std::make_unique<HistoryDialog> (studio, [this] { closeOverlay(); }), 520, 560);
}

void MainComponent::exportDialog()
{
    setOverlay (std::make_unique<RenderDialog> (studio, nullptr, [this] { closeOverlay(); }), 700, 560);
}

void MainComponent::shareDialog()
{
    studio.gatherStates();
    setOverlay (std::make_unique<RenderDialog> (studio, hub.get(), [this] { closeOverlay(); }), 620, 500);
}

void MainComponent::showPackResult (const PackInfo& i)
{
    setOverlay (std::make_unique<PackDialog> (studio, i, [this] { closeOverlay(); }), 680, std::min (620, 250 + (int) std::min<size_t> (12, i.plugins.size()) * 38));
}

void MainComponent::showBrowser (bool on)
{
    if (detached.contains ("Browser"))
    {
        if (on)
            detached["Browser"]->toFront (true);
        else
        {
            dock ("Browser");      // then it closes as it would have
            showBrowser (false);
        }
        return;
    }
    if (on == (browser != nullptr)) return;
    if (on)
    {
        browser = makeBrowser (studio, *this);
        addAndMakeVisible (*browser);
    }
    else
    {
        auto old = std::shared_ptr<juce::Component> (std::move (browser));
        removeChildComponent (old.get());
        juce::MessageManager::callAsync ([old] {});
    }
    layoutPages();
    if (on) nav.focus (browser.get());
}

// ---------------------------------------------------------------- sections in windows of their own
namespace
{
// A section of the main window (a page, or the browser) in a window of its own, for another screen. It does not own the
// section: closing the window puts the section back. Keys it has no use for go to the main window.
class SectionWindow final : public juce::DocumentWindow
{
public:
    SectionWindow (const juce::String& what, juce::Component& section, juce::Colour accent)
        : juce::DocumentWindow (what + " - Loopblade", col::panelDark, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton | juce::DocumentWindow::maximiseButton),
          holder (section, accent)
    {
        setName (what);
        setTitle (what + " (in a window of its own)");
        setUsingNativeTitleBar (true);
        setContentNonOwned (&holder, false);
        setResizable (true, false);
        setResizeLimits (420, 300, 8000, 5000);
        setWantsKeyboardFocus (true);
    }
    std::function<void()> onClose;
    std::function<bool (const juce::KeyPress&)> onKey;
    void closeButtonPressed() override
    {
        if (onClose) onClose();
    }
    bool keyPressed (const juce::KeyPress& k) override { return onKey != nullptr && onKey (k); }
    struct Holder final : juce::Component
    {
        Holder (juce::Component& s, juce::Colour c) : section (s), accent (c)
        {
            addAndMakeVisible (section);
            setSize (1100, 720);
        }
        void paint (juce::Graphics& g) override { drawBackdrop (g, getLocalBounds(), accent.isTransparent() ? col::green : accent); }
        void resized() override { section.setBounds (getLocalBounds().reduced (6)); }
        juce::Component& section;
        juce::Colour accent;
    } holder;
};

// whether a window there would be on a screen that is connected now
bool onAScreen (juce::Rectangle<int> r)
{
    if (r.getWidth() < 100 || r.getHeight() < 100) return false;
    for (auto& d : juce::Desktop::getInstance().getDisplays().displays)
        if (d.userArea.getIntersection (r).getWidth() >= 100 && d.userArea.getIntersection (r).getHeight() >= 60) return true;
    return false;
}
}

Page* MainComponent::pageNamed (const juce::String& n) const
{
    for (auto& p : pages)
        if (p->getName() == n) return p.get();
    return nullptr;
}

juce::DocumentWindow* MainComponent::sectionWindow (const juce::String& what) const
{
    auto it = detached.find (what);
    return it == detached.end() ? nullptr : it->second.get();
}

void MainComponent::detach (const juce::String& what, juce::Rectangle<int> bounds)
{
    if (auto* w = sectionWindow (what))
    {
        if (onAScreen (bounds)) w->setBounds (bounds);
        w->toFront (true);
        return;
    }
    juce::Component* section = nullptr;
    juce::Colour accent;      // none: the theme's own, whichever it is by then
    if (what == "Browser")
    {
        if (! browser) browser = makeBrowser (studio, *this);
        removeChildComponent (browser.get());
        section = browser.get();
    }
    else if (what == "Copilot")
    {
        if (! copilot) copilot = makeCopilotPanel (studio, *this);
        removeChildComponent (copilot.get());
        section = copilot.get();
    }
    else if (auto* p = pageNamed (what))
    {
        // the main window shows another section meanwhile
        if (pages[(size_t) current].get() == p)
            for (auto& o : pages)
                if (o.get() != p && ! detached.contains (o->getName()) && o->getName() != "Home")
                {
                    showPage (o->getName());
                    finishAnimation();
                    break;
                }
        removeChildComponent (p);
        section = p;
        accent = p->accent;
    }
    if (section == nullptr) return;
    section->setVisible (true);
    section->setEnabled (true);
    auto w = std::make_unique<SectionWindow> (what, *section, accent);
    w->onClose = [this, what]
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), what]
                                         {
                                             if (safe != nullptr) safe->dock (what);
                                         });
    };
    w->onKey = [this] (const juce::KeyPress& k) { return keyPressed (k); };
    if (onAScreen (bounds))
        w->setBounds (bounds);
    else
    {
        // on another screen when there is one, else beside the main window
        const auto& displays = juce::Desktop::getInstance().getDisplays().displays;
        const auto mine = getScreenBounds().getCentre();
        juce::Rectangle<int> area;
        for (auto& d : displays)
            if (! d.userArea.contains (mine)) area = d.userArea;
        if (area.isEmpty()) area = getScreenBounds().translated (60, 60);
        w->setBounds (area.withSizeKeepingCentre (std::min (1100, area.getWidth()), std::min (720, area.getHeight())));
    }
    w->setVisible (true);
    detached[what] = std::move (w);
    if (auto* p = pageNamed (what)) p->refresh();
    layoutPages();
    repaint();
}

void MainComponent::dock (const juce::String& what)
{
    auto it = detached.find (what);
    if (it == detached.end()) return;
    std::shared_ptr<juce::DocumentWindow> w (std::move (it->second));
    detached.erase (it);
    w->setVisible (false);
    if (auto* c = w->getContentComponent())
        while (c->getNumChildComponents() > 0) c->removeChildComponent (0);
    if (what == "Browser")
    {
        if (browser) addAndMakeVisible (*browser);
    }
    else if (what == "Copilot")
    {
        if (copilot) addAndMakeVisible (*copilot);
    }
    else if (auto* p = pageNamed (what))
        addChildComponent (p);
    juce::MessageManager::callAsync ([w] {});      // it may be in the middle of its own callback
    layoutPages();
    repaint();
}

std::vector<WindowPlace> MainComponent::currentLayout() const
{
    std::vector<WindowPlace> l;
    WindowPlace main;
    main.what = "Main";
    main.page = currentPage();
    if (auto* top = getTopLevelComponent(); top != nullptr && top->isOnDesktop())
    {
        const auto b = top->getScreenBounds();
        main.x = b.getX();
        main.y = b.getY();
        main.w = b.getWidth();
        main.h = b.getHeight();
    }
    l.push_back (main);
    for (auto& [what, w] : detached)
    {
        const auto b = w->getScreenBounds();
        l.push_back ({ what, {}, b.getX(), b.getY(), b.getWidth(), b.getHeight() });
    }
    return l;
}

void MainComponent::applyLayout (const std::vector<WindowPlace>& l)
{
    if (l.empty()) return;      // a song that never kept one leaves the windows as they are
    std::set<juce::String> wanted;
    juce::String page;
    for (auto& w : l)
    {
        const juce::Rectangle<int> r (w.x, w.y, w.w, w.h);
        if (w.what == "Main")
        {
            page = w.page;
            if (auto* top = getTopLevelComponent(); top != nullptr && top->isOnDesktop() && onAScreen (r) && top != this) top->setBounds (r);
            continue;
        }
        if (w.what != "Browser" && w.what != "Copilot" && pageNamed (w.what) == nullptr) continue;
        wanted.insert (w.what);
        detach (w.what, r);
    }
    std::vector<juce::String> home;
    for (auto& [what, w] : detached)
        if (! wanted.contains (what)) home.push_back (what);
    for (auto& what : home) dock (what);
    if (page.isNotEmpty() && pageNamed (page) != nullptr && ! detached.contains (page))
    {
        showPage (page);
        finishAnimation();
    }
}

void MainComponent::showCopilot (bool on)
{
    if (detached.contains ("Copilot"))
    {
        if (on)
            detached["Copilot"]->toFront (true);
        else
        {
            dock ("Copilot");
            showCopilot (false);
        }
        return;
    }
    if (on == (copilot != nullptr)) return;
    if (on)
    {
        copilot = makeCopilotPanel (studio, *this);
        addAndMakeVisible (*copilot);
    }
    else
    {
        auto old = std::shared_ptr<juce::Component> (std::move (copilot));
        removeChildComponent (old.get());
        juce::MessageManager::callAsync ([old] {});
    }
    layoutPages();
}

void MainComponent::showHelper (bool on)
{
    if (on == (helper != nullptr)) return;
    if (on)
    {
        helper = std::make_unique<HelperPanel> (studio, *this);
        addAndMakeVisible (*helper);
    }
    else
    {
        auto old = std::shared_ptr<juce::Component> (std::move (helper));
        removeChildComponent (old.get());
        juce::MessageManager::callAsync ([old] {});
    }
    layoutPages();
}

void MainComponent::setInfoBar (bool on)
{
    infoOn = on;
    studio.settings.setValue ("infoBar", on);
    infoShown = {};
    infoButton.setToggleState (on, juce::dontSendNotification);
    repaint();
}

void MainComponent::useTheme (const juce::String& name)
{
    juce::String why;
    if (! loadTheme (name, &why))
    {
        studio.toast (why.isNotEmpty() ? why : "There is no theme called " + name, true);
        return;
    }
    if (why.isNotEmpty()) studio.toast (why, true);
    studio.settings.setValue ("themeName", name);
    themeChanged();
}

void MainComponent::themeChanged()
{
    previewTheme();
    // made again once the control that asked has finished with its click or drag: whatever took a colour when it was made
    rebuildWanted = true;
}

void MainComponent::previewTheme()
{
    applyTheme();
    look.refreshColours();
    for (auto& p : pages) p->retheme();
    // what was given a colour by hand, here and in every window of its own, goes over to the new colours too
    recolourTree (*this, tokensShown);
    // windows of their own: what is in them is told, not the window itself, which JUCE would put on the desktop anew
    const auto inside = [this] (juce::DocumentWindow& w)
    {
        w.setBackgroundColour (col::panelDark);
        if (auto* c = w.getContentComponent())
        {
            recolourTree (*c, tokensShown);
            c->sendLookAndFeelChange();
        }
        w.repaint();
    };
    for (auto& [name, tool] : tools)
        if (tool != nullptr)
        {
            tool->page().retheme();
            inside (*tool);
        }
    for (auto& [what, w] : detached) inside (*w);
    tokensShown = themeTokens();
    sendLookAndFeelChange();
    repaint();
}

void MainComponent::setUiScale (float v)
{
    v = juce::jlimit (0.7f, 2.0f, v);
    studio.settings.setValue ("uiScale", v);
    juce::MessageManager::callAsync ([v] { juce::Desktop::getInstance().setGlobalScaleFactor (v); });
}

void MainComponent::pairController()
{
    if (bluetooth.isBusy())
        bluetooth.cancel();
    else
        bluetooth.start();
}

// ---------------------------------------------------------------- files
void MainComponent::newProject (Project p)
{
    const auto go = [this, p]
    {
        studio.newProject (p);
        showPage ("Rack");
    };
    if (studio.doc.isDirty())
        confirm ("The current song has changes that are not saved. Start a new one anyway?", "Start new", go);
    else
        go();
}

void MainComponent::openDialog()
{
    chooser = std::make_unique<juce::FileChooser> ("Open a song or a pack", juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.loopblade;*.loopbladepack;*.bak");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& c)
                          {
                              const auto f = c.getResult();
                              if (f == juce::File()) return;
                              openSong (f);
                          });
}

void MainComponent::openSong (const juce::File& f)
{
    if (studio.doc.isDirty())
        confirm ("The current song has changes that are not saved. Open another anyway?", "Open", [this, f] { openAny (f); });
    else
        openAny (f);
}

void MainComponent::openAny (const juce::File& f)
{
    if (f.hasFileExtension ("loopbladepack"))
    {
        openPack (f);
        return;
    }
    // a step at a time: the window lives, and Cancel keeps the song there was
    studio.onOpenDone = [this] (bool opened)
    {
        if (overlay != nullptr && dynamic_cast<OpeningDialog*> (overlay.get()) != nullptr) closeOverlay();
        if (opened) showPage ("Rack");
    };
    if (studio.beginOpen (f) && studio.isOpening())
        setOverlay (std::make_unique<OpeningDialog> (studio, f.getFileNameWithoutExtension(), [this] { studio.cancelOpen(); }), 560, 190);
}

void MainComponent::openPack (const juce::File& f)
{
    PackInfo info;
    const auto r = lb::openPack (f, juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Loopblade Songs"), info);
    if (r.failed())
    {
        studio.toast (r.getErrorMessage(), true);
        return;
    }
    if (studio.open (info.project)) showPackResult (info);
}

void MainComponent::saveDialog (bool asNew)
{
    if (! asNew && studio.doc.getFile() != juce::File() && ! studio.doc.getFile().hasFileExtension ("bak"))
    {
        studio.save (studio.doc.getFile());
        return;
    }
    const auto folder = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Loopblade Songs");
    folder.createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Save song", folder.getChildFile (juce::File::createLegalFileName (studio.doc.get().title) + ".loopblade"), "*.loopblade");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& c)
                          {
                              if (c.getResult() != juce::File()) studio.save (c.getResult().withFileExtension ("loopblade"));
                          });
}

void MainComponent::tryQuit (std::function<void()> quit)
{
    if (studio.doc.isDirty())
        confirm ("Close without saving the changes to this song?", "Close", std::move (quit));
    else
        quit();
}

crash::Report MainComponent::unseenCrash()
{
    // the folder of this data, not crash::folder(): tests have data of their own
    const auto all = crash::reports (studio.dataFolder.getChildFile ("Crash reports"));
    if (all.empty()) return {};
    if (all.front().at.toMilliseconds() <= studio.settings.getValue ("crashSeen").getLargeIntValue()) return {};
    studio.settings.setValue ("crashSeen", juce::String (all.front().at.toMilliseconds()));
    return all.front();
}

void MainComponent::offerRecovery()
{
    // a crash of Loopblade's own was written down: said, with where the report is
    const auto report = unseenCrash();
    const auto f = studio.recovery.recoveryFile();
    if (! studio.recovery.lastRunCrashed() || ! f.existsAsFile())
    {
        if (report.text.existsAsFile())
            confirm ("Loopblade closed because of a crash last time: " + report.what +
                         ".\n\nA report of it is saved on this computer, and nothing was sent anywhere. Would you like to see it?",
                     "Show the report", [t = report.text] { t.startAsProcess(); });
        return;
    }
    const juce::String crashed = report.text.existsAsFile() ? " It crashed (" + report.what + "); a report is saved on this computer, and nothing was sent anywhere." : juce::String();
    confirm ("Loopblade did not close properly last time." + crashed + " Bring back your work from " + f.getLastModificationTime().formatted ("%H:%M on %d %B") + "?", "Bring it back",
             [this, f]
             {
                 const auto original = studio.recovery.originalOf (f);
                 auto r = loadProject (f);
                 if (! r.ok) return;
                 studio.newProject (std::move (r.project));
                 // its undo history too, so the steps before the crash can still be undone; either way it counts as unsaved
                 auto steps = studio.recovery.crashedHistory();
                 const int count = (int) steps.size();
                 if (count > 0)
                     studio.doc.restoreHistory (std::move (steps));
                 else
                     studio.doc.edit ("Recovered", [] (Project&) {});
                 if (original.existsAsFile())
                     studio.toast ("Recovered, with " + juce::String (count) + " steps to undo. The saved version is still at " + original.getFileName());
                 showPage ("Rack");
             });
}

void MainComponent::openSampleSong()
{
    const auto go = [this]
    {
        // a new song, not a file: saving it asks where, so the sample itself is never changed
        studio.newProject (sampleSong (studio.dataFolder.getChildFile ("Sample song")));
        showPage ("Playlist");
        confirm (sampleSongWords(), "Play it", [this] { studio.togglePlay(); });
    };
    if (studio.doc.isDirty())
        confirm ("The current song has changes that are not saved. Open the sample song anyway?", "Open it", go);
    else
        go();
}

void MainComponent::showPerformance (bool on)
{
    perfShown = on;
    studio.settings.setValue ("perfShown", on);
    repaint();
}

juce::Rectangle<int> MainComponent::performanceArea() const
{
    const int w = std::min (460, getWidth() - 40), h = 8 + 20 + 4 * 18 + 8;
    return { getWidth() - w - 16, getHeight() - kBar - h - 12, w, h };
}

void MainComponent::paintPerformance (juce::Graphics& g)
{
    const auto r = performanceArea().toFloat();
    g.setColour (col::black.withAlpha (0.82f));
    g.fillRoundedRectangle (r, 8);
    g.setColour (col::green.withAlpha (0.6f));
    g.drawRoundedRectangle (r.reduced (0.5f), 8, 1);
    auto in = r.reduced (12, 8);
    g.setColour (col::text);
    g.setFont (uiFont (13, true));
    g.drawText ("PERFORMANCE   (Ctrl+Shift+P hides it)", in.removeFromTop (20), juce::Justification::centredLeft);
    g.setFont (uiFont (13));
    const auto& n = studio.perf().numbers();
    for (auto& l : studio.perf().lines())
    {
        const bool bad = (l.startsWith ("Sound") && n.dropouts > 0) || (l.startsWith ("Windows") && n.longestStallMs > 250);
        g.setColour (bad ? col::warn : col::textSoft);
        g.drawFittedText (l, in.removeFromTop (18).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
    }
}

bool MainComponent::isInterestedInFileDrag (const juce::StringArray& f)
{
    for (auto& x : f)
        if (x.endsWithIgnoreCase (".loopblade") || x.endsWithIgnoreCase (".loopbladepack") || x.endsWithIgnoreCase (".vst3") || isDropFile (x)) return true;
    return false;
}

void MainComponent::dragOver (juce::Point<int> p)
{
    int over = -1;
    for (int i = 0; i < (int) pages.size(); ++i)
        if (i != current && bladeTab (i).contains (p)) over = i;
    if (over == dragBlade) return;
    dragBlade = over;
    dragSince = juce::Time::getMillisecondCounter();
}

bool MainComponent::isInterestedInDragSource (const SourceDetails& d)
{
    return ! overlay && isDrop (d.description, "file plugin clip slot pattern");
}

juce::String MainComponent::dragHint (const juce::String& what, juce::Point<int> p)
{
    for (int i = 0; i < (int) pages.size(); ++i)
        if (i != current && bladeTab (i).contains (p)) return "Hold here to open " + pages[(size_t) i]->getName();
    for (auto* c = getComponentAt (p); c != nullptr && c != this; c = c->getParentComponent())
        if (auto* h = dynamic_cast<DropHints*> (c)) return h->dropHint (what, c->getLocalPoint (this, p));
    if (what.startsWith ("effect:") || pages.empty()) return {};
    return dropWords (readDrop (studio, what), currentPage());
}

void MainComponent::itemDragMove (const SourceDetails& d)
{
    dragOver (d.localPosition);
}

void MainComponent::itemDropped (const SourceDetails& d)
{
    dragBlade = -1;
    // on a blade: that section
    for (int i = 0; i < (int) pages.size(); ++i)
        if (i != current && bladeTab (i).contains (d.localPosition))
        {
            showPage (pages[(size_t) i]->getName());
            break;
        }
    dropOnPage (studio, *this, readDrop (studio, d.description), currentPage());
}

// out of the program altogether: into Explorer, or another studio
bool MainComponent::shouldDropFilesWhenDraggedExternally (const SourceDetails& d, juce::StringArray& files, bool& canMove)
{
    canMove = false;
    const auto x = readDrop (studio, d.description);
    for (auto& f : x.files)
        if (juce::File (f).existsAsFile()) files.add (f);
    // notes leave as a MIDI file: into another program, or a plug-in that takes them
    if (files.isEmpty() && x.pattern != 0)
        if (const auto f = midiOf (studio, x.pattern); f.existsAsFile()) files.add (f.getFullPathName());
    return ! files.isEmpty();
}

void MainComponent::filesDropped (const juce::StringArray& files, int, int)
{
    dragBlade = -1;
    const auto sounds = droppedFiles (studio, files);
    if (sounds.any())
    {
        dropOnPage (studio, *this, sounds, currentPage());
        return;
    }
    for (auto& x : files)
    {
        const juce::File f (x);
        if (f.hasFileExtension ("vst3"))
        {
            auto folders = juce::StringArray::fromLines (studio.settings.getValue ("pluginFolders"));
            folders.removeEmptyStrings();
            folders.addIfNotAlreadyThere (f.getParentDirectory().getFullPathName());
            studio.settings.setValue ("pluginFolders", folders.joinIntoString ("\n"));
            auto all = PluginLibrary::defaultFolders();
            all.addArray (folders);
            studio.library.setFolders (all);
            studio.toast ("Checking " + f.getFileNameWithoutExtension() + "; it will appear in the Arsenal");
        }
        else if (studio.doc.isDirty())
            confirm ("The current song has changes that are not saved. Open another anyway?", "Open", [this, f] { openAny (f); });
        else
            openAny (f);
    }
}

void MainComponent::clickMenu()
{
    auto c = studio.engine.getClick();
    juce::PopupMenu m, count, division, sound, loud;
    const char* const bars[] = { "None", "1 bar", "2 bars", "4 bars" };
    for (int i = 0; i < 4; ++i) m.addItem (1 + i, i == 0 ? juce::String ("No count-in") : "Count in " + juce::String (bars[i]), true, studio.getCountIn() == Studio::kCounts[i]);
    m.addItem (5, "Count in every time, not only when recording", true, studio.countsAlways());
    m.addSeparator();
    m.addItem (6, "Metronome", true, studio.engine.getMetronome());
    m.addItem (7, "Metronome only while recording", true, c.onlyRecording);
    m.addItem (8, "Accent the first beat", true, c.accent);
    const char* const each[] = { "Beat", "Half beat", "Third of a beat", "Quarter beat" };
    for (int i = 0; i < 4; ++i) division.addItem (11 + i, each[i], true, c.division == i + 1);
    const char* const kinds[] = { "Beep", "Wood", "Tick" };
    for (int i = 0; i < 3; ++i) sound.addItem (21 + i, kinds[i], true, c.sound == i);
    for (int i = 1; i <= 5; ++i) loud.addItem (30 + i, juce::String (i * 20) + "%", true, std::abs (c.level - (float) i * 0.2f) < 0.1f);
    m.addSubMenu ("Click on every", division);
    m.addSubMenu ("Sound", sound);
    m.addSubMenu ("Loudness", loud);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (countButton),
                     [safe = juce::Component::SafePointer<MainComponent> (this), c] (int r) mutable
                     {
                         if (safe == nullptr || r == 0) return;
                         auto& s = safe->studio;
                         if (r <= 4) s.setCountIn (Studio::kCounts[r - 1]);
                         if (r == 5) s.settings.setValue ("countAlways", ! s.countsAlways());
                         if (r == 6) s.setMetronome (! s.engine.getMetronome());
                         if (r == 7) c.onlyRecording = ! c.onlyRecording;
                         if (r == 8) c.accent = ! c.accent;
                         if (r > 10 && r < 20) c.division = r - 10;
                         if (r > 20 && r < 30) c.sound = r - 21;
                         if (r > 30) c.level = (float) (r - 30) * 0.2f;
                         s.setClick (c);
                     });
}

// ---------------------------------------------------------------- studio
void MainComponent::studioChanged()
{
    const auto& p = studio.doc.get();
    if (! tempo.isDragging()) tempo.setValue (p.bpm, juce::dontSendNotification);
    loopButton.setToggleState (p.loop, juce::dontSendNotification);
    recordButton.setToggleState (studio.isRecording(), juce::dontSendNotification);
    clickButton.setToggleState (studio.engine.getMetronome(), juce::dontSendNotification);
    const int count = studio.getCountIn();
    countButton.setButtonText (count == 0 ? juce::String ("No count") : "Count " + juce::String (count));
    countButton.setToggleState (count > 0, juce::dontSendNotification);
    autoButton.setToggleState (studio.autoWrite, juce::dontSendNotification);
    infoButton.setToggleState (infoOn, juce::dontSendNotification);
    undoButton.setEnabled (studio.doc.canUndo());
    redoButton.setEnabled (studio.doc.canRedo());
    undoButton.setTooltip (studio.doc.canUndo() ? "Undo: " + studio.doc.undoName() : juce::String ("Nothing to undo"));
    redoButton.setTooltip (studio.doc.canRedo() ? "Redo: " + studio.doc.redoName() : juce::String ("Nothing to redo"));
    if (! pages.empty()) pages[(size_t) current]->refresh();
    for (auto& [what, w] : detached)
        if (auto* apart = pageNamed (what)) apart->refresh();
    repaint (0, 0, getWidth(), kTop);
}

void MainComponent::studioToast (const juce::String& s, bool warning)
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) (studio.settings.getDoubleValue ("toastSeconds", 4) * (warning ? 1500 : 1000));
    std::erase_if (toasts, [&] (auto& t) { return t.text == s; });
    toasts.push_back ({ s, warning, until });
    if (toasts.size() > 4) toasts.erase (toasts.begin());
    juce::AccessibilityHandler::postAnnouncement (s, juce::AccessibilityHandler::AnnouncementPriority::medium);
    repaint();
}

// Who came into the party, and who went.
void MainComponent::watchParty()
{
    if (! hub) return;
    std::map<juce::String, juce::String> now;
    for (auto& m : hub->party()) now[m.code] = m.name;
    if (now == partyWas) return;
    const auto before = std::exchange (partyWas, now);
    if (! studio.settings.getBoolValue ("partyPopup", true)) return;
    const auto count = juce::String ((int) now.size()) + " of " + juce::String (SocialHub::kMaxParty) + " in the party";
    const bool sound = studio.settings.getBoolValue ("partySound", true);
    const auto me = hub->myCode();
    if (before.empty())
    {
        // my own coming in, not one for each who was already there
        if (! hub->isPartyHost()) popup.show ("You joined " + hub->nameOf (hub->hostCodeOf()) + "'s party", count, col::greenLight, sound);
        return;
    }
    if (now.empty()) return;
    for (auto& [code, name] : now)
        if (! before.contains (code) && code != me) popup.show (name + " joined the party", count, col::greenLight, sound);
    for (auto& [code, name] : before)
        if (! now.contains (code) && code != me) popup.show (name + " left the party", count, col::themed (0xffff2e97), false);
}

void MainComponent::laser()
{
    auto a = std::make_shared<AudioAsset>();
    a->rate = studio.engine.getRate();
    a->audio = laserSound (a->rate);
    studio.audio.preview (a, 0.25f);
}

void MainComponent::studioTick()
{
    playButton.setToggleState (studio.engine.isPlaying(), juce::dontSendNotification);
    {
        const auto& p = studio.doc.get();
        keyButton.setButtonText (p.key < 0 ? juce::String ("Key") : noteName (p.key) + (p.minor ? "m" : ""));
        keyButton.setToggleState (p.key >= 0, juce::dontSendNotification);
    }
    if (auto* m = studio.engine.builder.track (1))
    {
        const float peak = std::max (m->peakL.load(), m->peakR.load());
        // the mixer page empties the meters itself while it is showing
        if (currentPage() != "Mixer")
            for (auto& t : studio.doc.get().tracks)
                if (auto* rt = studio.engine.builder.track (t.id))
                {
                    rt->peakL = 0;
                    rt->peakR = 0;
                }
        masterLevel = std::max (peak, masterLevel * 0.88f);
    }
    {
        // only what has changed
        const double beat = studio.engine.getBeat();
        juce::String now;
        now << (int) (beat * 4) << "," << (int) studio.engine.isPlaying() << "," << studio.engine.getCountIn() << ","
            << juce::roundToInt (gainToFader (std::min (2.0f, masterLevel)) * (float) meterArea.getWidth()) << "," << (int) studio.doc.isDirty() << ","
            << studio.doc.getFile().getFileName() << "," << studio.doc.get().title << "," << studio.doc.get().beatsPerBar;
        if (now != clockKey)
        {
            clockKey = now;
            repaint (clockArea);
            repaint (meterArea);
        }
    }
    if (! pages.empty()) pages[(size_t) current]->tick();
    for (auto& [what, w] : detached)
        if (auto* p = pageNamed (what); p != nullptr && w->isVisible() && ! w->isMinimised()) p->tick();
    if (helper) static_cast<HelperPanel*> (helper.get())->check();
    const auto now = juce::Time::getMillisecondCounter();
    if (std::erase_if (toasts, [now] (auto& t) { return now > t.until; }) > 0) repaint();
    watchParty();
    const auto b = bluetooth.status();
    if (b.state != lastBluetooth)
    {
        lastBluetooth = b.state;
        if (b.state != BluetoothPairing::State::idle)
            studioToast (b.text, b.state == BluetoothPairing::State::failed || b.state == BluetoothPairing::State::noRadio || b.state == BluetoothPairing::State::nothingFound);
        if (b.state == BluetoothPairing::State::paired) nav.visible = true;
    }
    bluetoothButton.setToggleState (bluetooth.isBusy(), juce::dontSendNotification);
    updateInfo();
    juce::String bar;
    const auto& pad = pads.state();
    bar << infoShown << (int) infoOn << (int) pad.connected << (int) pointerActive() << (pages.empty() ? juce::String() : pages[(size_t) current]->help())
        << (pad.connected ? nav.hint() : juce::String()) << (int) std::lround (studio.engine.getCpu() * 100) << (int) studio.library.isScanning()
        << (int) studio.library.entries().size();
    if (bar != barKey)
    {
        barKey = bar;
        repaint (barArea);
    }
}

void MainComponent::libraryChanged()
{
    for (auto& p : pages) p->libraryChanged();
}

void MainComponent::timerCallback()
{
    advanceSlide();
    studio.perf().timer (juce::Time::getMillisecondCounterHiRes() * 0.001, isShowing());
    if (perfShown && themeCheck % 30 == 0) repaint (performanceArea().expanded (2));
    // the theme's file changed by hand: taken in at once
    if (++themeCheck % 60 == 0)
        if (const auto f = themeFile (skin().name); f.existsAsFile() && f.getLastModificationTime() != themeLoadedFileTime())
        {
            juce::String why;
            if (loadTheme (skin().name, &why))
                themeChanged();
            if (why.isNotEmpty()) studio.toast (why, true);
        }
    if (isDragAndDropActive())
    {
        const auto what = getCurrentDragDescription().toString();
        const auto hint = dragHint (what, getMouseXYRelative());
        if (const auto key = what + "\n" + hint; key != dragShown)
        {
            dragShown = key;
            setCurrentDragImage (dragChip (dragLabel (studio, what), hint.isEmpty() ? juce::String ("Does not go here") : hint, hint.isNotEmpty()));
        }
    }
    if (dragBlade >= 0 && juce::Time::getMillisecondCounter() - dragSince > 350)
    {
        const int to = dragBlade;
        dragBlade = -1;
        if (to < (int) pages.size() && ! overlay) showPage (pages[(size_t) to]->getName());
    }
    // not while a menu, a picker or a file chooser is open: what it answers to would be gone
    if (rebuildWanted && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown() && juce::Component::getNumCurrentlyModalComponents() == 0)
    {
        rebuildWanted = false;
        // sections in windows of their own come home first and go out again after, where they were: their pages are new
        std::vector<std::pair<juce::String, juce::Rectangle<int>>> apart;
        for (auto& [what, w] : detached)
            if (what != "Browser" && what != "Copilot") apart.push_back ({ what, w->getBounds() });
        for (auto& [what, bounds] : apart) dock (what);
        buildPages();
        pages[(size_t) current]->setVisible (true);
        for (auto& [what, bounds] : apart) detach (what, bounds);
        layoutPages();
        nav.focusFirst();
        studioChanged();
        repaint();
    }
}

void MainComponent::updateInfo()
{
    if (! infoOn) return;
    juce::String s;
    if (nav.visible && nav.focused() != nullptr)
        s = infoFor (nav.focused(), localPointToGlobal (nav.focusBounds().getCentre()));
    else
    {
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        auto* c = source.getComponentUnderMouse();
        if (c != nullptr && (c == this || isParentOf (c))) s = infoFor (c, source.getScreenPosition().toInt());
    }
    if (s != infoShown)
    {
        infoShown = s;
        infoSince = juce::Time::getMillisecondCounter();
        repaint (barArea);
    }
    else if (s.isNotEmpty() && s != spoken && juce::Time::getMillisecondCounter() - infoSince > 600 && studio.settings.getBoolValue ("speakInfo"))
    {
        spoken = s;
        juce::AccessibilityHandler::postAnnouncement (s, juce::AccessibilityHandler::AnnouncementPriority::medium);
    }
}

// ---------------------------------------------------------------- controller
bool MainComponent::pointerActive() const
{
    if (pointerMode) return true;
    if (! studio.settings.getBoolValue ("padPointer", true)) return false;
    // inside a plug-in's own window there is nothing to navigate, so the stick becomes a mouse
    if (RemoteInstance::inFront() != nullptr) return true;
    auto* top = juce::TopLevelWindow::getActiveTopLevelWindow();
    return dynamic_cast<PluginWindow*> (top) != nullptr && top->isActiveWindow();
}

ToolWindow* MainComponent::activeTool() const
{
    auto* w = dynamic_cast<ToolWindow*> (juce::TopLevelWindow::getActiveTopLevelWindow());
    return w != nullptr && w->isVisible() && w->isActiveWindow() ? w : nullptr;
}

void MainComponent::padButton (PadButton b, bool down, bool repeated)
{
    // the buttons as chosen in Settings > Buttons
    if (setup.shift == (int) b)
    {
        shiftHeld = down;
        return;
    }
    {
        const auto& ref = (shiftHeld ? setup.shifted : setup.press)[(size_t) b];
        const bool mouse = (b == PadButton::a || b == PadButton::x || b == PadButton::b) && pointerActive() && RemoteInstance::programIsInFront();
        if (ref.isNotEmpty() && ! mouse)
        {
            if (down && ! repeated)
            {
                if (ref.startsWith ("script:"))
                    runScript (ref.substring (7));
                else if (! doThing (ref.fromFirstOccurrenceOf (":", false, false)))
                    studio.toast (ref.fromFirstOccurrenceOf (":", false, false) + " is not in this song");
            }
            return;
        }
    }
    if (b == PadButton::leftStick && down)
    {
        pointerMode = ! pointerMode;
        repaint();
        return;
    }
    // let go of whatever is held, even when another window has come in front meanwhile
    if (! down && b == PadButton::a && mouseHeld[0]) pointer::button (false, false), mouseHeld[0] = false;
    if (! down && b == PadButton::x && mouseHeld[1]) pointer::button (true, false), mouseHeld[1] = false;
    if (pointerActive() && RemoteInstance::programIsInFront())
    {
        if (down && b == PadButton::a && ! mouseHeld[0]) pointer::button (false, true), mouseHeld[0] = true;
        if (down && b == PadButton::x && ! mouseHeld[1]) pointer::button (true, true), mouseHeld[1] = true;
        if (b == PadButton::b && down)
        {
            if (pointerMode)
                pointerMode = false;
            else if (auto* away = RemoteInstance::inFront())
                away->hideEditor();
            else if (auto* w = dynamic_cast<PluginWindow*> (juce::TopLevelWindow::getActiveTopLevelWindow()))
                w->closeButtonPressed();
        }
        if (b == PadButton::start && down && ! repeated) studio.togglePlay();
        return;
    }
    // in a House or Dubstep window the moves are made in there
    auto* tool = activeTool();
    auto& n = tool != nullptr ? tool->navigator() : nav;
    auto moved = [this, tool]
    {
        if (tool != nullptr) { if (auto* c = tool->getContentComponent()) c->repaint(); }
        else focusMoved();
    };
    if (b == PadButton::a && ! repeated && (tool != nullptr || ! overlay) && juce::Component::getCurrentlyModalComponent() == nullptr)
    {
        if (down && n.holdable())
        {
            n.hold (true);
            return;
        }
        if (! down && n.isHolding())
        {
            // nothing was pushed meanwhile: an ordinary press
            if (! n.hold (false)) n.act (NavAction::accept);
            studio.doc.endJoin();
            moved();
            return;
        }
    }
    if (! down) return;
    if (! n.visible) tool != nullptr ? moved() : repaint();
    n.visible = true;
    if (n.focused() == nullptr && tool != nullptr) n.focusFirst();
    if (nav.focused() == nullptr && tool == nullptr) nav.focusFirst();
    switch (b)
    {
        case PadButton::up: n.act (NavAction::up); break;
        case PadButton::down: n.act (NavAction::down); break;
        case PadButton::left: n.act (NavAction::left); break;
        case PadButton::right: n.act (NavAction::right); break;
        case PadButton::a: n.act (NavAction::accept); break;
        case PadButton::b: n.act (NavAction::back); break;
        case PadButton::x: n.act (NavAction::alt); break;
        case PadButton::y: n.act (NavAction::menu); break;
        case PadButton::leftShoulder: step (-1); break;
        case PadButton::rightShoulder: step (1); break;
        case PadButton::leftTrigger: studio.doc.undo(); break;
        case PadButton::rightTrigger: studio.doc.redo(); break;
        case PadButton::start: studio.togglePlay(); break;
        case PadButton::back: repeated ? studio.setRecording (! studio.isRecording()) : studio.stop(); break;
        case PadButton::rightStick: setInfoBar (! infoOn); break;
        case PadButton::leftStick:
        case PadButton::count: break;
    }
    moved();
}

// Only what the focus left and reached, not the whole window: a held direction moves it 25 times a second.
void MainComponent::focusMoved()
{
    repaint (focusShown);
    auto area = nav.focusBounds();
    if (auto* c = nav.focused()) area = area.getUnion (getLocalArea (c, c->getLocalBounds()));
    focusShown = area.expanded (16);
    repaint (focusShown);
    repaint (barArea);
}

void MainComponent::padAnalog (const PadState& p, float dt)
{
    if (pointerActive() && RemoteInstance::programIsInFront())
    {
        const float speed = (float) studio.settings.getDoubleValue ("padSpeed", 900) * dt;
        auto curve = [] (float v) { return v * std::abs (v); };
        static float restX = 0, restY = 0;
        restX += curve (p.lx) * speed;
        restY -= curve (p.ly) * speed;
        const int dx = (int) restX, dy = (int) restY;
        restX -= (float) dx;
        restY -= (float) dy;
        if (dx != 0 || dy != 0) pointer::move (dx, dy);
        if (std::abs (p.ry) > 0.2f) pointer::wheel ((int) (p.ry * 900 * dt));
        return;
    }
    static float held = 0;
    if (std::abs (p.ry) > 0.35f)
    {
        held += std::abs (p.ry) * dt;
        while (held > 0.05f)
        {
            held -= 0.05f;
            (activeTool() != nullptr ? activeTool()->navigator() : nav).act (p.ry > 0 ? NavAction::more : NavAction::less);
        }
    }
    else
        held = 0;
}

// ---------------------------------------------------------------- keyboard
// Every action a key can do, with the key it has unless Settings > Keyboard changed it.
void MainComponent::buildShortcuts()
{
    using K = juce::KeyPress;
    using M = juce::ModifierKeys;
    const int ctrl = M::ctrlModifier, shift = M::shiftModifier;
    const auto free = [this] { return overlay == nullptr; };
    shortcutKeys.add ("play", "Play or stop", K (K::spaceKey), [this] { studio.togglePlay(); });
    shortcutKeys.add ("record", "Record", K ('r', ctrl, 0), [this] { studio.setRecording (! studio.isRecording()); });
    shortcutKeys.add ("catch", "Catch what I just played", K ('r', ctrl | shift, 0),
              [this]
              {
                  if (const auto e = studio.catchPlayed(); e.isNotEmpty()) studio.toast (e);
              });
    shortcutKeys.add ("loop", "Loop on or off", K ('l', ctrl, 0), [this] { loopButton.triggerClick(); });
    shortcutKeys.add ("auto", "Write automation on or off", K(), [this] { studio.setAutoWrite (! studio.autoWrite); });
    shortcutKeys.add ("undo", "Undo", K ('z', ctrl, 0), [this] { studio.doc.undo(); });
    shortcutKeys.add ("redo", "Redo", K ('z', ctrl | shift, 0), [this] { studio.doc.redo(); });
    shortcutKeys.add ("redo2", "Redo (a second key)", K ('y', ctrl, 0), [this] { studio.doc.redo(); });
    shortcutKeys.add ("history", "Undo history", K ('h', ctrl, 0), [this, free] { if (free()) showHistory(); });
    shortcutKeys.add ("save", "Save", K ('s', ctrl, 0), [this, free] { if (free()) saveDialog (false); });
    shortcutKeys.add ("saveAs", "Save as", K ('s', ctrl | shift, 0), [this, free] { if (free()) saveDialog (true); });
    shortcutKeys.add ("open", "Open a song", K ('o', ctrl, 0), [this, free] { if (free()) openDialog(); });
    shortcutKeys.add ("new", "New song", K ('n', ctrl, 0), [this, free] { if (free()) newProject (Project::blank()); });
    shortcutKeys.add ("export", "Export", K ('e', ctrl, 0), [this, free] { if (free()) exportDialog(); });
    shortcutKeys.add ("palette", "Find anything", K ('k', ctrl, 0), [this, free] { if (free()) showPalette(); });
    shortcutKeys.add ("browser", "Samples", K ('b', ctrl, 0), [this] { showBrowser (browser == nullptr || ! browser->isShowing()); });
    shortcutKeys.add ("arsenal", "Plug-ins (Arsenal)", K ('f', ctrl, 0), [this] { showPage ("Arsenal"); });
    shortcutKeys.add ("twoViews", "Session or playlist", K (K::tabKey),
              [this, free]
              {
                  if (! free()) return;
                  // between the session and the arrangement, as in Live; from anywhere else, to whichever was last
                  const auto now = currentPage();
                  const juce::String to = now == "Session" ? "Playlist" : now == "Playlist" ? "Session" : studio.settings.getValue ("lastOfTwo", "Playlist");
                  studio.settings.setValue ("lastOfTwo", to);
                  showPage (to);
              });
    shortcutKeys.add ("help", "Help", K (K::F1Key), [this] { showPage ("Help"); });
    shortcutKeys.add ("infoBar", "Info bar on or off", K (K::F2Key), [this] { setInfoBar (! infoOn); });
    shortcutKeys.add ("helper", "Helper on or off", K (K::F3Key), [this] { showHelper (helper == nullptr); });
    shortcutKeys.add ("performance", "Performance numbers on or off", K ('p', ctrl | shift, 0), [this] { showPerformance (! perfShown); });
    shortcutKeys.add ("copilot", "Copilot on or off", K (K::F4Key), [this] { showCopilot (copilot == nullptr && ! detached.contains ("Copilot")); });
    shortcutKeys.add ("fullScreen", "Full screen", K (K::F11Key), [this] { toggleFullScreen(); });
    shortcutKeys.add ("mixerApart", "Mixer in a window of its own, or back", K(), [this] { isDetached ("Mixer") ? dock ("Mixer") : detach ("Mixer", {}); });
    shortcutKeys.add ("rackApart", "Rack and piano roll in a window of its own, or back", K(), [this] { isDetached ("Rack") ? dock ("Rack") : detach ("Rack", {}); });
    shortcutKeys.fromText (studio.settings.getValue ("keyboard"));
    shortcutKeys.onChanged = [this] { studio.settings.setValue ("keyboard", shortcutKeys.toText()); };
}

bool MainComponent::keyPressed (const juce::KeyPress& k)
{
    if (! keysFromScript)
        for (auto& s : setup.scripts)
            if (s.shortcut.isNotEmpty() && juce::KeyPress::createFromDescription (s.shortcut) == k)
            {
                runScript (s.name);
                return true;
            }
    const auto mods = k.getModifiers();
    const int code = k.getKeyCode();
    const bool ctrl = mods.isCtrlDown(), alt = mods.isAltDown();
    if (overlay && code == juce::KeyPress::escapeKey)
        closeOverlay();
    else if (shortcutKeys.handle (k))
        ;      // one of the shortcuts, as Settings > Keyboard has them
    else if (alt && code == '0')
    {
        if (pages.size() > 9 && ! overlay) showPage (pages[9]->getName());
    }
    else if (alt && code >= '1' && code <= '9')
    {
        if (code - '1' < (int) pages.size() && ! overlay) showPage (pages[(size_t) (code - '1')]->getName());
    }
    else if (code == juce::KeyPress::upKey)
        nav.act (NavAction::up);
    else if (code == juce::KeyPress::downKey)
        nav.act (NavAction::down);
    else if (code == juce::KeyPress::leftKey)
        nav.act (NavAction::left);
    else if (code == juce::KeyPress::rightKey)
        nav.act (NavAction::right);
    else if (code == juce::KeyPress::returnKey)
        nav.act (NavAction::accept);
    else if (code == juce::KeyPress::escapeKey)
        nav.act (NavAction::back);
    else if (code == juce::KeyPress::pageDownKey)
        step (1);
    else if (code == juce::KeyPress::pageUpKey)
        step (-1);
    else
        return studio.settings.getBoolValue ("typingKeyboard") && ! ctrl && ! alt;
    repaint();
    return true;
}

bool MainComponent::keyStateChanged (bool)
{
    if (! studio.settings.getBoolValue ("typingKeyboard")) return false;
    static const char* keys = "ZSXDCVGBHNJMQ2W3ER5T6Y7U";
    static const int notes[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23 };
    const auto mods = juce::ModifierKeys::getCurrentModifiersRealtime();
    bool any = false;
    for (int i = 0; keys[i] != 0; ++i)
    {
        const bool down = juce::KeyPress::isKeyCurrentlyDown (keys[i]) && ! mods.isCtrlDown() && ! mods.isAltDown() &&
                          dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) == nullptr;
        auto it = typed.find (keys[i]);
        if (down && it == typed.end())
        {
            typed[keys[i]] = 48 + notes[i];
            studio.engine.noteOn (studio.channel, 48 + notes[i], 0.8f);
            any = true;
        }
        else if (! down && it != typed.end())
        {
            studio.engine.noteOff (studio.channel, it->second);
            typed.erase (it);
            any = true;
        }
    }
    return any;
}
}
