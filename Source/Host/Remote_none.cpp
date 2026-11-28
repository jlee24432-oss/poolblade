// Host/Remote.h with no system behind it: a plug-in cannot be given a process of its own, and open says so. Nothing
// else here is ever reached, since there is never an instance.
#include "Host/Remote.h"

namespace lb
{
struct RemoteInstance::Process
{
};

std::unique_ptr<RemoteInstance> RemoteInstance::open (const juce::File&, const juce::PluginDescription&, const juce::StringArray&, double, juce::String& error, bool)
{
    error = "Plug-ins in a process of their own are not on this system yet.";
    return nullptr;
}

RemoteInstance::RemoteInstance (const BusesProperties& b, std::unique_ptr<Process> p, const juce::PluginDescription& d) : juce::AudioPluginInstance (b), process (std::move (p)), description (d) {}
RemoteInstance::~RemoteInstance() { *alive = false; }
bool RemoteInstance::canRunApart() { return false; }
bool RemoteInstance::isTogether() const { return false; }
int RemoteInstance::togetherCount() { return 0; }
juce::String RemoteInstance::whyDead() const { return reason.load(); }
bool RemoteInstance::check() { return false; }
void RemoteInstance::showEditor (int, int, bool, bool) {}
void RemoteInstance::hideEditor() { editorShown = false; }
void RemoteInstance::setStatus (const juce::String& text, bool, bool) { lastStatus = text; }
bool RemoteInstance::getPreset (juce::MemoryBlock&) { return false; }
bool RemoteInstance::setPreset (const juce::MemoryBlock&) { return false; }
bool RemoteInstance::programIsInFront() { return juce::Process::isForegroundProcess(); }
RemoteInstance* RemoteInstance::inFront() { return nullptr; }
void RemoteInstance::tickAll() {}
void RemoteInstance::waitForAll (int) {}
void RemoteInstance::prepareToPlay (double, int) {}
void RemoteInstance::reset() {}
void RemoteInstance::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) { audio.clear(); }
void RemoteInstance::setNonRealtime (bool) noexcept {}
void RemoteInstance::setCurrentProgram (int) {}
void RemoteInstance::getStateInformation (juce::MemoryBlock&) {}
void RemoteInstance::setStateInformation (const void*, int) {}
void RemoteInstance::getExtensions (juce::ExtensionsVisitor&) const {}
bool RemoteInstance::call (remote::Msg, const juce::MemoryBlock&, juce::MemoryBlock&, int, bool) { return false; }

void RemoteInstance::die (const char* why)
{
    reason = why;
    dead = true;
    late = false;
    lateSince = seenTouches = 0;
    seenLatency = 0;
}
}
