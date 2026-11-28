// The open project: edits, undo, listeners, autosave. Message thread only.
#pragma once
#include "Core/ProjectIO.h"
#include <deque>
#include <functional>

namespace lb
{
class Document
{
public:
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void projectChanged() = 0;
    };

    explicit Document (Project p = Project::blank());

    const Project& get() const { return project; }

    // Applies an edit as one undo step. Edits with the same non-empty key made in a row join into one step.
    void edit (const juce::String& name, const std::function<void (Project&)>& change, const juce::String& joinKey = {});
    void endJoin() { lastKey.clear(); }
    // While a group is open, every edit joins it, whatever it calls itself: one step to undo for a whole request (an AI's).
    // The same key opened again later joins the same step, unless another edit came between.
    void openGroup (const juce::String& name, const juce::String& key)
    {
        groupName = name;
        groupKey = key;
    }
    void closeGroup() { groupKey.clear(); }
    bool inGroup() const { return groupKey.isNotEmpty(); }

    // Changes that are not edits: plug-in states gathered before saving.
    void amend (const std::function<void (Project&)>& change);

    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    juce::String undoName() const { return canUndo() ? undoStack.back().name : juce::String(); }
    juce::String redoName() const { return canRedo() ? redoStack.back().name : juce::String(); }
    void undo();
    void redo();
    // The history, for the panel that shows it: undoable steps oldest first, redoable steps next one first.
    std::vector<juce::String> undoNames() const;
    std::vector<juce::String> redoNames() const;
    void jump (int steps);      // back (below 0) or forward through the history, as many undos or redos
    // The undoable steps with what the song was before each, for keeping them beside the recovery copy. Each step has a
    // number of its own that never changes, so only new ones need writing.
    struct Kept
    {
        juce::uint64 serial;
        juce::String name;
        const Project* before;
    };
    std::vector<Kept> undoSteps() const;
    // After a crash: the history comes back under the recovered song (oldest first), and it counts as unsaved.
    void restoreHistory (std::vector<std::pair<juce::String, Project>> oldestFirst);

    // Someone else's edit: base is what it was made from. It is folded into the undo history too, so undoing one's own work
    // does not undo theirs.
    void remote (const Project& base, const Project& theirs);
    void replace (Project, const juce::File& file);      // a new or loaded project; clears undo
    bool isDirty() const { return revision != savedRevision; }
    void markSaved (const juce::File& f);
    const juce::File& getFile() const { return file; }
    juce::uint64 getRevision() const { return revision; }
    juce::uint64 getGeneration() const { return generation; }      // another song

    void addListener (Listener* l) { listeners.add (l); }
    void removeListener (Listener* l) { listeners.remove (l); }

    static constexpr size_t kMaxUndo = 200;

private:
    struct Step
    {
        juce::String name;
        Project project;
        juce::uint64 serial = 0;
    };
    juce::uint64 nextSerial = 1;
    void step (std::deque<Step>& from, std::deque<Step>& to, bool tell = true);
    void notify();

    Project project;
    std::deque<Step> undoStack, redoStack;
    juce::String lastKey, groupName, groupKey;
    juce::File file;
    juce::uint64 revision = 1, savedRevision = 1, generation = 1;
    juce::ListenerList<Listener> listeners;
};

// Keeps a recovery copy beside the program's settings, and notices when the last run did not end cleanly.
class Recovery
{
public:
    explicit Recovery (juce::File folder);
    ~Recovery();
    bool lastRunCrashed() const { return crashed; }
    juce::File recoveryFile() const;                             // newest usable autosave of the crashed run
    void save (const Project&, const juce::File& original);      // rotates three copies
    juce::File originalOf (const juce::File& recovery) const;
    void discard();      // the copies; the history stays until the program closes properly
    void closeCleanly();
    static constexpr int kCopies = 3;
    // The undo history beside the copies: the newest kKeptSteps steps, each written once.
    void saveHistory (const Document&);
    std::vector<std::pair<juce::String, Project>> crashedHistory() const;      // oldest first; the run that crashed
    static constexpr int kKeptSteps = 30;

private:
    juce::File folder, marker, history, crashedFolder;
    bool crashed = false, clean = false;
    int next = 0;
};
}
