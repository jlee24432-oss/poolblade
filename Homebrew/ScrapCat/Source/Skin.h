#pragma once
#include "LoopbladeSkin.h"
#include <juce_gui_basics/juce_gui_basics.h>

// Colours, rendered artwork and drawing helpers shared by every page.
namespace skin
{
constexpr int W = 1200, H = 780;

const juce::Colour ink (lbskin::tone (0xff06080b)), steel (lbskin::tone (0xff8d99a6)), pale (lbskin::tone (0xffd9e4ec)), dim (lbskin::tone (0xff5a6672));
const juce::Colour cyan (lbskin::tone (0xff19d3ff)), magenta (lbskin::tone (0xffff2d8e)), amber (lbskin::tone (0xffffa22e)), acid (lbskin::tone (0xffb6ff2e)), red (lbskin::tone (0xffff3b30)), screenGreen (lbskin::tone (0xff5dffb0));
extern const juce::Colour rarity[5];
extern const juce::Colour part[5];      // drums, bass, music, vocal, hook

juce::Font font (float height, bool condensed = true);
juce::Font mono (float height);

// Artwork decoded once and shared by every open window.
class Art
{
public:
    Art();
    juce::Image panel[3], knob, cat, city, grain;
};

juce::Path cut (juce::Rectangle<float>, float corner);
void glow (juce::Graphics&, const juce::Path&, juce::Colour, float strength);
void text (juce::Graphics&, const juce::String&, juce::Rectangle<float>, float height, juce::Colour, juce::Justification = juce::Justification::centred, float glowAmount = 0);
void screenText (juce::Graphics&, const juce::String&, juce::Rectangle<float>, float height, juce::Colour, juce::Justification = juce::Justification::centredLeft);
void plate (juce::Graphics&, juce::Rectangle<float>, juce::Colour accent, bool lit, bool down, const Art&, float corner = 7);
void lamp (juce::Graphics&, float x, float y, float size, juce::Colour, bool on);
void knob (juce::Graphics&, juce::Point<float> centre, float radius, float value, juce::Colour, const Art&, bool bipolar = false, int leds = 25);
void meter (juce::Graphics&, juce::Rectangle<float>, float level, int segments);
}
