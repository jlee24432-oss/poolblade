#include "Core/Serrated.h"
#include "App/PluginLook.h"
#include "App/Palette.h"
#include "Core/Arrange.h"
#include "Core/Demo.h"
#include "App/DeckBooth.h"
#include "Engine/Tune.h"
#include <thread>
#include "App/TempoBox.h"
// Draws every blade, drives it as a person and as a controller would, and measures it.
//   WindowTest folder [seconds of random use]
#include "App/MainWindow.h"
#include "App/DeckBooth.h"
#include "Engine/FxCore.h"
#include "App/LivePilot.h"
#include "App/Osc.h"
#include "App/AiChat.h"
#include "App/McpServer.h"
#include "App/Secrets.h"
#include "Core/NoteTools.h"
#include "Check.h"
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#include <crtdbg.h>
#elif JUCE_MAC
#include <mach/mach.h>
#endif

using namespace lb;

// the program beside this test, as this system names it
#if JUCE_WINDOWS
static const char* const kProgram = "Loopblade.exe";
#else
static const char* const kProgram = "Loopblade";
#endif

namespace lbtest
{
std::vector<Test>& tests()
{
    static std::vector<Test> t;
    return t;
}
void fail (const char*, int line, const juce::String& what)
{
    if (++failures < 100) std::printf ("    FAILED line %d: %s\n", line, what.toRawUTF8());
}
}

namespace
{
using namespace lbtest;
namespace nt = lb::notes;
juce::File outFolder, dataFolder;

void pump (int ms)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

void shot (juce::Component& c, const juce::String& name)
{
    const auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
    juce::PNGImageFormat png;
    const auto f = outFolder.getChildFile (name + ".png");
    f.deleteFile();
    juce::FileOutputStream out (f);
    png.writeImageToStream (img, out);
}

juce::MouseEvent mouse (juce::Component& c, juce::Point<int> p, juce::Point<int> down, juce::ModifierKeys mods, int clicks = 1)
{
    return { juce::Desktop::getInstance().getMainMouseSource(),
             p.toFloat(),
             mods,
             juce::MouseInputSource::defaultPressure,
             0,
             0,
             0,
             0,
             &c,
             &c,
             juce::Time::getCurrentTime(),
             down.toFloat(),
             juce::Time::getCurrentTime(),
             clicks,
             p != down };
}

void click (juce::Component& c, juce::Point<int> p, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier)
{
    c.mouseDown (mouse (c, p, p, mods));
    c.mouseUp (mouse (c, p, p, mods));
}

void drag (juce::Component& c, juce::Point<int> a, juce::Point<int> b, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier)
{
    c.mouseDown (mouse (c, a, a, mods));
    for (int i = 1; i <= 6; ++i) c.mouseDrag (mouse (c, a + (b - a) * i / 6, a, mods));
    c.mouseUp (mouse (c, b, a, mods));
}

// House and Dubstep are plug-ins in windows of their own: the one in front is looked in first
juce::Component* toolFirst (juce::Component& c)
{
    if (auto* m = dynamic_cast<MainComponent*> (&c))
        if (auto* t = m->toolInFront(); t != nullptr && t->isVisible()) return t;
    return nullptr;
}

juce::Component* findTitled (juce::Component& c, const juce::String& title)
{
    if (auto* t = toolFirst (c))
        if (auto* r = findTitled (*t, title)) return r;
    for (auto* k : c.getChildren())
    {
        if (! k->isVisible()) continue;
        if (k->getTitle() == title) return k;
        if (auto* r = findTitled (*k, title)) return r;
    }
    return nullptr;
}

juce::Button* findButton (juce::Component& c, const juce::String& text)
{
    if (auto* t = toolFirst (c))
        if (auto* r = findButton (*t, text)) return r;
    for (auto* k : c.getChildren())
    {
        if (! k->isVisible()) continue;
        if (auto* b = dynamic_cast<juce::Button*> (k); b != nullptr && b->getButtonText() == text) return b;
        if (auto* r = findButton (*k, text)) return r;
    }
    return nullptr;
}

// the dialog over everything, if one is open
juce::Component* overlayOf (MainComponent& m)
{
    for (auto* c : m.getChildren())
        if (c->isVisible() && c->getProperties().contains ("overlay")) return c;
    return nullptr;
}

struct FakePad final : PadSource
{
    static inline PadState state;
    PadState read() override { return state; }
};

// what this process holds of its own
juce::int64 memory()
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX m {};
    GetProcessMemoryInfo (GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&m), sizeof (m));
    return (juce::int64) m.PrivateUsage;
#elif JUCE_MAC
    task_vm_info_data_t info {};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info (mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t> (&info), &count) != KERN_SUCCESS) return 0;
    return (juce::int64) info.phys_footprint;
#else
    return 0;
#endif
}

juce::Random rnd (2026);

// ================================================================ tests
void testPages (MainComponent& m)
{
    for (auto& n : m.pageNames())
    {
        m.showPage (n);
        CHECK (m.currentPage() == n);
        m.finishAnimation();
        pump (120);
        shot (m, "page-" + n);
        // small, large, and back
        for (auto [w, h] : { std::pair (1000, 640), { 2560, 1400 }, { 1440, 860 } })
        {
            m.setSize (w, h);
            pump (10);
            if (w == 1000) shot (m, "small-" + n);
            // everything on the page is inside it, and nothing has an empty size
            for (auto* c : Navigator::candidates (m))
                if (c->isShowing() || c->isVisible())
                {
                    if (c->findParentComponentOfClass<juce::Viewport>() != nullptr || c->findParentComponentOfClass<juce::AudioDeviceSelectorComponent>() != nullptr) continue;
                    const auto r = m.getLocalArea (c, c->getLocalBounds());
                    const bool ok = ! r.isEmpty() && m.getLocalBounds().expanded (2).contains (r);
                    if (! ok) std::printf ("    %s: %s at %s\n", n.toRawUTF8(), (c->getTitle() + c->getName()).toRawUTF8(), r.toString().toRawUTF8());
                    CHECK (ok);
                }
        }
    }
    // the blades themselves, by mouse
    m.showPage ("Home");
    m.finishAnimation();
    for (auto& n : m.pageNames())
    {
        if (n == m.currentPage()) continue;
        const auto p = m.bladeOf (n).getCentre();
        auto* at = m.getComponentAt (p);
        if (at != &m)
            std::printf ("    over the %s blade is %s %s\n", n.toRawUTF8(), at != nullptr ? typeid (*at).name() : "nothing", at != nullptr ? at->getName().toRawUTF8() : "");
        CHECK (at == &m);
        if (at != nullptr) click (*at, at->getLocalPoint (&m, p));
        CHECK (m.currentPage() == n);
        m.finishAnimation();
    }
    m.showPage ("Playlist");
    CHECK (m.currentPage() == "Playlist");
    pump (500);      // the slide itself
    shot (m, "after-slide");
}

void testRack (MainComponent& m, Studio& s)
{
    s.newProject (Project::houseTemplate());
    m.showPage ("Rack");
    m.finishAnimation();
    auto* grid = findTitled (m, "Channel rack");
    CHECK (grid != nullptr);
    if (grid == nullptr) return;
    const Id kick = s.doc.get().channels[0].id;
    CHECK (! hasStep (*s.selectedPattern(), kick, 1));
    const int w = (grid->getWidth() - 336 - 8) / 16;
    click (*grid, { 336 + w + w / 2, 20 });
    CHECK (hasStep (*s.selectedPattern(), kick, 1));
    s.doc.undo();
    CHECK (! hasStep (*s.selectedPattern(), kick, 1));
    // paint four steps in one undo
    drag (*grid, { 336 + w * 5 + w / 2, 20 }, { 336 + w * 7 + w / 2, 20 });
    CHECK (hasStep (*s.selectedPattern(), kick, 5) && hasStep (*s.selectedPattern(), kick, 7));
    while (s.doc.canUndo()) s.doc.undo();
    // piano roll
    s.selectPattern (s.doc.get().patterns[1]->id);
    for (auto& c : s.doc.get().channels)
        if (c.name == "Bass") s.selectChannel (c.id);
    pump (50);
    shot (m, "rack-bass");
    auto* roll = findTitled (m, "Piano roll");
    CHECK (roll != nullptr);
    if (roll == nullptr) return;
    auto count = [&] { return s.selectedPattern()->notes.contains (s.channel) ? (int) s.selectedPattern()->notes.at (s.channel).size() : 0; };
    const int before = count();
    click (*roll, { roll->getWidth() - 66, 30 });
    CHECK_EQ (count(), before + 1);
    click (*roll, { roll->getWidth() - 66, 30 }, juce::ModifierKeys::rightButtonModifier);
    CHECK_EQ (count(), before);
    while (s.doc.canUndo()) s.doc.undo();
    if (auto* b = findButton (m, "Sound")) b->triggerClick();
    pump (80);
    shot (m, "rack-sound");
    if (auto* b = findButton (m, "Piano roll")) b->triggerClick();
    pump (50);
}

void testPlaylist (MainComponent& m, Studio& s)
{
    s.newProject (Project::blank());
    s.doc.edit ("", [] (Project& p) { p.addChannel (DeviceKind::drums, "Kick"); });
    m.showPage ("Playlist");
    m.finishAnimation();
    auto* v = findTitled (m, "Playlist");
    juce::Component* view = nullptr;
    for (auto* c : Navigator::candidates (m))
        if (c->getTitle() == "Playlist" && c->getProperties().contains ("nav")) view = c;
    (void) v;
    CHECK (view != nullptr);
    if (view == nullptr) return;
    click (*view, { 190, 144 });
    CHECK_EQ ((int) s.doc.get().lanes[0].clips.size(), 1);
    if (s.doc.get().lanes[0].clips.empty()) return;
    const Tick start = s.doc.get().lanes[0].clips[0].start;
    CHECK_EQ (start % (kPpq * 4), (Tick) 0);
    s.doc.undo();
    CHECK (s.doc.get().lanes[0].clips.empty());
    s.doc.redo();
    click (*view, { 190, 144 }, juce::ModifierKeys::rightButtonModifier);
    CHECK (s.doc.get().lanes[0].clips.empty());
    // ruler seeks
    click (*view, { 400, 42 });
    juce::AudioBuffer<float> b (2, 512);
    s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
    CHECK (s.engine.getBeat() > 0);
    // ---- the timeline: a locator by double-click, moved, and the loop moved whole
    s.newProject (Project::houseTemplate());
    pump (50);
    const auto dbl = [&] (juce::Point<int> p) { view->mouseDoubleClick (mouse (*view, p, p, juce::ModifierKeys::leftButtonModifier)); };
    dbl ({ 420, 42 });
    CHECK_EQ ((int) s.doc.get().locators.size(), 1);
    if (! s.doc.get().locators.empty())
    {
        const Tick was = s.doc.get().locators[0].at;
        const int x = 168 + (int) std::lround ((double) was * (view->getWidth() - 198) / 61440);
        drag (*view, { x + 3, 42 }, { x + 160, 42 }, juce::ModifierKeys::leftButtonModifier);
        CHECK (s.doc.get().locators[0].at > was + kPpq * 4);
        const auto text = toText (s.doc.get());
        const auto back = fromText ({ text.toRawUTF8(), text.getNumBytesAsUTF8() });
        CHECK (back.ok && back.project.locators.size() == 1 && back.project.locators[0].at == s.doc.get().locators[0].at);
        s.doc.undo();
        CHECK_EQ (s.doc.get().locators[0].at, was);
    }
    // the beat ruler: along scrolls, up and down zooms; the overview; none of it may edit the song
    const auto before = s.doc.getRevision();
    drag (*view, { 500, 100 }, { 420, 100 }, juce::ModifierKeys::leftButtonModifier);
    drag (*view, { 500, 100 }, { 500, 160 }, juce::ModifierKeys::leftButtonModifier);
    pump (60);
    shot (m, "timeline-zoomed");
    drag (*view, { 600, 8 }, { 700, 30 }, juce::ModifierKeys::leftButtonModifier);
    dbl ({ 500, 100 });      // the whole song again
    CHECK_EQ (s.doc.getRevision(), before);
    // ---- the loop, by its bar and keys
    {
        s.doc.edit ("",
                    [] (Project& q)
                    {
                        q.loopStart = kPpq * 4;
                        q.loopEnd = kPpq * 12;
                        q.loop = false;
                    });
        pump (40);
        view->keyPressed (juce::KeyPress ('[', {}, '['));
        CHECK_EQ (s.doc.get().loopEnd, kPpq * 8);
        view->keyPressed (juce::KeyPress (']', {}, ']'));
        view->keyPressed (juce::KeyPress ('}', {}, '}'));
        CHECK_EQ (s.doc.get().loopStart, kPpq * 12);
        CHECK_EQ (s.doc.get().loopEnd, kPpq * 20);
        CHECK (s.doc.get().loop);
        if (auto* b2 = findButton (m, "In")) b2->triggerClick();
        if (auto* b2 = findButton (m, "+ Marker")) b2->triggerClick();
        pump (60);
        CHECK (s.doc.get().punchIn);
        s.doc.edit ("", [] (Project& q) { q.locators = { { q.newId(), 0, "Intro" }, { q.newId(), kPpq * 16, "Drop" }, { q.newId(), kPpq * 32, "3" } }; });
        pump (60);
        shot (m, "timeline");
    }
    // ---- the grid, by its shortcuts
    for (const char k : { '1', '1', '3', '2', '4', '4', '5', '1', '5', '3' })
    {
        view->keyPressed (juce::KeyPress (k, juce::ModifierKeys::ctrlModifier, 0));
        pump (5);
        m.createComponentSnapshot (m.getLocalBounds(), true, 0.4f);
    }
    s.newProject (Project::houseTemplate());
    pump (50);
}

// Fade handles by mouse, and the clip editor.
void testFades (MainComponent& m, Studio& s)
{
    s.newProject (Project::blank());
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-fade.wav");
    {
        juce::AudioBuffer<float> b (2, 48000 * 4);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, 0.4f * (float) std::sin (i * 0.05));
        std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), 48000, 2, 16, {}, 0));
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    Id id = 0;
    s.doc.edit ("clip",
                [&] (Project& p)
                {
                    auto c = s.makeAudioClip (p, f, 0);
                    c.length = kPpq * 16;
                    id = c.id;
                    p.lanes[0].clips.push_back (c);
                });
    m.showPage ("Playlist");
    m.finishAnimation();
    pump (200);
    juce::Component* grid = nullptr;
    for (auto* c : Navigator::candidates (m))
        if (c->getTitle() == "Playlist" && c->getProperties().contains ("nav")) grid = c;
    CHECK (grid != nullptr);
    if (grid == nullptr) return;
    // the view so far: 52.75 pixels a bar, heads 168 wide, timeline 112 high
    const int y = 112 + 2 + 5, left = 168, right = left + (grid->getWidth() - 198) / 4;
    const bool fits = right < grid->getWidth();
    drag (*grid, { left + 12, y }, { left + 96, y }, juce::ModifierKeys::leftButtonModifier);
    CHECK (s.doc.get().clip (id) != nullptr && s.doc.get().clip (id)->fadeIn > kPpq && s.doc.get().clip (id)->start == 0);
    if (fits)
    {
        drag (*grid, { right - 14, y }, { right - 90, y }, juce::ModifierKeys::leftButtonModifier);
        CHECK (s.doc.get().clip (id)->fadeOut > kPpq && s.doc.get().clip (id)->length == kPpq * 16);
    }
    pump (100);
    shot (m, "fades");
    s.doc.undo();
    s.doc.undo();
    CHECK (s.doc.get().clip (id) != nullptr && s.doc.get().clip (id)->fadeIn == 0 && s.doc.get().clip (id)->fadeOut == 0);
    s.newProject (Project::houseTemplate());
    f.deleteFile();
}

// Audio to notes, the clip section, the groove section and the library, as someone would use them.
void testClipAndGroove (MainComponent& m, Studio& s)
{
    s.newProject (Project::blank());
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-tune.wav");
    {
        juce::AudioBuffer<float> b (2, 48000 * 4);
        b.clear();
        const int keys[] = { 60, 64, 67, 72, 67, 64, 62, 60 };
        for (int k = 0; k < 8; ++k)
            for (int i = 0; i < 21000; ++i)
                for (int c = 0; c < 2; ++c)
                    b.setSample (c, k * 24000 + i,
                                 0.3f * std::min (1.0f, (float) i / 200) * std::min (1.0f, (float) (21000 - i) / 400) *
                                     (float) std::sin (i * juce::MathConstants<double>::twoPi * 440 * std::exp2 ((keys[k] - 69) / 12.0) / 48000));
        std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), 48000, 2, 16, {}, 0));
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    Id id = 0;
    s.doc.edit ("clip",
                [&] (Project& p)
                {
                    p.bpm = 120;
                    auto c = s.makeAudioClip (p, f, kPpq * 4);
                    c.audio.markers = { { 0, 0 }, { 8, 4 } };
                    c.audio.warp = true;
                    c.length = kPpq * 8;
                    id = c.id;
                    p.lanes[0].clips.push_back (c);
                });
    m.showPage ("Playlist");
    m.finishAnimation();
    s.clip = id;
    pump (300);
    shot (m, "clip-audio");
    const auto lanes = s.doc.get().lanes.size();
    s.toNotes (id, Listen::automatic);
    CHECK (s.isListening());
    for (int i = 0; i < 100 && s.isListening(); ++i) pump (50);
    CHECK (! s.isListening());
    const auto* made = s.doc.get().clip (s.clip);
    CHECK (made != nullptr && made->type == ClipType::pattern && made->start == kPpq * 4 && made->length == kPpq * 8);
    if (made != nullptr && made->type == ClipType::pattern)
    {
        const auto p = s.doc.get().pattern (made->pattern);
        CHECK (p && p->length == kPpq * 8 && p->notes.size() == 1);
        if (p && p->notes.size() == 1)
        {
            const auto& n = p->notes.begin()->second;
            CHECK_EQ ((int) n.size(), 8);
            const int keys[] = { 60, 64, 67, 72, 67, 64, 62, 60 };
            for (size_t i = 0; i < std::min<size_t> (8, n.size()); ++i)
            {
                CHECK_EQ (n[i].key, keys[i]);
                CHECK_NEAR ((double) n[i].start, (double) (Tick) i * kPpq, 40);
            }
        }
    }
    CHECK (s.doc.get().clip (id) != nullptr);      // the recording is still there
    pump (200);
    shot (m, "clip-pattern");
    s.doc.undo();
    CHECK_EQ (s.doc.get().lanes.size(), lanes);
    // the clip deleted while it is being listened to
    s.toNotes (id, Listen::melody);
    s.doc.edit ("x", [&] (Project& p) { p.lanes[0].clips.clear(); });
    for (int i = 0; i < 100 && s.isListening(); ++i) pump (50);
    CHECK (! s.isListening());
    s.doc.undo();
    s.toNotes (id, Listen::chords);
    s.newProject (Project::houseTemplate());      // and another song opened meanwhile
    CHECK (! s.isListening());
    // ---- groove
    m.showPage ("Rack");
    m.finishAnimation();
    if (auto* b = findButton (m, "Groove")) b->triggerClick();
    pump (100);
    auto* box = dynamic_cast<juce::ComboBox*> (findTitled (m, "Groove"));
    CHECK (box != nullptr);
    if (box != nullptr)
    {
        box->setSelectedId (14);
        pump (50);
        CHECK (! s.selectedPattern()->groove.steps.empty());
        shot (m, "rack-groove");
        auto* steps = findTitled (m, "Groove steps");
        CHECK (steps != nullptr);
        if (steps != nullptr)
        {
            const auto before = s.selectedPattern()->groove;
            drag (*steps, { steps->getWidth() / 2 + 8, 60 }, { steps->getWidth() / 2 + 30, 40 }, juce::ModifierKeys::leftButtonModifier);
            CHECK (! (s.selectedPattern()->groove == before));
            s.doc.undo();
            CHECK (s.selectedPattern()->groove == before);
        }
        if (auto* b = findButton (m, "Write into notes")) b->triggerClick();
        pump (50);
        CHECK (s.selectedPattern()->groove.steps.empty());
        s.doc.undo();
    }
    if (auto* b = findButton (m, "Piano roll")) b->triggerClick();
    pump (30);
    // ---- library
    const auto root = outFolder.getChildFile ("library");
    root.getChildFile ("Drums").createDirectory();
    f.copyFileTo (root.getChildFile ("Drums/Kick One.wav"));
    f.copyFileTo (root.getChildFile ("Synth loop 126 F#m.wav"));
    s.samples.scanNow ({ { "Mine", root } });
    m.showBrowser (true);
    pump (400);
    shot (m, "library");
    m.showBrowser (false);
    pump (30);
    root.deleteRecursively();
    // ---- tempo: whole steps by dragging, anything by typing
    {
        auto* tempoBox = dynamic_cast<TempoBox*> (findTitled (m, "Tempo"));
        CHECK (tempoBox != nullptr);
        if (tempoBox != nullptr)
        {
            s.doc.edit ("", [] (Project& q) { q.bpm = 124.37; });
            pump (40);
            drag (*tempoBox, { 20, 20 }, { 20, 0 }, juce::ModifierKeys::leftButtonModifier);
            CHECK_NEAR (s.doc.get().bpm, 129, 1e-9);
            drag (*tempoBox, { 20, 0 }, { 20, 40 }, juce::ModifierKeys::leftButtonModifier);
            CHECK_NEAR (s.doc.get().bpm, 119, 1e-9);
            tempoBox->setValue (133.25, juce::sendNotificationSync);
            CHECK_NEAR (s.doc.get().bpm, 133.25, 1e-9);
            // the controller: A held, up twice, let go; then a tap
            m.navigator().focus (tempoBox);
            m.padButton (PadButton::a, true, false);
            m.padButton (PadButton::up, true, false);
            m.padButton (PadButton::up, true, true);
            m.padButton (PadButton::a, false, false);
            CHECK_NEAR (s.doc.get().bpm, 135, 1e-9);
            m.padButton (PadButton::up, true, false);      // no longer held: moves away
            CHECK_NEAR (s.doc.get().bpm, 135, 1e-9);
        }
    }
    // ---- velocity, sampler, mixer, modulation: pictures and the main actions
    {
        s.newProject (Project::houseTemplate());
        m.showPage ("Rack");
        m.finishAnimation();
        if (auto* b2 = findButton (m, "Velocity")) b2->triggerClick();
        pump (80);
        if (auto* b2 = findButton (m, "Shaper")) b2->triggerClick();
        pump (40);
        CHECK (s.selectedChannel() != nullptr && s.selectedChannel()->velocity.on);
        if (auto* b2 = findButton (m, "Ramp up")) b2->triggerClick();
        pump (60);
        shot (m, "rack-velocity");
        if (auto* b2 = findButton (m, "Piano roll")) b2->triggerClick();
        pump (40);
        shot (m, "rack-strip");
        s.workFile = f.getFullPathName();
        {
            juce::AudioBuffer<float> w2 (2, 48000 * 8);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < w2.getNumSamples(); ++i)
                    w2.setSample (c, i, std::exp (-(float) (i % 12000) / 2500) * 0.7f * (float) std::sin ((i % 12000) * (i % 24000 < 12000 ? 0.01 : 0.06)));
            std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), 48000, 2, 16, {}, 0));
            w->writeFromAudioSampleBuffer (w2, 0, w2.getNumSamples());
        }
        m.showPage ("Sampler");
        m.finishAnimation();
        for (int i = 0; i < 30; ++i) pump (30);
        shot (m, "sampler");
        const auto channels = s.doc.get().channels.size();
        if (auto* b2 = findButton (m, "As it was")) b2->triggerClick();
        pump (80);
        CHECK_EQ (s.doc.get().channels.size(), channels + 1);
        CHECK (! s.doc.get().channels.empty() && s.doc.get().channels.back().inst.kind == DeviceKind::slicer && s.doc.get().channels.back().inst.cuts.size() > 5);
        CHECK (s.selectedPattern() && s.selectedPattern()->notes.contains (s.channel) && s.selectedPattern()->notes.at (s.channel).size() > 5);
        if (auto* b2 = findButton (m, "Flip")) b2->triggerClick();
        pump (60);
        CHECK_EQ (s.doc.get().channels.size(), channels + 1);      // the same kit
        m.showPage ("Mixer");
        m.finishAnimation();
        const Id mod = s.addModulator (Modulator::Kind::steps);
        s.modulate (mod, { Target::Kind::trackGain, s.doc.get().tracks[1].id, 0 });
        s.modulate (mod, { Target::Kind::trackPan, s.doc.get().tracks[2].id, 0 });
        pump (60);
        shot (m, "mixer");
        if (auto* b2 = findButton (m, "All")) b2->triggerClick();
        pump (60);
        shot (m, "mixer-chosen");
        if (auto* b2 = findButton (m, "Modulation")) b2->triggerClick();
        pump (60);
        shot (m, "mixer-modulation");
        if (auto* b2 = findButton (m, "Effects")) b2->triggerClick();
        if (auto* b2 = findButton (m, "Select")) b2->triggerClick();
        pump (40);
        s.doc.undo();
        s.newProject (Project::houseTemplate());
        f.deleteFile();
    }
    juce::AudioBuffer<float> b (2, 512);
    // ---- recording: lanes for instruments, takes round the loop, and going back to one
    {
        s.newProject (Project::blank());
        m.showPage ("Record");
        m.finishAnimation();
        if (auto* b2 = findButton (m, "+ Guitar")) b2->triggerClick();
        pump (60);
        s.armLane (s.addInstrumentLane (Studio::Instrument::vocal));
        pump (60);
        CHECK_EQ (s.armedLanes().size(), (size_t) 2);
        const auto find = [&] (const juce::String& n) -> const Lane*
        {
            for (auto& l : s.doc.get().lanes)
                if (l.name == n) return &l;
            return nullptr;
        };
        CHECK (find ("Guitar") != nullptr && find ("Vocal") != nullptr);
        const Id gl = find ("Guitar") != nullptr ? find ("Guitar")->id : 0, vl = find ("Vocal") != nullptr ? find ("Vocal")->id : 0;
        const auto* gt = s.doc.get().track (s.doc.get().lane (gl) != nullptr ? s.doc.get().lane (gl)->track : 0);
        CHECK (gt != nullptr && ! gt->fx.empty() && gt->fx[0].kind == DeviceKind::amp);
        // a sound card with two inputs, played by hand: three times round a one-bar loop
        s.doc.edit ("",
                    [&] (Project& q)
                    {
                        q.bpm = 120;
                        q.loop = true;
                        q.loopStart = 0;
                        q.loopEnd = kPpq * 4;
                        if (auto* l = q.lane (vl)) l->input = 2;
                    });
        pump (80);
        s.setCountIn (1);
        s.setRecording (true);
        s.togglePlay();
        std::vector<float> i1 (512), i2 (512), o1 (512), o2 (512);
        double phase = 0;
        const int frames = 96000 + 96000 * 3 - 4800;      // the count-in, and a little short of three rounds
        for (int at = 0; at < frames; at += 512)
        {
            for (int i = 0; i < 512; ++i)
            {
                i1[(size_t) i] = 0.3f * (float) std::sin (phase += 0.02);
                i2[(size_t) i] = -0.2f;
            }
            const float* in2[2] = { i1.data(), i2.data() };
            float* out2[2] = { o1.data(), o2.data() };
            s.engine.process (in2, 2, out2, 2, 512);
            if (at % 5120 == 0) pump (2);
        }
        shot (m, "record-on");
        s.lane = gl;
        s.togglePlay();
        s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
        s.setRecording (false);
        pump (120);
        int guitarTakes = 0, vocalTakes = 0, loud = 0;
        for (auto& l : s.doc.get().lanes)
            for (auto& c : l.clips)
            {
                if (c.name.startsWith ("Guitar take")) ++guitarTakes;
                if (c.name.startsWith ("Vocal take")) ++vocalTakes;
                if (Studio::isTake (c) && ! c.mute) ++loud;
                if (Studio::isTake (c)) CHECK (c.start == 0 && c.length <= kPpq * 4 && c.length > kPpq * 3);
            }
        CHECK_EQ (guitarTakes, 3);
        CHECK_EQ (vocalTakes, 3);
        CHECK_EQ (loud, 2);      // one of each plays
        const auto* g3 = find ("Guitar");
        CHECK (g3 != nullptr && g3->clips.size() == 1 && g3->clips[0].name == "Guitar take 3");
        if (g3 != nullptr && ! g3->clips.empty())
        {
            const auto a2 = s.engine.assets.loadNow (g3->clips[0].audio.file, true);
            CHECK (a2 != nullptr);
            if (a2) CHECK_NEAR (a2->audio.getMagnitude (0, a2->length()), 0.3, 0.01);
        }
        if (const auto* v3 = find ("Vocal"); v3 != nullptr && ! v3->clips.empty())
        {
            const auto a2 = s.engine.assets.loadNow (v3->clips[0].audio.file, true);
            if (a2) CHECK_NEAR (a2->get (0, a2->length() / 2), -0.2, 0.01);      // its own input, not the other
        }
        Id first = 0;
        for (auto& l : s.doc.get().lanes)
            for (auto& c : l.clips)
                if (c.name == "Guitar take 1") first = c.id;
        s.useTake (first);
        g3 = find ("Guitar");
        CHECK (g3 != nullptr && g3->clips.size() == 1 && g3->clips[0].id == first && ! g3->clips[0].mute);
        guitarTakes = 0;
        for (auto& l : s.doc.get().lanes)
            for (auto& c : l.clips) guitarTakes += c.name.startsWith ("Guitar take");
        CHECK_EQ (guitarTakes, 3);      // none lost
        pump (80);
        shot (m, "record");
        s.lane = gl;
        if (auto* b2 = findButton (m, "Pedals")) b2->triggerClick();
        pump (80);
        {
            const Id tr = s.doc.get().lane (gl) != nullptr ? s.doc.get().lane (gl)->track : 0;
            s.doc.edit ("",
                        [&] (Project& q)
                        {
                            auto& fx = q.track (tr)->fx;
                            for (int k = 9; k >= 0; --k) fx.insert (fx.begin(), q.makeDevice ((DeviceKind) ((int) DeviceKind::overdrive + k)));
                            fx[2].bypass = true;
                        });
        }
        pump (120);
        shot (m, "record-pedals");
        if (auto* b2 = findButton (m, "Takes")) b2->triggerClick();
        pump (40);
        m.showPage ("Vocals");
        m.finishAnimation();
        pump (40);
        shot (m, "booth-empty");
        s.doc.edit ("",
                    [] (Project& q)
                    {
                        q.locators = { { q.newId(), 0, "Verse" }, { q.newId(), kPpq * 32, "Chorus" } };
                        q.lyrics = "[Verse]\nOne line of words here\nand another after it\n[Chorus]\nThe part that everybody sings\nover and over";
                    });
        s.addInstrumentLane (Studio::Instrument::lead);
        pump (60);
        if (const auto* ll = find ("Lead vocal"))
        {
            const Id home = ll->id;
            for (Id other : std::set<Id> (s.armedLanes())) s.armLane (other);
            s.armLane (home);
            s.doc.edit ("",
                        [home] (Project& q)
                        {
                            for (int n = 1; n <= 3; ++n)
                            {
                                Clip c;
                                c.id = q.newId();
                                c.type = ClipType::audio;
                                c.name = "Lead vocal take " + juce::String (n);
                                c.mute = n < 3;
                                c.rating = n == 2 ? 3 : 0;
                                c.start = 0;
                                c.length = kPpq * 32;
                                c.audio.file = "nothing.wav";
                                if (n == 3)
                                    q.lane (home)->clips.push_back (c);
                                else
                                {
                                    auto& keep = q.addLane ("Lead vocal takes " + juce::String (n));
                                    keep.track = q.lane (home)->track;
                                    keep.clips.push_back (c);
                                }
                            }
                        });
            pump (80);
            shot (m, "booth");
            CHECK (findButton (m, "Keep") != nullptr && findButton (m, "Again") != nullptr);
            if (auto* b2 = findButton (m, "2  ***"))
                b2->triggerClick();
            else
                CHECK (! "the take with stars is shown");
            pump (80);
            int playing = 0;
            for (auto& l : s.doc.get().lanes)
                for (auto& c : l.clips)
                    if (Studio::isTake (c) && ! c.mute && c.name.startsWith ("Lead"))
                    {
                        ++playing;
                        CHECK (c.name == "Lead vocal take 2" && c.rating == 3);
                    }
            CHECK_EQ (playing, 1);
            s.stop();
        }
        // ---- one section: the bars before are heard, it stops by itself, and the take is as long as the section
        if (const auto* ll = find ("Lead vocal"))
        {
            const Id home = ll->id;
            s.setCountIn (1);
            s.doc.edit ("", [] (Project& q) { q.loop = true; });      // a loop that would turn it back
            pump (60);
            bool told = false;
            const auto before = s.onSectionDone;
            s.onSectionDone = [&] { told = true; };
            CHECK (s.recordSection (kPpq * 16, kPpq * 24).isEmpty());
            CHECK (s.section().on);
            std::fill (i1.begin(), i1.end(), 0.25f);
            double began = -1, last = 0;
            for (int k = 0; k < 1200 && s.section().on; ++k)
            {
                const float* in2[1] = { i1.data() };
                float* out2[2] = { o1.data(), o2.data() };
                s.engine.process (in2, 1, out2, 2, 512);
                if (began < 0 && s.engine.isPlaying()) began = s.engine.getBeat();
                last = std::max (last, s.engine.getBeat());
                if (k == 300) shot (m, "booth-singing");
                pump (2);
            }
            CHECK (told && ! s.section().on && ! s.isRecording());
            CHECK_NEAR (began, 12, 0.1);      // a bar before
            CHECK (last >= 24 && last < 26);
            s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
            s.onSectionDone = before;
            pump (60);
            const Clip* took = nullptr;
            for (auto& c : s.doc.get().lane (home)->clips)
                if (c.start >= kPpq * 10 && Studio::isTake (c)) took = &c;
            CHECK (took != nullptr);
            if (took != nullptr)
            {
                // the beat before, for a pick-up, where nothing else is sung; here a take covers it
                CHECK_EQ (took->start, (Tick) (kPpq * 16));
                CHECK_EQ (took->start + took->length, (Tick) (kPpq * 24));
            }
        }
        if (auto* b2 = findButton (m, "Details")) b2->triggerClick();
        pump (60);
        if (auto* b2 = findButton (m, "+ Lead")) b2->triggerClick();
        pump (60);
        if (auto* b2 = findButton (m, "+ Double")) b2->triggerClick();
        pump (60);
        CHECK (find ("Lead vocal") != nullptr && find ("Double") != nullptr && find ("Lead vocal")->role == 2);
        if (const auto* dl = find ("Double")) CHECK (s.doc.get().track (dl->track) != nullptr && std::abs (s.doc.get().track (dl->track)->pan) > 0.3f);
        if (const auto* ll = find ("Lead vocal"))
            for (int c = 0; c < 7; ++c)
            {
                s.setVoiceChain (ll->id, (Studio::VoiceChain) c);
                ll = find ("Lead vocal");
                CHECK (ll != nullptr && s.doc.get().track (ll->track)->fx.empty() == (c == 6));
            }
        pump (80);
        shot (m, "vocals");
        if (auto* b2 = findButton (m, "Lyrics")) b2->triggerClick();
        pump (40);
        shot (m, "vocals-lyrics");
        if (auto* b2 = findButton (m, "Connect")) b2->triggerClick();
        pump (300);
        shot (m, "vocals-connect");
        if (auto* b2 = findButton (m, "Back to singing")) b2->triggerClick();
        pump (40);
        for (Id a3 : std::set<Id> (s.armedLanes())) s.armLane (a3);
        s.newProject (Project::houseTemplate());
        pump (50);
    }
    // ---- the suites
    {
        s.newProject (Project::blank());
        m.showPage ("Dubstep");
        m.finishAnimation();
        pump (60);
        if (auto* b2 = findButton (m, "New idea")) b2->triggerClick();
        pump (40);
        CHECK (s.doc.get().channels.empty());      // nothing is put in the song until asked
        if (auto* b2 = findButton (m, "To the rack")) b2->triggerClick();
        pump (80);
        CHECK (s.doc.get().channels.size() >= 10 && s.selectedPattern() && s.selectedPattern()->name == "Dubstep idea");
        CHECK_NEAR (s.doc.get().bpm, 140, 0);
        const auto channels = s.doc.get().channels.size();
        m.showPage ("Dubstep");
        m.finishAnimation();
        for (int i = 0; i < 5; ++i)
        {
            if (auto* b2 = findButton (m, "New idea")) b2->triggerClick();
            pump (30);
        }
        CHECK_EQ (s.doc.get().channels.size(), channels);      // the same instruments again
        if (auto* b2 = findButton (m, "With a fill")) b2->triggerClick();
        pump (40);
        CHECK (s.selectedPattern() && s.selectedPattern()->name == "Dubstep fill");
        shot (m, "dubstep");
        if (auto* tw = m.toolInFront()) shot (*tw, "dubstep-plugin");
        if (auto* b2 = findButton (m, "Build a song")) b2->triggerClick();
        pump (60);
        if (auto* b2 = findButton (m, "Build it")) b2->triggerClick();
        pump (120);
        CHECK_EQ ((int) s.doc.get().locators.size(), 7);
        CHECK_EQ (s.doc.get().songLength(), kPpq * 4 * 72);
        m.finishAnimation();
        shot (m, "dubstep-song");
        // ---- house: an idea, then the gaps of a song
        s.newProject (Project::blank());
        m.showPage ("House");
        m.finishAnimation();
        pump (60);
        if (auto* b2 = findButton (m, "New idea")) b2->triggerClick();
        pump (40);
        if (auto* b2 = findButton (m, "To the rack")) b2->triggerClick();
        pump (80);
        CHECK (s.selectedPattern() && s.selectedPattern()->name == "House idea" && s.selectedPattern()->notes.size() >= 6);
        m.showPage ("House");
        m.finishAnimation();
        pump (60);
        shot (m, "house");
        if (auto* tw = m.toolInFront()) shot (*tw, "house-plugin");
        s.newProject (Project::houseTemplate());
        s.doc.edit ("",
                    [] (Project& q)
                    {
                        // a hole in the middle: only the beat plays there
                        for (auto& l : q.lanes)
                            for (auto& c : l.clips)
                                if (c.name != "Beat" && c.start + c.length > kPpq * 32) c.length = std::max<Tick> (kStep, kPpq * 32 - c.start);
                    });
        m.showPage ("House");
        m.finishAnimation();
        pump (40);
        if (auto* b2 = findButton (m, "Listen to my song")) b2->triggerClick();
        pump (60);
        shot (m, "house-listening");
        if (auto* b2 = findButton (m, "Fill gaps")) b2->triggerClick();
        pump (80);
        int fills = 0;
        for (auto& l : s.doc.get().lanes)
            if (l.name == "House ideas")
                for (auto& c : l.clips)
                {
                    ++fills;
                    const auto pat = s.doc.get().pattern (c.pattern);
                    CHECK (pat && pat->length == c.length);
                    // only where there was nothing
                    for (auto& o : s.doc.get().lanes)
                        for (auto& x : o.clips)
                            if (x.type == ClipType::pattern && x.id != c.id && x.name != "Beat" && o.name != "House ideas" && ! x.mute)
                                CHECK (x.start >= c.start + c.length || x.start + x.length <= c.start);
                }
        CHECK (fills > 0);
        m.showPage ("House");
        m.finishAnimation();
        if (auto* b2 = findButton (m, "Listen to my song")) b2->triggerClick();
        s.newProject (Project::houseTemplate());
        pump (50);
    }
    // ---- count-in
    s.setCountIn (2);
    CHECK_EQ (s.getCountIn(), 2);
    s.setRecording (true);
    s.togglePlay();
    s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
    CHECK_EQ (s.engine.getCountIn(), 8);
    pump (60);
    shot (m, "count-in");
    s.togglePlay();
    s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
    CHECK (! s.engine.isCountingIn() && ! s.engine.isPlaying());
    s.setRecording (false);
    while (s.doc.canUndo()) s.doc.undo();
}

void testPopup (MainComponent& m)
{
    auto& p = m.partyPopup();
    int sounds = 0;
    auto was = p.onSound;
    p.onSound = [&] { ++sounds; };
    p.show ("Robin joined the party", "2 of 8 in the party", col::greenLight, true);
    CHECK (p.isVisible() && sounds == 1);
    pump (900);
    shot (m, "popup");
    CHECK (m.getLocalBounds().contains (p.getBounds()));
    p.show ("Sam joined the party", "3 of 8 in the party", col::greenLight, true);
    CHECK_EQ (p.waiting(), 2);
    for (int i = 0; i < 20; ++i) p.show ("Crowd", "", col::greenLight, false);
    CHECK_EQ (p.waiting(), 8);      // never a flood
    pump (4000);
    CHECK_EQ (sounds, 2);
    p.onSound = was;
    p.clear();
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        const auto b = laserSound (rate);
        CHECK_NEAR (b.getNumSamples() / rate, 0.34, 0.01);
        const float peak = b.getMagnitude (0, b.getNumSamples());
        CHECK (peak > 0.1f && peak < 0.8f);
        CHECK (std::abs (b.getSample (0, b.getNumSamples() - 1)) < 0.01f && std::abs (b.getSample (0, 0)) < 0.05f);
        float step = 0;
        for (int i = b.getNumSamples() / 2; i < b.getNumSamples(); ++i) step = std::max (step, std::abs (b.getSample (0, i) - b.getSample (0, i - 1)));
        CHECK (step < 0.2f);
    }
}

void testController (MainComponent& m, Studio& s)
{
    s.newProject (Project::houseTemplate());
    std::vector<std::unique_ptr<PadSource>> fake;
    fake.push_back (std::make_unique<FakePad>());
    m.gamepads().setSources (std::move (fake));
    m.gamepads().mayAct = [] { return true; };
    auto& st = FakePad::state;
    st = {};
    st.connected = true;
    st.name = "Test pad";
    auto press = [&] (PadButton b)
    {
        st.buttons = 1u << (int) b;
        m.gamepads().poll (0.016f);
        st.buttons = 0;
        m.gamepads().poll (0.016f);
        pump (15);
        m.finishAnimation();
    };
    m.gamepads().poll (0.016f);
    // all blades and back with the shoulder buttons
    const auto names = m.pageNames();
    m.showPage (names[0]);
    m.finishAnimation();
    for (int i = 1; i <= names.size(); ++i)
    {
        press (PadButton::rightShoulder);
        CHECK (m.currentPage() == names[i % names.size()]);
    }
    press (PadButton::leftShoulder);
    CHECK (m.currentPage() == names[names.size() - 1]);
    // every blade: something has focus, and the pad can reach every control on it
    for (auto& n : names)
    {
        m.showPage (n);
        m.finishAnimation();
        pump (30);
        press (PadButton::right);
        CHECK (m.navigator().focused() != nullptr);
        juce::Component* page = nullptr;
        for (auto* c : m.getChildren())
            if (c->isVisible() && c->getName() == n && dynamic_cast<Page*> (c) != nullptr) page = c;
        if (page == nullptr) continue;
        std::set<juce::Component*> all, seen;
        for (auto* c : Navigator::candidates (*page))
            if (c->findParentComponentOfClass<juce::AudioDeviceSelectorComponent>() == nullptr) all.insert (c);
        // breadth first over the four directions from everything reached
        std::vector<juce::Component*> todo { m.navigator().focused() };
        while (! todo.empty())
        {
            auto* c = todo.back();
            todo.pop_back();
            if (c == nullptr || ! seen.insert (c).second) continue;
            for (auto a : { NavAction::up, NavAction::down, NavAction::left, NavAction::right })
            {
                m.navigator().focus (c);
                // a grid keeps its own cursor: push on until focus leaves it
                for (int i = 0; i < 400; ++i)
                {
                    m.navigator().act (a);
                    if (m.navigator().focused() != c || dynamic_cast<NavClient*> (c) == nullptr) break;
                }
                if (m.navigator().focused() != c) todo.push_back (m.navigator().focused());
            }
        }
        int missed = 0;
        juce::StringArray lost;
        for (auto* c : all)
            if (! seen.contains (c))
            {
                ++missed;
                lost.add (c->getTitle().isNotEmpty() ? c->getTitle() : c->getName());
            }
        if (missed > 0) std::printf ("    %s: %d of %d not reachable: %s\n", n.toRawUTF8(), missed, (int) all.size(), lost.joinIntoString (", ").toRawUTF8());
        CHECK_EQ (missed, 0);
    }
    // a beat with the pad alone
    s.newProject (Project::houseTemplate());
    m.showPage ("Rack");
    m.finishAnimation();
    m.themeChanged();      // fresh pages, with their cursors at the start
    pump (120);
    m.navigator().focus (findTitled (m, "Channel rack"));
    const Id kick = s.doc.get().channels[0].id;
    press (PadButton::right);
    press (PadButton::a);
    CHECK (hasStep (*s.selectedPattern(), kick, 1));
    press (PadButton::leftTrigger);
    CHECK (! hasStep (*s.selectedPattern(), kick, 1));
    press (PadButton::x);
    CHECK (s.doc.get().channels[0].mute);
    // launching with the pad
    m.showPage ("Session");
    m.finishAnimation();
    CHECK (m.navigator().focused() != nullptr && m.navigator().focused()->getTitle() == "Session");
    press (PadButton::a);
    juce::AudioBuffer<float> b (2, 512);
    for (int i = 0; i < 4; ++i) s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
    CHECK (s.engine.isPlaying());
    press (PadButton::start);
    s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
    CHECK (! s.engine.isPlaying());
    shot (m, "controller");
    // ---- read on its own thread: taps far shorter than a frame, with the window busy, and none may be lost
    {
        struct Taps final : PadSource
        {
            std::atomic<juce::uint32> buttons { 0 };
            PadState read() override
            {
                PadState p;
                p.connected = true;
                p.name = "Taps";
                p.buttons = buttons;
                return p;
            }
        };
        Gamepads g;
        auto own = std::make_unique<Taps>();
        auto* taps = own.get();
        std::vector<std::unique_ptr<PadSource>> v;
        v.push_back (std::move (own));
        int downs = 0, ups = 0;
        bool allowed = true;
        g.mayAct = [&] { return allowed; };
        g.onButton = [&] (PadButton, bool down, bool) { ++(down ? downs : ups); };
        g.setSources (std::move (v), true);
        pump (60);
        std::atomic<bool> done { false };
        std::thread thumb (
            [&]
            {
                for (int i = 0; i < 60; ++i)
                {
                    taps->buttons = 1;
                    juce::Thread::sleep (10);
                    taps->buttons = 0;
                    juce::Thread::sleep (10);
                }
                done = true;
            });
        while (! done)
        {
            juce::Thread::sleep (150);      // the window is busy
            pump (10);
        }
        thumb.join();
        pump (60);
        // presses of a hundredth of a second: seen only by a reader that wakes in time, which a machine said to be slow
        // (LB_SLOW_MACHINE) does not let it do. There the count is printed and not judged.
        const bool slow = juce::SystemStats::getEnvironmentVariable ("LB_SLOW_MACHINE", {}).isNotEmpty();
        if (slow)
            std::printf ("[%d of 60 quick presses seen] ", (int) downs);
        else
        {
            CHECK_EQ (downs, 60);
            CHECK_EQ (ups, 60);
        }
        // how quick, with nothing in the way
        double total = 0;
        for (int i = 0; i < 40; ++i)
        {
            const int before = downs;
            const double t = juce::Time::getMillisecondCounterHiRes();
            taps->buttons = 2;
            while (downs == before && juce::Time::getMillisecondCounterHiRes() - t < 500) pump (1);
            total += juce::Time::getMillisecondCounterHiRes() - t;
            taps->buttons = 0;
            pump (25);
        }
        std::printf ("[a press is acted on in %.1f ms] ", total / 40);
        // a judgement of speed: not made on a machine said to be slow (LB_SLOW_MACHINE, a shared one drawing without a graphics card)
        if (! slow) CHECK (total / 40 < 14);
        // another program comes in front while a button is down: let go at once, and not pressed afresh on the way back
        taps->buttons = 1;
        pump (40);
        const int d = downs, u = ups;
        allowed = false;
        pump (40);
        CHECK_EQ (ups, u + 1);
        allowed = true;
        pump (60);
        CHECK_EQ (downs, d);
        taps->buttons = 0;
        pump (30);
        taps->buttons = 1;
        pump (40);
        CHECK_EQ (downs, d + 1);
        taps->buttons = 0;
        pump (30);
    }
    // the stick holds on to a direction, and does not flutter about the edge
    {
        int moves = 0;
        auto was = m.gamepads().onButton;
        m.gamepads().onButton = [&] (PadButton, bool down, bool repeated) { moves += down && ! repeated; };
        for (int i = 0; i < 20; ++i)
        {
            st.lx = i % 2 == 0 ? 0.52f : 0.46f;
            st.ly = i % 3 == 0 ? 0.5f : 0.4f;
            m.gamepads().poll (0.001f);
        }
        CHECK_EQ (moves, 1);
        st.lx = st.ly = 0;
        m.gamepads().poll (0.001f);
        m.gamepads().onButton = was;
    }
    // Back held: recording
    CHECK (! s.isRecording());
    st.buttons = 1u << (int) PadButton::back;
    for (int i = 0; i < 80; ++i) m.gamepads().poll (0.01f);
    CHECK (s.isRecording());
    st.buttons = 0;
    m.gamepads().poll (0.01f);
    s.setRecording (false);
    // unplugged while a button is held
    st.buttons = 1u << (int) PadButton::down;
    m.gamepads().poll (0.016f);
    st.connected = false;
    for (int i = 0; i < 100; ++i) m.gamepads().poll (0.016f);
    st = {};
    CHECK (true);
    // maps
    CHECK (padMapFrom ("rubbish", defaultPadMap (0)) == defaultPadMap (0));
    CHECK (padMapFrom (toString (defaultPadMap (0x054c)), {}) == defaultPadMap (0x054c));
    CHECK (padMapFrom ("999,1,2,3,4,5,6,7,8,9,10,11,12,13,14,-99", {})[0] == 31);
}

void testBluetooth()
{
    CHECK (BluetoothPairing::isController ("Xbox Wireless Controller", 0x002508, 0));
    CHECK (BluetoothPairing::isController ("", 0x000508, 0));
    CHECK (BluetoothPairing::isController ("", 0, 0x03c4));
    CHECK (BluetoothPairing::isController ("DualSense Wireless Controller", 0, 0));
    CHECK (! BluetoothPairing::isController ("Galaxy S24", 0x5a020c, 0));
    CHECK (! BluetoothPairing::isController ("Wireless Controller", 0x240404, 0));      // says it is a headset
    CHECK (! BluetoothPairing::isController ("Keyboard K380", 0x002540, 0));
    CHECK (! BluetoothPairing::isController ("", 0, 0));
    CHECK (! BluetoothPairing::isController ("Heart rate", 0, 0x0340));
}

void testSurfaces (Studio& s)
{
    s.newProject (Project::houseTemplate());
    auto& f = s.surfaces;
    while (! f.bindings().empty()) f.unbind (0);
    using M = juce::MidiMessage;
    // an unknown keyboard plays
    CHECK (! f.incoming ("Keys", M::noteOn (1, 60, 0.8f)));
    f.setRole ("Keys", PortRole::off);
    CHECK (f.incoming ("Keys", M::noteOn (1, 60, 0.8f)));
    f.setRole ("Keys", PortRole::play);
    // learn a command
    f.learn (Command::loop);
    CHECK (f.incoming ("Keys", M::noteOn (10, 36, 0.8f)));
    pump (30);
    CHECK_EQ ((int) f.bindings().size(), 1);
    const bool was = s.doc.get().loop;
    CHECK (f.incoming ("Keys", M::noteOn (10, 36, 0.8f)));
    CHECK (f.incoming ("Keys", M::noteOff (10, 36)));
    pump (30);
    CHECK (s.doc.get().loop != was);
    CHECK (! f.incoming ("Keys", M::noteOn (10, 37, 0.8f)));
    // Mackie
    f.setRole ("Deck", PortRole::mackie);
    std::vector<juce::MidiMessage> sent;
    f.sendOut = [&] (const juce::String&, const juce::MidiMessage& m) { sent.push_back (m); };
    const Id first = s.doc.get().tracks[1].id;
    f.incoming ("Deck", M::pitchWheel (1, 8192));
    f.incoming ("Deck", M::noteOn (1, 16, (juce::uint8) 127));
    f.incoming ("Deck", M::noteOn (1, 94, (juce::uint8) 127));
    pump (40);
    CHECK_NEAR (gainToFader (s.doc.get().track (first)->gain), 0.5, 0.01);
    CHECK (s.doc.get().track (first)->mute);
    f.tick();
    bool mute = false;
    for (auto& m : sent) mute = mute || (m.isNoteOn() && m.getNoteNumber() == 16 && m.getVelocity() == 127);
    CHECK (mute);
    const auto n = sent.size();
    f.tick();
    CHECK (sent.size() - n < 3);      // nothing is repeated
    // rubbish
    for (int i = 0; i < 5000; ++i)
    {
        juce::uint8 d[3] = { (juce::uint8) (0x80 + rnd.nextInt (0x70)), (juce::uint8) rnd.nextInt (128), (juce::uint8) rnd.nextInt (128) };
        f.incoming (rnd.nextBool() ? "Deck" : "Keys", juce::MidiMessage (d, juce::MidiMessage::getMessageLengthFromFirstByte (d[0])));
        if (i % 200 == 0) pump (1);
    }
    pump (200);
    f.sendOut = nullptr;
    f.setRole ("Deck", PortRole::off);
    while (! f.bindings().empty()) f.unbind (0);
    s.engine.stop();
}

void testPacks (Studio& s)
{
    const auto dir = outFolder.getChildFile ("packs");
    dir.deleteRecursively();
    dir.createDirectory();
    const auto wav = dir.getChildFile ("loop one.wav");
    {
        juce::AudioBuffer<float> a (2, 48000);
        a.clear();
        a.setSample (0, 100, 0.5f);
        juce::WavAudioFormat w;
        std::unique_ptr<juce::AudioFormatWriter> out (w.createWriterFor (new juce::FileOutputStream (wav), 48000, 2, 24, {}, 0));
        out->writeFromAudioSampleBuffer (a, 0, 48000);
    }
    Project p = Project::houseTemplate();
    p.title = "Shared";
    auto& c = p.addChannel (DeviceKind::sampler, "S");
    c.inst.sample = wav.getFullPathName();
    auto& pl = p.addChannel (DeviceKind::plugin, "Not here");
    pl.inst.plugin = { "VST3-Nowhere-1-2", "Nowhere Synth", "Nobody", "C:\\x.vst3", 77, true };
    pl.inst.state = std::make_shared<juce::MemoryBlock> ("abc", 3);
    Clip k;
    k.id = p.newId();
    k.type = ClipType::audio;
    k.audio.file = wav.getFullPathName();
    p.lanes[4].clips.push_back (k);
    validate (p);
    PackOptions o;
    o.out = dir.getChildFile ("song.loopbladepack");
    o.renders = dir.getChildFile ("renders");
    o.renders.createDirectory();
    wav.copyFileTo (o.renders.getChildFile ("mix.wav"));
    wav.copyFileTo (o.renders.getChildFile ("mix - Drums.wav"));
    o.note = "hello";
    o.ownVendors = { "Homebrew" };
    CHECK (writePack (p, s.library, o).wasOk());
    PackInfo info;
    const auto r = openPack (o.out, dir.getChildFile ("received"), info);
    CHECK (r.wasOk());
    if (r.failed())
    {
        std::printf ("    %s\n", r.getErrorMessage().toRawUTF8());
        return;
    }
    CHECK (info.title == "Shared" && info.note == "hello");
    CHECK_EQ ((int) info.plugins.size(), 1);
    CHECK (info.plugins[0].ref.name == "Nowhere Synth" && info.plugins[0].bundled.isEmpty());
    auto back = loadProject (info.project);
    CHECK (back.ok && back.warnings.isEmpty());
    const auto inside = back.project.lanes[4].clips[0].audio.file;
    CHECK (juce::File (inside).existsAsFile() && juce::File (inside).isAChildOf (info.folder));
    bool kept = false;
    back.project.forEachDevice ([&] (const DeviceModel& d) { kept = kept || (d.kind == DeviceKind::plugin && d.state && d.state->matches ("abc", 3)); });
    CHECK (kept);
    // the rendered version: instruments quiet, one lane for the stem and none for the mix
    const auto lanes = back.project.lanes.size();
    useRenders (back.project, info, [] (const juce::File&) { return 1.0; });
    CHECK_EQ ((int) back.project.lanes.size(), (int) lanes + 1);
    CHECK (back.project.lanes.back().name == "Drums");
    CHECK (std::all_of (back.project.channels.begin(), back.project.channels.end(), [] (auto& x) { return x.mute; }));
    // opening twice never overwrites
    PackInfo second;
    CHECK (openPack (o.out, dir.getChildFile ("received"), second).wasOk() && second.folder != info.folder);
    // missing samples are refused rather than left out
    Project bad = p;
    bad.lanes[4].clips[0].audio.file = "C:\\nowhere\\gone.wav";
    CHECK (writePack (bad, s.library, o).failed());
    // hostile packs
    auto hostile = [&] (const juce::String& name)
    {
        juce::ZipFile::Builder z;
        z.addEntry (new juce::MemoryInputStream ("x", 1, true), 0, name, juce::Time::getCurrentTime());
        const auto text = toText (Project::blank());
        z.addEntry (new juce::MemoryInputStream (text.toRawUTF8(), text.getNumBytesAsUTF8(), true), 0, "project.loopblade", juce::Time::getCurrentTime());
        const auto f = dir.getChildFile ("hostile.loopbladepack");
        f.deleteFile();
        {
            juce::FileOutputStream out (f);
            z.writeToStream (out, nullptr);
        }
        PackInfo i;
        return openPack (f, dir.getChildFile ("hostile"), i).failed();
    };
    for (auto* n : { "../evil.txt", "Audio/../../evil.wav", "C:/evil.wav", "/evil", "Audio/evil.exe", "run.bat", "Audio/CON.wav", "Audio/a:b.wav", "Plugins/evil.dll",
                     "Audio\\..\\evil.wav", "Stems/x/y.wav", "Audio/x. /y.wav" })
        CHECK (hostile (n));
    CHECK (! hostile ("Audio/fine.wav"));
    CHECK (! dir.getChildFile ("evil.txt").exists() && ! dir.getParentDirectory().getChildFile ("evil.wav").exists());
    // damage
    juce::MemoryBlock good;
    o.out.loadFileAsData (good);
    int opened = 0;
    for (int i = 0; i < 300; ++i)
    {
        auto b = good;
        if (i % 3 == 0)
            b.setSize ((size_t) rnd.nextInt ((int) b.getSize()));
        else
            for (int q = 0; q < 20; ++q) static_cast<char*> (b.getData())[rnd.nextInt ((int) b.getSize())] = (char) rnd.nextInt (256);
        const auto f = dir.getChildFile ("damaged.loopbladepack");
        f.replaceWithData (b.getData(), b.getSize());
        PackInfo x;
        if (openPack (f, dir.getChildFile ("d"), x).wasOk())
        {
            ++opened;
            x.folder.deleteRecursively();
        }
    }
    // links come from the program, not from the pack
    CHECK (makerPage ({ "", "Serum 2", "Xfer Records", "", 0, true }).toString (true).startsWith ("https://xferrecords.com"));
    CHECK (makerPage ({ "", "Odd & <b>", "Who?", "", 0, true }).toString (true).startsWith ("https://duckduckgo.com/?q="));
    // install never replaces
    PackInfo fakeInfo = info;
    info.folder.getChildFile ("Plugins").createDirectory();
    info.folder.getChildFile ("Plugins/Mine.vst3").replaceWithText ("x");
    PackPlugin mine { { "i", "Mine", "Homebrew", "", 1, true }, "1", "Plugins/Mine.vst3" };
    const auto target = dir.getChildFile ("vst3");
    CHECK (installBundled (fakeInfo, mine, target).wasOk());
    CHECK (installBundled (fakeInfo, mine, target).failed());
    mine.bundled = "Plugins/../../../x.vst3";
    CHECK (installBundled (fakeInfo, mine, target).failed());
    std::printf ("[%d damaged packs still usable] ", opened);
    dir.deleteRecursively();
}

void testDialogs (MainComponent& m, Studio& s)
{
    s.newProject (Project::houseTemplate());
    m.confirm ("A question?", "Yes", [] {});
    pump (30);
    CHECK (m.hasOverlay());
    shot (m, "dialog-confirm");
    m.closeOverlay();
    int got = 0;
    m.askText ("Name", "abc", [&] (juce::String t) { got = t.length(); });
    pump (30);
    if (auto* b = findButton (m, "OK")) b->triggerClick();
    pump (80);
    CHECK_EQ (got, 3);
    CHECK (! m.hasOverlay());
    {
        // every blade that can be shown is spoken of
        juce::StringArray told;
        for (auto& x : tourStops()) told.addIfNotAlreadyThere (x.page);
        for (auto& n : m.pageNames()) CHECK (told.contains (n));
        // Next blade leaves the rest out
        m.startTour();
        pump (40);
        if (auto* b = findButton (m, "Next blade")) b->triggerClick();
        pump (60);
        m.finishAnimation();
        CHECK (m.currentPage() == "Arsenal");
        if (auto* b = findButton (m, "Skip")) b->triggerClick();
        pump (60);
        CHECK (! m.hasOverlay());
    }
    m.startTour();
    for (size_t i = 0; i < tourStops().size(); ++i)
    {
        pump (40);
        m.finishAnimation();
        CHECK (m.hasOverlay());
        CHECK (m.currentPage() == tourStops()[i].page);
        if (tourStops()[i].point.isNotEmpty() && ! m.isLit()) std::printf (" [nothing called %s on %s]", tourStops()[i].point.toRawUTF8(), tourStops()[i].page.toRawUTF8());
        if (tourStops()[i].point.isNotEmpty()) CHECK (m.isLit());
        if (i == 1 || tourStops()[i].title == "Auto tune") shot (m, i == 1 ? "tour" : "tour-tune");
        // the tour's own button: a blade may have a Next of its own (Help does)
        auto* tour = overlayOf (m);
        if (auto* b = findButton (tour != nullptr ? *tour : static_cast<juce::Component&> (m), i + 1 == tourStops().size() ? "Finish" : "Next")) b->triggerClick();
        pump (60);
    }
    CHECK (! m.hasOverlay());
    m.showHelper (true);
    m.showPage ("Rack");
    m.finishAnimation();
    pump (100);
    shot (m, "helper");
    m.showHelper (false);
    m.showBrowser (true);
    pump (60);
    shot (m, "browser");
    m.showBrowser (false);
    m.exportDialog();
    pump (40);
    shot (m, "dialog-export");
    m.closeOverlay();
    m.shareDialog();
    pump (40);
    shot (m, "dialog-share");
    m.closeOverlay();
    for (auto* page : { "Settings", "Help" })
    {
        m.showPage (page);
        m.finishAnimation();
        pump (40);
    }
    m.showPage ("Settings");
    m.finishAnimation();
    for (auto* tab : { "Sound", "MIDI", "Controller", "Buttons", "Look", "Accessibility", "Recording", "Plug-ins", "Services", "About" })
    {
        if (auto* b = findButton (m, tab)) b->triggerClick();
        pump (120);
        shot (m, "settings-" + juce::String (tab));
    }
    // ---- controller buttons and scripts
    {
        auto& set = m.padSetup();
        const auto keep = set;
        set = {};
        set.scripts.push_back ({ "Faster", "ctrl + 9", "Metronome on or off\nwait 20 ms\ntempo +3\nsay Faster now\nrun Slower" });
        set.scripts.push_back ({ "Slower", {}, "tempo -1  # a note\nnot a thing at all\nkey F2" });
        set.press[(size_t) PadButton::y] = "do:Metronome on or off";
        set.shift = (int) PadButton::rightTrigger;
        set.shifted[(size_t) PadButton::y] = "script:Faster";
        m.padSetupChanged();
        CHECK (PadSetup::fromText (s.settings.getValue ("padSetup")).toText() == set.toText());
        const bool click = s.engine.getMetronome();
        const bool info = m.hasInfoBar();
        m.gamepads().onButton (PadButton::y, true, false);
        m.gamepads().onButton (PadButton::y, false, false);
        CHECK (s.engine.getMetronome() != click);
        const double bpm = s.doc.get().bpm;
        // Shift + Y: the script, which runs the other one
        m.gamepads().onButton (PadButton::rightTrigger, true, false);
        m.gamepads().onButton (PadButton::y, true, false);
        m.gamepads().onButton (PadButton::y, false, false);
        m.gamepads().onButton (PadButton::rightTrigger, false, false);
        for (int i = 0; i < 50 && m.scriptRunner().busy(); ++i) pump (20);
        CHECK (! m.scriptRunner().busy());
        CHECK_NEAR (s.doc.get().bpm, bpm + 2, 1e-6);
        CHECK (s.engine.getMetronome() == click);
        CHECK (m.hasInfoBar() != info);
        // its own key; the trigger alone still redoes nothing harmful
        m.keyPressed (juce::KeyPress::createFromDescription ("ctrl + 9"));
        for (int i = 0; i < 50 && m.scriptRunner().busy(); ++i) pump (20);
        CHECK_NEAR (s.doc.get().bpm, bpm + 4, 1e-6);
        // waiting in beats while the song plays
        set.scripts.push_back ({ "Bar", {}, "wait next bar\nsay one\nwait 1 beats\nStop scripts\nsay never" });
        s.togglePlay();
        m.runScript ("Bar");
        CHECK (m.scriptRunner().busy());
        for (int i = 0; i < 300 && m.scriptRunner().busy(); ++i) pump (20);
        s.stop();
        CHECK (! m.scriptRunner().busy());
        // what it says about lines it does not understand
        const auto r = readScript ("Mixer\nwait 2 beats\nwait forever\nkey nokey\ntempo 9000\nflibble", [&] (const juce::String& n) { return m.knownThing (n); });
        CHECK_EQ ((int) r.steps.size(), 2);
        CHECK_EQ (r.problems.size(), 4);
        CHECK (PadSetup::fromText ("not json").scripts.empty() && PadSetup::fromText ("{\"shift\":99,\"press\":[1,2]}").shift == kPadButtons - 1);
        // the tab shows it all
        if (auto* b = findButton (m, "Buttons")) b->triggerClick();
        pump (120);
        auto* shifted = dynamic_cast<juce::ComboBox*> (findTitled (m, "Y with Shift"));
        auto* pressed = dynamic_cast<juce::ComboBox*> (findTitled (m, "Y pressed"));
        CHECK (shifted != nullptr && pressed != nullptr);
        if (shifted != nullptr) CHECK_EQ (shifted->getText(), juce::String ("Faster"));
        if (pressed != nullptr) CHECK_EQ (pressed->getText(), juce::String ("Metronome on or off"));
        if (auto* steps = dynamic_cast<juce::TextEditor*> (findTitled (m, "Steps"))) CHECK (steps->getText().contains ("tempo +3"));
        else CHECK (false);
        shot (m, "settings-Buttons-set");
        set = keep;
        m.padSetupChanged();
    }
    // every help topic leads somewhere
    for (auto& t : helpTopics()) CHECK (m.pageNames().contains (t.page));
    for (auto& t : helperSteps()) CHECK (m.pageNames().contains (t.page));
}

void testThemes (MainComponent& m, Studio& s)
{
    s.newProject (Project::houseTemplate());
    auto look = [&] (const juce::String& name)
    {
        m.themeChanged();
        pump (80);
        for (auto* p : { "Rack", "Mixer" })
        {
            m.showPage (p);
            m.finishAnimation();
            pump (40);
            shot (m, "theme-" + name + "-" + p);
        }
    };
    theme().darkMode = true;
    theme().accent = 3;
    look ("dark");
    theme() = ThemeSettings {};
    theme().highContrast = true;
    theme().focusWidth = 6;
    look ("contrast");
    theme() = ThemeSettings {};
    theme().textScale = 1.6f;
    theme().boldText = true;
    look ("largetext");
    theme() = ThemeSettings {};
    s.settings.setValue ("hidePlaylist", true);
    m.themeChanged();
    pump (80);
    CHECK (! m.pageNames().contains ("Playlist"));
    s.settings.setValue ("hidePlaylist", juce::var (false));
    m.themeChanged();
    pump (80);
    CHECK (m.pageNames().contains ("Playlist"));
}

void testInfo (MainComponent& m)
{
    // everything the pad can land on can explain itself, or at least has a name
    int silent = 0;
    for (auto& n : m.pageNames())
    {
        m.showPage (n);
        m.finishAnimation();
        pump (30);
        for (auto* c : Navigator::candidates (m))
        {
            if (c->findParentComponentOfClass<juce::AudioDeviceSelectorComponent>() != nullptr) continue;
            if (infoFor (c, c->localPointToGlobal (c->getLocalBounds().getCentre())).isEmpty() && dynamic_cast<juce::Button*> (c) == nullptr)
            {
                ++silent;
                std::printf ("    %s: nothing to say about %s %s\n", n.toRawUTF8(), typeid (*c).name(), c->getTitle().toRawUTF8());
            }
        }
    }
    CHECK_EQ (silent, 0);
}

// The Social blade with someone to talk to, over this computer only.
void testSocial (MainComponent& m, Studio& s)
{
    auto waitFor = [] (const std::function<bool()>& f)
    {
        for (int i = 0; i < 800 && ! f(); ++i) pump (10);
        return f();
    };
    m.showPage ("Social");
    m.finishAnimation();
    auto find = [&] (const juce::String& title) -> juce::Component*
    {
        for (auto* c : Navigator::candidates (m))
            if (auto* b = dynamic_cast<juce::Button*> (c); (b != nullptr && b->getButtonText() == title) || c->getTitle() == title) return c;
        return nullptr;
    };
    auto press = [&] (const juce::String& title)
    {
        // a button named for what it will do next (Mute, then Unmute) is renamed a moment after the press before
        for (int i = 0; i < 150 && dynamic_cast<juce::Button*> (find (title)) == nullptr; ++i) pump (20);
        auto* b = dynamic_cast<juce::Button*> (find (title));
        if (b == nullptr) std::printf ("\n    no button %s\n", title.toRawUTF8());
        CHECK (b != nullptr);
        if (b != nullptr) b->triggerClick();
        pump (120);
    };
    press ("Go online");
    CHECK (m.social().isOnline());
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-window-friend");
    folder.deleteRecursively();
    {
        Studio other (folder, {}, false);
        auto hub = std::make_unique<SocialHub> (other, folder.getChildFile ("Social"));
        hub->loopbackOnly = true;
        hub->setMyName ("Robin");
        CHECK (hub->goOnline().isEmpty());
        hub->addByCode (m.social().myCode(), "127.0.0.1", m.social().getPort());
        CHECK (waitFor ([&] { return find ("Robin") != nullptr; }));
        pump (100);
        shot (m, "social-asked");
        m.social().accept (hub->myCode());
        CHECK (waitFor ([&] { return ! hub->people().empty() && hub->people()[0].online; }));
        press ("Start party");
        m.social().invite (hub->myCode());
        CHECK (waitFor ([&] { return ! hub->invitations().empty(); }));
        hub->joinParty (m.social().myCode());
        CHECK (waitFor ([&] { return hub->inParty(); }));
        hub->sendParty ("Hello! Shall we finish this one tonight? I have a new bass line that might fit the second half.");
        pump (200);
        if (auto* box = dynamic_cast<juce::TextEditor*> (find ("Message")))
        {
            box->setText ("Yes, opening it now");
            press ("Send");
            CHECK (box->isEmpty());
        }
        CHECK (waitFor ([&] { return ! hub->partyChat().empty() && hub->partyChat().back().text == "Yes, opening it now"; }));
        press ("Join voice");
        CHECK (m.social().isInVoice());
        hub->joinVoice (true);
        press ("Mute");
        CHECK (waitFor ([&] { return ! m.social().voice.isMicrophoneOn(); }));
        press ("Unmute");
        press ("Work on this song together");
        CHECK (waitFor ([&] { return hub->togetherOffered(); }));
        hub->joinTogether();
        CHECK (waitFor ([&] { return m.social().editors() == 1 && other.doc.get().channels.size() == s.doc.get().channels.size(); }));
        other.doc.edit ("x", [] (Project& p) { p.addChannel (DeviceKind::synth, "Robin's idea"); });
        CHECK (waitFor ([&] { return ! s.doc.get().channels.empty() && s.doc.get().channels.back().name == "Robin's idea"; }));
        const auto pack = folder.getChildFile ("a.loopbladepack");
        pack.replaceWithText ("not really a pack");
        hub->putOnShelf (pack, Project::houseTemplate(), "first try");
        m.social().putOnShelf (pack, s.doc.get(), "For Robin");
        pump (300);
        shot (m, "social-party");
        // a real party, so a real pop-up
        std::printf ("[pop-up: %s] ", m.partyPopup().showing().toRawUTF8());
        CHECK (m.partyPopup().showing().contains ("joined the party"));
        m.setSize (1000, 640);
        pump (50);
        shot (m, "social-party-small");
        theme().textScale = 1.6f;
        m.themeChanged();
        pump (200);
        shot (m, "social-party-large-text");
        theme().textScale = 1.0f;
        m.themeChanged();
        m.setSize (1440, 860);
        pump (200);
        if (auto* box = dynamic_cast<juce::ComboBox*> (find ("Whose songs")))
        {
            box->setSelectedItemIndex (1, juce::sendNotificationSync);
            CHECK (waitFor ([&] { return find ("House starter") != nullptr || find (Project::houseTemplate().title) != nullptr; }));
            pump (100);
        }
        // the controller reaches the rows too
        for (auto* t : { "Robin", "Robin's songs" })
            if (auto* c = find (t)) m.navigator().focus (c);
        shot (m, "social-their-songs");
        press ("End party");
        CHECK (! m.social().inParty() && ! m.social().voice.isMicrophoneOn());
        CHECK (waitFor ([&] { return ! hub->inParty(); }));
    }
    press ("Go offline");
    CHECK (! m.social().isOnline());
    folder.deleteRecursively();
    s.newProject (Project::houseTemplate());
}

void testProjects (MainComponent& m, Studio& s)
{
    const auto dir = outFolder.getChildFile ("songs");
    dir.deleteRecursively();
    s.newProject (Project::houseTemplate());
    const auto f = dir.getChildFile ("a.loopblade");
    CHECK (s.doc.isDirty() == false);
    s.doc.edit ("x", [] (Project& p) { p.bpm = 133; });
    CHECK (s.doc.isDirty());
    CHECK (s.save (f));
    CHECK (! s.doc.isDirty());
    s.newProject (Project::blank());
    m.openAny (f);
    CHECK_NEAR (s.doc.get().bpm, 133, 0);
    CHECK (s.recentFiles().contains (f.getFullPathName()));
    f.replaceWithText ("garbage");
    CHECK (! s.open (dir.getChildFile ("missing.loopblade")));
    s.open (f);      // falls back to nothing: there is no .bak yet
    CHECK_NEAR (s.doc.get().bpm, 133, 0);
    CHECK (s.save (f));
    s.doc.edit ("x", [] (Project& p) { p.bpm = 99; });
    CHECK (s.save (f));
    f.replaceWithText ("garbage");
    CHECK (s.open (f));      // the backup
    CHECK_NEAR (s.doc.get().bpm, 133, 0);
    dir.deleteRecursively();
}

// Two blades at a time by the right edge, going round: the next solid, the one after it see-through with how many more.
// ---------------------------------------------------------------- Phase 0: the foundation
// A pretend kind of sound card, with a USB interface that can be plugged in and out.
struct PretendCard final : juce::AudioIODevice
{
    explicit PretendCard (const juce::String& n) : AudioIODevice (n, "Pretend") {}
    juce::StringArray getOutputChannelNames() override { return { "Left", "Right" }; }
    juce::StringArray getInputChannelNames() override { return {}; }
    juce::Array<double> getAvailableSampleRates() override { return { 48000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { 480 }; }
    int getDefaultBufferSize() override { return 480; }
    juce::String open (const juce::BigInteger&, const juce::BigInteger&, double, int) override
    {
        opened = true;
        return {};
    }
    void close() override { opened = false; }
    bool isOpen() override { return opened; }
    void start (juce::AudioIODeviceCallback* c) override
    {
        playing = true;
        if (c != nullptr) c->audioDeviceAboutToStart (this);
    }
    void stop() override { playing = false; }
    bool isPlaying() override { return playing; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 480; }
    double getCurrentSampleRate() override { return 48000; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override
    {
        juce::BigInteger b;
        b.setRange (0, 2, true);
        return b;
    }
    juce::BigInteger getActiveInputChannels() const override { return {}; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
    bool opened = false, playing = false;
};
struct PretendCards final : juce::AudioIODeviceType
{
    static inline bool usbPlugged = false;
    PretendCards() : AudioIODeviceType ("Pretend") {}
    void scanForDevices() override {}
    juce::StringArray getDeviceNames (bool inputs) const override
    {
        if (inputs) return {};
        juce::StringArray s { "Laptop speakers" };
        if (usbPlugged) s.add ("USB interface");
        return s;
    }
    int getDefaultDeviceIndex (bool) const override { return 0; }
    int getIndexOfDevice (juce::AudioIODevice* d, bool inputs) const override { return d == nullptr ? -1 : getDeviceNames (inputs).indexOf (d->getName()); }
    bool hasSeparateInputsAndOutputs() const override { return false; }
    juce::AudioIODevice* createDevice (const juce::String& out, const juce::String&) override { return getDeviceNames (false).contains (out) ? new PretendCard (out) : nullptr; }
};

void testFoundation (MainComponent& m, Studio& s)
{
    // ---- a sound card missing at launch is used as soon as it is plugged in, and again after being pulled out
    {
        AudioHost::Devices::testType = [] { return new PretendCards(); };
        auto engine = std::make_unique<Engine>();
        {
            AudioHost host (*engine);
            juce::XmlElement saved ("DEVICESETUP");
            saved.setAttribute ("deviceType", "Pretend");
            saved.setAttribute ("audioOutputDeviceName", "USB interface");
            PretendCards::usbPlugged = false;
            host.start (&saved);
            pump (5);
            auto name = [&host] { return host.devices.getCurrentAudioDevice() != nullptr ? host.devices.getCurrentAudioDevice()->getName() : juce::String(); };
            CHECK (host.isWaitingForDevice() && host.waitedForName() == "USB interface");
            CHECK_EQ (name(), juce::String ("Laptop speakers"));
            CHECK (! host.tryWantedDevice());
            PretendCards::usbPlugged = true;
            CHECK (! host.tryWantedDevice());      // not looked for again until two seconds have passed
            juce::Thread::sleep (2100);
            CHECK (host.tryWantedDevice());
            CHECK_EQ (name(), juce::String ("USB interface"));
            CHECK (! host.isWaitingForDevice());
            // pulled out while in use: waited for again
            PretendCards::usbPlugged = false;
            host.devices.closeAudioDevice();
            pump (10);
            CHECK (host.isWaitingForDevice() && host.waitedForName() == "USB interface");
            // another card chosen by hand meanwhile: that one is wanted now
            auto setup = host.devices.getAudioDeviceSetup();
            setup.outputDeviceName = "Laptop speakers";
            host.devices.setAudioDeviceSetup (setup, true);
            pump (10);
            CHECK (! host.isWaitingForDevice());
            host.stop();
        }
        AudioHost::Devices::testType = nullptr;
    }

    // ---- opening a song with plug-ins: the window lives, Cancel keeps the song there was, and otherwise it opens
    {
        const PluginEntry* entry = nullptr;
        for (auto& e : s.library.entries())
            if (e.permanent && ! e.quarantined && ! e.hidden && e.desc.isInstrument) entry = &e;
        CHECK (entry != nullptr);
        if (entry != nullptr)
        {
            auto song = Project::houseTemplate();
            song.title = "With a plug-in";
            const Id plugged = song.addPluginChannel (entry->ref()).inst.id;
            const auto file = dataFolder.getChildFile ("with a plug-in.loopblade");
            CHECK (saveProject (song, file).wasOk());
            auto before = Project::blank();
            before.title = "Before";
            s.newProject (before);
            m.openSong (file);
            CHECK (s.isOpening() && m.hasOverlay());
            // no waiting before giving up: one plug-in takes two ticks to open, and a machine running late gives both at once
            shot (m, "opening");
            s.cancelOpen();
            pump (10);
            for (int i = 0; i < 100 && (s.isOpening() || m.hasOverlay()); ++i) pump (20);      // given up at once, cleared away a moment later
            if (s.isOpening() || m.hasOverlay() || s.doc.get().title != "Before")
                std::printf ("\n    after giving up: opening %d, overlay %d, the song is \"%s\"\n", s.isOpening() ? 1 : 0, m.hasOverlay() ? 1 : 0, s.doc.get().title.toRawUTF8());
            CHECK (! s.isOpening() && ! m.hasOverlay() && s.doc.get().title == "Before");
            m.openSong (file);
            for (int i = 0; i < 400 && s.isOpening(); ++i) pump (20);
            pump (20);
            CHECK (! s.isOpening() && ! m.hasOverlay());
            CHECK (s.doc.get().title == "With a plug-in" && s.pluginDevice (plugged) != nullptr);
        }
    }

    // ---- the undo history: every step listed; a click goes straight back
    {
        s.newProject (Project::houseTemplate());
        for (int i = 0; i < 25; ++i) s.doc.edit ("Tempo " + juce::String (i), [i] (Project& p) { p.bpm = 100 + i; });
        m.showHistory();
        pump (20);
        shot (m, "undo-history");
        auto* list = dynamic_cast<juce::ListBox*> (findTitled (m, "Undo steps"));
        CHECK (list != nullptr && m.hasOverlay());
        if (list != nullptr)
        {
            CHECK_EQ (list->getListBoxModel()->getNumRows(), 26);
            list->getListBoxModel()->listBoxItemClicked (20, mouse (*list, {}, {}, {}));      // 20 steps back
            pump (5);
            CHECK_NEAR (s.doc.get().bpm, 104, 0);
            CHECK_EQ (list->getListBoxModel()->getNumRows(), 26);      // what was undone is still there, greyed, to redo
            list->getListBoxModel()->listBoxItemClicked (0, mouse (*list, {}, {}, {}));      // all the way forward again
            pump (5);
            CHECK_NEAR (s.doc.get().bpm, 124, 0);
        }
        m.closeOverlay();
        CHECK (m.doThing ("Undo history") && m.hasOverlay());
        m.closeOverlay();
        pump (5);
    }

    // ---- stems: the whole mix and a file for each track
    {
        s.newProject (Project::houseTemplate());
        const auto folder = dataFolder.getChildFile ("stems");
        folder.deleteRecursively();
        folder.createDirectory();
        ExportOptions o;
        o.format = ExportOptions::Format::wav16;
        o.file = folder.getChildFile ("song.wav");
        o.stems = true;
        o.toBeat = (double) s.doc.get().songLength() / kPpq;      // the whole song: a track silent all through gets no file
        o.tailSeconds = 0.5;
        s.beginExport();
        const auto r = exportSong (s.engine, s.doc.get(), o, {});
        s.endExport();
        CHECK (r.wasOk());
        const auto written = folder.findChildFiles (juce::File::findFiles, true, "*.wav");
        std::printf ("[%d files] ", written.size());
        for (auto& f : written) std::printf ("[%s] ", f.getFileNameWithoutExtension().toRawUTF8());
        CHECK (o.file.getSize() > 10000 && written.size() >= 4);      // the mix, and drums, bass and chords
        folder.deleteRecursively();
    }
}

// ---------------------------------------------------------------- Phase 1: the plug-in sandbox
// Phase 2's promise: a whole drum pattern and chords, made with the mouse in the channel rack and the piano roll, and dropped into the arrangement.
void testNotesFlow (MainComponent& m, Studio& s)
{
    s.newProject (Project::blank());
    Id kick = 0, snare = 0, hat = 0, keys = 0;
    s.doc.edit ("",
                [&] (Project& p)
                {
                    kick = p.addChannel (DeviceKind::drums, "Kick").id;
                    snare = p.addChannel (DeviceKind::drums, "Snare").id;
                    hat = p.addChannel (DeviceKind::drums, "Hat").id;
                    keys = p.addChannel (DeviceKind::synth, "Keys").id;
                    p.key = 0;      // C minor
                    p.minor = true;
                });
    s.selectPattern (s.doc.get().patterns[0]->id);
    m.showPage ("Rack");
    m.finishAnimation();
    pump (30);
    auto* grid = findTitled (m, "Channel rack");
    CHECK (grid != nullptr);
    if (grid == nullptr) return;
    const auto rowOf = [&] (Id ch)
    {
        const auto& c = s.doc.get().channels;
        for (size_t i = 0; i < c.size(); ++i)
            if (c[i].id == ch) return (int) i;
        return 0;
    };
    const int w = (grid->getWidth() - 336 - 8) / 16;
    const auto step = [&] (Id ch, int st) { return juce::Point<int> (336 + w * st + w / 2, rowOf (ch) * 40 + 20); };
    // ---- the beat, step by step
    for (int st : { 0, 4, 8, 12 }) click (*grid, step (kick, st));
    for (int st : { 4, 12 }) click (*grid, step (snare, st));
    for (int st = 0; st < 16; st += 2) click (*grid, step (hat, st));
    const auto pat = [&] { return s.selectedPattern(); };
    int lit = 0;
    for (int st = 0; st < 16; ++st) lit += hasStep (*pat(), kick, st) + hasStep (*pat(), snare, st) + hasStep (*pat(), hat, st);
    CHECK_EQ (lit, 14);
    // a hat's own pan: Alt-drag it up for the right; an unlit step has none to give
    drag (*grid, step (hat, 2), step (hat, 2) - juce::Point<int> (0, 40), juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
    CHECK (nt::stepPan (pat()->notes.at (hat), 2) > 0.5f);
    CHECK_EQ (nt::stepPan (pat()->notes.at (hat), 0), 0.0f);
    drag (*grid, step (hat, 3), step (hat, 3) - juce::Point<int> (0, 40), juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
    CHECK (! hasStep (*pat(), hat, 3));
    const auto pans = s.doc.undoNames();
    CHECK (! pans.empty() && (pans.front() == "Step pan" || pans.back() == "Step pan"));
    pump (20);
    shot (m, "phase2-steps");

    // ---- chords in the piano roll: the chord tool, in the key
    s.selectChannel (keys);
    pump (30);
    auto* roll = findTitled (m, "Piano roll");
    CHECK (roll != nullptr);
    if (roll == nullptr) return;
    roll->grabKeyboardFocus();
    CHECK (roll->keyPressed (juce::KeyPress ('m', juce::ModifierKeys::altModifier, 0)));      // light the key
    CHECK (findButton (m, "Key: C min") != nullptr);
    CHECK (roll->keyPressed (juce::KeyPress ('h')));      // whole chords
    CHECK (findButton (m, "Draw: Major") != nullptr);
    const auto notesNow = [&]
    {
        const auto p = pat();
        return p->notes.contains (keys) ? p->notes.at (keys) : std::vector<Note>();
    };
    const double ppt = (double) (roll->getWidth() - 54 - 6) / (double) pat()->length;
    const auto xAt = [&] (Tick t) { return 54 + (int) std::lround ((double) t * ppt) + 3; };
    const int mid = (roll->getHeight() - 96) / 2;
    const int ys[] = { mid, mid + 14 * 2, mid - 14 * 2, mid + 14 * 4 };      // four roots: down a few keys, up, down
    for (int i = 0; i < 4; ++i) click (*roll, { xAt (kPpq * i), ys[i] });
    auto chordNotes = notesNow();
    CHECK_EQ ((int) chordNotes.size(), 12);
    for (auto& n : chordNotes) CHECK (n.start % kPpq == 0);
    // every chord's root is in C minor
    std::map<Tick, int> lowest;
    for (auto& n : chordNotes) lowest[n.start] = lowest.contains (n.start) ? std::min (lowest[n.start], n.key) : n.key;
    CHECK_EQ ((int) lowest.size(), 4);
    for (auto& [at, k] : lowest) CHECK (nt::inScale (k, 0, true));
    // legato on all of them (Ctrl+A): each chord lasts until the next, and each has its name along the top
    CHECK (roll->keyPressed (juce::KeyPress ('a', juce::ModifierKeys::ctrlModifier, 0)));
    CHECK (roll->keyPressed (juce::KeyPress ('l', juce::ModifierKeys::altModifier, 0)));
    chordNotes = notesNow();
    for (auto& n : chordNotes)
        if (n.start < kPpq * 3) CHECK_EQ (n.length, kPpq);
    const auto named = nt::chordsOf (chordNotes);
    CHECK (named.size() >= 3);
    for (auto& c : named) CHECK (c.name.isNotEmpty());
    pump (20);
    shot (m, "phase2-chords");
    // strum the first chord, then undo it in one step
    const int beforeStrum = (int) s.doc.undoNames().size();
    CHECK (roll->keyPressed (juce::KeyPress ('s', juce::ModifierKeys::altModifier, 0)));
    CHECK (notesNow() != chordNotes);
    CHECK_EQ ((int) s.doc.undoNames().size(), beforeStrum + 1);
    s.doc.undo();
    CHECK (notesNow() == chordNotes);
    // the scissors cut a note in two where clicked; undone in one step
    CHECK (roll->keyPressed (juce::KeyPress ('c')));
    {
        // the root may have moved a key to stay in the scale: near where the first chord was clicked
        for (int dy : { 0, 7, -7, 14, -14 })
            if (notesNow().size() == 12) click (*roll, { xAt (kPpq / 2), ys[0] + dy });
        CHECK_EQ ((int) notesNow().size(), 13);
        int halves = 0;
        for (auto& n : notesNow()) halves += n.length == kPpq / 2;
        CHECK_EQ (halves, 2);
        s.doc.undo();
        CHECK_EQ ((int) notesNow().size(), 12);
    }
    CHECK (roll->keyPressed (juce::KeyPress ('p')));
    click (*roll, { xAt (kPpq * 3 + kStep * 2), 40 }, juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::ctrlModifier);      // nothing chosen
    CHECK_EQ ((int) notesNow().size(), 12);
    // its own pan and slide, drawn underneath
    const int bottom = roll->getHeight() - 96;
    click (*roll, { 20, bottom + 2 + 4 * 15 + 7 });      // the Pan tab
    drag (*roll, { xAt (0) - 3, roll->getHeight() - 40 }, { xAt (0) - 3, bottom + 10 });
    for (auto& n : notesNow())
        if (n.start == 0) CHECK (n.pan > 0.5f);
    click (*roll, { 20, bottom + 2 + 5 * 15 + 7 });      // the Slide tab
    drag (*roll, { xAt (kPpq * 3) - 3, roll->getHeight() - 40 }, { xAt (kPpq * 3) - 3, bottom + 30 });
    for (auto& n : notesNow())
        if (n.start == kPpq * 3) CHECK (n.slide >= 3 && n.slide == std::round (n.slide));
    pump (20);
    shot (m, "phase2-pan-slide");
    click (*roll, { 20, bottom + 2 + 7 });      // back to velocity

    // ---- into the arrangement: dropped on the playlist like any pattern
    const Id pid = pat()->id;
    m.showPage ("Playlist");
    m.finishAnimation();
    pump (30);
    juce::Component* view = nullptr;
    for (auto* c : Navigator::candidates (m))
        if (c->getTitle() == "Playlist" && c->getProperties().contains ("nav")) view = c;
    auto* target = dynamic_cast<juce::DragAndDropTarget*> (view);
    CHECK (target != nullptr);
    if (target == nullptr) return;
    const juce::DragAndDropTarget::SourceDetails what ("pattern:" + juce::String (pid), view, { 200, 140 });
    CHECK (target->isInterestedInDragSource (what));
    target->itemDropped (what);
    pump (30);
    int placed = 0;
    Tick clipAt = 0;
    for (auto& l : s.doc.get().lanes)
        for (auto& c : l.clips)
            if (c.pattern == pid)
            {
                ++placed;
                clipAt = c.start;
            }
    CHECK_EQ (placed, 1);
    shot (m, "phase2-arranged");
    // and the song plays them: notes for every instrument, in the arrangement
    s.setSongMode (true);
    s.engine.sync (s.doc.get());
    s.engine.seek ((double) clipAt / kPpq);
    s.engine.play();
    std::set<Id> heard;
    juce::AudioBuffer<float> b (2, 512);
    for (int i = 0; i < 400 && heard.size() < 4; ++i)
    {
        s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
        for (auto& c : s.doc.get().channels)
            if (auto* rt = s.engine.builder.channel (c.id); rt != nullptr && rt->noteCount.load() > 0) heard.insert (c.id);
    }
    s.engine.stop();
    s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);      // so that the engine says it has stopped
    CHECK_EQ ((int) heard.size(), 4);
    // kept with the song
    const auto text = toText (s.doc.get());
    const auto back = fromText ({ text.toRawUTF8(), text.getNumBytesAsUTF8() });
    CHECK (back.ok && back.project.pattern (pid)->notes == s.doc.get().pattern (pid)->notes);
}

// Chooses from the pop-up menu that is open, by the words of its items, as a click on each would: a submenu's name opens it.
// Every open menu is the modal component, and every item can be pressed through its accessibility handler.
// Anything an earlier test left open over the window (a file chooser a pressed button opened): menus close at once while
// it is in front.
void closeLeftovers()
{
    // a native file dialog runs on a thread of its own: it is cancelled as a person would, so its owner hears "nothing
    // chosen". Taking its JUCE side out of the modal state instead leaves the dialog running, and in front, and later
    // damages the heap when its owner goes.
    for (int tries = 0; tries < 20; ++tries)
    {
        bool any = false;
        // a chooser's dialog comes up a moment after it: waited for, so it is cancelled and not cut off
        const auto chooserOpen = []
        {
            for (int i = 0; i < juce::Component::getNumCurrentlyModalComponents(); ++i)
                if (auto* c = juce::Component::getCurrentlyModalComponent (i); c != nullptr && juce::String (typeid (*c).name()).contains ("FileChooser")) return true;
            return false;
        };
        // Windows' own dialogs are closed by asking Windows; elsewhere only JUCE's are, further down
#ifdef _WIN32
        EnumWindows (
            [] (HWND h, LPARAM found) -> BOOL
            {
                DWORD pid = 0;
                GetWindowThreadProcessId (h, &pid);
                char cls[16] {};
                GetClassNameA (h, cls, 15);
                if (pid == GetCurrentProcessId() && std::string (cls) == "#32770" && IsWindowVisible (h))
                {
                    PostMessage (h, WM_COMMAND, IDCANCEL, 0);
                    *reinterpret_cast<bool*> (found) = true;
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM> (&any));
#endif
        if (! any)
        {
            if (! chooserOpen()) break;
            pump (100);
            continue;
        }
        std::printf (" [cancelled a leftover file dialog]");
        pump (150);
    }
    for (int tries = 0; tries < 8 && juce::Component::getNumCurrentlyModalComponents() > 0; ++tries)
        if (auto* c = juce::Component::getCurrentlyModalComponent())
        {
            std::printf (" [closed a leftover %s \"%s\"]", typeid (*c).name(), c->getName().toRawUTF8());
            c->exitModalState (0);
            c->setVisible (false);
            pump (30);
        }
}

bool pickMenu (const juce::StringArray& path)
{
    for (auto& name : path)
    {
        // the topmost menu window, given a moment to open: something an earlier test left open (a file chooser) may be above it
        juce::Component* w = nullptr;
        for (int wait = 0; wait < 150 && w == nullptr; ++wait)      // three seconds at most: a menu inside a menu opens after a pause
        {
            pump (20);
            for (int i = 0; i < juce::Component::getNumCurrentlyModalComponents() && w == nullptr; ++i)
                if (auto* c = juce::Component::getCurrentlyModalComponent (i); c != nullptr && juce::String (typeid (*c).name()).contains ("MenuWindow")) w = c;
        }
        if (w == nullptr)
        {
            std::printf ("\n    no menu open for \"%s\" (this program %s in front)\n", name.toRawUTF8(), juce::Process::isForegroundProcess() ? "is" : "is not");
            return false;
        }
        std::function<juce::Component*(juce::Component&)> find = [&] (juce::Component& c) -> juce::Component*
        {
            for (auto* k : c.getChildren())
            {
                if (auto* h = k->getAccessibilityHandler(); h != nullptr && h->getTitle() == name) return k;
                if (auto* r = find (*k)) return r;
            }
            return nullptr;
        };
        auto* item = find (*w);
        if (item == nullptr)
        {
            // what the menu does hold, to see why
            juce::StringArray held;
            std::function<void (juce::Component&)> gather = [&] (juce::Component& c)
            {
                for (auto* k : c.getChildren())
                {
                    if (auto* h = k->getAccessibilityHandler(); h != nullptr && h->getTitle().isNotEmpty() && held.size() < 12) held.add (h->getTitle());
                    gather (*k);
                }
            };
            gather (*w);
            std::printf ("\n    no menu item \"%s\" among %d: %s\n", name.toRawUTF8(), held.size(), held.joinIntoString (" | ").toRawUTF8());
            juce::PopupMenu::dismissAllActiveMenus();
            return false;
        }
        item->getAccessibilityHandler()->getActions().invoke (juce::AccessibilityActionType::press);
    }
    pump (60);
    return true;
}

// Phase 4's promise: side-chaining a bass to a kick takes three clicks or fewer. And width, mono, folding, returns in
// another order, and writing automation by moving a fader.
void testMixerFlow (MainComponent& m, Studio& s)
{
    closeLeftovers();
    s.newProject (Project::blank());
    Id kickT = 0, bassT = 0, kick = 0, bass = 0;
    s.doc.edit ("",
                [&] (Project& p)
                {
                    p.bpm = 120;
                    kickT = p.addTrack ("Kick").id;
                    bassT = p.addTrack ("Bass").id;
                    kick = p.addChannel (DeviceKind::drums, "Kick drum").id;
                    p.channel (kick)->track = kickT;
                    bass = p.addChannel (DeviceKind::synth, "Bass synth").id;
                    p.channel (bass)->track = bassT;
                    auto* pat = p.editPattern (p.patterns[0]->id);
                    pat->length = kPpq * 4;
                    for (int i = 0; i < 4; ++i) pat->notes[kick].push_back ({ i * kPpq, kStep, 36, 1.0f });
                    pat->notes[bass].push_back ({ 0, kPpq * 4, 36, 0.8f });
                    p.lanes[0].clips.push_back (p.makePatternClip (p.patterns[0]->id, 0));
                });
    m.showPage ("Mixer");
    m.finishAnimation();
    pump (60);
    const auto stripOf = [&] (const juce::String& name) -> juce::Component*
    {
        auto* b = findButton (m, name);
        return b != nullptr ? b->getParentComponent() : nullptr;
    };
    auto* bassStrip = stripOf ("Bass");
    CHECK (bassStrip != nullptr);
    if (bassStrip == nullptr) return;
    // ---- three clicks: right-click the bass, Duck under, the kick
    int clicks = 0;
    const juce::Point<int> body (4, bassStrip->getHeight() - 60);
    bassStrip->mouseDown (mouse (*bassStrip, body, body, juce::ModifierKeys::rightButtonModifier));
    ++clicks;
    CHECK (pickMenu ({ "Duck under (side-chain from)", "Kick" }));
    clicks += 2;
    CHECK (clicks <= 3);
    const auto compressorOf = [&] (Id t) -> const DeviceModel*
    {
        if (const auto* tr = s.doc.get().track (t))
            for (auto& d : tr->fx)
                if (d.kind == DeviceKind::compressor) return &d;
        return nullptr;
    };
    CHECK (compressorOf (bassT) != nullptr && compressorOf (bassT)->sidechain == kickT);
    // and the bass is heard to duck: quieter just after each kick than just before the next
    struct Tap final : TrackTap
    {
        Id id = 0;
        std::vector<float> heard;
        void track (Id t, const juce::AudioBuffer<float>& a, int n, int) override
        {
            if (t == id && heard.size() < 200000)
                for (int i = 0; i < n; ++i) heard.push_back (std::abs (a.getSample (0, i)));
        }
    } tap;
    tap.id = bassT;
    s.setSongMode (true);
    s.engine.sync (s.doc.get());
    s.engine.setTap (&tap);
    s.engine.seek (0);
    s.engine.play();
    juce::AudioBuffer<float> out (2, 512);
    const auto blocks = [&] (int n)
    {
        for (int i = 0; i < n; ++i) s.engine.process (nullptr, 0, out.getArrayOfWritePointers(), 2, 512);
    };
    blocks (48000 * 2 / 512);
    s.engine.setTap (nullptr);
    s.engine.stop();
    blocks (1);
    const auto average = [&] (int from, int n)
    {
        double sum = 0;
        for (int i = from; i < from + n && i < (int) tap.heard.size(); ++i) sum += tap.heard[(size_t) i];
        return sum / n;
    };
    const double after = average (24000 + 960, 2400), before = average (24000 + 19000, 2400);      // the second beat
    std::printf (" [bass after a kick %.3f, before the next %.3f]", after, before);
    CHECK (before > 0.001 && after < before * 0.7);
    // ---- the other way: right-click the compressor itself, Side-chain from
    s.selectTrack (bassT);
    pump (60);
    juce::Component *panel = nullptr, *chain = nullptr;
    for (auto* b : { findButton (m, "...") })
        if (b != nullptr)
        {
            chain = b->getParentComponent();
            for (auto* k : chain->getChildren())
                if (dynamic_cast<juce::Button*> (k) == nullptr && k->getBounds().contains (b->getBounds().getCentre())) panel = k;
        }
    CHECK (panel != nullptr && chain != nullptr);
    if (panel != nullptr && chain != nullptr)
    {
        const juce::Point<int> inside (panel->getWidth() / 2, 12);
        chain->mouseDown (mouse (*panel, inside, inside, juce::ModifierKeys::rightButtonModifier));
        CHECK (pickMenu ({ "Side-chain from", "None" }));
        CHECK (compressorOf (bassT)->sidechain == 0);
        chain->mouseDown (mouse (*panel, inside, inside, juce::ModifierKeys::rightButtonModifier));
        CHECK (pickMenu ({ "Side-chain from", "Kick" }));
        CHECK (compressorOf (bassT)->sidechain == kickT);
    }
    shot (m, "phase4-duck");

    // ---- width, mono
    auto* kickStrip = stripOf ("Kick");
    CHECK (kickStrip != nullptr);
    if (kickStrip == nullptr) return;
    for (auto* k : kickStrip->getChildren())
        if (auto* sl = dynamic_cast<juce::Slider*> (k); sl != nullptr && sl->getTitle() == "Width") sl->setValue (0.0, juce::sendNotificationSync);
    s.doc.endJoin();
    CHECK_EQ (s.doc.get().track (kickT)->width, 0.0f);
    kickStrip->mouseDown (mouse (*kickStrip, body, body, juce::ModifierKeys::rightButtonModifier));
    CHECK (pickMenu ({ "Mono" }));
    CHECK (s.doc.get().track (kickT)->mono);

    // ---- a group that folds
    Id group = 0;
    s.doc.edit ("",
                [&] (Project& p)
                {
                    group = p.addTrack ("Drums bus").id;
                    p.track (kickT)->output = group;
                    p.track (bassT)->output = group;
                });
    pump (60);
    auto* groupStrip = stripOf ("Drums bus");
    CHECK (groupStrip != nullptr);
    juce::Button* foldButton = nullptr;
    if (groupStrip != nullptr)
        for (auto* k : groupStrip->getChildren())
            if (auto* b = dynamic_cast<juce::Button*> (k); b != nullptr && b->getButtonText() == "-" && b->isVisible()) foldButton = b;
    CHECK (foldButton != nullptr);
    if (foldButton != nullptr)
    {
        foldButton->triggerClick();
        pump (80);
        CHECK (s.doc.get().track (group)->folded);
        CHECK (stripOf ("Kick") == nullptr && stripOf ("Bass") == nullptr);
        shot (m, "phase4-folded");
        if (auto* open = findButton (m, "+2")) open->triggerClick();
        pump (80);
        CHECK (! s.doc.get().track (group)->folded && stripOf ("Kick") != nullptr);
    }

    // ---- returns in another order, by dragging one
    s.doc.edit ("",
                [] (Project& p)
                {
                    p.addTrack ("Echo", true);
                    p.addTrack ("Hall", true);
                });
    pump (60);
    const auto returns = [&]
    {
        juce::StringArray names;
        for (auto& t : s.doc.get().tracks)
            if (t.isReturn) names.add (t.name);
        return names.joinIntoString (",");
    };
    CHECK (returns() == "Echo,Hall");
    if (auto* echo = stripOf ("Echo"))
    {
        const juce::Point<int> a (echo->getWidth() / 2, echo->getHeight() - 60), b = a + juce::Point<int> (echo->getWidth(), 0);
        drag (*echo, a, b);
        pump (60);
        CHECK (returns() == "Hall,Echo");
    }
    shot (m, "phase4-mixer");

    // ---- writing automation: Auto on, a fader moved while the song plays; with Shift held, nothing is written
    auto* autoButton = findButton (m, "Auto");
    CHECK (autoButton != nullptr);
    if (autoButton == nullptr) return;
    autoButton->triggerClick();
    pump (30);
    CHECK (s.autoWrite);
    bassStrip = stripOf ("Bass");
    juce::Slider* fader = nullptr;
    if (bassStrip != nullptr)
        for (auto* k : bassStrip->getChildren())
            if (auto* sl = dynamic_cast<juce::Slider*> (k); sl != nullptr && sl->getTitle() == "Volume") fader = sl;
    CHECK (fader != nullptr);
    if (fader == nullptr) return;
    s.engine.seek (0);
    s.engine.play();
    const auto pointsOf = [&]
    {
        for (auto& l : s.doc.get().lanes)
            for (auto& c : l.clips)
                if (c.type == ClipType::automation && c.target == Target { Target::Kind::trackGain, bassT, 0 }) return (int) c.points.size();
        return 0;
    };
    for (double v : { 0.3, 0.6, 0.45 })
    {
        blocks (40);
        fader->setValue (v, juce::sendNotificationSync);
    }
    s.doc.endJoin();
    const int written = pointsOf();
    CHECK (written >= 4);      // where it stood, and three moves
    juce::ModifierKeys::currentModifiers = juce::ModifierKeys (juce::ModifierKeys::shiftModifier);
    blocks (40);
    fader->setValue (0.9, juce::sendNotificationSync);
    juce::ModifierKeys::currentModifiers = juce::ModifierKeys();
    s.doc.endJoin();
    CHECK_EQ (pointsOf(), written);
    s.engine.stop();
    blocks (1);
    autoButton->triggerClick();
    pump (30);
    CHECK (! s.autoWrite);
    shot (m, "phase4-written");
}

// Phase 5's promise: the mixer on one screen and the piano roll on another, the song closed and opened again, and the
// windows are back where they were. And the browser in a window, shortcuts changed in Settings, a loop heard at tempo.
void testWorkflow (MainComponent& m, Studio& s)
{
    closeLeftovers();
    // menus close at once when the program is not the one in front: in a long run other windows may have come forward
    juce::Process::makeForegroundProcess();
    m.toFront (true);
    pump (40);
    s.newProject (Project::houseTemplate());
    m.showPage ("Rack");      // the piano roll stays in the main window
    m.finishAnimation();
    pump (60);
    // ---- with the blades two at a time (the accordion, for more room): the every-blade menu sends one to a window
    {
        const bool all = s.settings.getBoolValue ("allBlades");
        s.settings.setValue ("allBlades", juce::var (false));
        m.resized();
        CHECK (m.compactBlades());
        m.bladesMenu();
        CHECK (pickMenu ({ "In a window of its own (tick again to bring back)", "Mixer" }));
        CHECK (m.sectionWindow ("Mixer") != nullptr);
        pump (40);
        shot (m, "phase5-accordion");
        m.bladesMenu();
        CHECK (pickMenu ({ "In a window of its own (tick again to bring back)", "Mixer" }));
        CHECK (m.sectionWindow ("Mixer") == nullptr);
        s.settings.setValue ("allBlades", all);
        m.resized();
        pump (40);
    }
    // ---- the mixer, by a right-click on its blade
    const auto blade = m.bladeOf ("Mixer").getCentre();
    m.mouseDown (mouse (m, blade, blade, juce::ModifierKeys::rightButtonModifier));
    CHECK (pickMenu ({ "In a window of its own (another screen)" }));
    auto* mixer = m.sectionWindow ("Mixer");
    CHECK (mixer != nullptr && mixer->isVisible());
    if (mixer == nullptr) return;
    CHECK (m.currentPage() == "Rack");
    // on the second screen when there is one; here, wherever this computer has room
    const auto& displays = juce::Desktop::getInstance().getDisplays().displays;
    const auto area = displays.getLast().userArea;
    const juce::Rectangle<int> there (area.getX() + 40, area.getY() + 60, std::min (1000, area.getWidth() - 80), std::min (640, area.getHeight() - 120));
    mixer->setBounds (there);
    std::printf (" [%d screen%s]", (int) displays.size(), displays.size() == 1 ? "" : "s");
    // the mixer in its window still follows the song
    if (auto* strip = findButton (*mixer, "Bass")) CHECK (strip->isShowing());
    pump (60);
    shot (*mixer, "phase5-mixer-window");
    shot (m, "phase5-main");
    // ---- saved, closed, opened again
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-layout.loopblade");
    CHECK (s.save (file));
    m.dock ("Mixer");      // as if it were closed: everything back home
    m.showPage ("Home");
    m.finishAnimation();
    s.newProject (Project::blank());
    pump (40);
    CHECK (m.sectionWindow ("Mixer") == nullptr);
    CHECK (s.open (file));
    pump (120);
    mixer = m.sectionWindow ("Mixer");
    CHECK (mixer != nullptr);
    if (mixer != nullptr) CHECK (mixer->getScreenBounds() == there);
    CHECK (m.currentPage() == "Rack");
    // its window's close button puts it back
    if (mixer != nullptr)
    {
        mixer->closeButtonPressed();
        pump (60);
        CHECK (m.sectionWindow ("Mixer") == nullptr);
    }
    m.showPage ("Mixer");
    m.finishAnimation();
    CHECK (m.currentPage() == "Mixer" && findTitled (m, "Channel rack") == nullptr);

    // ---- the browser, by its own Window button, and back
    m.showBrowser (true);
    pump (40);
    if (auto* apart = findButton (m, "Window"))
    {
        apart->triggerClick();
        pump (80);
        CHECK (m.isDetached ("Browser"));
        if (auto* w = m.sectionWindow ("Browser"))
            if (auto* again = findButton (*w, "Window"))
            {
                again->triggerClick();
                pump (80);
            }
        CHECK (! m.isDetached ("Browser"));
    }
    else
        CHECK (false);
    m.showBrowser (false);

    // ---- a shortcut changed in Settings > Keyboard: Undo on Ctrl+J
    auto* keys = m.shortcuts();
    m.showPage ("Settings");
    m.finishAnimation();
    if (auto* tab = findButton (m, "Keyboard")) tab->triggerClick();
    pump (60);
    juce::Button* undoKey = nullptr;
    for (auto* c : Navigator::candidates (m))
        if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->getTitle() == "Undo") undoKey = b;
    CHECK (undoKey != nullptr);
    if (undoKey != nullptr)
    {
        undoKey->triggerClick();
        pump (30);
        CHECK (undoKey->getButtonText() == "Press a key...");
        undoKey->getParentComponent()->keyPressed (juce::KeyPress ('j', juce::ModifierKeys::ctrlModifier, 0));
        pump (20);
        CHECK (keys->find ("undo")->key == juce::KeyPress ('j', juce::ModifierKeys::ctrlModifier, 0));
        shot (m, "phase5-keyboard");
    }
    s.doc.edit ("Tempo", [] (Project& p) { p.bpm = 133; });
    m.keyPressed (juce::KeyPress ('z', juce::ModifierKeys::ctrlModifier, 0));      // no longer Undo
    CHECK_EQ (s.doc.get().bpm, 133.0);
    m.keyPressed (juce::KeyPress ('j', juce::ModifierKeys::ctrlModifier, 0));
    CHECK (s.doc.get().bpm != 133.0);
    // written out and read back in
    const auto text = keys->toText (true);
    keys->resetAll();
    CHECK (keys->find ("undo")->key == juce::KeyPress ('z', juce::ModifierKeys::ctrlModifier, 0));
    CHECK (keys->fromText (text) && keys->find ("undo")->key == juce::KeyPress ('j', juce::ModifierKeys::ctrlModifier, 0));
    CHECK (! keys->fromText ("{\"undo\": 12}"));
    // a key taken from another leaves that one with none
    CHECK (keys->set ("redo", juce::KeyPress ('j', juce::ModifierKeys::ctrlModifier, 0)) == "Undo" && ! keys->find ("undo")->key.isValid());
    keys->resetAll();

    // ---- a loop at 100 to the minute, heard in a song at 120
    s.doc.edit ("Tempo", [] (Project& p) { p.bpm = 120; });
    const auto loop = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-hundred.wav");
    if (loop.existsAsFile())
    {
        s.settings.setValue ("previewAtTempo", true);
        s.preview (loop, 100);
        CHECK (s.lastPreview != nullptr && s.lastPreview->bpm == 120.0);
        if (s.lastPreview != nullptr) CHECK_NEAR (s.lastPreview->seconds(), 9.6 * 100 / 120, 0.05);
        s.preview (loop);      // its tempo not known: as it is
        CHECK (s.lastPreview != nullptr && s.lastPreview->bpm != 120.0);
        s.stopPreview();
    }
    m.showPage ("Rack");
    m.finishAnimation();
}

// ---- Phase 6: pixels of another colour than one phosphor's, and pixels that changed
struct HueCount
{
    int off = 0, all = 0;
    std::map<juce::uint32, int> worst;      // the colours off, roughly
};
float hueApart (float a, float b)
{
    const float d = std::abs (a - b);
    return std::min (d, 1.0f - d);
}
HueCount offHue (const juce::Image& img, float hue)
{
    HueCount h;
    const juce::Image::BitmapData data (img, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < img.getHeight(); ++y)
        for (int x = 0; x < img.getWidth(); ++x)
        {
            const auto c = data.getPixelColour (x, y);
            ++h.all;
            if (c.getSaturation() < 0.35f || c.getBrightness() < 0.3f || hueApart (c.getHue(), hue) <= 0.05f) continue;
            ++h.off;
            ++h.worst[c.getARGB() & 0xffe0e0e0u];
        }
    return h;
}
juce::String worstOf (const HueCount& h)
{
    std::vector<std::pair<int, juce::uint32>> v;
    for (auto& [c, n] : h.worst) v.push_back ({ n, c });
    std::sort (v.rbegin(), v.rend());
    juce::String t;
    for (size_t i = 0; i < std::min<size_t> (4, v.size()); ++i) t << juce::String::toHexString ((int) v[i].second) << " x" << v[i].first << "  ";
    return t;
}
int differing (const juce::Image& a, const juce::Image& b)
{
    if (a.getBounds() != b.getBounds()) return a.getWidth() * a.getHeight();
    const juce::Image::BitmapData da (a, juce::Image::BitmapData::readOnly), db (b, juce::Image::BitmapData::readOnly);
    int n = 0;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
        {
            const auto p = da.getPixelColour (x, y), q = db.getPixelColour (x, y);
            if (std::abs (p.getRed() - q.getRed()) + std::abs (p.getGreen() - q.getGreen()) + std::abs (p.getBlue() - q.getBlue()) > 40) ++n;
        }
    return n;
}
juce::Component* findOfType (juce::Component& c, const std::function<bool (juce::Component&)>& is)
{
    for (auto* k : c.getChildren())
    {
        if (is (*k)) return k;
        if (auto* r = findOfType (*k, is)) return r;
    }
    return nullptr;
}

// Phase 6's promise: themes switch while it runs, with no restart, and nothing in the window keeps the colours of the one
// before. Themes are files; one changed on disk shows at once; the editor changes the one in use, live, and saves it.
void testRetroThemes (MainComponent& m, Studio& s)
{
    closeLeftovers();
    s.newProject (Project::houseTemplate());
    theme() = ThemeSettings {};
    // the built-in themes are files, and each reads back as it was written
    for (auto& [name, json] : builtInSkins())
    {
        CHECK (themeFile (name).existsAsFile());
        Skin a, b;
        CHECK (parseSkin (json, a) && a.name == name);
        CHECK (parseSkin (skinToJson (a), b) && skinToJson (a) == skinToJson (b));
    }
    CHECK (themeNames().size() >= 7);
    {
        Skin x;
        juce::String why;
        CHECK (! parseSkin (R"({ "name": "X", "knob": "spiky" })", x, &why) && why.contains ("knob"));
        CHECK (! parseSkin (R"({ "name": "X", "colours": { "nosuch": "#ffffff" } })", x, &why) && why.contains ("nosuch"));
        CHECK (! parseSkin ("not json", x, &why) && why.isNotEmpty());
    }
    auto settle = [&]
    {
        pump (120);      // the sections are made again at the next quiet moment
        m.finishAnimation();
        pump (40);
    };
    auto snap = [&] (const juce::String& page)
    {
        m.clearToasts();      // an earlier test's words at the foot are not a colour kept
        m.showPage (page);
        m.finishAnimation();
        pump (60);
        return m.createComponentSnapshot (m.getLocalBounds(), true, 0.5f);
    };
    const auto pages = m.pageNames();
    m.useTheme ("Blade");
    settle();
    CHECK (skin().name == "Blade");
    std::map<juce::String, juce::Image> before;
    for (auto& p : pages) before[p] = snap (p);
    // the tools, the browser and the helper are made now, in Blade, and are not made again
    m.openTool ("House");
    pump (80);
    auto* house = m.toolInFront();
    CHECK (house != nullptr);
    m.showBrowser (true);
    m.showHelper (true);
    pump (80);
    // every built-in one, switched to while it runs
    for (auto& [name, json] : builtInSkins())
    {
        m.useTheme (name);
        settle();
        CHECK (skin().name == name && s.settings.getValue ("themeName") == name);
        if (name == "Tracker") CHECK (readout (255, 2) == "FF");
        for (auto* p : { "Mixer", "Rack" })
        {
            m.showPage (p);
            m.finishAnimation();
            pump (40);
            shot (m, "theme6-" + name.removeCharacters (" ") + "-" + p);
        }
    }
    // one phosphor: no page, tool, browser or helper shows anything in another colour
    m.useTheme ("CRT");
    settle();
    const float hue = skin().tint.getHue();
    auto judge = [&] (const juce::String& what, const juce::Image& img)
    {
        const auto h = offHue (img, hue);
        if (h.off * 1000 > h.all) std::printf ("    %s in CRT: %d of %d pixels in other colours: %s\n", what.toRawUTF8(), h.off, h.all, worstOf (h).toRawUTF8());
        CHECK (h.off * 1000 <= h.all);      // under one in a thousand
    };
    for (auto& p : pages)
    {
        const auto img = snap (p);
        judge (p, img);
        if (offHue (img, hue).off * 1000 > img.getWidth() * img.getHeight())
        {
            juce::PNGImageFormat png;
            const auto f = outFolder.getChildFile ("theme6-crt-left-" + p.removeCharacters (" ") + ".png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            png.writeImageToStream (img, out);
        }
    }
    if (house != nullptr) judge ("House", house->createComponentSnapshot (house->getLocalBounds(), true, 0.5f));
    if (auto* b = findButton (m, "Auto")) CHECK (b->findColour (juce::TextButton::buttonOnColourId) == col::bad);
    m.showBrowser (false);
    m.showHelper (false);
    if (house != nullptr) house->setVisible (false);
    pump (60);
    // and back: every page as it was before any of them
    m.useTheme ("Blade");
    settle();
    for (auto& p : pages)
    {
        const auto now = snap (p);
        const int n = differing (before[p], now);
        if (n * 200 > before[p].getWidth() * before[p].getHeight())
        {
            std::printf ("    %s is not as it was in Blade: %d pixels\n", p.toRawUTF8(), n);
            for (auto& [img, tag] : { std::pair<juce::Image, const char*> { before[p], "before" }, { now, "after" } })
            {
                juce::PNGImageFormat png;
                const auto f = outFolder.getChildFile ("theme6-back-" + juce::String (tag) + "-" + p.removeCharacters (" ") + ".png");
                f.deleteFile();
                juce::FileOutputStream out (f);
                png.writeImageToStream (img, out);
            }
        }
        CHECK (n * 200 <= before[p].getWidth() * before[p].getHeight());      // under one in two hundred: the clock, a meter
    }
    // a theme file changed by hand shows at once; one with a mistake says so and changes nothing
    Skin own;
    CHECK (parseSkin (builtInSkins()[0].second, own));
    own.name = "Test sunset";
    own.colours["accent"] = juce::Colour (0xffff8800);
    CHECK (saveTheme (own));
    CHECK (themeNames().contains ("Test sunset"));
    m.useTheme ("Test sunset");
    settle();
    CHECK (col::green == juce::Colour (0xffff8800));
    own.colours["accent"] = juce::Colour (0xff00ff00);
    // a change is seen by the file's time, which JUCE reads to the millisecond on Windows and to the second elsewhere
#if JUCE_WINDOWS
    const int later = 30;
#else
    const int later = 1100;
#endif
    // the window looks at the file once in sixty turns of its clock: a second where the clock keeps time, more on a slow machine
    const auto taken = [&]
    {
        for (int i = 0; i < 80 && themeFile ("Test sunset").getLastModificationTime() != themeLoadedFileTime(); ++i) pump (100);
        pump (100);
    };
    juce::Thread::sleep (later);
    themeFile ("Test sunset").replaceWithText (skinToJson (own));
    taken();
    CHECK (col::green == juce::Colour (0xff00ff00));
    juce::Thread::sleep (later);
    themeFile ("Test sunset").replaceWithText (R"({ "name": "Test sunset", "knob": "spiky" })");
    taken();
    CHECK (col::green == juce::Colour (0xff00ff00) && skin().name == "Test sunset");      // as it was
    juce::Thread::sleep (later);
    themeFile ("Test sunset").replaceWithText (skinToJson (own));
    taken();
    settle();
    // the editor: what changes shows at once, Save keeps it in the theme's file
    m.showPage ("Settings");
    m.finishAnimation();
    if (auto* b = findButton (m, "Look"))
    {
        b->triggerClick();
        pump (100);
    }
    CHECK (findTitled (m, "Theme editor") != nullptr);
    if (auto* knobs = dynamic_cast<juce::ComboBox*> (findTitled (m, "Knobs")))
    {
        knobs->setSelectedItemIndex (4, juce::sendNotificationSync);
        CHECK (skin().knob == Skin::Knob::dial);
    }
    else
        CHECK (false);
    if (auto* panel = dynamic_cast<juce::Button*> (findTitled (m, "panel")))
    {
        // JUCE closes a colour picker at once while another program is in front (someone working while the tests run):
        // it is only ever held through safe pointers, and without it the colour is set as the picker would set it
        juce::Process::makeForegroundProcess();
        panel->triggerClick();
        pump (150);
        juce::Component::SafePointer<juce::CallOutBox> box;
        for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
            if (auto* c = dynamic_cast<juce::CallOutBox*> (juce::Desktop::getInstance().getComponent (i)); c != nullptr && c->isVisible()) box = c;
        juce::Component::SafePointer<juce::ColourSelector> sel;
        if (box != nullptr)
            sel = dynamic_cast<juce::ColourSelector*> (findOfType (*box, [] (juce::Component& c) { return dynamic_cast<juce::ColourSelector*> (&c) != nullptr; }));
        if (sel != nullptr)
        {
            sel->setCurrentColour (juce::Colour (0xff334455));
            pump (80);
        }
        if (col::panel != juce::Colour (0xff334455))
        {
            std::printf (" [the colour picker closed at once: Loopblade was not in front; the colour is set directly]");
            skin().colours["panel"] = juce::Colour (0xff334455);
            m.previewTheme();
        }
        CHECK (col::panel == juce::Colour (0xff334455));
        if (box != nullptr) box->dismiss();
        pump (80);
    }
    else
        CHECK (false);
    if (auto* b = findButton (m, "Save"))
    {
        b->triggerClick();
        pump (60);
    }
    settle();
    {
        Skin back;
        CHECK (parseSkin (themeFile ("Test sunset").loadFileAsString(), back));
        CHECK (back.knob == Skin::Knob::dial && back.colours["panel"] == juce::Colour (0xff334455) && back.colours["accent"] == juce::Colour (0xff00ff00));
    }
    // the theme's palette for the song's own colours, as one step to undo
    m.useTheme ("Pixel");
    settle();
    const auto was = s.doc.get().tracks.size() > 1 ? s.doc.get().tracks[1].colour : 0u;
    recolourFromPalette (s);
    CHECK (s.doc.get().tracks.size() > 1 && s.doc.get().tracks[1].colour == skin().palette[1]);
    CHECK (s.doc.get().lanes.empty() || s.doc.get().lanes[0].colour == skin().palette[0]);
    s.doc.undo();
    CHECK (s.doc.get().tracks.size() > 1 && s.doc.get().tracks[1].colour == was);
    m.useTheme ("Blade");
    settle();
    themeFile ("Test sunset").deleteFile();
    m.showPage ("Rack");
    m.finishAnimation();
}

// ---- Phase 8: a web server for one test, standing in for Claude's API or LM Studio. Each request is answered by reply,
// on the server's own thread.
struct Http
{
    int status = 0;
    std::map<juce::String, juce::String> headers;      // names in lower case
    juce::String body;
};
// reads one HTTP message (head and body) from a socket; false when the other end went
bool readHttp (juce::StreamingSocket& c, juce::String& firstLine, Http& out)
{
    std::string data;
    size_t end = std::string::npos;
    while ((end = data.find ("\r\n\r\n")) == std::string::npos)
    {
        if (c.waitUntilReady (true, 5000) != 1) return false;
        char b[4096];
        const int n = c.read (b, sizeof (b), false);
        if (n <= 0) return false;
        data.append (b, (size_t) n);
    }
    const auto head = juce::StringArray::fromLines (juce::String::fromUTF8 (data.data(), (int) end));
    firstLine = head[0];
    for (int i = 1; i < head.size(); ++i)
        out.headers[head[i].upToFirstOccurrenceOf (":", false, false).trim().toLowerCase()] = head[i].fromFirstOccurrenceOf (":", false, false).trim();
    const size_t length = (size_t) out.headers["content-length"].getIntValue();
    while (data.size() < end + 4 + length)
    {
        if (c.waitUntilReady (true, 5000) != 1) break;
        char b[4096];
        const int n = c.read (b, sizeof (b), false);
        if (n <= 0) break;
        data.append (b, (size_t) n);
    }
    out.body = juce::String::fromUTF8 (data.data() + end + 4, (int) std::min (length, data.size() - end - 4));
    return true;
}
struct MockServer
{
    juce::StreamingSocket listener;
    std::thread thread;
    std::atomic<int> calls { 0 };
    // method path, the request; answers the body to send
    std::function<juce::String (const juce::String& method, const juce::String& path, const Http&)> reply;
    bool start (int port)
    {
        if (! listener.createListener (port, "127.0.0.1")) return false;
        thread = std::thread (
            [this]
            {
                for (;;)
                {
                    std::unique_ptr<juce::StreamingSocket> c (listener.waitForNextConnection());
                    if (c == nullptr) return;
                    juce::String first;
                    Http in;
                    if (! readHttp (*c, first, in)) continue;
                    ++calls;
                    const auto words = juce::StringArray::fromTokens (first, " ", "");
                    const auto body = reply (words[0], words[1], in);
                    const juce::String out = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + juce::String ((int) body.getNumBytesAsUTF8())
                                             + "\r\nConnection: close\r\n\r\n" + body;
                    c->write (out.toRawUTF8(), (int) out.getNumBytesAsUTF8());
                }
            });
        return true;
    }
    ~MockServer()
    {
        listener.close();
        if (thread.joinable()) thread.join();
    }
};
// one HTTP request on a connection of its own; for a client on a thread other than the window's
Http httpCall (int port, const juce::String& method, const juce::String& path, const juce::String& body, const juce::String& extra = {})
{
    Http r;
    juce::StreamingSocket s;
    if (! s.connect ("127.0.0.1", port, 3000)) return r;
    const juce::String text = method + " " + path + " HTTP/1.1\r\nHost: 127.0.0.1:" + juce::String (port) + "\r\nContent-Type: application/json\r\nAccept: application/json, text/event-stream\r\n"
                              + extra + "Content-Length: " + juce::String ((int) body.getNumBytesAsUTF8()) + "\r\nConnection: close\r\n\r\n" + body;
    s.write (text.toRawUTF8(), (int) text.getNumBytesAsUTF8());
    juce::String first;
    if (readHttp (s, first, r)) r.status = juce::StringArray::fromTokens (first, " ", "")[1].getIntValue();
    return r;
}
juce::String claudeMessage (const juce::String& contentJson, const char* stop)
{
    return R"({"id":"msg_test","type":"message","role":"assistant","model":"claude-opus-5-5","content":)" + contentJson + R"(,"stop_reason":")" + stop
           + R"(","usage":{"input_tokens":10,"output_tokens":10}})";
}

// The LivePilot bridge: off for a new install; kept on for settings from before that never said either way; and as it
// was for anyone who chose.
void testLivePilotDefault()
{
    const auto base = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-livepilot-default");
    base.deleteRecursively();
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (kProgram);
    const auto with = [&] (const char* name, const juce::String& settingsXml)
    {
        const auto d = base.getChildFile (name);
        d.createDirectory();
        if (settingsXml.isNotEmpty()) d.getChildFile ("Loopblade.settings").replaceWithText (settingsXml);
        return d;
    };
    {
        Studio fresh (with ("new", {}), exe, false);
        CHECK (! fresh.livePilotWanted() && ! fresh.settings.containsKey ("livePilot"));
    }
    {
        const auto d = with ("older", R"(<?xml version="1.0" encoding="UTF-8"?><PROPERTIES><VALUE name="toured" val="1"/></PROPERTIES>)");
        {
            Studio older (d, exe, false);
            CHECK (older.livePilotWanted());
        }
        CHECK (d.getChildFile ("Loopblade.settings").loadFileAsString().contains ("name=\"livePilot\" val=\"1\""));      // written down, so it stays
    }
    {
        Studio chose (with ("chose", R"(<?xml version="1.0" encoding="UTF-8"?><PROPERTIES><VALUE name="toured" val="1"/><VALUE name="livePilot" val="0"/></PROPERTIES>)"), exe,
                      false);
        CHECK (! chose.livePilotWanted());
    }
    base.deleteRecursively();
}

// Phase 9: the sample song from Home, the performance numbers, a crash told about at the next start, and the profiling
// pass: every blade in turn while the sample song plays as a sound card would ask for it, with the frames, the audio
// blocks and the memory measured, and three more rounds to show nothing piles up.
void testPolish (MainComponent& m, Studio& s)
{
    s.newProject (Project::blank());
    m.closeOverlay();
    m.showPage ("Home");
    m.finishAnimation();
    pump (100);
    auto* tile = findButton (m, "Sample song");
    CHECK (tile != nullptr);
    if (tile == nullptr) return;
    tile->triggerClick();
    pump (300);
    CHECK (s.doc.get().title == "Sample song" && s.doc.getFile() == juce::File() && ! s.doc.isDirty());
    CHECK (m.currentPage() == "Playlist");
    CHECK (s.dataFolder.getChildFile ("Sample song").getChildFile ("Break 96 bpm.wav").getSize() > 100000);
    auto* told = overlayOf (m);
    CHECK (told != nullptr && told->getTitle().contains ("FL side") && told->getTitle().contains ("Ableton side"));
    m.finishAnimation();
    shot (m, "sample-song");
    if (auto* play = findButton (m, "Play it")) play->triggerClick();
    pump (100);
    juce::AudioBuffer<float> o (2, 256);
    float* to[] = { o.getWritePointer (0), o.getWritePointer (1) };
    for (int i = 0; i < 8; ++i) s.engine.process (nullptr, 0, to, 2, 256);
    CHECK (s.engine.isPlaying() && ! m.hasOverlay());
    CHECK (m.knownThing ("Open the sample song").isNotEmpty() && m.knownThing ("Crash reports and the log").isNotEmpty());

    // the numbers: a click on the CPU figure, and Ctrl+Shift+P
    m.showPerformance (false);
    click (m, { m.getWidth() - 100, m.getHeight() - 12 });
    CHECK (m.isPerformanceShown() && s.settings.getBoolValue ("perfShown"));
    m.keyPressed (juce::KeyPress ('p', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier, 0));
    CHECK (! m.isPerformanceShown());
    m.showPerformance (true);

    // the pass
    const auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };
    std::atomic<bool> stop { false };
    std::atomic<int> blocks { 0 };
    const int lateBefore = s.engine.getLateBlocks();
    s.engine.takeWorstLoad();
    std::thread card (
        [&]
        {
            juce::AudioBuffer<float> out (2, 256);
            double due = now();
            while (! stop)
            {
                float* w[] = { out.getWritePointer (0), out.getWritePointer (1) };
                s.engine.process (nullptr, 0, w, 2, 256);
                ++blocks;
                due += 256 / 48.0;
                while (now() < due && ! stop) juce::Thread::sleep (1);
            }
        });
    const auto mb = [] (juce::int64 b) { return (double) b / (1024.0 * 1024.0); };
    const double memStart = mb (perf::memoryOf());
    const int stallsBefore = s.perf().numbers().stalls;
    const double longestBefore = s.perf().numbers().longestStallMs;
    double slowestDraw = 0, longestWait = 0;
    juce::String slowestName, waitName;
    float worst = 0;
    for (auto& n : m.pageNames())
    {
        m.showPage (n);
        double longest = 0, last = now();
        for (const double end = now() + 900; now() < end;)
        {
            pump (10);
            longest = std::max (longest, now() - last);
            last = now();
        }
        worst = std::max (worst, s.engine.takeWorstLoad());
        const double t = now();
        for (int i = 0; i < 3; ++i) m.createComponentSnapshot (m.getLocalBounds(), true, 1.0f);
        const double drawn = (now() - t) / 3;
        std::printf ("\n      %-16s drawn in %5.1f ms, longest wait %5.1f ms", n.toRawUTF8(), drawn, longest);
        if (drawn > slowestDraw) slowestDraw = drawn, slowestName = n;
        if (longest > longestWait) longestWait = longest, waitName = n;
    }
    const auto& numbers = s.perf().numbers();
    const double fps = numbers.fps;
    const int stallsInPass = numbers.stalls - stallsBefore;
    const double memPass = mb (perf::memoryOf());
    for (int round = 0; round < 3; ++round)
    {
        s.newProject (sampleSong (s.dataFolder.getChildFile ("Sample song")));
        s.togglePlay();
        for (auto& n : m.pageNames())
        {
            m.showPage (n);
            pump (60);
        }
    }
    pump (500);
    const double memEnd = mb (perf::memoryOf());
    stop = true;
    card.join();
    s.stop();
    const int late = s.engine.getLateBlocks() - lateBefore;
    std::printf ("\n      frames %.0f a second; slowest to draw %s %.1f ms; longest wait %s %.0f ms; %d freezes over 100 ms in the pass, %d before it (longest %.0f ms), %d after\n", fps,
                 slowestName.toRawUTF8(), slowestDraw, waitName.toRawUTF8(), longestWait, stallsInPass, stallsBefore, longestBefore, numbers.stalls - stallsBefore - stallsInPass);
    std::printf ("      audio: %d blocks of 5.3 ms, %d late, slowest %.0f%% of its time\n", blocks.load(), late, worst * 100);
    std::printf ("      memory: %.0f MB at the start, %.0f MB after the pass, %.0f MB after three more rounds\n", memStart, memPass, memEnd);
    CHECK (blocks > 1000);
    CHECK (late * 200 <= blocks);      // at most one block in two hundred, with the test drawing as fast as it can
    CHECK (fps > 10);
    CHECK (memEnd - memPass < 150);      // three more rounds take no lasting memory to speak of
    shot (m, "performance");
    m.showPerformance (false);

    // a crash written down last time is told about once, at the next start, with where the report is
    const auto reports = s.dataFolder.getChildFile ("Crash reports");
    reports.createDirectory();
    const auto fake = reports.getChildFile ("Crash 2026-11-27 10-00-00.txt");
    fake.replaceWithText ("Loopblade closed because of a crash.\r\n\r\nWhat: a bad memory access (code C0000005)\r\nWhere: Some Plugin.vst3 + 0x1234   (a plug-in's own code)\r\n");
    CHECK (crash::summaryOf (fake) == "a bad memory access (code C0000005), in Some Plugin.vst3");
    m.closeOverlay();
    m.offerRecovery();
    told = overlayOf (m);
    CHECK (told != nullptr && told->getTitle().contains ("closed because of a crash last time: a bad memory access (code C0000005), in Some Plugin.vst3") &&
           told->getTitle().contains ("nothing was sent anywhere"));
    CHECK (findButton (m, "Show the report") != nullptr);
    m.closeOverlay();
    m.offerRecovery();
    CHECK (! m.hasOverlay());      // once
    fake.deleteFile();
}

// Phase 8's promise: "make a 4-bar disco bassline in A minor on a new track", typed in the Copilot, appears, plays, and goes
// with one Ctrl+Z. Claude is stood in for by a server here that answers as Claude does, with the tool calls a model would
// make: what is tested is everything on Loopblade's side of the wire. And the MCP server, permissions, Teach me, the Allow
// dialog, Low-CPU mode, a model on this computer, and the key in Credential Manager.
void testCopilot (MainComponent& m, Studio& s)
{
    s.newProject (Project::houseTemplate());
    pump (80);
    juce::AudioBuffer<float> out (2, 512);
    const auto blocks = [&] (int n)
    {
        float peak = 0;
        for (int i = 0; i < n; ++i)
        {
            s.engine.process (nullptr, 0, out.getArrayOfWritePointers(), 2, 512);
            peak = std::max (peak, out.getMagnitude (0, 512));
        }
        return peak;
    };
    const auto until = [&] (const std::function<bool()>& done, int ms = 8000)
    {
        for (int i = 0; i < ms / 10 && ! done(); ++i) pump (10);
        return done();
    };
    const auto laneNamed = [&] (const juce::String& n) -> const Lane*
    {
        for (auto& l : s.doc.get().lanes)
            if (l.name == n) return &l;
        return nullptr;
    };
    // ---- the key, in the system's own keeping (Credential Manager, the Keychain): kept, read, forgotten
    {
        const auto name = "Loopblade test secret " + juce::Uuid().toString();
        CHECK (secrets::store (name, "not a real key"));
        CHECK (secrets::read (name) == "not a real key" && secrets::has (name));
        CHECK (secrets::forget (name) && ! secrets::has (name));
    }

    // ---- the Copilot, with Claude stood in for
    MockServer claude;
    CHECK (claude.start (39581));
    std::atomic<int> rightHeaders { 0 }, sawContext { 0 }, scenario { 0 };
    claude.reply = [&] (const juce::String&, const juce::String& path, const Http& in) -> juce::String
    {
        const auto q = juce::JSON::parse (in.body);
        rightHeaders += path == "/v1/messages" && in.headers.at ("x-api-key") == "test-key" && in.headers.at ("anthropic-version") == "2026-10-21"
                        && q["model"].toString() == "claude-opus-5-5" && q["tools"].size() >= 20 && (int) q["max_tokens"] > 0;
        sawContext += q["system"].toString().contains ("Tracks (track_index: name)");
        const auto msgs = q["messages"];
        int round = 0, from = 0;
        juce::var lastResult;
        // rounds of this message: after the last thing the person typed
        for (int i = 0; i < msgs.size(); ++i)
            if (msgs[i]["role"] == "user" && msgs[i]["content"].isString()) from = i;
        for (int i = from; i < msgs.size(); ++i)
        {
            round += msgs[i]["role"] == "assistant";
            if (msgs[i]["content"].isArray())
                for (int k = 0; k < msgs[i]["content"].size(); ++k)
                    if (msgs[i]["content"][k]["type"] == "tool_result") lastResult = juce::JSON::parse (msgs[i]["content"][k]["content"].toString());
        }
        const auto tool = [] (const char* id, const char* name, const juce::String& input) { return R"({"type":"tool_use","id":")" + juce::String (id) + R"(","name":")" + name + R"(","input":)" + input + "}"; };
        if (scenario == 0)      // the bassline: a track, a clip, the notes, a line saying so
        {
            if (round == 0) return claudeMessage ("[" + juce::String (R"({"type":"text","text":"On it."},)") + tool ("t1", "create_track", R"({"name":"Disco bass","kind":"midi"})") + "]", "tool_use");
            if (round == 1) return claudeMessage ("[" + tool ("t2", "create_clip", R"({"track_index":)" + lastResult["track_index"].toString() + R"(,"start_beat":0,"length_beats":16,"name":"Disco bass"})") + "]", "tool_use");
            if (round == 2)
            {
                juce::String notes;
                const int roots[4] = { 33, 33, 29, 31 };      // A, A, F, G: A minor
                for (int bar = 0; bar < 4; ++bar)
                    for (int e = 0; e < 8; ++e)
                        notes << (notes.isEmpty() ? "" : ",") << R"({"pitch":)" << (roots[bar] + (e % 2) * 12) << R"(,"start_time":)" << (bar * 4 + e * 0.5) << R"(,"duration":0.4,"velocity":)" << (e % 2 ? 90 : 110) << "}";
                return claudeMessage ("[" + tool ("t3", "write_notes", R"({"track_index":)" + lastResult["track_index"].toString() + R"(,"clip_index":)" + lastResult["clip_index"].toString() + R"(,"notes":[)" + notes + "]}") + "]", "tool_use");
            }
            return claudeMessage (R"([{"type":"text","text":"Made a 4-bar disco bassline in A minor on the new track Disco bass."}])", "end_turn");
        }
        if (scenario == 1)      // Teach me: two changes at once, the second one refused
        {
            if (round == 0)
                return claudeMessage ("[" + tool ("a", "set_volume_pan", R"({"track_index":0,"volume":0.5})") + "," + tool ("b", "set_track", R"({"track_index":0,"name":"Renamed"})") + "]", "tool_use");
            return claudeMessage (R"([{"type":"text","text":"I turned the first track down. Now you rename it: double-click its name."}])", "end_turn");
        }
        // scenario 2: one change, the tempo, for the Allow dialog
        if (round == 0) return claudeMessage ("[" + tool ("c", "set_tempo", R"({"bpm":111})") + "]", "tool_use");
        return claudeMessage (R"([{"type":"text","text":"Done."}])", "end_turn");
    };
    s.settings.setValue ("aiBackend", 0);
    s.settings.setValue ("aiMode", 0);
    s.settings.setValue ("aiClaudeUrl", "http://127.0.0.1:39581");
    s.settings.setValue ("aiModel", "claude-opus-5-5");
    s.settings.setValue ("aiPermission", (int) AiHub::Permission::full);
    s.chat().keyOverride = "test-key";
    s.chat().cpuOverride = nullptr;
    s.chat().clear();
    m.showCopilot (true);
    pump (60);
    auto* input = dynamic_cast<juce::TextEditor*> (findTitled (m, "Copilot: ask"));
    CHECK (input != nullptr);
    const auto lanesBefore = s.doc.get().lanes.size(), tracksBefore = s.doc.get().tracks.size();
    const auto request = juce::String ("make a 4-bar disco bassline in A minor on a new track");
    if (input != nullptr)
    {
        // typed, and Enter
        input->setText (request);
        input->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
    }
    CHECK (until ([&] { return ! s.chat().isBusy() && claude.calls >= 4; }, 20000));
    pump (80);
    CHECK (rightHeaders.load() == 4 && sawContext.load() == 4);
    // it appears: a track, a four-bar clip, 32 notes, every one of them in A minor
    const auto* lane = laneNamed ("Disco bass");
    CHECK (lane != nullptr && s.doc.get().lanes.size() == lanesBefore + 1 && s.doc.get().tracks.size() == tracksBefore + 1);
    if (lane != nullptr)
    {
        CHECK (lane->clips.size() == 1 && lane->clips[0].start == 0 && lane->clips[0].length == kPpq * 16);
        int notes = 0, inKey = 0;
        if (! lane->clips.empty())
            if (const auto pat = s.doc.get().pattern (lane->clips[0].pattern))
                for (auto& [channel, list] : pat->notes)
                    for (auto& n : list)
                    {
                        ++notes;
                        inKey += nt::inScale (n.key, 9, true);
                    }
        CHECK (notes == 32 && inKey == 32);
        // it plays: alone, from the start, it sounds
        s.stop();
        blocks (2);
        const Id id = lane->id;
        s.doc.amend ([id] (Project& p) { for (auto& l : p.lanes) l.solo = l.id == id; });
        s.setSongMode (true);
        s.engine.seek (0);
        s.engine.play();
        const float peak = blocks (180);      // about two seconds
        CHECK (peak > 0.01f);
        if (! (peak > 0.01f)) std::printf ("    the bassline alone peaks at %.4f\n", peak);
        s.stop();
        blocks (2);
        s.doc.amend ([] (Project& p) { for (auto& l : p.lanes) l.solo = false; });
    }
    // the transcript: the request, the tools it used, its line
    {
        const auto& t = s.chat().transcript();
        int did = 0, ai = 0;
        for (auto& l : t)
        {
            did += l.who == AiChat::Line::Who::did;
            ai += l.who == AiChat::Line::Who::ai;
        }
        CHECK (! t.empty() && t.front().text == request && did == 3 && ai == 2);
    }
    // and it goes with one Ctrl+Z
    CHECK (s.doc.undoName() == "AI: " + request);
    m.keyPressed (juce::KeyPress ('z', juce::ModifierKeys::ctrlModifier, 0));
    pump (40);
    CHECK (laneNamed ("Disco bass") == nullptr && s.doc.get().lanes.size() == lanesBefore && s.doc.get().tracks.size() == tracksBefore);
    // the log has every change, from the Copilot
    {
        int fromCopilot = 0;
        for (auto& a : s.ai().log()) fromCopilot += a.source == "Copilot" && a.outcome == "done";
        CHECK (fromCopilot >= 3);
    }
    shot (m, "copilot");

    // ---- Teach me: one change, then it is the person's turn
    scenario = 1;
    s.settings.setValue ("aiMode", 1);
    const auto firstName = s.doc.get().lanes[0].name;
    const int was = claude.calls;
    s.chat().send ("turn the first track down and rename it");
    CHECK (until ([&] { return ! s.chat().isBusy() && claude.calls >= was + 2; }));
    CHECK (s.doc.get().lanes[0].name == firstName);      // the second change was refused
    CHECK (! s.ai().log().empty() && s.ai().log().back().outcome == "refused");
    s.settings.setValue ("aiMode", 0);

    // ---- asking first, through the dialog; and Low-CPU mode
    scenario = 2;
    s.settings.setValue ("aiPermission", (int) AiHub::Permission::ask);
    std::atomic<float> load { 0.95f };
    s.chat().cpuOverride = [&load] { return load.load(); };
    const int before = claude.calls;
    s.chat().send ("set the tempo to 111");
    pump (700);
    CHECK (claude.calls == before && s.chat().status().startsWith ("Waiting"));      // the audio is busy: nothing asked yet
    load = 0.1f;
    CHECK (until ([&] { return m.hasOverlay(); }));
    CHECK (s.doc.get().bpm != 111);
    if (auto* allow = findButton (m, "Allow"))
    {
        allow->triggerClick();
        pump (60);
    }
    else
        CHECK (false);
    CHECK (until ([&] { return ! s.chat().isBusy(); }));
    CHECK (s.doc.get().bpm == 111);
    // and saying no
    s.chat().send ("set the tempo to 111 again");
    CHECK (until ([&] { return m.hasOverlay(); }));
    if (auto* no = findButton (m, "Don't")) no->triggerClick();
    CHECK (until ([&] { return ! s.chat().isBusy(); }));
    CHECK (! s.ai().log().empty() && s.ai().log().back().outcome == "denied");
    s.chat().cpuOverride = nullptr;

    // ---- a model on this computer, as LM Studio serves one
    MockServer local;
    CHECK (local.start (39582));
    std::atomic<int> askedModel { 0 }, sawToolAnswer { 0 };
    local.reply = [&] (const juce::String& method, const juce::String& path, const Http& in) -> juce::String
    {
        if (method == "GET" && path == "/v1/models") return R"({"data":[{"id":"gemma-test","object":"model"}]})";
        const auto q = juce::JSON::parse (in.body);
        askedModel += q["model"].toString() == "gemma-test" && q["tools"].size() >= 20 && q["messages"][0]["role"] == "system";
        const auto msgs = q["messages"];
        if (msgs[msgs.size() - 1]["role"] == "tool")
        {
            ++sawToolAnswer;
            return R"({"choices":[{"message":{"role":"assistant","content":"The tempo is 100."},"finish_reason":"stop"}]})";
        }
        return R"({"choices":[{"message":{"role":"assistant","content":null,"tool_calls":[{"id":"call_1","type":"function","function":{"name":"set_tempo","arguments":"{\"bpm\":100}"}}]},"finish_reason":"tool_calls"}]})";
    };
    s.settings.setValue ("aiPermission", (int) AiHub::Permission::full);
    s.settings.setValue ("aiBackend", 1);
    s.settings.setValue ("aiLocalUrl", "http://127.0.0.1:39582/v1");
    s.settings.setValue ("aiLocalModel", "");
    s.chat().send ("tempo 100 please");
    CHECK (until ([&] { return ! s.chat().isBusy(); }));
    CHECK (s.doc.get().bpm == 100 && askedModel.load() == 2 && sawToolAnswer.load() == 1);
    // the answer's words are written a moment after the work is over: waited for, and what stands there is said if it is something else
    until ([&] { return s.chat().transcript().back().text == "The tempo is 100."; }, 3000);
    if (s.chat().transcript().back().text != "The tempo is 100.") std::printf ("\n    the last words are: %s\n", s.chat().transcript().back().text.substring (0, 160).toRawUTF8());
    CHECK (s.chat().transcript().back().text == "The tempo is 100.");
    s.settings.setValue ("aiBackend", 0);

    // ---- the MCP server, as an AI program on this computer talks to it
    s.settings.setValue ("mcpOn", true);
    s.settings.setValue ("mcpPort", 39580);
    CHECK (s.startMcp().isEmpty() && s.mcpServer() != nullptr);
    struct Seen
    {
        juce::String version, session;
        int tools = 0, notified = 0, forbidden = 0, notAllowed = 0, noMethod = 0, noTool = 0, readOk = 0, writes = 0, refused = 0;
        int trackIndex = -1;
    };
    const auto client = [] (Seen& r, bool readOnly)
    {
        const auto rpc = [] (int id, const juce::String& method, const juce::String& params) { return R"({"jsonrpc":"2.0","id":)" + juce::String (id) + R"(,"method":")" + method + R"(","params":)" + params + "}"; };
        auto h = httpCall (39580, "POST", "/mcp", rpc (1, "initialize", R"({"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"test-client","version":"1"}})"));
        r.version = juce::JSON::parse (h.body)["result"]["protocolVersion"].toString();
        r.session = h.headers["mcp-session-id"];
        const auto session = "Mcp-Session-Id: " + r.session + "\r\n";
        r.notified = httpCall (39580, "POST", "/mcp", R"({"jsonrpc":"2.0","method":"notifications/initialized"})", session).status;
        const auto list = juce::JSON::parse (httpCall (39580, "POST", "/mcp", rpc (2, "tools/list", "{}"), session).body)["result"]["tools"];
        for (int i = 0; i < list.size(); ++i) r.tools += list[i]["inputSchema"]["type"] == "object";
        const auto info = juce::JSON::parse (httpCall (39580, "POST", "/mcp", rpc (3, "tools/call", R"({"name":"get_project_info","arguments":{}})"), session).body)["result"];
        r.readOk = ! (bool) info["isError"] && info["content"][0]["text"].toString().contains ("tempo");
        const auto made = juce::JSON::parse (httpCall (39580, "POST", "/mcp", rpc (4, "tools/call", R"({"name":"create_track","arguments":{"name":"From MCP"}})"), session).body)["result"];
        if (readOnly)
            r.refused = (bool) made["isError"] && made["content"][0]["text"].toString().contains ("only look");
        else
        {
            r.trackIndex = made["structuredContent"]["track_index"];
            r.writes += ! (bool) made["isError"];
            const auto vol = juce::JSON::parse (httpCall (39580, "POST", "/mcp", rpc (5, "tools/call", R"({"name":"set_volume_pan","arguments":{"track_index":)" + juce::String (r.trackIndex) + R"(,"volume":0.5}})"), session).body)["result"];
            r.writes += ! (bool) vol["isError"];
        }
        r.noTool = juce::JSON::parse (httpCall (39580, "POST", "/mcp", rpc (6, "tools/call", R"({"name":"no_such_tool","arguments":{}})"), session).body)["error"]["code"] == juce::var (-32602);
        r.noMethod = juce::JSON::parse (httpCall (39580, "POST", "/mcp", rpc (7, "bogus/method", "{}"), session).body)["error"]["code"] == juce::var (-32601);
        r.forbidden = httpCall (39580, "POST", "/mcp", rpc (8, "ping", "{}"), "Origin: https://evil.example\r\n").status;
        r.notAllowed = httpCall (39580, "GET", "/mcp", {}, session).status;
    };
    const auto talk = [&] (Seen& r, bool readOnly)
    {
        std::atomic<bool> over { false };
        std::thread t ([&] {
            client (r, readOnly);
            over = true;
        });
        for (int i = 0; i < 1500 && ! over; ++i) pump (10);
        t.join();
    };
    const auto lanesNow = s.doc.get().lanes.size();
    Seen full;
    talk (full, false);
    CHECK (full.version == "2025-06-18" && full.session.isNotEmpty() && full.notified == 202);
    CHECK (full.tools == (int) s.ai().tools().size() && full.tools >= 20);
    CHECK (full.readOk == 1 && full.writes == 2 && full.trackIndex >= 0);
    CHECK (full.noTool == 1 && full.noMethod == 1 && full.forbidden == 403 && full.notAllowed == 405);
    // the MCP client's changes: one step to undo
    CHECK (laneNamed ("From MCP") != nullptr && s.doc.undoName().startsWith ("AI: create track"));
    s.doc.undo();
    CHECK (laneNamed ("From MCP") == nullptr && s.doc.get().lanes.size() == lanesNow);
    // read only: it may look, not change
    s.settings.setValue ("aiPermission", juce::var ((int) AiHub::Permission::readOnly));
    Seen ro;
    talk (ro, true);
    CHECK (ro.readOk == 1 && ro.refused == 1 && laneNamed ("From MCP") == nullptr);
    s.settings.setValue ("aiPermission", (int) AiHub::Permission::ask);
    s.settings.setValue ("mcpOn", juce::var (false));
    CHECK (s.startMcp().isEmpty() && s.mcpServer() == nullptr);
    m.showCopilot (false);
    s.chat().keyOverride = {};
    s.newProject (Project::houseTemplate());
    pump (40);
}

// Phase 7's promise: a MiniLab 3's pads play the channel rack, and LivePilot starts and stops the song and changes a
// track's volume. And the rest of the MiniLab (knobs to a rack's macros, faders, the encoder, Shift and the pads for
// transport on its MCU/HUI port), and OSC from another program.
void testControllers (MainComponent&, Studio& s)
{
    s.newProject (Project::houseTemplate());
    pump (80);
    juce::AudioBuffer<float> out (2, 512);
    const auto blocks = [&] (int n)
    {
        for (int i = 0; i < n; ++i) s.engine.process (nullptr, 0, out.getArrayOfWritePointers(), 2, 512);
    };
    const auto& p0 = s.doc.get();
    const Id kick = p0.channels[0].id;
    Id bassChannel = 0, chordsChannel = 0, bassTrack = 0;
    for (auto& c : p0.channels)
    {
        if (c.name == "Bass") bassChannel = c.id, bassTrack = c.track;
        if (c.name == "Chords") chordsChannel = c.id;
    }
    CHECK (bassChannel != 0 && chordsChannel != 0);
    // the MiniLab's ports know what they are
    CHECK (s.surfaces.role ("Minilab3 MIDI") == PortRole::miniLab);
    CHECK (s.surfaces.role ("Minilab3 MCU/HUI") == PortRole::mackie);
    CHECK (s.surfaces.role ("Some other keyboard") == PortRole::play);
    // its first pad plays the first channel of the rack (the kick) at its own pitch, while the chords are selected
    s.selectChannel (chordsChannel);
    pump (20);
    blocks (2);
    PlayedNote n;
    while (s.engine.nextPlayed (n)) {}
    CHECK (s.surfaces.incoming ("Minilab3 MIDI", juce::MidiMessage::noteOn (10, 36, (juce::uint8) 110)));
    blocks (2);
    int kicks = 0, others = 0;
    while (s.engine.nextPlayed (n))
        if (n.velocity > 0) (n.channel == kick && n.key == s.doc.get().channels[0].rootKey ? kicks : others)++;
    CHECK (kicks == 1 && others == 0);
    s.surfaces.incoming ("Minilab3 MIDI", juce::MidiMessage::noteOff (10, 36));
    // its keys, mod wheel and the rest still play the selected instrument
    CHECK (! s.surfaces.incoming ("Minilab3 MIDI", juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100)));
    CHECK (! s.surfaces.incoming ("Minilab3 MIDI", juce::MidiMessage::controllerEvent (1, 1, 64)));
    s.surfaces.incoming ("Minilab3 MIDI", juce::MidiMessage::noteOff (1, 60));
    blocks (2);
    // its knobs: the macros of a rack on the selected channel's track
    s.doc.edit ("Rack", [&] (Project& p) { p.track (bassTrack)->fx.push_back (p.makeDevice (DeviceKind::rack)); });
    const Id rack = s.doc.get().track (bassTrack)->fx.back().id;
    s.selectChannel (bassChannel);
    CHECK (s.surfaces.incoming ("Minilab3 MIDI", juce::MidiMessage::controllerEvent (1, kMiniLabKnobs[0], 100)));
    CHECK (s.surfaces.incoming ("Minilab3 MIDI", juce::MidiMessage::controllerEvent (1, kMiniLabKnobs[2], 30)));
    pump (60);
    CHECK_NEAR (s.doc.get().device (rack)->params[0], 100.0f / 127, 0.01);
    CHECK_NEAR (s.doc.get().device (rack)->params[2], 30.0f / 127, 0.01);
    // its second fader: the second track's volume
    CHECK (s.surfaces.incoming ("Minilab3 MIDI", juce::MidiMessage::controllerEvent (1, kMiniLabFaders[1], 64)));
    pump (60);
    CHECK_NEAR (gainToFader (s.doc.get().tracks[2].gain), 64.0f / 127, 0.01);
    // the big encoder: the next channel
    CHECK (s.surfaces.incoming ("Minilab3 MIDI", juce::MidiMessage::controllerEvent (1, kMiniLabTurn, 65)));
    pump (60);
    CHECK (s.channel == chordsChannel);
    // Shift and the pads, on its MCU/HUI port: play and stop
    CHECK (s.surfaces.incoming ("Minilab3 MCU/HUI", juce::MidiMessage::noteOn (1, 94, (juce::uint8) 127)));
    pump (60);
    blocks (2);
    CHECK (s.engine.isPlaying());
    CHECK (s.surfaces.incoming ("Minilab3 MCU/HUI", juce::MidiMessage::noteOn (1, 93, (juce::uint8) 127)));
    pump (60);
    blocks (2);
    CHECK (! s.engine.isPlaying());

    // ---- LivePilot, over the wire as it talks to Live: start, a track's volume, stop
    {
        LivePilotBridge bridge (s);
        CHECK (bridge.start (9884).isEmpty());
        std::atomic<int> right { 0 };
        std::atomic<bool> over { false };
        std::atomic<bool> playingSeen { false }, stoppedSeen { false };
        std::thread other (
            [&]
            {
                juce::StreamingSocket a;
                if (! a.connect ("127.0.0.1", 9884, 2000))
                {
                    over = true;
                    return;
                }
                juce::String back;
                const auto ask = [&] (const juce::String& type, const juce::String& params)
                {
                    const juce::String text = "{\"id\":\"" + type + "\",\"type\":\"" + type + "\",\"params\":" + params + "}\n";
                    a.write (text.toRawUTF8(), (int) text.getNumBytesAsUTF8());
                    back.clear();
                    char b[8192];
                    while (! back.containsChar (10))
                    {
                        if (a.waitUntilReady (true, 4000) != 1) return juce::var();
                        const int got = a.read (b, sizeof (b) - 1, false);
                        if (got <= 0) return juce::var();
                        back += juce::String::fromUTF8 (b, got);
                    }
                    const auto r = juce::JSON::parse (back);
                    right += (bool) r["ok"];
                    return r["result"];
                };
                ask ("start_playback", "{}");
                juce::Thread::sleep (300);
                playingSeen = (bool) ask ("get_session_info", "{}")["is_playing"];
                const auto v = ask ("set_track_volume", "{\"track_index\":1,\"volume\":0.4}");
                right += std::abs ((double) v["volume"] - 0.4) < 0.002;
                const auto info = ask ("get_track_info", "{\"track_index\":1}");
                right += std::abs ((double) info["mixer"]["volume"] - 0.4) < 0.002;      // as Live gives it
                ask ("stop_playback", "{}");
                juce::Thread::sleep (300);
                stoppedSeen = ! (bool) ask ("get_session_info", "{}")["is_playing"];
                over = true;
            });
        for (int i = 0; i < 2000 && ! over; ++i)
        {
            pump (5);
            blocks (1);
        }
        other.join();
        CHECK_EQ (right.load(), 8);
        CHECK (playingSeen.load() && stoppedSeen.load());
        bridge.stop();
    }

    // ---- OSC from another program on this computer, and its answers
    s.settings.setValue ("oscOn", true);
    s.settings.setValue ("oscPort", 39561);
    s.settings.setValue ("oscNetwork", juce::var (false));
    s.settings.setValue ("oscReplyPort", 39562);
    CHECK (s.startOsc().isEmpty() && s.osc() != nullptr && s.osc()->isListening());
    struct Answers final : juce::OSCReceiver::Listener<juce::OSCReceiver::MessageLoopCallback>
    {
        std::map<juce::String, float> last;
        void oscMessageReceived (const juce::OSCMessage& m) override
        {
            last[m.getAddressPattern().toString()] = m.size() > 0 && m[0].isFloat32() ? m[0].getFloat32() : m.size() > 0 && m[0].isInt32() ? (float) m[0].getInt32() : 0.0f;
        }
    } answers;
    juce::DatagramSocket answerSocket (false), sendSocket (false);
    CHECK (answerSocket.bindToPort (39562, "127.0.0.1") && sendSocket.bindToPort (0, "127.0.0.1"));
    juce::OSCReceiver ear;
    ear.addListener (&answers);
    CHECK (ear.connectToSocket (answerSocket));
    juce::OSCSender mouth;
    CHECK (mouth.connectToSocket (sendSocket, "127.0.0.1", 39561));
    const auto until = [&] (const std::function<bool()>& done)
    {
        for (int i = 0; i < 100 && ! done(); ++i)
        {
            pump (10);
            blocks (1);
        }
        return done();
    };
    const auto say = [&] (const char* address, auto... args) { mouth.send (juce::OSCAddressPattern (address), args...); };
    const int understoodBefore = s.osc()->understood;
    say ("/loopblade/tempo", 133.0f);
    CHECK (until ([&] { return s.doc.get().bpm == 133; }));
    say ("/loopblade/track/2/volume", 0.3f);
    CHECK (until ([&] { return std::abs (gainToFader (s.doc.get().tracks[2].gain) - 0.3f) < 0.005f; }));
    say ("/loopblade/track/1/mute", (juce::int32) 1);
    CHECK (until ([&] { return s.doc.get().tracks[1].mute; }));
    s.selectChannel (bassChannel);
    say ("/loopblade/macro/2", 0.75f);
    CHECK (until ([&] { return std::abs (s.doc.get().device (rack)->params[1] - 0.75f) < 0.005f; }));
    say ("/loopblade/play");
    CHECK (until ([&] { return s.engine.isPlaying(); }));
    CHECK (until ([&] { return answers.last.contains ("/loopblade/playing") && answers.last["/loopblade/playing"] == 1 && answers.last.contains ("/loopblade/beat"); }));
    CHECK (until ([&] { return answers.last.contains ("/loopblade/tempo") && answers.last["/loopblade/tempo"] == 133; }));
    say ("/loopblade/stop");
    CHECK (until ([&] { return ! s.engine.isPlaying(); }));
    // a gesture of Motion, and undo
    s.selectTrack (bassTrack);
    int autos = 0;
    for (auto& l : s.doc.get().lanes) autos += (int) l.clips.size();
    say ("/loopblade/motion/wobble");
    CHECK (until ([&] { int k = 0; for (auto& l : s.doc.get().lanes) k += (int) l.clips.size(); return k > autos; }));
    say ("/loopblade/undo");
    CHECK (until ([&] { int k = 0; for (auto& l : s.doc.get().lanes) k += (int) l.clips.size(); return k == autos; }));
    // what it does not understand changes nothing
    const int got = s.osc()->received;
    say ("/loopblade/track/99/volume", 0.5f);
    say ("/somewhere/else", 1.0f);
    say ("/loopblade/tempo", juce::String ("fast"));
    CHECK (until ([&] { return s.osc()->received >= got + 3; }));
    CHECK_EQ (s.osc()->understood - understoodBefore, 8);
    CHECK (s.doc.get().bpm == 133);
    // off again: nothing listens
    s.settings.setValue ("oscOn", juce::var (false));
    CHECK (s.startOsc().isEmpty() && s.osc() == nullptr);
    ear.removeListener (&answers);
    s.newProject (Project::houseTemplate());
    pump (40);
}

// Motion, from the mixer: a gesture in one click on the selected track, and one undo takes all of it back; the same from
// the strip's menu; a shape on one control that never makes it louder; a sound mutated and morphed.
void testMotion (MainComponent& m, Studio& s)
{
    s.newProject (Project::houseTemplate());
    pump (100);
    Id bass = 0;
    for (auto& t : s.doc.get().tracks)
        if (t.name == "Bass") bass = t.id;
    CHECK (bass != 0);
    s.selectTrack (bass);
    m.showPage ("Mixer");
    m.finishAnimation();
    pump (60);
    const auto autos = [&]
    {
        int n = 0;
        for (auto& l : s.doc.get().lanes)
            for (auto& c : l.clips) n += c.type == ClipType::automation;
        return n;
    };
    if (auto* tab = findButton (m, "Motion"))
    {
        tab->triggerClick();
        pump (80);
    }
    else
        CHECK (false);
    CHECK (findTitled (m, "Motion") != nullptr);
    const int before = autos();
    if (auto* wobble = dynamic_cast<juce::Button*> (findTitled (m, "Motion: Wobble")))
    {
        wobble->triggerClick();
        pump (80);
    }
    else
        CHECK (false);
    CHECK (autos() > before);
    // all it made moves something of the Bass track
    std::set<Id> mine { bass };
    for (auto& c : s.doc.get().channels)
        if (c.track == bass) mine.insert (c.inst.id);
    for (auto& d : s.doc.get().track (bass)->fx) mine.insert (d.id);
    for (auto& l : s.doc.get().lanes)
        if (l.name.startsWith ("Motion: "))
            for (auto& c : l.clips) CHECK (mine.contains (c.target.id));
    s.doc.undo();
    pump (40);
    CHECK_EQ (autos(), before);
    // from the strip's own menu
    if (auto* r = findButton (m, "Routing..."))
    {
        r->triggerClick();
        CHECK (pickMenu ({ "Motion: automation made for you", "Build" }));
        pump (60);
        CHECK (autos() > before);
        s.doc.undo();
        pump (40);
    }
    else
        CHECK (false);
    // from Find anything (Ctrl+K)
    CHECK (m.doThing ("Motion: Pump"));
    pump (40);
    CHECK (autos() > before);
    s.doc.undo();
    pump (40);
    CHECK_EQ (autos(), before);
    // a shape on one control: a pump on the fader, never above where it was set
    auto* target = dynamic_cast<juce::ComboBox*> (findTitled (m, "Motion: the control"));
    auto* shapeBox = dynamic_cast<juce::ComboBox*> (findTitled (m, "Motion: shape"));
    CHECK (target != nullptr && shapeBox != nullptr && target->getNumItems() > 5);
    if (target != nullptr && shapeBox != nullptr)
    {
        target->setSelectedId (1, juce::sendNotificationSync);      // the fader comes first
        shapeBox->setSelectedItemIndex ((int) motion::Shape::pump, juce::sendNotificationSync);
        if (auto* apply = dynamic_cast<juce::Button*> (findTitled (m, "Motion: apply the shape"))) apply->triggerClick();
        pump (80);
        const Clip* c = nullptr;
        for (auto& l : s.doc.get().lanes)
            for (auto& x : l.clips)
                if (x.type == ClipType::automation && x.target == Target { Target::Kind::trackGain, bass, 0 }) c = &x;
        CHECK (c != nullptr);
        if (c != nullptr)
        {
            float hi = 0, lo = 1;
            for (auto& q : c->points)
            {
                hi = std::max (hi, q.value);
                lo = std::min (lo, q.value);
            }
            CHECK (hi <= gainToFader (s.doc.get().track (bass)->gain) + 1e-4f && lo < hi - 0.1f);
        }
        s.doc.undo();
        pump (40);
    }
    // the Bass synth mutated, and morphed to over the span
    if (auto* mm = findButton (m, "Mutate and morph"))
    {
        mm->triggerClick();
        pump (80);
    }
    CHECK (autos() > before + 3);
    shot (m, "motion-mixer");
    s.doc.undo();
    pump (40);
    CHECK_EQ (autos(), before);
    if (auto* fx = findButton (m, "Effects"))
    {
        fx->triggerClick();
        pump (40);
    }
}

// Phase 3's promise: jam in the session (with a follow action), record the jam into the arrangement, warp a sample to the
// song's tempo. And Tab, clip envelopes, a rack in the mixer, and comping.
void testSessionFlow (MainComponent& m, Studio& s)
{
    s.newProject (Project::blank());
    Id kick = 0, keys = 0, a = 0, b = 0, chords = 0;
    s.doc.edit ("",
                [&] (Project& p)
                {
                    p.bpm = 120;
                    kick = p.addChannel (DeviceKind::drums, "Kick").id;
                    keys = p.addChannel (DeviceKind::synth, "Keys").id;
                    auto& pa = p.addPattern ("Beat A");
                    for (int i = 0; i < 4; ++i) pa.notes[kick].push_back ({ i * kPpq, kStep, 60, 0.8f });
                    a = pa.id;
                    auto& pb = p.addPattern ("Beat B");
                    for (int i = 0; i < 8; ++i) pb.notes[kick].push_back ({ i * kPpq / 2, kStep, 60, 0.8f });
                    b = pb.id;
                    auto& pc = p.addPattern ("Chords");
                    for (int k : { 60, 63, 67 }) pc.notes[keys].push_back ({ 0, kPpq * 4, k, 0.7f });
                    chords = pc.id;
                    auto ca = p.makePatternClip (a, 0), cb = p.makePatternClip (b, 0), cc = p.makePatternClip (chords, 0);
                    ca.followA = Follow::next;      // A, then B, then A again by itself
                    cb.followA = Follow::first;
                    cc.envelopes.push_back ({ { Target::Kind::channelGain, keys, 0 }, { { 0, 0.2f }, { kPpq * 4, 0.9f } } });
                    p.lanes[0].slots[0] = ca;
                    p.lanes[0].slots[1] = cb;
                    p.lanes[1].slots[0] = cc;
                });
    // ---- Tab: between the arrangement and the session
    m.showPage ("Playlist");
    m.finishAnimation();
    CHECK (m.keyPressed (juce::KeyPress (juce::KeyPress::tabKey)));
    m.finishAnimation();
    CHECK (m.currentPage() == "Session");
    m.keyPressed (juce::KeyPress (juce::KeyPress::tabKey));
    m.finishAnimation();
    CHECK (m.currentPage() == "Playlist");
    m.showPage ("Mixer");
    m.finishAnimation();
    m.keyPressed (juce::KeyPress (juce::KeyPress::tabKey));      // from elsewhere: to the last of the two
    m.finishAnimation();
    CHECK (m.currentPage() == "Playlist");
    m.keyPressed (juce::KeyPress (juce::KeyPress::tabKey));
    m.finishAnimation();
    CHECK (m.currentPage() == "Session");
    pump (50);

    // ---- the jam, recorded into the playlist
    juce::Component* grid = nullptr;
    for (auto* c : Navigator::candidates (m))
        if (c->getTitle() == "Session" && c->getProperties().contains ("nav")) grid = c;
    auto* nav = dynamic_cast<NavClient*> (grid);
    CHECK (nav != nullptr);
    if (nav == nullptr) return;
    auto* record = findButton (m, "Record to playlist");
    CHECK (record != nullptr);
    if (record == nullptr) return;
    record->triggerClick();      // a click is delivered as a message
    pump (20);
    CHECK (s.engine.isSessionRecording());
    s.engine.play();
    juce::AudioBuffer<float> out (2, 512);
    const auto blocks = [&] (int n)
    {
        for (int i = 0; i < n; ++i)
        {
            s.engine.process (nullptr, 0, out.getArrayOfWritePointers(), 2, 512);
            if (i % 32 == 0) pump (1);      // the window hears what was launched
        }
    };
    blocks (4);
    nav->navAction (NavAction::accept);      // the beats, on lane 1, scene 1
    nav->navAction (NavAction::right);
    nav->navAction (NavAction::accept);      // the chords on lane 2
    blocks (48000 * 10 / 512);      // twenty beats: launched on the next bar, then A, B by its follow action, A again
    pump (50);
    shot (m, "phase3-session");
    record->triggerClick();      // the same button stops it
    pump (50);
    CHECK (! s.engine.isSessionRecording());
    s.engine.stop();
    blocks (1);      // so that the engine says it has stopped
    const auto& lanes = s.doc.get().lanes;
    std::vector<const Clip*> beats;
    for (auto& c : lanes[0].clips) beats.push_back (&c);
    std::sort (beats.begin(), beats.end(), [] (auto* x, auto* y) { return x->start < y->start; });
    CHECK (beats.size() >= 3);
    if (beats.size() >= 3)
    {
        CHECK (beats[0]->pattern == a && beats[1]->pattern == b && beats[2]->pattern == a);
        CHECK_EQ (beats[1]->start - beats[0]->start, kPpq * 4);
        CHECK_EQ (beats[2]->start - beats[1]->start, kPpq * 4);
    }
    CHECK (std::any_of (lanes[1].clips.begin(), lanes[1].clips.end(), [&] (auto& c) { return c.pattern == chords && c.envelopes.size() == 1; }));
    m.showPage ("Playlist");
    m.finishAnimation();
    for (auto& c : lanes[1].clips) s.clip = c.id;
    pump (100);
    CHECK (findButton (m, "Envelopes (1)") != nullptr);
    shot (m, "phase3-recorded");

    // ---- a sample at 100 to the minute, warped to the song's 120
    s.newProject (Project::blank());
    s.doc.edit ("", [] (Project& p) { p.bpm = 120; });
    const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-hundred.wav");
    {
        juce::AudioBuffer<float> clicks (2, 28800 * 16);
        clicks.clear();
        for (int k = 0; k < 16; ++k)
            for (int i = 0; i < 960; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    clicks.setSample (ch, k * 28800 + i, 0.8f * std::exp (-(float) i / 150) * (float) std::sin (i * juce::MathConstants<double>::twoPi * 1000 / 48000));
        wav.deleteFile();
        std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (wav), 48000, 2, 16, {}, 0));
        w->writeFromAudioSampleBuffer (clicks, 0, clicks.getNumSamples());
    }
    m.showPage ("Playlist");
    m.finishAnimation();
    pump (50);
    juce::Component* view = nullptr;
    for (auto* c : Navigator::candidates (m))
        if (c->getTitle() == "Playlist" && c->getProperties().contains ("nav")) view = c;
    auto* files = dynamic_cast<juce::FileDragAndDropTarget*> (view);
    CHECK (files != nullptr);
    if (files == nullptr) return;
    files->filesDropped ({ wav.getFullPathName() }, 190, 144);
    pump (100);
    const Clip* dropped = nullptr;
    for (auto& l : s.doc.get().lanes)
        for (auto& c : l.clips)
            if (c.type == ClipType::audio) dropped = &c;
    CHECK (dropped != nullptr);
    if (dropped == nullptr) return;
    const Id sample = dropped->id;
    s.clip = sample;
    for (int i = 0; i < 100 && s.engine.assets.facts (wav.getFullPathName()).bpm <= 0; ++i) pump (50);
    CHECK_NEAR (s.engine.assets.facts (wav.getFullPathName()).bpm, 100.0, 1.0);
    pump (50);
    for (int i = 0; i < 150 && findButton (m, "Find tempo") == nullptr; ++i) pump (20);      // the clip's section is made at the next quiet moment
    auto* find = findButton (m, "Find tempo");
    CHECK (find != nullptr);
    if (find != nullptr) find->triggerClick();
    pump (50);
    const auto* warped = s.doc.get().clip (sample);
    CHECK (warped != nullptr && warped->audio.warp && warped->audio.markers.size() >= 2);
    if (warped == nullptr || warped->audio.markers.size() < 2) return;
    const auto& mk = warped->audio.markers;
    CHECK_NEAR ((mk.back().beat - mk.front().beat) * 60 / (mk.back().seconds - mk.front().seconds), 100.0, 1.0);
    shot (m, "phase3-warped");
    // played at 120: the clicks come every half second, on the beat
    s.engine.sync (s.doc.get());
    s.engine.seek ((double) warped->start / kPpq);
    s.engine.play();
    juce::AudioBuffer<float> heard (2, 48000 * 5);
    for (int at = 0; at < heard.getNumSamples(); at += 512)
    {
        float* w2[2] = { heard.getWritePointer (0, at), heard.getWritePointer (1, at) };
        s.engine.process (nullptr, 0, w2, 2, std::min (512, heard.getNumSamples() - at));
    }
    s.engine.stop();
    blocks (1);
    std::vector<int> hits;
    for (int i = 0; i < heard.getNumSamples(); ++i)
        if (std::abs (heard.getSample (0, i)) > 0.2f && (hits.empty() || i - hits.back() > 8000)) hits.push_back (i);
    CHECK (hits.size() >= 8);
    for (size_t i = 1; i < hits.size(); ++i) CHECK_NEAR ((double) (hits[i] - hits[i - 1]), 24000.0, 300.0);

    // ---- a rack in the mixer: a compressor beside the dry sound, and a macro on it
    Id rack = 0, comp = 0;
    s.doc.edit ("",
                [&] (Project& p)
                {
                    auto& t = p.addTrack ("Bus");
                    auto r = p.makeDevice (DeviceKind::rack);
                    r.labels.resize (16);
                    r.labels[0] = "Squash";
                    r.labels[8] = "Dry";
                    r.labels[9] = "Crushed";
                    auto c = p.makeDevice (DeviceKind::compressor);
                    c.rack = r.id;
                    c.chain = 1;
                    r.maps.push_back ({ 0, c.id, 0, 1.0f, 0.0f });
                    rack = r.id;
                    comp = c.id;
                    t.fx = { r, c };
                });
    for (auto& t : s.doc.get().tracks)
        if (t.name == "Bus") s.selectTrack (t.id);
    m.showPage ("Mixer");
    m.finishAnimation();
    pump (100);
    shot (m, "phase3-rack");
    CHECK (s.doc.get().device (comp) != nullptr && s.doc.get().device (comp)->rack == rack);

    // ---- comping: part of the second take goes onto the lane, the whole takes stay
    Id home = 0, take1 = 0, take2 = 0;
    const auto wav2 = wav.getSiblingFile ("lb-hundred-2.wav");      // each take is its own recording
    wav.copyFileTo (wav2);
    s.doc.edit ("",
                [&] (Project& p)
                {
                    auto& v = p.addLane ("Vox");
                    home = v.id;
                    auto first = s.makeAudioClip (p, wav, 0);
                    first.name = "Vox take 1";
                    first.length = kPpq * 16;
                    v.clips.push_back (first);
                    take1 = first.id;
                    auto& kept = p.addLane ("Vox takes");
                    auto second = s.makeAudioClip (p, wav2, 0);
                    second.name = "Vox take 2";
                    second.length = kPpq * 16;
                    second.mute = true;
                    kept.clips.push_back (second);
                    take2 = second.id;
                });
    CHECK (s.compTake (take2, kPpq * 4, kPpq * 8));
    const auto* vox = s.doc.get().lane (home);
    CHECK (vox != nullptr);
    if (vox != nullptr)
    {
        // the first take before and after, the second in the middle
        std::vector<const Clip*> parts;
        for (auto& c : vox->clips) parts.push_back (&c);
        std::sort (parts.begin(), parts.end(), [] (auto* x, auto* y) { return x->start < y->start; });
        CHECK_EQ ((int) parts.size(), 3);
        if (parts.size() == 3)
        {
            CHECK (parts[0]->name == "Vox take 1" && parts[0]->length == kPpq * 4);
            CHECK (parts[1]->name == "Vox take 2" && parts[1]->start == kPpq * 4 && parts[1]->length == kPpq * 4 && parts[1]->offset == kPpq * 4 && ! parts[1]->mute);
            CHECK (parts[2]->name == "Vox take 1" && parts[2]->start == kPpq * 8 && parts[2]->offset == kPpq * 8);
        }
    }
    // every whole take is still somewhere: take 2 where it was, take 1 kept whole among the takes
    int whole1 = 0, whole2 = 0;
    for (auto& l : s.doc.get().lanes)
        if (l.name.startsWith ("Vox takes"))
            for (auto& c : l.clips)
            {
                whole1 += c.name == "Vox take 1" && c.length == kPpq * 16;
                whole2 += c.name == "Vox take 2" && c.length == kPpq * 16;
            }
    CHECK (whole1 == 1 && whole2 == 1);
    (void) take1;
    s.doc.undo();
    CHECK_EQ ((int) s.doc.get().lane (home)->clips.size(), 1);
    m.showPage ("Playlist");
    m.finishAnimation();
    pump (50);
}

void testPlugins (MainComponent& m, Studio& s)
{
    const PluginEntry* entry = nullptr;
    for (auto& e : s.library.entries())
        if (e.permanent && ! e.quarantined && ! e.hidden && e.desc.name == "TRIVET") entry = &e;
    CHECK (entry != nullptr);
    if (entry == nullptr) return;
    const auto ref = entry->ref();
    // ---- a window inside Loopblade: it opens where it was, and pinned stays above everything; both kept with the song
    s.library.setSandbox (ref, Sandbox::inside);
    s.newProject (Project::houseTemplate());
    const Id fx = s.addPlugin (ref);
    pump (20);
    auto window = [] () -> PluginWindow*
    {
        for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
            if (auto* w = dynamic_cast<PluginWindow*> (juce::TopLevelWindow::getTopLevelWindow (i))) return w;
        return nullptr;
    };
    s.openEditor (fx);
    pump (20);
    auto* w = window();
    CHECK (w != nullptr);
    if (w == nullptr) return;
    const auto undoBefore = s.doc.undoNames().size();
    w->setTopLeftPosition (123, 145);
    pump (5);
    CHECK (s.editorPlace (fx).placed && s.editorPlace (fx).x == 123 && s.editorPlace (fx).y == 145);
    CHECK_EQ (s.doc.undoNames().size(), undoBefore);      // moving a window is not an edit to undo
    juce::Button* pin = nullptr;
    for (auto* c : w->getContentComponent()->getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == "Pin") pin = b;
    CHECK (pin != nullptr && pin->isVisible());
    if (pin != nullptr)
    {
        pin->triggerClick();
        pump (5);
        CHECK (w->isAlwaysOnTop() && s.editorPlace (fx).pinned);
    }
    shot (*w, "plugin-pinned");
    s.closeEditor (fx);
    pump (5);
    // through a file and back
    const auto text = toText (s.doc.get());
    auto back = fromText (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()));
    CHECK (back.ok && back.project.editors.count (fx) == 1 && back.project.editors[fx].pinned && back.project.editors[fx].x == 123);
    s.newProject (back.project);
    pump (20);
    s.openEditor (fx);
    pump (20);
    for (int i = 0; i < 100 && window() == nullptr; ++i) pump (20);      // a slow machine takes longer to put it up
    w = window();
    // A window is kept wholly on its screen. On a small screen a large plug-in does not fit where the song says, and is
    // then as near as it can be: that is said, with the sizes, and only a window that would have fitted is judged.
    bool fits = true;
    if (w != nullptr)
    {
        const auto area = juce::Desktop::getInstance().getDisplays().getDisplayForRect (w->getScreenBounds())->userArea;
        fits = area.contains (w->getScreenBounds().withPosition (123, 145));
        if (w->getScreenPosition() != juce::Point<int> (123, 145) || ! w->isAlwaysOnTop())
            std::printf ("\n    the window came back at %d,%d, on top %d; it is %d by %d on a screen with %d,%d %d by %d free\n", w->getScreenPosition().x,
                         w->getScreenPosition().y, w->isAlwaysOnTop() ? 1 : 0, w->getWidth(), w->getHeight(), area.getX(), area.getY(), area.getWidth(), area.getHeight());
    }
    CHECK (w != nullptr && (! fits || w->getScreenPosition() == juce::Point<int> (123, 145)) && w->isAlwaysOnTop());
    s.closeEditor (fx);
    s.library.setSandbox (ref, Sandbox::usual);
    pump (5);

    // ---- the Arsenal: tags of your own, and plug-ins hidden by you
    s.library.setTags (ref, { "warm", "for mixing", " warm ", "" });
    CHECK (s.library.find (ref)->tags.size() == 2 && s.library.allTags().contains ("for mixing"));
    m.showPage ("Arsenal");
    m.finishAnimation();
    pump (30);
    CHECK (findButton (m, "Tags") != nullptr && findButton (m, "Hidden") != nullptr);
    if (auto* box = dynamic_cast<juce::TextEditor*> (findTitled (m, "Search plug-ins")))
    {
        box->setText ("warm", true);      // tags are found by searching too
        pump (20);
        shot (m, "arsenal-tag-search");
        box->setText ({}, true);
    }
    s.library.setHiddenByUser (ref, true);
    pump (10);
    if (auto* b = findButton (m, "Hidden")) b->triggerClick();
    pump (20);
    shot (m, "arsenal-hidden");
    if (auto* b = findButton (m, "All")) b->triggerClick();
    s.library.setHiddenByUser (ref, false);
    s.library.setTags (ref, {});
    pump (10);

    // ---- CPU: each device's share, and a track's
    s.newProject (Project::houseTemplate());
    {
        juce::AudioBuffer<float> o (2, 480);
        float* to[] = { o.getWritePointer (0), o.getWritePointer (1) };
        const float* none[] = { nullptr };
        s.engine.play();
        for (int i = 0; i < 300; ++i) s.engine.process (none, 0, to, 2, 480);
        s.stop();
    }
    float tracks = 0, any = 0;
    for (auto& t : s.doc.get().tracks) tracks += s.trackLoad (t.id);
    for (auto& c : s.doc.get().channels) any = std::max (any, s.deviceLoad (c.inst.id));
    std::printf ("[CPU: tracks together %.2f%%, busiest instrument %.2f%%] ", tracks * 100, any * 100);
    CHECK (any > 0 && tracks > 0 && tracks < 5);
    m.showPage ("Mixer");
    m.finishAnimation();
    pump (40);
    shot (m, "mixer-cpu");
}

void testBladeLoop (MainComponent& m, Studio& s)
{
    s.settings.setValue ("allBlades", true);
    m.showPage ("Home");
    m.finishAnimation();
    m.resized();
    pump (20);
    auto* home = m.getChildComponent (0);
    for (int i = 0; i < m.getNumChildComponents(); ++i)
        if (m.getChildComponent (i)->isVisible() && m.getChildComponent (i)->getName() == "Home") home = m.getChildComponent (i);
    const int wideBefore = home != nullptr ? home->getWidth() : 0;
    s.settings.setValue ("allBlades", juce::var (false));
    m.resized();
    pump (20);
    CHECK (m.compactBlades());
    const auto names = m.pageNames();
    const int n = names.size();
    CHECK (n > 3);
    const int at = names.indexOf ("Home");
    const auto next = names[(at + 1) % n], after = names[(at + 2) % n], third = names[(at + 3) % n];
    CHECK (! m.bladeOf (next).isEmpty() && ! m.bladeOf (after).isEmpty() && m.bladeOf (third).isEmpty());
    CHECK (m.bladeOf (next).getX() < m.bladeOf (after).getX() && m.bladeOf (after).getRight() > m.getWidth() - 10);
    std::printf ("[room %d -> %d px] ", wideBefore, home != nullptr ? home->getWidth() : 0);
    CHECK (home != nullptr && home->getWidth() > wideBefore + 200);
    shot (m, "blades-two");
    // the solid one opens; the wheel turns them on; at the end it comes round to the start
    click (m, m.bladeOf (next).getCentre());
    m.finishAnimation();
    pump (10);
    CHECK_EQ (m.currentPage(), next);
    m.mouseWheelMove (mouse (m, m.bladeOf (after).getCentre(), m.bladeOf (after).getCentre(), {}), juce::MouseWheelDetails { 0, -1, false, false, false });
    m.finishAnimation();
    pump (10);
    CHECK_EQ (m.currentPage(), after);
    m.showPage (names[n - 1]);
    m.finishAnimation();
    pump (10);
    CHECK (! m.bladeOf (names[0]).isEmpty() && ! m.bladeOf (names[1]).isEmpty());
    shot (m, "blades-loop");
    // half way through a turn: the cover is up and the blades are on their way
    m.showPage (names[0]);
    // a turn takes a quarter of a second; looked at as soon as it is under way, however long this machine's sleeps run
    for (int i = 0; i < 20 && m.slideCover().progress() <= 0.1f; ++i)
    {
        juce::Thread::sleep (8);
        m.slideCover().advance();
    }
    CHECK (m.slideCover().isVisible() && m.slideCover().progress() > 0.1f && m.slideCover().progress() < 1);
    shot (m, "blades-turning");
    m.finishAnimation();
    s.settings.setValue ("allBlades", true);
    m.showPage ("Home");
    m.finishAnimation();
    m.resized();
    pump (20);
}
void testSpeed (MainComponent& m, Studio& s)
{
    s.newProject (Project::houseTemplate());
    m.setSize (1920, 1000);
    for (auto& n : m.pageNames())
    {
        m.showPage (n);
        m.finishAnimation();
        pump (30);
        const double t = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 8; ++i) m.createComponentSnapshot (m.getLocalBounds(), true, 1.0f);
        const double ms = (juce::Time::getMillisecondCounterHiRes() - t) / 8;
        std::printf ("[%s %.1f ms] ", n.toRawUTF8(), ms);
        CHECK (ms < 120);
    }
    m.setSize (1440, 860);
}

// Moving between sections: sharp, smooth, and the name for a second.
void testSlides (MainComponent& m, Studio& s)
{
    s.newProject (Project::houseTemplate());
    for (auto size : { juce::Point<int> (1440, 860), juce::Point<int> (1920, 1000), juce::Point<int> (1000, 640) })
    {
        m.setSize (size.x, size.y);
        double slowest = 0, pictures = 0;
        const auto names = m.pageNames();
        for (int k = 0; k < names.size() * 2; ++k)
        {
            const auto to = k < names.size() ? names[(k + 1) % names.size()] : names[(names.size() * 2 - 1 - k)];
            m.showPage (names[k % names.size()]);
            m.finishAnimation();
            if (to == m.currentPage()) continue;
            double t = juce::Time::getMillisecondCounterHiRes();
            m.showPage (to);
            pictures = std::max (pictures, juce::Time::getMillisecondCounterHiRes() - t);
            CHECK (m.currentPage() == to && m.slideNameShown().getShown() == to);
            if (m.isShowing()) CHECK (m.slideCover().isVisible() && m.slideCover().isOpaque());
            int pagesShown = 0;
            for (auto* c : m.getChildren()) pagesShown += c->isVisible() && dynamic_cast<Page*> (c) != nullptr;
            CHECK_EQ (pagesShown, 1);      // never two over each other
            t = juce::Time::getMillisecondCounterHiRes();
            if (m.slideCover().isVisible())
            {
                juce::Image frame (juce::Image::RGB, m.slideCover().getWidth(), m.slideCover().getHeight(), false);
                juce::Graphics g (frame);
                m.slideCover().paint (g);
            }
            slowest = std::max (slowest, juce::Time::getMillisecondCounterHiRes() - t);
        }
        std::printf ("[%dx%d: pictures %.0f ms, a frame %.1f ms] ", size.x, size.y, pictures, slowest);
        // a blade comes at once: about 20 ms here, more on a slower computer; printed, not judged, on one said to be slow
        if (juce::SystemStats::getEnvironmentVariable ("LB_SLOW_MACHINE", {}).isEmpty()) CHECK (pictures < 90);
    }
    m.setSize (1440, 860);
    m.showPage ("Rack");
    m.finishAnimation();
    m.showPage ("Playlist");
    pump (70);
    if (m.slideCover().isVisible()) CHECK (m.slideCover().progress() > 0);
    shot (m, "slide-moving");
    pump (500);
    CHECK (! m.slideCover().isVisible());
    CHECK (m.slideNameShown().getShown() == "Playlist");
    shot (m, "slide-name");
    // at rest the picture is the page itself, to the pixel, but for the name
    pump (700);
    CHECK (m.slideNameShown().getShown().isEmpty());
    // pressed again and again, faster than it moves
    for (int i = 0; i < 20; ++i)
    {
        m.padButton (PadButton::rightShoulder, true, i > 0);
        pump (15);
    }
    CHECK (m.slideNameShown().getShown() == m.currentPage());
    pump (1300);
    CHECK (! m.slideCover().isVisible() && m.slideNameShown().getShown().isEmpty());
    const bool was = theme().reduceMotion;
    theme().reduceMotion = true;
    const juce::String to = m.currentPage() == "Mixer" ? "Rack" : "Mixer";      // a blade it is not on
    m.showPage (to);
    CHECK (! m.slideCover().isVisible() && m.slideNameShown().getShown() == to);
    theme().reduceMotion = was;
    m.finishAnimation();
}

// What plays in one section goes on as it was, whatever section is looked at.
void testSectionsApart (MainComponent& m, Studio& s)
{
    for (Id a : std::set<Id> (s.armedLanes())) s.armLane (a);
    const auto names = m.pageNames();
    const auto play = [&] (bool song, bool switching, std::vector<float>& out)
    {
        s.engine.stop();
        juce::AudioBuffer<float> b (2, 512);
        s.newProject (Project::houseTemplate());
        pump (60);
        for (int i = 0; i < 4; ++i) s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
        s.setSongMode (song);
        s.setRecording (false);
        m.showPage ("Home");
        m.finishAnimation();
        pump (30);
        s.setCountIn (0);
        s.engine.seek (0);
        const auto revision = s.doc.getRevision();
        s.togglePlay();
        out.clear();
        for (int k = 0; k < names.size() * 24; ++k)
        {
            if (switching && k % 6 == 5)
            {
                // every section after every other, in an order that jumps about
                m.showPage (names[(k / 6 * 5 + k / 60) % names.size()]);
                pump (2);
            }
            s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
            for (int c = 0; c < 2; ++c) out.insert (out.end(), b.getReadPointer (c), b.getReadPointer (c) + 512);
        }
        CHECK (s.engine.isPlaying());
        CHECK (s.isSongMode() == song);
        CHECK_EQ (s.doc.getRevision(), revision);      // only looking changes nothing
        CHECK (s.armedLanes().empty());
        m.finishAnimation();
        s.stop();
        for (int i = 0; i < 4; ++i) s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
        pump (40);
    };
    for (bool song : { true, false })
    {
        std::vector<float> still, moved;
        play (song, false, still);      // the first time warms up what is left from before
        play (song, false, still);
        play (song, true, moved);
        float loud = 0, off = 0;
        for (size_t i = 0; i < std::min (still.size(), moved.size()); ++i)
        {
            loud = std::max (loud, std::abs (still[i]));
            off = std::max (off, std::abs (still[i] - moved[i]));
        }
        std::printf ("[%s: peak %.2f, differs by %.6f] ", song ? "song" : "pattern", loud, off);
        CHECK (loud > 0.05f);
        CHECK (off == 0);
    }
    // ---- in real time, on a thread of its own, while sections fly past: no block late, no jump in the beat
    {
        s.newProject (Project::houseTemplate());
        pump (60);
        s.setSongMode (true);
        std::atomic<bool> quit { false };
        std::atomic<int> blocks { 0 }, stopped { 0 }, jumps { 0 };
        std::atomic<double> worst { 0 };
        s.engine.seek (0);
        s.engine.play (0);
        std::thread audio (
            [&]
            {
                juce::AudioBuffer<float> out (2, 480);
                double beat = -1, due = juce::Time::getMillisecondCounterHiRes();
                while (! quit)
                {
                    const double t = juce::Time::getMillisecondCounterHiRes();
                    s.engine.process (nullptr, 0, out.getArrayOfWritePointers(), 2, 480);
                    worst = std::max (worst.load(), juce::Time::getMillisecondCounterHiRes() - t);
                    if (! s.engine.isPlaying()) ++stopped;
                    const double now = s.engine.getBeat();
                    if (beat >= 0 && std::abs (now - beat - 480 * s.engine.getBpm() / (60 * s.engine.getRate())) > 1e-6) ++jumps;
                    beat = now;
                    ++blocks;
                    due += 10;
                    while (! quit && juce::Time::getMillisecondCounterHiRes() < due) juce::Thread::sleep (1);
                }
            });
        for (int k = 0; k < 80; ++k)
        {
            m.showPage (names[(k * 5 + k / 14) % names.size()]);
            pump (k % 3 == 0 ? 20 : 70);
        }
        quit = true;
        audio.join();
        std::printf ("[%d blocks of 10 ms, the slowest %.2f ms] ", blocks.load(), worst.load());
        CHECK_EQ (stopped.load(), 0);
        CHECK_EQ (jumps.load(), 0);
        CHECK (worst.load() < 10);
        m.finishAnimation();
        s.stop();
    }
    juce::AudioBuffer<float> b (2, 512);
    const auto run = [&] (int blocks)
    {
        float peak = 0;
        for (int i = 0; i < blocks; ++i)
        {
            s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
            peak = std::max (peak, b.getMagnitude (0, 512));
        }
        pump (20);
        return peak;
    };
    const auto press = [&] (const char* page, const char* button)
    {
        m.showPage (page);
        m.finishAnimation();
        pump (40);
        auto* x = findButton (m, button);
        CHECK (x != nullptr);
        if (x != nullptr) x->triggerClick();
        pump (60);
    };
    // ---- the two generators
    s.newProject (Project::blank());
    run (4);
    press ("Dubstep", "Play it");
    run (20);
    CHECK (s.engine.isPlaying() && s.selectedPattern() && s.selectedPattern()->name == "Dubstep idea");
    const Id dub = s.pattern;
    const auto dubNotes = s.selectedPattern()->notes;
    press ("House", "New idea");      // looking for another idea does not touch what plays
    run (10);
    CHECK (s.engine.isPlaying() && s.pattern == dub);
    press ("House", "Play it");      // this does: it plays instead, and neither has changed the other
    run (10);
    CHECK (s.engine.isPlaying() && s.selectedPattern() && s.selectedPattern()->name == "House idea");
    CHECK (s.doc.get().pattern (dub) && s.doc.get().pattern (dub)->notes == dubNotes);
    const Id house = s.pattern;
    const auto houseNotes = s.selectedPattern()->notes;
    press ("Dubstep", "New idea");
    run (10);
    CHECK (s.engine.isPlaying() && s.pattern == house);      // still the house idea
    CHECK (s.doc.get().pattern (house)->notes == houseNotes);
    press ("House", "Stop");
    run (10);
    CHECK (! s.engine.isPlaying());
    // ---- a chord that was clicked does not ring on when another section is shown
    for (int i = 0; i < 400; ++i) run (1);
    juce::Component* houseHere = m.toolInFront() != nullptr ? static_cast<juce::Component*> (m.toolInFront()) : &m;      // the House plug-in's window
    for (auto* c : Navigator::candidates (*houseHere))
        if (auto* x = dynamic_cast<juce::Button*> (c); x != nullptr && x->getTooltip().startsWith ("Click to hear and keep"))
        {
            x->triggerClick();
            break;
        }
    pump (60);
    const float chord = run (6);
    m.showPage ("Mixer");
    m.finishAnimation();
    pump (900);
    for (int i = 0; i < 30; ++i) run (20);
    const float after = run (20);
    std::printf ("[chord %.3f, later %.6f] ", chord, after);
    CHECK (chord > 0.001f && after < 0.001f);
    // ---- another song with the same numbers is not written into
    m.showPage ("Home");
    s.newProject (Project::houseTemplate());
    run (4);
    pump (60);
    const auto text = [&] { return s.doc.get().patterns.size() * 1000 + s.doc.get().channels.size(); };
    const auto before = text();
    const auto first = s.doc.get().patterns.front()->notes;
    press ("Dubstep", "New idea");
    press ("House", "New idea");
    CHECK_EQ (text(), before);
    press ("Dubstep", "To the rack");
    CHECK (s.doc.get().patterns.front()->notes == first);
    CHECK_EQ (s.doc.get().patterns.size() * 1000, before / 1000 * 1000 + 1000);
    // ---- recording goes on while other sections are looked at, and nothing is lost
    s.newProject (Project::blank());
    run (4);
    pump (40);
    const Id lane = s.addInstrumentLane (Studio::Instrument::lead);
    for (Id a : std::set<Id> (s.armedLanes())) s.armLane (a);
    s.armLane (lane);
    s.doc.edit ("", [lane] (Project& q) { q.lane (lane)->monitor = 1; });
    pump (60);
    s.setCountIn (1);
    m.showPage ("Vocals");
    m.finishAnimation();
    CHECK (s.recordSection (kPpq * 8, kPpq * 16).isEmpty());
    std::vector<float> in (512, 0.2f), l (512), r (512);
    for (int k = 0; k < 900 && s.section().on; ++k)
    {
        const float* i1[1] = { in.data() };
        float* o[2] = { l.data(), r.data() };
        s.engine.process (i1, 1, o, 2, 512);
        if (k % 9 == 4) m.showPage (names[(k / 9) % names.size()]);
        if (k % 40 == 20 && k < 400)
        {
            // the generators do not break into it either
            m.showPage (k % 80 == 20 ? "Dubstep" : "House");
            if (auto* x = findButton (m, "Play it")) x->triggerClick();
        }
        pump (2);
    }
    run (2);
    pump (60);
    const Clip* took = nullptr;
    for (auto& c : s.doc.get().lane (lane)->clips)
        if (Studio::isTake (c)) took = &c;
    CHECK (took != nullptr && ! s.isRecording());
    if (took != nullptr)
    {
        CHECK_EQ (took->start, (Tick) (kPpq * 7));      // and the beat before
        CHECK_EQ (took->length, (Tick) (kPpq * 9));
        const auto a = s.engine.assets.loadNow (took->audio.file, true);
        CHECK (a != nullptr);
        if (a)
        {
            int holes = 0;
            for (int i = 100; i < a->length() - 100; ++i) holes += std::abs (a->get (0, i) - 0.2f) > 0.001f;
            CHECK_EQ (holes, 0);
        }
    }
    // ---- the singer's balance stays in Vocals
    m.showPage ("Vocals");
    m.finishAnimation();
    pump (150);
    CHECK (s.engine.booth.room > 0.01f);
    m.showPage ("Mixer");
    m.finishAnimation();
    pump (150);
    CHECK (s.engine.booth.music == 1 && s.engine.booth.me == 1 && s.engine.booth.room == 0);
    // ---- a launched clip goes on under every section
    for (Id a : std::set<Id> (s.armedLanes())) s.armLane (a);
    s.newProject (Project::houseTemplate());
    run (4);
    s.launchScene (0);
    run (20);
    std::vector<Id> launched;
    for (auto& ln : s.doc.get().lanes)
        if (auto* rt = s.engine.builder.lane (ln.id); rt != nullptr && rt->uiPlaying != 0) launched.push_back (rt->uiPlaying);
    for (auto& n : names)
    {
        m.showPage (n);
        pump (10);
        run (8);
    }
    std::vector<Id> still;
    for (auto& ln : s.doc.get().lanes)
        if (auto* rt = s.engine.builder.lane (ln.id); rt != nullptr && rt->uiPlaying != 0) still.push_back (rt->uiPlaying);
    CHECK (launched == still);
    m.finishAnimation();
    s.stop();
    run (4);
    s.newProject (Project::houseTemplate());
    pump (50);
}

// Freezing and bouncing through the window; dragging onto every section.
void testFreezeAndDrops (MainComponent& m, Studio& s)
{
    const auto settle = [&]
    {
        for (int i = 0; i < 1500 && (s.isExporting() || m.hasOverlay()); ++i) pump (10);
        pump (60);
    };
    s.newProject (Project::houseTemplate());
    m.showPage ("Mixer");
    m.finishAnimation();
    pump (80);
    {
        // stopped, and the engine has said so: with no audio thread here, it says so only when it next runs
        s.stop();
        juce::AudioBuffer<float> out (2, 512);
        for (int i = 0; i < 2; ++i) s.engine.process (nullptr, 0, out.getArrayOfWritePointers(), 2, 512);
    }
    Id track = 0;
    for (auto& c : s.doc.get().channels)
        if (c.name == "Bass") track = c.track;
    CHECK (track > 1);
    const auto revision = s.doc.getRevision();
    freezeTrack (s, m, track);
    CHECK (s.isExporting() && m.hasOverlay());
    s.togglePlay();      // not while it renders
    CHECK (! s.engine.isPlaying());
    shot (m, "freezing");
    settle();
    CHECK (s.doc.get().track (track)->frozen.on() && juce::File (s.doc.get().track (track)->frozen.file).existsAsFile());
    CHECK (s.doc.getRevision() != revision);
    s.selectTrack (track);
    pump (80);
    shot (m, "frozen");
    juce::AudioBuffer<float> b (2, 512);
    const auto level = [&]
    {
        s.engine.seek (40);
        s.setSongMode (true);
        s.engine.play (0);
        float peak = 0;
        for (int i = 0; i < 200; ++i)
        {
            s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
            if (auto* rt = s.engine.builder.track (track)) peak = std::max (peak, rt->peakL.exchange (0));
        }
        s.stop();
        for (int i = 0; i < 4; ++i) s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
        pump (20);
        return peak;
    };
    float frozen = level();
    // The frozen sound is read from its file in the background, so a busy machine first plays nothing, then a part of
    // it: it is all there when two goes in a row are as loud as each other.
    float before = -1;
    for (int i = 0; i < 30 && (frozen <= 0.01f || std::abs (frozen - before) > 0.02f * frozen); ++i)
    {
        before = frozen;
        pump (100);
        frozen = level();
    }
    s.doc.undo();
    pump (40);
    CHECK (! s.doc.get().track (track)->frozen.on());
    const float live = level();
    std::printf ("[frozen %.3f live %.3f] ", frozen, live);
    CHECK (frozen > 0.01f && std::abs (frozen - live) < 0.15f * live);
    s.doc.redo();
    pump (40);
    flattenTrack (s, track);
    pump (40);
    CHECK (s.doc.get().track (track)->fx.empty() && ! s.doc.get().track (track)->frozen.on());
    CHECK (std::none_of (s.doc.get().channels.begin(), s.doc.get().channels.end(), [&] (auto& c) { return c.track == track; }));
    CHECK (std::abs (level() - live) < 0.15f * live);
    s.doc.undo();
    unfreezeTrack (s, track);
    pump (40);
    bounceTrack (s, m, track);
    settle();
    CHECK (s.doc.get().track (track)->mute && s.doc.get().tracks.back().name.endsWith ("bounced"));
    s.doc.undo();
    Id clip = 0;
    for (auto& l : s.doc.get().lanes)
        for (auto& c : l.clips)
            if (c.type == ClipType::pattern) clip = c.id;
    const auto lanes = s.doc.get().lanes.size();
    bounceClip (s, m, clip, false);
    settle();
    CHECK (s.doc.get().lanes.size() == lanes + 1 && s.doc.get().clip (clip)->mute);
    const auto channels = s.doc.get().channels.size();
    bouncePattern (s, m, s.pattern, 0, true);
    settle();
    CHECK (s.doc.get().channels.size() == channels + 1 && s.doc.get().channels.back().inst.kind == DeviceKind::sampler);
    const auto sound = s.doc.get().channels.back().inst.sample;
    CHECK (isSoundFile (sound) && juce::File (sound).existsAsFile());
    // cancelled: nothing has changed
    const auto r2 = s.doc.getRevision();
    freezeTrack (s, m, track);
    if (auto* x = findButton (m, "Cancel")) x->triggerClick();
    settle();
    CHECK (! s.isExporting() && (! s.doc.get().track (track)->frozen.on() || s.doc.getRevision() != r2));
    // ---- dragging: every kind onto every section, and the song always holds together
    Id pattern = s.doc.get().patterns.front()->id;
    juce::String audioClip;
    for (auto& l : s.doc.get().lanes)
        for (auto& c : l.clips)
            if (c.type == ClipType::audio) audioClip = juce::String (c.id);
    CHECK (audioClip.isNotEmpty());
    const juce::StringArray things { "file:" + sound,     "pattern:" + juce::String (pattern),
                                     "clip:" + audioClip, "clip:" + juce::String (clip),
                                     "plugin:growl",      "plugin:reverb",
                                     "clip:99999",        "file:nonsense",
                                     "plugin:",           "pattern:-1" };
    for (auto& page : m.pageNames())
        for (auto& t : things)
        {
            m.showPage (page);
            m.finishAnimation();
            const juce::DragAndDropTarget::SourceDetails d (t, &m, m.getLocalBounds().getCentre());
            CHECK (m.isInterestedInDragSource (d));
            m.itemDropped (d);
            pump (4);
            auto p = s.doc.get();
            CHECK (validate (p).isEmpty());
        }
    s.newProject (Project::houseTemplate());
    pump (60);
    // where it lands
    const auto find = [&] (const juce::String& title) -> juce::DragAndDropTarget*
    {
        for (auto* c : Navigator::candidates (m))
            if (c->getTitle() == title)
                if (auto* x = dynamic_cast<juce::DragAndDropTarget*> (c)) return x;
        return nullptr;
    };
    m.showPage ("Playlist");
    m.finishAnimation();
    pump (40);
    auto* list = find ("Playlist");
    CHECK (list != nullptr);
    if (list != nullptr)
    {
        const auto n = s.doc.get().lanes[0].clips.size();
        const juce::DragAndDropTarget::SourceDetails d ("file:" + sound, &m, { 190, 130 });
        CHECK (list->isInterestedInDragSource (d));
        list->itemDropped (d);
        CHECK_EQ (s.doc.get().lanes[0].clips.size(), n + 1);
        const auto was = s.doc.get().lanes.size();
        list->itemDropped ({ "file:" + sound, &m, juce::Point<int> (190, 600) });      // under the lanes: one of its own
        CHECK (s.doc.get().lanes.size() == was + 1 && s.doc.get().lanes.back().clips.size() == 1);
    }
    m.showPage ("Session");
    m.finishAnimation();
    pump (40);
    if (auto* grid = find ("Session"))
    {
        grid->itemDropped ({ "file:" + sound, &m, juce::Point<int> (20, 60) });
        CHECK (s.doc.get().lanes[0].slots[0] && s.doc.get().lanes[0].slots[0]->type == ClipType::audio);
    }
    else
        CHECK (! "the session takes drops");
    m.showPage ("Rack");
    m.finishAnimation();
    pump (40);
    if (auto* rack = find ("Channel rack"))
    {
        const auto n = s.doc.get().channels.size();
        rack->itemDropped ({ "file:" + sound, &m, juce::Point<int> (60, 10) });      // on the first row's name
        CHECK (s.doc.get().channels.size() == n && s.doc.get().channels[0].inst.kind == DeviceKind::sampler && s.doc.get().channels[0].inst.sample == sound);
        rack->itemDropped ({ "file:" + sound, &m, juce::Point<int> (700, 10) });
        CHECK_EQ (s.doc.get().channels.size(), n + 1);
        rack->itemDropped ({ "plugin:growl", &m, juce::Point<int> (700, 10) });
        CHECK (s.doc.get().channels.back().inst.kind == DeviceKind::growl);
    }
    else
        CHECK (! "the rack takes drops");
    m.showPage ("Mixer");
    m.finishAnimation();
    pump (60);
    juce::DragAndDropTarget* strip = nullptr;
    std::function<void (juce::Component&)> look = [&] (juce::Component& c)
    {
        for (auto* k : c.getChildren())
        {
            if (auto* t = dynamic_cast<juce::DragAndDropTarget*> (k); t != nullptr && strip == nullptr && k->isShowing() && k->getWidth() < 140) strip = t;
            look (*k);
        }
    };
    look (m);
    CHECK (strip != nullptr);
    if (strip != nullptr)
    {
        size_t fx = 0, after = 0;
        for (auto& t : s.doc.get().tracks) fx += t.fx.size();
        const auto n = s.doc.get().lanes.size();
        strip->itemDropped ({ "plugin:chorus", &m, juce::Point<int> (5, 5) });
        strip->itemDropped ({ "file:" + sound, &m, juce::Point<int> (5, 5) });
        for (auto& t : s.doc.get().tracks) after += t.fx.size();
        CHECK (after == fx + 1 && s.doc.get().lanes.size() == n + 1);
    }
    // held over a blade: that section opens
    const auto blade = m.bladeOf ("Vocals").getCentre();
    m.itemDragMove ({ "file:" + sound, &m, blade });
    pump (600);
    CHECK (m.currentPage() == "Vocals");
    m.itemDragExit ({ "file:" + sound, &m, blade });
    const auto home = m.bladeOf ("Home").getCentre();
    m.itemDragMove ({ "file:" + sound, &m, home });
    pump (100);
    m.itemDragExit ({ "file:" + sound, &m, home });
    pump (500);
    CHECK (m.currentPage() == "Vocals");      // only passed over
    juce::StringArray out;
    bool canMove = true;
    CHECK (m.shouldDropFilesWhenDraggedExternally ({ "file:" + sound, &m, home }, out, canMove) && out.size() == 1 && ! canMove);
    CHECK (static_cast<juce::FileDragAndDropTarget&> (m).isInterestedInFileDrag ({ "C:\\x\\a.wav" }) &&
           ! static_cast<juce::FileDragAndDropTarget&> (m).isInterestedInFileDrag ({ "C:\\x\\a.txt" }));
    m.finishAnimation();
    s.newProject (Project::houseTemplate());
    pump (60);
}

// The ten that come with the program, through the window.
void testTen (MainComponent& m, Studio& s)
{
    s.newProject (Project::houseTemplate());
    m.showPage ("Arsenal");
    m.finishAnimation();
    pump (80);
    shot (m, "ten-arsenal");
    LivePilotBridge bridge (s);
    const auto ask = [&] (const juce::String& type, const juce::String& params)
    {
        const auto r = bridge.handle (juce::JSON::parse ("{\"id\":\"7\",\"type\":\"" + type + "\",\"params\":" + params + "}"));
        if (! (bool) r["ok"]) std::printf ("    %s: %s\n", type.toRawUTF8(), juce::JSON::toString (r["error"]).toRawUTF8());
        CHECK ((bool) r["ok"]);
        return r["result"];
    };
    int seen = 0;
    for (auto& k : allKinds())
    {
        if (! isOwn (k.kind)) continue;
        ++seen;
        s.newProject (Project::houseTemplate());
        pump (30);
        // added by hand, heard, shown with every knob, taken back
        const auto before = s.doc.get().channels.size();
        if (k.instrument)
        {
            s.addInstrument (k.kind);
            CHECK (s.doc.get().channels.size() == before + 1 && s.doc.get().channels.back().inst.kind == k.kind);
            m.showPage ("Rack");
        }
        else
        {
            s.addEffect (s.doc.get().tracks[1].id, k.kind);
            CHECK (s.doc.get().tracks[1].fx.back().kind == k.kind);
            s.selectTrack (s.doc.get().tracks[1].id);
            m.showPage ("Mixer");
        }
        m.finishAnimation();
        pump (60);
        shot (m, ("ten-" + juce::String (k.id)).toRawUTF8());
        Id device = k.instrument ? s.doc.get().channels.back().inst.id : s.doc.get().tracks[1].fx.back().id;
        CHECK_EQ ((int) s.usefulParams (device).size(), (int) k.params.size());
        for (int i = 0; i < (int) k.params.size(); ++i)
        {
            const Target t { Target::Kind::device, device, i };
            s.setTarget (t, 0.5f, false);
            CHECK (s.targetName (t).isNotEmpty() && std::isfinite (s.targetValue (t)));
            CHECK (k.params[(size_t) i].text (k.params[(size_t) i].fromNorm (0.5f)).isNotEmpty());
        }
        juce::AudioBuffer<float> b (2, 512);
        s.setSongMode (true);
        s.engine.seek (0);
        s.engine.play (0);
        float peak = 0;
        for (int i = 0; i < 200; ++i)
        {
            s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
            peak = std::max (peak, b.getMagnitude (0, 512));
            if (i % 50 == 0) pump (4);
        }
        s.stop();
        for (int i = 0; i < 4; ++i) s.engine.process (nullptr, 0, b.getArrayOfWritePointers(), 2, 512);
        CHECK (std::isfinite (peak) && peak > 0.01f && peak < 4);
        // saved and opened by the program itself
        const auto f = juce::File::createTempFile (".loopblade");
        CHECK (s.save (f));
        s.newProject (Project::blank());
        CHECK (s.open (f));
        CHECK (s.doc.get().device (device) != nullptr && s.doc.get().device (device)->kind == k.kind);
        f.deleteFile();
        // dragged in
        s.newProject (Project::houseTemplate());
        for (auto& page : m.pageNames())
        {
            m.showPage (page);
            m.finishAnimation();
            m.itemDropped ({ "plugin:" + juce::String (k.id), &m, m.getLocalBounds().getCentre() });
            pump (2);
            auto p = s.doc.get();
            CHECK (validate (p).isEmpty());
        }
        int count = 0;
        s.doc.get().forEachDevice ([&] (auto& d) { count += d.kind == k.kind ? 1 : 0; });
        CHECK (count >= 1);
        // and by LivePilot
        s.newProject (Project::houseTemplate());
        pump (20);
        ask ("find_and_load_device", "{\"track_index\":0,\"device_name\":\"" + juce::String (k.name) + "\"}");
        count = 0;
        s.doc.get().forEachDevice ([&] (auto& d) { count += d.kind == k.kind ? 1 : 0; });
        CHECK_EQ (count, 1);
    }
    CHECK_EQ (seen, 14);      // the ten, FX CORE, Tune, Serrated Blade and the rack
    s.newProject (Project::houseTemplate());
    pump (60);
}

// CD Blade, capturing, exporting parts, favourites, removing effects, dragging.
void testNewest (MainComponent& m, Studio& s)
{
    s.newProject (Project::houseTemplate());
    const auto folder = juce::File::createTempFile ("songs");
    folder.createDirectory();
    juce::StringArray songs;
    for (int k = 0; k < 2; ++k)
    {
        juce::AudioBuffer<float> a (2, 48000 * 24);
        const double bpm = k == 0 ? 124 : 128, beat = 60 / bpm;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const double t = std::fmod (i / 48000.0, beat);
            const auto v = (float) (0.6 * std::sin (6.2832 * 55 * t) * std::exp (-t * 16) + 0.12 * std::sin (6.2832 * (k == 0 ? 220 : 233.08) * i / 48000.0));
            a.setSample (0, i, v);
            a.setSample (1, i, v);
        }
        const auto f = folder.getChildFile ("Song " + juce::String (k + 1) + ".wav");
        CHECK (writeAudio (a, 48000, f, ExportOptions::Format::wav16).wasOk());
        songs.add (f.getFullPathName());
    }
    auto& booth = *s.booth;
    s.settings.setValue ("cdFolders", folder.getFullPathName());
    s.settings.setValue ("cdMixFolder", folder.getChildFile ("Mixes").getFullPathName());
    booth.rescan();
    m.showPage ("CD Blade");
    CHECK (m.currentPage() == "CD Blade");
    m.finishAnimation();
    pump (900);
    booth.tick();
    CHECK_EQ ((int) booth.songs().size(), 2);
    shot (m, "cd-empty");
    juce::AudioBuffer<float> out (2, 512);
    const auto run = [&] (int blocks)
    {
        float top = 0;
        for (int i = 0; i < blocks; ++i)
        {
            out.clear();
            booth.decks.process (out.getArrayOfWritePointers(), 2, 512);
            top = std::max (top, out.getMagnitude (0, 512));
            if (i % 60 == 0) pump (2);
        }
        return top;
    };
    for (int d = 0; d < 2; ++d) booth.load (d, juce::File (songs[d]));
    for (int i = 0; i < 200 && (booth.isLoading (0) || booth.isLoading (1)); ++i)
    {
        pump (50);
        booth.tick();
    }
    run (4);
    CHECK (booth.decks.track (0) != nullptr && booth.decks.track (1) != nullptr);
    CHECK (std::abs (booth.on (0).bpm - 124) < 0.1 && std::abs (booth.on (1).bpm - 128) < 0.1);
    CHECK (booth.on (0).energy > 0 && booth.on (0).known);
    CHECK (run (40) < 0.001f);
    // the buttons
    const auto press = [&] (const juce::String& title)
    {
        auto* c = findTitled (m, title);
        CHECK (c != nullptr);
        if (auto* b = dynamic_cast<juce::Button*> (c)) b->onClick();
        run (4);
    };
    press ("Deck A: Play or pause");
    CHECK (run (100) > 0.05f && booth.decks.view[0].playing);
    press ("Deck B: Tempo and beats as on the other deck");
    press ("Deck B: Play or pause");
    run (300);
    CHECK (booth.decks.view[1].synced && std::abs (booth.decks.bpmNow (1) - booth.decks.bpmNow (0)) < 0.01);
    const auto pad = [&] (const juce::String& title, int blocks)
    {
        auto* b = dynamic_cast<juce::Button*> (findTitled (m, title));
        CHECK (b != nullptr);
        if (b == nullptr) return;
        b->setState (juce::Button::buttonDown);
        run (blocks);
    };
    const auto unpad = [&] (const juce::String& title)
    {
        if (auto* b = dynamic_cast<juce::Button*> (findTitled (m, title))) b->setState (juce::Button::buttonNormal);
        run (4);
    };
    pad ("Deck A: Pad 1", 4);
    unpad ("Deck A: Pad 1");
    CHECK (booth.decks.track (0)->cues[0] >= 0);
    press ("Deck A: Pads: Beat jump");
    CHECK (booth.midi.padMode (0) == PadMode::beatJump && booth.midi.padMode (1) == PadMode::hotCue);
    {
        const double was = booth.decks.view[0].position;
        pad ("Deck A: Pad 6", 4);      // four on
        unpad ("Deck A: Pad 6");
        CHECK (booth.decks.view[0].position > was + 4 * 60 / 124.0 - 0.01 && booth.decks.view[0].position < was + 4 * 60 / 124.0 + 0.3);
        press ("Deck A: Beat jump back");
        CHECK (booth.decks.view[0].position < was + 0.3);
    }
    press ("Deck A: Pads: Pad FX 1");
    pad ("Deck A: Pad 2", 20);
    CHECK_EQ (booth.decks.padFx[0].load(), 1);
    unpad ("Deck A: Pad 2");
    CHECK_EQ (booth.decks.padFx[0].load(), -1);
    press ("Effect: more beats");
    CHECK_EQ (booth.decks.fxBeat.load(), 4);
    press ("Effect: fewer beats");
    press ("Deck A: Loops 4 beats");
    CHECK (booth.decks.view[0].looping);
    booth.matchKey (1);
    booth.autoCues (0);
    if (auto* cross = dynamic_cast<juce::Slider*> (findTitled (m, "Crossfader")))
    {
        cross->setValue (0.0, juce::sendNotificationSync);
        CHECK (booth.decks.crossfader.load() < 0.01f);
        cross->setValue (0.5);
    }
    else
        CHECK (false);
    m.finishAnimation();
    pump (120);
    shot (m, "cd-playing");
    m.setSize (1000, 640);
    pump (60);
    shot (m, "cd-small");
    m.setSize (2560, 1400);
    pump (60);
    shot (m, "cd-large");
    m.setSize (1440, 860);
    // recorded, and put in the playlist
    CHECK (booth.record (true).isEmpty() && booth.isRecording());
    const float loudest = run (200);
    CHECK (booth.record (false).isEmpty() && ! booth.isRecording());
    CHECK (booth.lastMix.existsAsFile());
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (booth.lastMix));
        CHECK (r != nullptr && r->lengthInSamples == 200 * 512);
        if (r != nullptr)
        {
            juce::AudioBuffer<float> x (2, (int) r->lengthInSamples);
            r->read (&x, 0, x.getNumSamples(), 0, true, true);
            CHECK (std::abs (x.getMagnitude (0, x.getNumSamples()) - loudest) < 0.02f);
        }
    }
    // set lists, a drive, a mix made of it, and the other two views
    {
        booth.sets.clear();
        booth.sets.push_back ({ "Friday", { songs[0], songs[1] }, 16 });
        booth.setsChanged();
        booth.tick();
        const auto view = [&] (const juce::String& title)
        {
            if (auto* x = dynamic_cast<juce::Button*> (findTitled (m, title)))
                x->onClick();
            else
                CHECK (false);
            pump (80);
        };
        view ("View: Library");
        shot (m, "cd-library");
        view ("View: Keys");
        if (auto* wheel = findTitled (m, "Key wheel"))
        {
            // every place of it can be clicked
            for (int k = 0; k < 24; ++k)
            {
                const float an = juce::MathConstants<float>::twoPi * k / 24, rad = std::min (wheel->getWidth(), wheel->getHeight()) * (k % 2 == 0 ? 0.42f : 0.25f);
                const auto at = wheel->getLocalBounds().toFloat().getCentre() + juce::Point<float> (std::sin (an) * rad, -std::cos (an) * rad);
                wheel->mouseDown (mouse (*wheel, at.toInt(), at.toInt(), juce::ModifierKeys::leftButtonModifier));
            }
            wheel->mouseDown (mouse (*wheel, wheel->getLocalBounds().getCentre(), wheel->getLocalBounds().getCentre(), juce::ModifierKeys::leftButtonModifier));
        }
        else
            CHECK (false);
        booth.analyse ({ songs[0], songs[1] }, true);
        for (int i = 0; i < 200 && booth.toAnalyse() > 0; ++i) pump (30);
        pump (900);
        booth.tick();
        CHECK (booth.facts (songs[0]).known && std::abs (booth.facts (songs[0]).bpm - 124) < 0.1);
        booth.setKey (songs[0], 4, true);
        CHECK (booth.facts (songs[0]).key == 4 && booth.facts (songs[0]).minor);
        booth.scaleTempo (songs[0], 0.5);
        CHECK (std::abs (booth.facts (songs[0]).bpm - 62) < 0.1);
        booth.scaleTempo (songs[0], 2);
        pump (80);
        shot (m, "cd-keys");
        m.setSize (1000, 640);
        pump (60);
        shot (m, "cd-keys-small");
        view ("View: Library");
        shot (m, "cd-library-small");
        m.setSize (1440, 860);
        view ("View: Play");
        // to a drive (a folder), read again, and back as a set list
        const auto drive = folder.getChildFile ("Drive");
        drive.createDirectory();
        const auto wait = [&]
        {
            for (int i = 0; i < 400 && (booth.isBusy() || booth.isReading()); ++i)
            {
                pump (30);
                booth.tick();
            }
            CHECK (! booth.isBusy());
        };
        booth.exportTo (drive, { booth.outList ("Friday", booth.sets[0].paths) });
        wait();
        CHECK (drive.getChildFile ("Loopblade/Playlists/Friday.m3u8").existsAsFile() && drive.getChildFile ("Loopblade/Music/Song 1.wav").existsAsFile());
        booth.readLibraries ({ drive });
        for (int i = 0; i < 200 && booth.libraries().empty(); ++i)
        {
            pump (30);
            booth.tick();
        }
        CHECK_EQ ((int) booth.libraries().size(), 1);
        if (booth.libraries().size() == 1)
        {
            const auto l = booth.libraries()[0];
            CHECK_EQ ((int) l->songs.size(), 2);
            CHECK_EQ ((int) l->lists.size(), 1);
            view ("View: Library");
            shot (m, "cd-drive");
            view ("View: Play");
            booth.musicFolder = folder.getChildFile ("Copied");
            booth.importList (l, 0, true);
            wait();
            CHECK (booth.sets.size() == 2 && booth.sets[1].paths.size() == 2 && booth.sets[1].name == "Friday 2");
            booth.importList (l, 0, false);
            CHECK (booth.sets.size() == 3 && booth.sets[2].paths[0].contains ("Drive"));
        }
        booth.makeMix ("Test mix", booth.sets[0].paths, 16);
        wait();
        CHECK (booth.lastMix.getFileName().startsWith ("Test mix") && booth.lastMix.getSize() > 1000000 && booth.lastMix.withFileExtension ("txt").existsAsFile());
        // played, and stopped
        booth.playSet (booth.sets[0].paths, 16);
        for (int i = 0; i < 150 && ! booth.decks.anyPlaying(); ++i)
        {
            pump (20);
            booth.tick();
            run (2);
        }
        CHECK (booth.isPlayingSet() && booth.decks.anyPlaying() && booth.setText().isNotEmpty());
        CHECK (run (100) > 0.02f);
        booth.stopSet();
        CHECK (! booth.isPlayingSet());
        booth.sets.resize (1);
        booth.setsChanged();
        CHECK (booth.bestOrder ({ songs[1], songs[0] }).size() == 2);
        booth.readLibraries ({});
        for (int i = 0; i < 100 && ! booth.libraries().empty(); ++i)
        {
            pump (30);
            booth.tick();
        }
    }
    // found by key, tempo and words; switched off; favourite
    auto* page = dynamic_cast<juce::Component*> (findTitled (m, "Search songs"));
    if (auto* box = dynamic_cast<juce::TextEditor*> (page))
    {
        box->setText ("bpm:127-129");
        pump (20);
        box->setText ({});
    }
    booth.setStar (songs[0], true);
    booth.setOff (songs[1], true);
    CHECK (booth.find (songs[0])->star && booth.find (songs[1])->off);
    booth.setOff (songs[1], false);
    // dragged onto a deck
    m.itemDropped ({ "file:" + songs[1], &m, m.getLocalBounds().getCentre() });
    CHECK (booth.isLoading (0) || booth.isLoading (1));
    for (int i = 0; i < 200 && (booth.isLoading (0) || booth.isLoading (1)); ++i)
    {
        pump (30);
        booth.tick();
    }
    // a controller moves what is on the screen
    booth.midiIn ("DDJ-FLX4", juce::MidiMessage (0xb6, 0x1f, 127));
    pump (80);
    if (auto* cross = dynamic_cast<juce::Slider*> (findTitled (m, "Crossfader"))) CHECK (cross->getValue() > 0.99);
    CHECK (! booth.midiIn ("Some keyboard", juce::MidiMessage::noteOn (1, 60, 0.5f)));
    CHECK (booth.midiIn ("DDJ-FLX4", juce::MidiMessage::noteOn (12, 60, 0.5f)));
    booth.decks.crossfader = 0.5f;
    // what is not a song is not loaded
    const auto bad = folder.getChildFile ("bad.wav");
    bad.replaceWithText ("this is not a sound");
    booth.load (0, bad);
    for (int i = 0; i < 100 && booth.isLoading (0); ++i)
    {
        pump (30);
        booth.tick();
    }
    CHECK (! booth.isLoading (0));
    booth.load (0, folder.getChildFile ("gone.wav"));
    booth.rateChanged (44100);
    booth.rateChanged (48000);
    for (int i = 0; i < 200 && (booth.isLoading (0) || booth.isLoading (1)); ++i)
    {
        pump (30);
        booth.tick();
    }
    run (20);
    for (int d = 0; d < 2; ++d) booth.eject (d);
    run (20);
    booth.tick();
    booth.decks.deck[0].tempo = 0.0f;

    // every button of the top bar has room, also in the smallest window
    for (auto size : { juce::Point<int> (1000, 640), juce::Point<int> (1180, 700), juce::Point<int> (1920, 1000) })
    {
        m.setSize (size.x, size.y);
        for (auto* c : m.getChildren())
            if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->isVisible() && b->getY() < 60) CHECK (b->getWidth() >= 40 && b->getHeight() >= 24);
    }
    m.setSize (1440, 860);
    // ---- one key for all blades, and sounds sent from one to another
    {
        s.newProject (Project::houseTemplate());
        CHECK_EQ (s.doc.get().key, -1);
        s.setSongKey (9, true);
        CHECK (s.songKeyText() == "A minor");
        for (auto* which : { "House", "Dubstep" })
        {
            m.showPage (which);
            m.finishAnimation();
            pump (150);
            CHECK (m.toolInFront() != nullptr);
            if (auto* tw = m.toolInFront())
                if (auto* pg = &tw->page(); pg->getName() == juce::String (which))
                {
                    auto* box = dynamic_cast<juce::ComboBox*> (findTitled (*pg, "Key"));
                    CHECK (box != nullptr && box->getSelectedId() == 10);
                    // and the other way round
                    if (box != nullptr)
                    {
                        box->setSelectedId (6, juce::sendNotificationSync);
                        CHECK_EQ (s.doc.get().key, 5);
                        s.doc.undo();
                        while (s.doc.get().key != 9 && s.doc.canUndo()) s.doc.undo();
                        s.setSongKey (9, true);
                        pump (60);
                    }
                }
        }
        auto again = s.doc.get();
        CHECK (validate (again).isEmpty());
        const auto text = toText (again);
        const auto back = fromText ({ text.toRawUTF8(), text.getNumBytesAsUTF8() });
        CHECK (back.ok && back.project.key == 9 && back.project.minor);
        if (auto* b = dynamic_cast<juce::Button*> (findTitled (m, "Key of the song"))) CHECK (b->getButtonText() == "Am");
        const juce::File f (songs[0]);
        CHECK (! sendTo (s, m, f, 3));
        CHECK (sendTo (s, m, f, kSendTo + 1) && m.currentPage() == "Rack");
        CHECK (sendTo (s, m, f, kSendTo + 2) && m.currentPage() == "Sampler");
        CHECK (sendTo (s, m, f, kSendTo + 4) && m.currentPage() == "CD Blade" && booth.isLoading (1));
        CHECK (sendTo (s, m, f, kSendTo + 5) && m.currentPage() == "Vocals");
        auto* tuner = findTitled (m, "Tune");
        CHECK (tuner != nullptr && tuner->isVisible());
        size_t clips = 0, after = 0;
        for (auto& l : s.doc.get().lanes) clips += l.clips.size();
        CHECK (sendTo (s, m, f, kSendTo) && m.currentPage() == "Playlist");
        for (auto& l : s.doc.get().lanes) after += l.clips.size();
        CHECK_EQ ((int) after, (int) clips + 1);
        CHECK (sendTo (s, m, folder.getChildFile ("not there.wav"), kSendTo));
        for (int i = 0; i < 200 && booth.isLoading (1); ++i)
        {
            pump (30);
            booth.tick();
        }
        booth.eject (1);
        run (10);
        m.showPage ("Vocals");
        m.finishAnimation();
        if (auto* words = findButton (m, "Back to words")) words->onClick();
        pump (60);
        m.showPage ("House");
        m.finishAnimation();
        pump (100);
        shot (m, "house-key");
    }
    // ---- MIDI in and out, combining, and sampling from anywhere
    {
        s.newProject (Project::houseTemplate());
        const auto& pr = s.doc.get();
        const Id beat = pr.patterns[0]->id, bass = pr.patterns[1]->id;
        // out: a pattern dragged from the window is a MIDI file
        juce::StringArray dragged;
        bool move = true;
        juce::FileDragAndDropTarget& catcher = m;
        CHECK (m.shouldDropFilesWhenDraggedExternally ({ "pattern:" + juce::String (beat), &m, {} }, dragged, move));
        CHECK (dragged.size() == 1 && dragged[0].endsWith (".mid") && juce::File (dragged[0]).existsAsFile() && ! move);
        // in: onto the window, a row, and a lane
        const auto patterns = pr.patterns.size();
        m.showPage ("Rack");
        m.finishAnimation();
        pump (60);
        CHECK (catcher.isInterestedInFileDrag ({ dragged[0] }));
        catcher.filesDropped ({ dragged[0] }, 600, 400);
        pump (60);
        CHECK (s.doc.get().patterns.size() == patterns + 1);
        // the same notes on the same instruments
        if (s.doc.get().patterns.size() == patterns + 1)
        {
            const auto& a = *s.doc.get().pattern (beat);
            const auto& b = *s.doc.get().patterns.back();
            for (auto& [c, n] : a.notes)
                CHECK (b.notes.count (c) == 1 && b.notes.at (c).size() == n.size());
        }
        const auto d = droppedFiles (s, { dragged[0] }, s.doc.get().channels.back().id);
        CHECK (d.pattern != 0);
        if (d.pattern != 0) CHECK (s.doc.get().pattern (d.pattern)->notes.size() == 1);
        // combined in the playlist: the beat and the bass play together on bars 1 to 4
        m.showPage ("Playlist");
        m.finishAnimation();
        pump (60);
        Id first = 0;
        for (auto& l : s.doc.get().lanes)
            for (auto& c : l.clips)
                if (c.pattern == bass && first == 0) first = c.id;
        CHECK (first != 0);
        // and from a plug-in or another program: a MIDI file dropped on a lane
        const auto lanes = s.doc.get().lanes.size();
        dropOnLane (s, droppedFiles (s, { dragged[0] }), s.doc.get().lanes.front().id, s.doc.get().barLength() * 32);
        bool placed = false;
        for (auto& c : s.doc.get().lanes.front().clips) placed = placed || c.start == s.doc.get().barLength() * 32;
        CHECK (placed && s.doc.get().lanes.size() == lanes);
        // sampling from Loopblade itself and from an input
        m.showPage ("Sampler");
        m.finishAnimation();
        pump (60);
        auto* sampleButton = findButton (m, "Sample");
        if (sampleButton != nullptr)
        {
            sampleButton->setToggleState (true, juce::dontSendNotification);
            sampleButton->onClick();
        }
        pump (60);
        auto* from = dynamic_cast<juce::ComboBox*> (findTitled (m, "Sample from"));
        CHECK (from != nullptr);
        if (from != nullptr)
        {
            from->setSelectedId (2, juce::sendNotificationSync);
            if (auto* l = findButton (m, "Listen")) l->onClick();
            juce::AudioBuffer<float> o (2, 480);
            const float* none[] = { nullptr };
            s.togglePlay();
            for (int i = 0; i < 300; ++i)
            {
                float* to[] = { o.getWritePointer (0), o.getWritePointer (1) };
                s.engine.process (none, 0, to, 2, 480);
                s.audio.captureTap.write (to, 2, 480);
                if (i % 20 == 0) pump (30);
            }
            s.stop();
            pump (200);
            shot (m, "sample-self");
            if (auto* b = findButton (m, "Listening")) b->onClick();
            from->setSelectedId (3, juce::sendNotificationSync);
            if (auto* l = findButton (m, "Listen")) l->onClick();      // no input here: words, not a crash
            pump (60);
            from->setSelectedId (1, juce::sendNotificationSync);
            if (sampleButton != nullptr)
            {
                sampleButton->setToggleState (false, juce::dontSendNotification);
                sampleButton->onClick();
            }
        }
    }
    // ---- House and Dubstep are plug-ins now
    {
        CHECK (! m.pageNames().contains ("House") && ! m.pageNames().contains ("Dubstep"));
        m.showPage ("Rack");
        m.finishAnimation();
        CHECK (m.toolInFront() == nullptr);
        for (auto* which : { "House", "Dubstep" })
        {
            bool listed = false;
            for (auto& t : m.things()) listed = listed || (t.title == which && t.kind == "Plug-in");
            CHECK (listed);
            m.openTool (which);
            pump (100);
            CHECK (m.toolInFront() != nullptr && m.toolInFront()->isVisible() && m.toolInFront()->page().getName() == which);
            CHECK (findButton (m, "New idea") != nullptr);
            auto* tw = m.toolInFront();
            // the main window's keys work in here: Ctrl+Z takes back a change
            const double bpmWas = s.doc.get().bpm;
            s.doc.edit ("Tempo", [] (Project& p) { p.bpm = 133.0; }, "tempo");
            CHECK (tw->keyPressed (juce::KeyPress ('z', juce::ModifierKeys::ctrlModifier, 0)));
            CHECK_EQ (s.doc.get().bpm, bpmWas);
            // arrows move an outline over its own controls, Escape puts it away
            CHECK (tw->keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
            CHECK (tw->navigator().focused() != nullptr && tw->isParentOf (tw->navigator().focused()));
            CHECK (tw->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
            CHECK (! tw->isVisible() && m.toolInFront() == nullptr);
            m.openTool (which);
            pump (20);
            CHECK (m.toolInFront() == tw && tw->isVisible());
            tw->closeButtonPressed();
            CHECK (! tw->isVisible());
        }
        CHECK_EQ (m.currentPage(), juce::String ("Rack"));
    }
    // ---- Serrated Blade: the synth and rave generator
    {
        s.newProject (Project::blank());
        CHECK (! m.pageNames().contains ("Serum") && m.pageNames().contains ("Serrated Blade"));
        m.showPage ("Serrated Blade");
        m.finishAnimation();
        pump (60);
        shot (m, "serrated-empty");
        auto serratedChannel = [&]() -> const Channel*
        {
            for (auto& c : s.doc.get().channels)
                if (c.inst.kind == DeviceKind::serrated) return &c;
            return nullptr;
        };
        CHECK (serratedChannel() == nullptr);
        if (auto* b = findButton (m, "Start a Serrated Blade")) b->triggerClick();
        pump (40);
        CHECK (serratedChannel() != nullptr);
        // a sound made up at random changes it, and every tab shows
        const auto before = serratedChannel() != nullptr ? serratedChannel()->inst.params : std::vector<float>();
        if (auto* b = findButton (m, "Random")) b->triggerClick();
        pump (20);
        CHECK (serratedChannel() != nullptr && serratedChannel()->inst.params != before);
        for (auto* tab : { "Synth", "Rave", "Filters", "Mod", "Matrix", "Clips", "Tables", "FX", "Play" })
        {
            auto* b = findButton (m, tab);
            CHECK (b != nullptr);
            if (b != nullptr) b->triggerClick();
            pump (20);
            shot (m, juce::String ("serrated-") + juce::String (tab).toLowerCase());
        }
        // a source dropped on a knob makes a slot of the matrix
        if (auto* b = findButton (m, "Synth")) b->triggerClick();
        pump (10);
        for (int sl = 0; sl < ser::kSlots; ++sl)
            s.doc.edit ("clear", [&] (Project& p) { if (auto* c = p.channel (serratedChannel()->id)) c->inst.params[(size_t) ser::slot (sl, ser::mSource)] = 0; });
        auto* knob = findTitled (m, "Osc A position");
        CHECK (knob != nullptr);
        if (knob != nullptr)
            if (auto* target = dynamic_cast<juce::DragAndDropTarget*> (knob->getParentComponent()))
            {
                target->itemDropped (juce::DragAndDropTarget::SourceDetails (juce::var ("sermod:" + juce::String (ser::srcLfo1)), nullptr, {}));
                pump (10);
                const auto& pr = serratedChannel()->inst.params;
                bool made = false;
                for (int sl = 0; sl < ser::kSlots; ++sl)
                    made = made || ((int) pr[(size_t) ser::slot (sl, ser::mSource)] == ser::srcLfo1 && ser::destinations()[(size_t) pr[(size_t) ser::slot (sl, ser::mDest)] - 1] == ser::osc (0, ser::oPos));
                CHECK (made);
            }
        // ---- added later: oscillator modes, drawn shapes, clips, the table editor, the EQ
        {
            const Id chId = serratedChannel()->id;
            auto param = [&] (int i) { return serratedChannel()->inst.params[(size_t) i]; };
            auto setParam = [&] (int i, float v)
            {
                s.doc.edit ("test", [&] (Project& p) { if (auto* c = p.channel (chId)) c->inst.params[(size_t) i] = v; });
                pump (10);
            };
            auto line = [&] (const juce::String& key)
            {
                auto* c = serratedChannel();
                for (auto& l : juce::StringArray::fromLines (c != nullptr && c->inst.state ? c->inst.state->toString() : juce::String()))
                    if (l.startsWith (key + "=")) return l.fromFirstOccurrenceOf ("=", false, false);
                return juce::String();
            };
            auto tab = [&] (const char* name)
            {
                if (auto* b = findButton (m, name)) b->triggerClick();
                pump (15);
            };
            tab ("Synth");
            setParam (ser::oscX (0, ser::xMode), ser::modeGranular);
            auto* grain = findTitled (m, "Osc A grain size");
            CHECK (grain != nullptr && grain->isShowing());
            auto* warp = findTitled (m, "Osc A warp amount");
            CHECK (warp == nullptr || ! warp->isShowing());
            shot (m, "serrated-granular");
            setParam (ser::oscX (0, ser::xMode), ser::modeSpectral);
            auto* shift = findTitled (m, "Osc A spectral shift");
            CHECK (shift != nullptr && shift->isShowing());
            shot (m, "serrated-spectral");
            setParam (ser::oscX (0, ser::xMode), ser::modeMulti);
            CHECK (findButton (m, "Folder...") != nullptr);
            setParam (ser::oscX (0, ser::xMode), ser::modeTable);
            // an LFO and an envelope drawn by hand
            tab ("Mod");
            auto* lfoPic = findTitled (m, "LFO shape");
            CHECK (lfoPic != nullptr);
            if (lfoPic != nullptr)
            {
                click (*lfoPic, lfoPic->getLocalBounds().getCentre());
                pump (10);
                CHECK_EQ ((int) param (ser::lfo (0, ser::lShape)), ser::kLfoDrawn);
                const int pointsBefore = (int) ser::parseShape (line ("lfoDraw1")).points.size();
                CHECK (pointsBefore >= 2);
                // A click on a point takes hold of it; only a click away from them all adds one. Where the points are
                // depends on the LFO's shape before and the pad's width, so a clear place is looked for, not assumed.
                const auto shapeNow = ser::parseShape (line ("lfoDraw1"));
                const auto drawn = lfoPic->getLocalBounds().toFloat().reduced (8, 6);      // as the pad itself draws
                const auto clear = [&] (juce::Point<int> p)
                {
                    for (auto& q : shapeNow.points)
                        if (p.toFloat().getDistanceFrom ({ drawn.getX() + q.x * drawn.getWidth(), drawn.getBottom() - q.y * drawn.getHeight() }) < 16) return false;
                    return true;
                };
                juce::Point<int> spot (lfoPic->getWidth() * 13 / 32, 12);
                for (int x = lfoPic->getWidth() / 4; x < lfoPic->getWidth() * 3 / 4 && ! clear (spot); x += 5)
                    for (const int y : { 12, lfoPic->getHeight() / 2, lfoPic->getHeight() - 12 })
                        if (clear ({ x, y })) spot = { x, y };
                click (*lfoPic, spot);
                pump (10);
                // the song takes the new shape in a moment later
                for (int i = 0; i < 100 && (int) ser::parseShape (line ("lfoDraw1")).points.size() == pointsBefore; ++i) pump (20);
                if ((int) ser::parseShape (line ("lfoDraw1")).points.size() != pointsBefore + 1)
                    std::printf ("\n    no point added at %d,%d on a pad %d by %d: %s\n", spot.x, spot.y, lfoPic->getWidth(), lfoPic->getHeight(), line ("lfoDraw1").toRawUTF8());
                CHECK_EQ ((int) ser::parseShape (line ("lfoDraw1")).points.size(), pointsBefore + 1);
            }
            auto* envPic = findTitled (m, "Envelope 2 shape");
            CHECK (envPic != nullptr);
            if (envPic != nullptr)
            {
                click (*envPic, envPic->getLocalBounds().getCentre());
                pump (10);
                CHECK (param (ser::kEnvMode0 + 1) > 0.5f);
                const auto e = ser::parseShape (line ("envDraw2"));
                CHECK (e.points.size() >= 4 && e.sustain >= 0);
            }
            shot (m, "serrated-drawn");
            // clips: a riff made, then a note placed and taken away by hand
            tab ("Clips");
            if (auto* b = findButton (m, "Make a riff")) b->triggerClick();
            pump (10);
            CHECK (param (ser::kSeq0 + ser::qOn) > 0.5f);
            CHECK (! ser::parseClip (line ("clip1")).notes.empty());
            shot (m, "serrated-clips");
            if (auto* b = findButton (m, "Clear clip")) b->triggerClick();
            pump (10);
            CHECK (ser::parseClip (line ("clip1")).notes.empty());
            auto* roll = findTitled (m, "Clip notes");
            CHECK (roll != nullptr);
            if (roll != nullptr)
            {
                click (*roll, { 60, 20 });
                pump (10);
                CHECK_EQ ((int) ser::parseClip (line ("clip1")).notes.size(), 1);
                click (*roll, { 62, 20 }, juce::ModifierKeys::rightButtonModifier);
                pump (10);
                CHECK (ser::parseClip (line ("clip1")).notes.empty());
            }
            {
                // the note heard while placing it is a note played: time passes so Catch, later, does not count it
                juce::AudioBuffer<float> o (2, 480);
                float* to[] = { o.getWritePointer (0), o.getWritePointer (1) };
                const float* none[] = { nullptr };
                for (int i = 0; i < (int) (s.engine.getRate() * 5 / 480); ++i) s.engine.process (none, 0, to, 2, 480);
                pump (20);
            }
            // the table editor: a frame drawn on, one more added, then used on the oscillator
            tab ("Tables");
            auto* editor = findTitled (m, "Table editor");
            CHECK (editor != nullptr);
            if (editor != nullptr)
            {
                drag (*editor, { 40, 110 }, { editor->getWidth() / 2, 150 });
                pump (5);
            }
            if (auto* b = findButton (m, "Add frame")) b->triggerClick();
            if (auto* b = findButton (m, "Use on Osc A")) b->triggerClick();
            pump (20);
            CHECK_EQ ((int) param (ser::osc (0, ser::oTable)), ser::kTableFile);
            CHECK (line ("tableA").contains ("Serrated Blade tables") && juce::File (line ("tableA")).getSize() > 2 * 2048 * 3);
            shot (m, "serrated-tables");
            // the EQ: a bell lifted by its dot
            tab ("FX");
            tab ("EQ");
            auto* eq = findTitled (m, "EQ curve");
            CHECK (eq != nullptr && eq->isShowing());
            if (eq != nullptr)
            {
                const int x = (int) ((float) eq->getWidth() * std::log (500.0f / 20) / std::log (1000.0f)), y = eq->getHeight() / 2;
                drag (*eq, { x, y }, { x, y - eq->getHeight() / 4 });
                pump (10);
                CHECK (param (ser::kEq0 + ser::eqOn) > 0.5f && param (ser::kEq0 + ser::eqMid1Gain) > 3);
            }
            shot (m, "serrated-eq");
            tab ("Multiband");
            shot (m, "serrated-multiband");
            tab ("Effects rack");
            // the macro pad moves two macros at once; MPE is there to turn on
            tab ("Play");
            auto* macroPad = findTitled (m, "Macro pad");
            CHECK (macroPad != nullptr && macroPad->isShowing());
            if (macroPad != nullptr)
            {
                drag (*macroPad, { 10, macroPad->getHeight() - 10 }, { macroPad->getWidth() * 3 / 4, macroPad->getHeight() / 4 });
                pump (10);
                CHECK_NEAR (param (ser::kMacro0), 0.75, 0.05);
                CHECK_NEAR (param (ser::kMacro0 + 1), 0.75, 0.05);
            }
            CHECK (findTitled (m, "MPE") != nullptr);
            shot (m, "serrated-play-pad");
        }
        pump (20);
        shot (m, "serrated");
    }
    // ---- find anything, catch, build a song, check the mix
    {
        s.newProject (Project::houseTemplate());
        m.showPage ("Rack");
        m.finishAnimation();
        pump (80);
        m.showPalette();
        pump (80);
        CHECK (m.hasOverlay());
        auto* box = dynamic_cast<juce::TextEditor*> (findTitled (m, "Find anything"));
        for (auto* c : { findTitled (m, "Find anything") })
            if (c != nullptr && box == nullptr)
                for (auto* x : c->getChildren())
                    if (auto* e = dynamic_cast<juce::TextEditor*> (x)) box = e;
        CHECK (box != nullptr);
        if (box != nullptr)
        {
            box->setText ("mixer", true);
            pump (40);
            shot (m, "palette");
            if (box->onReturnKey) box->onReturnKey();
            pump (60);
            CHECK (m.currentPage() == "Mixer" && ! m.hasOverlay());
        }
        FoundThing thing { "Reverb", "Add effect", "space built in", {} };
        CHECK (findScore (thing, { "rev" }) > findScore (thing, { "space" }) && findScore (thing, { "xyz" }) == 0 && findScore (thing, { "rev", "effect" }) > 0);
        // played by hand, while nothing records
        CHECK (s.catchPlayed().isNotEmpty());
        const Id ch = s.doc.get().channels.front().id;
        s.selectChannel (ch);
        juce::AudioBuffer<float> o (2, 480);
        const float* none[] = { nullptr };
        const auto blocks = [&] (int n)
        {
            for (int i = 0; i < n; ++i)
            {
                float* to[] = { o.getWritePointer (0), o.getWritePointer (1) };
                s.engine.process (none, 0, to, 2, 480);
            }
            pump (40);
        };
        blocks (4);
        const size_t had = s.doc.get().patterns.size();
        for (int k = 0; k < 8; ++k)
        {
            s.engine.noteOn (ch, 60 + k, 0.8f);
            blocks (12);
            s.engine.noteOff (ch, 60 + k);
            blocks (12);
        }
        pump (100);
        CHECK_EQ (s.notesToCatch(), 8);
        CHECK (s.catchPlayed().isEmpty());
        CHECK (s.doc.get().patterns.size() == had + 1);
        if (const auto pat = s.selectedPattern())
        {
            CHECK (pat->name.startsWith ("Caught"));
            const auto it = pat->notes.find (ch);
            CHECK (it != pat->notes.end() && it->second.size() == 8);
            if (it != pat->notes.end() && it->second.size() == 8)
                for (size_t k = 0; k < 8; ++k) CHECK (it->second[k].key == 60 + (int) k && it->second[k].start % kStep == 0);
        }
        s.doc.undo();
        CHECK (s.doc.get().patterns.size() == had);
        // a song of it, and back
        const auto length = s.doc.get().songLength();
        buildFrom (s, m, 0, (int) SongShape::pop);
        m.finishAnimation();
        pump (120);
        CHECK (m.currentPage() == "Playlist" && s.doc.get().songLength() > length);
        shot (m, "built-song");
        s.doc.undo();
        CHECK (s.doc.get().songLength() == length);
        buildFrom (s, m, 0, 20);      // no song on the deck: nothing happens but words
        CHECK (s.doc.get().songLength() == length);
        // the check, with a reference
        CHECK (sendTo (s, m, juce::File (songs[0]), kSendTo + 6) && m.currentPage() == "Mixer");
        m.finishAnimation();
        auto* panel = findTitled (m, "Check my mix");
        CHECK (panel != nullptr && panel->isVisible());
        for (int i = 0; i < 60; ++i) pump (30);
        auto* hearIt = findButton (m, "Hear the reference");
        CHECK (hearIt != nullptr && hearIt->isEnabled());
        if (hearIt != nullptr)
        {
            hearIt->onClick();
            pump (120);
            CHECK (findButton (m, "Back to my song") != nullptr);
            hearIt->onClick();
            pump (120);
        }
        shot (m, "check");
        m.setSize (1000, 640);
        pump (60);
        shot (m, "check-small");
        m.setSize (1440, 860);
        if (auto* fxb = findButton (m, "Effects")) fxb->setToggleState (true, juce::sendNotificationSync);
        pump (60);
        // a blade that is hidden says so
        s.settings.setValue ("hideSession", true);
        m.showPage ("Session");
        s.settings.setValue ("hideSession", juce::var (false));
    }
    // ---- auto tune
    {
        s.newProject (Project::houseTemplate());
        const Id lane = s.addInstrumentLane (Studio::Instrument::lead);
        s.armLane (lane);
        m.showPage ("Vocals");
        m.finishAnimation();
        pump (120);
        auto* open = findButton (m, "Auto tune");
        CHECK (open != nullptr);
        if (open != nullptr) open->onClick();
        pump (120);
        shot (m, "tune-off");
        auto* panel = findTitled (m, "Tune");
        CHECK (panel != nullptr);
        const Id track = s.doc.get().lane (lane)->track;
        const auto tuner = [&]() -> const DeviceModel*
        {
            for (auto& d : s.doc.get().track (track)->fx)
                if (d.kind == DeviceKind::tune) return &d;
            return nullptr;
        };
        CHECK (tuner() == nullptr);
        if (auto* b = findButton (m, "Robot")) b->onClick();
        CHECK (tuner() != nullptr && tuner()->params[kTuneSpeed] < 0.01f && s.doc.get().track (track)->fx.front().kind == DeviceKind::tune);
        s.setVoiceChain (lane, Studio::VoiceChain::pop);
        CHECK (tuner() != nullptr && s.doc.get().track (track)->fx.size() > 3);      // a chain keeps it
        if (auto* n = dynamic_cast<juce::Button*> (findTitled (m, "Note F#"))) n->onClick();
        CHECK (tuner() != nullptr && tuner()->params[kTuneNotes + 6] < 0.5f);
        s.doc.undo();
        CHECK (tuner() != nullptr && tuner()->params[kTuneNotes + 6] > 0.5f);
        // the key of a file, and to the tuner
        juce::AudioBuffer<float> x (2, 44100 * 30);
        const int chords[4][3] = { { 0, 3, 7 }, { 8, 12, 15 }, { 3, 7, 10 }, { 10, 14, 17 } };
        for (int i = 0; i < x.getNumSamples(); ++i)
        {
            const double at = i / 44100.0;
            double v = 0;
            for (int n : chords[(int) (at / 2) % 4]) v += 0.1 * std::sin (6.283185307 * 220 * std::pow (2.0, (n + 5) / 12.0) * at);
            x.setSample (0, i, (float) v);
            x.setSample (1, i, (float) v);
        }
        const auto f = folder.getChildFile ("In D minor.wav");
        CHECK (writeAudio (x, 44100, f, ExportOptions::Format::wav16).wasOk());
        if (panel != nullptr)
        {
            tunePanelHear (*panel, f);
            for (int i = 0; i < 200 && tunePanelKey (*panel) < 0; ++i) pump (30);
            const int k = tunePanelKey (*panel);
            CHECK (k == 2 * 2 + 1 || k == 5 * 2);      // D minor, or F major: the same notes
            pump (120);
            if (auto* b = findButton (m, "Send to tuners")) b->onClick();
            CHECK (tuner() != nullptr && tuneMask ((int) tuner()->params[kTuneKey], (int) tuner()->params[kTuneScale]) == tuneMask (2, 1));
            pump (120);
            shot (m, "tune-on");
            const auto empty = folder.getChildFile ("bad2.wav");
            empty.replaceWithText ("nothing");
            tunePanelHear (*panel, empty);
            for (int i = 0; i < 30; ++i) pump (30);
            for (auto* name : { "My song", "My song" })
                if (auto* b = findButton (m, name)) b->onClick();
            m.setSize (1000, 640);
            pump (60);
            shot (m, "tune-small");
            m.setSize (1440, 860);
        }
        if (auto* b = findButton (m, "Tuning is on")) b->onClick();
        CHECK (tuner() == nullptr);
        if (auto* back = findButton (m, "Back to words")) back->onClick();
        pump (60);
    }
    // ---- effects: removed from the strip, moved from one track to another, undone
    s.newProject (Project::houseTemplate());
    const Id t1 = s.doc.get().tracks[1].id, t2 = s.doc.get().tracks[2].id;
    s.addEffect (t1, DeviceKind::core);
    const Id core = s.doc.get().tracks[1].fx.back().id;
    CHECK (s.targetName ({ Target::Kind::device, core, 1 }).isNotEmpty());
    removeEffect (s, core);
    CHECK (s.doc.get().device (core) == nullptr);
    s.doc.undo();
    CHECK (s.doc.get().device (core) != nullptr);
    const auto count = s.doc.get().track (t2)->fx.size();
    moveEffect (s, core, t2, 0, false);
    CHECK (s.doc.get().track (t2)->fx.size() == count + 1 && s.doc.get().track (t2)->fx[0].id == core);
    moveEffect (s, core, t1, 99, true);
    CHECK (s.doc.get().track (t1)->fx.back().kind == DeviceKind::core && s.doc.get().track (t1)->fx.back().id != core);
    {
        auto held = s.doc.get();
        CHECK (validate (held).isEmpty());
    }
    // FX CORE's own panel
    s.selectTrack (t2);
    m.showPage ("Mixer");
    m.finishAnimation();
    pump (100);
    if (auto* fine = findButton (m, "Fine-tune"))
    {
        fine->setToggleState (true, juce::dontSendNotification);
        fine->onClick();
        pump (60);
        shot (m, "core-fine");
        fine->setToggleState (false, juce::dontSendNotification);
        fine->onClick();
    }
    else
        CHECK (false);
    if (auto* next = dynamic_cast<juce::Button*> (findTitled (m, "Next sound")))
    {
        next->onClick();
        CHECK (findCoreRig (*s.doc.get().device (core)) >= 0);
    }
    else
        CHECK (false);
    if (auto* next = dynamic_cast<juce::Button*> (findTitled (m, "Slot 1: next effect")))
    {
        const auto was = s.doc.get().device (core)->params[0];
        next->onClick();
        CHECK (s.doc.get().device (core)->params[0] != was);
        CHECK (s.doc.get().device (core)->params[1] > 0.005f || (int) s.doc.get().device (core)->params[0] == kCoreStutter);
    }

    // ---- dragging says what it will do, and refuses what makes no sense
    for (auto& name : m.pageNames())
    {
        m.showPage (name);
        m.finishAnimation();
        pump (20);
        const auto before = s.doc.get().channels.size();
        for (auto* what : { "plugin:chorus", "effect:1", "nonsense" }) m.dragHint (what, m.getLocalBounds().getCentre());
        const bool takes = name == "Rack" || name == "Mixer" || name == "Playlist" || name == "Session";
        if (! takes)
        {
            CHECK (m.dragHint ("plugin:growl", m.getLocalBounds().getCentre()).isEmpty());
            m.itemDropped ({ "plugin:growl", &m, m.getLocalBounds().getCentre() });
            CHECK (s.doc.get().channels.size() == before);
        }
        else
            CHECK (m.dragHint ("plugin:growl", m.getLocalBounds().getCentre()).isNotEmpty());
    }
    const auto chip = dragChip ("A name", "What it does", true);
    CHECK (chip.getImage().getWidth() < 600 && chip.getImage().getHeight() < 200);
    shot (m, "after-drags");

    // ---- the buttons at the top
    for (auto* title : { "Settings", "Full screen (F11)" }) CHECK (findTitled (m, title) != nullptr);
    m.showPage ("Home");
    if (auto* b = dynamic_cast<juce::Button*> (findTitled (m, "Settings")))
    {
        b->onClick();
        CHECK (m.currentPage() == "Settings");
    }

    // ---- favourites
    const juce::File fav ("C:\\Songs\\Mine.loopblade");
    s.setFavouriteSong (fav, true);
    s.setFavouriteSong (fav, true);
    CHECK (s.favouriteSongs().size() >= 1 && s.isFavouriteSong (fav));
    s.setFavouriteSong (fav, false);
    CHECK (! s.isFavouriteSong (fav));
    s.setFavouriteFriendSong ({ "code", "id", "A\tsong\n", "A friend" }, true);
    CHECK (s.favouriteFriendSongs().size() == 1 && s.favouriteFriendSongs()[0].title == "Asong");
    s.setFavouriteFriendSong ({ "code", "id", "", "" }, false);
    CHECK (s.favouriteFriendSongs().empty());
    m.showPage ("Home");
    m.finishAnimation();
    pump (40);
    shot (m, "home-favourites");

    // ---- exporting from bar to bar
    s.newProject (Project::houseTemplate());
    s.doc.edit ("long", [] (Project& p) { p.lanes[0].clips.push_back (p.makePatternClip (p.patterns[0]->id, p.barLength() * 30)); });
    m.exportDialog();
    pump (60);
    shot (m, "export");
    auto* a = dynamic_cast<juce::Slider*> (findTitled (m, "First bar"));
    auto* b = dynamic_cast<juce::Slider*> (findTitled (m, "Last bar"));
    CHECK (a != nullptr && b != nullptr);
    if (a != nullptr && b != nullptr)
    {
        CHECK (a->getValue() == 1 && b->getValue() >= 31);
        a->setValue (9, juce::sendNotificationSync);
        b->setValue (24, juce::sendNotificationSync);
        pump (20);
        auto* part = dynamic_cast<juce::ComboBox*> (findTitled (m, "Which part"));
        CHECK (part != nullptr && part->getSelectedId() == 3);
        b->setValue (4, juce::sendNotificationSync);      // before the start: the start goes along
        CHECK (a->getValue() == 4 && b->getValue() == 4);
        if (part != nullptr) part->setSelectedId (1, juce::sendNotificationSync);
        CHECK (a->getValue() == 1 && b->getValue() >= 31);
    }
    if (auto* what = dynamic_cast<juce::ComboBox*> (findTitled (m, "What to write"))) what->setSelectedItemIndex (2, juce::sendNotificationSync);
    pump (30);
    shot (m, "export-stems");
    m.closeOverlay();

    // ---- capturing
    m.showPage ("Sampler");
    m.finishAnimation();
    if (auto* from = findButton (m, "Sample"))
    {
        from->setToggleState (true, juce::dontSendNotification);
        from->onClick();
        pump (120);
        shot (m, "capture");
        m.setSize (1000, 640);
        pump (40);
        shot (m, "capture-small");
        m.setSize (1440, 860);
        for (auto* text : { "Last 1 bar", "Last 4 bars", "Hear", "Detect", "Song", "Clear" })
            if (auto* x = findButton (m, text))
                x->onClick();
            else
                CHECK (false);
        pump (20);
        from->setToggleState (false, juce::dontSendNotification);
        from->onClick();
    }
    else
        CHECK (false);

    // ---- the sample list
    m.showBrowser (true);
    pump (80);
    if (auto* box = dynamic_cast<juce::TextEditor*> (findTitled (m, "Search samples")))
        for (auto* text : { "kick -loop", "bpm:120-130", "key:Am", "clap|snap", "\"", "kind:bass", "" })
        {
            box->setText (text);
            pump (15);
        }
    if (auto* key = dynamic_cast<juce::ComboBox*> (findTitled (m, "Goes with a key")))
    {
        key->setSelectedId (19, juce::sendNotificationSync);
        pump (40);
        shot (m, "samples-in-key");
        key->setSelectedId (1, juce::sendNotificationSync);
    }
    else
        CHECK (false);
    m.showBrowser (false);
    s.newProject (Project::houseTemplate());
    folder.deleteRecursively();
    pump (40);
}

// LivePilot's commands, straight and over the wire.
void testLivePilot (MainComponent&, Studio& s)
{
    s.newProject (Project::blank());
    pump (60);
    LivePilotBridge bridge (s);
    const auto ask = [&] (const juce::String& type, const juce::String& params = "{}")
    {
        const auto r = bridge.handle (juce::JSON::parse ("{\"id\":\"7\",\"type\":\"" + type + "\",\"params\":" + params + "}"));
        CHECK (r["id"].toString() == "7");
        return r;
    };
    const auto good = [&] (const juce::String& type, const juce::String& params = "{}")
    {
        const auto r = ask (type, params);
        if (! (bool) r["ok"]) std::printf ("    %s: %s\n", type.toRawUTF8(), juce::JSON::toString (r["error"]).toRawUTF8());
        CHECK ((bool) r["ok"]);
        return r["result"];
    };
    const auto bad = [&] (const juce::String& type, const juce::String& params, const juce::String& code)
    {
        const auto r = ask (type, params);
        CHECK (! (bool) r["ok"]);
        CHECK (r["error"]["code"].toString() == code);
    };
    const auto names = good ("ping")["commands"];
    CHECK (names.size() > 80);
    good ("set_tempo", "{\"tempo\":140}");
    CHECK_NEAR (s.doc.get().bpm, 140, 0);
    s.doc.undo();
    CHECK (s.doc.get().bpm != 140);
    const int t = good ("create_midi_track", "{\"name\":\"Wub\",\"color_index\":3}")["index"];
    CHECK (good ("get_session_info")["tracks"][t]["name"].toString() == "Wub");
    good ("create_clip", "{\"track_index\":" + juce::String (t) + ",\"clip_index\":1,\"length\":4}");
    const auto at = "\"track_index\":" + juce::String (t) + ",\"clip_index\":1";
    const auto added =
        good ("add_notes", "{" + at + ",\"notes\":[{\"pitch\":36,\"start_time\":0,\"duration\":1,\"velocity\":127},{\"pitch\":48,\"start_time\":5.5,\"duration\":0.5}]}");
    CHECK_NEAR ((double) added["loop_end_extended_to"], 8, 0);
    auto notes = good ("get_notes", "{" + at + "}")["notes"];
    CHECK (notes.size() == 2 && (int) notes[0]["pitch"] == 36);
    CHECK_NEAR ((double) notes[0]["velocity"], 127, 0.01);
    CHECK_NEAR ((double) notes[1]["start_time"], 5.5, 1e-9);
    const auto second = notes[1]["note_id"].toString();
    good ("remove_notes", "{" + at + ",\"from_time\":0,\"time_span\":1}");
    CHECK (good ("get_notes", "{" + at + "}")["notes"][0]["note_id"].toString() == second);      // the same number still
    good ("modify_notes", "{" + at + ",\"modifications\":[{\"note_id\":" + second + ",\"pitch\":50,\"velocity\":64}]}");
    good ("transpose_notes", "{" + at + ",\"semitones\":2}");
    notes = good ("get_notes", "{" + at + "}")["notes"];
    CHECK (notes.size() == 1 && (int) notes[0]["pitch"] == 52);
    good ("duplicate_clip", "{" + at + ",\"target_track\":" + juce::String (t) + ",\"target_clip\":2}");
    good ("remove_notes", "{" + at + "}");
    CHECK (good ("get_notes", "{\"track_index\":" + juce::String (t) + ",\"clip_index\":2}")["notes"].size() == 1);      // a copy of its own
    // volume as Live has it
    const auto tr = "\"track_index\":" + juce::String (t);
    for (double v : { 0.0, 0.1, 0.4, 0.6, 0.85, 1.0 }) CHECK_NEAR ((double) good ("set_track_volume", "{" + tr + ",\"volume\":" + juce::String (v) + "}")["volume"], v, 0.002);
    good ("set_track_volume", "{" + tr + ",\"volume\":0.85}");
    const auto id = s.doc.get().channels.back().track;
    CHECK_NEAR (s.doc.get().track (id)->gain, 1, 1e-4);
    good ("set_track_pan", "{" + tr + ",\"pan\":-0.5}");
    // devices
    auto d = good ("find_and_load_device", "{" + tr + ",\"device_name\":\"EQ Eight\"}");
    const auto dev = tr + ",\"device_index\":" + d["device_index"].toString();
    const auto params = good ("get_device_parameters", "{" + dev + "}")["parameters"];
    CHECK (params.size() > 3);
    const double top = params[1]["max"];
    CHECK_NEAR ((double) good ("set_device_parameter", "{" + dev + ",\"parameter_name\":\"" + params[1]["name"].toString() + "\",\"value\":" + juce::String (top) + "}")["value"],
                top, 1e-3);
    bad ("set_device_parameter", "{" + dev + ",\"parameter_index\":1,\"value\":1e8}", "INVALID_PARAM");
    good ("toggle_device", "{" + dev + ",\"active\":false}");
    good ("find_and_load_device", "{" + tr + ",\"device_name\":\"Growl\",\"allow_duplicate\":true}");
    CHECK (good ("get_track_info", "{" + tr + "}")["devices"][0]["name"].toString().containsIgnoreCase ("growl"));
    good ("delete_device", "{" + dev + "}");
    good ("create_return_track");
    good ("set_track_send", "{" + tr + ",\"send_index\":0,\"value\":0.85}");
    CHECK_NEAR ((double) good ("get_track_info", "{" + tr + "}")["sends"][0]["value"], 0.85, 0.001);
    // arrangement, scenes, markers
    const auto ar = good ("create_native_arrangement_clip", "{" + tr + ",\"start_time\":16,\"length\":8,\"name\":\"Drop\"}");
    const auto cl = tr + ",\"clip_index\":" + ar["clip_index"].toString();
    good ("add_arrangement_notes", "{" + cl + ",\"notes\":[{\"pitch\":40,\"start_time\":1,\"duration\":1}]}");
    CHECK (good ("get_arrangement_notes", "{" + cl + "}")["notes"].size() == 1);
    good ("set_arrangement_automation", "{" + cl + ",\"parameter_type\":\"volume\",\"points\":[{\"time\":0,\"value\":0},{\"time\":4,\"value\":0.85}]}");
    CHECK (good ("get_arrangement_clips", "{" + tr + "}")["clips"].size() == 1);
    const int scene = good ("create_scene", "{\"index\":0}")["index"];
    CHECK_EQ (scene, 0);
    CHECK (good ("get_clip_info", "{\"track_index\":" + juce::String (t) + ",\"clip_index\":2}")["is_midi_clip"]);      // moved down by one
    good ("duplicate_scene", "{\"scene_index\":2}");
    good ("delete_scene", "{\"scene_index\":0}");
    good ("get_scene_matrix");
    good ("jump_to_time", "{\"beat_time\":8}");
    good ("search_browser", "{\"path\":\"plugins\",\"max_results\":5}");
    good ("get_browser_tree");
    good ("get_mix_snapshot");
    good ("get_master_track");
    good ("get_track_info", "{\"track_index\":-1}");
    good ("get_track_info", "{\"track_index\":-1000}");
    // what is wrong is said, and changes nothing
    const auto revision = s.doc.getRevision();
    bad ("freeze_everything", "{}", "NOT_FOUND");
    bad ("get_track_info", "{\"track_index\":999}", "INDEX_ERROR");
    bad ("get_track_info", "{\"track_index\":-2000000}", "INDEX_ERROR");
    bad ("get_track_info", "{}", "INVALID_PARAM");
    bad ("get_track_info", "{\"track_index\":[1]}", "INVALID_PARAM");
    bad ("set_tempo", "{\"tempo\":1e300}", "INVALID_PARAM");
    bad ("add_notes", "{" + tr + ",\"clip_index\":0,\"notes\":[]}", "INVALID_PARAM");
    bad ("load_browser_item", "{" + tr + ",\"uri\":\"loopblade:sample:C%3A%5CWindows%5Cwin.ini\"}", "NOT_FOUND");
    CHECK_EQ (s.doc.getRevision(), revision);
    // every command with nonsense: an answer each time, and a song that still holds together
    juce::Random dice (5);
    for (int k = 0; k < 4000; ++k)
    {
        const juce::String n = names[dice.nextInt (names.size())].toString();
        if (n == "start_recording") continue;
        const auto v = [&]() -> juce::String
        {
            switch (dice.nextInt (8))
            {
                case 0: return juce::String (dice.nextInt (6) - 2);
                case 1: return juce::String (dice.nextDouble() * 20 - 2);
                case 2: return "\"x\"";
                case 3: return "null";
                case 4: return "[]";
                case 5: return "[{\"pitch\":60,\"start_time\":1,\"duration\":1,\"note_id\":3,\"time\":2,\"value\":0.5}]";
                case 6: return "-1e99";
                default: return "true";
            }
        };
        juce::String ps;
        for (auto* key : { "track_index", "clip_index", "clip_slot_index", "scene_index",   "device_index", "parameter_index", "value",          "volume",
                           "pan",         "notes",      "note_ids",        "modifications", "length",       "start_time",      "name",           "index",
                           "tempo",       "semitones",  "target_track",    "target_clip",   "send_index",   "points",          "parameter_type", "grid",
                           "enabled",     "beat_time",  "loop_length",     "numerator",     "denominator",  "color_index",     "mute",           "active" })
            if (dice.nextInt (3) > 0)
                ps << (ps.isEmpty() ? "" : ",") << "\"" << key << "\":" << (dice.nextInt (3) > 0 && juce::String (key).contains ("index") ? juce::String (dice.nextInt (4)) : v());
        ask (n, "{" + ps + "}");
        if (k % 100 == 0)
        {
            auto p = s.doc.get();
            CHECK (validate (p).isEmpty());
            pump (3);
        }
    }
    s.stop();
    // ---- over the wire
    s.newProject (Project::blank());
    pump (40);
    CHECK (bridge.start (9881).isEmpty());
    std::atomic<int> right { 0 }, hung { 0 };
    std::atomic<bool> over { false };
    std::thread other (
        [&]
        {
            juce::StreamingSocket a;
            if (! a.connect ("127.0.0.1", 9881, 2000)) return;
            juce::String back;
            const auto line = [&] (const juce::String& text)
            {
                a.write (text.toRawUTF8(), (int) text.getNumBytesAsUTF8());
                back.clear();
                char b[4096];
                while (! back.containsChar (10))
                {
                    if (a.waitUntilReady (true, 4000) != 1) return;
                    const int n = a.read (b, sizeof (b) - 1, false);
                    if (n <= 0) return;
                    back += juce::String::fromUTF8 (b, n);
                }
            };
            line ("{\"id\":\"a\",\"type\":\"pi");      // in pieces
            line ("ng\"}\n");
            for (int i = 0; i < 50; ++i)
            {
                line ("{\"id\":\"b" + juce::String (i) + "\",\"type\":\"set_tempo\",\"params\":{\"tempo\":" + juce::String (100 + i) + "}}\n");
                const auto r = juce::JSON::parse (back);
                right += r["id"].toString() == "b" + juce::String (i) && (bool) r["ok"];
            }
            line ("{broken\n");
            right += juce::JSON::parse (back)["error"]["code"].toString() == "INVALID_PARAM";
            // a web page
            juce::StreamingSocket w;
            if (w.connect ("127.0.0.1", 9881, 2000))
            {
                const juce::String post = "POST / HTTP/1.1\r\nHost: localhost\r\n\r\n{\"id\":\"x\",\"type\":\"set_tempo\",\"params\":{\"tempo\":66}}\n";
                w.write (post.toRawUTF8(), (int) post.getNumBytesAsUTF8());
                char b[64];
                hung = w.waitUntilReady (true, 2000) == 1 && w.read (b, 64, false) <= 0;
            }
            over = true;
        });
    for (int i = 0; i < 2000 && ! over; ++i) pump (5);
    other.join();
    CHECK_EQ (right.load(), 51);
    CHECK_EQ (hung.load(), 1);
    CHECK_NEAR (s.doc.get().bpm, 149, 0);
    bridge.stop();
    s.newProject (Project::houseTemplate());
    pump (50);
}

// Random use: mouse on the grids, the pad, keys, edits, undo, launching, while an audio thread plays.
void monkey (MainComponent& m, Studio& s, double seconds)
{
    s.newProject (Project::houseTemplate());
    std::atomic<bool> quit { false };
    std::atomic<int> bad { 0 }, blocks { 0 };
    std::thread audio (
        [&]
        {
            juce::AudioBuffer<float> out (2, 512);
            while (! quit)
            {
                s.engine.process (nullptr, 0, out.getArrayOfWritePointers(), 2, 256);
                const float peak = out.getMagnitude (0, 256);
                if (! std::isfinite (peak) || peak > 2) ++bad;
                ++blocks;
                juce::Thread::sleep (2);
            }
        });
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) (seconds * 1000);
    int acts = 0;
    const auto pages = juce::StringArray { "Home", "Arsenal", "Rack", "Playlist", "Session", "Mixer" };
    const auto start = memory();
    juce::int64 settled = 0;
    while (juce::Time::getMillisecondCounter() < until)
    {
        ++acts;
        juce::PopupMenu::dismissAllActiveMenus();
        if (m.hasOverlay()) m.closeOverlay();
        switch (rnd.nextInt (12))
        {
            case 0: m.showPage (pages[rnd.nextInt (pages.size())]); break;
            case 1: m.finishAnimation(); break;
            case 2: s.doc.undo(); break;
            case 3: s.doc.redo(); break;
            case 4: s.launchScene (rnd.nextInt (6)); break;
            case 5: s.togglePlay(); break;
            case 6:
                // not on Home, whose tiles open dialogs of Windows' own
                if (m.currentPage() != "Home" && m.currentPage() != "Arsenal")
                    for (int i = 0; i < 10; ++i) m.padButton ((PadButton) ((int) PadButton::up + rnd.nextInt (4)), true, false);
                break;
            case 7: m.setSize (1000 + rnd.nextInt (1200), 640 + rnd.nextInt (600)); break;
            default:
            {
                std::vector<juce::Component*> grids;
                for (auto* c : Navigator::candidates (m))
                    if (c->isShowing() || c->isVisible())
                        if (const auto t = c->getTitle(); (t == "Channel rack" || t == "Piano roll" || t == "Playlist" || t == "Session") && c->getProperties().contains ("nav"))
                            grids.push_back (c);
                if (grids.empty()) break;
                auto& c = *grids[(size_t) rnd.nextInt ((int) grids.size())];
                auto point = [&] { return juce::Point<int> (rnd.nextInt (std::max (1, c.getWidth())), rnd.nextInt (std::max (1, c.getHeight()))); };
                int mods = rnd.nextInt (8) == 0 ? (int) juce::ModifierKeys::rightButtonModifier : (int) juce::ModifierKeys::leftButtonModifier;
                if (rnd.nextInt (5) == 0) mods |= juce::ModifierKeys::ctrlModifier;
                if (rnd.nextInt (5) == 0) mods |= juce::ModifierKeys::shiftModifier;
                if (rnd.nextInt (5) == 0) mods |= juce::ModifierKeys::altModifier;
                if (rnd.nextBool())
                    click (c, point(), juce::ModifierKeys (mods));
                else
                    drag (c, point(), point(), juce::ModifierKeys (mods));
                if (rnd.nextInt (4) == 0)
                {
                    juce::MouseWheelDetails w {};
                    w.deltaY = rnd.nextFloat() * 2 - 1;
                    c.mouseWheelMove (mouse (c, point(), point(), juce::ModifierKeys (rnd.nextInt (3) == 0 ? juce::ModifierKeys::ctrlModifier : 0)), w);
                }
                for (auto k : { juce::KeyPress::deleteKey, juce::KeyPress::upKey })
                    if (rnd.nextInt (20) == 0) c.keyPressed (juce::KeyPress (k));
            }
        }
        if (acts % 5 == 0) pump (5);
        if (acts % 40 == 0) m.createComponentSnapshot (m.getLocalBounds(), true, 0.5f);
        if (acts % 100 == 0)
        {
            Project copy = s.doc.get();
            CHECK (validate (copy).isEmpty());
            CHECK (fromText ({ toText (copy).toRawUTF8(), toText (copy).getNumBytesAsUTF8() }).ok);
        }
        if (settled == 0 && juce::Time::getMillisecondCounter() + (juce::uint32) (seconds * 700) > until) settled = memory();
        if (s.doc.get().channels.empty()) s.newProject (Project::houseTemplate());
    }
    juce::PopupMenu::dismissAllActiveMenus();
    quit = true;
    audio.join();
    CHECK_EQ (bad.load(), 0);
    std::printf ("[%d actions, %d blocks, memory %d -> %d -> %d MB] ", acts, blocks.load(), (int) (start >> 20), (int) (settled >> 20), (int) (memory() >> 20));
    CHECK (memory() - settled < (200LL << 20));
    size_t clips = 0;
    for (auto& l : s.doc.get().lanes) clips += l.clips.size();
    // what the song and its undo history held comes back when they go
    const auto full = memory();
    s.newProject (Project::houseTemplate());
    for (int i = 0; i < 20; ++i) pump (50);
    std::printf ("[%d lanes, %d clips; a new song: %d -> %d MB] ", (int) s.doc.get().lanes.size(), (int) clips, (int) (full >> 20), (int) (memory() >> 20));
#ifdef _DEBUG
    _CrtMemState st {};
    _CrtMemCheckpoint (&st);
    std::printf ("[live on the heap: %d blocks, %.2f MB] ", (int) st.lCounts[_NORMAL_BLOCK], (double) st.lSizes[_NORMAL_BLOCK] / 1048576);
#endif
    m.setSize (1440, 860);
}
// The program with the library of whoever runs this, as it would be used: how long does the window ever stand still? Songs are only read.
int realLife()
{
    const auto clock = [] { return juce::Time::getMillisecondCounterHiRes(); };
    dataFolder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("loopblade-real");
    dataFolder.deleteRecursively();
    const double t0 = clock();
    Studio s (dataFolder, juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (kProgram), false);
    s.settings.setValue ("toured", true);
    s.settings.setValue ("allBlades", true);
    const double t1 = clock();
    juce::DocumentWindow host ("test", juce::Colours::black, 0, false);
    MainComponent m (s);
    m.social().loopbackOnly = true;
    m.setSize (1920, 1000);
    m.setVisible (true);
    m.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    m.setTopLeftPosition (-4000, 0);
    std::printf ("studio %.0f ms, window %.0f ms\n", t1 - t0, clock() - t1);
    double worst = 0;
    const auto phase = [&] (const char* name, double seconds, const std::function<void()>& f, const std::function<bool()>& until = {})
    {
        double longest = 0, busy = 0, total = 0;
        int late = 0;
        const double began = clock();
        double t = began;
        if (f) f();
        const double first = clock() - t;
        longest = first;
        while (clock() - began < seconds * 1000 && ! (until && until()))
        {
            t = clock();
            pump (4);
            const double d = clock() - t - 4;
            longest = std::max (longest, d);
            busy += std::max (0.0, d);
            late += d > 33;
            total += d + 4;
        }
        std::printf ("%-44s first %6.1f ms, longest %6.1f ms, over 33 ms: %d, busy %4.1f%%, %.1f s\n", name, first, longest, late, busy / std::max (1.0, total) * 100,
                     (clock() - began) / 1000);
        std::fflush (stdout);
        worst = std::max (worst, longest);
    };
    s.library.start (PluginLibrary::defaultFolders());
    phase ("plug-ins are looked for", 90, {}, [&] { return ! s.library.isScanning(); });
    auto& booth = *s.booth;
    phase ("rekordbox collection is read", 8, [&] { booth.importRekordbox (juce::File()); }, [&] { return booth.collection() != nullptr; });
    phase ("CD Blade opens, songs are found", 8, [&] { m.showPage ("CD Blade"); });
    std::printf ("%d songs\n", (int) booth.songs().size());
    phase ("songs are listened to", 12, {});
    booth.stopAnalysing();
    pump (3000);
    phase ("idle in CD Blade", 4, {});
    auto* box = dynamic_cast<juce::TextEditor*> (findTitled (m, "Search songs"));
    phase ("typing in the search", 2,
           [&]
           {
               if (box != nullptr) box->setText ("house bpm:120-128", true);
           });
    if (box != nullptr) box->setText ({}, true);
    for (auto* v : { "View: Library", "View: Keys", "View: Play" })
        phase (v, 2,
               [&]
               {
                   if (auto* b = dynamic_cast<juce::Button*> (findTitled (m, v))) b->onClick();
               });
    phase ("a favourite is chosen", 1, [&] { booth.setStar (booth.songs().front().path, true); });
    phase ("what is known is saved", 1, [&] { booth.save(); });
    // two songs, every deck effect, as a sound card would ask for them
    std::atomic<bool> quit { false };
    std::vector<double> blocks;
    std::thread card;
    if (booth.songs().size() > 60)
    {
        phase (
            "two songs are loaded", 20,
            [&]
            {
                booth.load (0, juce::File (booth.songs()[20].path));
                booth.load (1, juce::File (booth.songs()[50].path));
            },
            [&] { return booth.decks.track (0) != nullptr && booth.decks.track (1) != nullptr; });
        booth.decks.deck[0].tempo = 0.4f;
        booth.decks.deck[1].tempo = -0.3f;
        booth.decks.send (0, DeckAct::play);
        booth.decks.send (1, DeckAct::play);
        booth.decks.fxOn = true;
        card = std::thread (
            [&]
            {
                juce::AudioBuffer<float> out (2, 256);
                double due = clock();
                while (! quit)
                {
                    out.clear();
                    const double b = clock();
                    booth.decks.process (out.getArrayOfWritePointers(), 2, 256);
                    blocks.push_back (clock() - b);
                    due += 256 / 48.0;
                    while (clock() < due) juce::Thread::sleep (1);
                }
            });
        phase ("both play, Play view", 6, {});
        phase ("both play, songs are listened to", 8, [&] { booth.analyseAll(); });
        booth.stopAnalysing();
        quit = true;
        card.join();
        std::sort (blocks.begin(), blocks.end());
        if (! blocks.empty())
            std::printf ("deck blocks of 5.3 ms: middle %.2f ms, 99%% %.2f ms, longest %.2f ms\n", blocks[blocks.size() / 2], blocks[blocks.size() * 99 / 100], blocks.back());
        for (int d = 0; d < 2; ++d) booth.eject (d);
    }
    // the song itself plays, with effects that work hard, as a sound card would ask for it
    {
        s.newProject (Project::houseTemplate());
        const auto& pr = s.doc.get();
        for (size_t i = 1; i < pr.tracks.size(); ++i)
        {
            s.addEffect (pr.tracks[i].id, DeviceKind::core);
            s.addEffect (pr.tracks[i].id, DeviceKind::tune);
        }
        pump (300);
        s.togglePlay();
        std::atomic<bool> stop { false };
        std::vector<double> took;
        std::thread engineCard (
            [&]
            {
                juce::AudioBuffer<float> o (2, 256);
                const float* none[] = { nullptr };
                double due = clock();
                while (! stop)
                {
                    float* to[] = { o.getWritePointer (0), o.getWritePointer (1) };
                    const double b = clock();
                    s.engine.process (none, 0, to, 2, 256);
                    took.push_back (clock() - b);
                    due += 256 / 48.0;
                    while (clock() < due) juce::Thread::sleep (1);
                }
            });
        for (auto* n : { "Playlist", "Mixer", "Rack", "Session" }) phase ((juce::String ("song plays, ") + n).toRawUTF8(), 2, [&] { m.showPage (n); });
        stop = true;
        engineCard.join();
        s.stop();
        std::sort (took.begin(), took.end());
        if (! took.empty()) std::printf ("song blocks of 5.3 ms: middle %.2f ms, 99%% %.2f ms, longest %.2f ms\n", took[took.size() / 2], took[took.size() * 99 / 100], took.back());
    }
    for (auto& n : m.pageNames())
    {
        phase (("to " + n).toRawUTF8(), 1.2, [&] { m.showPage (n); });
        const double t = clock();
        for (int i = 0; i < 6; ++i) m.createComponentSnapshot (m.getLocalBounds(), true, 1.0f);
        std::printf ("      drawn in %.1f ms\n", (clock() - t) / 6);
    }
    phase ("idle on Home", 4, [&] { m.showPage ("Home"); });
    std::printf ("longest stand-still %.1f ms\n", worst);
    m.removeFromDesktop();
    return 0;
}
}

#if JUCE_MAC
#include <objc/message.h>
#include <objc/runtime.h>
// A test started from a script has not told macOS it is an ordinary program with windows, as one started from the
// Finder has, and macOS will not put it in front until it does. Said here in C++, to keep the tests free of Objective-C.
// The pointer is moved first: on a Mac nobody sits at it rests in the top left corner, on the Apple menu, and a save
// panel's own pretend click then opened that menu and never came back.
static void becomeAnOrdinaryProgram()
{
    const auto screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->totalArea;
    juce::Desktop::setMousePosition ({ screen.getX() + 1, screen.getY() + screen.getHeight() * 3 / 4 });
    const auto app = reinterpret_cast<id (*) (Class, SEL)> (objc_msgSend) (objc_getClass ("NSApplication"), sel_registerName ("sharedApplication"));
    reinterpret_cast<void (*) (id, SEL, long)> (objc_msgSend) (app, sel_registerName ("setActivationPolicy:"), 0);      // 0: a regular program
    reinterpret_cast<void (*) (id, SEL)> (objc_msgSend) (app, sel_registerName ("finishLaunching"));
}

// JUCE closes a menu as soon as its program is not the one in front, and on a shared Mac other things step in front
// while the tests run: asked for again, five times a second, whenever it has been lost.
struct KeepInFront final : juce::Timer
{
    KeepInFront() { startTimer (200); }
    void timerCallback() override
    {
        if (! juce::Process::isForegroundProcess()) juce::Process::makeForegroundProcess();
    }
};
#endif

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juce;
#if JUCE_MAC
    becomeAnOrdinaryProgram();
    const KeepInFront keepInFront;
    // a program started from a shell is in nobody's front row on a Mac: its menus close at once and its timers are slowed
    juce::Process::makeForegroundProcess();
#endif
    if (argc > 1 && juce::String (argv[1]) == "real") return realLife();
    outFolder = juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "shots");
    outFolder.createDirectory();
    const double seconds = argc > 2 ? juce::String (argv[2]).getDoubleValue() : 20;
    dataFolder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("loopblade-windowtest");
    dataFolder.deleteRecursively();
    {
        const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (kProgram);
        Studio s (dataFolder, exe, false);
        s.settings.setValue ("toured", true);
        s.settings.setValue ("allBlades", true);      // every blade, as the checks that click them expect; the two-blade loop has its own
        s.library.start (PluginLibrary::defaultFolders());
        juce::DocumentWindow host ("test", juce::Colours::black, 0, false);
        MainComponent m (s);
        CHECK (s.library.apart == PluginLibrary::Apart::all);
        m.social().loopbackOnly = true;
        m.setSize (1440, 860);
        m.setVisible (true);
        m.addToDesktop (juce::ComponentPeer::windowIsTemporary);
        m.setTopLeftPosition (-4000, 0);      // real, but out of the user's way
        pump (200);
        while (s.library.isScanning()) pump (200);
        pump (300);
        std::printf ("%d plug-ins known\n", (int) s.library.entries().size());
        // a third argument runs only the checks whose names have it in them
        const juce::String only = argc > 3 ? juce::String (argv[3]) : juce::String();
        auto run = [&only] (const char* name, const std::function<void()>& f)
        {
            if (only.isNotEmpty() && ! juce::String (name).containsIgnoreCase (only)) return;
            const int before = failures;
            const double t = juce::Time::getMillisecondCounterHiRes();
            std::printf ("%-34s", name);
            std::fflush (stdout);
            closeLeftovers();      // each check starts with nothing an earlier one left open
            f();
            // the heap after each: damage shows in the check that did it, not in a later one that happens to free memory
#ifdef _WIN32
            HANDLE heaps[64];
            const DWORD count = GetProcessHeaps (64, heaps);
            for (DWORD i = 0; i < std::min<DWORD> (count, 64); ++i)
                if (! HeapValidate (heaps[i], 0, nullptr))
                {
                    std::printf (" [HEAP DAMAGED]");
                    ++failures;
                    break;
                }
#endif
            std::printf (" %s %.0f ms\n", failures == before ? "ok" : "FAIL", juce::Time::getMillisecondCounterHiRes() - t);
            std::fflush (stdout);
        };
        run ("pages", [&] { testPages (m); });
        run ("rack and piano roll", [&] { testRack (m, s); });
        run ("playlist", [&] { testPlaylist (m, s); });
        run ("fades", [&] { testFades (m, s); });
        run ("clip section, groove, library, count-in", [&] { testClipAndGroove (m, s); });
        run ("moving between sections", [&] { testSlides (m, s); });
        run ("sections do not disturb each other", [&] { testSectionsApart (m, s); });
        run ("freezing, bouncing, dragging", [&] { testFreezeAndDrops (m, s); });
        run ("the ten", [&] { testTen (m, s); });
        run ("CD Blade, capture, export, favourites, dragging", [&] { testNewest (m, s); });
        run ("LivePilot", [&] { testLivePilot (m, s); });
        run ("party pop-up", [&] { testPopup (m); });
        run ("dialogs, tour, helper, settings", [&] { testDialogs (m, s); });
        run ("controller", [&] { testController (m, s); });
        run ("Bluetooth filter", [] { testBluetooth(); });
        run ("MIDI surfaces", [&] { testSurfaces (s); });
        run ("packs", [&] { testPacks (s); });
        run ("projects", [&] { testProjects (m, s); });
        run ("social", [&] { testSocial (m, s); });
        run ("themes and accessibility", [&] { testThemes (m, s); });
        run ("hover information", [&] { testInfo (m); });
        run ("drawing speed", [&] { testSpeed (m, s); });
        run ("two blades in a loop", [&] { testBladeLoop (m, s); });
        run ("foundation: card, opening, history", [&] { testFoundation (m, s); });
        run ("plug-ins: windows, tags, CPU", [&] { testPlugins (m, s); });
        run ("notes: drums, chords and the arrangement", [&] { testNotesFlow (m, s); });
        run ("session: jam, record, warp, racks, comping", [&] { testSessionFlow (m, s); });
        run ("mixer: duck in three clicks, width, folds, returns, writing", [&] { testMixerFlow (m, s); });
        run ("workflow: windows on other screens, kept with the song; keys; collections", [&] { testWorkflow (m, s); });
        run ("retro themes: switched live, nothing keeps the old colours", [&] { testRetroThemes (m, s); });
        run ("motion: automation made for you", [&] { testMotion (m, s); });
        run ("controllers: MiniLab 3 pads, LivePilot, OSC", [&] { testControllers (m, s); });
        run ("copilot: a bassline typed, played, undone; MCP", [&] { testCopilot (m, s); });
        run ("polish: sample song, performance pass, crash notice", [&] { testPolish (m, s); });
        run ("LivePilot default: off when new, kept for older settings", [] { testLivePilotDefault(); });
        for (int i = 0; i < 4; ++i) run ("random use", [&] { monkey (m, s, seconds / 4); });
        m.removeFromDesktop();
    }
    {
        // a second start: the list comes from disk, after the pages exist
        Studio s (dataFolder, juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (kProgram), false);
        MainComponent m (s);
        m.setSize (1440, 860);
        s.library.start (PluginLibrary::defaultFolders());
        pump (200);
        m.showPage ("Arsenal");
        m.finishAnimation();
        pump (100);
        shot (m, "second-start");
        CHECK (! s.library.entries().empty());
        auto* grid = findTitled (m, "Plug-ins");
        CHECK (grid != nullptr && grid->getHeight() > 600);
        CHECK (dynamic_cast<NavClient*> (grid) != nullptr && ! dynamic_cast<NavClient*> (grid)->navBounds().isEmpty());
        // every plug-in has a type, a symbol that draws and words for hovering
        auto picture = [] (const juce::String& glyph)
        {
            juce::Image im (juce::Image::ARGB, 40, 40, true);
            juce::Graphics g (im);
            drawGlyph (g, glyph, { 0, 0, 40, 40 }, juce::Colours::white);
            return im;
        };
        auto same = [] (const juce::Image& a, const juce::Image& b)
        {
            for (int y = 0; y < a.getHeight(); ++y)
                for (int x = 0; x < a.getWidth(); ++x)
                    if (a.getPixelAt (x, y) != b.getPixelAt (x, y)) return false;
            return true;
        };
        const auto fallback = picture ("no such symbol");
        std::map<juce::String, int> drawn;
        for (auto& gname : allGlyphs())
        {
            const bool own = ! same (picture (gname), fallback);
            if (! own) std::printf ("    symbol %s draws nothing of its own\n", gname.toRawUTF8());
            CHECK (own);
        }
        for (auto& e : s.library.entries())
        {
            const auto l = lookFor (e.desc.name, e.desc.manufacturerName, e.desc.category, e.desc.isInstrument);
            CHECK (l.description.isNotEmpty() && allGlyphs().contains (l.glyph));
        }
        for (auto& k : allKinds())
            if (k.kind != DeviceKind::none && k.kind != DeviceKind::plugin)
            {
                const auto l = lookFor (k.kind);
                if (l.glyph == "dot") std::printf ("    %s has no symbol\n", k.name);
                CHECK (l.glyph != "dot" && l.description.isNotEmpty());
            }
        if (auto* tc = dynamic_cast<juce::TooltipClient*> (grid))
        {
            auto* nc = dynamic_cast<NavClient*> (grid);
            const auto centre = nc->navBounds().getCentre();
            grid->mouseMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), centre.toFloat(), {}, 0, 0, 0, 0, 0, grid, grid, juce::Time::getCurrentTime(),
                                               centre.toFloat(), juce::Time::getCurrentTime(), 1, false));
            CHECK (tc->getTooltip().contains ("\n"));
        }
        CHECK (findTitled (m, "Types") != nullptr);
    }
    dataFolder.deleteRecursively();
    std::printf ("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
