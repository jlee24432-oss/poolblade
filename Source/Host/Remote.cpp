// The part of Host/Remote.h that is the same on every system: how MIDI is laid out in the shared memory.
// The rest is the system's own: Remote_win.cpp.
#include "Host/Remote.h"

namespace lb
{
namespace remote
{
void packMidi (const juce::MidiBuffer& b, juce::uint8* to, int& size)
{
    size = 0;
    for (const auto m : b)
    {
        if (m.numBytes <= 0 || size + 8 + m.numBytes > kMidiBytes) continue;
        const int head[2] = { m.samplePosition, m.numBytes };
        memcpy (to + size, head, 8);
        memcpy (to + size + 8, m.data, (size_t) m.numBytes);
        size += 8 + m.numBytes;
    }
}

// The sizes come from another process, which may be damaged.
void unpackMidi (const juce::uint8* from, int size, int frames, juce::MidiBuffer& b)
{
    size = juce::jlimit (0, kMidiBytes, size);
    for (int at = 0; at + 8 <= size;)
    {
        int head[2];
        memcpy (head, from + at, 8);
        if (head[1] <= 0 || head[1] > size - at - 8) return;
        b.addEvent (from + at + 8, head[1], juce::jlimit (0, std::max (0, frames - 1), head[0]));
        at += 8 + head[1];
    }
}
}
}
