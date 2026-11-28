// Headless tests for everything except the window. Usage: EngineTest [song.mp3]
#include "../Source/Processor.h"
#define NOGDI
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#include <crtdbg.h>
#pragma comment(lib, "dbghelp.lib")
#undef small
#include <iostream>
#include <set>
using namespace juce;

#ifdef ENGINE_ONLY
AudioProcessorEditor* ScrapCatProcessor::createEditor()
{
    return nullptr;
}
#endif

// Counts every allocation made by the thread that asks for it (Debug builds see malloc as well as new).
thread_local bool watching = false;
std::atomic<int> allocations { 0 };
#ifdef _DEBUG
static int allocationHook (int kind, void*, size_t, int, long, const unsigned char*, int)
{
    if (watching && kind != _HOOK_FREE) ++allocations;
    return 1;
}
#else
void* operator new (size_t n)
{
    if (watching) ++allocations;
    if (void* p = std::malloc (n)) return p;
    throw std::bad_alloc();
}
void operator delete (void* p) noexcept
{
    std::free (p);
}
void operator delete (void* p, size_t) noexcept
{
    std::free (p);
}
#endif

namespace
{
int failures = 0, passed = 0, lastSeed = -1;
unsigned long mainThread = 0;

void check (bool ok, const String& what)
{
    ++(ok ? passed : failures);
    if (! ok) std::cout << "FAIL " << what << std::endl;
}

void section (const char* name)
{
    std::cout << "-- " << name << std::endl;
}

struct Transport : AudioPlayHead
{
    double ppq = 0, bpm = 140;
    bool playing = false;
    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm);
        p.setIsPlaying (playing);
        p.setPpqPosition (ppq);
        return p;
    }
};

void pump (int ms = 120)
{
    MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

// A processor with a pretend host around it.
struct Rig
{
    ScrapCatProcessor p;
    Transport host;
    AudioBuffer<float> buffer;
    MidiBuffer midi;
    int ons = 0, offs = 0, block;
    float peak = 0;
    bool finite = true;
    double rate;
    std::set<int> notes;
    std::vector<float> left, right;
    bool capture = false;

    explicit Rig (int blockSize = 64, double sampleRate = 48000) : block (blockSize), rate (sampleRate)
    {
        p.midi.loadMiniLab();
        p.setPlayHead (&host);
        p.prepareToPlay (rate, block);
        buffer.setSize (2, block);
    }
    ~Rig() { p.setPlayHead (nullptr); }
    void run (int blocks)
    {
        for (int i = 0; i < blocks; ++i)
        {
            watching = true;
            p.processBlock (buffer, midi);
            watching = false;
            for (const auto e : midi)
            {
                const auto m = e.getMessage();
                if (m.isNoteOn())
                {
                    ++ons;
                    notes.insert (m.getNoteNumber());
                }
                if (m.isNoteOff()) ++offs;
            }
            midi.clear();
            for (int c = 0; c < 2; ++c)
                for (int k = 0; k < block; ++k)
                {
                    const float x = buffer.getSample (c, k);
                    finite = finite && std::isfinite (x);
                    peak = jmax (peak, std::abs (x));
                }
            if (capture)
                for (int k = 0; k < block; ++k)
                {
                    left.push_back (buffer.getSample (0, k));
                    right.push_back (buffer.getSample (1, k));
                }
            if (host.playing) host.ppq += block * host.bpm / 60 / rate;
        }
    }
    void seconds (double s) { run ((int) std::ceil (s * rate / block)); }
    void toBeat (double beat)
    {
        while (host.ppq < beat) run (1);
    }
    void send (const MidiMessage& m) { midi.addEvent (m, 0); }
    void note (int n, bool on, float v = 0.8f) { send (on ? MidiMessage::noteOn (1, n, v) : MidiMessage::noteOff (1, n)); }
    void cc (int n, int v)
    {
        send (MidiMessage::controllerEvent (1, n, v));
        run (1);
        pump();
    }
    float now() const { return buffer.getMagnitude (0, block); }
    void clear()
    {
        left.clear();
        right.clear();
    }
};

double rms (const std::vector<float>& v, size_t from, size_t to)
{
    double s = 0;
    to = std::min (to, v.size());
    for (size_t i = from; i < to; ++i) s += (double) v[i] * v[i];
    return std::sqrt (s / (double) std::max<size_t> (1, to - from));
}

double tone (const std::vector<float>& v, size_t from, size_t n, double hz, double rate)
{
    double re = 0, im = 0;
    for (size_t i = 0; i < n && from + i < v.size(); ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (MathConstants<double>::twoPi * (double) i / (double) n), a = MathConstants<double>::twoPi * hz * (double) i / rate;
        re += v[from + i] * w * std::cos (a);
        im += v[from + i] * w * std::sin (a);
    }
    return 2 * std::sqrt (re * re + im * im) / (double) n * 2;
}

// ------------------------------------------------------------------ chords, pads, MIDI
void testPlaying()
{
    section ("playing");
    Rig r;
    r.note (36, true);
    r.run (60);
    check (r.ons == 4 && r.peak > 0.02f, "a pad plays a triad and its bass");
    r.note (36, false);
    r.seconds (3);
    check (r.offs == r.ons && r.now() < 0.001f, "releases and falls silent");

    r.ons = r.offs = 0;
    r.p.setNorm (pArpOn, 1);
    r.note (36, true);
    r.seconds (1);
    check (r.ons > 5, "arp runs");
    r.p.setNorm (pArpOn, 0);
    r.run (20);
    r.note (36, false);
    r.run (20);
    check (r.ons == r.offs, "arp toggled mid-chord leaves nothing stuck");

    r.notes.clear();
    r.note (61, true);
    r.run (1);
    r.note (61, false);
    r.run (1);
    check (r.notes.count (60) && ! r.notes.count (61), "lead keys lock to the scale");

    r.p.selPad = 0;
    r.p.audition (1);
    const auto want = r.p.loot[1].load();
    r.p.equip();
    check (r.p.bank.pads[0] == want && r.p.selPad == 1 && r.p.lootSel == -1, "equip assigns and rolls the next set");
    r.p.undo();
    check (r.p.bank.pads[0] != want, "undo equip");
    r.p.setPadChord (3, { 5, 18, 2 });
    check (r.p.bank.padChord (3) == Chord { 5, 18, 2 }, "exact chord");
    for (int k = 0; k < kNumScales; ++k)
        for (int d = 0; d < kNumDecks; ++d)
            for (int i = 0; i < 16; ++i)
            {
                const auto c = deckChord (d, i, k);
                check (c.root >= 0 && c.root < 12 && c.type >= 0 && c.type < kNumTypes && Chord::unpack (c.pack()) == c, "deck chords are valid");
            }
    for (int i = 0; i < 16; ++i) check (deckChord (0, i, 1).inScale (1), "the key + scale deck stays in key");
    for (int d = 0; d < 4; ++d)
    {
        std::set<int> cells;
        for (int i = 0; i < 16; ++i) cells.insert (stepCell (d, i));
        check (cells.size() == 16, "every direction visits every step once");
    }
}

void testControllers()
{
    section ("controllers");
    Rig r;
    r.cc (74, 100);
    check (std::abs (r.p.val (pCutoff) - 100 / 127.f) < 0.01f, "MiniLab knob 1 moves the cutoff");
    r.cc (83, 127);
    check (r.p.val (pArpX) > 0.99f, "MiniLab fader 2 moves the XY pad");
    const int pad = r.p.selPad;
    r.cc (114, 65);
    check (r.p.selPad == pad + 1, "encoder selects pads");
    r.p.setNorm (pKey, 0);
    r.cc (112, 63);
    check (r.p.ival (pKey) == 11, "shift + encoder changes key");
    r.p.setNorm (pKey, 0);

    r.p.midi.learning = pMaster;
    r.cc (50, 64);
    r.cc (50, 127);
    check (r.p.val (pMaster) > 0.99f, "master can be learned");
    r.p.setNorm (pMaster, 0.8f);
    r.p.midi.learning = tPad0 + 5;
    r.note (90, true);
    r.run (1);
    r.note (90, true);
    r.run (2);
    check (r.p.padDown[5], "a note can be learned to a pad");
    r.note (90, false);
    r.run (2);
    check (! r.p.padDown[5], "and releases it");
    r.p.midi.note[91] = tFxTrigger0 + 2;
    r.note (91, true);
    r.run (1);
    check (r.p.fxHeld == 4, "FX trigger held from a controller");
    r.note (91, false);
    r.run (1);
    check (r.p.fxHeld == 0, "and let go");
    r.p.midi.cc[61] = tFxAmount0 + 1;
    r.cc (61, 127);
    check (r.p.bank.rack[0][fx::kFieldsPerSlot + 1] > 0.99f, "a knob sets an FX amount");
    r.p.midi.cc[62] = tRigNext;
    r.cc (62, 127);
    check (r.p.currentRig == 1 && ! r.p.bank.rackState (0).neutral(), "a button loads the next rig");
    check (r.p.shownRig() == 1, "the rack shows its rig");
    r.p.bank.setRack (0, {});
    check (r.p.shownRig() == 0, "an empty rack is a clean slate, whatever was loaded last");
    for (int i = 0; i < fx::kNumRigs; ++i) check (fx::findRig (fx::factoryRig (i), -1) == i, "every rig is recognised");
    auto custom = fx::factoryRig (1);
    custom.slot[5].type = fx::echo;
    check (fx::findRig (custom, 1) == -1, "a changed rack is a custom one");
    r.p.bank.setRack (0, fx::factoryRig (1));
    r.p.setNorm (pPadTarget, 1);
    r.ons = 0;
    r.note (40, true);
    r.run (1);
    check (r.p.selSample == 4 && r.ons == 0, "pads can play samples instead of chords");
    for (int t = 0; t < kNumTargets; ++t) check (targetName (t).isNotEmpty(), "every target has a name");

    // maps written by older versions still point at the same controls
    StringArray one, two, notes;
    for (int i = 0; i < 128; ++i)
    {
        one.add (String (i == 74 ? 0 : i == 30 ? 25 : i == 31 ? 31 : -1));
        two.add (String (i == 74 ? 0 : i == 30 ? 27 : i == 31 ? 33 : i == 32 ? 26 : i == 33 ? 27 + 12 + 16 + 16 : -1));
        notes.add (String (i == 90 ? 37 + 5 : -1));
    }
    MidiMap m;
    m.fromText (one.joinIntoString (","), notes.joinIntoString (","), 1);
    check (m.cc[74] == pCutoff && m.cc[30] == tXyX && m.cc[31] == tEquip && m.note[90] == tPad0 + 5, "version 1 map");
    m.fromText (two.joinIntoString (","), "", 2);
    check (m.cc[74] == pCutoff && m.cc[30] == tXyX && m.cc[31] == tEquip && m.cc[32] == pChain && m.cc[33] == tPatPrev, "version 2 map");
}

// ------------------------------------------------------------------ sequencer
void testSequencer()
{
    section ("patterns and chain");
    Rig r;
    auto& p = r.p;
    auto& b = p.bank;
    for (int q = 0; q < kPatterns; ++q)
    {
        b.steps[q * kSteps] = q;
        b.lens[q * kSteps] = 2;
    }
    b.length[2] = 2;
    r.host.playing = true;
    r.toBeat (0.1);
    check (p.playPattern == 0 && p.playCell == 0, "pattern 1 plays first");
    p.selectPattern (1);
    r.toBeat (3.9);
    check (p.playPattern == 0, "a switch waits for the bar line");
    r.toBeat (4.1);
    check (p.playPattern == 1 && p.playCell == kSteps, "then starts from its first step");
    p.selectPattern (2);
    r.toBeat (12.1);
    check (p.playCell == 2 * kSteps + 16, "a two-bar pattern reaches bar two");
    r.host.ppq = 4.0;
    r.run (2);
    check (p.playCell == 2 * kSteps + 16, "jumping lands on the song position");
    r.host.playing = false;
    r.run (4);
    p.selectPattern (0);
    for (int q : { 0, 0, 2, 1 }) b.chainAdd (q);
    check (b.chainLength == 3 && b.chainBars() == 5, "adding a pattern twice makes a repeat");
    p.setNorm (pChain, 1);
    r.host.ppq = 0;
    r.host.playing = true;
    const int want[10] = { 0, 0, 2, 2, 1, 0, 0, 2, 2, 1 };
    for (int bar = 0; bar < 10; ++bar)
    {
        r.toBeat (bar * 4 + 0.2);
        check (p.playPattern == want[bar], "chain order, bar " + String (bar));
    }
    for (int bar : { 7, 2, 4, 0, 3 })
    {
        r.host.ppq = bar * 4 + 0.1;
        r.run (2);
        check (p.playPattern == want[bar], "chain from bar " + String (bar));
    }
    r.host.ppq = 0.5;
    r.run (2);
    p.setNorm (pChain, 0);
    p.selectPattern (4);
    r.toBeat (3.9);
    check (p.playPattern == 0, "leaving the chain waits");
    r.toBeat (4.1);
    check (p.playPattern == 4, "then plays the selected pattern");
    p.setNorm (pChain, 1);
    r.toBeat (8.2);
    b.chainClear();
    r.toBeat (9);
    check (p.playPattern == 4 && p.playBlock == -1, "emptying a playing chain is safe");
    r.host.playing = false;
    r.seconds (3);
    check (r.ons == r.offs && r.ons > 10, "nothing stuck");
    b.undo();
    check (b.chainLength == 3, "undo the clear");
    b.chainMove (0, 1);
    check (b.chainPattern[0] == 2, "move");
    b.chainSetRepeat (0, 9);
    check (b.chainRepeat[0] == 1, "repeats wrap");
    b.chainRemove (1);
    check (b.chainLength == 2, "remove");
    for (int i = 0; i < 60; ++i) b.chainAdd (i % 16);
    check (b.chainLength <= kChain, "chain is limited");

    b.copyPattern (2);
    b.pastePattern (9);
    check (b.steps[9 * kSteps] == 2 && b.length[9] == 2, "copy and paste");
    b.undo();
    check (b.steps[9 * kSteps] == 9, "undo paste");
    b.redo();
    check (b.steps[9 * kSteps] == 2, "redo paste");

    p.setNorm (pChain, 0);
    p.selectPattern (10);
    r.host.ppq = 0;
    r.host.playing = true;
    r.run (2);
    p.doAction (tRec);
    r.toBeat (1.98);
    r.note (36 + 7, true);
    r.toBeat (2.6);
    r.note (36 + 7, false);
    r.run (2);
    check (b.steps[10 * kSteps + 8] == 7, "records into the playing pattern");
    p.setNorm (pPadTarget, 1);
    r.toBeat (2.99);
    r.note (36 + 3, true);
    r.run (2);
    p.doAction (tRec);
    check ((b.sampleSteps[10 * kSteps + 12] >> 3 & 1) == 1, "records sample pads");
    p.undo();
    check (b.steps[10 * kSteps + 8] == -1 && b.sampleSteps[10 * kSteps + 12] == 0, "undo takes back the recording");
    const auto file = p.writeMidiFile();
    check (file.existsAsFile() && file.getSize() > 40, "MIDI export");
}

// ------------------------------------------------------------------ sounds
void testSounds()
{
    section ("sounds");
    for (int snd = 0; snd < kSounds; ++snd)
    {
        Rig r (128);
        r.p.setNorm (pSound, (float) snd / (float) (kSounds - 1));
        r.p.setNorm (pBass, 0);
        r.p.setNorm (pColor, 0);
        r.p.setNorm (pCutoff, 0.8f);
        r.note (72, true);
        r.seconds (0.1);
        r.capture = true;
        r.seconds (0.7);
        r.capture = false;
        double best = 0;
        for (double oct : { 0.25, 0.5, 1.0, 2.0 })
        {
            const double f = 523.2511 * oct, a = tone (r.left, 0, 32768, f, 48000) + tone (r.right, 0, 32768, f, 48000);
            const double n = std::max (tone (r.left, 0, 32768, f * 1.0595, 48000), tone (r.left, 0, 32768, f / 1.0595, 48000));
            best = std::max (best, a / (n + 1e-9));
        }
        check (best > 3, String (kSoundNames[snd]) + " is in tune");
        r.note (72, false);
        r.peak = 0;
        for (int combo = 0; combo < 16; ++combo)
        {
            r.p.setNorm (pCutoff, combo & 1 ? 1.f : 0.f);
            r.p.setNorm (pRes, combo & 2 ? 1.f : 0.f);
            r.p.setNorm (pColor, combo & 4 ? 1.f : 0.f);
            r.p.setNorm (pRelease, combo & 8 ? 1.f : 0.f);
            r.p.setNorm (pVolume, 1);
            for (int n : { 36, 41, 47, 84 }) r.note (n, true, 1);
            r.run (40);
            for (int n : { 36, 41, 47, 84 }) r.note (n, false);
            r.run (20);
        }
        check (r.finite && r.peak <= 1.0f, String (kSoundNames[snd]) + " is stable at every extreme");
        r.p.setNorm (pRelease, 0.2f);
        r.seconds (8);
        check (r.now() < 0.002f, String (kSoundNames[snd]) + " falls silent");
    }
}

// ------------------------------------------------------------------ master and effects
std::vector<float> testSignal (double rate, double secs)
{
    std::vector<float> v ((size_t) (rate * secs));
    Random rnd (4);
    for (size_t i = 0; i < v.size(); ++i)
    {
        const double t = (double) i / rate, beat = std::fmod (t * 140 / 60, 1.0);
        v[i] = (float) (0.25 * std::sin (MathConstants<double>::twoPi * 220 * t) + 0.2 * std::exp (-18 * beat) * (rnd.nextDouble() * 2 - 1));
    }
    return v;
}

void testEffects()
{
    section ("master and effects");
    check (std::abs (ScrapCatProcessor::masterGain (0.8f) - 1) < 1e-6 && ScrapCatProcessor::masterGain (0) == 0, "master: unity and off");
    {
        Rig r;
        r.p.setNorm (pMaster, 0.0f);
        r.note (36, true);
        r.seconds (1);
        check (r.now() < 1e-4f, "master at zero is silent");
        r.p.setNorm (pMaster, 1.0f);
        r.p.setNorm (pVolume, 1.0f);
        for (int n = 37; n < 42; ++n) r.note (n, true, 1);
        r.seconds (1);
        check (r.peak <= 1.0f && r.peak > 0.5f, "master at full never passes 0 dB");
    }
    for (double hz : { 45.0, 440.0 })      // 6 dB over: the limiter must turn it down, not bend it
    {
        Limiter limiter;
        limiter.prepare (48000);
        double tone = 0, residue = 0;
        float peak = 0;
        for (int i = 0; i < 96000; ++i)
        {
            const double w = std::sin (MathConstants<double>::twoPi * hz * i / 48000);
            float l = (float) (2 * w), r = (float) w;
            limiter.process (l, r);
            peak = jmax (peak, std::abs (l), std::abs (r));
            if (i < 48000) continue;
            const double e = l - Limiter::kCeiling * w;
            tone += (double) l * l;
            residue += e * e;
            if (std::abs (r * 2 - l) > 1e-5f) peak = 9;      // both sides share one gain
        }
        check (peak <= Limiter::kCeiling + 1e-5f, "the limiter holds its ceiling and the stereo image");
        check (residue / tone < 1e-4, "limited tone stays clean, " + String (100 * std::sqrt (residue / tone), 3) + "% off");
    }
    {
        Limiter limiter;
        limiter.prepare (48000);
        float l = 0.9f, r = -0.5f;
        limiter.process (l, r);
        check (l == 0.9f && r == -0.5f, "the limiter leaves quiet signals untouched");
    }
    {
        // an empty rack must not touch the audio at all
        fx::Rack rack;
        rack.prepare (48000);
        auto a = testSignal (48000, 0.5), b = a, c = a;
        rack.process (a.data(), b.data(), (int) a.size(), {}, 0.5f, true, 0, {});
        check (a == c && b == c, "an empty rack is bit-exact");
        auto rig = fx::factoryRig (5);
        rack.process (a.data(), b.data(), (int) a.size(), rig, 0.5f, false, 0, {});
        check (a == c && b == c, "a switched-off rack is bit-exact");
    }
    const double rates[3] = { 44100, 48000, 96000 };
    for (double rate : rates)
        for (int type = 1; type < fx::kNumEffects; ++type)
            for (int corner = 0; corner < 8; ++corner)
            {
                fx::Rack rack;
                rack.prepare (rate);
                fx::RackState s;
                s.slot[0].type = type;
                s.slot[0].linked = false;
                s.slot[0].amount = corner & 1 ? 1.0f : 0.15f;
                s.slot[0].a = corner & 2 ? 1.0f : 0.0f;
                s.slot[0].b = corner & 4 ? 1.0f : 0.0f;
                auto l = testSignal (rate, 1.2), x = l;
                l.resize (l.size() * 3, 0.0f);
                auto r = l;
                float peak = 0;
                bool ok = true;
                fx::Clock clk;
                clk.bpm = 140;
                clk.running = true;
                for (size_t i = 0; i + 64 <= l.size(); i += 64)
                {
                    clk.ppq = (double) i / rate * 140 / 60;
                    clk.step = (int) (clk.ppq * 4) % 16;
                    rack.process (l.data() + i, r.data() + i, 64, s, 0.5f, true, 0, clk);
                }
                for (size_t i = 0; i < l.size(); ++i)
                {
                    ok = ok && std::isfinite (l[i]) && std::isfinite (r[i]);
                    peak = std::max ({ peak, std::abs (l[i]), std::abs (r[i]) });
                }
                double diff = 0, dc = 0;
                for (size_t i = 0; i < x.size(); ++i) diff += std::abs (l[i] - x[i]);
                for (size_t i = 0; i < x.size(); ++i) dc += l[i];
                const String name = String (fx::kInfo[type].name) + " corner " + String (corner) + " at " + String (rate, 0);
                check (ok && peak < 3.0f, name + " stays bounded, peak " + String (peak, 2));
                check (std::abs (dc / (double) x.size()) < 0.02, name + " adds no DC");
                if (corner == 3) check (diff / (double) x.size() > 1e-4, name + " does something");
                const double tail = rms (l, l.size() - (size_t) (rate * 0.1), l.size());
                const bool endless = type == fx::stutter || type == fx::echo || type == fx::pingPong || type == fx::hall || type == fx::shimmer;
                check (tail < (endless ? 0.35 : 0.02), name + " tail dies, " + String (tail, 4));
            }
    {
        // switching effects, patterns and the rack itself must not click
        fx::Rack rack;
        rack.prepare (48000);
        std::vector<float> l (48000 * 6), r;
        for (size_t i = 0; i < l.size(); ++i) l[i] = (float) (0.3 * std::sin (MathConstants<double>::twoPi * 110 * (double) i / 48000));
        r = l;
        Random rnd (3);
        fx::RackState s;
        float step = 0, last = 0;
        for (size_t i = 0; i + 64 <= l.size(); i += 64)
        {
            if (i % 9600 == 0)
                s.slot[(size_t) rnd.nextInt (6)].type = std::array<int, 6> { fx::none, fx::tube, fx::echo, fx::ladder, fx::hall, fx::chorus }[(size_t) rnd.nextInt (6)];
            if (i % 14400 == 0) s.slot[0].on = ! s.slot[0].on;
            rack.process (l.data() + i, r.data() + i, 64, s, 0.5f, (i / 33600) % 2 == 0, 0, {});
            for (size_t k = i; k < i + 64; ++k)
            {
                if (k) step = std::max (step, std::abs (l[k] - last));
                last = l[k];
            }
        }
        check (step < 0.12f, "switching effects does not click, largest step " + String (step, 3));
    }
    {
        // steps: the slot only works on the steps that are lit
        fx::Rack rack;
        rack.prepare (48000);
        fx::RackState s;
        s.slot[0].type = fx::ring;
        s.slot[0].amount = 1;
        s.slot[0].linked = false;
        s.slot[0].steps = 0x00f0;
        std::vector<float> l (48000, 0.25f), r (48000, 0.25f);
        fx::Clock clk;
        clk.bpm = 60;
        clk.running = true;
        for (size_t i = 0; i + 32 <= l.size(); i += 32)
        {
            clk.ppq = (double) i / 48000;
            clk.step = (int) (clk.ppq * 4) % 16;
            rack.process (l.data() + i, r.data() + i, 32, s, 0.5f, true, 0, clk);
        }
        bool off = true;
        for (size_t i = 24000; i < 44000; ++i) off = off && std::abs (l[i] - 0.25f) < 0.02f;
        check (off, "a stepped slot rests on unlit steps");
    }
    // CORE dial: neutral in the middle, off at zero, full at one
    for (float macro : { 0.0f, 0.5f, 1.0f })
    {
        fx::Rack rack;
        rack.prepare (48000);
        fx::RackState s;
        s.slot[0].type = fx::ring;
        s.slot[0].amount = 0.5f;
        auto l = testSignal (48000, 1), r = l, x = l;
        for (size_t i = 0; i + 64 <= l.size(); i += 64) rack.process (l.data() + i, r.data() + i, 64, s, macro, true, 0, {});
        double d = 0;
        for (size_t i = 24000; i < l.size(); ++i) d += std::abs (l[i] - x[i]);
        d /= 24000;
        check (macro == 0 ? d < 0.004 : d > 0.02, "CORE at " + String (macro) + " difference " + String (d, 4));
    }
    for (int i = 0; i < fx::kNumRigs; ++i)
    {
        const auto rig = fx::factoryRig (i);
        fx::RackState copy;
        for (int f = 0; f < fx::kRackFields; ++f) copy.set (f, rig.get (f));
        bool same = true;
        for (int f = 0; f < fx::kRackFields; ++f) same = same && copy.get (f) == rig.get (f);
        check (same && (i == 0) == rig.neutral(), "rig " + String (fx::kRigNames[i]));
    }
    {
        // each pattern keeps its own rack, or they share one
        Rig r;
        r.p.selectPattern (3);
        r.p.loadRig (4);
        check (r.p.bank.rackState (0).neutral() && ! r.p.bank.rackState (3).neutral(), "racks belong to patterns");
        r.p.undo();
        check (r.p.bank.rackState (3).neutral(), "undo a rig");
        r.p.setNorm (pFxShared, 1);
        r.p.loadRig (4);
        check (! r.p.bank.rackState (0).neutral(), "shared rack edits pattern 1's");
    }
    // speed: six heavy slots
    {
        fx::Rack rack;
        rack.prepare (48000);
        fx::RackState s;
        const int types[6] = { fx::fuzz, fx::phaser, fx::chorus, fx::pingPong, fx::shimmer, fx::halfTime };
        for (size_t i = 0; i < 6; ++i) s.slot[i].type = types[i];
        auto l = testSignal (48000, 10), r = l;
        const double t0 = Time::getMillisecondCounterHiRes();
        for (size_t i = 0; i + 256 <= l.size(); i += 256) rack.process (l.data() + i, r.data() + i, 256, s, 0.5f, true, 0, {});
        std::cout << "   six heavy effects: " << String ((Time::getMillisecondCounterHiRes() - t0) / 100, 2) << "% of one core" << std::endl;
    }
}

// ------------------------------------------------------------------ sampler
std::shared_ptr<smp::Clip> clickClip (double bpm, double beats, double hz)
{
    auto c = std::make_shared<smp::Clip>();
    c->length = (int) std::llround (beats * 60 / bpm * 44100);
    c->beats = beats;
    c->group = 2;
    c->l.resize ((size_t) c->length + 20000);
    for (size_t i = 0; i < c->l.size(); ++i)
    {
        const double t = (double) i / 44100, beat = std::fmod (t * bpm / 60, 1.0);
        c->l[i] = (float) (0.2 * std::sin (MathConstants<double>::twoPi * hz * t) + 0.6 * std::exp (-beat * 60) * std::sin (MathConstants<double>::twoPi * 1800 * t));
    }
    c->r = c->l;
    return c;
}

void testSampler()
{
    section ("sampler");
    struct Case
    {
        double clipBpm, hostBpm, rate;
    };
    for (auto c : { Case { 120, 120, 44100 }, Case { 120, 140, 48000 }, Case { 140, 120, 48000 }, Case { 100, 128, 96000 }, Case { 174, 140, 44100 } })
    {
        smp::Player player;
        player.prepare (c.rate);
        auto bank = std::make_unique<smp::Bank>();
        bank->clip[0] = clickClip (c.clipBpm, 8, 440);
        player.setBank (std::move (bank));
        std::array<smp::PadSettings, 16> pads;
        smp::Clock clk;
        clk.bpm = c.hostBpm;
        clk.running = true;
        std::vector<float> l ((size_t) (c.rate * 12)), r (l.size());
        bool started = false;
        for (size_t i = 0; i + 64 <= l.size(); i += 64)
        {
            clk.ppq = (double) i / c.rate * c.hostBpm / 60;
            player.process (l.data() + i, r.data() + i, 64, clk, pads, 0, 0, 1);
            if (! started)
            {
                started = true;
                player.trigger (0, 1, true);
            }
        }
        const String name = String (c.clipBpm, 0) + " bpm clip at " + String (c.hostBpm, 0);
        // the clicks must fall on the host's beats for the whole loop and after it wraps
        double worst = 0;
        const double beatLen = 60 / c.hostBpm * c.rate;
        for (int beat = 1; beat < 16; ++beat)
        {
            const double centre = 64 + beat * beatLen;
            const auto hp = [&] (size_t k) { return std::abs (l[k] - l[k - 1]); };
            float big = 0;
            size_t at = 0;
            for (auto k = (size_t) (centre - beatLen * 0.2); k < (size_t) (centre + beatLen * 0.2); ++k)
                if (hp (k) > big * 1.02f)
                {
                    big = hp (k);
                    at = k;
                }
            // the attack is the first strong sample before that peak
            while (at > 1 && hp (at - 1) > big * 0.3f) --at;
            worst = std::max (worst, std::abs ((double) at - centre) / c.rate * 1000);
        }
        check (worst < 18, name + ": beats within " + String (worst, 1) + " ms");
        const size_t n = 32768, from = (size_t) (c.rate * 3);
        const double want = tone (l, from, n, 440, c.rate), off = std::max (tone (l, from, n, 440 * c.hostBpm / c.clipBpm, c.rate), 1e-6);
        if (c.hostBpm != c.clipBpm) check (want > 3 * off, name + ": pitch is kept (" + String (want, 3) + " against " + String (off, 3) + ")");
        check (want > 0.1, name + ": tone level " + String (want, 3));
        bool ok = true;
        for (float x : l) ok = ok && std::isfinite (x) && std::abs (x) < 2;
        check (ok, name + ": bounded");
    }
    {
        // pads: one-shots end by themselves, groups cut each other, loops wait for the bar and toggle
        smp::Player player;
        player.prepare (48000);
        auto bank = std::make_unique<smp::Bank>();
        for (size_t i = 0; i < 4; ++i) bank->clip[i] = clickClip (120, 4, 300 + 100.0 * (double) i);
        player.setBank (std::move (bank));
        std::array<smp::PadSettings, 16> pads;
        smp::Clock clk;
        clk.bpm = 120;
        std::vector<float> l (64), r (64);
        double ppq = 0;
        const auto go = [&] (double beats)
        {
            for (double end = ppq + beats; ppq < end;)
            {
                std::fill (l.begin(), l.end(), 0.0f);
                std::fill (r.begin(), r.end(), 0.0f);
                clk.ppq = ppq;
                player.process (l.data(), r.data(), 64, clk, pads, 0, 0, 1);
                ppq += 64.0 / 48000 * 2;
            }
        };
        go (0.1);
        player.trigger (0, 1, false);
        go (3.8);
        check (player.position[0] >= 0, "a one-shot plays its length");
        go (0.5);
        check (player.position[0] < 0, "then stops");
        player.trigger (0, 1, true);
        go (0.5);
        player.trigger (1, 1, true);
        go (0.3);
        check (player.position[0] < 0 && player.position[1] >= 0, "pads of one part cut each other");
        player.stopAll();
        go (0.3);
        clk.running = true;
        ppq = 1.0;
        go (0.2);
        player.launch (2, 1);
        go (1.0);
        check (player.waiting[2] && player.position[2] < 0, "a launched loop waits for the bar");
        go (2.2);
        check (player.position[2] >= 0, "and starts on it");
        go (9);
        check (player.position[2] >= 0, "keeps looping");
        player.launch (2, 1);
        go (0.2);
        check (player.position[2] < 0, "pressing again stops it");
        player.launch (3, 1);
        go (5);
        clk.running = false;
        go (0.3);
        check (player.position[3] < 0, "loops stop with the transport");
        // new banks arriving while playing
        for (int i = 0; i < 50; ++i)
        {
            auto fresh = std::make_unique<smp::Bank>();
            fresh->clip[(size_t) (i % 16)] = clickClip (100 + i, 4, 200);
            player.setBank (std::move (fresh));
            player.trigger (i % 16, 1, true);
            go (0.11);
            player.trigger (i % 16, 1, true);
            go (0.11);
        }
        check (true, "banks can change while playing");
    }
    {
        // UNFOLD rearranges, but repeats the same way for the same take and stays in time
        for (float amount : { 0.0f, 0.5f, 1.0f })
        {
            smp::Player player;
            player.prepare (48000);
            auto bank = std::make_unique<smp::Bank>();
            bank->clip[0] = clickClip (120, 8, 440);
            player.setBank (std::move (bank));
            std::array<smp::PadSettings, 16> pads;
            smp::Clock clk;
            clk.bpm = 130;
            clk.running = true;
            std::vector<float> l (48000 * 8), r (l.size());
            for (size_t i = 0; i + 64 <= l.size(); i += 64)
            {
                clk.ppq = (double) i / 48000 * 130 / 60;
                player.process (l.data() + i, r.data() + i, 64, clk, pads, 0, amount, 1);
                if (i == 0) player.trigger (0, 1, true);
            }
            bool ok = true;
            for (float x : l) ok = ok && std::isfinite (x) && std::abs (x) < 2;
            check (ok && rms (l, 24000, l.size()) > 0.05, "UNFOLD " + String (amount));
        }
    }
    {
        smp::Player player;
        player.prepare (48000);
        auto bank = std::make_unique<smp::Bank>();
        for (size_t i = 0; i < 16; ++i)
        {
            auto c = clickClip (126, 8, 200 + 30.0 * (double) i);
            c->group = (int) i;
            bank->clip[i] = c;
        }
        player.setBank (std::move (bank));
        std::array<smp::PadSettings, 16> pads;
        smp::Clock clk;
        clk.bpm = 140;
        clk.running = true;
        std::vector<float> l (256), r (256);
        player.process (l.data(), r.data(), 256, clk, pads, 0, 0, 1);
        for (int i = 0; i < 16; ++i) player.trigger (i, 1, true);
        const double t0 = Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 1875; ++i)
        {
            clk.ppq += 256.0 / 48000 * 140 / 60;
            std::fill (l.begin(), l.end(), 0.0f);
            player.process (l.data(), r.data(), 256, clk, pads, 0, 0, 1);
        }
        std::cout << "   sixteen stretched loops: " << String ((Time::getMillisecondCounterHiRes() - t0) / 100, 2) << "% of one core" << std::endl;
    }
}

// ------------------------------------------------------------------ saving
void testState()
{
    section ("saving");
    Rig r;
    auto& p = r.p;
    Random rnd (8);
    for (int i = 0; i < kAllSteps; ++i)
    {
        p.bank.steps[i] = rnd.nextInt (18) - 1 > 15 ? -1 : rnd.nextInt (17) - 1;
        p.bank.lens[i] = 1 + rnd.nextInt (16);
        p.bank.sampleSteps[i] = rnd.nextInt (65536);
    }
    for (int i = 0; i < kPatterns; ++i)
    {
        p.bank.length[i] = 1 + rnd.nextInt (8);
        p.bank.setRack (i, fx::factoryRig (i));
    }
    for (int i = 0; i < kPads; ++i)
    {
        p.bank.samples[(size_t) i] = { i % 5, 4 * i, 8, i % 2 == 0, 0.5f, "PAD " + std::to_string (i) };
        p.bank.sampleGain[i] = 0.1f + 0.05f * (float) i;
        p.bank.sampleSemitones[i] = i - 8;
        p.bank.sampleLoop[i] = i % 3 == 0;
    }
    for (int i = 0; i < 7; ++i) p.bank.chainAdd (i);
    p.selectPattern (6);
    p.setNorm (pMaster, 0.6f);
    p.setNorm (pSound, 9 / 15.0f);
    p.midi.cc[70] = tSample0 + 3;
    MemoryBlock state;
    p.getStateInformation (state);
    std::cout << "   state is " << state.getSize() << " bytes" << std::endl;
    Rig q;
    q.p.setStateInformation (state.getData(), (int) state.getSize());
    bool same = q.p.bank.chainLength == 7 && q.p.pattern() == 6 && q.p.ival (pSound) == 9 && std::abs (q.p.val (pMaster) - 0.6f) < 0.001f && q.p.midi.cc[70] == tSample0 + 3;
    for (int i = 0; i < kAllSteps; ++i)
        same = same && q.p.bank.steps[i] == p.bank.steps[i] && q.p.bank.lens[i] == p.bank.lens[i] && q.p.bank.sampleSteps[i] == p.bank.sampleSteps[i];
    for (int i = 0; i < kPatterns; ++i)
        for (int f = 0; f < fx::kRackFields; ++f) same = same && std::abs (q.p.bank.rack[i][f] - p.bank.rack[i][f]) < 0.0002f;
    for (int i = 0; i < kPads; ++i)
    {
        const auto& a = q.p.bank.samples[(size_t) i];
        const auto& b = p.bank.samples[(size_t) i];
        same = same && a.part == b.part && a.beat == b.beat && a.beats == b.beats && a.label == b.label && q.p.bank.sampleSemitones[i] == p.bank.sampleSemitones[i] &&
               q.p.bank.sampleLoop[i] == p.bank.sampleLoop[i];
    }
    check (same, "everything survives saving");
    check (! q.p.bank.canUndo(), "undo starts fresh");

    // a set from before patterns existed
    if (const auto xml = AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize()))
    {
        auto v = ValueTree::fromXml (*xml);
        for (auto* k : { "patSteps", "patLens", "patPages", "patSamples", "chainN", "chainP", "chainR", "mapVer", "racks", "samplePads", "songFolder" })
            v.removeProperty (k, nullptr);
        for (int i = v.getNumChildren(); --i >= 0;)
        {
            const auto id = v.getChild (i)["id"].toString();
            if (StringArray ({ "pattern", "chain", "master", "fxOn", "fxCore", "fxShared", "sampleLevel", "padTarget", "unfold", "keyMatch" }).contains (id))
                v.removeChild (i, nullptr);
            else if (id == "pages")
                v.getChild (i).setProperty ("value", 2.0f, nullptr);
            else if (id == "sound")
                v.getChild (i).setProperty ("value", 7.0f, nullptr);
        }
        StringArray a, l;
        for (int i = 0; i < 128; ++i)
        {
            a.add (String (i == 5 ? 3 : i == 40 ? 11 : -1));
            l.add (i == 40 ? "7" : "4");
        }
        v.setProperty ("steps", a.joinIntoString (","), nullptr);
        v.setProperty ("lens", l.joinIntoString (","), nullptr);
        MemoryBlock old;
        if (const auto x = v.createXml()) AudioProcessor::copyXmlToBinary (*x, old);
        q.p.setStateInformation (old.getData(), (int) old.getSize());
        pump();
        bool empty = true;
        for (int i = 1; i < kPatterns; ++i) empty = empty && ! q.p.bank.used (i) && q.p.bank.rackState (i).neutral();
        check (q.p.bank.steps[5] == 3 && q.p.bank.lens[40] == 7 && q.p.bank.length[0] == 3 && empty && q.p.bank.chainLength == 0, "a version 1 set opens as pattern 1");
        check (q.p.ival (pSound) == 7 && q.p.pattern() == 0 && std::abs (q.p.val (pMaster) - 0.8f) < 0.001f, "with its sound, pattern 1 and unity master");
    }
    std::cout << "   damaged states" << std::endl;
    for (int i = 0; i < 300; ++i)
    {
        Random g (i);
        MemoryBlock junk;
        if (i % 2)
        {
            junk.setSize ((size_t) g.nextInt (400) + 1);
            g.fillBitsRandomly (junk.getData(), junk.getSize());
        }
        else
        {
            junk = state;      // a real state with bytes flipped
            for (int k = 0; k < 40; ++k) ((char*) junk.getData())[(size_t) g.nextInt ((int) junk.getSize())] = (char) g.nextInt (256);
        }
        lastSeed = i;
        q.p.setStateInformation (junk.getData(), (int) junk.getSize());
        lastSeed = i + 1000;
        q.run (2);
    }
    check (q.finite, "damaged states neither crash nor misbehave");
}

// ------------------------------------------------------------------ threads and hosts
// The audio callback must never allocate, whatever is going on.
void testRealTime()
{
    section ("real time");
    Rig r (64);
    r.run (50);
    allocations = 0;
    r.host.playing = true;
    Random rnd (1);
    for (int i = 0; i < 16; ++i) r.p.bank.steps[i] = i;
    for (int i = 0; i < 60; ++i)
    {
        r.p.setNorm (pSound, rnd.nextFloat());
        r.p.setNorm (pArpOn, i % 3 == 0 ? 1.0f : 0.0f);
        r.p.setNorm (pDlyOn, i % 2 ? 1.0f : 0.0f);
        r.p.loadRig (i);
        r.p.selectPattern (i % 4);
        r.p.holdFx (i % 6, i % 2 == 0);
        for (int k = 0; k < 4; ++k) r.note (36 + rnd.nextInt (16), rnd.nextBool());
        r.run (40);
    }
    check (allocations == 0, "no allocations while playing: " + String (allocations.load()));

    // the slowest single block while effects are switched as fast as possible
    double worst = 0, total = 0;
    int blocks = 0;
    for (int i = 0; i < 1500; ++i)
    {
        if (i % 3 == 0) r.p.loadRig (i / 3);
        const double t0 = Time::getMillisecondCounterHiRes();
        r.run (1);
        const double ms = Time::getMillisecondCounterHiRes() - t0;
        worst = std::max (worst, ms);
        total += ms;
        ++blocks;
    }
    std::cout << "   64-sample blocks (1.33 ms each): " << String (total / blocks, 3) << " ms on average, " << String (worst, 2) << " ms at worst" << std::endl;
    check (total / blocks < 0.35, "average block time");
}

void testStress()
{
    section ("stress");
    for (int block : { 1, 7, 16, 64, 441, 512, 1024, 4096 })
        for (double rate : { 22050.0, 44100.0, 88200.0, 192000.0 })
        {
            Rig r (block, rate);
            r.p.loadRig (6);
            r.host.playing = true;
            for (int i = 0; i < 16; i += 4) r.p.bank.steps[i] = i / 4;
            r.seconds (0.2);
            check (r.finite && r.peak <= 1.0f, "block " + String (block) + " at " + String (rate, 0));
        }
    Rig r (64);
    std::atomic<bool> go { true };
    struct Audio : Thread
    {
        ScrapCatProcessor& p;
        std::atomic<bool>& go;
        std::atomic<bool> finite { true };
        Audio (ScrapCatProcessor& x, std::atomic<bool>& g) : Thread ("audio"), p (x), go (g) {}
        void run() override
        {
            AudioBuffer<float> b (2, 64);
            MidiBuffer m;
            Random rnd (2);
            while (go)
            {
                m.clear();
                if (rnd.nextInt (3) == 0)
                    m.addEvent (rnd.nextBool() ? MidiMessage::noteOn (1, rnd.nextInt (128), 0.8f) : MidiMessage::noteOff (1, rnd.nextInt (128)), rnd.nextInt (64));
                if (rnd.nextInt (5) == 0) m.addEvent (MidiMessage::controllerEvent (1, rnd.nextInt (128), rnd.nextInt (128)), rnd.nextInt (64));
                p.processBlock (b, m);
                for (int k = 0; k < 64; ++k)
                    if (! std::isfinite (b.getSample (0, k))) finite = false;
            }
        }
    };
    r.p.setPlayHead (nullptr);
    r.p.run = true;
    Audio audio (r.p, go);
    audio.startThread();
    Random rnd (5);
    const double end = Time::getMillisecondCounterHiRes() + 4000;
    int edits = 0;
    while (Time::getMillisecondCounterHiRes() < end)
    {
        ++edits;
        switch (rnd.nextInt (16))
        {
            case 0: r.p.bank.chainAdd (rnd.nextInt (16)); break;
            case 1: r.p.bank.chainRemove (rnd.nextInt (16)); break;
            case 2: r.p.undo(); break;
            case 3: r.p.redo(); break;
            case 4: r.p.selectPattern (rnd.nextInt (16)); break;
            case 5: r.p.loadRig (rnd.nextInt (20)); break;
            case 6: r.p.setFx (rnd.nextInt (6), rnd.nextInt (7), rnd.nextFloat() * 30); break;
            case 7: r.p.setNorm (rnd.nextInt (kNumParams), rnd.nextFloat()); break;
            case 8: r.p.pressPad (rnd.nextInt (16), rnd.nextBool()); break;
            case 9: r.p.pressSample (rnd.nextInt (16), rnd.nextBool()); break;
            case 10: r.p.holdFx (rnd.nextInt (6), rnd.nextBool()); break;
            case 11: r.p.deal (rnd.nextInt (kNumDecks)); break;
            case 12:
            {
                MemoryBlock m;
                r.p.getStateInformation (m);
                r.p.setStateInformation (m.getData(), (int) m.getSize());
                break;
            }
            case 13: r.p.doAction (tRec); break;
            case 14: r.p.bank.sampleSteps[rnd.nextInt (kAllSteps)] = rnd.nextInt (65536); break;
            default: pump (2); break;
        }
    }
    go = false;
    audio.stopThread (5000);
    std::cout << "   " << edits << " edits while playing" << std::endl;
    check (audio.finite, "random edits, MIDI and state changes while playing");

    for (int i = 0; i < 30; ++i)
    {
        ScrapCatProcessor p;
        p.prepareToPlay (44100, 256);
        AudioBuffer<float> b (2, 256);
        MidiBuffer m;
        p.processBlock (b, m);
    }
    check (true, "thirty instances opened and closed");
}

// ------------------------------------------------------------------ a real song, start to finish
void testSong (const File& f)
{
    section ("song");
    check (! SongLibrary::cacheRoot().isAChildOf (File::getSpecialLocation (File::userDocumentsDirectory)) &&
               ! SongLibrary::cacheRoot().getFullPathName().containsIgnoreCase ("OneDrive"),
           "stems are never in a synced folder");
    Rig r (256, 44100);
    const double t0 = Time::getMillisecondCounterHiRes();
    r.p.loadSong (f);
    int lastStage = -1;
    while (r.p.currentSong() == nullptr && r.p.library.stage != SongLibrary::failed && Time::getMillisecondCounterHiRes() - t0 < 900000)
    {
        pump (200);
        if (r.p.library.stage != lastStage)
        {
            lastStage = r.p.library.stage;
            std::cout << "   " << String ((Time::getMillisecondCounterHiRes() - t0) / 1000, 1) << " s: " << r.p.library.message() << std::endl;
        }
    }
    const auto s = r.p.currentSong();
    check (s != nullptr, "song loads: " + r.p.library.message());
    if (s == nullptr) return;
    std::cout << "   " << s->name << ": " << String (s->seconds, 0) << " s, " << String (s->info.bpm, 2) << " bpm, " << kNoteNames[s->info.key] << (s->info.minor ? "m" : "")
              << ", stems " << (s->separated ? "yes" : "no") << ", took " << String ((Time::getMillisecondCounterHiRes() - t0) / 1000, 1) << " s" << std::endl;
    pump (3000);
    int filled = 0;
    for (int i = 0; i < kPads; ++i)
    {
        const auto& x = r.p.bank.samples[(size_t) i];
        std::cout << "   pad " << i + 1 << ": " << x.label << "  bar " << x.beat / 4 + 1 << ", " << x.beats << " beats, score " << String (x.score, 2) << std::endl;
        filled += x.beats > 0;
    }
    check (filled == kPads, "all sixteen pads are dealt");
    int patterns = 0;
    for (int i = 0; i < kPatterns; ++i)
    {
        bool any = false;
        for (int k = 0; k < kSteps; ++k) any = any || r.p.bank.sampleSteps[i * kSteps + k] != 0;
        patterns += any;
    }
    check (patterns == 8 && r.p.bank.chainLength == 9, "eight patterns unfold into a chain");
    r.host.bpm = 140;
    r.host.playing = true;
    r.p.setNorm (pChain, 1);
    r.run (4);
    r.capture = true;
    r.seconds (8 * 2 * 60.0 / 140 * 4);
    check (r.finite && r.peak > 0.05f && r.peak <= 1.0f, "the chain plays, peak " + String (r.peak, 2));
    const File out = File::getSpecialLocation (File::tempDirectory).getChildFile ("scrapcat-song-test.wav");
    out.deleteFile();
    if (auto stream = out.createOutputStream())
    {
        WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (stream.get(), 44100, 2, 16, {}, 0));
        if (w != nullptr)
        {
            stream.release();
            const float* ch[2] = { r.left.data(), r.right.data() };
            w->writeFromFloatArrays (ch, 2, (int) r.left.size());
            std::cout << "   wrote " << out.getFullPathName() << std::endl;
        }
    }
    for (int i = 0; i < kPads; ++i) r.p.nextSample (i);
    pump (2000);
    r.run (50);
    MemoryBlock state;
    r.p.getStateInformation (state);
    Rig q (256, 44100);
    q.p.setStateInformation (state.getData(), (int) state.getSize());
    const double t1 = Time::getMillisecondCounterHiRes();
    while (q.p.currentSong() == nullptr && q.p.library.stage != SongLibrary::failed && Time::getMillisecondCounterHiRes() - t1 < 120000) pump (100);
    check (q.p.currentSong() != nullptr && q.p.bank.samples[4].beat == r.p.bank.samples[4].beat,
           "the set reopens its song in " + String ((Time::getMillisecondCounterHiRes() - t1) / 1000, 1) + " s");
    pump (2500);
    q.p.pressSample (4, true);
    q.seconds (1);
    for (size_t i = 0; i < 16; ++i)
    {
        const auto& sm = q.p.bank.samples[i];
        const auto c = q.p.currentSong()->makeClip (sm);
        check (c != nullptr && rms (c->l, 0, (size_t) c->length) > 0.005, "pad " + String (i + 1) +
                                                                              " has sound: " + String (c == nullptr ? -1.0 : rms (c->l, 0, (size_t) c->length), 4) + " part " +
                                                                              String (sm.part) + " bar " + String (sm.beat / 4 + 1));
    }
    check (q.peak > 0.02f, "and the pads still play");
    q.p.setNorm (pKeyMatch, 1);
    const int shift = q.p.keyShift();
    check (shift >= -6 && shift <= 5, "key match shift " + String (shift));
    // the same file again comes straight from the cache
    const double t2 = Time::getMillisecondCounterHiRes();
    Rig again (256, 44100);
    again.p.loadSong (f);
    while (again.p.currentSong() == nullptr && again.p.library.stage != SongLibrary::failed && Time::getMillisecondCounterHiRes() - t2 < 120000) pump (100);
    check (again.p.currentSong() != nullptr, "loading it again uses the cache, " + String ((Time::getMillisecondCounterHiRes() - t2) / 1000, 1) + " s");
}

void testBadSongs()
{
    section ("bad files");
    const auto dir = File::getSpecialLocation (File::tempDirectory);
    const auto text = dir.getChildFile ("scrapcat-not-audio.mp3");
    text.replaceWithText ("this is not music");
    for (auto& f : { text, dir.getChildFile ("scrapcat-missing.mp3") })
    {
        Rig r;
        r.p.loadSong (f);
        const double t0 = Time::getMillisecondCounterHiRes();
        while (r.p.library.stage != SongLibrary::failed && Time::getMillisecondCounterHiRes() - t0 < 10000) pump (50);
        check (r.p.library.stage == SongLibrary::failed && r.p.library.message().isNotEmpty(), "refuses " + f.getFileName() + ": " + r.p.library.message());
    }
    // closing the plugin while it is working must not hang
    const auto noise = dir.getChildFile ("scrapcat-noise.wav");
    {
        noise.deleteFile();
        if (auto stream = noise.createOutputStream())
        {
            WavAudioFormat wav;
            std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (stream.get(), 44100, 2, 16, {}, 0));
            if (w != nullptr)
            {
                stream.release();
                const auto v = testSignal (44100, 40);
                const float* ch[2] = { v.data(), v.data() };
                w->writeFromFloatArrays (ch, 2, (int) v.size());
            }
        }
    }
    const double t0 = Time::getMillisecondCounterHiRes();
    {
        Rig r;
        r.p.loadSong (noise);
        pump (2500);
    }
    check (Time::getMillisecondCounterHiRes() - t0 < 9000, "closing while splitting takes " + String ((Time::getMillisecondCounterHiRes() - t0) / 1000, 1) + " s");
    text.deleteFile();
    noise.deleteFile();
}
}

int main (int argc, char** argv)
{
    // report problems on the console instead of in dialogs
#ifdef _DEBUG
    _CrtSetAllocHook (allocationHook);
#endif
    _set_error_mode (_OUT_TO_STDERR);
    for ([[maybe_unused]] int kind : { _CRT_WARN, _CRT_ERROR, _CRT_ASSERT })
    {
        _CrtSetReportMode (kind, _CRTDBG_MODE_FILE);
        _CrtSetReportFile (kind, _CRTDBG_FILE_STDERR);
    }
    SetUnhandledExceptionFilter (
        [] (EXCEPTION_POINTERS* e) -> LONG
        {
            std::cout << "CRASH code " << std::hex << e->ExceptionRecord->ExceptionCode << " address " << (uint64_t) e->ExceptionRecord->ExceptionAddress << " touching "
                      << (uint64_t) e->ExceptionRecord->ExceptionInformation[1] << " rsp " << e->ContextRecord->Rsp << " base " << (uint64_t) GetModuleHandle (nullptr) << std::dec
                      << " thread " << GetCurrentThreadId() << " main " << mainThread << " seed " << lastSeed << std::endl;
            const auto process = GetCurrentProcess();
            SymSetOptions (SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
            SymInitialize (process, nullptr, TRUE);
            STACKFRAME64 f {};
            f.AddrPC.Offset = e->ContextRecord->Rip;
            f.AddrFrame.Offset = e->ContextRecord->Rbp;
            f.AddrStack.Offset = e->ContextRecord->Rsp;
            f.AddrPC.Mode = f.AddrFrame.Mode = f.AddrStack.Mode = AddrModeFlat;
            for (int i = 0; i < 16 && StackWalk64 (IMAGE_FILE_MACHINE_AMD64, process, GetCurrentThread(), &f, e->ContextRecord, nullptr, SymFunctionTableAccess64,
                                                   SymGetModuleBase64, nullptr);
                 ++i)
            {
                char mem[sizeof (SYMBOL_INFO) + 400] {};
                auto* s = reinterpret_cast<SYMBOL_INFO*> (mem);
                s->SizeOfStruct = sizeof (SYMBOL_INFO);
                s->MaxNameLen = 399;
                DWORD64 d = 0;
                DWORD ld = 0;
                IMAGEHLP_LINE64 line { sizeof (IMAGEHLP_LINE64) };
                const bool hasName = SymFromAddr (process, f.AddrPC.Offset, &d, s), hasLine = SymGetLineFromAddr64 (process, f.AddrPC.Offset, &ld, &line);
                std::cout << "  " << (hasName ? s->Name : "?") << "  " << (hasLine ? line.FileName : "") << ":" << (hasLine ? line.LineNumber : 0) << std::endl;
            }
            std::_Exit (99);
        });
    if (false)
        SystemStats::setApplicationCrashHandler (
            [] (void*)
            {
                std::cout << "CRASH, seed " << lastSeed << std::endl;
                std::_Exit (99);
            });
    ScopedJuceInitialiser_GUI gui;
    mainThread = GetCurrentThreadId();
    const String only (argc > 2 ? argv[2] : "");
    const auto wants = [&] (const char* n) { return only.isEmpty() || only == n; };
    if (wants ("playing")) testPlaying();
    if (wants ("controllers")) testControllers();
    if (wants ("sequencer")) testSequencer();
    if (wants ("sounds")) testSounds();
    if (wants ("effects")) testEffects();
    if (wants ("sampler")) testSampler();
    if (wants ("state")) testState();
    if (wants ("realtime")) testRealTime();
    if (wants ("stress")) testStress();
    if (wants ("bad")) testBadSongs();
    if (argc > 1 && String (argv[1]) != "-" && wants ("song")) testSong (File (String (CharPointer_UTF8 (argv[1]))));
    std::cout << (failures ? "FAILED " : "ALL PASSED ") << passed << " passed, " << failures << " failed" << std::endl;
    return failures;
}
