// Draws every page, clicks real controls in a real window and measures redraw cost.
// usage: WindowTest outputFolder [song.mp3]
#include "../Source/Editor.h"
#include <iostream>
#define NOGDI
#define NOMINMAX
#include <windows.h>
using namespace juce;

namespace
{
int failures = 0, passed = 0;
void check (bool ok, const String& what)
{
    ++(ok ? passed : failures);
    if (! ok) std::cout << "FAIL " << what << std::endl;
}
void pump (int ms)
{
    MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

void snapshot (Component& c, const File& f)
{
    f.deleteFile();
    FileOutputStream out (f);
    PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds(), true, 1.25f), out);
}

double cpuMilliseconds()
{
    FILETIME a, b, k, u;
    GetProcessTimes (GetCurrentProcess(), &a, &b, &k, &u);
    const auto v = [] (FILETIME f) { return (double) (((uint64) f.dwHighDateTime << 32) | f.dwLowDateTime) / 1.0e4; };
    return v (k) + v (u);
}

struct Audio : Thread
{
    ScrapCatProcessor& p;
    explicit Audio (ScrapCatProcessor& x) : Thread ("audio"), p (x) {}
    void run() override
    {
        AudioBuffer<float> b (2, 480);
        MidiBuffer m;
        while (! threadShouldExit())
        {
            m.clear();
            p.processBlock (b, m);
            wait (10);
        }
    }
};
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    if (argc < 2) return 1;
    const File dir { String (CharPointer_UTF8 (argv[1])) };
    dir.createDirectory();
    ScrapCatProcessor p;
    p.midi.loadMiniLab();
    p.prepareToPlay (48000, 480);

    // ---- every page, with something on it
    for (int i = 0; i < 4; ++i) p.bank.steps[i * 4] = i * 3;
    p.loadRig (8);
    p.bank.rack[0][2 * fx::kFieldsPerSlot + 6] = (float) 0xA5A5;
    for (int q : { 0, 0, 1, 2, 2, 3 }) p.bank.chainAdd (q);
    for (int q = 1; q < 4; ++q) p.bank.steps[q * kSteps + 2] = q;
    p.bank.length[2] = 4;
    if (argc > 2)
    {
        p.loadSong (File (String (CharPointer_UTF8 (argv[2]))));
        for (int i = 0; i < 3000 && p.currentSong() == nullptr && p.library.stage != SongLibrary::failed; ++i) pump (100);
        check (p.currentSong() != nullptr, "song for the pictures");
        pump (2500);
    }
    std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
    auto* window = dynamic_cast<ScrapCatEditor*> (ed.get());
    Audio audio (p);
    audio.startThread();
    p.pressPad (4, true);
    p.pressSample (9, true);
    p.run = true;
    const char* const names[3] = { "deck", "fx", "ripper" };
    for (int t = 0; t < 3; ++t)
    {
        window->showTab (t);
        pump (700);
        snapshot (*ed, dir.getChildFile (String ("page_") + names[t] + ".png"));
    }
    window->showTab (0);
    window->showSong (true);
    pump (300);
    snapshot (*ed, dir.getChildFile ("page_song.png"));
    window->showSong (false);
    p.pressPad (4, false);
    p.run = false;
    audio.stopThread (1000);
    ed.reset();

    // ---- real clicks
    ScrapCatProcessor c;
    c.midi.loadMiniLab();
    c.prepareToPlay (48000, 480);
    ed.reset (c.createEditor());
    window = dynamic_cast<ScrapCatEditor*> (ed.get());
    ed->setTopLeftPosition (30, 30);
    ed->addToDesktop (ComponentPeer::windowIsTemporary);
    ed->setAlwaysOnTop (true);
    ed->setVisible (true);
    ed->toFront (true);
    pump (800);
    const auto hwnd = (HWND) ed->getPeer()->getNativeHandle();
    RECT rc;
    GetClientRect (hwnd, &rc);
    const double k = rc.right / (double) skin::W;
    const auto at = [k] (float x, float y) { return MAKELPARAM ((int) (x * k), (int) (y * k)); };
    // the mouse goes in through JUCE's own door: posted window messages lose their releases on some machines
    auto* peer = ed->getPeer();
    const double kl = ed->getWidth() / (double) skin::W;
    juce::int64 when = juce::Time::currentTimeMillis();
    const auto send = [&] (float x, float y, bool down)
    {
        when += 400;      // far enough apart that no two presses make a double-click
        peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, { (float) (x * kl), (float) (y * kl) },
                                down ? juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys(),
                                juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, when);
        pump (25);
    };
    const auto click = [&] (float x, float y)
    {
        send (x, y, false);
        send (x, y, true);
        send (x, y, false);
        pump (40);
    };
    const auto dragBy = [&] (float x, float y, float dy)
    {
        send (x, y, false);
        send (x, y, true);
        for (int i = 1; i <= 6; ++i) send (x, y + dy * (float) i / 6, true);
        send (x, y + dy, false);
        pump (40);
    };
    click (56, 348);
    check (c.bank.steps[0] == 0, "place a step");
    click (56, 348);
    check (c.bank.steps[0] == -1, "remove it");
    click (56, 348);
    dragBy (1042, 35, 60);
    check (c.val (pMaster) < 0.55f, "master knob turns down, now " + String (c.val (pMaster)));
    dragBy (1042, 35, -120);
    check (c.val (pMaster) > 0.9f, "and up");
    c.setNorm (pMaster, 0.8f);
    dragBy (453, 364, -60);
    check (c.val (pCutoff) > 0.8f, "cutoff knob");
    click (150, 604);
    click (540 + 78 + 20, 138);
    check (c.pattern() == 1, "SONG view, pattern 2");
    click (730, 260);
    check (c.bank.chainLength == 1 && c.bank.chainPattern[0] == 1, "add to chain");
    click (557, 220);
    check (c.bank.chainRepeat[0] == 2, "repeat a block");
    click (595, 260);
    check (c.on (pChain), "chain on");
    click (805, 35);
    check (c.bank.chainRepeat[0] == 1, "UNDO button");
    click (150, 604);
    click (600, 180);
    check (c.lootSel == 0, "loot card");
    click (1010, 260);
    check (c.selPad == 1, "equip");

    click (226 + 122 + 57, 35);      // FX page
    click (760, 150);
    check (c.currentRig == 1 && ! c.bank.rackState (1).neutral(), "next rig, for pattern 2");
    click (14 + 60, 496);
    check (c.bank.rack[1][4] < 0.5f, "slot 1 switched off");
    click (14 + 156, 496);
    check (c.bank.rack[1][5] < 0.5f, "unlinked from the dial");
    click (14 + 20 + 21 * 4, 527);
    check (((int) c.bank.rack[1][6] >> 4 & 1) == 1, "a step lit");
    dragBy (108, 416, -60);
    check (c.bank.rack[1][1] > 0.7f, "amount knob " + String (c.bank.rack[1][1].load()));
    dragBy (138, 172, -60);
    check (c.val (pFxCore) > 0.7f, "CORE dial");
    click (840, 117);
    check (! c.on (pFxOn), "FX off");
    click (840, 117);
    click (14 + 174, 360);
    check (c.bank.rack[1][0] > 0 && c.bank.rack[1][0] != (float) fx::tube, "next effect");
    click (978, 117);
    check (c.on (pFxShared), "all patterns");
    click (978, 117);

    click (226 + 244 + 57, 35);      // RIPPER page
    click (56, 348);
    check (c.bank.sampleSteps[c.cellAt (0, 0)] == 1, "a sample step");
    click (19 + 72.7f * 5 + 30, 710);
    check (c.selSample == 5, "select a sample pad");
    click (700, 438);
    check (! c.bank.sampleLoop[5], "plays once");
    dragBy (576, 466, -40);
    check (c.bank.sampleSemitones[5] > 2, "pitch " + String (c.bank.sampleSemitones[5].load()));
    dragBy (876, 408, -70);
    check (c.val (pUnfold) > 0.2f, "UNFOLD");
    click (957, 522);
    check (c.ival (pPadTarget) == 1, "pads play samples");
    click (850, 522);
    check (c.on (pKeyMatch), "match key");
    click (226 + 57, 35);

    for (int t = 0; t < 3; ++t)
        for (float y = 5; y < skin::H; y += 33)      // nothing anywhere may crash when clicked
        {
            window->showTab (t);
            for (float x = 5; x < skin::W; x += 47)
            {
                if (t == ScrapCatEditor::ripper && x < 200 && y > 90 && y < 290) continue;      // would open a file dialog
                PostMessage (hwnd, WM_LBUTTONDOWN, MK_LBUTTON, at (x, y));
                PostMessage (hwnd, WM_LBUTTONUP, 0, at (x, y));
                pump (4);
                PopupMenu::dismissAllActiveMenus();
            }
        }
    pump (300);
    check (true, "clicked everywhere");

    // ---- cost
    for (int t = 0; t < 3; ++t)
    {
        window->showTab (t);
        const auto measure = [&] (const String& what)
        {
            pump (600);
            const double c0 = cpuMilliseconds(), t0 = Time::getMillisecondCounterHiRes();
            pump (3000);
            std::cout << "   " << names[t] << " " << what << ": " << String (100 * (cpuMilliseconds() - c0) / (Time::getMillisecondCounterHiRes() - t0), 1) << "% of a core"
                      << std::endl;
        };
        c.run = false;
        measure ("idle");
        c.run = true;
        Audio busy (c);
        busy.startThread();
        measure ("playing (includes audio)");
        busy.stopThread (1000);
        c.run = false;
    }
    ed->setSize (720, 468);
    pump (200);
    ed->setSize (1800, 1170);
    pump (300);
    check (true, "resizes");
    for (int i = 0; i < 12; ++i)
    {
        ed.reset();
        ed.reset (c.createEditor());
        pump (40);
    }
    check (true, "opens and closes repeatedly");
    ed.reset();
    std::cout << (failures ? "FAILED " : "ALL PASSED ") << passed << " passed, " << failures << " failed" << std::endl;
    return failures;
}
