// Phase 8: an AI's request is one step to undo, whatever its edits call themselves; the person's own edit in between splits it.
#include "Check.h"

using namespace lb;
using namespace lbtest;

TEST ("document: a group of edits is one step to undo, labelled as the group")
{
    Document d (emptyProject());
    d.edit ("Before", [] (Project& p) { p.bpm = 100; });
    d.openGroup ("AI: make a bassline", "ai#1");
    d.edit ("add track", [] (Project& p) { p.addTrack ("Bass"); });
    d.edit ("Tempo", [] (Project& p) { p.bpm = 120; }, "tempo");      // its own key is overruled
    d.closeGroup();
    // the next call of the same request joins it too
    d.openGroup ("AI: make a bassline", "ai#1");
    d.edit ("add lane", [] (Project& p) { p.addLane ("Bass"); });
    d.closeGroup();
    CHECK (d.undoName() == "AI: make a bassline");
    const auto tracks = d.get().tracks.size(), lanes = d.get().lanes.size();
    d.undo();
    CHECK (d.get().bpm == 100 && d.get().tracks.size() == tracks - 1 && d.get().lanes.size() == lanes - 1);
    CHECK (d.undoName() == "Before");
    d.redo();
    CHECK (d.get().bpm == 120 && d.get().lanes.size() == lanes);
    // the person's edit between two calls: the rest of the request is a step of its own
    d.openGroup ("AI: more", "ai#2");
    d.edit ("x", [] (Project& p) { p.bpm = 130; });
    d.closeGroup();
    d.edit ("Mine", [] (Project& p) { p.bpm = 131; });
    d.openGroup ("AI: more", "ai#2");
    d.edit ("y", [] (Project& p) { p.bpm = 132; });
    d.closeGroup();
    CHECK (d.undoName() == "AI: more");
    d.undo();
    CHECK (d.get().bpm == 131 && d.undoName() == "Mine");
    // with no group open, edits are as they always were
    d.edit ("Plain", [] (Project& p) { p.bpm = 90; });
    CHECK (d.undoName() == "Plain" && ! d.inGroup());
}
