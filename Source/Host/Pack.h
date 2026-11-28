// A song as one file to give to someone: project, samples, rendered tracks, a list of its plug-ins, and the plug-ins that
// are the sender's own. Other people's plug-ins are never copied; the receiver is sent to the maker's page instead.
#pragma once
#include "Core/Document.h"
#include "Host/PluginLibrary.h"

namespace lb
{
struct PackPlugin
{
    PluginRef ref;
    juce::String version, bundled;      // bundled: a path inside the opened pack, or empty
};

struct PackInfo
{
    juce::String title, note;
    double bpm = 0;
    juce::File folder, project;
    juce::Array<juce::File> stems;
    std::vector<PackPlugin> plugins;
};

struct PackOptions
{
    juce::File out;
    juce::File renders;                // a folder with rendered tracks to include, or none
    juce::StringArray ownVendors;      // plug-ins by these makers are the sender's to give away
    juce::String note;
};

std::vector<PackPlugin> pluginsOf (const Project&, const PluginLibrary&);
juce::Result writePack (const Project&, const PluginLibrary&, const PackOptions&);

// Extracts into a new folder under dest. Nothing in the pack is run or installed.
juce::Result openPack (const juce::File& pack, const juce::File& dest, PackInfo&);

// Copies a bundled plug-in to the user's own VST3 folder. Never replaces one that is already there.
juce::Result installBundled (const PackInfo&, const PackPlugin&, const juce::File& vst3Folder);
juce::File userVst3Folder();

// Plays the rendered tracks instead of the instruments. Call inside one edit, so it can be undone.
void useRenders (Project&, const PackInfo&, const std::function<double (const juce::File&)>& secondsOf);

juce::URL makerPage (const PluginRef&);      // from a table in the program, or a web search; never from the pack
}
