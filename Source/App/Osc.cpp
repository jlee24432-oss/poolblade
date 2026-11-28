#include "App/Osc.h"
#include "App/Studio.h"
#include <cmath>

namespace lb
{
namespace
{
// a number from an argument, int or float; NaN when it is neither
float number (const juce::OSCMessage& m, int i)
{
    if (i >= m.size()) return std::numeric_limits<float>::quiet_NaN();
    const auto& a = m[i];
    if (a.isFloat32()) return a.getFloat32();
    if (a.isInt32()) return (float) a.getInt32();
    return std::numeric_limits<float>::quiet_NaN();
}
// a button: pressed with no argument or above one half; a release (0) does nothing
bool pressed (const juce::OSCMessage& m)
{
    const float v = number (m, 0);
    return m.isEmpty() || (std::isfinite (v) && v > 0.5f);
}
// a velocity: 0..1, or a MIDI velocity 0..127
float velocity (float v)
{
    return v > 1 ? juce::jlimit (0.0f, 1.0f, v / 127.0f) : juce::jlimit (0.0f, 1.0f, v);
}
}

OscControl::OscControl (Studio& s) : studio (s)
{
    receiver.addListener (this);
}

OscControl::~OscControl()
{
    stop();
    receiver.removeListener (this);
}

const juce::StringArray& OscControl::addresses()
{
    static const juce::StringArray a {
        "/loopblade/play, /loopblade/stop, /loopblade/record, /loopblade/loop: a press (no value, or above 0.5)",
        "/loopblade/tempo 128: beats per minute",
        "/loopblade/track/1/volume 0.8, .../pan -0.5, .../mute 1, .../solo 1: tracks after the master, from 1",
        "/loopblade/master/volume 0.8: the fader, 0 to 1",
        "/loopblade/pad/1 0.9: plays the first channel of the rack at its own pitch; 0 lets go",
        "/loopblade/channel/1/note 60 100: a note on a channel of the rack; velocity 0 lets go",
        "/loopblade/scene/1: launches a scene",
        "/loopblade/macro/1 0.5: knob 1 of 8, as a MiniLab's knobs: a rack's macros, else the selected instrument",
        "/loopblade/param 12 3 0.5: device 12, its control 3, to 0.5",
        "/loopblade/select/track 2, /loopblade/select/channel 2",
        "/loopblade/motion/build (wobble, pump, drop, evolve, glitch, tension, openup, darken): on the selected track",
        "/loopblade/undo, /loopblade/redo",
        "Answers, when a port is given: /loopblade/playing 1, /loopblade/tempo 128, /loopblade/beat 17.5",
    };
    return a;
}

juce::String OscControl::start (int port, bool network, const juce::String& replyHost, int replyPort)
{
    stop();
    if (port < 1024 || port > 65535) return "OSC needs a port from 1024 to 65535";
    auto s = std::make_unique<juce::DatagramSocket> (false);
    // on this computer alone unless the network is allowed: nothing from outside reaches it by surprise
    if (! s->bindToPort (port, network ? juce::String() : juce::String ("127.0.0.1"))) return "Port " + juce::String (port) + " is in use by another program";
    if (! receiver.connectToSocket (*s)) return "OSC could not listen on port " + juce::String (port);
    socket = std::move (s);
    listening = port;
    if (replyPort > 0)
    {
        // answered from this computer alone too, unless the network is allowed
        replySocket = std::make_unique<juce::DatagramSocket> (false);
        replying = replySocket->bindToPort (0, network ? juce::String() : juce::String ("127.0.0.1"))
                   && sender.connectToSocket (*replySocket, replyHost.isEmpty() ? juce::String ("127.0.0.1") : replyHost, replyPort);
    }
    toldPlaying = -1;      // not told yet: told at the first moment, whatever it is then
    wasBpm = 0;
    startTimerHz (10);
    return {};
}

void OscControl::stop()
{
    stopTimer();
    receiver.disconnect();
    sender.disconnect();
    replySocket.reset();
    socket.reset();
    replying = false;
    listening = 0;
}

void OscControl::oscMessageReceived (const juce::OSCMessage& m)
{
    ++received;
    last = m.getAddressPattern().toString();
    if (handle (m)) ++understood;
}

void OscControl::oscBundleReceived (const juce::OSCBundle& b)
{
    for (auto& e : b)
    {
        if (e.isMessage()) oscMessageReceived (e.getMessage());
        if (e.isBundle()) oscBundleReceived (e.getBundle());
    }
}

bool OscControl::handle (const juce::OSCMessage& m)
{
    auto parts = juce::StringArray::fromTokens (m.getAddressPattern().toString().toLowerCase(), "/", "");
    parts.removeEmptyStrings();
    if (parts.size() < 2 || parts[0] != "loopblade") return false;
    const auto what = parts[1];
    const float v = number (m, 0);
    const auto& p = studio.doc.get();
    const auto trackAt = [&] (int n) -> Id { return n >= 1 && n < (int) p.tracks.size() ? p.tracks[(size_t) n].id : 0; };
    const auto channelAt = [&] (int n) -> const Channel* { return n >= 1 && n <= (int) p.channels.size() ? &p.channels[(size_t) n - 1] : nullptr; };
    if (parts.size() == 2)
    {
        if (what == "play")
        {
            if (pressed (m) && ! studio.engine.isPlaying()) studio.togglePlay();
            return true;
        }
        if (what == "stop")
        {
            if (pressed (m)) studio.stop();
            return true;
        }
        if (what == "record" || what == "loop" || what == "undo" || what == "redo")
        {
            if (pressed (m)) studio.surfaces.run (what == "record" ? Command::record : what == "loop" ? Command::loop : what == "undo" ? Command::undo : Command::redo);
            return true;
        }
        if (what == "tempo" && std::isfinite (v))
        {
            const double bpm = juce::jlimit ((double) kMinBpm, (double) kMaxBpm, (double) v);
            studio.doc.edit ("Tempo", [bpm] (Project& q) { q.bpm = bpm; }, "tempo");
            return true;
        }
        if (what == "param" && m.size() >= 3)
        {
            const float id = number (m, 0), param = number (m, 1), value = number (m, 2);
            if (! std::isfinite (id) || ! std::isfinite (param) || ! std::isfinite (value) || p.device ((Id) id) == nullptr) return false;
            studio.setTarget ({ Target::Kind::device, (Id) id, (int) param }, juce::jlimit (0.0f, 1.0f, value), true);
            return true;
        }
        return false;
    }
    const int n = parts[2].getIntValue();
    if (what == "track" && parts.size() == 4 && std::isfinite (v))
    {
        const Id id = trackAt (n);
        if (id == 0) return false;
        const auto& prop = parts[3];
        if (prop == "volume") studio.setTarget ({ Target::Kind::trackGain, id, 0 }, juce::jlimit (0.0f, 1.0f, v), true);
        else if (prop == "pan") studio.setTarget ({ Target::Kind::trackPan, id, 0 }, juce::jlimit (0.0f, 1.0f, v * 0.5f + 0.5f), true);
        else if (prop == "mute" || prop == "solo")
            studio.doc.edit (prop == "mute" ? "Mute" : "Solo",
                             [id, on = v > 0.5f, mute = prop == "mute"] (Project& q)
                             {
                                 if (auto* t = q.track (id)) (mute ? t->mute : t->solo) = on;
                             });
        else
            return false;
        return true;
    }
    if (what == "master" && parts[2] == "volume" && std::isfinite (v))
    {
        studio.setTarget ({ Target::Kind::trackGain, 1, 0 }, juce::jlimit (0.0f, 1.0f, v), true);
        return true;
    }
    if (what == "pad" && std::isfinite (v))
    {
        // as a MiniLab pad: the channel at its own pitch
        auto* c = channelAt (n);
        if (c == nullptr) return false;
        if (v > 0) studio.engine.noteOn (c->id, c->rootKey, velocity (v));
        else studio.engine.noteOff (c->id, c->rootKey);
        return true;
    }
    if (what == "channel" && parts.size() == 4 && parts[3] == "note" && m.size() >= 2)
    {
        auto* c = channelAt (n);
        const float key = number (m, 0), vel = number (m, 1);
        if (c == nullptr || ! std::isfinite (key) || ! std::isfinite (vel)) return false;
        if (vel > 0) studio.engine.noteOn (c->id, juce::jlimit (0, 127, (int) key), velocity (vel));
        else studio.engine.noteOff (c->id, juce::jlimit (0, 127, (int) key));
        return true;
    }
    if (what == "scene" && n >= 1)
    {
        if (pressed (m)) studio.launchScene (n - 1);
        return true;
    }
    if (what == "macro" && n >= 1 && n <= 8 && std::isfinite (v))
    {
        studio.macroKnob (n - 1, juce::jlimit (0.0f, 1.0f, v));
        return true;
    }
    if (what == "select" && parts.size() == 3 && std::isfinite (v))
    {
        if (parts[2] == "track" && trackAt ((int) v) != 0) studio.selectTrack (trackAt ((int) v));
        else if (parts[2] == "channel" && channelAt ((int) v) != nullptr) studio.selectChannel (channelAt ((int) v)->id);
        else return false;
        return true;
    }
    if (what == "motion" && parts.size() == 3)
    {
        for (int g = 0; g < (int) motion::Gesture::count; ++g)
            if (juce::String (motion::gestureName ((motion::Gesture) g)).removeCharacters (" ").equalsIgnoreCase (parts[2]))
            {
                if (! pressed (m) && m.size() > 0 && v <= 0.5f) return true;
                const auto [from, to] = studio.motionSpan (-1);
                studio.applyMotion (motion::gestureName ((motion::Gesture) g),
                                    motion::gesture ((motion::Gesture) g, studio.motionControls (studio.track), from, to, 0.7f, (juce::uint32) juce::Time::currentTimeMillis()), from, to);
                return true;
            }
        return false;
    }
    return false;
}

void OscControl::timerCallback()
{
    if (! replying) return;
    const bool playing = studio.engine.isPlaying();
    if ((int) playing != toldPlaying)
    {
        toldPlaying = (int) playing;
        sender.send (juce::OSCAddressPattern ("/loopblade/playing"), playing ? 1.0f : 0.0f);      // floats: what most OSC apps expect
    }
    if (const double bpm = studio.doc.get().bpm; bpm != wasBpm)
    {
        wasBpm = bpm;
        sender.send (juce::OSCAddressPattern ("/loopblade/tempo"), (float) bpm);
    }
    if (playing) sender.send (juce::OSCAddressPattern ("/loopblade/beat"), (float) studio.engine.getBeat());
}
}
