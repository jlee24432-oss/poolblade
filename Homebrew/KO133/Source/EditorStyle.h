#pragma once
#include "LoopbladeSkin.h"
#include "PluginEditor.h"

using namespace p12;
using juce::Colour;
using juce::Rectangle;

namespace
{
// Loopblade: dark glass body and plate, keys of dark glass, light writing
const Colour kBody (0xff0e1b25), kBodyTop (0xff15293a), kLabel (0xff0a141c), kInk (0xffdff3fa);
const Colour kOrange (lbskin::tone (0xffff5a1f)), kBlack (0xff050a0e), kLightKey (0xff1d3343), kGreyKey (0xff2b4657);
const Colour kGrille (0xff173445), kStrip (0xff071017);
const Colour kGroupCol[kGroups] = { Colour (lbskin::tone (0xffff6a1a)), Colour (lbskin::tone (0xfff2c230)), Colour (lbskin::tone (0xffff4d9a)), Colour (lbskin::tone (0xff3e8eff)) };
const float colX[4] = { 88, 153, 218, 283 };
const float rowY[4] = { 368, 433, 498, 563 };
const float rightX[2] = { 348, 413 };
constexpr float padW = 43, padH = 44;
const char* kShortParam[kPage1] = { "LEVEL", "PITCH", "TIME", "LPF", "HPF", "   FX", "ATK", "REL", "PAN", "TUNE", "VEL", "MOD" };
const char* kGroupNameChars = "ABCD";
struct GroupNames { juce::String operator[] (int i) const { return juce::String::charToString ((juce::juce_wchar) kGroupNameChars[i]); } };
const GroupNames kGroupName;

juce::Font font (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
}
juce::Font mono (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), size, bold ? juce::Font::bold : juce::Font::plain));
}

Rectangle<float> pairTop (float x, float y) { return { x, y, 43, 19 }; }
Rectangle<float> pairBot (float x, float y) { return { x, y + 21, 43, 20 }; }
Rectangle<float> pairAll (float x, float y) { return { x, y, 43, 41 }; }

struct PairDef { int id; float x, y; };
const PairDef kPairs[] = {
    { 7, 88, 303 },   // cSound
    { 8, 153, 303 },  // cMain
    { 9, 218, 303 },  // cTempo
    { 10, 348, 368 }, // cSample
    { 11, 413, 368 }, // cTiming
    { 12, 348, 433 }, // cFx
    { 13, 413, 433 }, // cErase
};

const juce::Point<float> kVolC { 44, 323 }, kXC { 371, 326 }, kYC { 436, 326 };
constexpr float faderTop = 468, faderBot = 562;

// Layout: name plate 20..kDispTop, screen kDispTop..kDispBot (taller screen, no speaker)
constexpr float kDispTop = 100.0f, kDispBot = 280.0f, kDispShift = -40.0f; // old display content drawn shifted up by 40
const Rectangle<float> kRandomR (236, 30, 54, 20), kUndoR (294, 30, 40, 20), kRedoR (338, 30, 40, 20),
                       kClearR (382, 30, 48, 20), kHelpR (434, 30, 24, 20);
const Rectangle<float> kStripR (24, 236, 432, 34);   // big step / waveform strip at the bottom of the screen
inline Rectangle<float> swapIconRect (float padX, float padY) { return { padX + 29.0f, padY + 3.0f, 12.0f, 12.0f }; }

Rectangle<float> stepRect (int i) { return { kStripR.getX() + i * 27.0f, kStripR.getY(), 25.0f, kStripR.getHeight() }; }
Rectangle<float> tileRect (int g) { return { 64.0f, 161.0f + g * 27.0f, 16.0f, 16.0f }; }

int segBits (juce::juce_wchar c)
{
    switch (c)
    {
        case '0': case 'O': return 63; case '1': case 'I': return 6; case '2': return 91; case '3': return 79;
        case '4': return 102; case '5': case 'S': case 's': return 109; case '6': return 125; case '7': return 7;
        case '8': case 'B': return 127; case '9': return 111; case '-': return 64; case '_': return 8;
        case 'A': case 'a': return 119; case 'b': return 124; case 'C': return 57; case 'c': return 88;
        case 'd': case 'D': return 94; case 'E': case 'e': return 121; case 'F': case 'f': return 113;
        case 'G': case 'g': return 61; case 'H': return 118; case 'h': return 116; case 'L': case 'l': return 56;
        case 'n': case 'N': return 84; case 'o': return 92; case 'P': case 'p': return 115; case 'r': case 'R': return 80;
        case 't': case 'T': return 120; case 'U': case 'u': case 'V': case 'v': return 62; case 'y': case 'Y': return 110;
        case 'i': return 4; case 'J': case 'j': return 30; case 'q': case 'Q': return 103;
        default: return 0;
    }
}
} // namespace
