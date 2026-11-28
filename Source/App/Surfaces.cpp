#include "App/Surfaces.h"
#include "App/Studio.h"

namespace lb
{
const char* portRoleName (PortRole r)
{
    static const char* n[] = { "Play instruments", "Mixer surface (Mackie Control)", "Commands only", "Off", "MiniLab 3: pads play the channel rack" };
    return n[juce::jlimit (0, 4, (int) r)];
}

bool isMiniLab (const juce::String& port)
{
    return port.removeCharacters (" _-").containsIgnoreCase ("minilab3");
}

PortRole defaultRole (const juce::String& port)
{
    if (! isMiniLab (port)) return PortRole::play;
    return port.containsIgnoreCase ("MCU") || port.containsIgnoreCase ("HUI") ? PortRole::mackie : PortRole::miniLab;
}

const char* commandName (Command c)
{
    static const char* n[] = { "None",
                               "Play / stop",
                               "Stop",
                               "Record",
                               "Loop",
                               "Metronome",
                               "Undo",
                               "Redo",
                               "Save",
                               "Next blade",
                               "Previous blade",
                               "Next pattern",
                               "Previous pattern",
                               "Next channel",
                               "Previous channel",
                               "Open the plug-in",
                               "Tap tempo",
                               "Song or pattern",
                               "Stop all clips",
                               "Back to arrangement",
                               "Silence everything",
                               "Launch scene 1",
                               "Launch scene 2",
                               "Launch scene 3",
                               "Launch scene 4",
                               "Launch scene 5",
                               "Launch scene 6",
                               "Launch scene 7",
                               "Launch scene 8" };
    static_assert (sizeof (n) / sizeof (n[0]) == (size_t) Command::count);
    return n[juce::jlimit (0, (int) Command::count - 1, (int) c)];
}

juce::String CommandBinding::text() const
{
    return (note ? juce::MidiMessage::getMidiNoteName (number, true, true, 3) + " (note " + juce::String (number) + ")" : "Controller " + juce::String (number)) + ", channel " +
           juce::String (channel);
}

Surfaces::Surfaces (Studio& s) : studio (s)
{
    load();
}
Surfaces::~Surfaces()
{
    cancelPendingUpdate();
}

void Surfaces::load()
{
    for (auto& line : juce::StringArray::fromLines (studio.settings.getValue ("midiPorts")))
    {
        const auto name = line.upToLastOccurrenceOf ("=", false, false);
        if (name.isNotEmpty()) roles[name] = (PortRole) juce::jlimit (0, 4, line.fromLastOccurrenceOf ("=", false, false).getIntValue());
    }
    for (auto& line : juce::StringArray::fromLines (studio.settings.getValue ("midiCommands")))
    {
        const auto w = juce::StringArray::fromTokens (line, ",", "");
        if (w.size() != 4) continue;
        CommandBinding b;
        b.note = w[0] == "n";
        b.channel = juce::jlimit (1, 16, w[1].getIntValue());
        b.number = juce::jlimit (0, 127, w[2].getIntValue());
        b.command = (Command) juce::jlimit (0, (int) Command::count - 1, w[3].getIntValue());
        if (b.command != Command::none && list.size() < 256) list.push_back (b);
    }
}

void Surfaces::store()
{
    juce::StringArray ports, commands;
    {
        const juce::ScopedLock sl (lock);
        for (auto& [n, r] : roles) ports.add (n + "=" + juce::String ((int) r));
        for (auto& b : list)
            commands.add (juce::String (b.note ? "n" : "c") + "," + juce::String (b.channel) + "," + juce::String (b.number) + "," + juce::String ((int) b.command));
    }
    studio.settings.setValue ("midiPorts", ports.joinIntoString ("\n"));
    studio.settings.setValue ("midiCommands", commands.joinIntoString ("\n"));
    if (onChanged) onChanged();
}

PortRole Surfaces::role (const juce::String& port) const
{
    const juce::ScopedLock sl (lock);
    auto it = roles.find (port);
    return it == roles.end() ? defaultRole (port) : it->second;
}

void Surfaces::setRole (const juce::String& port, PortRole r)
{
    {
        const juce::ScopedLock sl (lock);
        roles[port] = r;
    }
    sent.clear();
    store();
}

void Surfaces::bind (const CommandBinding& b)
{
    {
        const juce::ScopedLock sl (lock);
        std::erase_if (list, [&] (auto& x) { return x.note == b.note && x.channel == b.channel && x.number == b.number; });
        list.push_back (b);
    }
    store();
}

void Surfaces::unbind (int i)
{
    {
        const juce::ScopedLock sl (lock);
        if (i >= 0 && i < (int) list.size()) list.erase (list.begin() + i);
    }
    store();
}

void Surfaces::learn (Command c)
{
    const juce::ScopedLock sl (lock);
    learnFor = c;
}

double Surfaces::lastActivity (const juce::String& port) const
{
    const juce::ScopedLock sl (lock);
    auto it = activity.find (port);
    return it == activity.end() ? 0 : it->second;
}

juce::String Surfaces::lastMessage() const
{
    const juce::ScopedLock sl (lock);
    return last;
}

bool Surfaces::incoming (const juce::String& port, const juce::MidiMessage& m)
{
    if (m.isActiveSense() || m.isMidiClock()) return true;
    const juce::ScopedLock sl (lock);
    activity[port] = juce::Time::getMillisecondCounterHiRes();
    last = port + ": " + m.getDescription();
    auto it = roles.find (port);
    const auto r = it == roles.end() ? defaultRole (port) : it->second;
    if (r == PortRole::off) return true;
    const bool isPad = m.isNoteOnOrOff(), isKnob = m.isController();
    const bool learns = learnFor != Command::none && (m.isNoteOn() || isKnob) && r != PortRole::mackie;
    const bool bound = std::any_of (list.begin(), list.end(), [&] (auto& b)
                                    { return (b.note ? isPad && m.getNoteNumber() == b.number : isKnob && m.getControllerNumber() == b.number) && m.getChannel() == b.channel; });
    // a MiniLab's pads play the channel rack: straight to the engine, from this thread
    if (r == PortRole::miniLab && isPad && ! learns && ! bound && m.getChannel() == 10 && m.getNoteNumber() >= kMiniLabFirstPad
        && m.getNoteNumber() < kMiniLabFirstPad + kMiniLabPads)
    {
        studio.engine.padIn (m.getNoteNumber() - kMiniLabFirstPad, m);
        return true;
    }
    // its knobs, faders and encoder go to the window's thread; the mod wheel, sustain and the strips play the instrument
    const auto ownCc = [] (int cc)
    {
        return std::find (std::begin (kMiniLabKnobs), std::end (kMiniLabKnobs), cc) != std::end (kMiniLabKnobs)
               || std::find (std::begin (kMiniLabFaders), std::end (kMiniLabFaders), cc) != std::end (kMiniLabFaders) || cc == kMiniLabTurn || cc == kMiniLabShiftTurn
               || cc == kMiniLabPress || cc == kMiniLabShiftPress;
    };
    const bool miniLabControl = r == PortRole::miniLab && isKnob && ownCc (m.getControllerNumber());
    if (learns || bound || r == PortRole::mackie || miniLabControl)
    {
        if (queue.size() < 2000) queue.emplace_back (port, m);
        triggerAsyncUpdate();
        return true;
    }
    return r == PortRole::commands;
}

void Surfaces::handleAsyncUpdate()
{
    std::vector<std::pair<juce::String, juce::MidiMessage>> got;
    {
        const juce::ScopedLock sl (lock);
        got.swap (queue);
    }
    for (auto& [port, m] : got) handle (port, m);
}

void Surfaces::handle (const juce::String& port, const juce::MidiMessage& m)
{
    if (role (port) == PortRole::mackie)
    {
        handleMackie (m);
        return;
    }
    if (learnFor != Command::none && (m.isNoteOn() || m.isController()))
    {
        CommandBinding b;
        b.note = m.isNoteOn();
        b.channel = m.getChannel();
        b.number = b.note ? m.getNoteNumber() : m.getControllerNumber();
        {
            const juce::ScopedLock sl (lock);
            b.command = learnFor;
            learnFor = Command::none;
        }
        bind (b);
        studio.toast (b.text() + " now does: " + commandName (b.command));
        return;
    }
    if (role (port) == PortRole::miniLab && m.isController()
        && std::none_of (list.begin(), list.end(), [&] (auto& b) { return ! b.note && b.number == m.getControllerNumber() && b.channel == m.getChannel(); }))
    {
        handleMiniLab (m);
        return;
    }
    const auto copy = list;
    for (auto& b : copy)
    {
        if (b.channel != m.getChannel()) continue;
        if (b.note ? m.isNoteOn() && m.getNoteNumber() == b.number : m.isController() && m.getControllerNumber() == b.number && m.getControllerValue() >= 64) run (b.command);
    }
}

void Surfaces::run (Command c)
{
    auto step = [] (auto& items, Id now, int by, auto idOf) -> Id
    {
        const int n = (int) items.size();
        for (int i = 0; i < n; ++i)
            if (idOf (items[(size_t) i]) == now) return idOf (items[(size_t) ((i + by + n) % n)]);
        return n > 0 ? idOf (items[0]) : 0;
    };
    const auto& p = studio.doc.get();
    switch (c)
    {
        case Command::none:
        case Command::count: break;
        case Command::play: studio.togglePlay(); break;
        case Command::stop: studio.stop(); break;
        case Command::record: studio.setRecording (! studio.isRecording()); break;
        case Command::loop: studio.doc.edit ("Loop", [] (Project& q) { q.loop = ! q.loop; }); break;
        case Command::metronome:
            studio.setMetronome (! studio.engine.getMetronome());
            studio.changed();
            break;
        case Command::undo: studio.doc.undo(); break;
        case Command::redo: studio.doc.redo(); break;
        case Command::nextPattern: studio.selectPattern (step (p.patterns, studio.pattern, 1, [] (auto& x) { return x->id; })); break;
        case Command::previousPattern: studio.selectPattern (step (p.patterns, studio.pattern, -1, [] (auto& x) { return x->id; })); break;
        case Command::nextChannel: studio.selectChannel (step (p.channels, studio.channel, 1, [] (auto& x) { return x.id; })); break;
        case Command::previousChannel: studio.selectChannel (step (p.channels, studio.channel, -1, [] (auto& x) { return x.id; })); break;
        case Command::openPlugin:
            if (auto* ch = studio.selectedChannel()) studio.openEditor (ch->inst.id);
            break;
        case Command::tapTempo:
        {
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (! taps.empty() && now - taps.back() > 2500) taps.clear();
            taps.push_back (now);
            if (taps.size() > 8) taps.erase (taps.begin());
            if (taps.size() >= 3)
            {
                const double bpm = 60000.0 * (double) (taps.size() - 1) / (taps.back() - taps.front());
                if (bpm >= kMinBpm && bpm <= kMaxBpm) studio.doc.edit ("Tap tempo", [bpm] (Project& q) { q.bpm = std::round (bpm * 10) / 10; }, "tap");
            }
            break;
        }
        case Command::songMode: studio.setSongMode (! studio.isSongMode()); break;
        case Command::stopClips:
            for (auto& l : p.lanes) studio.engine.launch (l.id, 0);
            break;
        case Command::backToArrangement: studio.engine.backToArrangement(); break;
        case Command::panic: studio.engine.panic(); break;
        case Command::save:
        case Command::nextBlade:
        case Command::previousBlade:
            if (onWindowCommand) onWindowCommand (c);
            break;
        default: studio.launchScene ((int) c - (int) Command::scene1);
    }
}

// ================================================================ MiniLab 3
void Surfaces::handleMiniLab (const juce::MidiMessage& m)
{
    const int cc = m.getControllerNumber(), v = m.getControllerValue();
    const bool knob = std::find (std::begin (kMiniLabKnobs), std::end (kMiniLabKnobs), cc) != std::end (kMiniLabKnobs);
    // its knobs, a control being learned, or one taught before: as from any keyboard
    if (knob || studio.isLearning() || studio.hasBinding (cc))
    {
        studio.controllerMoved (cc, (float) v / 127.0f);
        return;
    }
    for (int i = 0; i < 4; ++i)
        if (kMiniLabFaders[i] == cc)
        {
            // the first four tracks of the mixer, after the master
            int n = 0;
            for (auto& t : studio.doc.get().tracks)
                if (t.id != 1 && ! t.isReturn && n++ == i)
                {
                    studio.setTarget ({ Target::Kind::trackGain, t.id, 0 }, (float) v / 127.0f, true);
                    return;
                }
            return;
        }
    // the big encoder sends how far it turned: above 64 one way, below the other
    const int turn = v > 64 ? 1 : v < 64 ? -1 : 0;
    if (cc == kMiniLabTurn && turn != 0) run (turn > 0 ? Command::nextChannel : Command::previousChannel);
    if (cc == kMiniLabShiftTurn && turn != 0) run (turn > 0 ? Command::nextPattern : Command::previousPattern);
    if (cc == kMiniLabPress && v > 0) run (Command::openPlugin);
    if (cc == kMiniLabShiftPress && v > 0) run (Command::songMode);
}

// ================================================================ Mackie Control
void Surfaces::handleMackie (const juce::MidiMessage& m)
{
    const auto& tracks = studio.doc.get().tracks;
    // strips show the tracks after the master, which has its own fader
    auto stripTrack = [&] (int strip) -> Id
    {
        const int i = 1 + bankStart + strip;
        return i < (int) tracks.size() ? tracks[(size_t) i].id : 0;
    };
    if (m.isPitchWheel())
    {
        const int strip = m.getChannel() - 1;
        const Id id = strip == 8 ? 1 : strip < 8 ? stripTrack (strip) : 0;
        if (id == 0) return;
        touched[strip] = juce::Time::getMillisecondCounterHiRes();
        studio.setTarget ({ Target::Kind::trackGain, id, 0 }, (float) m.getPitchWheelValue() / 16383.0f, true);
    }
    else if (m.isController() && m.getControllerNumber() >= 16 && m.getControllerNumber() < 24)
    {
        const Id id = stripTrack (m.getControllerNumber() - 16);
        if (id == 0) return;
        const int v = m.getControllerValue(), d = (v & 0x40) != 0 ? -(v & 0x3f) : v;
        const Target t { Target::Kind::trackPan, id, 0 };
        studio.setTarget (t, juce::jlimit (0.0f, 1.0f, studio.targetValue (t) + (float) d * 0.01f), true);
    }
    else if (m.isNoteOn())
    {
        const int n = m.getNoteNumber();
        if (n >= 8 && n < 32)
        {
            const Id id = stripTrack (n % 8);
            if (id == 0) return;
            if (n >= 24)
                studio.selectTrack (id);
            else
                studio.doc.edit (n >= 16 ? "Mute" : "Solo",
                                 [=] (Project& p)
                                 {
                                     auto* t = p.track (id);
                                     auto& flag = n >= 16 ? t->mute : t->solo;
                                     flag = ! flag;
                                 });
        }
        else if (n == 46)
            bankStart = std::max (0, bankStart - 8);
        else if (n == 47)
            bankStart = std::min (std::max (0, (int) tracks.size() - 2), bankStart + 8);
        else if (n == 94)
            studio.togglePlay();
        else if (n == 93)
            studio.stop();
        else if (n == 95)
            run (Command::record);
        else if (n == 86)
            run (Command::loop);
        else if (n == 91 || n == 92)
        {
            const double bar = studio.doc.get().beatsPerBar;
            studio.engine.seek (std::max (0.0, (std::floor (studio.engine.getBeat() / bar + 1e-6) + (n == 92 ? 1 : -1)) * bar));
        }
        else if (n == 81)
            run (Command::undo);
        else if (n == 80 && onWindowCommand)
            onWindowCommand (Command::save);
    }
}

void Surfaces::tick()
{
    std::vector<juce::String> ports;
    {
        const juce::ScopedLock sl (lock);
        for (auto& [n, r] : roles)
            if (r == PortRole::mackie) ports.push_back (n);
    }
    if (ports.empty()) return;
    const auto& tracks = studio.doc.get().tracks;
    auto tell = [&] (int key, int value, const juce::MidiMessage& m)
    {
        if (auto it = sent.find (key); it != sent.end() && it->second == value) return;
        sent[key] = value;
        for (auto& port : ports)
        {
            if (sendOut)
            {
                sendOut (port, m);
                continue;
            }
            auto& out = outs[port];
            if (! out)
                for (auto& d : juce::MidiOutput::getAvailableDevices())
                    if (d.name == port) out = juce::MidiOutput::openDevice (d.identifier);
            if (out) out->sendMessageNow (m);
        }
    };
    const double now = juce::Time::getMillisecondCounterHiRes();
    auto light = [&] (int note, bool on) { tell (note, on ? 127 : 0, juce::MidiMessage::noteOn (1, note, (juce::uint8) (on ? 127 : 0))); };
    for (int s = 0; s < 9; ++s)
    {
        const int i = s == 8 ? 0 : 1 + bankStart + s;
        const auto* t = i < (int) tracks.size() ? &tracks[(size_t) i] : nullptr;
        const int v = t != nullptr ? (int) std::lround (gainToFader (t->gain) * 16383) : 0;
        if (now - touched[s] > 400) tell (1000 + s, v, juce::MidiMessage::pitchWheel (s + 1, v));      // never fight a finger
        if (s < 8)
        {
            light (8 + s, t != nullptr && t->solo);
            light (16 + s, t != nullptr && t->mute);
            light (24 + s, t != nullptr && t->id == studio.track);
        }
    }
    light (94, studio.engine.isPlaying());
    light (93, ! studio.engine.isPlaying());
    light (95, studio.isRecording());
    light (86, studio.doc.get().loop);
}
}
