#include "Core/Document.h"
#include "Core/Merge.h"
#include <algorithm>
#include <set>

namespace lb
{
Document::Document (Project p) : project (std::move (p)) {}

void Document::notify()
{
    listeners.call (&Listener::projectChanged);
}

void Document::edit (const juce::String& asked, const std::function<void (Project&)>& change, const juce::String& askedKey)
{
    const auto& name = groupKey.isNotEmpty() ? groupName : asked;
    const auto& joinKey = groupKey.isNotEmpty() ? groupKey : askedKey;
    const bool join = joinKey.isNotEmpty() && joinKey == lastKey && ! undoStack.empty();
    Project next = project;
    change (next);
    validate (next);
    if (! join)
    {
        undoStack.push_back ({ name, std::move (project), nextSerial++ });
        if (undoStack.size() > kMaxUndo) undoStack.pop_front();
    }
    project = std::move (next);
    redoStack.clear();
    lastKey = joinKey;
    ++revision;
    notify();
}

void Document::remote (const Project& base, const Project& theirs)
{
    project = merge (base, project, theirs);
    for (auto* stack : { &undoStack, &redoStack })
        for (auto& s : *stack) s.project = merge (base, s.project, theirs);
    lastKey.clear();
    ++revision;
    notify();
}

void Document::amend (const std::function<void (Project&)>& change)
{
    change (project);
    validate (project);
}

void Document::step (std::deque<Step>& from, std::deque<Step>& to, bool tell)
{
    if (from.empty()) return;
    auto s = std::move (from.back());
    from.pop_back();
    const Id next = project.nextId, base = project.idBase;
    to.push_back ({ s.name, std::move (project), nextSerial++ });
    project = std::move (s.project);
    // while others may have seen them, ids are never used twice, even for something that was undone
    if (base != 0)
    {
        project.nextId = std::max (project.nextId, next);
        project.idBase = base;
    }
    lastKey.clear();
    ++revision;
    if (tell) notify();
}

void Document::undo()
{
    step (undoStack, redoStack);
}

void Document::redo()
{
    step (redoStack, undoStack);
}

std::vector<juce::String> Document::undoNames() const
{
    std::vector<juce::String> v;
    for (auto& s : undoStack) v.push_back (s.name);
    return v;
}

std::vector<juce::String> Document::redoNames() const
{
    std::vector<juce::String> v;
    for (auto it = redoStack.rbegin(); it != redoStack.rend(); ++it) v.push_back (it->name);
    return v;
}

std::vector<Document::Kept> Document::undoSteps() const
{
    std::vector<Kept> v;
    for (auto& s : undoStack) v.push_back ({ s.serial, s.name, &s.project });
    return v;
}

void Document::restoreHistory (std::vector<std::pair<juce::String, Project>> oldestFirst)
{
    undoStack.clear();
    redoStack.clear();
    for (auto& [name, p] : oldestFirst)
    {
        validate (p);
        undoStack.push_back ({ name, std::move (p), nextSerial++ });
    }
    while (undoStack.size() > kMaxUndo) undoStack.pop_front();
    lastKey.clear();
    ++revision;      // not saved yet: it came from a crash
    notify();
}

void Document::jump (int steps)
{
    // the song changes once, however far: listeners hear of it at the end
    bool moved = false;
    for (; steps < 0 && ! undoStack.empty(); ++steps, moved = true) step (undoStack, redoStack, false);
    for (; steps > 0 && ! redoStack.empty(); --steps, moved = true) step (redoStack, undoStack, false);
    if (moved) notify();
}
void Document::replace (Project p, const juce::File& f)
{
    project = std::move (p);
    validate (project);
    undoStack.clear();
    redoStack.clear();
    lastKey.clear();
    file = f;
    savedRevision = ++revision;
    ++generation;
    notify();
}

void Document::markSaved (const juce::File& f)
{
    file = f;
    savedRevision = revision;
}

// ------------------------------------------------------------ recovery
Recovery::Recovery (juce::File f)
    : folder (std::move (f)), marker (folder.getChildFile ("running.lock")), history (folder.getChildFile ("History")), crashedFolder (folder.getChildFile ("History of the crash"))
{
    folder.createDirectory();
    crashed = marker.existsAsFile();
    marker.replaceWithText (juce::Time::getCurrentTime().toISO8601 (true));
    // the steps of a run that crashed are put aside, so this run's own never mix with them
    crashedFolder.deleteRecursively();
    if (crashed && history.isDirectory()) history.moveFileTo (crashedFolder);
    history.deleteRecursively();
    history.createDirectory();
}

Recovery::~Recovery()
{
    if (clean) marker.deleteFile();
}

juce::File Recovery::recoveryFile() const
{
    juce::File best;
    for (int i = 0; i < kCopies; ++i)
    {
        const auto f = folder.getChildFile ("autosave" + juce::String (i) + ".loopblade");
        if (! f.existsAsFile() || (best != juce::File() && f.getLastModificationTime() <= best.getLastModificationTime())) continue;
        if (loadProject (f).ok) best = f;
    }
    return best;
}

void Recovery::save (const Project& p, const juce::File& original)
{
    const auto f = folder.getChildFile ("autosave" + juce::String (next) + ".loopblade");
    next = (next + 1) % kCopies;
    if (saveProject (p, f).wasOk()) f.withFileExtension (".origin").replaceWithText (original.getFullPathName());
}

juce::File Recovery::originalOf (const juce::File& r) const
{
    const auto path = r.withFileExtension (".origin").loadFileAsString().trim();
    return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
}

void Recovery::discard()
{
    for (auto& f : folder.findChildFiles (juce::File::findFiles, false, "autosave*")) f.deleteFile();
}

void Recovery::closeCleanly()
{
    clean = true;
    discard();
    history.deleteRecursively();
    crashedFolder.deleteRecursively();
}

// Each step a file of its own, named by its number: written the first time it is seen, deleted when it drops out.
void Recovery::saveHistory (const Document& doc)
{
    history.createDirectory();
    auto steps = doc.undoSteps();
    if (steps.size() > (size_t) kKeptSteps) steps.erase (steps.begin(), steps.end() - kKeptSteps);
    std::set<juce::String> keep;
    for (auto& s : steps)
    {
        const auto name = juce::String::toHexString ((juce::int64) s.serial).paddedLeft ('0', 16) + ".step";
        keep.insert (name);
        const auto f = history.getChildFile (name);
        if (f.existsAsFile()) continue;
        // the step's name, then the song as it was before it, as a project file
        f.replaceWithText (s.name.replaceCharacters ("\r\n", "  ") + "\n" + toText (*s.before), false, false, nullptr);      // byte for byte: the checksum covers it
    }
    for (auto& f : history.findChildFiles (juce::File::findFiles, false, "*.step"))
        if (! keep.contains (f.getFileName())) f.deleteFile();
}

std::vector<std::pair<juce::String, Project>> Recovery::crashedHistory() const
{
    std::vector<std::pair<juce::String, Project>> out;
    auto files = crashedFolder.findChildFiles (juce::File::findFiles, false, "*.step");
    files.sort();      // the numbers are written to sort in order
    for (auto& f : files)
    {
        juce::MemoryBlock all;
        if (! f.loadFileAsData (all)) continue;
        const auto* d = static_cast<const char*> (all.getData());
        const auto* nl = static_cast<const char*> (memchr (d, '\n', std::min<size_t> (all.getSize(), 400)));
        if (nl == nullptr) continue;
        const auto name = juce::String::fromUTF8 (d, (int) (nl - d));
        auto r = fromText (juce::MemoryBlock (nl + 1, all.getSize() - (size_t) (nl + 1 - d)));
        if (r.ok) out.push_back ({ name, std::move (r.project) });
    }
    return out;
}
}
