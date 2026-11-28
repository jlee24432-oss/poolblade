// Words: the help topics, the getting-started helper, the guided tour, and what the info bar says.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace lb
{
class Studio;

struct HelpTopic
{
    juce::String title, body, page;      // page: where "Take me there" goes
};
const std::vector<HelpTopic>& helpTopics();

struct HelperStep
{
    juce::String title, how, page;
    bool (*done) (const Studio&);
};
const std::vector<HelperStep>& helperSteps();

struct TourStop
{
    juce::String page, title, text, tryThis, point;      // point: the title or text of what is lit up meanwhile
};
const std::vector<TourStop>& tourStops();

// Components whose meaning depends on where the mouse is.
struct InfoClient
{
    virtual ~InfoClient() = default;
    virtual juce::String infoAt (juce::Point<int>) const = 0;
};
void setInfo (juce::Component&, const juce::String&);
// What is under the mouse, or focused: its own words, then its tooltip, then its title and what kind of thing it is.
juce::String infoFor (juce::Component* c, juce::Point<int> screenPosition);
}
