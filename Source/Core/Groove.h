// Where and how hard each step of a bar is played. A pattern keeps a copy of the groove it uses.
#pragma once
#include "Core/Model.h"

namespace lb
{
const std::vector<Groove>& builtInGrooves();

// How a note is really played: the pattern's swing, then its groove.
Note played (const Pattern&, Id channel, const Note&);

// Writes the swing and groove into the notes themselves, and takes them off the pattern.
void commitGroove (Pattern&);

// The feel of something already played. Empty when there is too little to go on.
Groove grooveOf (const Pattern&);
struct Hit
{
    double beat = 0;
    float level = 1;
};
Groove grooveOf (const std::vector<Hit>&, double beats);
}
