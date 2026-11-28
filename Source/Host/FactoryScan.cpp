// Reads a plug-in's name and class list from its factory without creating it. Some plug-ins crash when
// created and destroyed at once, as a scan does, yet work when opened properly; this finds those.
#include "Host/FactoryScan.h"
#include <array>
#include <pluginterfaces/base/ipluginbase.h>

namespace lb
{
namespace
{
using namespace Steinberg;

juce::uint32 word (const char* t, int a, int b, int c, int d)
{
    auto u = [t] (int i) { return (juce::uint32) (juce::uint8) t[i]; };
    return u (a) << 24 | u (b) << 16 | u (c) << 8 | u (d);
}

// the number JUCE derives from a class id
int hashOf (const TUID& id)
{
    const std::array<juce::uint32, 4> words { word (id, 3, 2, 1, 0), word (id, 5, 4, 7, 6), word (id, 8, 9, 10, 11), word (id, 12, 13, 14, 15) };
    juce::uint32 v = 0;
    for (auto w : words) v = v * 31 + w;
    return (int) v;
}

int oldHashOf (const TUID& id)
{
    juce::uint32 v = 0;
    for (auto c : id) v = v * 31 + (juce::uint32) c;
    return (int) v;
}

template <size_t N>
juce::String text (const char8 (&s)[N])
{
    return juce::String::fromUTF8 (s, (int) strnlen (s, N)).trim();
}
}

std::vector<juce::PluginDescription> readFactory (const juce::File& file)
{
    std::vector<juce::PluginDescription> out;
    auto* factory = openVst3Factory (file);
    if (factory == nullptr) return out;
    PFactoryInfo info {};
    factory->getFactoryInfo (&info);
    static const TUID factory2 = INLINE_UID (0x0007B650, 0xF24B4C0B, 0xA464EDB9, 0xF00B2ABB);
    IPluginFactory2* second = nullptr;
    factory->queryInterface (factory2, reinterpret_cast<void**> (&second));
    for (int i = 0; i < factory->countClasses(); ++i)
    {
        PClassInfo c {};
        if (factory->getClassInfo (i, &c) != kResultOk || juce::String (c.category) != "Audio Module Class") continue;
        juce::PluginDescription d;
        d.name = text (c.name);
        d.pluginFormatName = "VST3";
        d.manufacturerName = text (info.vendor);
        d.fileOrIdentifier = file.getFullPathName();
        d.lastFileModTime = file.getLastModificationTime();
        d.lastInfoUpdateTime = juce::Time::getCurrentTime();
        d.uniqueId = hashOf (c.cid);
        d.deprecatedUid = oldHashOf (c.cid);
        PClassInfo2 c2 {};
        if (second != nullptr && second->getClassInfo2 (i, &c2) == kResultOk)
        {
            d.category = text (c2.subCategories);
            d.version = text (c2.version);
            if (const auto v = text (c2.vendor); v.isNotEmpty()) d.manufacturerName = v;
        }
        d.isInstrument = d.category.containsIgnoreCase ("Instrument");
        d.numInputChannels = d.isInstrument ? 0 : 2;
        d.numOutputChannels = 2;
        out.push_back (d);
    }
    return out;      // left loaded on purpose: this process is about to end
}
}
