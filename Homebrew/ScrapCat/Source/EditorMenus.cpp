// Right-click menus and pickers.
#include "Editor.h"
using namespace juce;
using namespace skin;

PopupMenu::Options ScrapCatEditor::menuOptions()
{
    return PopupMenu::Options().withTargetComponent (this).withMousePosition();
}

void ScrapCatEditor::addLearnItems (PopupMenu& m, int target)
{
    const auto label = proc.midi.label (target, proc.on (pKeyPads), proc.ival (pPadTarget) == 1);
    m.addItem (1, "MIDI learn" + (label.isNotEmpty() ? "  (now " + label + ")" : String()));
    m.addItem (2, "Forget mapping", label.isNotEmpty());
}

void ScrapCatEditor::learnPicked (int result, int target)
{
    if (result == 1)
    {
        mapMode = true;
        proc.midi.learning = target;
    }
    else if (result == 2)
        proc.midi.forget (target);
}

void ScrapCatEditor::learnMenu (int target)
{
    PopupMenu m;
    m.addSectionHeader (targetName (target));
    addLearnItems (m, target);
    Component::SafePointer<ScrapCatEditor> safe (this);
    m.showMenuAsync (menuOptions(),
                     [safe, target] (int r)
                     {
                         if (safe != nullptr) safe->learnPicked (r, target);
                     });
}

void ScrapCatEditor::mapMenu()
{
    PopupMenu m;
    m.addItem (1, "Map mode (click a control, then move your controller)");
    m.addSeparator();
    m.addItem (2, "Load MiniLab 3 preset");
    m.addItem (3, "Load my saved default");
    m.addItem (4, "Save current map as my default");
    m.addItem (5, "Clear all mappings");
    Component::SafePointer<ScrapCatEditor> safe (this);
    m.showMenuAsync (menuOptions(),
                     [safe] (int r)
                     {
                         if (safe == nullptr) return;
                         auto& midi = safe->proc.midi;
                         if (r == 1)
                             safe->mapMode = true;
                         else if (r == 2)
                             midi.loadMiniLab();
                         else if (r == 3)
                             midi.loadDefault();
                         else if (r == 4)
                             midi.saveDefault();
                         else if (r == 5)
                             midi.clear();
                     });
}

void ScrapCatEditor::listMenu (int param)
{
    auto* choice = dynamic_cast<AudioParameterChoice*> (proc.par[param]);
    if (choice == nullptr) return;
    PopupMenu m;
    const int n = choice->choices.size();
    for (int i = 0; i < n; ++i)
    {
        if (param == pSound && i == 8) m.addSeparator();
        m.addItem (i + 1, choice->choices[i], true, i == choice->getIndex());
    }
    Component::SafePointer<ScrapCatEditor> safe (this);
    m.showMenuAsync (menuOptions(),
                     [safe, param, n] (int r)
                     {
                         if (safe != nullptr && r > 0) safe->proc.setNorm (param, (float) (r - 1) / (float) (n - 1));
                     });
}

void ScrapCatEditor::deckMenu()
{
    PopupMenu m;
    m.addSectionHeader ("Replace all 16 pads with...");
    for (int i = 0; i < kNumDecks; ++i) m.addItem (i + 1, kDeckNames[i]);
    Component::SafePointer<ScrapCatEditor> safe (this);
    m.showMenuAsync (menuOptions(),
                     [safe] (int r)
                     {
                         if (safe != nullptr && r > 0) safe->proc.deal (r - 1);
                     });
}

void ScrapCatEditor::padMenu (int pad)
{
    static constexpr int kChordBase = 100, kInversionBase = 600;
    const auto current = proc.bank.padChord (pad);
    PopupMenu m, roots, inversions;
    m.addSectionHeader ("Pad " + String (pad + 1) + ":  " + proc.chordName (current));
    for (int r = 0; r < 12; ++r)
    {
        PopupMenu types;
        bool any = false;
        for (int t = 0; t < kNumTypes; ++t)
        {
            const Chord c { r, t, current.inversion };
            const bool in = proc.inKey (c), ticked = r == current.root && t == current.type;
            any |= in;
            if (in)
                types.addColouredItem (kChordBase + r * 32 + t, proc.chordName (c), screenGreen, true, ticked);      // green = fits the key and scale
            else
                types.addItem (kChordBase + r * 32 + t, proc.chordName (c), true, ticked);
        }
        roots.addSubMenu (proc.chordName ({ r, 0, 0 }) + (any ? "" : "   (out of key)"), types, true, nullptr, r == current.root);
    }
    static const char* const names[3] = { "Root position", "1st inversion", "2nd inversion" };
    for (int i = 0; i < 3; ++i) inversions.addItem (kInversionBase + i, names[i], true, current.inversion == i);
    m.addSubMenu ("Choose chord", roots);
    m.addSubMenu ("Inversion", inversions);
    m.addSeparator();
    addLearnItems (m, tPad0 + pad);
    Component::SafePointer<ScrapCatEditor> safe (this);
    m.showMenuAsync (menuOptions(),
                     [safe, pad, current] (int r)
                     {
                         if (safe == nullptr) return;
                         if (r >= kInversionBase)
                             safe->proc.setPadChord (pad, { current.root, current.type, r - kInversionBase });
                         else if (r >= kChordBase)
                             safe->proc.setPadChord (pad, { (r - kChordBase) / 32, (r - kChordBase) % 32, current.inversion });
                         else
                             safe->learnPicked (r, tPad0 + pad);
                     });
}

void ScrapCatEditor::samplePadMenu (int pad)
{
    proc.selSample = pad;
    const auto& s = proc.bank.samples[(size_t) pad];
    PopupMenu m;
    m.addSectionHeader ("Sample pad " + String (pad + 1) + (s.beats > 0 ? ":  " + String (s.label) : String()));
    m.addItem (10, "Next sample", s.beats > 0 && proc.currentSong() != nullptr);
    m.addItem (11, "Loop", s.beats > 0, proc.bank.sampleLoop[pad]);
    m.addSeparator();
    addLearnItems (m, tSample0 + pad);
    Component::SafePointer<ScrapCatEditor> safe (this);
    m.showMenuAsync (menuOptions(),
                     [safe, pad] (int r)
                     {
                         if (safe == nullptr) return;
                         auto& p = safe->proc;
                         if (r == 10)
                             p.nextSample (pad);
                         else if (r == 11)
                         {
                             p.bank.pushUndo();
                             p.bank.sampleLoop[pad] = ! p.bank.sampleLoop[pad];
                         }
                         else
                             safe->learnPicked (r, tSample0 + pad);
                     });
}

void ScrapCatEditor::patternMenu (int i)
{
    PopupMenu m;
    m.addSectionHeader ("Pattern " + String (i + 1));
    m.addItem (10, "Add to chain", proc.bank.chainLength < kChain);
    m.addItem (11, "Copy");
    m.addItem (12, "Paste here", proc.bank.canPaste());
    m.addItem (13, "Clear", proc.bank.used (i) || ! proc.bank.rackState (i).neutral());
    m.addSeparator();
    addLearnItems (m, tPat0 + i);
    Component::SafePointer<ScrapCatEditor> safe (this);
    m.showMenuAsync (menuOptions(),
                     [safe, i] (int r)
                     {
                         if (safe == nullptr) return;
                         auto& b = safe->proc.bank;
                         if (r == 10)
                             b.chainAdd (i);
                         else if (r == 11)
                             b.copyPattern (i);
                         else if (r == 12)
                             b.pastePattern (i);
                         else if (r == 13)
                             b.clearPattern (i);
                         else
                             safe->learnPicked (r, tPat0 + i);
                     });
}

void ScrapCatEditor::blockMenu (int i)
{
    PopupMenu m, repeats;
    m.addSectionHeader ("Block " + String (i + 1) + ":  pattern " + String (proc.bank.chainPattern[i] + 1));
    for (int k = 1; k <= 8; ++k) repeats.addItem (100 + k, String (k) + (k == 1 ? " time" : " times"), true, proc.bank.chainRepeat[i] == k);
    m.addSubMenu ("Play it", repeats);
    m.addItem (10, "Move left", i > 0);
    m.addItem (11, "Move right", i + 1 < proc.bank.chainLength);
    m.addItem (12, "Show this pattern");
    m.addSeparator();
    m.addItem (13, "Remove from chain");
    Component::SafePointer<ScrapCatEditor> safe (this);
    m.showMenuAsync (menuOptions(),
                     [safe, i] (int r)
                     {
                         if (safe == nullptr) return;
                         auto& b = safe->proc.bank;
                         if (r == 10)
                             b.chainMove (i, -1);
                         else if (r == 11)
                             b.chainMove (i, 1);
                         else if (r == 12)
                         {
                             safe->proc.selectPattern (b.chainPattern[i]);
                             safe->page = 0;
                         }
                         else if (r == 13)
                             b.chainRemove (i);
                         else if (r > 100)
                             b.chainSetRepeat (i, r - 100);
                     });
}

void ScrapCatEditor::effectMenu (int slot)
{
    const int current = (int) proc.bank.rack[proc.fxPattern()][slot * fx::kFieldsPerSlot];
    PopupMenu m;
    m.addItem (1, "Empty", true, current == fx::none);
    for (int c = 1; c < fx::kNumCategories; ++c)
    {
        PopupMenu sub;
        for (int t = 1; t < fx::kNumEffects; ++t)
            if (fx::kInfo[t].category == c) sub.addItem (1 + t, String (fx::kInfo[t].name) + (fx::kInfo[t].performance ? "  (hold)" : ""), true, t == current);
        m.addSubMenu (fx::kCategories[c], sub, true, nullptr, fx::kInfo[current].category == c);
    }
    Component::SafePointer<ScrapCatEditor> safe (this);
    m.showMenuAsync (menuOptions(),
                     [safe, slot] (int r)
                     {
                         if (safe == nullptr || r == 0) return;
                         auto& p = safe->proc;
                         p.bank.pushUndo();
                         p.setFx (slot, 0, (float) (r - 1));
                         p.setFx (slot, 4, fx::kInfo[r - 1].performance ? 0.0f : 1.0f);      // performance effects wait to be held
                     });
}

void ScrapCatEditor::rigMenu()
{
    PopupMenu m;
    const int shown = proc.shownRig();
    for (int i = 0; i < fx::kNumRigs; ++i) m.addItem (i + 1, fx::kRigNames[i], true, i == shown);
    Component::SafePointer<ScrapCatEditor> safe (this);
    m.showMenuAsync (menuOptions(),
                     [safe] (int r)
                     {
                         if (safe != nullptr && r > 0) safe->proc.loadRig (r - 1);
                     });
}

void ScrapCatEditor::chooseSong()
{
    chooser = std::make_unique<FileChooser> ("Choose a song to rip", File::getSpecialLocation (File::userMusicDirectory), "*.mp3;*.wav;*.flac;*.m4a;*.aif;*.aiff;*.wma;*.ogg");
    Component::SafePointer<ScrapCatEditor> safe (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [safe] (const FileChooser& c)
                          {
                              if (safe != nullptr && c.getResult().existsAsFile()) safe->proc.loadSong (c.getResult());
                          });
}
