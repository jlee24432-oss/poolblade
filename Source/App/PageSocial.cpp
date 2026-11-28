// Friends, the party, and what people share.
#include "App/Pages.h"
#include "Social/Hub.h"

namespace lb
{
namespace
{
// A row that says two lines and opens a menu.
class RowButton final : public juce::Button
{
public:
    RowButton() : juce::Button ("row") {}
    void set (const juce::String& big, const juce::String& small_, const juce::String& right, juce::Colour dotColour, float bar, bool lit)
    {
        if (big == title && small_ == under && right == side && dotColour == dot && std::abs (bar - level) < 0.005f && lit == strong) return;
        title = big;
        under = small_;
        side = right;
        dot = dotColour;
        level = bar;
        strong = lit;
        setTitle (big);
        setInfo (*this, big + (under.isEmpty() ? juce::String() : ": " + under) + ". Click for what you can do.");
        repaint();
    }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (2);
        drawGloss (g, r, 8, strong ? col::greenDark : col::panelLight, over || down);
        if (level > 0 && face == 0)
        {
            g.setColour (col::greenLight.withAlpha (0.35f));
            g.fillRoundedRectangle (r.withWidth (r.getWidth() * std::min (1.0f, level)), 2);
        }
        r = r.reduced (10, 3);
        if (face != 0)
        {
            // a tile with their letter, always the same colour for the same person
            const auto tile = r.removeFromLeft (r.getHeight()).reduced (1);
            g.setColour (faceColour);
            g.fillPath (cutCorners (tile, 6));
            g.setColour (col::white);
            g.setFont (uiFont (tile.getHeight() * 0.6f, true));
            g.drawText (juce::String::charToString (face), tile, juce::Justification::centred);
            r.removeFromLeft (8);
            // how loud they are, as bars
            auto bars = r.removeFromRight (34).withSizeKeepingCentre (28, 18);
            for (int k = 0; k < 4; ++k)
            {
                const float h = 5 + (float) k * 4;
                g.setColour (! voiced ? col::silverDark.withAlpha (0.35f) : muted ? col::bad : level > 0.03f + (float) k * 0.2f ? col::greenLight : col::silverDark);
                g.fillRect (bars.getX() + (float) k * 7, bars.getBottom() - h, 5.0f, h);
            }
        }
        else
        {
            g.setColour (dot);
            g.fillEllipse (r.removeFromLeft (12).withSizeKeepingCentre (12, 12));
            r.removeFromLeft (8);
        }
        if (side.isNotEmpty())
        {
            g.setColour (col::text);
            g.setFont (uiFont (14, true));
            g.drawFittedText (side, r.removeFromRight (std::min (110.0f, r.getWidth() * 0.4f)).toNearestInt(), juce::Justification::centredRight, 1, 0.7f);
        }
        g.setColour (col::text);
        g.setFont (uiFont (16, true));
        g.drawFittedText (title, (under.isEmpty() ? r : r.removeFromTop (r.getHeight() * 0.55f)).toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
        if (under.isEmpty()) return;
        g.setColour (col::text.withAlpha (0.8f));
        g.setFont (uiFont (13));
        g.drawFittedText (under, r.toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
    }
    void setFace (juce::juce_wchar letter, juce::Colour c, bool inVoice, bool isMuted)
    {
        if (face == letter && faceColour == c && voiced == inVoice && muted == isMuted) return;
        face = letter;
        faceColour = c;
        voiced = inVoice;
        muted = isMuted;
        repaint();
    }
    juce::String code, id;

private:
    juce::juce_wchar face = 0;
    juce::Colour faceColour;
    bool voiced = false, muted = false;
    juce::String title, under, side;
    juce::Colour dot;
    float level = 0;
    bool strong = false;
};

// Rows in a scrolling column. Rows are kept and reused, so a menu or the controller's place is not lost when something changes.
class Column final : public juce::Component
{
public:
    Column()
    {
        view.setViewedComponent (&inner, false);
        view.setScrollBarsShown (true, false);
        view.setInterceptsMouseClicks (false, true);
        addAndMakeVisible (view);
    }
    void setCount (int n)
    {
        const bool different = n != (int) rows.size();
        while ((int) rows.size() > n) rows.pop_back();
        while ((int) rows.size() < n)
        {
            rows.push_back (std::make_unique<RowButton>());
            auto* b = rows.back().get();
            b->onClick = [this, b]
            {
                if (onRow) onRow (*b);
            };
            inner.addAndMakeVisible (*b);
        }
        if (! different) return;
        resized();
        repaint();
    }
    RowButton& row (int i) { return *rows[(size_t) i]; }
    void resized() override
    {
        view.setBounds (getLocalBounds());
        const int h = juce::roundToInt (46 * std::max (1.0f, theme().textScale));
        inner.setSize (std::max (10, getWidth() - ((int) rows.size() * h > getHeight() ? 20 : 0)), std::max (1, (int) rows.size() * h));
        for (int i = 0; i < (int) rows.size(); ++i) rows[(size_t) i]->setBounds (0, i * h, inner.getWidth(), h);
    }
    void paint (juce::Graphics& g) override
    {
        if (! rows.empty() || empty.isEmpty()) return;
        g.setColour (col::textSoft);
        g.setFont (uiFont (15));
        g.drawFittedText (empty, getLocalBounds().reduced (10), juce::Justification::centred, 8, 0.8f);
    }
    std::function<void (RowButton&)> onRow;
    juce::String empty;

private:
    juce::Viewport view;
    juce::Component inner;
    std::vector<std::unique_ptr<RowButton>> rows;
};

class ChatView final : public juce::Component
{
public:
    void set (const std::vector<SocialHub::Line>& l, const juce::String& whenEmpty)
    {
        lines = l;
        empty = whenEmpty;
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().reduced (10, 6).toFloat();
        if (lines.empty())
        {
            g.setColour (col::textSoft);
            g.setFont (uiFont (15));
            g.drawFittedText (empty, r.toNearestInt(), juce::Justification::centred, 8, 0.8f);
            return;
        }
        // from the newest, upwards
        for (auto l = lines.rbegin(); l != lines.rend() && r.getHeight() > 14; ++l)
        {
            juce::AttributedString a;
            if (! l->system) a.append (l->from + "  ", uiFont (15, true), l->mine ? col::greenLight : col::themed (0xff8fc7ef));
            a.append (l->text, uiFont (15), l->system ? col::textSoft : col::text);
            a.setWordWrap (juce::AttributedString::byWord);
            juce::TextLayout t;
            t.createLayout (a, r.getWidth());
            const float h = t.getHeight() + 4;
            if (r.getHeight() < h) break;
            t.draw (g, r.removeFromBottom (h));
        }
    }

private:
    std::vector<SocialHub::Line> lines;
    juce::String empty;
};

// A menu whose items are functions.
struct Menu
{
    juce::PopupMenu menu;
    std::vector<std::function<void()>> acts;
    void item (const juce::String& t, std::function<void()> f, bool can = true)
    {
        acts.push_back (std::move (f));
        menu.addItem ((int) acts.size(), t, can);
    }
    void words (const juce::String& t) { menu.addItem (-1, t, false); }
    void show (juce::Component& near_, juce::Component& owner)
    {
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near_),
                            [list = std::move (acts), alive = juce::Component::SafePointer<juce::Component> (&owner)] (int r)
                            {
                                if (alive != nullptr && r > 0 && r <= (int) list.size()) list[(size_t) r - 1]();
                            });
    }
};

class SocialPage final : public Page, private SocialHub::Watcher
{
public:
    SocialPage (Studio& s, Shell& sh) : Page (s, sh, "Social", Icon::people, 0xffff2e97), hub (sh.social())
    {
        hub.addListener (this);
        for (auto* c : std::initializer_list<juce::Component*> { &name, &code,   &online, &add,  &atStart, &friends,  &talkTo,  &people,  &chat,  &message,
                                                                 &send, &partyB, &voice,  &mute, &volume,  &together, &options, &shelfOf, &shelf, &putUp })
            addAndMakeVisible (c);
        name.setTitle ("Your name");
        name.setText (hub.myName(), juce::dontSendNotification);
        name.setTextToShowWhenEmpty ("Your name", col::textSoft);
        name.setInputRestrictions (24);
        setInfo (name, "The name friends see. Press Enter when done.");
        name.onReturnKey = [this]
        {
            if (name.getText() != hub.myName()) hub.setMyName (name.getText());
        };
        name.onFocusLost = name.onReturnKey;
        code.setButtonText (hub.myCode());
        code.setTooltip ("Your friend code. Click to copy it, then send it to a friend.");
        code.onClick = [this]
        {
            juce::SystemClipboard::copyTextToClipboard (hub.myCode());
            studio.toast ("Your friend code is copied");
        };
        online.setTooltip ("Nothing is sent or received until you go online. Windows may ask once whether Loopblade may use your network.");
        online.getProperties().set ("navFirst", true);
        online.onClick = [this]
        {
            if (hub.isOnline())
                hub.goOffline();
            else if (const auto e = hub.goOnline(); e.isNotEmpty())
                studio.toast (e, true);
        };
        add.setTooltip ("Add a friend by their code");
        add.onClick = [this] { addFriend(); };
        atStart.setButtonText ("Online at start");
        atStart.setToggleState (studio.settings.getBoolValue ("socialAuto"), juce::dontSendNotification);
        setInfo (atStart, "Go online by itself when Loopblade opens.");
        atStart.onClick = [this] { studio.settings.setValue ("socialAuto", atStart.getToggleState()); };
        friends.onRow = [this] (RowButton& b) { personMenu (b); };
        people.onRow = [this] (RowButton& b) { memberMenu (b); };
        shelf.onRow = [this] (RowButton& b) { songMenu (b); };
        talkTo.setTitle ("Who you are writing to");
        setInfo (talkTo, "Write to the party, or to one friend.");
        talkTo.onChange = [this] { dirty = true; };
        message.setTitle ("Message");
        message.setTextToShowWhenEmpty ("Write a message", col::textSoft);
        message.setInputRestrictions (500);
        setInfo (message, "Type, then press Enter to send.");
        message.onReturnKey = [this] { sendMessage(); };
        send.onClick = message.onReturnKey;
        send.setTooltip ("Send the message");
        partyB.onClick = [this]
        {
            if (hub.inParty())
                hub.leaveParty();
            else
                hub.startParty();
        };
        voice.onClick = [this] { hub.joinVoice (! hub.isInVoice()); };
        mute.setTooltip ("Switch your microphone off or on");
        mute.onClick = [this] { hub.setMuted (! hub.isMuted()); };
        volume.setTitle ("Voice volume");
        volume.setSliderStyle (juce::Slider::LinearHorizontal);
        volume.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        volume.setRange (0, 2, 0.05);
        volume.setDoubleClickReturnValue (true, 1);
        volume.setValue (studio.settings.getDoubleValue ("voiceVolume", 1), juce::dontSendNotification);
        volume.setTooltip ("How loud the others' voices are. Your song is not affected.");
        hub.voice.setVolume ((float) volume.getValue());
        volume.onValueChange = [this]
        {
            hub.voice.setVolume ((float) volume.getValue());
            studio.settings.setValue ("voiceVolume", volume.getValue());
        };
        together.onClick = [this] { workTogether(); };
        options.setTooltip ("Invite everyone, send plug-in settings, and what happens when people join");
        options.onClick = [this] { partyMenu(); };
        shelfOf.setTitle ("Whose songs");
        setInfo (shelfOf, "Choose whose songs to look at.");
        shelfOf.onChange = [this]
        {
            if (const auto c = shelfCode(); c != hub.myCode()) hub.askShelf (c);
            dirty = true;
        };
        putUp.setTooltip ("Make a pack of this song and put it on your shelf, where friends can look at it, like it and save it");
        putUp.onClick = [this] { shell.shareDialog(); };
        update();
    }
    ~SocialPage() override { hub.removeListener (this); }
    juce::String help() const override { return "Press Go online, give a friend your code, and invite them to a party to talk and work on a song together."; }
    void refresh() override { dirty = true; }
    void tick() override
    {
        if (dirty) update();
        if (hub.inParty()) showParty();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 10);
        fitRow (r.removeFromTop (40), { { &name, 140 }, { &code, 200 }, { &online, 110 }, { &add, 110 } }, { { &atStart, 150 } });
        r.removeFromTop (4);
        status = r.removeFromTop (22);
        r.removeFromTop (4);
        const int w = r.getWidth();
        left = r.removeFromLeft (w * 28 / 100);
        r.removeFromLeft (8);
        right = r.removeFromRight (w * 30 / 100);
        r.removeFromRight (8);
        middle = r;
        auto l = left.reduced (8);
        l.removeFromTop (28);
        friends.setBounds (l);
        auto m = middle.reduced (8);
        m.removeFromTop (28);
        fitRow (m.removeFromTop (38), { { &partyB, 116 }, { &voice, 116 }, { &mute, 76 }, { &volume, 90 } }, { { &options, 40 } });
        m.removeFromTop (6);
        auto foot = m.removeFromBottom (38);
        m.removeFromBottom (6);
        const int slots = juce::roundToInt (46 * std::max (1.0f, theme().textScale)) * SocialHub::kMaxParty;
        people.setBounds (m.removeFromTop (std::min (m.getHeight() * 58 / 100, slots)));
        m.removeFromTop (4);
        together.setBounds (m.removeFromTop (34).reduced (0, 1));
        m.removeFromTop (4);
        chat.setBounds (m);
        send.setBounds (foot.removeFromRight (std::min (70, foot.getWidth() / 5)).reduced (2));
        talkTo.setBounds (foot.removeFromLeft (std::min (130, foot.getWidth() / 3)).reduced (2));
        message.setBounds (foot.reduced (2));
        auto s = right.reduced (8);
        s.removeFromTop (28);
        shelfOf.setBounds (s.removeFromTop (36));
        s.removeFromTop (4);
        putUp.setBounds (s.removeFromBottom (40));
        s.removeFromBottom (4);
        shelf.setBounds (s);
    }
    void paint (juce::Graphics& g) override
    {
        for (auto& a : { left, middle, right }) drawInset (g, a.toFloat(), 12);
        g.setColour (col::ink);
        g.setFont (uiFont (14));
        g.drawFittedText (statusText, status, juce::Justification::centredLeft, 1, 0.7f);
        g.setColour (col::text);
        g.setFont (uiFont (18, true));
        const std::pair<juce::Rectangle<int>, const char*> heads[] = {
            { left, "Friends" },
            { middle, hub.inParty() ? (isHosted = "Party  " + juce::String ((int) hub.party().size()) + " of " + juce::String (SocialHub::kMaxParty)).toRawUTF8() : "Party" },
            { right, "Songs" }
        };
        for (auto& [a, t] : heads) g.drawText (t, a.reduced (16, 8).removeFromTop (26), juce::Justification::centredLeft);
    }

private:
    void socialChanged() override { dirty = true; }
    juce::String shelfCode() const
    {
        const int i = shelfOf.getSelectedItemIndex();
        return i >= 0 && i < shelfCodes.size() ? shelfCodes[i] : hub.myCode();
    }
    juce::String talkCode() const
    {
        const int i = talkTo.getSelectedItemIndex();
        return i > 0 && i < talkCodes.size() ? talkCodes[i] : juce::String();
    }
    // fills a box of people without losing the choice
    static void fill (juce::ComboBox& box, juce::StringArray& codes, const juce::StringArray& newCodes, const juce::StringArray& names)
    {
        juce::StringArray have;
        for (int i = 0; i < box.getNumItems(); ++i) have.add (box.getItemText (i));
        if (codes == newCodes && have == names) return;
        const int old = box.getSelectedItemIndex();
        const auto keep = old >= 0 && old < codes.size() ? codes[old] : juce::String();
        codes = newCodes;
        box.clear (juce::dontSendNotification);
        box.addItemList (names, 1);
        box.setSelectedItemIndex (std::max (0, codes.indexOf (keep)), juce::dontSendNotification);
    }
    void update()
    {
        dirty = false;
        const bool on = hub.isOnline();
        online.setButtonText (on ? "Go offline" : "Go online");
        online.setColour (juce::TextButton::buttonColourId, on ? col::panelLight : col::green);
        if (! on) address.clear();
        if (on && address.isEmpty())
            for (auto& a : juce::IPAddress::getAllAddresses (false))
                if (address.isEmpty() && a != juce::IPAddress::local() && ! a.toString().startsWith ("169.254")) address = a.toString();
        statusText = on ? "Online at " + address + ". Friends on this network are found by themselves; anyone else has to be able to reach your address."
                        : juce::String ("Offline. Nothing is sent or received until you press Go online.");
        // ---- friends
        const auto list = hub.people();
        const auto& inv = hub.invitations();
        friends.empty = on ? "No friends yet. Press Add friend and type their code." : "Go online to see who is there.";
        friends.setCount ((int) list.size());
        for (int i = 0; i < (int) list.size(); ++i)
        {
            const auto& p = list[(size_t) i];
            auto& b = friends.row (i);
            b.code = p.code;
            const bool invites = inv.contains (p.code);
            juce::String words = p.code;
            if (p.blocked)
                words = "Blocked";
            else if (p.asking)
                words = "Wants to be friends";
            else if (invites)
                words = "Invites you to a party";
            else if (p.isFriend)
                words = ! p.online ? juce::String ("Away") : (p.status.isEmpty() ? juce::String ("Online") : p.status) + (p.song.isEmpty() ? juce::String() : ", " + p.song);
            else if (p.asked)
                words = "Asked; waiting for an answer";
            b.set (p.name.isEmpty() ? p.code : p.name, words,
                   p.asking || invites                                                  ? juce::String ("Answer")
                   : p.isFriend && p.online && hub.isPartyHost() && ! isMember (p.code) ? juce::String ("Invite")
                   : isMember (p.code)                                                  ? juce::String ("In party")
                                                                                        : juce::String(),
                   p.blocked  ? col::bad
                   : p.online ? col::greenLight
                   : p.nearby ? col::warn
                              : col::silverDark,
                   0, p.asking || invites);
        }
        // ---- party
        partyB.setButtonText (! hub.inParty() ? "Start party" : hub.isPartyHost() ? "End party" : "Leave party");
        partyB.setTooltip (hub.inParty() ? "Leave the party" : "Start a party, then invite friends from the list");
        partyB.setEnabled (on);
        voice.setEnabled (hub.inParty());
        voice.setButtonText (hub.isInVoice() ? "Leave voice" : "Join voice");
        voice.setTooltip (hub.isInVoice() ? "Stop talking and listening" : "Talk with the party. Your microphone is on from now until you leave or mute");
        voice.setColour (juce::TextButton::buttonColourId, hub.isInVoice() ? col::bad : col::panelLight);
        mute.setEnabled (hub.isInVoice());
        mute.setButtonText (hub.isMuted() ? "Unmute" : "Mute");
        together.setEnabled (hub.isTogether() || hub.togetherOffered() || hub.isPartyHost());
        together.setButtonText (hub.isTogether() ? "Stop working together" : hub.togetherOffered() ? "Join the song" : "Work on this song together");
        together.setTooltip (hub.isTogether()        ? "Everyone keeps their own copy of the song as it is"
                             : hub.togetherOffered() ? "Open the host's song here and work on it at the same time"
                                                     : "Everyone in the party may open this song and change it at the same time");
        options.setEnabled (on);
        showParty();
        // ---- chat
        juce::StringArray codes { juce::String() }, names { "Party" }, shelfNames { "My songs" }, shelves { hub.myCode() };
        for (auto& p : list)
            if (p.isFriend)
            {
                codes.add (p.code);
                names.add (p.name);
                shelves.add (p.code);
                shelfNames.add (p.name + "'s songs");
            }
        fill (talkTo, talkCodes, codes, names);
        fill (shelfOf, shelfCodes, shelves, shelfNames);
        if (const auto c = talkCode(); c.isNotEmpty())
            chat.set (hub.directChat (c), "No messages with " + hub.nameOf (c) + " yet.");
        else
            chat.set (hub.partyChat(), "Start a party to write, talk and work on a song with up to seven friends.");
        // ---- songs
        const auto who = shelfCode();
        const auto songs = hub.shelfOf (who);
        shelf.empty = who == hub.myCode() ? "Nothing on your shelf yet." : "Nothing here yet, or they are away.";
        shelf.setCount ((int) songs.size());
        for (int i = 0; i < (int) songs.size(); ++i)
        {
            const auto& s = songs[(size_t) i];
            auto& b = shelf.row (i);
            b.code = who;
            b.id = s.id;
            const float part = hub.fetchProgress (s.id);
            juce::String words = juce::String (juce::roundToInt (s.bpm)) + " bpm, " + juce::File::descriptionOfSizeInBytes (s.size);
            if (s.note.isNotEmpty()) words = s.note + " (" + words + ")";
            b.set ((s.favourite ? juce::String (juce::CharPointer_UTF8 ("\xe2\x98\x85 ")) : juce::String()) + s.title, words, part >= 0 ? juce::String ((int) (part * 100)) + "%" : juce::String (s.likes) + (s.likes == 1 ? " like" : " likes"),
                   s.favourite   ? col::warn
                   : s.likedByMe ? col::themed (0xffe0609f)
                                 : col::silverDark,
                   std::max (0.0f, part), false);
        }
        repaint();
    }
    void showParty()
    {
        const auto& members = hub.party();
        people.empty = hub.isOnline() ? "Start a party: eight places, voice, chat, and one song for everyone." : "Go online to start a party.";
        // every place is shown, so that an empty one can be filled with a click
        people.setCount (hub.inParty() ? SocialHub::kMaxParty : 0);
        for (int i = (int) members.size(); hub.inParty() && i < SocialHub::kMaxParty; ++i)
        {
            auto& b = people.row (i);
            b.code = {};
            b.setFace (0, {}, false, false);
            b.set ("Empty place", {}, hub.isPartyHost() ? juce::String ("Invite") : juce::String(), col::silverDark.withAlpha (0.3f), 0, false);
        }
        for (int i = 0; i < (int) members.size(); ++i)
        {
            const auto& m = members[(size_t) i];
            const bool me = m.code == hub.myCode();
            auto& b = people.row (i);
            b.code = m.code;
            const bool muted = me && hub.isInVoice() && hub.isMuted();
            float level = 0;
            if (m.inVoice && me && hub.voice.isTalking()) level = hub.voice.level() * 4;
            if (m.inVoice && ! me) level = hub.voice.speakerLevel (m.code);
            juce::String song;
            for (auto& p : hub.people())
                if (p.code == m.code) song = p.song;
            if (me) song = studio.doc.get().title;
            juce::String words = muted ? "Muted" : m.inVoice ? (level > 0.03f ? "Talking" : "Listening") : "Not in voice";
            if (song.isNotEmpty()) words << ", " << song;
            const auto letter = juce::CharacterFunctions::toUpperCase (m.name.isEmpty() ? juce::juce_wchar (63) : m.name[0]);
            b.setFace (letter, col::themed (juce::Colour::fromHSV ((float) (m.code.hash() & 0xff) / 256.0f, 0.75f, 0.6f, 1)), m.inVoice, muted);
            b.set (m.name + (me ? " (you)" : ""), words, m.code == hub.hostCodeOf() ? juce::String ("Host") : juce::String(), {}, level < 0.02f ? 0.0f : level, false);
        }
    }
    bool isMember (const juce::String& c) const
    {
        for (auto& m : hub.party())
            if (m.code == c) return true;
        return false;
    }
    void inviteMenu (juce::Component& near_)
    {
        Menu m;
        m.menu.addSectionHeader ("Invite");
        int any = 0;
        for (auto& p : hub.people())
            if (p.isFriend && p.online && ! isMember (p.code))
            {
                m.item (p.name, [this, c = p.code] { hub.invite (c); });
                ++any;
            }
        if (any == 0) m.words ("No friends are online");
        if (any > 1)
            m.item ("Everyone online",
                    [this]
                    {
                        for (auto& p : hub.people())
                            if (p.isFriend && p.online && ! isMember (p.code)) hub.invite (p.code);
                    });
        m.item ("Copy my friend code", [this] { juce::SystemClipboard::copyTextToClipboard (hub.myCode()); });
        m.show (near_, *this);
    }
    void partyMenu()
    {
        Menu m;
        m.menu.addSectionHeader ("Party options");
        m.item ("Invite a friend...", [this] { inviteMenu (options); }, hub.isPartyHost());
        m.item ("Send plug-in settings to everyone", [this] { hub.shareSettings(); }, hub.isTogether());
        const auto flip = [&m, this] (const char* key, bool def, const juce::String& on, const juce::String& off)
        {
            const bool now = studio.settings.getBoolValue (key, def);
            m.item (now ? on : off, [this, key, now] { studio.settings.setValue (key, ! now); });
        };
        m.menu.addSeparator();
        flip ("partyPopup", true, "Switch pop-ups off", "Switch pop-ups on");
        flip ("partySound", true, "Switch the laser sound off", "Switch the laser sound on");
        m.show (options, *this);
    }
    void addFriend()
    {
        shell.askText ("Friend code, then a space and their address if they are elsewhere", {},
                       [this] (const juce::String& typed)
                       {
                           // the code has no spaces, so what follows one is an address
                           const auto t = typed.trim();
                           const auto rest = t.fromFirstOccurrenceOf (" ", false, false).trim();
                           const auto host = rest.upToFirstOccurrenceOf (":", false, false);
                           const int p = rest.contains (":") ? juce::jlimit (1, 65535, rest.fromFirstOccurrenceOf (":", false, false).getIntValue()) : SocialHub::kDefaultPort;
                           if (! hub.isOnline()) studio.toast ("Go online to send the request");
                           hub.addByCode (t.upToFirstOccurrenceOf (" ", false, false), host, p);
                       });
    }
    void sendMessage()
    {
        const auto t = message.getText();
        if (t.trim().isEmpty()) return;
        if (const auto c = talkCode(); c.isNotEmpty())
            hub.sendDirect (c, t);
        else if (hub.inParty())
            hub.sendParty (t);
        else
        {
            studio.toast ("Start a party, or choose a friend to write to");
            return;
        }
        message.clear();
    }
    void workTogether()
    {
        if (hub.isTogether())
            hub.leaveTogether();
        else if (hub.togetherOffered())
        {
            if (studio.doc.isDirty())
                shell.confirm ("The party's song takes the place of yours, which has changes that are not saved. Go on?", "Join the song", [this] { hub.joinTogether(); });
            else
                hub.joinTogether();
        }
        else
            hub.startTogether();
    }
    void personMenu (RowButton& b)
    {
        const auto c = b.code;
        SocialHub::Person p;
        for (auto& x : hub.people())
            if (x.code == c) p = x;
        if (p.code.isEmpty()) return;
        Menu m;
        m.menu.addSectionHeader ((p.name.isEmpty() ? c : p.name) + "   " + c);
        if (p.asking)
        {
            m.item ("Accept", [this, c] { hub.accept (c); });
            m.item ("Decline", [this, c] { hub.decline (c); });
        }
        if (hub.invitations().contains (c))
        {
            m.item ("Join the party", [this, c] { hub.joinParty (c); });
            m.item ("Not now", [this, c] { hub.refuse (c); });
        }
        if (p.isFriend)
        {
            m.item ("Invite to party", [this, c] { hub.invite (c); }, p.online && (! hub.inParty() || hub.isPartyHost()));
            m.item ("Write a message",
                    [this, c]
                    {
                        talkTo.setSelectedItemIndex (std::max (0, talkCodes.indexOf (c)));
                        message.grabKeyboardFocus();
                    });
            m.item ("See their songs", [this, c] { shelfOf.setSelectedItemIndex (std::max (0, shelfCodes.indexOf (c))); });
        }
        if (! p.isFriend && ! p.asking && ! p.asked && ! p.blocked) m.item ("Ask to be friends", [this, c] { hub.addByCode (c, {}); });
        m.menu.addSeparator();
        if (p.isFriend || p.asked)
            m.item (p.isFriend ? "Remove friend" : "Take back the request",
                    [this, c] { shell.confirm ("Remove " + hub.nameOf (c) + " from your friends?", "Remove", [this, c] { hub.remove (c); }); });
        if (p.blocked)
            m.item ("Unblock", [this, c] { hub.remove (c); });
        else
            m.item ("Block", [this, c] { shell.confirm ("Block " + hub.nameOf (c) + "? They cannot reach you, and are not told.", "Block", [this, c] { hub.block (c); }); });
        m.show (b, *this);
    }
    void memberMenu (RowButton& b)
    {
        const auto c = b.code;
        if (c.isEmpty())
        {
            if (hub.isPartyHost())
                inviteMenu (b);
            else
                studio.toast ("Only the person who started the party can invite");
            return;
        }
        Menu m;
        m.menu.addSectionHeader (hub.nameOf (c));
        if (c == hub.myCode())
        {
            m.item (hub.isInVoice() ? "Leave voice" : "Join voice", [this] { hub.joinVoice (! hub.isInVoice()); });
            m.item ("Leave party", [this] { hub.leaveParty(); });
        }
        else
        {
            if (hub.isPartyHost()) m.item ("Take out of the party", [this, c] { hub.kick (c); });
            m.item ("Copy their friend code", [c] { juce::SystemClipboard::copyTextToClipboard (c); });
        }
        m.show (b, *this);
    }
    void songMenu (RowButton& b)
    {
        const auto c = b.code, id = b.id;
        SocialHub::Shared s;
        for (auto& x : hub.shelfOf (c))
            if (x.id == id) s = x;
        if (s.id.isEmpty()) return;
        Menu m;
        m.menu.addSectionHeader (s.title);
        if (s.note.isNotEmpty()) m.words (s.note);
        if (! s.plugins.isEmpty()) m.words ("Plug-ins: " + s.plugins.joinIntoString (", ").substring (0, 120));
        if (c != hub.myCode())
        {
            const bool busy = hub.fetchProgress (id) >= 0;
            m.item (s.likedByMe ? "Take back your like" : "Like", [this, c, id, l = s.likedByMe] { hub.like (c, id, ! l); });
            m.item (busy ? "Saving..." : s.file.existsAsFile() ? "Save again" : "Save a copy", [this, c, id] { hub.fetch (c, id); }, ! busy);
        }
        m.item (s.favourite ? "Take out of my favourites" : "Add to my favourites",
                [this, c, id, f = s.favourite, title = s.title]
                {
                    hub.favourite (c, id, ! f);
                    studio.setFavouriteFriendSong ({ c, id, title, c == hub.myCode() ? hub.myName() : hub.nameOf (c) }, ! f);
                });
        if (s.file.existsAsFile()) m.item ("Open", [this, f = s.file] { shell.openSong (f); });
        if (c == hub.myCode())
            m.item ("Take off the shelf", [this, id, t = s.title]
                    { shell.confirm ("Take " + t + " off your shelf? Your song itself stays where it is.", "Take off", [this, id] { hub.takeOffShelf (id); }); });
        m.show (b, *this);
    }

    SocialHub& hub;
    TextBox name, message;
    juce::TextButton code, online, add { "Add friend" }, send { "Send" }, partyB, voice, mute, together, options { "..." }, putUp { "Put this song on my shelf" };
    juce::ToggleButton atStart;
    juce::ComboBox talkTo, shelfOf;
    juce::Slider volume;
    Column friends, people, shelf;
    ChatView chat;
    juce::StringArray talkCodes, shelfCodes;
    juce::Rectangle<int> left, middle, right, status;
    juce::String statusText, address, isHosted;
    bool dirty = true;
};
}

std::unique_ptr<Page> makeSocialPage (Studio& s, Shell& sh)
{
    return std::make_unique<SocialPage> (s, sh);
}
}
