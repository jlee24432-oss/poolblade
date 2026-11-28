#include "Core/InputKind.h"

namespace lb
{
InputKind inputKind (const juce::String& deviceName)
{
    const auto n = " " + deviceName.toLowerCase() + " ";
    const auto any = [&n] (std::initializer_list<const char*> words)
    {
        for (auto* w : words)
            if (n.contains (w)) return true;
        return false;
    };
    // in this order: a Bluetooth headset is first of all Bluetooth
    if (any ({ "bluetooth", "hands-free", "handsfree", "airpods", "hyperspeed (bt)", "(bt)", " bt ", "galaxy buds" })) return InputKind::bluetooth;
    if (any ({ "stereo mix", "what u hear", "vb-audio", "vb-cable", "cable output", "voicemeeter", "steam streaming", "sonar", "virtual", "loopback", "nvidia broadcast", "obs " }))
        return InputKind::virtual_;
    if (any ({ "webcam", "camera", "c920", "c922", "c930", "brio", "facecam", "streamcam" })) return InputKind::webcam;
    if (any ({ "rocksmith", "guitar", "irig", "line 6", "helix", "pod ", "podgo", "katana", "spark 40", "positive grid", "mustang", "thr", "amplug", "quad cortex", "kemper",
               "headrush", "zoom g", "boss gt" }))
        return InputKind::guitarCable;
    if (any ({ "focusrite",
               "scarlett",
               "clarett",
               "vocaster",
               "motu",
               "presonus",
               "audiobox",
               "quantum",
               "umc",
               "u-phoria",
               "xenyx",
               "steinberg",
               "ur22",
               "ur12",
               "ur44",
               "ur24",
               "audient",
               " id4",
               " id14",
               "evo 4",
               "evo 8",
               "komplete audio",
               "m-audio",
               "m-track",
               "air 192",
               "fireface",
               "babyface",
               "rme",
               "apollo",
               "volt 1",
               "volt 2",
               "volt 4",
               "universal audio",
               "ssl 2",
               "ssl2",
               "minifuse",
               "audiofuse",
               "tascam",
               "us-2x2",
               "us-4x4",
               "rubix",
               "quad-capture",
               "antelope",
               "zen go",
               "onyx",
               "apogee",
               "duet",
               "lexicon",
               "tc-helicon",
               "goxlr",
               "audio interface",
               "usb audio codec",
               "behringer",
               "asio" }))
        return InputKind::interface_;
    if (any ({ "headset", "kraken", "kaira", "blackshark", "barracuda", "arctis", "hyperx cloud", "void", "corsair hs", "astro", "logitech g pro x", "g733", "g435", "jabra",
               "plantronics", "earphone", "headphone" }))
        return InputKind::headset;
    if (any ({ "yeti",        "snowball", "blue ",  "nt-usb",  "rode",    "at2020", "quadcast", "solocast", "samson", "shure mv",      "mv7",
               "elgato wave", "wave:",    "seiren", "usb mic", "usb pnp", "fifine", "maono",    "tonor",    "podmic", "usb microphone" }))
        return InputKind::usbMic;
    if (any ({ "realtek", "microphone array", "line in", "high definition audio", "internal mic", "front mic", "rear mic", "conexant", "idt ", "intel" }))
        return InputKind::builtIn;
    return InputKind::unknown;
}

juce::String inputKindName (InputKind k)
{
    static const char* const n[] = { "Audio interface", "Guitar cable or USB amp", "USB microphone", "Headset", "Webcam", "The computer's own",
                                     "Bluetooth",       "Another program",         "Not recognised" };
    return n[juce::jlimit (0, 8, (int) k)];
}

int suitsGuitar (InputKind k)
{
    switch (k)
    {
        case InputKind::interface_:
        case InputKind::guitarCable: return 3;
        case InputKind::usbMic: return 2;      // in front of an amplifier or an acoustic guitar
        case InputKind::builtIn:
        case InputKind::unknown: return 1;
        default: return 0;
    }
}

int suitsVoice (InputKind k)
{
    switch (k)
    {
        case InputKind::interface_:
        case InputKind::usbMic: return 3;
        case InputKind::headset:
        case InputKind::unknown: return 2;
        case InputKind::webcam:
        case InputKind::builtIn: return 1;
        default: return 0;
    }
}

juce::String adviceFor (InputKind k, bool voice)
{
    switch (k)
    {
        case InputKind::interface_:
            return voice ? "The best way. Microphone into an XLR input; switch on 48V if it is a condenser. Headphones into the interface. Use its ASIO driver if it has one."
                         : "The best way. Guitar or bass into an input marked INST or Hi-Z, or with its INST button pressed; a microphone into XLR. Use its ASIO driver if it has "
                           "one.";
        case InputKind::guitarCable:
            return voice ? "Made for a guitar, not for a voice." : "Plug it straight into the guitar or bass; the sound is dry, so let the amp and pedals here shape it.";
        case InputKind::usbMic:
            return voice ? "Good. A hand's width away, a little to the side. Headphones into the microphone's own socket if it has one."
                         : "Good for an acoustic instrument or in front of an amplifier. An electric guitar cannot be plugged into it.";
        case InputKind::headset:
            return voice ? "Fine for trying things out. Keep its microphone out of the stream of your breath." : "Not for an instrument: it is made for speech.";
        case InputKind::webcam: return "It will work, but it is far away and hears the room. Use it only for ideas.";
        case InputKind::builtIn:
            return voice ? "It will work, with more noise than a USB microphone. Choose the smallest buffer that does not crackle."
                         : "A guitar sounds dull and quiet in these sockets: they are made for other things. A guitar cable with USB, or an interface, is much better.";
        case InputKind::bluetooth:
            return "Not for recording: Bluetooth makes a microphone sound like a telephone and everything late by a fifth of a second. Use something with a cable.";
        case InputKind::virtual_: return "This is the sound of other programs, not something you have plugged in.";
        case InputKind::unknown: return voice ? "Try it: speak, and watch the meter." : "Try it: play, and watch the meter. An electric guitar wants an input marked INST or Hi-Z.";
    }
    return {};
}

float gainFor (float peak, float now)
{
    if (! (peak > 0.0005f)) return now;      // nothing was sung
    return juce::jlimit (-24.0f, 24.0f, -9.0f - 20.0f * std::log10 (peak));
}

juce::String lyricsFor (const juce::String& lyrics, const juce::String& part)
{
    juce::StringArray lines, found;
    lines.addLines (lyrics);
    const auto plain = [] (const juce::String& s) { return s.trim().trimCharactersAtStart ("[").trimCharactersAtEnd ("]:").trim(); };
    bool in = false, any = false;
    for (auto& l : lines)
    {
        if (const auto t = l.trim(); t.startsWithChar ('[') && t.endsWithChar (']'))
        {
            in = plain (t).equalsIgnoreCase (part.trim());
            any = any || in;
            continue;
        }
        if (in) found.add (l);
    }
    return any ? found.joinIntoString ("\n").trim() : lyrics;
}

LevelVerdict judgeLevel (float peak)
{
    if (peak < 0.003f) return LevelVerdict::nothing;
    if (peak < 0.1f) return LevelVerdict::tooQuiet;      // under -20 dB
    if (peak >= 0.99f) return LevelVerdict::clipped;
    if (peak > 0.7f) return LevelVerdict::hot;      // over -3 dB
    return LevelVerdict::good;
}

juce::String levelWords (LevelVerdict v, InputKind k)
{
    const juce::String knob = k == InputKind::interface_ ? "the GAIN knob of that input on the interface"
                              : k == InputKind::usbMic   ? "the gain on the microphone"
                                                         : "its level in Windows' sound settings";
    switch (v)
    {
        case LevelVerdict::nothing:
            return "Nothing is coming in. Check the cable, the guitar's volume knob or the microphone's mute, the input number, and that Windows lets programs use the microphone.";
        case LevelVerdict::tooQuiet: return "Too quiet. Turn up " + knob + " until your loudest playing is in the upper third.";
        case LevelVerdict::good: return "Just right: loud enough, with room to spare.";
        case LevelVerdict::hot: return "Nearly too loud. Turn down " + knob + " a little, to be safe when you get carried away.";
        case LevelVerdict::clipped: return "Too loud: it is being cut off, and that cannot be mended afterwards. Turn down " + knob + ".";
    }
    return {};
}
}
