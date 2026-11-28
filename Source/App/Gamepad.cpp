#include "App/Gamepad.h"
#include "Core/Os.h"

namespace lb
{
const char* padButtonName (PadButton b)
{
    static const char* names[] = { "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Back", "Start", "Left stick", "Right stick", "Up", "Down", "Left", "Right" };
    return names[juce::jlimit (0, kPadButtons - 1, (int) b)];
}

PadMap defaultPadMap (int vendor)
{
    if (vendor == 0x054c) return { 1, 2, 0, 3, 4, 5, 6, 7, 8, 9, 10, 11, -1, -1, -1, -1 };      // DualShock 4, DualSense
    if (vendor == 0x057e) return { 1, 0, 3, 2, 4, 5, 6, 7, 8, 9, 10, 11, -1, -1, -1, -1 };      // Switch Pro: face buttons sit the other way round
    return { 0, 1, 2, 3, 4, 5, -2, -2, 6, 7, 8, 9, -1, -1, -1, -1 };                            // the order Windows gives most pads
}

juce::String toString (const PadMap& m)
{
    juce::StringArray a;
    for (int v : m) a.add (juce::String (v));
    return a.joinIntoString (",");
}

PadMap padMapFrom (const juce::String& s, const PadMap& fallback)
{
    const auto a = juce::StringArray::fromTokens (s, ",", "");
    if (a.size() != kPadButtons) return fallback;
    PadMap m {};
    for (int i = 0; i < kPadButtons; ++i) m[(size_t) i] = juce::jlimit (-2, 31, a[i].getIntValue());
    return m;
}

RawPad& rawPad()
{
    static RawPad r;
    static const bool ready = [] { return r.map = defaultPadMap (0), true; }();
    juce::ignoreUnused (ready);
    return r;
}

void pad::dead (float& x, float& y, float zone)
{
    const float m = std::sqrt (x * x + y * y);
    if (m < zone)
    {
        x = y = 0;
        return;
    }
    const float k = std::min (1.0f, (m - zone) / (0.97f - zone)) / m;
    x = juce::jlimit (-1.0f, 1.0f, x * k);
    y = juce::jlimit (-1.0f, 1.0f, y * k);
}

namespace
{
using pad::set;
constexpr int kReadMs = 4;
}

Gamepads::Gamepads() : map (rawPad().map)
{
    sources.push_back (makeXInputSource());
    sources.push_back (makeJoystickSource());
    start();
}

Gamepads::~Gamepads()
{
    stop();
    const std::lock_guard<std::mutex> l (rawPad().lock);
    rawPad().listener = nullptr;
}

void Gamepads::start()
{
    quit = false;
    thread = std::thread ([this] { run(); });
    startTimerHz (100);
}

void Gamepads::stop()
{
    quit = true;
    if (thread.joinable()) thread.join();
    stopTimer();
    cancelPendingUpdate();
    queue.clear();
}

void Gamepads::setSources (std::vector<std::unique_ptr<PadSource>> s, bool threaded)
{
    stop();
    sources = std::move (s);
    newest = {};
    if (threaded) start();
}

void Gamepads::listenRaw (std::function<void (int)> f)
{
    const std::lock_guard<std::mutex> l (rawPad().lock);
    rawPad().listener = std::move (f);
}

void Gamepads::setMap (const PadMap& m)
{
    map = m;
    const std::lock_guard<std::mutex> l (rawPad().lock);
    rawPad().map = m;
    rawPad().taught = true;
}

// The reading thread.
void Gamepads::run()
{
    os::paceThisThread (os::Pace::aboveNormal);
    while (! quit)
    {
        PadState now;
        for (auto& s : sources)      // XInput first: an Xbox pad also shows up as a plain joystick
        {
            now = s->read();
            if (now.connected) break;
        }
        const double ms = juce::Time::getMillisecondCounterHiRes();
        bool tell = false;
        {
            const std::lock_guard<std::mutex> l (lock);
            tell = now.connected != newest.state.connected || now.buttons != newest.state.buttons;
            newest = { now, ms };
            // full only when the window has not moved for many seconds
            if (tell && queue.size() < 256) queue.push_back (newest);
        }
        if (tell) triggerAsyncUpdate();
        // nothing connected: look twice a second, and leave quickly when asked
        for (int i = 0; i < (now.connected ? 1 : 25) && ! quit; ++i) juce::Thread::sleep (now.connected ? kReadMs : 20);
    }
}

void Gamepads::handleAsyncUpdate()
{
    drain();
}

// Every change in order, however many came while the window was busy.
void Gamepads::drain()
{
    std::vector<Seen> todo;
    {
        const std::lock_guard<std::mutex> l (lock);
        todo.swap (queue);
    }
    for (auto& s : todo)
    {
        const double late = juce::Time::getMillisecondCounterHiRes() - s.ms;
        if ((s.state.buttons & ~last.buttons) != 0)
        {
            ++presses;
            delays += late;
            worst = std::max (worst, late);
        }
        const float dt = stepped > 0 ? (float) juce::jlimit (0.0, 0.1, (s.ms - stepped) * 0.001) : 0.0f;
        stepped = std::max (stepped, s.ms);
        step (s.state, dt, false);
    }
}

void Gamepads::timerCallback()
{
    drain();
    Seen now;
    {
        const std::lock_guard<std::mutex> l (lock);
        if (! queue.empty()) return;      // just came: in order, next time
        now = newest;
    }
    if (! now.state.connected && ! last.connected) return;
    const double ms = juce::Time::getMillisecondCounterHiRes();
    const float dt = stepped > 0 ? (float) juce::jlimit (0.0, 0.1, (ms - stepped) * 0.001) : 0.01f;
    stepped = ms;
    step (now.state, dt, true);
}

void Gamepads::poll (float dt)
{
    PadState now;
    for (auto& s : sources)
    {
        now = s->read();
        if (now.connected) break;
    }
    step (now, dt, true);
}

juce::String Gamepads::report() const
{
    if (presses == 0) return "Press a button to measure it";
    return juce::String (presses) + " presses, " + juce::String (delays / presses, 1) + " ms on average, " + juce::String (worst, 0) + " ms at worst, none lost";
}

// Nothing may stay pressed: a mouse button held through the pad would drag for ever.
void Gamepads::release()
{
    for (int i = 0; i < kPadButtons; ++i)
    {
        auto& h = held[(size_t) i];
        if (h <= 0) continue;
        h = 0;
        if (onButton) onButton ((PadButton) i, false, false);
    }
    way = 0;
}

void Gamepads::step (const PadState& now, float dt, bool analog)
{
    const bool was = last.connected;
    last = now;
    if (was != now.connected)
    {
        stale = now.buttons;
        if (onConnection) onConnection (now);
    }
    if (! now.connected || (mayAct && ! mayAct()))
    {
        release();
        stale = now.buttons;
        return;
    }
    stale &= now.buttons;
    auto eff = now;
    eff.buttons &= ~stale;
    // the left stick also works as a direction pad; it holds on to a direction so that it does not flutter at the edge
    const float ax = std::abs (now.lx), ay = std::abs (now.ly), need = way == 0 ? 0.5f : 0.34f;
    const bool sideways = way == 1 || way == 2;
    if (std::max (ax, ay) < need)
        way = 0;
    else if (way == 0 || (sideways ? ay > ax * 1.35f : ax > ay * 1.35f) || (way == 1 && now.lx > 0) || (way == 2 && now.lx < 0) || (way == 3 && now.ly < 0) ||
             (way == 4 && now.ly > 0))
        way = ax > ay ? (now.lx < 0 ? 1 : 2) : (now.ly > 0 ? 3 : 4);
    if (way == 1) set (eff, PadButton::left, true);
    if (way == 2) set (eff, PadButton::right, true);
    if (way == 3) set (eff, PadButton::up, true);
    if (way == 4) set (eff, PadButton::down, true);
    for (int i = 0; i < kPadButtons; ++i)
    {
        const auto b = (PadButton) i;
        auto& h = held[(size_t) i];
        if (eff.is (b))
        {
            if (h == 0)
            {
                h = 0.0001f;
                if (onButton) onButton (b, true, false);
            }
            else
            {
                const float prev = h;
                h += dt;
                // directions repeat while held, faster and faster; Back is told once that it is being held
                const bool repeats = b >= PadButton::up;
                const float gap = h > 1.5f ? 0.04f : 0.09f;
                if (repeats && h > 0.35f && std::floor (h / gap) > std::floor (prev / gap) && onButton) onButton (b, true, true);
                if (b == PadButton::back && h >= 0.5f && prev < 0.5f && onButton) onButton (b, true, true);
            }
        }
        else if (h > 0)
        {
            h = 0;
            if (onButton) onButton (b, false, false);
        }
    }
    if (analog && onAnalog) onAnalog (now, dt);
}
}
