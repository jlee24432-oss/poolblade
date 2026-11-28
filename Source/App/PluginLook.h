// What each plug-in is, shown the same way everywhere: a type with its own colour, a symbol of its own and a few words on
// what it does. Known plug-ins are named one by one; others are placed from what they say about themselves.
#pragma once
#include "App/Theme.h"
#include "Core/Model.h"

namespace lb
{
enum class PlugGroup
{
    songMakers,
    synths,
    drums,
    samples,
    eqFilter,
    dynamics,
    space,
    drive,
    movement,
    glitch,
    voice,
    allInOne,
    tools,
    count
};

struct PlugGroupInfo
{
    const char* name;
    const char* shortName;      // for the chips
    const char* blurb;      // what is in it, for the chip's tooltip
    juce::Colour colour;
    const char* glyph;      // the symbol a plug-in of this type gets when it has none of its own
};
PlugGroupInfo groupInfo (PlugGroup);      // its colour as the theme in use has it

struct PlugLook
{
    PlugGroup group = PlugGroup::tools;
    juce::String glyph;           // drawn by drawGlyph
    juce::String description;     // shown on hover
};

// a plug-in found on the computer, by its name, maker and the categories it gives itself
PlugLook lookFor (const juce::String& name, const juce::String& maker, const juce::String& category, bool instrument);
// one that comes with Loopblade
PlugLook lookFor (DeviceKind);
// House and Dubstep
PlugLook lookForTool (const juce::String& name);

// a symbol in a square, in one colour; unknown names draw a plain dot
void drawGlyph (juce::Graphics&, const juce::String& glyph, juce::Rectangle<float>, juce::Colour);
// the symbol on a badge of its type's colour
void drawPlugBadge (juce::Graphics&, const PlugLook&, juce::Rectangle<float>, bool lit = false);
juce::StringArray allGlyphs();
}
