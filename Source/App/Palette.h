// Find anything: type a few letters, and go there or do it.
#pragma once
#include "App/Theme.h"
#include <functional>

namespace lb
{
struct FoundThing
{
    juce::String title, kind, words;      // words: what else it answers to
    std::function<void()> go;
};
int findScore (const FoundThing&, const juce::StringArray& words);      // 0: no
std::unique_ptr<juce::Component> makePalette (std::vector<FoundThing>, std::function<void()> close);
}
