#include "Engine/DeckMidi.h"

namespace lb
{
namespace
{
constexpr double kLoopPads[8] = { 0.25, 0.5, 1, 2, 4, 8, 16, 32 };
constexpr double kJumpPads[8] = { -1, 1, -2, 2, -4, 4, -8, 8 };
constexpr float kKeyPads[8] = { 0, 1, 2, 3, 0, -1, -2, -3 }, kKeyboardPads[8] = { 4, 5, 7, 12, 0, 1, 2, 3 };
constexpr int kModeNotes[(int) PadMode::count] = { 0x1b, 0x1e, 0x20, 0x22, 0x69, 0x6b, 0x6d, 0x6f };
constexpr float kRanges[] = { 0.06f, 0.08f, 0.16f, 0.5f };
constexpr double kPerTick = 1.8 / 720;      // a turn of a platter at 33 1/3 is 1.8 seconds, and 720 ticks
}

const char* deckControlName (DeckControl c)
{
    static const char* const n[] = { "Play / pause",
                                     "Cue",
                                     "Sync",
                                     "Loop in",
                                     "Loop out",
                                     "Exit / reloop",
                                     "Halve the loop",
                                     "Double the loop",
                                     "Headphone cue",
                                     "Load",
                                     "Tempo",
                                     "Trim",
                                     "High",
                                     "Mid",
                                     "Low",
                                     "Filter",
                                     "Channel fader",
                                     "Platter touch",
                                     "Platter turn",
                                     "Hot cue 1",
                                     "Hot cue 2",
                                     "Hot cue 3",
                                     "Hot cue 4",
                                     "Crossfader",
                                     "Headphone mix",
                                     "Effect on",
                                     "Effect amount",
                                     "Browse knob",
                                     "Beat jump back",
                                     "Beat jump forward",
                                     "Next pad mode",
                                     "Pad 1",
                                     "Pad 2",
                                     "Pad 3",
                                     "Pad 4",
                                     "Pad 5",
                                     "Pad 6",
                                     "Pad 7",
                                     "Pad 8",
                                     "Next effect",
                                     "Effect: fewer beats",
                                     "Effect: more beats" };
    static_assert (sizeof (n) / sizeof (n[0]) == (size_t) DeckControl::count);
    return n[juce::jlimit (0, (int) DeckControl::count - 1, (int) c)];
}

bool deckControlIsButton (DeckControl c)
{
    return c <= DeckControl::load || c == DeckControl::touch || (c >= DeckControl::hotCue1 && c <= DeckControl::hotCue4) || c == DeckControl::fxOn ||
           (c >= DeckControl::jumpBack && c < DeckControl::count);
}

const char* padModeName (PadMode m)
{
    static const char* const n[] = { "Hot cue", "Pad FX 1", "Beat jump", "Sampler", "Keyboard", "Pad FX 2", "Beat loop", "Key shift" };
    return n[juce::jlimit (0, 7, (int) m)];
}

juce::String padName (PadMode m, int pad)
{
    pad &= 7;
    const auto beats = [] (double b) { return b < 1 ? "1/" + juce::String ((int) std::lround (1 / b)) : juce::String ((int) b); };
    const auto sign = [] (double v) { return (v > 0 ? "+" : "") + juce::String ((int) v); };
    switch (m)
    {
        case PadMode::padFx1:
        case PadMode::padFx2: return Decks::padFxList()[(size_t) (pad + (m == PadMode::padFx2 ? 8 : 0))].name;
        case PadMode::beatJump: return sign (kJumpPads[pad]);
        case PadMode::keyboard: return sign (kKeyboardPads[pad]);
        case PadMode::beatLoop: return beats (kLoopPads[pad]);
        case PadMode::keyShift: return kKeyPads[pad] == 0 ? juce::String ("As it is") : sign (kKeyPads[pad]);
        case PadMode::hotCue:
        case PadMode::sampler:
        case PadMode::count: break;
    }
    return {};
}

void DeckMidi::setPadMode (int d, PadMode m)
{
    if (d < 0 || d >= kDecks || m < PadMode::hotCue || m >= PadMode::count) return;
    if (mode[d].exchange ((int) m) != (int) m) decks.padFx[d] = -1;
}

void DeckMidi::pad (int d, int i, bool down, bool shift)
{
    if (d < 0 || d >= kDecks) return;
    i &= 7;
    const auto m = padMode (d);
    if (m == PadMode::padFx1 || m == PadMode::padFx2)
    {
        const int which = i + (m == PadMode::padFx2 ? 8 : 0);
        if (down)
            decks.padFx[d] = which;
        else if (int was = which; ! shift)
            decks.padFx[d].compare_exchange_strong (was, -1);      // another pad may have been pressed since
        return;
    }
    if (! down) return;
    switch (m)
    {
        case PadMode::hotCue:
            lastCue[d] = i;
            decks.send (d, shift ? DeckAct::clearCue : DeckAct::hotCue, i);
            break;
        case PadMode::beatJump: decks.send (d, DeckAct::beatJump, kJumpPads[i] * (shift ? 4 : 1)); break;
        case PadMode::beatLoop: decks.send (d, DeckAct::beatLoop, kLoopPads[i]); break;
        case PadMode::keyShift: decks.deck[d].shift = kKeyPads[i]; break;
        case PadMode::keyboard:      // the hot cue pressed last, as notes
            decks.deck[d].shift = kKeyboardPads[i];
            decks.send (d, DeckAct::playCue, lastCue[d]);
            break;
        case PadMode::padFx1:
        case PadMode::padFx2:
        case PadMode::sampler:
        case PadMode::count: break;
    }
}

bool DeckMidi::padLit (int d, PadMode m, int i) const
{
    const auto& v = decks.view[d];
    const auto* t = decks.track (d);
    switch (m)
    {
        case PadMode::hotCue: return t != nullptr && t->cues[i].load() >= 0;
        case PadMode::beatLoop:
        {
            const double beat = t != nullptr ? t->grid().beat() : 0, len = v.looping && beat > 0 ? (v.loopEnd - v.loopStart) / beat : 0;
            return len > 0 && std::abs (len - kLoopPads[i]) < 0.01;
        }
        case PadMode::padFx1:
        case PadMode::padFx2: return decks.padFx[d] == i + (m == PadMode::padFx2 ? 8 : 0);
        case PadMode::keyShift: return t != nullptr && std::abs (decks.deck[d].shift - kKeyPads[i]) < 0.01f;
        case PadMode::beatJump: return t != nullptr && t->bpm > 0;
        case PadMode::keyboard: return t != nullptr && t->cues[lastCue[d]].load() >= 0;
        case PadMode::sampler:
        case PadMode::count: break;
    }
    return false;
}

juce::String DeckMidi::lastMessage() const
{
    const auto x = last.load();
    if (x == 0) return "Nothing has come from the controller yet";
    const auto hex = [] (juce::uint32 b) { return juce::String::toHexString ((int) (b & 255)).paddedLeft ('0', 2).toUpperCase(); };
    return "Last from the controller: " + hex (x >> 16) + " " + hex (x >> 8) + " " + hex (x) + ((x >> 24 & 1) != 0 ? "" : " (not used)");
}

void DeckMidi::learn (int deck, DeckControl c)
{
    learnDeck = deck;
    learnControl = (int) c;
    learning = true;
}

juce::String DeckMidi::taught() const
{
    const juce::ScopedLock sl (lock);
    juce::StringArray a;
    for (auto& [k, t] : map) a.add (juce::String (k >> 8) + "," + juce::String (k & 255) + "," + juce::String (t.deck) + "," + juce::String ((int) t.control));
    return a.joinIntoString ("\n");
}

void DeckMidi::teach (const juce::String& text)
{
    const juce::ScopedLock sl (lock);
    map.clear();
    for (auto& line : juce::StringArray::fromLines (text))
    {
        const auto w = juce::StringArray::fromTokens (line, ",", "");
        if (w.size() != 4 || ! w.joinIntoString ("").containsOnly ("0123456789")) continue;
        const int s = w[0].getIntValue(), n = w[1].getIntValue(), d = w[2].getIntValue(), c = w[3].getIntValue();
        if (s < 0x90 || s > 0xef || n > 127 || d >= kDecks || c >= (int) DeckControl::count || map.size() > 500) continue;
        map[s << 8 | n] = { d, (DeckControl) c };
    }
}

bool DeckMidi::incoming (const juce::MidiMessage& m)
{
    const bool used = handle (m);
    if (m.getRawDataSize() >= 2 && m.getRawData()[0] < 0xf0)
        last = (juce::uint32) (used ? 1 : 0) << 24 | (juce::uint32) m.getRawData()[0] << 16 | (juce::uint32) m.getRawData()[1] << 8 |
               (juce::uint32) (m.getRawDataSize() > 2 ? m.getRawData()[2] : 0);
    return used;
}

bool DeckMidi::handle (const juce::MidiMessage& m)
{
    if (m.getRawDataSize() < 2) return false;
    int status = m.getRawData()[0];
    const int a = m.getRawData()[1], b = m.getRawDataSize() > 2 ? m.getRawData()[2] : 0;
    if (status >= 0xf0) return false;
    int value = b;
    if ((status & 0xf0) == 0x80)      // a note off is a note on with nothing
    {
        status = 0x90 | (status & 15);
        value = 0;
    }
    const bool note = (status & 0xf0) == 0x90, cc = (status & 0xf0) == 0xb0;
    if (! note && ! cc) return false;
    if (learning && (cc || value > 0))
    {
        const auto c = (DeckControl) learnControl.load();
        if (deckControlIsButton (c) || cc)
        {
            {
                const juce::ScopedLock sl (lock);
                map[status << 8 | a] = { learnDeck.load(), c };
            }
            learning = false;
            if (onTaught) onTaught();
            return true;
        }
    }
    Taught t;
    bool known = false;
    {
        const juce::ScopedLock sl (lock);
        if (auto it = map.find (status << 8 | a); it != map.end())
        {
            t = it->second;
            known = true;
        }
    }
    if (known)
    {
        act (t.deck, t.control, (float) value / 127.0f, value > 0,
             value >= 64                        ? (t.control == DeckControl::browse ? value - 128 : value - 64)
             : value == 0                       ? 0
             : t.control == DeckControl::browse ? value
                                                : value - 64);
        return true;
    }
    return flx && flxMessage (status, a, value);
}

void DeckMidi::act (int d, DeckControl c, float v, bool down, int relative)
{
    auto& s = decks.deck[juce::jlimit (0, kDecks - 1, d)];
    const auto press = [&] (DeckAct x, double value = 0)
    {
        if (down) decks.send (d, x, value);
    };
    switch (c)
    {
        case DeckControl::play: press (DeckAct::play); break;
        case DeckControl::cue: decks.send (d, down ? DeckAct::cueDown : DeckAct::cueUp); break;
        case DeckControl::sync: press (DeckAct::sync); break;
        case DeckControl::loopIn: press (DeckAct::loopIn); break;
        case DeckControl::loopOut: press (DeckAct::loopOut); break;
        case DeckControl::reloop: press (DeckAct::reloop); break;
        case DeckControl::loopHalf: press (DeckAct::scaleLoop, 0.5); break;
        case DeckControl::loopDouble: press (DeckAct::scaleLoop, 2); break;
        case DeckControl::headphones:
            if (down) s.headphones = ! s.headphones;
            break;
        case DeckControl::load:
            if (down && onLoad) onLoad (d);
            break;
        case DeckControl::tempo: s.tempo = std::abs (v - 0.5f) < 0.006f ? 0.0f : v * 2 - 1; break;
        case DeckControl::trim: s.trim = v; break;
        case DeckControl::high: s.high = v; break;
        case DeckControl::mid: s.mid = v; break;
        case DeckControl::low: s.low = v; break;
        case DeckControl::filter: s.filter = std::abs (v - 0.5f) < 0.012f ? 0.5f : v; break;
        case DeckControl::fader: s.fader = v; break;
        case DeckControl::touch:
            touching[d] = down;
            decks.send (d, DeckAct::touch, down ? 1 : 0);
            break;
        case DeckControl::turn:
            if (touching[d])
                decks.send (d, DeckAct::turn, relative * kPerTick);
            else
                decks.send (d, DeckAct::nudge, relative * 0.03);
            break;
        case DeckControl::hotCue1:
        case DeckControl::hotCue2:
        case DeckControl::hotCue3:
        case DeckControl::hotCue4: press (DeckAct::hotCue, (int) c - (int) DeckControl::hotCue1); break;
        case DeckControl::crossfader: decks.crossfader = v; break;
        case DeckControl::phonesMix: decks.phonesMix = v; break;
        case DeckControl::fxOn:
            if (down) decks.fxOn = ! decks.fxOn;
            break;
        case DeckControl::fxAmount: decks.fxAmount = v; break;
        case DeckControl::browse:
            if (onBrowse && relative != 0) onBrowse (relative > 0 ? 1 : -1);
            break;
        case DeckControl::jumpBack: press (DeckAct::beatJump, -kJumps[juce::jlimit (0, kJumpCount - 1, jumpSize[d].load())]); break;
        case DeckControl::jumpForward: press (DeckAct::beatJump, kJumps[juce::jlimit (0, kJumpCount - 1, jumpSize[d].load())]); break;
        case DeckControl::padMode:
            if (down)
            {
                static constexpr PadMode order[] = { PadMode::hotCue, PadMode::beatJump, PadMode::beatLoop, PadMode::padFx1, PadMode::padFx2, PadMode::keyShift };
                size_t i = 0;
                while (i < 6 && order[i] != padMode (d)) ++i;
                setPadMode (d, order[(i + 1) % 6]);
            }
            break;
        case DeckControl::pad1:
        case DeckControl::pad2:
        case DeckControl::pad3:
        case DeckControl::pad4:
        case DeckControl::pad5:
        case DeckControl::pad6:
        case DeckControl::pad7:
        case DeckControl::pad8: pad (d, (int) c - (int) DeckControl::pad1, down); break;
        case DeckControl::fxNext:
            if (down) decks.fxKind = (decks.fxKind + 1) % (int) Decks::fxList().size();
            break;
        case DeckControl::fxShorter:
            if (down) decks.fxBeat = std::max (0, decks.fxBeat - 1);
            break;
        case DeckControl::fxLonger:
            if (down) decks.fxBeat = std::min (Decks::kFxBeatCount - 1, decks.fxBeat + 1);
            break;
        case DeckControl::count: break;
    }
}

// What the DDJ-FLX4 sends. Channels one and two are the decks, seven the middle, five and six the effect, eight to eleven the pads.
bool DeckMidi::flxMessage (int status, int n, int v)
{
    const int ch = status & 15;
    const bool down = v > 0;
    if ((status & 0xf0) == 0x90)
    {
        if (ch < 2)
        {
            switch (n)
            {
                case 0x0b: act (ch, DeckControl::play, 0, down, 0); return true;
                case 0x0c: act (ch, DeckControl::cue, 0, down, 0); return true;
                case 0x48:      // with Shift: to the beginning
                    if (down) decks.send (ch, DeckAct::seek, 0);
                    return true;
                case 0x0e: decks.send (ch, DeckAct::reverse, down ? 1 : 0); return true;
                case 0x58: act (ch, DeckControl::sync, 0, down, 0); return true;
                case 0x60:
                    if (down)
                    {
                        auto& r = decks.deck[ch].range;
                        size_t i = 0;
                        while (i < 4 && std::abs (kRanges[i] - r.load()) > 0.001f) ++i;
                        r = kRanges[(i + 1) % 4];
                    }
                    return true;
                case 0x68:
                    if (down) decks.deck[ch].quantise = ! decks.deck[ch].quantise;
                    return true;
                case 0x10:      // held: a loop of four beats
                    act (ch, DeckControl::loopIn, 0, down, 0);
                    loopHeld[ch] = down ? std::max (1u, juce::Time::getMillisecondCounter()) : 0u;
                    return true;
                case 0x11: act (ch, DeckControl::loopOut, 0, down, 0); return true;
                case 0x4d: act (ch, DeckControl::reloop, 0, down, 0); return true;
                case 0x50:
                    if (down) decks.send (ch, DeckAct::reloop);
                    return true;
                case 0x51:      // without a loop: the cue before and after
                case 0x53:
                    if (decks.view[ch].looping)
                        act (ch, n == 0x51 ? DeckControl::loopHalf : DeckControl::loopDouble, 0, down, 0);
                    else if (down)
                        decks.send (ch, DeckAct::callCue, n == 0x51 ? -1 : 1);
                    return true;
                case 0x3e:
                    if (down) decks.send (ch, DeckAct::beatJump, -16);
                    return true;
                case 0x3d:
                    if (down) decks.send (ch, DeckAct::beatJump, 16);
                    return true;
                case 0x54: act (ch, DeckControl::headphones, 0, down, 0); return true;
                case 0x36:
                case 0x67: act (ch, DeckControl::touch, 0, down, 0); return true;
                default:
                    for (int m = 0; m < (int) PadMode::count; ++m)
                        if (n == kModeNotes[m])
                        {
                            if (down) setPadMode (ch, (PadMode) m);
                            return true;
                        }
                    return n == 0x3f || (n >= 0x1b && n <= 0x22) || (n >= 0x69 && n <= 0x6f) || n == 0x4c || n == 0x4e || n == 0x47 || n == 0x5c;
            }
        }
        if (ch == 4 || ch == 5)
        {
            const int count = (int) Decks::fxList().size();
            if (n == 0x47) act (0, DeckControl::fxOn, 0, down, 0);
            if (n == 0x43 && down) decks.fxOn = false;
            if (n == 0x63 && down) decks.fxKind = (decks.fxKind + 1) % count;
            if (n == 0x64 && down) decks.fxKind = (decks.fxKind + count - 1) % count;
            if (n == 0x4a) act (0, DeckControl::fxShorter, 0, down, 0);
            if (n == 0x4b) act (0, DeckControl::fxLonger, 0, down, 0);
            // the switch for one, two or both
            if (n == 0x10 || n == 0x11)
            {
                onlyOne[n - 0x10] = down;
                decks.fxTo = onlyOne[0] == onlyOne[1] ? 2 : onlyOne[0] ? 0 : 1;
            }
            if (n == 0x14 && down) decks.fxTo = 2;
            return true;
        }
        if (ch == 6)
        {
            if (n == 0x46 || n == 0x47) act (n - 0x46, DeckControl::load, 0, down, 0);
            if (n == 0x41 && down && onSecond) onSecond();
            return true;
        }
        if (ch >= 7 && ch <= 10)
        {
            // The pads say which mode they are in by the notes they send. When that changes the screen follows; when the
            // mode is changed on the screen, or by a button whose notes stay the same, the pads follow.
            const int d = (ch - 7) / 2, now = n >> 4;
            if (now >= (int) PadMode::count || (n & 15) > 7) return true;
            if (down && bank[d].exchange (now) != now) setPadMode (d, (PadMode) now);
            pad (d, n & 7, down, (ch - 7) % 2 == 1);
            return true;
        }
        return false;
    }
    // ---- knobs and faders, most of them in two halves
    const auto fine = [&] (int base) -> float
    {
        // the coarse half alone would jump about: once the fine half is known to come, it waits for it
        auto& c = coarse[status << 8 | base];
        if (n == base)
        {
            c = v;
            return finePart.count (status << 8 | base) != 0 ? -1.0f : (float) v / 127.0f;
        }
        finePart[status << 8 | base] = v;
        return (float) (c << 7 | v) / 16383.0f;
    };
    const auto set = [&] (int d, DeckControl c, float x)
    {
        if (x >= 0) act (d, c, x, false, 0);
        return true;
    };
    const auto is = [n] (int base) { return n == base || n == base + 32; };
    if (ch < 2)
    {
        if (is (0x00))
        {
            auto& c = coarse[status << 8];
            if (n == 0)
            {
                c = v;
                if (finePart.count (status << 8) != 0) return true;
            }
            else
                finePart[status << 8] = v;
            const int whole = c << 7 | (n == 0x20 ? v : c == 127 ? 127 : 0);
            decks.deck[ch].tempo = juce::jlimit (-1.0f, 1.0f, (float) (whole - 8192) / 8191.0f);
            return true;
        }
        if (is (0x04)) return set (ch, DeckControl::trim, fine (0x04));
        if (is (0x07)) return set (ch, DeckControl::high, fine (0x07));
        if (is (0x0b)) return set (ch, DeckControl::mid, fine (0x0b));
        if (is (0x0f)) return set (ch, DeckControl::low, fine (0x0f));
        if (is (0x13)) return set (ch, DeckControl::fader, fine (0x13));
        if (n == 0x22)
        {
            act (ch, DeckControl::turn, 0, false, v - 64);
            return true;
        }
        if (n == 0x21 || n == 0x23)      // the rim, or with the platter switched to pitch
        {
            decks.send (ch, DeckAct::nudge, (v - 64) * 0.03);
            return true;
        }
        if (n == 0x29)      // with Shift: quickly through the song
        {
            decks.send (ch, DeckAct::seek, std::max (0.0, decks.view[ch].position + (v - 64) * 0.1));
            return true;
        }
        return false;
    }
    if (ch == 6)
    {
        if (is (0x1f)) return set (0, DeckControl::crossfader, fine (0x1f));
        if (is (0x0c)) return set (0, DeckControl::phonesMix, fine (0x0c));
        if (is (0x17)) return set (0, DeckControl::filter, fine (0x17));
        if (is (0x18)) return set (1, DeckControl::filter, fine (0x18));
        if (n == 0x40 || n == 0x64)
        {
            act (0, DeckControl::browse, 0, false, v == 0 ? 0 : v < 64 ? v : v - 128);
            return true;
        }
        return false;
    }
    if (ch == 4 || ch == 5)
    {
        if (n == 0x02) decks.fxAmount = (float) v / 127.0f;
        return true;
    }
    return false;
}

void DeckMidi::light (int status, int note, bool on)
{
    auto& was = sent[status << 8 | note];
    if (was == (on ? 2 : 1)) return;
    was = on ? 2 : 1;
    if (sendOut) sendOut (juce::MidiMessage (status, note, on ? 127 : 0));
}

void DeckMidi::level (int status, int number, int value)
{
    auto& was = sent[status << 8 | number];
    if (was == value + 1) return;
    was = value + 1;
    if (sendOut) sendOut (juce::MidiMessage (status, number, value));
}

void DeckMidi::lights()
{
    for (int d = 0; d < kDecks; ++d)
        if (const auto since = loopHeld[d].load(); since != 0 && juce::Time::getMillisecondCounter() - since > 450)
        {
            loopHeld[d] = 0;
            decks.send (d, DeckAct::loopFrom, 4);
        }
    if (! sendOut) return;
    for (int d = 0; d < kDecks; ++d)
    {
        const auto& v = decks.view[d];
        const auto* t = decks.track (d);
        const int status = 0x90 + d, pads = 0x97 + d * 2;
        light (status, 0x0b, v.playing);
        light (status, 0x0c, t != nullptr && ! v.playing);
        light (status, 0x58, v.synced);
        light (status, 0x54, decks.deck[d].headphones);
        light (status, 0x4d, v.looping);
        light (0x9f, d, t != nullptr);
        const auto now = padMode (d);
        for (int m = 0; m < (int) PadMode::count; ++m)
        {
            light (status, kModeNotes[m], (int) now == m);
            if ((PadMode) m == PadMode::sampler) continue;
            // the notes the pads send now show what they do now
            const auto shows = m == bank[d] ? now : (PadMode) m;
            for (int i = 0; i < 8; ++i) light (pads, m << 4 | i, padLit (d, shows, i));
        }
        const float p = juce::jlimit (0.0f, 1.0f, v.peak.load());
        level (0xb0 + d, 0x02, p < 0.002f ? 0 : (int) (juce::jlimit (0.0f, 1.0f, 1 + 20 * std::log10 (p) / 40) * 127));
    }
    light (0x95, 0x47, decks.fxOn);
    light (0x94, 0x47, decks.fxOn);
}
}
