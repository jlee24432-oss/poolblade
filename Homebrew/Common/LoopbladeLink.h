// What Loopblade sends its own copies of the Homebrew plug-ins, as a MIDI system-exclusive message, so it gets through
// whether the plug-in runs inside Loopblade or in a process of its own:
//   F0 7D 4C 42 <what> <pad> <the file's path, UTF-8, each byte as two 4-bit halves> F7
//   what 1: load this sound into a pad (pad 127: the one chosen on the plug-in)
// The audio thread only copies the bytes; the file is opened later on the message thread.
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_events/juce_events.h>
#include <array>
#include <functional>

namespace lblink
{
constexpr juce::uint8 kMaker = 0x7d, kL = 0x4c, kB = 0x42;
constexpr int kLoad = 1, kChosenPad = 127, kMaxBytes = 4096;

inline juce::MidiMessage loadMessage (int pad, const juce::String& path)
{
    juce::MemoryBlock b;
    const juce::uint8 head[] = { kMaker, kL, kB, (juce::uint8) kLoad, (juce::uint8) juce::jlimit (0, 127, pad) };
    b.append (head, sizeof (head));
    const char* utf8 = path.toRawUTF8();
    for (size_t i = 0; utf8[i] != 0 && b.getSize() < kMaxBytes - 4; ++i)
    {
        const auto c = (juce::uint8) utf8[i];
        const juce::uint8 two[] = { (juce::uint8) (c >> 4), (juce::uint8) (c & 15) };
        b.append (two, 2);
    }
    return juce::MidiMessage::createSysExMessage (b.getData(), (int) b.getSize());
}

class Inbox final : private juce::AsyncUpdater
{
public:
    std::function<void (int what, int pad, const juce::File&)> onMessage;      // message thread

    // audio thread
    void take (const juce::MidiBuffer& midi) noexcept
    {
        for (const auto m : midi)
        {
            const auto* d = m.data;
            if (m.numBytes < 8 || d[0] != 0xf0 || d[1] != kMaker || d[2] != kL || d[3] != kB) continue;
            const juce::SpinLock::ScopedTryLockType l (lock);
            if (! l.isLocked() || waiting) continue;
            size = std::min (m.numBytes, kMaxBytes);
            std::copy (d, d + size, bytes.begin());
            waiting = true;
            triggerAsyncUpdate();
        }
    }
    ~Inbox() override { cancelPendingUpdate(); }

private:
    void handleAsyncUpdate() override
    {
        int what = 0, pad = 0;
        juce::MemoryBlock path;
        {
            const juce::SpinLock::ScopedLockType l (lock);
            if (! waiting) return;
            what = bytes[4];
            pad = bytes[5];
            for (int i = 6; i + 1 < size && bytes[(size_t) i] != 0xf7; i += 2)
            {
                const auto c = (char) ((bytes[(size_t) i] & 15) << 4 | (bytes[(size_t) i + 1] & 15));
                path.append (&c, 1);
            }
            waiting = false;
        }
        const auto s = juce::String::fromUTF8 ((const char*) path.getData(), (int) path.getSize());
        if (onMessage && juce::File::isAbsolutePath (s)) onMessage (what, pad, juce::File (s));
    }
    juce::SpinLock lock;
    std::array<juce::uint8, kMaxBytes> bytes {};
    int size = 0;
    bool waiting = false;
};
}
