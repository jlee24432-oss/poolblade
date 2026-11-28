// The sample browser: the whole library by what things are, or folder by folder. Opens over any page.
#include "Engine/KeyEar.h"
#include "App/Pages.h"
#include "Core/Generate.h"
#include "Core/SampleCollections.h"
#include "Engine/Chop.h"
#include <mutex>
#include <thread>
#include <set>

namespace lb
{
namespace
{
class Browser final : public juce::Component, public NavClient, private juce::ListBoxModel, private juce::Timer
{
public:
    Browser (Studio& s, Shell& sh) : studio (s), shell (sh)
    {
        markNav (*this);
        setTitle ("Samples");
        setInfo (*this, "Samples: every sample on this computer. Select to hear, double-click to add, drag into the playlist, session or rack, right-click for more.");
        list.setModel (this);
        list.setRowHeight (34);
        list.addMouseListener (this, true);
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        for (auto* c : parts())
        {
            addAndMakeVisible (c);
            // the panel itself is one stop for the controller
            c->getProperties().set ("nonav", true);
        }
        for (auto* b : { &libraryTab, &folderTab })
        {
            b->setClickingTogglesState (true);
            b->setRadioGroupId (21);
        }
        libraryTab.setTooltip ("Every sample on this computer, by name, kind, tempo and key");
        folderTab.setTooltip ("Folder by folder, as on the disk");
        libraryTab.onClick = [this] { setMode (true); };
        folderTab.onClick = [this] { setMode (false); };
        up.setTooltip ("The folder above");
        up.onClick = [this] { go (folder.getParentDirectory()); };
        close.setTooltip ("Hide the samples (Ctrl+B)");
        close.onClick = [this] { shell.showBrowser (false); };
        apart.setTooltip ("The samples in a window of their own, for another screen; again puts them back");
        apart.onClick = [this]
        {
            // a moment later: this button's own window may be the one that goes
            juce::MessageManager::callAsync ([s = &shell]
                                             {
                                                 if (s->isDetached ("Browser"))
                                                     s->dockSection ("Browser");
                                                 else
                                                     s->detachSection ("Browser");
                                             });
        };
        choose.setTooltip ("Jump to a folder");
        choose.onClick = [this] { places(); };
        rescan.setTooltip ("Look for new samples now");
        rescan.onClick = [this] { studio.rescanSamples(); };
        more.setTooltip ("Tempo, key, favourites, and which folders belong to the library");
        more.onClick = [this] { moreMenu(); };
        kind.setTitle ("Kind of sample");
        kind.setTooltip ("What kind of sound");
        kind.addItem ("Every kind", 1);
        for (int k = 1; k < (int) SampleKind::count; ++k) kind.addItem (sampleKindName ((SampleKind) k), k + 2);
        kind.addItem ("Other", 2);
        kind.setSelectedId (1, juce::dontSendNotification);
        shape.setTitle ("One-shots or loops");
        shape.setTooltip ("Single hits, or loops");
        shape.addItemList ({ "Hits and loops", "One-shots", "Loops" }, 1);
        shape.setSelectedId (1, juce::dontSendNotification);
        source.setTitle ("Where from");
        source.setTooltip ("Which collection");
        for (auto* c : { &kind, &shape, &source }) c->onChange = [this] { fill(); };
        search.setTitle ("Search samples");
        search.setTextToShowWhenEmpty ("deep kick -loop bpm:120-130 key:Am", col::textSoft);
        search.setTooltip ("Every word must be there. -word leaves out, a|b is either, \"two words\" together, bpm:120-130, key:Am, kind:bass");
        keyBox.setTitle ("Goes with a key");
        keyBox.setTooltip ("Only samples that sound well in this key. The ... menu has stricter and looser");
        keyBox.addItem ("Any key", 1);
        keyBox.addItem ("In the key of the song", 2);
        for (int k = 0; k < 12; ++k)
        {
            keyBox.addItem ("In " + gen::keyName (k) + " minor", 10 + k);
            keyBox.addItem ("In " + gen::keyName (k) + " major", 30 + k);
        }
        keyBox.setSelectedId (studio.settings.getIntValue ("browserKey", 1), juce::dontSendNotification);
        keyBox.onChange = [this]
        {
            studio.settings.setValue ("browserKey", keyBox.getSelectedId());
            fill();
        };
        list.setMultipleSelectionEnabled (true);
        for (auto& p : juce::StringArray::fromLines (offFile().loadFileAsString()))
            if (p.isNotEmpty()) off.insert (p);
        for (auto& p : juce::StringArray::fromLines (studio.settings.getValue ("samplesOffFolders")))
            if (p.isNotEmpty()) offFolders.insert (p);
        for (auto& line : juce::StringArray::fromLines (keysFile().loadFileAsString()))
            if (const auto w = juce::StringArray::fromTokens (line, "\t", ""); w.size() == 3) heard[w[0]] = { juce::jlimit (-1, 11, w[1].getIntValue()), w[2] == "1" };
        search.onTextChange = [this] { fill(); };
        audition.setTooltip ("Play a sample as soon as it is selected");
        audition.setToggleState (true, juce::dontSendNotification);
        audition.setColour (juce::ToggleButton::textColourId, col::text);
        audition.setColour (juce::ToggleButton::tickColourId, col::greenLight);
        atTempo.setTooltip ("Loops are heard at the song's tempo, as they would play in it");
        atTempo.setToggleState (studio.settings.getBoolValue ("previewAtTempo", true), juce::dontSendNotification);
        atTempo.setColour (juce::ToggleButton::textColourId, col::text);
        atTempo.setColour (juce::ToggleButton::tickColourId, col::greenLight);
        atTempo.onClick = [this] { studio.settings.setValue ("previewAtTempo", atTempo.getToggleState()); };
        // collections: as many as wanted; the favourites of before are the first
        if (setsFile().existsAsFile())
            sets = SampleCollections::fromText (setsFile().loadFileAsString());
        else
            for (auto& f : juce::StringArray::fromLines (studio.settings.getValue ("favouriteSamples")))
                if (f.isNotEmpty()) sets.add (SampleCollections::kFavourites, f);
        collection.setTitle ("Collection");
        collection.setTooltip ("Only the samples in one of your collections. Right-click a sample to put it in one");
        collection.onChange = [this]
        {
            const int id = collection.getSelectedId();
            const auto names = sets.names();
            onlyIn = id >= 2 && id - 2 < (int) names.size() ? names[(size_t) id - 2] : juce::String();
            fill();
        };
        fillCollections();
        const juce::File saved (studio.settings.getValue ("browserFolder", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getFullPathName()));
        folder = saved.isDirectory() ? saved : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
        setMode (studio.settings.getBoolValue ("browserLibrary", true));
        startTimerHz (4);
    }
    ~Browser() override
    {
        stopListening();
        if (listener.joinable()) listener.join();
        takeHeard();
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 12);
        g.setFont (uiFont (13));
        g.setColour (col::textSoft);
        g.drawFittedText (status(), statusArea, juce::Justification::centredLeft, 1, 0.8f);
        if (library && rows.empty() && ! studio.samples.isScanning())
        {
            g.setFont (uiFont (15));
            g.drawFittedText (studio.samples.get()->samples.empty() ? "No samples have been found yet. Add a folder with the ... button."
                                                                    : "Nothing fits. Try fewer words, or every kind.",
                              list.getBounds().reduced (16), juce::Justification::centred, 4);
        }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 8);
        auto top = r.removeFromTop (30);
        close.setBounds (top.removeFromRight (58).reduced (1));
        apart.setBounds (top.removeFromRight (72).reduced (1));
        libraryTab.setBounds (top.removeFromLeft (top.getWidth() / 2).reduced (1));
        folderTab.setBounds (top.reduced (1));
        auto row = r.removeFromTop (34);
        if (library)
        {
            more.setBounds (row.removeFromRight (38).reduced (1));
            rescan.setBounds (row.removeFromRight (64).reduced (1));
            search.setBounds (row.reduced (2));
            row = r.removeFromTop (34);
            kind.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (2));
            shape.setBounds (row.reduced (2));
            row = r.removeFromTop (34);
            source.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (2));
            keyBox.setBounds (row.reduced (2));
            collection.setBounds (r.removeFromTop (34).reduced (2));
        }
        else
        {
            up.setBounds (row.removeFromLeft (50).reduced (1));
            choose.setBounds (row.removeFromLeft (80).reduced (1));
            search.setBounds (row.reduced (2));
        }
        statusArea = r.removeFromTop (20).reduced (4, 0);
        auto bottom = r.removeFromBottom (26);
        audition.setBounds (bottom.removeFromLeft (bottom.getWidth() / 2));
        atTempo.setBounds (bottom);
        list.setBounds (r);
    }
    bool navAction (NavAction a) override
    {
        const int n = getNumRows();
        const int i = list.getSelectedRow();
        switch (a)
        {
            case NavAction::up:
                if (i > 0) list.selectRow (i - 1);
                return true;
            case NavAction::down:
                if (i + 1 < n) list.selectRow (i + 1);
                return true;
            case NavAction::left:
            case NavAction::right:
                if (library)
                {
                    // round the kinds
                    const int count = (int) SampleKind::count;
                    const int at = kind.getSelectedItemIndex();
                    kind.setSelectedItemIndex ((at + (a == NavAction::right ? 1 : count)) % (count + 1));
                }
                return library;
            case NavAction::accept:
                if (i >= 0 && i < n) act (i);
                return true;
            case NavAction::alt:
                if (i >= 0 && i < n && ! isFolder (i)) studio.addSampler (fileAt (i));
                return true;
            case NavAction::menu:
                if (library)
                    setMode (false);
                else if (folder.getParentDirectory() == folder)
                    setMode (true);
                else
                    go (folder.getParentDirectory());
                return true;
            case NavAction::back: shell.showBrowser (false); return true;
            default: return false;
        }
    }
    juce::String navHint() const override
    {
        return library ? "A Add to lane   X New sampler   Left/Right Kind   Y Folders   B Close" : "A Open / add to lane   X New sampler   Y Up a folder   B Close";
    }

private:
    std::vector<juce::Component*> parts() { return { &list, &libraryTab, &folderTab, &up, &close, &apart, &choose, &rescan, &more, &kind, &shape, &source, &keyBox, &search, &audition, &atTempo, &collection }; }
    juce::String status() const
    {
        if (! library) return folder.getFullPathName();
        const auto all = studio.samples.get();
        juce::String t;
        if (studio.samples.isScanning()) t << "Looking for samples, " << juce::String (studio.samples.found()) << " so far. ";
        t << juce::String ((int) rows.size()) << (rows.size() == all->samples.size() ? " samples" : " of " + juce::String ((int) all->samples.size()));
        if (query.nearBpm > 0) t << ", near " << juce::String (query.nearBpm, 0) << " BPM";
        if (query.key >= 0)
        {
            Sample k;
            k.key = query.key;
            t << ", in " << k.keyName();
        }
        if (onlyIn.isNotEmpty()) t << ", in " << onlyIn;
        if (onlyOff)
            t << ", switched off";
        else if (! off.empty())
            t << ". " << juce::String ((int) off.size()) << " switched off";
        if (listening) t << ". Listening for keys, " << juce::String (leftToHear.load()) << " to go";
        if (all->locked > 0) t << ". " << juce::String (all->locked) << " more are locked to Live";
        return t;
    }
    void timerCallback() override
    {
        if (const auto& p = studio.doc.get(); keyBox.getSelectedId() == 2 && songKey != p.key * 2 + (p.minor ? 1 : 0)) fill();
        if (studio.samples.generation() != seen && library)
        {
            fillSources();
            fill();
        }
        if (listening || ! newlyHeard.empty())
        {
            takeHeard();
            repaint (statusArea);
        }
        if (studio.samples.isScanning() || wasScanning) repaint (statusArea);
        wasScanning = studio.samples.isScanning();
    }
    void setMode (bool lib)
    {
        library = lib;
        studio.settings.setValue ("browserLibrary", lib);
        (lib ? libraryTab : folderTab).setToggleState (true, juce::dontSendNotification);
        for (auto* c : std::initializer_list<juce::Component*> { &rescan, &more, &kind, &shape, &source, &keyBox, &collection }) c->setVisible (lib);
        for (auto* c : std::initializer_list<juce::Component*> { &up, &choose }) c->setVisible (! lib);
        search.setText ({}, juce::dontSendNotification);
        if (lib) fillSources();
        resized();
        fill();
    }
    void fillSources()
    {
        const auto was = source.getText();
        source.clear (juce::dontSendNotification);
        source.addItem ("Everywhere", 1);
        int i = 2;
        for (auto& f : studio.samples.get()->folders) source.addItem (f.name, i++);
        source.setSelectedId (1, juce::dontSendNotification);
        for (int k = 0; k < source.getNumItems(); ++k)
            if (source.getItemText (k) == was) source.setSelectedItemIndex (k, juce::dontSendNotification);
    }
    juce::File fileAt (int row) const
    {
        if (library) return juce::File::createFileWithoutCheckingPath (held->samples[(size_t) rows[(size_t) row]].path);
        return items[(size_t) row];
    }
    bool isFolder (int row) const { return ! library && items[(size_t) row].isDirectory(); }
    void act (int row)
    {
        if (isFolder (row))
            go (items[(size_t) row]);
        else
            addToLane (fileAt (row));
    }
    void addToLane (const juce::File& f)
    {
        const auto* l = studio.doc.get().lane (studio.lane);
        if (l == nullptr && ! studio.doc.get().lanes.empty()) l = &studio.doc.get().lanes.front();
        if (l == nullptr) return;
        const Id lane = l->id;
        const auto name = l->name;
        Tick end = 0;
        for (auto& c : l->clips) end = std::max (end, c.start + c.length);
        studio.addAudioClip (lane, end, f);
        studio.toast (f.getFileName() + " added to " + name);
    }
    void go (const juce::File& f)
    {
        if (! f.isDirectory()) return;
        folder = f;
        search.setText ({}, juce::dontSendNotification);
        studio.settings.setValue ("browserFolder", f.getFullPathName());
        fill();
        list.selectRow (0, false, true);
        repaint();
    }
    void fill()
    {
        // silent while it changes: only choosing plays
        filling = true;
        if (library)
        {
            seen = studio.samples.generation();
            held = studio.samples.get();
            query.words = search.getText();
            query.kind = kind.getSelectedId() - 2;
            if (query.kind < 0) query.kind = -1;
            query.shape = std::max (0, shape.getSelectedItemIndex());
            query.source = source.getSelectedId() - 2;
            if (query.source < 0) query.source = -1;
            query.only = onlyIn.isNotEmpty() ? sets.members (onlyIn) : nullptr;
            if (onlyIn.isNotEmpty() && query.only == nullptr) query.only = &none;
            query.off = &off;
            query.onlyOff = onlyOff;
            query.heard = &heard;
            query.offSources.clear();
            for (int i = 0; i < (int) held->folders.size(); ++i)
                if (offFolders.contains (held->folders[(size_t) i].folder.getFullPathName())) query.offSources.insert (i);
            const int k = keyBox.getSelectedId();
            query.fitKey = k >= 30 ? k - 30 : k >= 10 ? k - 10 : k == 2 ? studio.doc.get().key : -1;
            songKey = k == 2 ? studio.doc.get().key * 2 + (studio.doc.get().minor ? 1 : 0) : -9;
            query.fitMinor = k == 2 ? studio.doc.get().minor : k >= 10 && k < 30;
            rows = SampleIndex::find (*held, query);
        }
        else
        {
            items.clear();
            const auto words = search.getText().toLowerCase();
            const auto fits = [&] (const juce::File& f) { return words.isEmpty() || f.getFileName().toLowerCase().contains (words); };
            const auto sorted = [] (auto& a, auto& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; };
            for (auto& f : folder.findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, false))
                if (fits (f)) items.push_back (f);
            std::sort (items.begin(), items.end(), sorted);
            std::vector<juce::File> audio;
            for (auto& f : folder.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false, studio.engine.assets.wildcard()))
                if (fits (f)) audio.push_back (f);
            std::sort (audio.begin(), audio.end(), sorted);
            items.insert (items.end(), audio.begin(), audio.end());
        }
        list.updateContent();
        if (library) list.deselectAllRows();
        list.repaint();
        filling = false;
        repaint();
    }
    int getNumRows() override { return library ? (int) rows.size() : (int) items.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override
    {
        if (row >= getNumRows()) return;
        if (sel) drawGloss (g, juce::Rectangle<int> (w, h).toFloat().reduced (1), 6, col::green);
        if (! library)
        {
            const auto& f = items[(size_t) row];
            const bool dir = f.isDirectory();
            drawIcon (g, dir ? Icon::folder : Icon::wave, { 6, 8, 18, 18 }, sel ? col::white : dir ? col::warn : col::greenLight);
            g.setColour (col::text);
            g.setFont (uiFont (14));
            g.drawFittedText (dir ? f.getFileName() : f.getFileNameWithoutExtension(), 30, 0, w - 34, h, juce::Justification::centredLeft, 1, 0.8f);
            return;
        }
        const auto& s = held->samples[(size_t) rows[(size_t) row]];
        const bool star = sets.contains (SampleCollections::kFavourites, s.path);
        drawIcon (g, star ? Icon::star : s.loop ? Icon::loop : Icon::wave, { 6, 8, 18, 18 }, sel ? col::white : star ? col::warn : col::greenLight);
        g.setColour (col::text);
        g.setFont (uiFont (14));
        // in use or not: a tick to click
        const auto box = tickBox (w, h);
        g.setColour (sel ? col::white : col::silverDark);
        g.drawRect (box.toFloat(), 1.3f);
        if (! off.contains (s.path))
        {
            g.setColour (sel ? col::white : col::greenLight);
            g.fillRect (box.reduced (4));
        }
        w -= 24;
        g.setColour (off.contains (s.path) ? col::textSoft : col::text);
        g.drawFittedText (s.name, 30, 1, w - 34, h / 2 + 2, juce::Justification::centredLeft, 1, 0.75f);
        juce::String words = sampleKindName (s.kind);
        if (s.bpm > 0) words << "  " << juce::String (s.bpm, 0) << " BPM";
        if (s.key >= 0)
            words << "  " << s.keyName();
        else if (auto it = heard.find (s.path); it != heard.end() && it->second.first >= 0)
        {
            Sample k;
            k.key = it->second.first;
            k.minor = it->second.second;
            words << "  ~" << k.keyName();
        }
        if (s.source < held->folders.size()) words << "  " << held->folders[s.source].name;
        if (s.cloud) words << "  (in the cloud)";
        g.setColour (sel ? col::white : col::textSoft);
        g.setFont (uiFont (11));
        g.drawFittedText (words, 30, h / 2, w - 34, h / 2 - 1, juce::Justification::centredLeft, 1, 0.8f);
    }
    juce::String getTooltipForRow (int row) override { return row >= 0 && row < getNumRows() ? fileAt (row).getFullPathName() : juce::String(); }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override
    {
        if (row >= 0 && row < getNumRows()) act (row);
    }
    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (row < 0 || row >= getNumRows() || isFolder (row)) return;
        if (library && ! e.mods.isPopupMenu() && tickBox (e.eventComponent->getWidth(), list.getRowHeight()).expanded (5).contains (e.getPosition()))
            setOff ({ fileAt (row).getFullPathName() }, ! off.contains (fileAt (row).getFullPathName()));
        else if (e.mods.isPopupMenu())
            rowMenu (row);
    }
    void selectedRowsChanged (int row) override
    {
        if (filling || ! audition.getToggleState() || row < 0 || row >= getNumRows() || isFolder (row) || ! isShowing()) return;
        // one that is in the cloud would be downloaded: only when it is really used
        if (library && held->samples[(size_t) rows[(size_t) row]].cloud) return;
        // a loop with a known tempo is heard at the song's, when At song tempo is on
        const double own = library && atTempo.getToggleState() ? (double) held->samples[(size_t) rows[(size_t) row]].bpm : 0.0;
        studio.preview (fileAt (row), own);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 8 || e.mods.isRightButtonDown()) return;
        const auto at = e.getEventRelativeTo (&list).getMouseDownPosition();
        if (! list.getLocalBounds().contains (at) || at.x > list.getWidth() - (list.getVerticalScrollBar().isVisible() ? list.getVerticalScrollBar().getWidth() : 0)) return;
        const int r = list.getRowContainingPosition (at.x, at.y);
        if (r >= 0 && r < getNumRows() && ! isFolder (r)) startDrag (studio, *this, "file:" + fileAt (r).getFullPathName());
    }
    void rowMenu (int row)
    {
        const auto f = fileAt (row);
        const auto path = f.getFullPathName();
        const auto* c = studio.selectedChannel();
        const bool sampler = c != nullptr && c->inst.kind == DeviceKind::sampler;
        juce::PopupMenu m;
        m.addItem (1, "Add to the playlist");
        m.addItem (2, "New sampler in the rack");
        m.addItem (3, sampler ? "Put it in " + c->name : juce::String ("Put it in the selected sampler"), sampler);
        m.addItem (4, sets.contains (SampleCollections::kFavourites, path) ? "Not a favourite any more" : "Favourite");
        {
            // in any number of collections
            juce::PopupMenu in;
            const auto names = sets.names();
            for (int i = 0; i < (int) names.size() && i < 500; ++i) in.addItem (300 + i, names[(size_t) i], true, sets.contains (names[(size_t) i], path));
            in.addSeparator();
            in.addItem (299, "New collection...");
            m.addSubMenu ("Collections", in);
        }
        const auto chosen = chosenPaths();
        const bool isOff = off.contains (path);
        if (library)
        {
            m.addItem (7, chosen.size() > 1 ? (isOff ? "Switch on these " : "Switch off these ") + juce::String (chosen.size())
                          : isOff           ? juce::String ("Switch on")
                                            : juce::String ("Switch off"));
            m.addItem (8, (isOff ? "Switch on all " : "Switch off all ") + juce::String ((int) rows.size()) + " that are shown");
        }
        addSendTo (m, studio);
        m.addItem (5, "Show it in Explorer");
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                         [safe = juce::Component::SafePointer<Browser> (this), f, path, chosen, isOff, ch = sampler ? c->id : Id (0)] (int r)
                         {
                             if (safe == nullptr) return;
                             auto& s = safe->studio;
                             if (sendTo (s, safe->shell, f, r)) return;
                             if (r == 1) safe->addToLane (f);
                             if (r == 2) s.addSampler (f);
                             if (r == 3)
                                 s.doc.edit ("Choose sample",
                                             [&] (Project& p)
                                             {
                                                 if (auto* q = p.channel (ch)) q->inst.sample = path;
                                             });
                             if (r == 4) safe->toggleIn (SampleCollections::kFavourites, path);
                             if (r >= 300 && r < 800)
                                 if (const auto names = safe->sets.names(); r - 300 < (int) names.size()) safe->toggleIn (names[(size_t) r - 300], path);
                             if (r == 299)
                                 safe->shell.askText ("Name of the new collection", {},
                                                      [safe, path] (juce::String n)
                                                      {
                                                          if (safe == nullptr || n.trim().isEmpty()) return;
                                                          safe->toggleIn (n.trim(), path);
                                                      });
                             if (r == 7) safe->setOff (chosen.isEmpty() ? juce::StringArray (path) : chosen, ! isOff);
                             if (r == 8) safe->setAllShownOff (! isOff);
                             if (r == 5) f.revealToUser();
                             if (r == 6)
                             {
                                 s.workFile = path;
                                 safe->shell.showPage ("Sampler");
                             }
                         });
    }
    juce::File offFile() const { return studio.dataFolder.getChildFile ("samples-off.txt"); }
    int songKey = -9;
    juce::File keysFile() const { return studio.dataFolder.getChildFile ("sample-keys.txt"); }
    static juce::Rectangle<int> tickBox (int w, int h) { return { w - 24, (h - 15) / 2, 15, 15 }; }
    juce::StringArray chosenPaths() const
    {
        juce::StringArray a;
        const auto s = list.getSelectedRows();
        for (int i = 0; i < s.size(); ++i)
            if (s[i] >= 0 && s[i] < (int) rows.size() && library) a.add (fileAt (s[i]).getFullPathName());
        return a;
    }
    void setOff (const juce::StringArray& paths, bool isOff)
    {
        for (auto& p : paths)
            if (isOff)
                off.insert (p);
            else
                off.erase (p);
        juce::StringArray a;
        for (auto& p : off) a.add (p);
        offFile().getParentDirectory().createDirectory();
        offFile().replaceWithText (a.joinIntoString ("\n"));
        if (paths.size() > 1 && ! onlyOff) studio.toast (juce::String (paths.size()) + (isOff ? " samples are switched off" : " samples are on again"));
        // one that was just clicked stays where it is, so that the click can be taken back
        if (paths.size() > 1)
            fill();
        else
            list.repaint();
        repaint (statusArea);
    }
    void setAllShownOff (bool isOff)
    {
        juce::StringArray a;
        for (int i = 0; i < (int) rows.size(); ++i) a.add (fileAt (i).getFullPathName());
        shell.confirm ((isOff ? "Leave these " : "Use these ") + juce::String (a.size()) + " samples" + (isOff ? " out of every search? The files stay as they are." : " again?"),
                       isOff ? "Switch off" : "Switch on",
                       [safe = juce::Component::SafePointer<Browser> (this), a, isOff]
                       {
                           if (safe != nullptr) safe->setOff (a, isOff);
                       });
    }
    // keys that names do not say, found by listening; in the background, and kept
    void listenForKeys()
    {
        stopListening();
        if (listener.joinable()) listener.join();
        std::vector<juce::String> todo;
        for (int r : rows)
        {
            const auto& s = held->samples[(size_t) r];
            const bool tonal = s.kind == SampleKind::other || (s.kind >= SampleKind::bass && s.kind <= SampleKind::vocal);
            if (s.key < 0 && tonal && ! s.cloud && ! heard.contains (s.path)) todo.push_back (s.path);
        }
        if (todo.empty())
        {
            studio.toast ("Every one of these that could have a key is known already");
            return;
        }
        leftToHear = (int) todo.size();
        quitListening = false;
        listening = true;
        listener = std::thread (
            [this, todo]
            {
                juce::AudioFormatManager fm;
                fm.registerBasicFormats();
                for (auto& p : todo)
                {
                    if (quitListening) break;
                    std::pair<int, bool> k { -1, false };
                    if (const auto a = AssetPool::decode (fm, juce::File::createFileWithoutCheckingPath (p), 24000, 24000 * 60); a != nullptr && ! a->stream)
                    {
                        if (a->seconds() > 8)
                        {
                            if (const auto h = hearKey (*a); h.key >= 0 && h.sure > 0.4f) k = { h.key, h.minor };
                        }
                        else if (const auto g = guessKey (*a, 0, std::min (20.0, a->seconds())); g.key >= 0 && g.sure > 0)
                            k = { g.key, g.minor };
                    }
                    {
                        const std::lock_guard l (heardLock);
                        newlyHeard.push_back ({ p, k });
                    }
                    --leftToHear;
                }
                listening = false;
            });
    }
    void stopListening() { quitListening = true; }
    void takeHeard()
    {
        std::vector<std::pair<juce::String, std::pair<int, bool>>> got;
        {
            const std::lock_guard l (heardLock);
            got.swap (newlyHeard);
        }
        if (got.empty()) return;
        juce::String text;
        for (auto& [p, k] : got)
        {
            heard[p] = k;
            text << p << "\t" << k.first << "\t" << (k.second ? "1" : "0") << "\n";
        }
        keysFile().getParentDirectory().createDirectory();
        keysFile().appendText (text);
        if (query.fitKey >= 0) fill();
        list.repaint();
    }
public:
    // a sample into a collection or out of it, kept at once
    void toggleIn (const juce::String& name, const juce::String& path)
    {
        const bool in = sets.toggle (name, path);
        saveSets();
        studio.toast (juce::File (path).getFileNameWithoutExtension() + (in ? " is in " : " is out of ") + name);
        fillCollections();
        onlyIn.isNotEmpty() ? fill() : list.repaint();
    }
    SampleCollections sets;
    juce::ComboBox collection;

private:
    juce::String onlyIn;
    const std::set<juce::String> none;
    juce::File setsFile() const { return studio.dataFolder.getChildFile ("sample-collections.txt"); }
    void saveSets()
    {
        setsFile().getParentDirectory().createDirectory();
        setsFile().replaceWithText (sets.toText());
    }
    // the Collection box: every sample, or one collection
    void fillCollections()
    {
        const auto names = sets.names();
        collection.clear (juce::dontSendNotification);
        collection.addItem ("Every collection", 1);
        for (int i = 0; i < (int) names.size(); ++i) collection.addItem ("Only " + names[(size_t) i], i + 2);
        int at = 1;
        for (int i = 0; i < (int) names.size(); ++i)
            if (names[(size_t) i] == onlyIn) at = i + 2;
        if (at == 1) onlyIn = {};
        collection.setSelectedId (at, juce::dontSendNotification);
    }
    void places()
    {
        juce::PopupMenu m;
        using F = juce::File;
        std::vector<std::pair<juce::String, F>> all { { "Music", F::getSpecialLocation (F::userMusicDirectory) },
                                                      { "Documents", F::getSpecialLocation (F::userDocumentsDirectory) },
                                                      { "Desktop", F::getSpecialLocation (F::userDesktopDirectory) },
                                                      { "Downloads", F::getSpecialLocation (F::userHomeDirectory).getChildFile ("Downloads") },
                                                      { "This song", studio.projectFolder() } };
        juce::Array<F> roots;
        F::findFileSystemRoots (roots);
        for (auto& f : roots) all.push_back ({ f.getFullPathName(), f });
        int i = 1;
        for (auto& [n, f] : all) m.addItem (i++, n, f.isDirectory());
        juce::PopupMenu lib;
        for (auto& f : studio.samples.get()->folders)
        {
            all.push_back ({ f.name, f.folder });
            lib.addItem (i++, f.name, f.folder.isDirectory());
        }
        m.addSubMenu ("Sample collections", lib, lib.getNumItems() > 0);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (choose),
                         [safe = juce::Component::SafePointer<Browser> (this), all] (int r)
                         {
                             if (safe != nullptr && r > 0) safe->go (all[(size_t) r - 1].second);
                         });
    }
    void moreMenu()
    {
        juce::PopupMenu m, keys, folders, renames, removes;
        {
            const auto names = sets.names();
            for (int i = 0; i < (int) names.size() && i < 900; ++i)
            {
                renames.addItem (2000 + i, names[(size_t) i] + "...");
                removes.addItem (3000 + i, names[(size_t) i] + " (the samples stay)");
            }
            m.addItem (1999, "New collection...");
            m.addSubMenu ("Rename a collection", renames, ! names.empty());
            m.addSubMenu ("Delete a collection", removes, ! names.empty());
            m.addSeparator();
        }
        m.addItem (2, "Only loops near the song's tempo", true, query.nearBpm > 0);
        m.addItem (10, "Only switched-off samples", true, onlyOff);
        m.addItem (11, "Switch everything on again", ! off.empty() || ! offFolders.empty());
        m.addSeparator();
        m.addItem (12, "In key: only exactly that key", true, query.sameKey);
        m.addItem (13, "In key: also sounds without a key (drums)", true, query.keyless);
        m.addItem (14, listening ? "Stop listening for keys" : "Listen for the keys of these " + juce::String ((int) rows.size()) + " samples");
        m.addSeparator();
        juce::PopupMenu use;
        {
            int n = 1000;
            for (auto& f : studio.samples.get()->folders) use.addItem (n++, f.name + "   " + f.folder.getFullPathName(), true, ! offFolders.contains (f.folder.getFullPathName()));
        }
        m.addSubMenu ("Folders in use", use, ! studio.samples.get()->folders.empty());
        keys.addItem (50, "Any", true, query.key < 0);
        for (int k = 0; k < 12; ++k)
        {
            Sample x;
            x.key = k;
            keys.addItem (51 + k, x.keyName(), true, query.key == k);
        }
        m.addSubMenu ("Key", keys);
        m.addSeparator();
        m.addItem (3, "Add a folder to the library...");
        const auto list_ = studio.samples.get()->folders;
        int i = 100;
        for (auto& f : list_) folders.addItem (i++, f.name + "   " + f.folder.getFullPathName());
        m.addSubMenu ("Leave a folder out", folders, ! list_.empty());
        m.addItem (4, "Put left-out folders back", ! studio.leftOutSampleFolders().isEmpty());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (more),
                         [safe = juce::Component::SafePointer<Browser> (this), list_] (int r)
                         {
                             if (safe == nullptr || r == 0) return;
                             auto& b = *safe;
                             if (r >= 1999 && r < 4000)
                             {
                                 b.collectionChoice (r);
                                 return;
                             }
                             if (r == 2) b.query.nearBpm = b.query.nearBpm > 0 ? 0 : (float) b.studio.doc.get().bpm;
                             if (r >= 50 && r < 70) b.query.key = r - 51;
                             if (r == 3) b.addFolder();
                             if (r == 4) b.studio.setLeftOutSampleFolders ({});
                             if (r == 10) b.onlyOff = ! b.onlyOff;
                             if (r == 11)
                             {
                                 b.offFolders.clear();
                                 b.studio.settings.setValue ("samplesOffFolders", juce::String());
                                 b.off.clear();
                                 b.offFile().deleteFile();
                                 b.onlyOff = false;
                             }
                             if (r == 12) b.query.sameKey = ! b.query.sameKey;
                             if (r == 13) b.query.keyless = ! b.query.keyless;
                             if (r == 14)
                             {
                                 if (b.listening)
                                     b.stopListening();
                                 else
                                     b.listenForKeys();
                             }
                             if (r >= 1000 && r - 1000 < (int) list_.size())
                             {
                                 const auto path = list_[(size_t) r - 1000].folder.getFullPathName();
                                 if (! b.offFolders.erase (path)) b.offFolders.insert (path);
                                 juce::StringArray a;
                                 for (auto& p : b.offFolders) a.add (p);
                                 b.studio.settings.setValue ("samplesOffFolders", a.joinIntoString ("\n"));
                             }
                             if (r >= 100 && r < 1000)
                             {
                                 auto out = b.studio.leftOutSampleFolders();
                                 out.addIfNotAlreadyThere (list_[(size_t) r - 100].folder.getFullPathName());
                                 b.studio.setLeftOutSampleFolders (out);
                             }
                             b.fill();
                         });
    }
    // 1999 a new one, 2000+ rename, 3000+ delete
    void collectionChoice (int r)
    {
        const auto names = sets.names();
        const auto done = [safe = juce::Component::SafePointer<Browser> (this)]
        {
            if (safe == nullptr) return;
            safe->saveSets();
            safe->fillCollections();
            safe->fill();
        };
        if (r == 1999)
            shell.askText ("Name of the new collection", {},
                           [this, done] (juce::String n)
                           {
                               if (! sets.make (n)) studio.toast ("A collection needs a name of its own", true);
                               done();
                           });
        if (r >= 2000 && r < 3000 && r - 2000 < (int) names.size())
        {
            const auto was = names[(size_t) r - 2000];
            shell.askText ("New name for " + was, was,
                           [this, done, was] (juce::String n)
                           {
                               if (sets.rename (was, n) && onlyIn == was) onlyIn = n.trim();
                               done();
                           });
        }
        if (r >= 3000 && r - 3000 < (int) names.size())
        {
            const auto was = names[(size_t) r - 3000];
            shell.confirm ("Delete the collection " + was + "? The samples in it stay where they are.", "Delete",
                           [this, done, was]
                           {
                               sets.remove (was);
                               done();
                           });
        }
    }
    void addFolder()
    {
        chooser = std::make_unique<juce::FileChooser> ("A folder with samples");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [safe = juce::Component::SafePointer<Browser> (this)] (const juce::FileChooser& c)
                              {
                                  if (safe != nullptr && c.getResult() != juce::File()) safe->studio.addSampleFolder (c.getResult());
                              });
    }
    Studio& studio;
    Shell& shell;
    bool library = true, filling = false, wasScanning = false;
    int seen = -1;
    SampleIndex::Ptr held = std::make_shared<SampleIndex::Contents>();
    SampleIndex::Query query;
    std::vector<int> rows;
    std::set<juce::String> off, offFolders;
    std::map<juce::String, std::pair<int, bool>> heard;
    std::vector<std::pair<juce::String, std::pair<int, bool>>> newlyHeard;
    std::mutex heardLock;
    std::thread listener;
    std::atomic<bool> quitListening { false }, listening { false };
    std::atomic<int> leftToHear { 0 };
    bool onlyOff = false;
    juce::File folder;
    std::vector<juce::File> items;
    juce::Rectangle<int> statusArea;
    juce::ListBox list;
    juce::TextButton libraryTab { "Library" }, folderTab { "Folders" }, up { "Up" }, close { "Close" }, apart { "Window" }, choose { "Places" }, rescan { "Rescan" }, more { "..." };
    juce::ComboBox kind, shape, source, keyBox;
    TextBox search;
    juce::ToggleButton audition { "Play when selected" }, atTempo { "At song tempo" };
    std::unique_ptr<juce::FileChooser> chooser;
};
}

std::unique_ptr<juce::Component> makeBrowser (Studio& s, Shell& sh)
{
    return std::make_unique<Browser> (s, sh);
}
}
