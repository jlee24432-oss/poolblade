// What the knobs of FX CORE do, in words: they depend on the effect that is in the slot.
#pragma once
#include "Core/Model.h"

namespace lb
{
constexpr int kCoreSlots = 6, kCorePerSlot = 4, kCoreDial = kCoreSlots * kCorePerSlot, kCoreEffects = 27, kCoreRigs = 20;
constexpr int kCoreStutter = 22, kCorePowerCut = 23;      // the two that are held down

juce::String coreEffect (int type);                         // its name
juce::String coreAbout (int type);                          // one line
const char* coreGroup (int type);                           // Grit, Filter...
int coreGroupIndex (int type);                              // 0 for none
juce::String coreKnob (int type, int which);                // the name of Amount, A or B (1, 2, 3)
juce::String coreKnobHelp (int type, int which);            // a sentence
juce::String coreValue (int type, int which, float v);      // as it is heard: times, Hz
juce::String coreParamName (const DeviceModel&, int param);
juce::String coreParamHelp (const DeviceModel&, int param);
juce::String coreParamValue (const DeviceModel&, int param);

juce::String coreRigName (int rig);
void setCoreRig (DeviceModel&, int rig);      // the slots and the dial; the output knobs stay
int findCoreRig (const DeviceModel&);         // -1: none of them
}
