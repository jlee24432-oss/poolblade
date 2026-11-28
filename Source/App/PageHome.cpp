// Home, the Arsenal (plug-in library) and Settings.
#include "App/PluginLook.h"
#include "App/ToolWindow.h"
#include "App/Pages.h"
#include "Social/Hub.h"

namespace lb
{
void Tile::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (3);
    if (down) r = r.reduced (2);
    drawGloss (g, r, 14, colour, over);
    auto in = r.reduced (14, 12);
    const bool wide = r.getWidth() > r.getHeight() * 1.6f;
    const float size = wide ? std::min (in.getHeight() * 0.62f, 54.0f) : std::min (in.getHeight() * 0.42f, 64.0f);
    if (wide)
        drawIcon (g, icon, in.removeFromLeft (size), col::white.withAlpha (0.95f));
    else
        drawIcon (g, icon, in.removeFromTop (size).removeFromLeft (size), col::white.withAlpha (0.95f));
    in.removeFromLeft (wide ? 12.0f : 0.0f);
    auto sub = in.removeFromBottom (subtitle.isEmpty() ? 0.0f : 20.0f);
    g.setColour (col::white);
    g.setFont (uiFont (wide ? 20.0f : 23.0f, true));
    g.drawFittedText (getButtonText().toUpperCase(), in.toNearestInt(), wide ? juce::Justification::centredLeft : juce::Justification::bottomLeft, 2, 0.8f);
    g.setFont (uiFont (14));
    g.setColour (col::white.withAlpha (0.9f));
    g.drawFittedText (subtitle, sub.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
}

void showDeviceMenu (Studio& s, juce::Component& near_, bool instruments, std::function<void (const PluginRef&)> onPlugin, std::function<void (DeviceKind)> onKind)
{
    auto refs = std::make_shared<std::vector<PluginRef>>();
    juce::PopupMenu menu, builtIn;
    std::map<juce::String, juce::PopupMenu> vendors;
    auto add = [&] (juce::PopupMenu& m, const PluginEntry& e)
    {
        refs->push_back (e.ref());
        m.addItem (1000 + (int) refs->size() - 1, e.desc.name + (e.quarantined ? "  (switched off)" : ""), ! e.quarantined);
    };
    std::vector<const PluginEntry*> all;
    for (auto& e : s.library.entries())
        if (! e.hidden && e.desc.isInstrument == instruments) all.push_back (&e);
    std::sort (all.begin(), all.end(), [] (auto* a, auto* b) { return a->desc.name.compareIgnoreCase (b->desc.name) < 0; });
    bool any = false;
    for (auto* e : all)
        if (e->favourite)
        {
            if (! any) menu.addSectionHeader ("Favourites");
            any = true;
            add (menu, *e);
        }
    menu.addSectionHeader ("Homebrew");
    for (auto* e : all)
        if (e->permanent || e->desc.manufacturerName == "Homebrew") add (menu, *e);
    if (! instruments) menu.addItem (100 + (int) DeviceKind::core, kindInfo (DeviceKind::core).name);
    if (! instruments) menu.addItem (100 + (int) DeviceKind::tune, kindInfo (DeviceKind::tune).name);
    menu.addSectionHeader (instruments ? "Plug-in instruments" : "Plug-in effects");
    for (auto* e : all) add (vendors[e->desc.manufacturerName.isEmpty() ? juce::String ("Other") : e->desc.manufacturerName], *e);
    for (auto& [v, m] : vendors) menu.addSubMenu (v, m);
    if (all.empty()) menu.addItem (-1, s.library.isScanning() ? "Still scanning..." : "None found", false, false);
    menu.addSectionHeader ("The Loopblade ten");
    for (auto& k : allKinds())
        if (isTen (k.kind) && k.instrument == instruments) menu.addItem (100 + (int) k.kind, k.name);
    menu.addSectionHeader ("Built in");
    juce::PopupMenu pedals;
    for (auto& k : allKinds())
        if (k.kind != DeviceKind::none && k.kind != DeviceKind::plugin && k.instrument == instruments && ! isOwn (k.kind))
            (isPedal (k.kind) ? pedals : menu).addItem (100 + (int) k.kind, k.name);
    if (! instruments) menu.addSubMenu ("Pedals", pedals);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near_).withMaximumNumColumns (2),
                        [refs, onPlugin, onKind] (int r)
                        {
                            if (r >= 1000 && r - 1000 < (int) refs->size())
                                onPlugin ((*refs)[(size_t) (r - 1000)]);
                            else if (r >= 100 && r < 200)
                                onKind ((DeviceKind) (r - 100));
                        });
}

namespace
{
// ================================================================ home
class HomePage final : public Page
{
public:
    HomePage (Studio& s, Shell& sh) : Page (s, sh, "Home", Icon::house, 0)
    {
        add ("Continue", "Back to the song", Icon::play, col::green, [this] { shell.showPage (studio.settings.getValue ("lastBlade", "Rack")); });
        add ("Plug-ins", "", Icon::plug, col::themed (0xff00b8ff), [this] { shell.showPage ("Arsenal"); });
        add ("New song", "Empty, ready for plug-ins", Icon::plus, col::themed (0xff6f8399), [this] { shell.newProject (Project::blank()); });
        add ("House starter", "126 bpm, drums, bass, chords", Icon::grid, col::themed (0xffffc400), [this] { shell.newProject (Project::houseTemplate()); });
        add ("Bass starter", "140 bpm, half-time", Icon::wave, col::themed (0xffb14cff), [this] { shell.newProject (Project::bassTemplate()); });
        add ("Homebrew starter", "Your own seven plug-ins", Icon::plug, col::themed (0xffff4d2e), [this] { shell.newProject (studio.homebrewSong()); });
        add ("Open", "A saved song", Icon::folder, col::themed (0xff3a86ff), [this] { shell.openDialog(); });
        add ("Save", "", Icon::disk, col::themed (0xff3a86ff), [this] { shell.saveDialog (false); });
        add ("Export", "WAV, FLAC, stems", Icon::wave, col::themed (0xff00ffa3), [this] { shell.exportDialog(); });
        add ("Get started", "Seven steps to a first song", Icon::star, col::themed (0xffff2e97), [this] { shell.showHelper (true); });
        add ("Show me round", "Every blade explained", Icon::house, col::themed (0xffe8ff00), [this] { shell.startTour(); });
        add ("Favourites", "Yours and your friends'", Icon::star, col::themed (0xffffc400), [this] { favourites(); });
        add ("Sample song", "FL and Ableton sides together", Icon::note, col::themed (0xff00ffa3), [this] { shell.openSampleSong(); });
        tiles[0]->getProperties().set ("navFirst", true);
        refresh();
    }
    juce::String help() const override { return "Pick a tile to begin. Everything here is also in the other blades."; }
    void refresh() override
    {
        const auto recent = studio.recentFiles();
        auto key = recent;
        key.addArray (studio.favouriteSongs());
        if (key != shown)
        {
            shown = key;
            recentTiles.clear();
            for (int i = 0; i < std::min (4, recent.size()); ++i)
            {
                const juce::File f (recent[i]);
                auto t = std::make_unique<Tile> (f.getFileNameWithoutExtension(), f.getLastModificationTime().formatted ("%d %b, %H:%M"),
                                                 studio.isFavouriteSong (f) ? Icon::star : Icon::note, col::themed (0xff5a7088));
                t->onClick = [this, f] { openOne (f); };
                t->setTooltip ("Open this song. Right-click to make it a favourite");
                t->getProperties().set ("song", f.getFullPathName());
                t->addMouseListener (this, false);
                addAndMakeVisible (*t);
                recentTiles.push_back (std::move (t));
            }
            resized();
        }
        const auto& p = studio.doc.get();
        tiles[0]->subtitle = (studio.doc.getFile() == juce::File() ? p.title : studio.doc.getFile().getFileNameWithoutExtension()) + (studio.doc.isDirty() ? "  (not saved)" : "");
        tiles[7]->subtitle = studio.doc.getFile() == juce::File() ? juce::String ("Give it a name") : studio.doc.getFile().getFileName();
        libraryChanged();
        repaint();
    }
    void libraryChanged() override
    {
        tiles[1]->subtitle =
            studio.library.isScanning()
                ? "Looking... " + juce::String ((int) (studio.library.progress() * 100)) + "%"
                : juce::String ((int) std::count_if (studio.library.entries().begin(), studio.library.entries().end(), [] (auto& e) { return ! e.hidden; })) + " ready to play";
        tiles[1]->repaint();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (24, 12);
        r.removeFromTop (54);
        const int gap = 6;
        auto lower = r.removeFromBottom (recentTiles.empty() ? 0 : std::min (110, r.getHeight() / 5));
        if (! recentTiles.empty())
        {
            lower.removeFromTop (20);
            const int w = lower.getWidth() / 4;
            for (auto& t : recentTiles) t->setBounds (lower.removeFromLeft (w).reduced (gap / 2, 0));
        }
        // one large tile, then a grid
        auto big = r.removeFromLeft (r.getWidth() * 2 / 5);
        tiles[0]->setBounds (big.removeFromTop (big.getHeight() * 3 / 5).reduced (gap / 2));
        tiles[1]->setBounds (big.reduced (gap / 2));
        const int cols = 2, rows = ((int) tiles.size() - 2 + cols - 1) / cols, w = r.getWidth() / cols, h = r.getHeight() / rows;
        for (int i = 2; i < (int) tiles.size(); ++i)
        {
            const int k = i - 2;
            tiles[(size_t) i]->setBounds (juce::Rectangle<int> (r.getX() + (k % cols) * w, r.getY() + (k / cols) * h, w, h).reduced (gap / 2));
        }
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (col::ink);
        g.setFont (uiFont (34, true));
        auto head = getLocalBounds().reduced (28, 6).removeFromTop (48);
        drawSymbol (g, head.removeFromLeft (48).toFloat(), true);
        head.removeFromLeft (12);
        g.setColour (col::ink);
        g.drawText ("LOOPBLADE", head, juce::Justification::centredLeft);
        if (! recentTiles.empty())
        {
            g.setFont (uiFont (15, true));
            g.setColour (col::inkSoft);
            g.drawText ("Recent", recentTiles[0]->getX() + 4, recentTiles[0]->getY() - 20, 200, 20, juce::Justification::centredLeft);
        }
    }

private:
    void openOne (const juce::File& f) { shell.openSong (f); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto path = e.eventComponent->getProperties()["song"].toString();
        if (! e.mods.isRightButtonDown() || path.isEmpty()) return;
        juce::PopupMenu m;
        const juce::File f (path);
        const bool on = studio.isFavouriteSong (f);
        m.addItem (1, on ? "Take out of my favourites" : "Add to my favourites");
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this),
                         [this, f, on] (int r)
                         {
                             if (r == 1) studio.setFavouriteSong (f, ! on);
                         });
    }
    void favourites()
    {
        juce::PopupMenu m;
        auto acts = std::make_shared<std::vector<std::function<void()>>>();
        const auto item = [acts] (juce::PopupMenu& to, const juce::String& t, bool can, std::function<void()> f)
        {
            acts->push_back (std::move (f));
            to.addItem ((int) acts->size(), t, can);
        };
        const auto now = studio.doc.getFile();
        if (now == juce::File())
            m.addItem (-1, "Save this song first to make it a favourite", false);
        else
            item (m, (studio.isFavouriteSong (now) ? "Take " : "Add ") + now.getFileNameWithoutExtension() + (studio.isFavouriteSong (now) ? " out of" : " to") + " my favourites",
                  true, [this, now] { studio.setFavouriteSong (now, ! studio.isFavouriteSong (now)); });
        m.addSectionHeader ("My songs");
        const auto mine = studio.favouriteSongs();
        if (mine.isEmpty()) m.addItem (-1, "None yet", false);
        for (auto& path : mine)
        {
            const juce::File f (path);
            juce::PopupMenu one;
            item (one, "Open", f.existsAsFile(), [this, f] { openOne (f); });
            item (one, "Take out of my favourites", true, [this, f] { studio.setFavouriteSong (f, false); });
            m.addSubMenu (f.getFileNameWithoutExtension() + (f.existsAsFile() ? "" : "  (moved or deleted)"), one);
        }
        m.addSectionHeader ("Friends' songs");
        const auto theirs = studio.favouriteFriendSongs();
        if (theirs.empty()) m.addItem (-1, "None yet. In Social, click a friend's song", false);
        for (auto& s : theirs)
        {
            auto& hub = shell.social();
            juce::File copy;
            bool there = false;
            for (auto& x : hub.shelfOf (s.code))
                if (x.id == s.id)
                {
                    copy = x.file;
                    there = true;
                }
            juce::PopupMenu one;
            item (one, "Open my copy", copy.existsAsFile(), [this, copy] { openOne (copy); });
            item (one, there ? "Save a copy" : "Save a copy (when they are online)", there, [&hub, s] { hub.fetch (s.code, s.id); });
            item (one, "Take out of my favourites", true,
                  [this, &hub, s]
                  {
                      hub.favourite (s.code, s.id, false);
                      studio.setFavouriteFriendSong (s, false);
                  });
            m.addSubMenu (s.title + "  -  " + s.from, one);
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*tiles[11]).withDeletionCheck (*this),
                         [acts] (int r)
                         {
                             if (r > 0 && r <= (int) acts->size()) (*acts)[(size_t) r - 1]();
                         });
    }
    void add (const juce::String& t, const juce::String& sub, Icon i, juce::Colour c, std::function<void()> f)
    {
        auto tile = std::make_unique<Tile> (t, sub, i, c);
        tile->onClick = std::move (f);
        addAndMakeVisible (*tile);
        tiles.push_back (std::move (tile));
    }
    std::vector<std::unique_ptr<Tile>> tiles, recentTiles;
    juce::StringArray shown;
};

// ================================================================ arsenal
// Plug-ins in groups by what they are, each group in its own colour, each plug-in with a symbol of its own.
class ArsenalGrid final : public juce::Component, public NavClient, public juce::TooltipClient
{
public:
    struct Item
    {
        const PluginEntry* entry = nullptr;
        DeviceKind kind = DeviceKind::none;
        PluginRef ref;
        juce::String name, sub, tool;      // tool: one of Loopblade's song-making plug-ins
        bool instrument = false, favourite = false, off = false, fresh = false;
        PlugLook look;
    };
    explicit ArsenalGrid (Studio& s) : studio (s)
    {
        markNav (*this);
        setTitle ("Plug-ins");
        setInfo (*this, "Plug-ins, grouped by what they are. Each colour is a type. Hover for what one does; double-click to add and open, or drag onto the rack or mixer.");
    }
    Studio& studio;
    std::vector<Item> items;
    bool grouped = true;      // headers between the types
    int selected = 0, hovered = -1;
    std::function<void (int)> onSelect, onOpen;

    static constexpr int cardW = 214, cardH = 76, headH = 36;
    struct Header
    {
        juce::Rectangle<int> area;
        PlugGroup group;
        int count;
    };
    std::vector<juce::Rectangle<int>> cells;
    std::vector<Header> headers;

    static int columnsFor (int width) { return std::max (1, width / cardW); }
    // where every card and header goes, and how tall that makes it
    int layout (int width, std::vector<juce::Rectangle<int>>* outCells, std::vector<Header>* outHeads) const
    {
        const int cols = columnsFor (width), w = width / cols;
        int y = 4, col = 0;
        int lastGroup = -1;
        for (int i = 0; i < (int) items.size(); ++i)
        {
            const int gi = (int) items[(size_t) i].look.group;
            if (grouped && gi != lastGroup)
            {
                if (col != 0) y += cardH, col = 0;
                if (outHeads != nullptr)
                {
                    int n = 0;
                    for (auto& it : items) n += (int) it.look.group == gi;
                    outHeads->push_back ({ { 0, y, width, headH }, (PlugGroup) gi, n });
                }
                y += headH;
                lastGroup = gi;
            }
            if (outCells != nullptr) outCells->push_back (juce::Rectangle<int> (col * w, y, w, cardH).reduced (4));
            if (++col == cols) col = 0, y += cardH;
        }
        if (col != 0) y += cardH;
        return y + 8;
    }
    int heightFor (int width) const { return layout (width, nullptr, nullptr); }
    void resized() override { relayout(); }
    void relayout()
    {
        cells.clear();
        headers.clear();
        layout (getWidth(), &cells, &headers);
        repaint();
    }
    juce::Rectangle<int> cell (int i) const { return i >= 0 && i < (int) cells.size() ? cells[(size_t) i] : juce::Rectangle<int>(); }
    int hit (juce::Point<int> p) const
    {
        for (int i = 0; i < (int) cells.size(); ++i)
            if (cells[(size_t) i].contains (p)) return i;
        return -1;
    }
    void select (int i)
    {
        if (items.empty()) return;
        selected = juce::jlimit (0, (int) items.size() - 1, i);
        if (onSelect) onSelect (selected);
        if (auto* vp = findParentComponentOfClass<juce::Viewport>())
        {
            auto r = cell (selected);
            // the group's header comes into view with its first card
            for (auto& h : headers)
                if (h.area.getBottom() <= r.getY() + 4 && h.area.getBottom() >= r.getY() - 4) r = r.getUnion (h.area);
            int y = vp->getViewPositionY();
            if (r.getBottom() > y + vp->getViewHeight()) y = r.getBottom() + 6 - vp->getViewHeight();
            if (r.getY() < y) y = r.getY() - 6;
            vp->setViewPosition (0, std::max (0, y));
        }
        repaint();
    }
    // up and down go to the nearest card in the row above or below, across headers
    int nearestRow (int from, int dir) const
    {
        const auto here = cell (from);
        int best = -1, bestY = dir > 0 ? std::numeric_limits<int>::max() : std::numeric_limits<int>::min();
        for (int i = 0; i < (int) cells.size(); ++i)
        {
            const int y = cells[(size_t) i].getY();
            if (dir > 0 ? (y > here.getY() && y < bestY) : (y < here.getY() && y > bestY)) bestY = y;
        }
        int bestD = std::numeric_limits<int>::max();
        for (int i = 0; i < (int) cells.size(); ++i)
            if (cells[(size_t) i].getY() == bestY)
                if (const int d = std::abs (cells[(size_t) i].getCentreX() - here.getCentreX()); d < bestD) bestD = d, best = i;
        return best;
    }
    bool navAction (NavAction a) override
    {
        const auto here = cell (selected);
        switch (a)
        {
            case NavAction::left:
                if (selected == 0 || cell (selected - 1).getY() != here.getY()) return false;
                select (selected - 1);
                return true;
            case NavAction::right:
                if (selected + 1 >= (int) items.size() || cell (selected + 1).getY() != here.getY()) return false;
                select (selected + 1);
                return true;
            case NavAction::up:
            case NavAction::down:
                if (const int to = nearestRow (selected, a == NavAction::up ? -1 : 1); to >= 0)
                {
                    select (to);
                    return true;
                }
                return false;
            case NavAction::accept:
                if (onOpen && ! items.empty()) onOpen (selected);
                return true;
            case NavAction::more:
                if (auto* vp = findParentComponentOfClass<juce::Viewport>()) vp->setViewPosition (0, std::max (0, vp->getViewPositionY() - 30));
                return true;
            case NavAction::less:
                if (auto* vp = findParentComponentOfClass<juce::Viewport>()) vp->setViewPosition (0, vp->getViewPositionY() + 30);
                return true;
            default: return false;
        }
    }
    juce::Rectangle<int> navBounds() const override { return items.empty() ? juce::Rectangle<int>() : cell (selected); }
    juce::String navHint() const override { return "A Add and open   B Back   Right for details"; }
    juce::String getTooltip() override
    {
        const int i = hovered >= 0 ? hovered : hit (getMouseXYRelative());
        if (i < 0 || i >= (int) items.size()) return {};
        const auto& it = items[(size_t) i];
        juce::String t = it.name + "  (" + groupInfo (it.look.group).name + ")\n" + it.look.description;
        if (it.off) t << "\nSwitched off after a crash: select it and use Allow again.";
        return t;
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        if (const int i = hit (e.getPosition()); i != hovered)
        {
            repaint (cell (hovered).expanded (4));
            hovered = i;
            repaint (cell (hovered).expanded (4));
        }
    }
    void mouseExit (const juce::MouseEvent&) override
    {
        repaint (cell (hovered).expanded (4));
        hovered = -1;
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (const int i = hit (e.getPosition()); i >= 0) select (i);
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (const int i = hit (e.getPosition()); i >= 0 && onOpen) onOpen (i);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 8 || selected >= (int) items.size()) return;
        // only what was pressed, and only what works
        const int i = hit (e.getMouseDownPosition());
        if (i < 0 || e.mods.isRightButtonDown() || items[(size_t) i].off || items[(size_t) i].tool.isNotEmpty()) return;
        startDrag (studio, *this, "plugin:" + (items[(size_t) i].entry != nullptr ? items[(size_t) i].ref.identifier : juce::String (kindInfo (items[(size_t) i].kind).id)));
    }
    void paint (juce::Graphics& g) override
    {
        for (auto& h : headers)
        {
            if (! g.getClipBounds().intersects (h.area)) continue;
            const auto& gi = groupInfo (h.group);
            auto r = h.area.reduced (6, 0).withTrimmedTop (6);
            g.setColour (gi.colour);
            g.fillRoundedRectangle (r.removeFromLeft (5).reduced (0, 4).toFloat(), 2);
            r.removeFromLeft (10);
            g.setFont (uiFont (18, true));
            const auto name = juce::String (gi.name).toUpperCase();
            const int nameW = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), name) + 12;
            g.drawText (name, r.removeFromLeft (nameW), juce::Justification::centredLeft);
            g.setFont (uiFont (13));
            g.setColour (col::textSoft);
            const juce::String count = juce::String (h.count) + "   " + gi.blurb;
            const int countW = std::min (r.getWidth() - 20, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), count) + 14);
            g.drawText (count, r.removeFromLeft (countW), juce::Justification::centredLeft, true);
            g.setColour (gi.colour.withAlpha (0.35f));
            g.fillRect (r.withSizeKeepingCentre (r.getWidth(), 1).toFloat());
        }
        for (int i = 0; i < (int) items.size(); ++i)
        {
            const auto r = cell (i);
            if (! g.getClipBounds().intersects (r.expanded (4))) continue;
            const auto& it = items[(size_t) i];
            const auto gc = it.off ? col::bad.withSaturation (0.5f) : groupInfo (it.look.group).colour;
            const bool sel = i == selected, over = i == hovered;
            auto f = r.toFloat();
            // a dark card with the type's colour down its side
            g.setGradientFill (juce::ColourGradient (col::themed (0xff1d252c).interpolatedWith (gc, over ? 0.16f : 0.08f), f.getX(), f.getY(), col::themed (0xff141a1f), f.getX(),
                                                     f.getBottom(), false));
            g.fillRoundedRectangle (f, 8);
            g.setColour (gc.withAlpha (sel ? 1.0f : over ? 0.75f : 0.32f));
            g.drawRoundedRectangle (f.reduced (0.5f), 8, sel ? 2.0f : 1.0f);
            {
                juce::Graphics::ScopedSaveState keep (g);
                juce::Path clip;
                clip.addRoundedRectangle (f, 8);
                g.reduceClipRegion (clip);
                g.setColour (gc);
                g.fillRect (f.withWidth (5));
            }
            auto in = r.reduced (12, 8);
            in.removeFromLeft (2);
            drawPlugBadge (g, it.look, in.removeFromLeft (50).withSizeKeepingCentre (50, 50).toFloat(), sel || over);
            in.removeFromLeft (10);
            if (it.favourite) drawIcon (g, Icon::star, in.removeFromRight (16).removeFromTop (16).toFloat(), col::themed (0xffffe27a));
            g.setColour (col::white);
            g.setFont (uiFont (16, true));
            g.drawFittedText (it.name, in.removeFromTop (36), juce::Justification::bottomLeft, 2, 0.8f);
            g.setFont (uiFont (12.5f));
            juce::String sub = it.off ? juce::String ("Switched off after a crash") : it.sub;
            g.setColour (it.off ? col::bad.brighter (0.4f) : gc.brighter (0.35f));
            if (it.fresh && ! it.off)
            {
                g.setFont (uiFont (12.5f, true));
                g.drawText ("NEW", in.removeFromLeft (34), juce::Justification::centredLeft);
                g.setFont (uiFont (12.5f));
            }
            g.setColour (it.off ? col::bad.brighter (0.4f) : col::textSoft);
            g.drawFittedText (sub, in, juce::Justification::centredLeft, 1, 0.85f);
        }
        if (items.empty())
        {
            g.setColour (col::textSoft);
            g.setFont (uiFont (18));
            g.drawText ("Nothing here yet", getLocalBounds().removeFromTop (120), juce::Justification::centred);
        }
    }
};

// One chip a type, in its colour: click to see only that type, click again for all.
class TypeBar final : public juce::Component, public NavClient, public juce::TooltipClient
{
public:
    TypeBar()
    {
        markNav (*this);
        setTitle ("Types");
        setInfo (*this, "Plug-in types, each in its own colour. Click one to see only that type; click it again, or All types, to see everything.");
    }
    struct Chip
    {
        int group;      // -1: every type
        int count;
        juce::Rectangle<int> area;
    };
    std::vector<Chip> chips;
    int chosen = -1, cursor = 0, hovered = -1;
    std::function<void (int)> onChoose;

    void setCounts (const std::array<int, (size_t) PlugGroup::count>& n, int total)
    {
        chips.clear();
        chips.push_back ({ -1, total, {} });
        for (int g = 0; g < (int) PlugGroup::count; ++g)
            if (n[(size_t) g] > 0 || g == chosen) chips.push_back ({ g, n[(size_t) g], {} });
        resized();
        repaint();
    }
    static constexpr int rowH = 30;
    // as wide as the words need, onto a second row when the first is full; gives the height that takes
    int place (int width, bool apply)
    {
        const juce::Font f = uiFont (13, true);
        int x = 0, y = 0;
        for (auto& c : chips)
        {
            const int w = juce::GlyphArrangement::getStringWidthInt (f, label (c)) + (c.group < 0 ? 24 : 38);
            if (x > 0 && x + w > width) x = 0, y += rowH;
            if (apply) c.area = { x, y, w, rowH - 2 };
            x += w + 6;
        }
        return y + rowH;
    }
    int heightFor (int width) { return place (width, false); }
    void resized() override { place (getWidth(), true); }
    static juce::String label (const Chip& c) { return (c.group < 0 ? juce::String ("All") : juce::String (groupInfo ((PlugGroup) c.group).shortName)) + " " + juce::String (c.count); }
    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < (int) chips.size(); ++i)
        {
            const auto& c = chips[(size_t) i];
            const auto colour = c.group < 0 ? col::themed (0xffdce6ec) : groupInfo ((PlugGroup) c.group).colour;
            const bool on = c.group == chosen;
            auto r = c.area.toFloat().reduced (0, 2);
            g.setColour (on ? colour : colour.withAlpha (i == hovered ? 0.22f : 0.12f));
            g.fillRoundedRectangle (r, r.getHeight() / 2);
            g.setColour (colour.withAlpha (on ? 1.0f : 0.6f));
            g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() / 2, 1);
            auto in = r.reduced (10, 0);
            if (c.group >= 0)
            {
                g.setColour (on ? col::themed (0xff0b1015) : colour);
                g.fillEllipse (in.removeFromLeft (9).withSizeKeepingCentre (9, 9));
                in.removeFromLeft (6);
            }
            g.setColour (on ? col::themed (0xff0b1015) : col::text);
            g.setFont (uiFont (13, true));
            g.drawFittedText (label (c), in.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
        }
    }
    int hit (juce::Point<int> p) const
    {
        for (int i = 0; i < (int) chips.size(); ++i)
            if (chips[(size_t) i].area.contains (p)) return i;
        return -1;
    }
    void choose (int i)
    {
        if (i < 0 || i >= (int) chips.size()) return;
        cursor = i;
        chosen = chips[(size_t) i].group == chosen ? -1 : chips[(size_t) i].group;
        if (onChoose) onChoose (chosen);
        repaint();
    }
    void mouseDown (const juce::MouseEvent& e) override { choose (hit (e.getPosition())); }
    void mouseMove (const juce::MouseEvent& e) override
    {
        if (const int i = hit (e.getPosition()); i != hovered) hovered = i, repaint();
    }
    void mouseExit (const juce::MouseEvent&) override { hovered = -1, repaint(); }
    juce::String getTooltip() override
    {
        const int i = hit (getMouseXYRelative());
        if (i < 0) return {};
        const auto& c = chips[(size_t) i];
        return c.group < 0 ? juce::String ("Show every type") : juce::String (groupInfo ((PlugGroup) c.group).name) + ": " + groupInfo ((PlugGroup) c.group).blurb + ". Click to show only these, again for all";
    }
    bool navAction (NavAction a) override
    {
        if (a == NavAction::left && cursor > 0) return --cursor, repaint(), true;
        if (a == NavAction::right && cursor + 1 < (int) chips.size()) return ++cursor, repaint(), true;
        if (a == NavAction::accept) return choose (cursor), true;
        return false;
    }
    juce::Rectangle<int> navBounds() const override { return cursor < (int) chips.size() ? chips[(size_t) cursor].area : juce::Rectangle<int>(); }
};

class ArsenalPage final : public Page
{
public:
    ArsenalPage (Studio& s, Shell& sh) : Page (s, sh, "Arsenal", Icon::plug, 0xff00b8ff)
    {
        const char* names[] = { "All", "Instruments", "Effects", "Favourites", "Recent", "Built in", "Homebrew", "Hidden" };
        for (int i : { 0, 6, 1, 2, 3, 4, 5, 7 })
        {
            auto b = std::make_unique<juce::TextButton> (names[i]);
            b->setClickingTogglesState (true);
            b->setRadioGroupId (7);
            b->onClick = [this, i]
            {
                filter = i;
                rebuild();
            };
            addAndMakeVisible (*b);
            filters.push_back (std::move (b));
        }
        filters[0]->setToggleState (true, juce::dontSendNotification);
        search.setTextToShowWhenEmpty ("Search plug-ins", col::textSoft);
        search.setTitle ("Search plug-ins");
        search.onTextChange = [this] { rebuild(); };
        search.onReturnKey = [this]
        {
            search.giveAwayKeyboardFocus();
            if (! grid.items.empty()) open (grid.selected);
        };
        search.onEscapeKey = [this] { search.clear(); };
        addAndMakeVisible (search);
        types.onChoose = [this] (int g)
        {
            typeFilter = g;
            rebuild();
        };
        addAndMakeVisible (types);
        view.setViewedComponent (&grid, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        grid.onSelect = [this] (int) { updateDetails(); };
        grid.onOpen = [this] (int i) { open (i); };
        grid.addMouseListener (this, false);
        for (auto* b : { &addButton, &replaceButton, &favButton, &insideButton, &allowButton, &scanButton, &failedButton, &tagButton }) addAndMakeVisible (b);
        tagButton.setTitle ("Plug-ins with a tag");
        tagButton.setTooltip ("Show only the plug-ins with one of your tags. Right-click a plug-in to tag it");
        tagButton.onClick = [this] { tagMenu(); };
        addButton.setColour (juce::TextButton::buttonColourId, col::green);
        addButton.onClick = [this] { open (grid.selected); };
        replaceButton.onClick = [this]
        {
            if (auto* i = current(); i != nullptr && i->entry != nullptr) studio.replaceInstrument (studio.channel, i->ref);
        };
        favButton.onClick = [this]
        {
            if (auto* i = current(); i != nullptr && i->entry != nullptr) studio.library.setFavourite (i->ref, ! i->favourite);
        };
        insideButton.setTitle ("Where it runs");
        insideButton.setTooltip ("Where this plug-in runs: a process of its own (a crash cannot reach anything else), the shared process (less memory), "
                                 "or inside Loopblade (the least delay). Change it only if the plug-in misbehaves");
        insideButton.onClick = [this]
        {
            if (auto* i = current(); i != nullptr && i->entry != nullptr) placeMenu (i->ref, insideButton);
        };
        allowButton.onClick = [this]
        {
            if (auto* i = current(); i != nullptr && i->entry != nullptr) studio.library.setQuarantined (i->ref, false);
        };
        scanButton.onClick = [this] { studio.library.rescan (true); };
        failedButton.onClick = [this]
        {
            juce::String s2;
            for (auto& f : studio.library.failures()) s2 << juce::File (f.file).getFileName() << "\n    " << f.reason << "\n";
            shell.confirm ("These files could not be used:\n\n" + s2, "OK", [] {});
        };
        rebuild();
    }
    juce::String help() const override { return "Every plug-in on this computer. A double-click adds it and opens it. New plug-ins appear here by themselves."; }
    void libraryChanged() override { rebuild(); }
    void refresh() override { updateDetails(); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (20, 10);
        auto top = r.removeFromTop (38);
        search.setBounds (top.removeFromRight (std::min (280, top.getWidth() / 4)).reduced (0, 3));
        top.removeFromRight (6);
        tagButton.setBounds (top.removeFromRight (std::min (130, top.getWidth() / 8)).reduced (2, 2));
        top.removeFromRight (6);
        const int w = std::min (120, top.getWidth() / (int) filters.size());
        for (auto& b : filters) b->setBounds (top.removeFromLeft (w).reduced (2, 2));
        r.removeFromTop (6);
        types.setBounds (r.removeFromTop (types.heightFor (r.getWidth())));
        r.removeFromTop (8);
        auto side = r.removeFromRight (std::min (260, r.getWidth() / 3));
        r.removeFromRight (12);
        sideArea = side;
        auto s = side.reduced (14);
        // the details take what the buttons leave, so a short window keeps every button
        s.removeFromTop (juce::jlimit (110, 236, s.getHeight() - 5 * 40 - 76));
        for (auto* b : { &addButton, &replaceButton, &favButton, &insideButton, &allowButton }) b->setBounds (s.removeFromTop (40).reduced (0, 3));
        failedButton.setBounds (s.removeFromBottom (34).reduced (0, 2));
        scanButton.setBounds (s.removeFromBottom (34).reduced (0, 2));
        view.setBounds (r);
        grid.setSize (r.getWidth() - 10, std::max (r.getHeight(), grid.heightFor (r.getWidth() - 10)));
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, sideArea.toFloat(), 14);
        auto s = sideArea.reduced (16);
        const bool peeking = grid.hovered >= 0 && grid.hovered < (int) grid.items.size();
        if (auto* i = peeking ? &grid.items[(size_t) grid.hovered] : current())
        {
            const auto& gi = groupInfo (i->look.group);
            auto head = s.removeFromTop (64);
            drawPlugBadge (g, i->look, head.removeFromLeft (64).toFloat(), true);
            head.removeFromLeft (12);
            g.setColour (col::text);
            g.setFont (uiFont (22, true));
            g.drawFittedText (i->name, head.removeFromTop (40), juce::Justification::bottomLeft, 2, 0.75f);
            g.setColour (gi.colour);
            g.setFont (uiFont (13, true));
            g.drawFittedText (juce::String (gi.name).toUpperCase(), head, juce::Justification::topLeft, 1, 0.8f);
            s.removeFromTop (8);
            g.setFont (uiFont (14));
            g.setColour (col::text.withAlpha (0.9f));
            const int room = addButton.getY() - s.getY() - 8;
            g.drawFittedText (i->look.description, s.removeFromTop (std::min (78, std::max (0, room - 40))), juce::Justification::topLeft, 5, 0.9f);
            g.setFont (uiFont (12.5f));
            g.setColour (col::textSoft);
            juce::String t = i->sub;
            if (i->entry != nullptr) t << "   Version " << i->entry->desc.version << "   Used " << i->entry->uses << (i->entry->uses == 1 ? " time" : " times");
            g.drawFittedText (t, s.removeFromTop (40), juce::Justification::topLeft, 2, 0.85f);
            if (i->entry != nullptr && ! i->entry->tags.isEmpty())
            {
                g.setColour (col::greenLight);
                g.drawFittedText ("Tags: " + i->entry->tags.joinIntoString (", "), s.removeFromTop (20), juce::Justification::topLeft, 1, 0.8f);
            }
        }
        if (studio.library.isScanning())
        {
            auto bar = sideArea.reduced (16).removeFromBottom (112).removeFromTop (34);
            g.setColour (col::textSoft);
            g.setFont (uiFont (13));
            g.drawFittedText ("Checking " + studio.library.scanningName(), bar.removeFromTop (18), juce::Justification::centredLeft, 1);
            g.setColour (col::black.withAlpha (0.4f));
            g.fillRoundedRectangle (bar.toFloat().reduced (0, 3), 2);
            g.setColour (col::green);
            g.fillRoundedRectangle (bar.toFloat().reduced (0, 3).withWidth ((float) bar.getWidth() * studio.library.progress()), 2);
        }
    }
    void tick() override
    {
        if (studio.library.isScanning()) repaint (sideArea);
    }

private:
    const ArsenalGrid::Item* current() const { return grid.items.empty() ? nullptr : &grid.items[(size_t) juce::jlimit (0, (int) grid.items.size() - 1, grid.selected)]; }
    void open (int i)
    {
        if (i < 0 || i >= (int) grid.items.size()) return;
        const auto item = grid.items[(size_t) i];
        if (item.off)
        {
            studio.toast (item.name + " is switched off because it crashed. Use Allow again to try it", true);
            return;
        }
        if (item.tool.isNotEmpty())
            shell.showPage (item.tool);
        else if (item.entry != nullptr)
            studio.addPlugin (item.ref);
        else if (item.instrument)
            studio.addInstrument (item.kind);
        else
            studio.addEffect (studio.track, item.kind);
    }
    void rebuild()
    {
        const auto keep = current() != nullptr ? current()->name : juce::String();
        grid.items.clear();
        const auto words = juce::StringArray::fromTokens (search.getText().toLowerCase(), " ", "");
        auto matches = [&] (const juce::String& hay)
        {
            for (auto& w : words)
                if (w.isNotEmpty() && ! hay.toLowerCase().contains (w)) return false;
            return true;
        };
        const auto now = juce::Time::currentTimeMillis();
        if (filter != 5)
            for (auto& e : studio.library.entries())
            {
                if (e.hidden || (filter == 6 && ! e.permanent && e.desc.manufacturerName != "Homebrew")) continue;
                // hidden by you: only under Hidden; a tag picked: only those with it
                if (e.hiddenByUser != (filter == 7)) continue;
                if (tagFilter.isNotEmpty() && ! e.tags.contains (tagFilter, true)) continue;
                if (filter == 1 && ! e.desc.isInstrument) continue;
                if (filter == 2 && e.desc.isInstrument) continue;
                if (filter == 3 && ! e.favourite) continue;
                if (filter == 4 && e.lastUsed == 0) continue;
                const auto look = lookFor (e.desc.name, e.desc.manufacturerName, e.desc.category, e.desc.isInstrument);
                if (! matches (e.desc.name + " " + e.desc.manufacturerName + " " + e.desc.category + " " + groupInfo (look.group).name + " " + look.description + " " +
                               e.tags.joinIntoString (" ")))
                    continue;
                ArsenalGrid::Item i;
                i.entry = &e;
                i.ref = e.ref();
                i.name = e.desc.name;
                i.sub = e.permanent ? "Homebrew, part of Loopblade" : e.desc.manufacturerName;
                i.instrument = e.desc.isInstrument;
                i.favourite = e.favourite;
                i.off = e.quarantined;
                i.fresh = e.uses == 0 && now - e.firstSeen < 24LL * 3600 * 1000 && e.firstSeen > 0;
                i.look = look;
                grid.items.push_back (i);
            }
        if (filter == 4)
            std::sort (grid.items.begin(), grid.items.end(), [] (auto& a, auto& b) { return a.entry->lastUsed > b.entry->lastUsed; });
        else
            std::sort (grid.items.begin(), grid.items.end(), [] (auto& a, auto& b) { return a.favourite != b.favourite ? a.favourite : a.name.compareIgnoreCase (b.name) < 0; });
        if ((filter == 5 || filter == 6 || filter < 3) && tagFilter.isEmpty())
            for (auto& k : allKinds())
                if ((filter == 5 || (filter != 6 && words.size() > 0) || (filter != 6 && isOwn (k.kind)) || k.kind == DeviceKind::core) && k.kind != DeviceKind::none &&
                    k.kind != DeviceKind::plugin && (filter != 1 || k.instrument) && (filter != 2 || ! k.instrument) &&
                    matches (juce::String (k.name) + " " + k.blurb + " " + groupInfo (lookFor (k.kind).group).name +
                             (isTen (k.kind)               ? " built in loopblade ten"
                              : k.kind == DeviceKind::core ? " built in homebrew"
                                                           : " built in")))
                {
                    ArsenalGrid::Item i;
                    i.kind = k.kind;
                    i.name = k.name;
                    i.sub = isTen (k.kind) ? "Loopblade ten" : k.kind == DeviceKind::core ? "Homebrew, built in" : "Built in";
                    i.instrument = k.instrument;
                    i.look = lookFor (k.kind);
                    grid.items.push_back (i);
                }
        if ((filter == 0 || filter == 1 || filter == 5 || filter == 6) && tagFilter.isEmpty())
            for (auto& t : toolPlugins())
                if (matches (juce::String (t.name) + " " + t.blurb + " built in loopblade"))
                {
                    ArsenalGrid::Item i;
                    i.tool = t.name;
                    i.name = t.name;
                    i.sub = "Loopblade, opens in its own window";
                    i.instrument = true;
                    i.look = lookForTool (t.name);
                    grid.items.push_back (i);
                }
        // how many of each type, before one type is picked
        std::array<int, (size_t) PlugGroup::count> counts {};
        for (auto& it : grid.items) ++counts[(size_t) it.look.group];
        const int typesWas = types.getHeight();
        types.setCounts (counts, (int) grid.items.size());
        if (types.heightFor (types.getWidth()) != typesWas) resized();
        if (typeFilter >= 0)
            grid.items.erase (std::remove_if (grid.items.begin(), grid.items.end(), [this] (auto& it) { return (int) it.look.group != typeFilter; }), grid.items.end());
        // grouped by type, favourites first in each; Recent keeps its order of use
        grid.grouped = filter != 4;
        if (grid.grouped)
            std::stable_sort (grid.items.begin(), grid.items.end(),
                              [] (auto& a, auto& b)
                              {
                                  if (a.look.group != b.look.group) return (int) a.look.group < (int) b.look.group;
                                  return a.favourite != b.favourite ? a.favourite : a.name.compareIgnoreCase (b.name) < 0;
                              });
        grid.hovered = -1;
        int at = 0;
        for (int i = 0; i < (int) grid.items.size(); ++i)
            if (grid.items[(size_t) i].name == keep) at = i;
        grid.selected = at;
        failedButton.setVisible (! studio.library.failures().empty());
        failedButton.setButtonText (juce::String ((int) studio.library.failures().size()) + " could not be used");
        resized();
        grid.relayout();
        updateDetails();
        grid.repaint();
    }
    void updateDetails()
    {
        auto* i = current();
        const bool plug = i != nullptr && i->entry != nullptr;
        const auto* t = studio.doc.get().track (studio.track);
        addButton.setEnabled (i != nullptr && ! i->off);
        addButton.setButtonText (i == nullptr || i->instrument ? juce::String ("Add and play") : "Add to " + (t != nullptr ? t->name : juce::String ("Master")));
        replaceButton.setVisible (plug && i->instrument && studio.selectedChannel() != nullptr);
        if (auto* c = studio.selectedChannel()) replaceButton.setButtonText ("Swap into " + c->name);
        favButton.setVisible (plug);
        favButton.setButtonText (i != nullptr && i->favourite ? "Remove favourite" : "Favourite");
        insideButton.setVisible (plug && i->entry != nullptr);
        if (plug && i->entry != nullptr) insideButton.setButtonText ("Runs: " + placeName (studio.library.placeOf (*i->entry)));
        tagButton.setButtonText (tagFilter.isEmpty() ? juce::String ("Tags") : "Tag: " + tagFilter);
        allowButton.setVisible (plug && i->off);
        repaint (sideArea);
    }
    // the details follow the mouse over the cards
    void mouseMove (const juce::MouseEvent& e) override
    {
        if (e.eventComponent == &grid) repaint (sideArea);
    }
    // right-click a plug-in: tag it, hide it, or say where it runs
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.eventComponent != &grid || ! e.mods.isPopupMenu()) return;
        if (grid.hovered >= 0 && grid.hovered < (int) grid.items.size()) grid.selected = grid.hovered;
        updateDetails();
        if (auto* i = current(); i != nullptr && i->entry != nullptr) pluginMenu (*i);
    }

public:
    static juce::String placeName (Sandbox s)
    {
        switch (s)
        {
            case Sandbox::own: return "in a process of its own";
            case Sandbox::shared: return "in the shared process";
            case Sandbox::inside: return "inside Loopblade";
            default: return "as Settings says";
        }
    }
    // the menu of a plug-in's own things; also for tests
    void pluginMenuFor (const juce::String& pluginName)
    {
        for (int k = 0; k < (int) grid.items.size(); ++k)
            if (grid.items[(size_t) k].name == pluginName) grid.selected = k;
        if (auto* i = current(); i != nullptr && i->entry != nullptr) pluginMenu (*i);
    }
    juce::String tagFilter;
    void setTagFilter (const juce::String& t)
    {
        tagFilter = t;
        rebuild();
    }

private:
    void pluginMenu (const ArsenalGrid::Item& item)
    {
        const auto ref = item.ref;
        const auto* e = item.entry;
        juce::PopupMenu m, tags, place;
        const auto all = studio.library.allTags();
        for (int k = 0; k < all.size(); ++k) tags.addItem (100 + k, all[k], true, e->tags.contains (all[k], true));
        if (! all.isEmpty()) tags.addSeparator();
        tags.addItem (99, "New tag...");
        m.addSubMenu ("Tags", tags);
        for (auto s : { Sandbox::usual, Sandbox::own, Sandbox::shared, Sandbox::inside }) place.addItem (200 + (int) s, "Run " + placeName (s), true, e->sandbox == s);
        m.addSubMenu ("Where it runs", place);
        m.addItem (1, e->hiddenByUser ? "Show it again" : "Hide it (still plays in songs that use it)");
        m.addItem (2, e->favourite ? "Remove favourite" : "Favourite");
        m.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this),
                         [this, ref, all, tagsNow = e->tags, hidden = e->hiddenByUser, fav = e->favourite] (int r)
                         {
                             if (r == 1) studio.library.setHiddenByUser (ref, ! hidden);
                             if (r == 2) studio.library.setFavourite (ref, ! fav);
                             if (r >= 100 && r < 200)
                             {
                                 auto t = tagsNow;
                                 const auto tag = all[r - 100];
                                 if (t.contains (tag, true))
                                     t.removeString (tag, true);
                                 else
                                     t.add (tag);
                                 studio.library.setTags (ref, t);
                             }
                             if (r == 99)
                                 shell.askText ("A tag for " + ref.name + " (any words: \"warm\", \"mixing\", \"for drums\")", {},
                                                [this, ref, tagsNow] (juce::String tag)
                                                {
                                                    if (tag.trim().isEmpty()) return;
                                                    auto t = tagsNow;
                                                    t.add (tag.trim());
                                                    studio.library.setTags (ref, t);
                                                });
                             if (r >= 200 && r < 210) setPlace (ref, (Sandbox) (r - 200));
                         });
    }
    void placeMenu (const PluginRef& ref, juce::Component& near_)
    {
        const auto* e = studio.library.find (ref);
        if (e == nullptr) return;
        juce::PopupMenu m;
        for (auto s : { Sandbox::usual, Sandbox::own, Sandbox::shared, Sandbox::inside }) m.addItem (200 + (int) s, "Run " + placeName (s), true, e->sandbox == s);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near_).withDeletionCheck (*this),
                         [this, ref] (int r)
                         {
                             if (r >= 200 && r < 210) setPlace (ref, (Sandbox) (r - 200));
                         });
    }
    void setPlace (const PluginRef& ref, Sandbox s)
    {
        studio.library.setSandbox (ref, s);
        studio.toast (ref.name + " will run " + placeName (studio.library.placeOf (*studio.library.find (ref))) + " the next time it opens");
    }
    void tagMenu()
    {
        juce::PopupMenu m;
        m.addItem (1, "Every plug-in", true, tagFilter.isEmpty());
        const auto all = studio.library.allTags();
        if (all.isEmpty()) m.addItem (2, "No tags yet: right-click a plug-in to tag it", false);
        for (int k = 0; k < all.size(); ++k) m.addItem (100 + k, all[k], true, all[k] == tagFilter);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (tagButton).withDeletionCheck (*this),
                         [this, all] (int r)
                         {
                             if (r == 1) setTagFilter ({});
                             if (r >= 100) setTagFilter (all[r - 100]);
                         });
    }
    void mouseExit (const juce::MouseEvent& e) override
    {
        if (e.eventComponent == &grid) repaint (sideArea);
    }
    int filter = 0, typeFilter = -1;
    TypeBar types;
    std::vector<std::unique_ptr<juce::TextButton>> filters;
    TextBox search;
    juce::Viewport view;
    ArsenalGrid grid { studio };
    juce::TextButton addButton { "Add and play" }, replaceButton { "Swap in" }, favButton { "Favourite" }, insideButton, allowButton { "Allow again" }, scanButton { "Scan again" },
        failedButton, tagButton { "Tags" };
    juce::Rectangle<int> sideArea;
};

}

std::unique_ptr<Page> makeHomePage (Studio& s, Shell& sh)
{
    return std::make_unique<HomePage> (s, sh);
}
std::unique_ptr<Page> makeArsenalPage (Studio& s, Shell& sh)
{
    return std::make_unique<ArsenalPage> (s, sh);
}
}
