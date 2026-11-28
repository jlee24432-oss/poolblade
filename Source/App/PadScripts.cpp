#include "App/PadScripts.h"
#include <cmath>

namespace lb
{
const char* usualPadAction (PadButton b)
{
    switch (b)
    {
        case PadButton::a: return "Press what is lit (hold to drag)";
        case PadButton::b: return "Back";
        case PadButton::x: return "The other choice";
        case PadButton::y: return "Menu";
        case PadButton::leftShoulder: return "Blade before";
        case PadButton::rightShoulder: return "Next blade";
        case PadButton::leftTrigger: return "Undo";
        case PadButton::rightTrigger: return "Redo";
        case PadButton::back: return "Stop (hold: record)";
        case PadButton::start: return "Play or stop";
        case PadButton::leftStick: return "Pointer on or off";
        case PadButton::rightStick: return "Info bar on or off";
        case PadButton::up: return "Move up";
        case PadButton::down: return "Move down";
        case PadButton::left: return "Move left";
        case PadButton::right: return "Move right";
        case PadButton::count: break;
    }
    return "";
}

juce::String PadSetup::toText() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("shift", shift);
    juce::Array<juce::var> p, s, sc;
    for (int i = 0; i < kPadButtons; ++i)
    {
        p.add (press[(size_t) i]);
        s.add (shifted[(size_t) i]);
    }
    for (auto& x : scripts)
    {
        auto* d = new juce::DynamicObject();
        d->setProperty ("name", x.name);
        d->setProperty ("shortcut", x.shortcut);
        d->setProperty ("text", x.text);
        sc.add (juce::var (d));
    }
    o->setProperty ("press", p);
    o->setProperty ("shifted", s);
    o->setProperty ("scripts", sc);
    return juce::JSON::toString (juce::var (o), true);
}

PadSetup PadSetup::fromText (const juce::String& t)
{
    PadSetup s;
    const auto v = juce::JSON::parse (t);
    if (! v.isObject()) return s;
    s.shift = juce::jlimit (-1, kPadButtons - 1, (int) v.getProperty ("shift", -1));
    const auto take = [] (const juce::var& a, std::array<juce::String, kPadButtons>& to)
    {
        if (auto* arr = a.getArray())
            for (int i = 0; i < std::min (kPadButtons, arr->size()); ++i) to[(size_t) i] = arr->getReference (i).toString().substring (0, 200);
    };
    take (v.getProperty ("press", {}), s.press);
    take (v.getProperty ("shifted", {}), s.shifted);
    if (auto* arr = v.getProperty ("scripts", {}).getArray())
        for (auto& x : *arr)
            if (s.scripts.size() < 200)
            {
                PadScript p { x.getProperty ("name", {}).toString().substring (0, 60), x.getProperty ("shortcut", {}).toString().substring (0, 40),
                              x.getProperty ("text", {}).toString().substring (0, 20000) };
                if (p.name.isNotEmpty()) s.scripts.push_back (p);
            }
    if (s.shift >= 0) s.press[(size_t) s.shift] = {};      // the shift button is only that
    return s;
}

const PadScript* PadSetup::script (const juce::String& name) const
{
    for (auto& s : scripts)
        if (s.name.equalsIgnoreCase (name)) return &s;
    return nullptr;
}

bool PadSetup::anyMapped() const
{
    for (int i = 0; i < kPadButtons; ++i)
        if (press[(size_t) i].isNotEmpty() || shifted[(size_t) i].isNotEmpty()) return true;
    return shift >= 0;
}

ReadScript readScript (const juce::String& text, const std::function<juce::String (const juce::String&)>& known)
{
    ReadScript r;
    const auto lines = juce::StringArray::fromLines (text);
    for (int i = 0; i < lines.size() && r.steps.size() < 1000; ++i)
    {
        auto line = lines[i].upToFirstOccurrenceOf ("#", false, false).trim();
        if (line.isEmpty()) continue;
        const auto where = "line " + juce::String (i + 1) + ": ";
        const auto word = line.upToFirstOccurrenceOf (" ", false, false).toLowerCase();
        const auto rest = line.fromFirstOccurrenceOf (" ", false, false).trim();
        ScriptStep s;
        if (word == "wait")
        {
            if (rest.equalsIgnoreCase ("next bar"))
                s.kind = ScriptStep::waitNextBar;
            else
            {
                const auto n = rest.getDoubleValue();
                const auto unit = rest.fromFirstOccurrenceOf (" ", false, false).trim().toLowerCase();
                if (n <= 0 || n > 3600)
                {
                    r.problems.add (where + "wait how long? For example: wait 2 beats");
                    continue;
                }
                s.amount = n;
                if (unit.startsWith ("beat"))
                    s.kind = ScriptStep::waitBeats;
                else if (unit.startsWith ("bar"))
                {
                    s.kind = ScriptStep::waitBeats;
                    s.amount = -n;      // in bars: the runner knows how long one is
                }
                else if (unit == "s" || unit.startsWith ("sec"))
                {
                    s.kind = ScriptStep::waitMs;
                    s.amount = n * 1000;
                }
                else if (unit.isEmpty() || unit == "ms")
                    s.kind = ScriptStep::waitMs;
                else
                {
                    r.problems.add (where + "wait in ms, s, beats or bars");
                    continue;
                }
            }
        }
        else if (word == "key")
        {
            const auto k = juce::KeyPress::createFromDescription (rest);
            // a name it does not know comes back as its first letter
            auto last = rest.fromLastOccurrenceOf ("+", false, false).trim();
            for (auto* m : { "ctrl", "control", "shift", "alt", "option", "command", "cmd" })
                if (last.equalsIgnoreCase (m)) last = {};
            const bool named = last.length() <= 1 || juce::KeyPress::createFromDescription (last).getTextDescription().length() > 1;
            if (! k.isValid() || ! named)
            {
                r.problems.add (where + "no key called \"" + rest + "\". For example: key ctrl + s");
                continue;
            }
            s.kind = ScriptStep::key;
            s.what = k.getTextDescription();
        }
        else if (word == "tempo")
        {
            const bool by = rest.startsWithChar ('+') || rest.startsWithChar ('-');
            s.amount = rest.getDoubleValue();
            if ((! by && (s.amount < 20 || s.amount > 400)) || (by && std::abs (s.amount) > 200) || rest.isEmpty())
            {
                r.problems.add (where + "tempo 20 to 400, or +2 and -2 to change it");
                continue;
            }
            s.kind = by ? ScriptStep::tempoBy : ScriptStep::tempoSet;
        }
        else if (word == "say")
        {
            s.kind = ScriptStep::say;
            s.what = rest.substring (0, 200);
        }
        else if (word == "run")
        {
            s.kind = ScriptStep::run;
            s.what = rest;
        }
        else
        {
            const auto name = known ? known (line) : line;
            if (name.isEmpty())
            {
                r.problems.add (where + "Loopblade knows nothing called \"" + line + "\". Press Ctrl+K to see the names");
                continue;
            }
            s.kind = ScriptStep::act;
            s.what = name;
        }
        r.steps.push_back (s);
    }
    return r;
}

void ScriptRunner::start (const juce::String& name)
{
    const auto* s = hands.script ? hands.script (name) : nullptr;
    if (s == nullptr)
    {
        if (hands.say) hands.say ("There is no script called " + name);
        return;
    }
    const auto r = readScript (s->text, hands.known);
    if (! r.problems.isEmpty() && hands.say) hands.say (name + ": " + r.problems[0]);
    const bool idle = queue.empty();
    for (auto& x : r.steps)
        if (queue.size() < 5000) queue.push_back ({ x, 0 });
    if (idle) advance();
}

void ScriptRunner::stopAll()
{
    queue.clear();
    stopTimer();
}

void ScriptRunner::advance()
{
    int guard = 0;
    while (! queue.empty() && ++guard < 2000)
    {
        const auto w = queue.front();
        queue.erase (queue.begin());
        const auto& s = w.step;
        ++done;
        switch (s.kind)
        {
            case ScriptStep::act:
                if (hands.act && ! hands.act (s.what) && hands.say) hands.say ("Could not do " + s.what);
                break;
            case ScriptStep::key:
                if (hands.key) hands.key (juce::KeyPress::createFromDescription (s.what));
                break;
            case ScriptStep::tempoSet:
                if (hands.setBpm) hands.setBpm (s.amount);
                break;
            case ScriptStep::tempoBy:
                if (hands.setBpm && hands.bpm) hands.setBpm (juce::jlimit (20.0, 400.0, hands.bpm() + s.amount));
                break;
            case ScriptStep::say:
                if (hands.say) hands.say (s.what);
                break;
            case ScriptStep::run:
            {
                const auto* x = hands.script ? hands.script (s.what) : nullptr;
                if (x == nullptr || w.depth >= 8)
                {
                    if (hands.say) hands.say (x == nullptr ? "There is no script called " + s.what : "Scripts run each other too deeply");
                    break;
                }
                const auto r = readScript (x->text, hands.known);
                std::vector<Waiting> in;
                for (auto& y : r.steps) in.push_back ({ y, w.depth + 1 });
                if (queue.size() + in.size() < 5000) queue.insert (queue.begin(), in.begin(), in.end());
                break;
            }
            case ScriptStep::waitMs:
            case ScriptStep::waitBeats:
            case ScriptStep::waitNextBar:
            {
                const double beat = hands.beat ? hands.beat() : -1.0;
                const int bpb = hands.beatsPerBar ? std::max (1, hands.beatsPerBar()) : 4;
                const double bpm = hands.bpm ? std::max (20.0, hands.bpm()) : 120.0;
                const double beats = s.kind == ScriptStep::waitBeats ? (s.amount < 0 ? -s.amount * bpb : s.amount) : 0.0;
                until = 0;
                untilBeat = -1;
                if (s.kind == ScriptStep::waitMs)
                    until = juce::Time::getMillisecondCounterHiRes() + s.amount;
                else if (s.kind == ScriptStep::waitNextBar)
                {
                    if (beat < 0) break;      // stopped: there is no next bar to wait for
                    untilBeat = (std::floor (beat / bpb + 1e-6) + 1) * bpb;
                }
                else if (beat >= 0)
                    untilBeat = beat + beats;
                else
                    until = juce::Time::getMillisecondCounterHiRes() + beats * 60000.0 / bpm;
                startTimer (5);
                return;
            }
        }
    }
    stopTimer();
}

void ScriptRunner::timerCallback()
{
    if (untilBeat >= 0)
    {
        const double beat = hands.beat ? hands.beat() : -1.0;
        // stopped meanwhile: the wait is over
        if (beat >= 0 && beat + 1e-4 < untilBeat) return;
    }
    else if (juce::Time::getMillisecondCounterHiRes() < until)
        return;
    stopTimer();
    advance();
}
}
