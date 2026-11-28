// OSC: other programs, phones and tablets (TouchOSC, Open Stage Control, a Max or Pure Data patch...) play and mix
// Loopblade over the network. Off until it is turned on in Settings > MIDI. It listens on one UDP port, on this computer
// alone unless the network is allowed, and can answer on another with what changed (playing, tempo, where the song is).
// Messages are handled on the window's thread, as a click would be: each change is a step to undo.
#pragma once
#include <juce_osc/juce_osc.h>

namespace lb
{
class Studio;

class OscControl final : private juce::OSCReceiver::Listener<juce::OSCReceiver::MessageLoopCallback>, private juce::Timer
{
public:
    explicit OscControl (Studio&);
    ~OscControl() override;
    // Empty when listening. network: from other devices too, not only this computer. replyPort 0: no answers.
    juce::String start (int port, bool network, const juce::String& replyHost, int replyPort);
    void stop();
    bool isListening() const { return socket != nullptr; }
    int port() const { return listening; }
    static const juce::StringArray& addresses();      // what it understands, in words
    // for the window and tests
    int received = 0, understood = 0;
    juce::String last;
    bool handle (const juce::OSCMessage&);      // true when understood

private:
    void oscMessageReceived (const juce::OSCMessage&) override;
    void oscBundleReceived (const juce::OSCBundle&) override;
    void timerCallback() override;
    Studio& studio;
    std::unique_ptr<juce::DatagramSocket> socket, replySocket;
    juce::OSCReceiver receiver;
    juce::OSCSender sender;
    bool replying = false;
    double wasBpm = 0;
    int listening = 0, toldPlaying = -1;
};
}
