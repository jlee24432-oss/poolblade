// Any controller as a remote: Xbox 360, One and Series pads through XInput, everything else through Windows' joystick
// interface with a button map that can be taught. The two sources are the system's own: Gamepad_win.cpp.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace lb
{
enum class PadButton
{
    a,
    b,
    x,
    y,
    leftShoulder,
    rightShoulder,
    leftTrigger,
    rightTrigger,
    back,
    start,
    leftStick,
    rightStick,
    up,
    down,
    left,
    right,
    count
};
constexpr int kPadButtons = (int) PadButton::count;
const char* padButtonName (PadButton);

struct PadState
{
    bool connected = false;
    juce::String name;
    juce::uint32 buttons = 0;                  // by PadButton
    float lx = 0, ly = 0, rx = 0, ry = 0;      // right and up are positive
    bool is (PadButton b) const { return (buttons >> (int) b & 1u) != 0; }
};

struct PadSource
{
    virtual ~PadSource() = default;
    virtual PadState read() = 0;
};

// Raw button numbers of a non-XInput pad -> PadButton
using PadMap = std::array<int, kPadButtons>;
PadMap defaultPadMap (int vendor);
juce::String toString (const PadMap&);
PadMap padMapFrom (const juce::String&, const PadMap& fallback);

std::unique_ptr<PadSource> makeXInputSource();
class JoystickSource;
std::unique_ptr<PadSource> makeJoystickSource();

// Pads are read on a thread of their own, so a busy window never loses a press; everything is reported on the message thread.
class Gamepads final : private juce::Timer, private juce::AsyncUpdater
{
public:
    Gamepads();
    ~Gamepads() override;

    std::function<void (PadButton, bool down, bool repeated)> onButton;
    std::function<void (const PadState&, float seconds)> onAnalog;
    std::function<void (const PadState&)> onConnection;
    std::function<bool()> mayAct;      // false while another program is in front, unless the user allows it

    const PadState& state() const { return last; }
    void setSources (std::vector<std::unique_ptr<PadSource>>, bool threaded = false);      // tests put a fake one here
    juce::String report() const;                                                           // how quick it is, in words
    void poll (float seconds);                                                             // also called by the timer

    // teaching a generic pad: the next raw button pressed is reported
    void listenRaw (std::function<void (int)>);
    void setMap (const PadMap&);
    const PadMap& getMap() const { return map; }

private:
    void timerCallback() override;
    void handleAsyncUpdate() override;
    void start();
    void stop();
    void run();
    void drain();
    void step (const PadState&, float seconds, bool analog);
    void release();
    struct Seen
    {
        PadState state;
        double ms = 0;
    };
    std::thread thread;
    std::atomic<bool> quit { false };
    mutable std::mutex lock;      // what the thread saw
    std::vector<Seen> queue;
    Seen newest;
    double stepped = 0;
    juce::uint32 stale = 0;      // held since before the program was in front: not for it
    int way = 0;                 // of the left stick
    int presses = 0;
    double delays = 0, worst = 0;
    std::vector<std::unique_ptr<PadSource>> sources;
    PadState last;
    std::array<float, kPadButtons> held {};
    PadMap map;
};

// Shared with the sources.
namespace pad
{
// Round, so that slow diagonals are smooth and a push to one side stays straight.
void dead (float& x, float& y, float zone = 0.14f);
inline void set (PadState& s, PadButton b, bool on)
{
    if (on) s.buttons |= 1u << (int) b;
}
}
struct RawPad
{
    std::mutex lock;
    std::function<void (int)> listener;
    PadMap map;
    std::atomic<bool> taught { false };      // the user gave a map of their own: no guessing by the pad's maker
};
RawPad& rawPad();
}
