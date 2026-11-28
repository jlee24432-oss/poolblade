// The sampler section: take a recording apart, cut it up, find what goes with it, and make something of it.
#include "Engine/KeyEar.h"
#include "App/Pages.h"
#include "Engine/Chop.h"
#include "Host/Separate.h"
#include <set>

namespace lb
{
namespace
{
// One recording being worked on. Outlives the page, so that a change of theme loses nothing.
struct Bench
{
    juce::String file, original;
    std::vector<double> cuts;
    double from = 0, to = 0, bpm = 0;
    KeyGuess key;
    std::vector<std::pair<juce::String, juce::String>> stems;      // name, file
    std::vector<Part> parts;
    int slice = 0;
    Id kit = 0;
};
Bench& bench()
{
    static Bench b;
    return b;
}

struct StemJob
{
    std::thread thread;
    std::atomic<float> progress { 0 };
    std::atomic<bool> stop { false }, done { false };
    std::atomic<const char*> what { "" };
    juce::String file, error, engine;
    std::vector<std::pair<juce::String, juce::String>> made;
    ~StemJob()
    {
        stop = true;
        if (thread.joinable()) thread.join();
    }
};

class ChopView final : public juce::Component, public NavClient, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget
{
public:
    ChopView (Studio& s) : studio (s)
    {
        markNav (*this);
        getProperties().set ("navFirst", true);
        setTitle ("Waveform");
        setInfo (*this, "The recording and its slices. Click one to hear it, drag an edge, double-click to add an edge, right-click to remove one. The wheel zooms.");
    }
    std::function<void()> onEdit;
    std::function<void (int)> onPlay;
    std::function<void (juce::File)> onDrop;
    AssetPtr asset;
    double seen = 1, left = 0;      // seconds

    double timeAt (int x) const { return left + (double) x / std::max (1, getWidth()) * seen; }
    float xOf (double t) const { return (float) ((t - left) / seen * getWidth()); }
    void fit()
    {
        left = 0;
        seen = asset ? std::max (0.05, asset->seconds()) : 1;
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, getLocalBounds().toFloat(), 6);
        const auto& b = bench();
        if (! asset)
        {
            g.setColour (col::textSoft);
            g.setFont (uiFont (17));
            g.drawFittedText (b.file.isEmpty() ? "Drop a song or a sample here, or press Samples." : "Loading...", getLocalBounds().reduced (30), juce::Justification::centred, 3);
            return;
        }
        const auto r = getLocalBounds().reduced (2).toFloat();
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (getLocalBounds().reduced (2));
        // slices by turns, the chosen one lit
        for (size_t i = 0; i < b.cuts.size(); ++i)
        {
            const double end = i + 1 < b.cuts.size() ? b.cuts[i + 1] : b.to;
            const auto area = juce::Rectangle<float> (xOf (b.cuts[i]), r.getY(), xOf (end) - xOf (b.cuts[i]), r.getHeight());
            g.setColour ((int) i == b.slice ? col::green.withAlpha (0.35f) : col::white.withAlpha (i % 2 == 0 ? 0.05f : 0.02f));
            g.fillRect (area);
        }
        const float mid = r.getCentreY(), half = r.getHeight() * 0.42f;
        const double per = seen * asset->rate / std::max (1, getWidth()) / AudioAsset::kPeakSize;
        const int total = (int) asset->peaks.size() / 2;
        for (int x = 0; x < getWidth(); ++x)
        {
            const double t = timeAt (x);
            const int k0 = (int) (t * asset->rate / AudioAsset::kPeakSize), k1 = std::max (k0 + 1, (int) (k0 + per));
            float lo = 0, hi = 0;
            for (int k = std::max (0, k0); k < std::min ({ k1, total, k0 + 400 }); ++k)
            {
                lo = std::min (lo, asset->peaks[(size_t) k * 2]);
                hi = std::max (hi, asset->peaks[(size_t) k * 2 + 1]);
            }
            const bool in = t >= b.from && t <= b.to;
            g.setColour (in ? col::greenLight : col::silverDark.withAlpha (0.5f));
            g.fillRect ((float) x, mid - hi * half, 1.0f, std::max (1.0f, (hi - lo) * half));
        }
        g.setFont (uiFont (12, true));
        for (size_t i = 0; i < b.cuts.size(); ++i)
        {
            const float x = xOf (b.cuts[i]);
            if (x < -30 || x > (float) getWidth()) continue;
            g.setColour (col::warn);
            g.fillRect (x - 0.5f, r.getY(), 1.5f, r.getHeight());
            const auto flag = juce::Rectangle<float> (x, r.getY(), 22, 15);
            const float room = i + 1 < b.cuts.size() ? xOf (b.cuts[i + 1]) - x : 99.0f;
            if (room < 14) continue;
            g.fillRect (flag.withWidth (std::min (22.0f, room)));
            g.setColour (col::themed (0xff070a0e));
            if (room >= 22) g.drawText (juce::String ((int) i + 1), flag, juce::Justification::centred);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        grabbed = -1;
        if (! asset) return;
        auto& b = bench();
        const double t = timeAt (e.x);
        for (size_t i = 0; i < b.cuts.size(); ++i)
            if (std::abs (xOf (b.cuts[i]) - (float) e.x) < 5) grabbed = (int) i;
        if (e.mods.isRightButtonDown())
        {
            if (grabbed > 0)
            {
                b.cuts.erase (b.cuts.begin() + grabbed);
                if (onEdit) onEdit();
            }
            grabbed = -1;
            return;
        }
        if (grabbed >= 0) return;
        for (size_t i = 0; i < b.cuts.size(); ++i)
            if (t >= b.cuts[i] && t < (i + 1 < b.cuts.size() ? b.cuts[i + 1] : b.to)) play ((int) i);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto& b = bench();
        // a slice pulled up or down out of the waveform goes wherever it is let go
        if (grabbed < 0 && asset && ! getLocalBounds().contains (e.getPosition()) && e.getDistanceFromDragStart() > 8 && b.slice < (int) b.cuts.size())
        {
            if (const auto f = sliceFile (b.slice); f != juce::File()) startDrag (studio, *this, "file:" + f.getFullPathName());
            return;
        }
        if (grabbed < 0 || grabbed >= (int) b.cuts.size() || ! asset) return;
        const auto i = (size_t) grabbed;
        const double lo = i > 0 ? b.cuts[i - 1] + 0.01 : 0.0, hi = (i + 1 < b.cuts.size() ? b.cuts[i + 1] : b.to) - 0.01;
        if (lo >= hi) return;
        b.cuts[i] = juce::jlimit (lo, hi, timeAt (e.x));
        if (i == 0) b.from = b.cuts[0];
        repaint();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        auto& b = bench();
        if (grabbed >= 0 && grabbed < (int) b.cuts.size() && asset && e.getDistanceFromDragStart() > 2)
        {
            if (! e.mods.isAltDown()) b.cuts[(size_t) grabbed] = std::max (grabbed > 0 ? b.cuts[(size_t) grabbed - 1] + 0.005 : 0.0, toQuiet (*asset, b.cuts[(size_t) grabbed]));
            if (onEdit) onEdit();
        }
        grabbed = -1;
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        auto& b = bench();
        if (! asset || (int) b.cuts.size() >= kMostCuts) return;
        const double t = toQuiet (*asset, timeAt (e.x));
        if (t <= b.from || t >= b.to) return;
        b.cuts.push_back (t);
        std::sort (b.cuts.begin(), b.cuts.end());
        if (onEdit) onEdit();
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (! asset) return;
        if (e.mods.isShiftDown())
            left -= w.deltaY * seen * 0.4;
        else
        {
            const double t = timeAt (e.x);
            seen = juce::jlimit (0.02, std::max (0.05, asset->seconds()), seen * std::exp (-w.deltaY * 1.2));
            left = t - (double) e.x / std::max (1, getWidth()) * seen;
        }
        left = juce::jlimit (0.0, std::max (0.0, asset->seconds() - seen), left);
        repaint();
    }
    void play (int i)
    {
        bench().slice = i;
        if (onPlay) onPlay (i);
        repaint();
    }
    bool navAction (NavAction a) override
    {
        auto& b = bench();
        const int n = (int) b.cuts.size();
        if (n == 0) return false;
        if (a == NavAction::left && b.slice > 0)
            play (b.slice - 1);
        else if (a == NavAction::right && b.slice + 1 < n)
            play (b.slice + 1);
        else if (a == NavAction::accept)
            play (std::min (b.slice, n - 1));
        else if (a == NavAction::alt && b.slice > 0 && b.slice < n)
        {
            b.cuts.erase (b.cuts.begin() + b.slice);
            b.slice = std::max (0, b.slice - 1);
            if (onEdit) onEdit();
        }
        else if (a == NavAction::menu && b.slice < n && n < kMostCuts)
        {
            const double end = b.slice + 1 < n ? b.cuts[(size_t) b.slice + 1] : b.to;
            b.cuts.insert (b.cuts.begin() + b.slice + 1, (b.cuts[(size_t) b.slice] + end) / 2);
            if (onEdit) onEdit();
        }
        else
            return false;
        return true;
    }
    juce::String navHint() const override { return "Left/Right Slice   A Play   X Join with the one before   Y Cut in two"; }
    bool isInterestedInDragSource (const SourceDetails& d) override { return isDrop (d.description, "file clip slot") && ! readDrop (studio, d.description).files.isEmpty(); }
    void itemDropped (const SourceDetails& d) override
    {
        if (const auto x = readDrop (studio, d.description); onDrop && ! x.files.isEmpty()) onDrop (juce::File (x.files[0]));
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override
    {
        return std::any_of (f.begin(), f.end(), [] (auto& x) { return isSoundFile (x); });
    }
    void filesDropped (const juce::StringArray& f, int, int) override
    {
        if (onDrop && ! f.isEmpty()) onDrop (juce::File (f[0]));
    }

    // one slice as a file of its own, made once
    juce::File sliceFile (int i)
    {
        auto& b = bench();
        if (! asset || i < 0 || i >= (int) b.cuts.size()) return {};
        const double end = i + 1 < (int) b.cuts.size() ? b.cuts[(size_t) i + 1] : b.to;
        const int from = juce::jlimit (0, asset->length(), (int) (b.cuts[(size_t) i] * asset->rate)),
                  n = juce::jlimit (0, asset->length() - from, (int) ((end - b.cuts[(size_t) i]) * asset->rate));
        if (n < 32) return {};
        const auto f = studio.projectFolder().getChildFile ("Audio").getChildFile ("Slices").getChildFile (
            juce::File::createLegalFileName (juce::File (asset->file).getFileNameWithoutExtension()).substring (0, 40) + " " + juce::String (from) + "-" + juce::String (n) +
            ".wav");
        if (f.existsAsFile()) return f;
        juce::AudioBuffer<float> x (2, n);
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < n; ++k) x.setSample (c, k, asset->get (c, from + k));
        // no click at either end
        const int fade = std::min (n / 4, 64);
        x.applyGainRamp (0, fade, 0, 1);
        x.applyGainRamp (n - fade, fade, 1, 0);
        if (f.getParentDirectory().createDirectory().failed() || writeAudio (x, asset->rate, f, ExportOptions::Format::wav24).failed()) return {};
        return f;
    }

private:
    Studio& studio;
    int grabbed = -1;
};

class SamplerPage final : public Page, private juce::ListBoxModel
{
public:
    SamplerPage (Studio& s, Shell& sh) : Page (s, sh, "Sampler", Icon::wave, 0xff00e0a4), view (s)
    {
        for (auto* c : parts()) addAndMakeVisible (c);
        ear = makeCapturePanel (s, [this] (juce::File f) { load (f.getFullPathName()); });
        addChildComponent (*ear);
        browserButton.setClickingTogglesState (true);
        browserButton.setTooltip ("Records a sample: from a browser or any other program, from Loopblade itself, or from a microphone; keep the last bars, or a part you drag over");
        browserButton.onClick = [this]
        {
            ear->setVisible (browserButton.getToggleState());
            resized();
        };
        addAndMakeVisible (browserButton);
        samples.setTooltip ("Find something to work on among every sample on this computer");
        samples.onClick = [this] { shell.showBrowser (true); };
        fit.setTooltip ("Show the whole recording");
        fit.onClick = [this] { view.fit(); };
        whole.setTooltip ("Work on the whole recording again");
        whole.onClick = [this]
        {
            bench().from = 0;
            bench().to = view.asset ? view.asset->seconds() : 0;
            chop();
        };
        how.setTitle ("How to cut");
        how.setTooltip ("Where the edges go");
        how.addItemList ({ "Hits", "Beats: 1 bar", "Beats: 1/2", "Beats: 1/4", "Beats: 1/8", "Beats: 1/16", "Equal parts", "By hand" }, 1);
        how.setSelectedId (1, juce::dontSendNotification);
        how.onChange = [this] { chop(); };
        amount.setTitle ("Sensitivity or parts");
        amount.setTooltip ("How many: how weak a hit may be, or into how many parts");
        amount.setSliderStyle (juce::Slider::LinearHorizontal);
        amount.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        amount.setRange (0, 1, 0);
        amount.setValue (0.5, juce::dontSendNotification);
        amount.onValueChange = [this] { chop(); };
        kit.setTooltip ("An instrument in the rack with a slice on each key, from C1 up. Again: brings the kit up to date");
        kit.onClick = [this] { makeKit (0); };
        pattern.setTooltip ("The kit, and a pattern that plays the slices as they were");
        pattern.onClick = [this] { makeKit (1); };
        flip.setTooltip ("The kit, and a pattern that plays the slices in a new order. Each press another");
        flip.onClick = [this] { makeKit (2); };
        clips.setTooltip ("Every slice as a clip of its own, one after the other, on a new lane");
        clips.onClick = [this] { toClips(); };
        one.setTooltip ("The chosen slice as a sampler in the rack, to play in any pitch");
        one.onClick = [this] { oneSampler(); };
        two.setTooltip ("Takes the vocals out: two new files, vocals and music. Nothing leaves this computer");
        two.onClick = [this] { separateNow (false); };
        four.setTooltip ("Vocals, drums, bass and the rest. Added together they are the song again");
        four.onClick = [this] { separateNow (true); };
        stemBox.setTitle ("Stem to work on");
        stemBox.setTooltip ("Which of the stems is on the bench");
        stemBox.onChange = [this]
        {
            const int i = stemBox.getSelectedItemIndex();
            if (i == 0) load (bench().original, true);
            if (i > 0 && i <= (int) bench().stems.size()) load (bench().stems[(size_t) i - 1].second, true);
        };
        stemClips.setTooltip ("Every stem on a lane of its own, in step with each other");
        stemClips.onClick = [this] { stemsToPlaylist(); };
        for (auto* b : { &partsTab, &fitsTab })
        {
            b->setClickingTogglesState (true);
            b->setRadioGroupId (41);
            b->onClick = [this] { fillList(); };
        }
        partsTab.setTooltip ("The stretches of this recording that loop best");
        fitsTab.setTooltip ("Samples from your library that fit its tempo and key");
        partsTab.setToggleState (true, juce::dontSendNotification);
        kind.setTitle ("Kind of sample");
        kind.setTooltip ("What kind of sound to look for");
        kind.addItem ("Every kind", 1);
        for (int k = 1; k < (int) SampleKind::count; ++k) kind.addItem (sampleKindName ((SampleKind) k), k + 2);
        kind.setSelectedId (1, juce::dontSendNotification);
        kind.onChange = [this] { fillList(); };
        list.setModel (this);
        list.setTitle ("Found");
        setInfo (list, "Click to hear; double-click to work on a part, or to add a sample to the playlist.");
        list.setRowHeight (34);
        list.getProperties().set ("nav", true);
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        view.onDrop = [this] (juce::File f) { load (f.getFullPathName()); };
        view.onEdit = [this]
        {
            how.setSelectedId (8, juce::dontSendNotification);
            shown();
        };
        view.onPlay = [this] (int i) { playSlice (i); };
        if (bench().file.isNotEmpty()) view.asset = studio.engine.assets.find (bench().file, true);
        if (view.asset) view.fit();
        fillList();
        shown();
    }
    juce::String help() const override { return "Drop a song. Take it apart into stems, cut it up, and make a kit, a pattern or clips of the pieces."; }
    void tick() override
    {
        if (studio.workFile.isNotEmpty())
        {
            const auto f = std::exchange (studio.workFile, {});
            load (f);
        }
        if (! view.asset && bench().file.isNotEmpty())
        {
            view.asset = studio.engine.assets.find (bench().file, true);
            if (view.asset)
            {
                ready();
                view.fit();
            }
            else if (studio.engine.assets.failed (bench().file))
            {
                studio.toast ("That file could not be read", true);
                bench().file = {};
            }
        }
        if (job)
        {
            const auto words = juce::String (job->what.load()) + " " + juce::String ((int) (job->progress * 100)) + "%";
            two.setButtonText ("Stop");
            four.setButtonText (words);
            if (job->done)
            {
                job->thread.join();
                const auto j = std::move (job);
                two.setButtonText ("Vocals + music");
                four.setButtonText ("Four stems");
                if (j->error.isNotEmpty())
                {
                    if (j->error != "Stopped") studio.toast (j->error, true);
                }
                else
                {
                    bench().stems = j->made;
                    bench().original = j->file;
                    studio.toast ("Taken apart on the " + j->engine + ". Choose a stem, or put them all in the playlist");
                }
                shown();
            }
        }
    }
    void refresh() override { shown(); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 8);
        fitRow (r.removeFromTop (38), { { &samples, 90 }, { &browserButton, 124 }, { &how, 150 }, { &amount, 120 }, { &fit, 50 }, { &whole, 70 } }, {});
        if (ear->isVisible())
        {
            ear->setBounds (r.removeFromTop (juce::jlimit (168, 250, r.getHeight() * 2 / 5)));
            r.removeFromTop (4);
        }
        status = r.removeFromTop (22);
        auto side = r.removeFromRight (juce::jlimit (200, 360, r.getWidth() * 32 / 100));
        r.removeFromRight (8);
        auto build = r.removeFromBottom (38), stems = r.removeFromBottom (38);
        labels[0] = stems.removeFromLeft (64);
        labels[1] = build.removeFromLeft (64);
        fitRow (stems, { { &two, 140 }, { &four, 170 }, { &stemBox, 130 }, { &stemClips, 130 } }, {});
        fitRow (build, { { &kit, 90 }, { &pattern, 110 }, { &flip, 90 }, { &clips, 90 }, { &one, 110 } }, {});
        r.removeFromBottom (6);
        pads = r.removeFromBottom (std::min (84, r.getHeight() / 3));
        r.removeFromBottom (6);
        view.setBounds (r);
        auto tabs = side.removeFromTop (34);
        partsTab.setBounds (tabs.removeFromLeft (tabs.getWidth() / 2).reduced (2));
        fitsTab.setBounds (tabs.reduced (2));
        if (kind.isVisible()) kind.setBounds (side.removeFromTop (34).reduced (2));
        list.setBounds (side);
    }
    void paint (juce::Graphics& g) override
    {
        const auto& b = bench();
        g.setColour (col::ink);
        g.setFont (uiFont (14));
        juce::String t = b.file.isEmpty() ? juce::String ("Nothing on the bench yet") : juce::File::createFileWithoutCheckingPath (b.file).getFileNameWithoutExtension();
        if (view.asset)
        {
            t << "   " << juce::String (view.asset->seconds(), 1) << " s   " << juce::String ((int) b.cuts.size()) << " slices";
            if (b.bpm > 0) t << "   " << juce::String (b.bpm, 1) << " BPM";
            if (b.key.key >= 0)
            {
                Sample k;
                k.key = b.key.key;
                k.minor = b.key.minor;
                t << "   " << k.keyName();
            }
        }
        g.drawFittedText (t, status, juce::Justification::centredLeft, 1, 0.8f);
        g.setFont (uiFont (14, true));
        g.drawText ("Stems", labels[0], juce::Justification::centredLeft);
        g.drawText ("Make", labels[1], juce::Justification::centredLeft);
        drawInset (g, list.getBounds().toFloat(), 6);
        // pads: the first sixteen slices from the chosen one's page
        drawInset (g, pads.toFloat(), 6);
        for (int i = 0; i < 16; ++i)
        {
            const auto p = padArea (i);
            const int slice = page() * 16 + i;
            const bool has = slice < (int) b.cuts.size();
            drawGloss (g, p.toFloat(), 6, has ? (slice == b.slice ? col::green : col::panelLight) : col::themed (0xff0c1016), has && slice == b.slice);
            if (! has) continue;
            g.setColour (col::text);
            g.setFont (uiFont (15, true));
            g.drawText (juce::String (slice + 1), p.reduced (6, 2), juce::Justification::centredLeft);
            g.setFont (uiFont (11));
            g.setColour (col::textSoft);
            g.drawText (juce::MidiMessage::getMidiNoteName (36 + slice, true, true, 3), p.reduced (6, 2), juce::Justification::centredRight);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < 16; ++i)
            if (padArea (i).contains (e.getPosition()) && page() * 16 + i < (int) bench().cuts.size()) view.play (page() * 16 + i);
        repaint();
    }

private:
    std::vector<juce::Component*> parts()
    {
        return { &samples, &how, &amount, &fit, &whole, &view, &two, &four, &stemBox, &stemClips, &kit, &pattern, &flip, &clips, &one, &partsTab, &fitsTab, &kind, &list };
    }
    int page() const { return std::max (0, bench().slice) / 16; }
    juce::Rectangle<int> padArea (int i) const
    {
        const auto r = pads.reduced (4);
        const int w = r.getWidth() / 8, h = r.getHeight() / 2;
        return juce::Rectangle<int> (r.getX() + i % 8 * w, r.getY() + i / 8 * h, w, h).reduced (2);
    }
    double sliceEnd (int i) const
    {
        const auto& b = bench();
        return i + 1 < (int) b.cuts.size() ? b.cuts[(size_t) i + 1] : b.to;
    }
    void load (const juce::String& path, bool sameSong = false)
    {
        auto& b = bench();
        if (! sameSong)
        {
            b = {};
            b.original = path;
        }
        b.file = path;
        view.asset = studio.engine.assets.find (path, true);
        if (view.asset)
        {
            if (sameSong && b.to > 0)
                b.to = std::min (b.to, view.asset->seconds());
            else
                ready();
            view.fit();
        }
        shown();
    }
    // a recording has arrived
    void ready()
    {
        auto& b = bench();
        const auto& a = *view.asset;
        const bool fresh = b.to <= 0;
        if (fresh)
        {
            b.from = 0;
            b.to = a.seconds();
            b.bpm = a.bpm;
            Sample said;
            describeSample (said, juce::File::createFileWithoutCheckingPath (b.file).getFileName());
            if (said.bpm > 0) b.bpm = said.bpm;
            b.key = said.key >= 0 ? KeyGuess { said.key, said.minor, 1 } : guessKey (a, 0, std::min (90.0, a.seconds()));
                // the ear that knows whole songs
                if (said.key < 0 && a.seconds() > 20)
                    if (const auto h = hearKey (a); h.key >= 0) b.key = KeyGuess { h.key, h.minor, h.sure };
            b.parts = bestParts (a, b.bpm > 0 ? b.bpm : studio.doc.get().bpm, 12);
            chop();
        }
        fillList();
    }
    void chop()
    {
        auto& b = bench();
        if (! view.asset) return;
        const int h = how.getSelectedId();
        const double bpm = b.bpm > 0 ? b.bpm : studio.doc.get().bpm;
        static constexpr double beats[] = { 4, 2, 1, 0.5, 0.25 };
        if (h == 1) b.cuts = cutsAtHits (*view.asset, b.from, b.to, (float) amount.getValue());
        if (h >= 2 && h <= 6) b.cuts = cutsAtBeats (b.from, b.to, bpm, beats[h - 2]);
        if (h == 7) b.cuts = cutsEqual (b.from, b.to, 1 << (1 + (int) std::lround (amount.getValue() * 5)));
        if (b.cuts.empty()) b.cuts = { b.from };
        b.slice = std::min (b.slice, (int) b.cuts.size() - 1);
        shown();
    }
    void shown()
    {
        const auto& b = bench();
        const bool has = view.asset != nullptr;
        amount.setEnabled (how.getSelectedId() == 1 || how.getSelectedId() == 7);
        for (auto* c : std::initializer_list<juce::Component*> { &how, &fit, &whole, &kit, &pattern, &flip, &clips, &one, &four }) c->setEnabled (has);
        two.setEnabled (has);
        stemClips.setEnabled (! b.stems.empty());
        juce::StringArray names { "Original" };
        for (auto& [n, f] : b.stems) names.add (n);
        if (stemNames != names)
        {
            stemNames = names;
            stemBox.clear (juce::dontSendNotification);
            stemBox.addItemList (names, 1);
        }
        int at = 0;
        for (size_t i = 0; i < b.stems.size(); ++i)
            if (b.stems[i].second == b.file) at = (int) i + 1;
        stemBox.setSelectedItemIndex (at, juce::dontSendNotification);
        stemBox.setEnabled (! b.stems.empty());
        kit.setButtonText (studio.doc.get().channel (b.kit) != nullptr ? "Update kit" : "Kit");
        repaint();
        view.repaint();
    }
    void playSlice (int i)
    {
        const auto& b = bench();
        if (! view.asset || i < 0 || i >= (int) b.cuts.size()) return;
        play (b.cuts[(size_t) i], sliceEnd (i));
        repaint();
    }
    void play (double from, double to)
    {
        const auto& a = *view.asset;
        const int at = (int) (from * a.rate), n = juce::jlimit (0, (int) (a.rate * 60), (int) ((to - from) * a.rate));
        if (n < 8) return;
        auto piece = std::make_shared<AudioAsset>();
        piece->rate = a.rate;
        piece->audio.setSize (2, n);
        const int edge = std::min (n / 4, 96);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) piece->audio.setSample (c, i, a.get (c, at + i) * std::min (1.0f, (float) (n - 1 - i) / (float) edge));
        studio.audio.preview (piece, 0.5f);
    }
    // ---------------------------------------------------------------- making things
    juce::String shortName() const { return juce::File::createFileWithoutCheckingPath (bench().file).getFileNameWithoutExtension().substring (0, 24); }
    void makeKit (int withPattern)
    {
        auto& b = bench();
        if (! view.asset || b.cuts.empty()) return;
        const double total = view.asset->seconds(), bpm = b.bpm > 0 ? b.bpm : studio.doc.get().bpm;
        Id madePattern = 0;
        auto cuts = b.cuts;
        if (b.to < total - 0.01 && cuts.size() < (size_t) kMostCuts) cuts.push_back (b.to);      // where the last one ends
        const int count = (int) b.cuts.size();
        auto rnd = juce::Random (juce::Time::currentTimeMillis());
        studio.doc.edit (withPattern == 0 ? "Slice kit" : "Slice pattern",
                         [&] (Project& p)
                         {
                             auto* c = p.channel (b.kit);
                             if (c == nullptr || c->inst.kind != DeviceKind::slicer)
                             {
                                 c = &p.addChannel (DeviceKind::slicer, shortName());
                                 c->rootKey = 36;
                                 b.kit = c->id;
                             }
                             c->inst.sample = b.file;
                             c->inst.cuts = cuts;
                             if (withPattern == 0) return;
                             auto& x = p.addPattern (shortName() + (withPattern == 1 ? "" : " flip"));
                             madePattern = x.id;
                             // in beats of the recording, on the nearest 1/32 when flipped
                             const auto tick = [&] (double seconds) { return (Tick) std::llround (seconds * bpm / 60 * kPpq); };
                             const Tick bar = p.barLength();
                             Tick length = std::max<Tick> (bar, (tick (b.to - b.from) + bar / 8) / bar * bar);
                             length = std::min<Tick> (length, kPpq * 4 * 256);
                             std::vector<Note> notes;
                             if (withPattern == 1)
                             {
                                 for (int i = 0; i < count; ++i)
                                 {
                                     const Tick s = tick (b.cuts[(size_t) i] - b.from), e = tick (sliceEnd (i) - b.from);
                                     if (s < length) notes.push_back ({ s, std::max<Tick> (30, e - s), std::min (127, 36 + i), 0.8f });
                                 }
                             }
                             else
                             {
                                 length = std::min<Tick> (length, bar * 4);
                                 // hits stay in groups of one to four steps, so that it still grooves
                                 for (Tick at = 0; at < length;)
                                 {
                                     const Tick run = kStep * (Tick) (at % (kStep * 4) == 0 ? (rnd.nextInt (3) == 0 ? 4 : 2) : (rnd.nextInt (3) == 0 ? 1 : 2));
                                     const Tick len = std::min (run, length - at);
                                     if (rnd.nextFloat() > 0.08f)
                                     {
                                         // a slice that began on the same part of a bar, two times in three
                                         int pick = rnd.nextInt (count);
                                         if (rnd.nextInt (3) > 0)
                                             for (int t = 0; t < 12; ++t)
                                             {
                                                 const int k = rnd.nextInt (count);
                                                 const Tick where = tick (b.cuts[(size_t) k] - b.from) % bar;
                                                 if (std::abs ((double) (where - at % bar)) < (double) kStep * 0.6)
                                                 {
                                                     pick = k;
                                                     break;
                                                 }
                                             }
                                         notes.push_back ({ at, len, std::min (127, 36 + pick), at % kPpq == 0 ? 0.85f : 0.7f });
                                     }
                                     at += len;
                                 }
                             }
                             sortNotes (notes);
                             auto* q = p.editPattern (madePattern);
                             q->length = length;
                             q->notes[b.kit] = notes;
                         });
        studio.selectChannel (b.kit);
        if (madePattern != 0)
        {
            studio.selectPattern (madePattern);
            studio.setSongMode (false);
            studio.toast (withPattern == 1 ? "The pattern is in the rack. Press Play to hear it" : "Another order, in a pattern of its own. Press Play to hear it");
        }
        else
            studio.toast ("The kit is in the rack; its first slice is on C1");
        shown();
    }
    void toClips()
    {
        const auto& b = bench();
        if (! view.asset) return;
        const double bpm = b.bpm > 0 ? b.bpm : studio.doc.get().bpm, total = view.asset->seconds();
        studio.doc.edit ("Slices to clips",
                         [&] (Project& p)
                         {
                             auto& lane = p.addLane (shortName());
                             Tick at = 0;
                             for (int i = 0; i < (int) b.cuts.size(); ++i)
                             {
                                 Clip c;
                                 c.id = p.newId();
                                 c.type = ClipType::audio;
                                 c.name = shortName() + " " + juce::String (i + 1);
                                 c.start = at;
                                 c.audio.file = b.file;
                                 c.audio.warp = true;
                                 c.audio.markers = { { 0, 0 }, { total * bpm / 60, total } };
                                 c.offset = (Tick) std::llround (b.cuts[(size_t) i] * bpm / 60 * kPpq);
                                 c.length = std::max<Tick> (30, (Tick) std::llround ((sliceEnd (i) - b.cuts[(size_t) i]) * bpm / 60 * kPpq));
                                 at += c.length;
                                 p.lanes.back().clips.push_back (c);
                             }
                             juce::ignoreUnused (lane);
                         });
        studio.toast (juce::String ((int) b.cuts.size()) + " clips are on a new lane of the playlist");
    }
    void oneSampler()
    {
        const auto& b = bench();
        if (! view.asset || b.slice >= (int) b.cuts.size()) return;
        Id ch = 0;
        const double total = view.asset->seconds();
        studio.doc.edit ("Slice sampler",
                         [&] (Project& p)
                         {
                             auto& c = p.addChannel (DeviceKind::sampler, shortName() + " " + juce::String (b.slice + 1));
                             c.inst.sample = b.file;
                             c.inst.params[0] = (float) (b.cuts[(size_t) b.slice] / total);
                             c.inst.params[1] = (float) (sliceEnd (b.slice) / total);
                             ch = c.id;
                         });
        studio.selectChannel (ch);
        studio.toast ("Slice " + juce::String (b.slice + 1) + " is a sampler in the rack");
    }
    // ---------------------------------------------------------------- stems
    void separateNow (bool all)
    {
        if (job)
        {
            if (! all)
            {
                job->stop = true;      // the left button is Stop now
                studio.toast ("Stopping...");
            }
            return;
        }
        const auto& b = bench();
        const auto path = b.original.isNotEmpty() ? b.original : b.file;
        const juce::File file (juce::File::createFileWithoutCheckingPath (path));
        std::shared_ptr<juce::AudioFormatReader> reader (studio.engine.assets.formats().createReaderFor (file));
        if (! reader)
        {
            studio.toast ("That file could not be read", true);
            return;
        }
        if ((double) reader->lengthInSamples / reader->sampleRate > 60 * 15)
        {
            studio.toast ("Up to fifteen minutes at a time. Cut it shorter first", true);
            return;
        }
        const auto folder = studio.projectFolder().getChildFile ("Stems");
        job = std::make_unique<StemJob>();
        auto& j = *job;
        j.file = path;
        j.thread = std::thread (
            [&j, reader, folder, file, all]
            {
                try
                {
                    const int n = (int) reader->lengthInSamples;
                    juce::AudioBuffer<float> audio (2, n);
                    audio.clear();
                    for (int at = 0; at < n && ! j.stop; at += 1 << 18) reader->read (&audio, at, std::min (n - at, 1 << 18), at, true, true);
                    if (reader->numChannels == 1) audio.copyFrom (1, 0, audio, 0, 0, n);
                    SeparateOptions o;
                    o.four = all;
                    o.model = bundledStemModel();
                    o.fourModel = bundledFourModel();
                    o.progress = [&j] (float p, const char* what)
                    {
                        j.progress = p;
                        j.what = what;
                        return ! j.stop;
                    };
                    const auto s = separate (audio, reader->sampleRate, o);
                    j.engine = s.engine;
                    j.error = s.error;
                    if (s.ok())
                    {
                        folder.createDirectory();
                        const auto write = [&] (const juce::AudioBuffer<float>& a, const juce::String& name)
                        {
                            const auto f = folder.getNonexistentChildFile (file.getFileNameWithoutExtension().substring (0, 60) + " - " + name, ".wav");
                            auto out = std::make_unique<juce::FileOutputStream> (f);
                            std::unique_ptr<juce::AudioFormatWriter> w (out->openedOk() ? juce::WavAudioFormat().createWriterFor (out.get(), kStemRate, 2, 24, {}, 0) : nullptr);
                            if (w == nullptr)
                            {
                                j.error = "The stems could not be written to " + folder.getFullPathName();
                                return;
                            }
                            juce::ignoreUnused (out.release());      // the writer owns it now
                            if (! w->writeFromAudioSampleBuffer (a, 0, a.getNumSamples())) j.error = "The disk is full or not writable";
                            j.made.push_back ({ name, f.getFullPathName() });
                        };
                        write (s.stems[0], "Vocals");
                        if (all)
                            for (int k = 1; k < 4; ++k) write (s.stems[(size_t) k], stemName ((Stem) k));
                        else
                            write (s.instrumental, "Music");
                    }
                }
                catch (const std::exception& e)
                {
                    j.error = e.what();
                }
                j.done = true;
            });
    }
    void stemsToPlaylist()
    {
        const auto& b = bench();
        const double bpm = b.bpm > 0 ? b.bpm : studio.doc.get().bpm;
        studio.doc.edit ("Stems to playlist",
                         [&] (Project& p)
                         {
                             for (auto& [name, file] : b.stems)
                             {
                                 const double seconds = studio.engine.assets.facts (file).seconds;
                                 if (seconds <= 0) continue;
                                 Clip c;
                                 c.id = p.newId();
                                 c.type = ClipType::audio;
                                 c.name = name;
                                 c.audio.file = file;
                                 c.audio.warp = b.bpm > 0;
                                 const double beats = seconds * bpm / 60;
                                 c.audio.markers = { { 0, 0 }, { beats, seconds } };
                                 c.length = std::max<Tick> (kStep, (Tick) std::llround (beats * kPpq));
                                 p.addLane (name).clips.push_back (c);
                             }
                         });
        studio.toast ("Each stem is on a lane of its own");
    }
    // ---------------------------------------------------------------- what was found
    void fillList()
    {
        const auto& b = bench();
        const bool fits = fitsTab.getToggleState();
        kind.setVisible (fits);
        found.clear();
        if (fits)
        {
            held = studio.samples.get();
            SampleIndex::Query q;
            q.kind = kind.getSelectedId() - 2;
            if (q.kind < 0) q.kind = -1;
            for (int i : SampleIndex::find (*held, q))
            {
                const auto& s = held->samples[(size_t) i];
                if (s.path == b.file) continue;
                // loops must fit the tempo, and anything with a key the key; hits fit everything
                if (s.bpm > 0 && b.bpm > 0)
                {
                    bool ok = false;
                    for (float f : { 0.5f, 1.0f, 2.0f }) ok = ok || std::abs (s.bpm * f - b.bpm) < b.bpm * 0.05;
                    if (! ok) continue;
                }
                if (s.key >= 0 && b.key.key >= 0 && ! keysFit (s.key, s.minor, b.key.key, b.key.minor)) continue;
                found.push_back (i);
            }
            // the surer it is that it fits, the higher
            std::stable_sort (found.begin(), found.end(),
                              [&] (int x, int y)
                              {
                                  const auto score = [&] (int i)
                                  {
                                      const auto& s = held->samples[(size_t) i];
                                      return (s.bpm > 0 && b.bpm > 0 ? 2 : 0) + (s.key >= 0 && b.key.key >= 0 ? (s.key == b.key.key && s.minor == b.key.minor ? 3 : 2) : 0);
                                  };
                                  return score (x) > score (y);
                              });
        }
        list.updateContent();
        list.deselectAllRows();
        resized();
        repaint();
    }
    int getNumRows() override { return fitsTab.getToggleState() ? (int) found.size() : (int) bench().parts.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override
    {
        if (row >= getNumRows()) return;
        if (sel) drawGloss (g, juce::Rectangle<int> (w, h).toFloat().reduced (1), 6, col::green);
        juce::String a, b;
        if (fitsTab.getToggleState())
        {
            const auto& s = held->samples[(size_t) found[(size_t) row]];
            a = s.name;
            b = sampleKindName (s.kind);
            if (s.bpm > 0) b << "  " << juce::String (s.bpm, 0) << " BPM";
            if (s.key >= 0) b << "  " << s.keyName();
        }
        else
        {
            const auto& p = bench().parts[(size_t) row];
            a = juce::String (p.bars) + (p.bars == 1 ? " bar" : " bars") + " at " + juce::String ((int) p.from / 60) + ":" +
                juce::String (std::fmod (p.from, 60), 1).paddedLeft ('0', 4);
            b = "Loops " + juce::String ((int) std::lround (p.score * 100)) + "%";
        }
        g.setColour (col::text);
        g.setFont (uiFont (14));
        g.drawFittedText (a, 8, 1, w - 12, h / 2 + 2, juce::Justification::centredLeft, 1, 0.75f);
        g.setColour (sel ? col::white : col::textSoft);
        g.setFont (uiFont (11));
        g.drawFittedText (b, 8, h / 2, w - 12, h / 2 - 1, juce::Justification::centredLeft, 1, 0.8f);
    }
    void selectedRowsChanged (int row) override
    {
        if (row < 0 || row >= getNumRows() || ! isShowing()) return;
        if (fitsTab.getToggleState())
        {
            if (! held->samples[(size_t) found[(size_t) row]].cloud) studio.preview (juce::File::createFileWithoutCheckingPath (held->samples[(size_t) found[(size_t) row]].path));
        }
        else if (view.asset)
            play (bench().parts[(size_t) row].from, bench().parts[(size_t) row].to);
    }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { use (row); }
    void returnKeyPressed (int row) override { use (row); }
    void use (int row)
    {
        if (row < 0 || row >= getNumRows()) return;
        if (! fitsTab.getToggleState())
        {
            // work on that part alone
            bench().from = bench().parts[(size_t) row].from;
            bench().to = bench().parts[(size_t) row].to;
            view.left = bench().from;
            view.seen = bench().to - bench().from;
            chop();
            return;
        }
        const juce::File f (juce::File::createFileWithoutCheckingPath (held->samples[(size_t) found[(size_t) row]].path));
        const auto& p = studio.doc.get();
        if (p.lanes.empty()) return;
        // where the playhead is, on the first lane with room
        const Tick at = (Tick) std::floor (studio.engine.getBeat() / p.beatsPerBar) * p.barLength();
        Id lane = 0;
        for (auto& l : p.lanes)
        {
            bool room = true;
            for (auto& c : l.clips) room = room && c.start + c.length <= at;
            if (room && lane == 0) lane = l.id;
        }
        if (lane == 0) lane = p.lanes.back().id;
        studio.addAudioClip (lane, at, f);
        studio.toast (f.getFileNameWithoutExtension() + " is in the playlist at the playhead");
    }
    ChopView view;
    std::unique_ptr<juce::Component> ear;
    juce::TextButton browserButton { "Sample" };
    juce::TextButton samples { "Samples" }, fit { "Fit" }, whole { "Whole" }, kit { "Kit" }, pattern { "As it was" }, flip { "Flip" }, clips { "Clips" }, one { "One sampler" },
        two { "Vocals + music" }, four { "Four stems" }, stemClips { "To playlist" }, partsTab { "Good parts" }, fitsTab { "Goes with it" };
    juce::ComboBox how, stemBox, kind;
    juce::Slider amount;
    juce::ListBox list;
    juce::Rectangle<int> status, pads, labels[2];
    juce::StringArray stemNames;
    SampleIndex::Ptr held = std::make_shared<SampleIndex::Contents>();
    std::vector<int> found;
    std::unique_ptr<StemJob> job;
};
}

std::unique_ptr<Page> makeSamplerPage (Studio& s, Shell& sh)
{
    return std::make_unique<SamplerPage> (s, sh);
}
}
