// Joins two people's edits of the same song.
#pragma once
#include "Core/Model.h"

namespace lb
{
// base is what both started from. Where only one side changed something, that change wins; where both did, theirs does.
// Things are matched by id, and notes are merged one by one.
Project merge (const Project& base, const Project& mine, const Project& theirs);

// Ids made by different people at the same time must differ, so each person is given a range of their own.
inline constexpr Id kIdRange = 0x400000;
Id firstFreeRange (const Project&);         // the first range that nothing in the project uses
void useIdRange (Project&, Id start);       // 0 = the ordinary way
}
