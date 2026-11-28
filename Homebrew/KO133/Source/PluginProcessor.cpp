#include "LoopbladeSkin.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace p12;

//==============================================================================
namespace p12
{
bool Pattern::isEmpty() const
{
    if (! notes.empty() || bars != 1) return false;
    for (auto& l : lanes) if (! l.empty()) return false;
    return true;
}

void Pattern::clear()
{
    notes.clear();
    for (auto& l : lanes) l.clear();
}

void Pattern::insert (const Note& n)
{
    auto it = std::upper_bound (notes.begin(), notes.end(), n.tick, [] (int t, const Note& a) { return t < a.tick; });
    notes.insert (it, n);
}

void Project::reset()
{
    for (int g = 0; g < kGroups; ++g)
    {
        for (int i = 0; i < kPatterns; ++i) { pat[g][i].clear(); pat[g][i].bars = 1; }
        curPat[g] = 0;
        groupLevel[g] = 1.0f; groupSend[g] = 0.0f; groupPitch[g] = 0.0f;
        for (int k = 0; k < kPage1; ++k) fader[g][k] = 0.5f;
        for (int p = 0; p < kPads; ++p)
        {
            for (int k = 0; k < kParams; ++k) params[g][p][k] = paramDefault (k);
            samples[g][p] = kit::get (g, p);
        }
    }
    for (int s = 0; s < kScenes; ++s)
        for (int g = 0; g < kGroups; ++g) scene[s][g] = 0;
    for (int i = 0; i < kSongMax; ++i) song[i] = 0;
    songLen = 1;
    curScene = 0;
}

juce::String ccTargetName (int t)
{
    if (t == ccVolume) return "VOLUME";
    if (t == ccFader) return "FADER";
    if (t >= ccGroupLevel0 && t < ccGroupLevel0 + kGroups) return juce::String ("GROUP ") + juce::String::charToString ((juce::juce_wchar) ('A' + t - ccGroupLevel0)) + " LVL";
    if (t >= ccSoundParam0 && t < ccSoundParam0 + kParams) return paramName (t - ccSoundParam0);
    switch (t)
    {
        case ccKnobX: return "KNOB X";
        case ccKnobY: return "KNOB Y";
        case ccEncSound: return "SOUND SELECT";
        case ccEncPattern: return "PATTERN SELECT";
        case ccBpm: return "BPM";
        case ccSwing: return "SWING";
        case ccRandom: return "RANDOM";
        case ccUndo: return "UNDO";
        case ccRedo: return "REDO";
        case ccFxX: return "FX AMOUNT";
        case ccRecord: return "RECORD";
        default: return "-";
    }
}
} // namespace p12

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout Punch12Processor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;

    // First 8 parameters = the SELECTED SOUND. Live's MiniLab 3 script (DAW mode) maps its 8 knobs to the
    // selected device's first 8 parameters and shows their names/values on the MiniLab screen.
    for (int i = 0; i < kSoundMacros; ++i)
    {
        const int k = soundMacroParam (i);
        auto toText = [this, k] (float v, int)
        {
            const float plain = paramMin (k) + v * (paramMax (k) - paramMin (k));
            juce::String s = formatParam (k, paramIsStepped (k) ? (float) juce::roundToInt (plain) : plain);
            const int g = selGroup.load(), p = selPad.load();
            s << "  " << juce::String::charToString ((juce::juce_wchar) ('A' + g)) << padLabel (p);
            const juce::SpinLock::ScopedTryLockType tl (lock);
            if (tl.isLocked() && proj().samples[g][p] != nullptr) s << " " << proj().samples[g][p]->name.substring (0, 8);
            return s;
        };
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { soundMacroId (i), 1 }, soundMacroName (i), NormalisableRange<float> (0.0f, 1.0f),
                                                      (paramDefault (k) - paramMin (k)) / (paramMax (k) - paramMin (k)),
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (toText)));
    }

    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "volume", 1 }, "Volume", 0.0f, 1.0f, 0.8f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "fader", 1 }, "DJ Filter", 0.0f, 1.0f, 0.5f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "bpm", 1 }, "Internal BPM", 60.0f, 200.0f, 120.0f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "swing", 1 }, "Swing", 0.5f, 0.75f, 0.5f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "metro", 1 }, "Metronome", 0.0f, 1.0f, 0.0f));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "fxType", 1 }, "FX Type",
                                                    StringArray { "Delay", "Reverb", "Distortion", "Chorus", "Filter", "Compressor" }, 1));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "fxX", 1 }, "FX X", 0.0f, 1.0f, 0.5f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "fxY", 1 }, "FX Y", 0.0f, 1.0f, 0.4f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "comp", 1 }, "Master Comp", 0.0f, 1.0f, 0.25f));
    // FX 2: stacked after FX 1 on the send bus (e.g. delay -> reverb)
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "fx2Type", 1 }, "FX 2 Type",
                                                    StringArray { "Off", "Delay", "Reverb", "Distortion", "Chorus", "Filter", "Compressor" }, 0));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "fx2X", 1 }, "FX 2 X", 0.0f, 1.0f, 0.5f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "fx2Y", 1 }, "FX 2 Y", 0.0f, 1.0f, 0.4f));
    return l;
}

Punch12Processor::Punch12Processor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Sampler In", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    lbInbox.onMessage = [this] (int what, int pad, const juce::File& f)
    {
        if (what != lblink::kLoad) return;
        const int g = pad == lblink::kChosenPad ? selGroup.load() : juce::jlimit (0, p12::kGroups - 1, pad / p12::kPads);
        const int p = pad == lblink::kChosenPad ? selPad.load() : pad % p12::kPads;
        if (auto s = p12::loadSampleFile (f)) setSample (g, p, s);
    };
    for (auto& p : projects) p = std::make_unique<Project>();
    library = SampleLibrary::getShared();
    for (int g = 0; g < kGroups; ++g)
    {
        curTick[g] = -1;
        for (int p = 0; p < kPads; ++p) { trigCount[g][p] = 0; skipOnce[g][p] = -1; }
    }
    pendingKnob[0] = -1.0f; pendingKnob[1] = -1.0f;
    resetCcMap();

    // starter beat in project 1, group A
    auto& pt = projects[0]->pat[0][0];
    auto put = [&pt] (int pad, std::initializer_list<int> st, float v) { for (int s : st) pt.insert ({ s * kTicksPer16, kTicksPer16, v, pad, 0 }); };
    put (0, { 0, 6, 10 }, 1.0f);
    put (1, { 4, 12 }, 0.9f);
    put (2, { 0, 2, 4, 6, 8, 10, 12, 14 }, 0.6f);
    put (3, { 15 }, 0.5f);
    projects[0]->params[0][1][pSend] = 0.15f;

    uiEvents.reserve (256);
    events.reserve (2048);
    startTimerHz (30);
}

//==============================================================================
// Two-way sync between the 8 "selected sound" host parameters and the selected pad's settings
void Punch12Processor::timerCallback()
{
    const int g = selGroup.load(), p = selPad.load(), pi = projIdx.load();
    const bool selChanged = g != macroG || p != macroP || pi != macroProj;
    macroG = g; macroP = p; macroProj = pi;
    for (int i = 0; i < kSoundMacros; ++i)
    {
        const int k = soundMacroParam (i);
        auto* hp = apvts.getParameter (soundMacroId (i));
        float padNorm;
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            padNorm = (proj().params[g][p][k] - paramMin (k)) / (paramMax (k) - paramMin (k));
        }
        const float hostNorm = hp->getValue();
        if (selChanged || macroPushed[i] < 0.0f)
        {
            hp->setValueNotifyingHost (padNorm);
            macroPushed[i] = padNorm;
        }
        else if (std::abs (hostNorm - macroPushed[i]) > 1.0e-4f)
        {
            // moved from Live / MiniLab knob -> write into the selected pad
            float v = paramMin (k) + hostNorm * (paramMax (k) - paramMin (k));
            if (paramIsStepped (k)) v = (float) juce::roundToInt (v);
            { const juce::SpinLock::ScopedLockType sl (lock); proj().params[g][p][k] = v; }
            macroPushed[i] = hostNorm;
        }
        else if (std::abs (padNorm - macroPushed[i]) > 1.0e-4f)
        {
            // changed in the PUNCH-12 window -> reflect to Live
            hp->setValueNotifyingHost (padNorm);
            macroPushed[i] = padNorm;
        }
    }
}

void Punch12Processor::resetCcMap()
{
    for (auto& c : ccMap) c = ccNone;
    // Arturia MiniLab 3 factory (Arturia mode / User 1) assignments
    const int knobs[8] = { 74, 71, 76, 77, 93, 18, 19, 16 };
    const int knobTargets[8] = { pLevel, pPitch, pLpf, pHpf, pSend, pAtk, pRel, pPan };
    for (int i = 0; i < 8; ++i) ccMap[knobs[i]] = ccSoundParam0 + knobTargets[i];
    // "PUNCH12" MIDI Control Center template: fader 1 (CC82) is left free for Live's tempo (MIDI-mapped in Live)
    ccMap[83] = ccFader;       // fader 2 = DJ filter
    ccMap[85] = ccSwing;       // fader 3 = swing
    ccMap[17] = ccVolume;      // fader 4 = PUNCH-12 volume
    ccMap[1] = ccFxX;          // mod touch strip = send FX amount
    ccMap[114] = ccEncSound;   // main encoder turn = select sound
    ccMap[112] = ccEncPattern; // shift + turn = select pattern
    ccMap[115] = ccRecord;     // encoder click = PUNCH-12 record on/off
    ccMap[113] = ccRandom;     // shift + click = random kit
}

bool Punch12Processor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()) return false;
    const auto in = layouts.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void Punch12Processor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    masterFx.prepare (sr, samplesPerBlock);
    masterFx2.prepare (sr, samplesPerBlock);
    punchFx.prepare (sr);
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (1, samplesPerBlock), 2 };
    masterComp.prepare (spec);
    masterComp.setAttack (5.0f);
    masterComp.setRelease (120.0f);
    sendBuf.setSize (2, juce::jmax (1, samplesPerBlock));
    inBuf.setSize (2, juce::jmax (1, samplesPerBlock));
    recBuf.setSize (2, (int) (sr * 30.0));
    duckMul = (float) std::exp (std::log (0.001) / (0.25 * sr));
    for (auto& v : voices) v.active = false;
}

void Punch12Processor::setParam (const char* id, float plainValue)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
}

//==============================================================================
// UI operations
void Punch12Processor::uiPadDown (int g, int p, float vel, int semis)
{
    const juce::SpinLock::ScopedLockType sl (uiLock);
    if (uiEvents.size() < 256) uiEvents.push_back ({ 0, evNoteOn, g, p, vel, semis, -1 });
}

void Punch12Processor::uiPadUp (int g, int p, int semis)
{
    const juce::SpinLock::ScopedLockType sl (uiLock);
    if (uiEvents.size() < 256) uiEvents.push_back ({ 0, evNoteOff, g, p, 0.0f, semis, noteKey (g, p, semis) });
}

float Punch12Processor::effectiveParam (int g, int p, int k)
{
    auto& P = proj();
    float v = P.params[g][p][k];
    if (k < kPage1)
    {
        const float f = P.fader[g][k];
        if (std::abs (f - 0.5f) > 0.002f) v += (f - 0.5f) * 2.0f * (paramMax (k) - paramMin (k));
    }
    return juce::jlimit (paramMin (k), paramMax (k), v);
}

void Punch12Processor::setFaderValue (float v)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    setFaderValueLocked (v);
}

void Punch12Processor::setFaderValueLocked (float v)
{
    v = juce::jlimit (0.0f, 1.0f, v);
    const int t = faderTarget.load();
    if (t == 0) { setParam ("fader", v); return; }
    const int k = t - 1, g = selGroup.load();
    auto& P = proj();
    P.fader[g][k] = v;
    const int tick = curTick[g].load();
    if (recording.load() && playingNow.load() && tick >= 0)
    {
        const int step = tick / kTicksPer16;
        auto& lane = P.pat[g][P.curPat[g]].lanes[k];
        auto it = std::lower_bound (lane.begin(), lane.end(), step, [] (const FaderPt& a, int s) { return a.step < s; });
        if (it != lane.end() && it->step == step) it->v = v;
        else lane.insert (it, { step, v });
    }
}

float Punch12Processor::faderDisplayValue()
{
    const int t = faderTarget.load();
    if (t == 0) return param ("fader");
    const juce::SpinLock::ScopedLockType sl (lock);
    return proj().fader[selGroup.load()][t - 1];
}

void Punch12Processor::clearPadNotes (int g, int p)
{
    pushUndo (g);
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& pt = proj().pat[g][proj().curPat[g]];
    pt.notes.erase (std::remove_if (pt.notes.begin(), pt.notes.end(), [p] (const Note& n) { return n.pad == p; }), pt.notes.end());
}

void Punch12Processor::clearGroupPattern (int g)
{
    pushUndo (g);
    const juce::SpinLock::ScopedLockType sl (lock);
    proj().pat[g][proj().curPat[g]].clear();
    for (int k = 0; k < kPage1; ++k) proj().fader[g][k] = 0.5f;
}

int Punch12Processor::clearSequences (int groupMask, bool allPatterns, bool resetLength)
{
    for (int g = 0; g < kGroups; ++g)
        if (groupMask & (1 << g)) pushUndo (g); // UNDO restores each group's current pattern
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& P = proj();
    int n = 0;
    for (int g = 0; g < kGroups; ++g)
    {
        if (! (groupMask & (1 << g))) continue;
        for (int pi = 0; pi < kPatterns; ++pi)
        {
            if (! allPatterns && pi != P.curPat[g]) continue;
            auto& pt = P.pat[g][pi];
            if (! pt.isEmpty()) ++n;
            pt.notes.clear();
            if (resetLength) { pt.clear(); pt.bars = 1; }
        }
        if (resetLength) for (int k = 0; k < kPage1; ++k) P.fader[g][k] = 0.5f;
        for (int p = 0; p < kPads; ++p) skipOnce[g][p] = -1;
    }
    return n;
}

//==============================================================================
// Pad tools
SamplePtr Punch12Processor::writeSampleToDisk (juce::AudioBuffer<float>& buf, double rate, const juce::String& prefix)
{
    auto s = std::make_shared<Sample>();
    s->buf = buf;
    s->rate = rate;
    s->name = prefix.toUpperCase();
    auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("PUNCH-12").getChildFile ("Samples");
    dir.createDirectory();
    auto f = dir.getNonexistentChildFile (prefix + "_" + juce::Time::getCurrentTime().formatted ("%Y%m%d_%H%M%S"), ".wav");
    juce::WavAudioFormat wav;
    if (auto os = std::unique_ptr<juce::OutputStream> (f.createOutputStream()))
        if (auto w = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (os.get(), rate, (unsigned) buf.getNumChannels(), 24, {}, 0)))
        {
            os.release();
            w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
            w.reset();
            s->path = f.getFullPathName();
            s->name = f.getFileNameWithoutExtension().toUpperCase().substring (0, 12);
        }
    s->computePeaks();
    return s;
}

void Punch12Processor::copyPadNotes (int g, int p)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    noteClip.clear();
    for (auto& n : proj().pat[g][proj().curPat[g]].notes) if (n.pad == p) noteClip.push_back (n);
    noteClipValid = true;
}

bool Punch12Processor::pastePadNotes (int g, int p)
{
    if (! noteClipValid) return false;
    pushUndo (g);
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& pt = proj().pat[g][proj().curPat[g]];
    const int Lt = pt.lengthTicks();
    pt.notes.erase (std::remove_if (pt.notes.begin(), pt.notes.end(), [p] (const Note& n) { return n.pad == p; }), pt.notes.end());
    for (auto n : noteClip) { n.pad = p; n.tick %= Lt; pt.insert (n); }
    return true;
}

void Punch12Processor::copyPadSound (int g, int p)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    std::copy (proj().params[g][p], proj().params[g][p] + kParams, soundClipParams);
    soundClipSample = proj().samples[g][p];
    soundClipValid = true;
}

bool Punch12Processor::pastePadSound (int g, int p)
{
    if (! soundClipValid) return false;
    pushUndo (g);
    const juce::SpinLock::ScopedLockType sl (lock);
    std::copy (soundClipParams, soundClipParams + kParams, proj().params[g][p]);
    proj().samples[g][p] = soundClipSample;
    return true;
}

bool Punch12Processor::reversePad (int g, int p)
{
    auto s = getSample (g, p);
    if (s == nullptr) return false;
    pushUndo (g);
    juce::AudioBuffer<float> b (s->buf);
    b.reverse (0, b.getNumSamples());
    auto ns = writeSampleToDisk (b, s->rate, "rev_" + s->name.toLowerCase().removeCharacters (" "));
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& prm = proj().params[g][p];
    const float st = prm[pStart], en = prm[pEnd];
    proj().samples[g][p] = ns;
    prm[pStart] = 1.0f - en; prm[pEnd] = 1.0f - st;   // keep the same trimmed region
    return true;
}

bool Punch12Processor::cropPad (int g, int p)
{
    auto s = getSample (g, p);
    if (s == nullptr) return false;
    float st, en;
    { const juce::SpinLock::ScopedLockType sl (lock); st = proj().params[g][p][pStart]; en = proj().params[g][p][pEnd]; }
    const int len = s->buf.getNumSamples();
    const int a = juce::jlimit (0, len - 2, (int) (st * len)), b = juce::jlimit (a + 2, len, (int) (en * len));
    if (a == 0 && b == len) return false;
    pushUndo (g);
    juce::AudioBuffer<float> cropped (s->buf.getNumChannels(), b - a);
    for (int c = 0; c < cropped.getNumChannels(); ++c) cropped.copyFrom (c, 0, s->buf, c, a, b - a);
    auto ns = writeSampleToDisk (cropped, s->rate, "crop_" + s->name.toLowerCase().removeCharacters (" "));
    const juce::SpinLock::ScopedLockType sl (lock);
    proj().samples[g][p] = ns;
    proj().params[g][p][pStart] = 0.0f;
    proj().params[g][p][pEnd] = 1.0f;
    return true;
}

void Punch12Processor::nudgePad (int g, int p, int ticks)
{
    pushUndo (g);
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& pt = proj().pat[g][proj().curPat[g]];
    const int Lt = pt.lengthTicks();
    std::vector<Note> moved;
    pt.notes.erase (std::remove_if (pt.notes.begin(), pt.notes.end(), [&] (const Note& n)
    {
        if (n.pad != p) return false;
        auto m = n; m.tick = ((n.tick + ticks) % Lt + Lt) % Lt; moved.push_back (m); return true;
    }), pt.notes.end());
    for (auto& n : moved) pt.insert (n);
}

void Punch12Processor::clearFaderMoves (int g)
{
    pushUndo (g);
    const juce::SpinLock::ScopedLockType sl (lock);
    for (auto& lane : proj().pat[g][proj().curPat[g]].lanes) lane.clear();
    for (int k = 0; k < kPage1; ++k) proj().fader[g][k] = 0.5f;
}

void Punch12Processor::resetGroupKit (int g)
{
    pushUndo (g);
    const juce::SpinLock::ScopedLockType sl (lock);
    for (int p = 0; p < kPads; ++p)
    {
        proj().samples[g][p] = kit::get (g, p);
        for (int k = 0; k < kParams; ++k) proj().params[g][p][k] = paramDefault (k);
    }
}

void Punch12Processor::correctTiming (int g)
{
    pushUndo (g);
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& pt = proj().pat[g][proj().curPat[g]];
    const int Lt = pt.lengthTicks();
    std::vector<Note> out;
    for (auto n : pt.notes)
    {
        n.tick = (int) (std::lround ((double) n.tick / kTicksPer16) * kTicksPer16) % Lt;
        bool dup = false;
        for (auto& o : out) if (o.tick == n.tick && o.pad == n.pad && o.semis == n.semis) dup = true;
        if (! dup) out.push_back (n);
    }
    std::sort (out.begin(), out.end(), [] (const Note& a, const Note& b) { return a.tick < b.tick; });
    pt.notes = std::move (out);
}

void Punch12Processor::doublePattern (int g)
{
    pushUndo (g);
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& pt = proj().pat[g][proj().curPat[g]];
    const int b = pt.bars;
    if (b * 2 > kMaxBars) return;
    const int Lt = pt.lengthTicks();
    const auto copy = pt.notes;
    for (auto n : copy) { n.tick += Lt; pt.notes.push_back (n); }
    for (auto& lane : pt.lanes)
    {
        const auto lc = lane;
        for (auto f : lc) { f.step += b * 16; lane.push_back (f); }
    }
    pt.bars = b * 2;
}

void Punch12Processor::commitScene()
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& P = proj();
    for (int g = 0; g < kGroups; ++g) P.scene[P.curScene][g] = P.curPat[g];
}

void Punch12Processor::selectScene (int s)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& P = proj();
    P.curScene = juce::jlimit (0, kScenes - 1, s);
    for (int g = 0; g < kGroups; ++g) P.curPat[g] = P.scene[P.curScene][g];
}

void Punch12Processor::toggleStep (int g, int p, int cell)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& pt = proj().pat[g][proj().curPat[g]];
    const int t0 = cell * kTicksPer16;
    if (t0 >= pt.lengthTicks() || t0 < 0) return;
    const auto before = pt.notes.size();
    pt.notes.erase (std::remove_if (pt.notes.begin(), pt.notes.end(),
                                    [&] (const Note& n) { return n.pad == p && n.tick >= t0 && n.tick < t0 + kTicksPer16; }),
                    pt.notes.end());
    if (pt.notes.size() == before) pt.insert ({ t0, kTicksPer16, 0.9f, p, 0 });
}

void Punch12Processor::setSample (int g, int p, SamplePtr s)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    proj().samples[g][p] = std::move (s);
    proj().params[g][p][pStart] = 0.0f;
    proj().params[g][p][pEnd] = 1.0f;
}

SamplePtr Punch12Processor::getSample (int g, int p)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return proj().samples[g][p];
}

void Punch12Processor::resetSample (int g, int p) { setSample (g, p, kit::get (g, p)); }

void Punch12Processor::chopPad (int g, int p, bool equal)
{
    pushUndo (g);
    auto s = getSample (g, p);
    if (s == nullptr) return;
    const int len = s->buf.getNumSamples();
    std::vector<int> cuts;
    if (! equal) cuts = detectOnsets (*s, kPads);
    if (equal || cuts.size() < 2)
    {
        cuts.clear();
        for (int i = 0; i < kPads; ++i) cuts.push_back (len * i / kPads);
    }
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& P = proj();
    for (size_t i = 0; i < cuts.size() && i < (size_t) kPads; ++i)
    {
        const int pd = (int) i;
        P.samples[g][pd] = s;
        P.params[g][pd][pStart] = (float) cuts[i] / (float) len;
        P.params[g][pd][pEnd] = i + 1 < cuts.size() ? (float) cuts[i + 1] / (float) len : 1.0f;
        P.params[g][pd][pMode] = modeOneShot;
        P.params[g][pd][pTime] = 1.0f;
    }
}

void Punch12Processor::selectProject (int i)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    projIdx = juce::jlimit (0, kProjects - 1, i);
    killAll = true;
    punch = -1;
}

SamplePtr Punch12Processor::takeRecording()
{
    const int n = juce::jmin (recSamples.load(), recBuf.getNumSamples());
    samplerState = smpIdle;
    if (n < 64) return nullptr;
    auto s = std::make_shared<Sample>();
    s->buf.setSize (2, n);
    for (int c = 0; c < 2; ++c)
    {
        const float* src = recBuf.getReadPointer (c);
        float* d = s->buf.getWritePointer (c);
        for (int i = 0; i < n; ++i) d[i] = std::round (juce::jlimit (-1.0f, 1.0f, src[i]) * 32767.0f) / 32767.0f; // 16-bit
    }
    s->rate = sr;
    s->name = "SAMPLE";
    // persist to disk so it survives save/reload
    auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("PUNCH-12").getChildFile ("Samples");
    dir.createDirectory();
    auto f = dir.getNonexistentChildFile ("rec_" + juce::Time::getCurrentTime().formatted ("%Y%m%d_%H%M%S"), ".wav");
    juce::WavAudioFormat wav;
    if (auto os = std::unique_ptr<juce::OutputStream> (f.createOutputStream()))
        if (auto w = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (os.get(), sr, 2, 16, {}, 0)))
        {
            os.release();
            w->writeFromAudioSampleBuffer (s->buf, 0, n);
            w.reset();
            s->path = f.getFullPathName();
            s->name = f.getFileNameWithoutExtension().toUpperCase().substring (0, 12);
        }
    s->computePeaks();
    return s;
}

//==============================================================================
// Audio-thread helpers (lock held)
void Punch12Processor::addPendingOff (double samples, int key, int midiCh, int midiNote)
{
    for (auto& o : offs)
        if (! o.used) { o = { true, samples, key, midiCh, midiNote }; return; }
}

int Punch12Processor::sceneLenTicks (int s)
{
    auto& P = proj();
    int m = 1;
    for (int g = 0; g < kGroups; ++g) m = juce::jmax (m, P.pat[g][P.scene[s][g]].bars);
    return m * kTicksPerBar;
}

int Punch12Processor::songTotalTicks()
{
    auto& P = proj();
    int t = 0;
    for (int i = 0; i < P.songLen; ++i) t += sceneLenTicks (P.song[i]);
    return t;
}

void Punch12Processor::gatherGroup (int g, int patIdx, double localA, double span, double baseOff, double tps, int n)
{
    auto& pt = proj().pat[g][patIdx];
    const double Lt = pt.lengthTicks();
    localA = std::fmod (localA, Lt);
    if (localA < 0) localA += Lt;
    const float swing = param ("swing");
    const double swingShift = (swing - 0.5) * 2.0 * kTicksPer16;

    for (const auto& nt : pt.notes)
    {
        double tt = nt.tick + ((nt.tick % (2 * kTicksPer16)) == kTicksPer16 ? swingShift : 0.0);
        double d = std::fmod (tt - localA, Lt);
        if (d < 0) d += Lt;
        if (d >= span) continue;
        if (skipOnce[g][nt.pad] == nt.tick) { skipOnce[g][nt.pad] = -1; continue; }
        const int off = juce::jlimit (0, n - 1, (int) (baseOff + d / tps));
        events.push_back ({ off, evNoteOn, g, nt.pad, nt.vel, nt.semis, juce::jmax (1, nt.len) });
    }
    for (int k = 0; k < kPage1; ++k)
        for (const auto& f : pt.lanes[k])
        {
            double d = std::fmod (f.step * (double) kTicksPer16 - localA, Lt);
            if (d < 0) d += Lt;
            if (d >= span) continue;
            events.push_back ({ juce::jlimit (0, n - 1, (int) (baseOff + d / tps)), evFader, g, k, f.v, 0, 0 });
        }
}

void Punch12Processor::applyCc (int cc, int val)
{
    lastCC = cc; lastCCVal = val; ++midiActivity;
    const int learn = learnTarget.load();
    if (learn >= 0)
    {
        for (auto& c : ccMap) if (c.load() == learn) c = ccNone;
        ccMap[cc] = learn;
        learnTarget = -1;
        return;
    }
    const int t = ccMap[cc].load();
    const float v = val / 127.0f;
    auto& P = proj();
    const int g = selGroup.load(), p = selPad.load();
    const int rel = val > 64 ? 1 : (val < 64 ? -1 : 0);
    if (t == ccVolume) setParam ("volume", v);
    else if (t == ccFader) setFaderValueLocked (v);
    else if (t >= ccGroupLevel0 && t < ccGroupLevel0 + kGroups) P.groupLevel[t - ccGroupLevel0] = v * 1.5f;
    else if (t >= ccSoundParam0 && t < ccSoundParam0 + kParams)
    {
        const int k = t - ccSoundParam0;
        float x = paramMin (k) + v * (paramMax (k) - paramMin (k));
        if (paramIsStepped (k)) x = (float) juce::roundToInt (x);
        P.params[g][p][k] = x;
    }
    else if (t == ccKnobX) pendingKnob[0] = v;
    else if (t == ccKnobY) pendingKnob[1] = v;
    else if (t == ccEncSound && rel != 0) selPad = (p + rel + kPads) % kPads;
    else if (t == ccEncPattern && rel != 0) P.curPat[g] = juce::jlimit (0, kPatterns - 1, P.curPat[g] + rel);
    else if (t == ccBpm) setParam ("bpm", std::round (60.0f + v * 140.0f));
    else if (t == ccSwing) setParam ("swing", 0.5f + v * 0.25f);
    else if (t == ccFxX) setParam ("fxX", v);
    else if (t == ccRecord && val >= 64) recording = ! recording.load();
    else if ((t == ccRandom || t == ccUndo || t == ccRedo) && val >= 64)
    {
        pendingAction.fetch_or (t == ccRandom ? 1 : (t == ccUndo ? 2 : 4));
        triggerAsyncUpdate();
    }
}

//==============================================================================
// Randomizer + undo/redo (message thread)
Snapshot Punch12Processor::capture (int g)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& P = proj();
    Snapshot s;
    s.proj = projIdx.load(); s.g = g; s.pat = P.curPat[g];
    s.pattern = P.pat[g][s.pat];
    for (int p = 0; p < kPads; ++p)
    {
        std::copy (P.params[g][p], P.params[g][p] + kParams, s.params[p]);
        s.samples[p] = P.samples[g][p];
    }
    s.fxType = param ("fxType"); s.fxX = param ("fxX"); s.fxY = param ("fxY");
    return s;
}

void Punch12Processor::restore (const Snapshot& s)
{
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        auto& P = *projects[(size_t) s.proj];
        P.pat[s.g][s.pat] = s.pattern;
        for (int p = 0; p < kPads; ++p)
        {
            std::copy (s.params[p], s.params[p] + kParams, P.params[s.g][p]);
            P.samples[s.g][p] = s.samples[p];
        }
    }
    setParam ("fxType", s.fxType); setParam ("fxX", s.fxX); setParam ("fxY", s.fxY);
}

void Punch12Processor::pushUndo (int g)
{
    undoStack.push_back (capture (g));
    if (undoStack.size() > 64) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

bool Punch12Processor::undo()
{
    if (undoStack.empty()) return false;
    auto s = std::move (undoStack.back());
    undoStack.pop_back();
    projIdx = s.proj;
    redoStack.push_back (capture (s.g));
    // capture() reads curPat; make the redo entry point at the same pattern
    redoStack.back().pat = s.pat;
    { const juce::SpinLock::ScopedLockType sl (lock); redoStack.back().pattern = projects[(size_t) s.proj]->pat[s.g][s.pat]; }
    restore (s);
    ++undoCount;
    return true;
}

bool Punch12Processor::redo()
{
    if (redoStack.empty()) return false;
    auto s = std::move (redoStack.back());
    redoStack.pop_back();
    projIdx = s.proj;
    undoStack.push_back (capture (s.g));
    undoStack.back().pat = s.pat;
    { const juce::SpinLock::ScopedLockType sl (lock); undoStack.back().pattern = projects[(size_t) s.proj]->pat[s.g][s.pat]; }
    restore (s);
    ++undoCount;
    return true;
}

int Punch12Processor::padCategory (int g, int p)
{
    // Fixed kit layout (like the EP-133's factory kits): every pad slot always holds the same KIND of sound,
    // no matter what is loaded right now, so RANDOM / swap never drift (kick stays kick, hat stays hat...).
    using L = SampleLibrary;
    static const int role[kGroups][kPads] = {
        // pad:  .         0         ENTER      1           2        3        4       5       6        7          8        9
        { L::catKick, L::catSnare, L::catHat, L::catOpenHat, L::catClap, L::catPerc, L::catTom, L::catTom, L::catPerc, L::catCymbal, L::catPerc, L::catPerc },   // A drums
        { L::cat808,  L::catBass,  L::catBass, L::catBass,   L::catSynth, L::catSynth, L::catSynth, L::catSynth, L::catChord, L::catSynth, L::catSynth, L::catSynth }, // B bass / synth
        { L::catChord, L::catChord, L::catChord, L::catChord, L::catChord, L::catChord, L::catChord, L::catChord, L::catChord, L::catSynth, L::catChord, L::catSynth }, // C chords / keys
        { L::catFx,   L::catFx,    L::catFx,   L::catFx,     L::catFx,   L::catFx,   L::catFx,   L::catFx,   L::catVocal, L::catVocal, L::catVocal, L::catVocal } }; // D fx / vocals
    return role[juce::jlimit (0, kGroups - 1, g)][juce::jlimit (0, kPads - 1, p)];
}

bool Punch12Processor::swapPad (int g, int p, bool withUndo)
{
    if (library == nullptr || ! library->isReady()) return false;
    SamplePtr cur;
    { const juce::SpinLock::ScopedLockType sl (lock); cur = proj().samples[g][p]; }
    const auto curPath = cur != nullptr ? cur->path : juce::String();
    juce::Random r;
    // prefer the pack of a neighbouring pad so swaps stay sonically coherent
    int pack = library->packOf (curPath);
    if (pack < 0)
        for (int q = 0; q < kPads && pack < 0; ++q)
        {
            SamplePtr o;
            { const juce::SpinLock::ScopedLockType sl (lock); o = proj().samples[g][q]; }
            if (o != nullptr && o->path.isNotEmpty()) pack = library->packOf (o->path);
        }
    for (int attempt = 0; attempt < 4; ++attempt)
    {
        const auto path = library->pick (padCategory (g, p), pack, r, curPath);
        if (path.isEmpty()) return false;
        if (auto s = loadSampleFile (juce::File (path)))
        {
            if (withUndo) pushUndo (g);
            setSample (g, p, s);
            const juce::SpinLock::ScopedLockType sl (lock);
            proj().params[g][p][pTime] = 1.0f;
            return true;
        }
        library->markUnreadable (path);
    }
    return false;
}

void Punch12Processor::randomize (int g, int what)
{
    if (what == rndKit)
    {
        if (library == nullptr || ! library->isReady()) return;
        pushUndo (g);
        juce::Random r;
        // pick a pack that has the first pad's sound type, then fill every pad from it where possible
        const auto seed = library->pick (padCategory (g, 0), -1, r, {});
        const int pack = library->packOf (seed);
        juce::StringArray used;
        for (int p = 0; p < kPads; ++p)
        {
            const int cat = padCategory (g, p);
            for (int attempt = 0; attempt < 8; ++attempt)
            {
                const auto path = library->pick (cat, attempt < 3 ? pack : -1, r, {});
                if (path.isEmpty()) break;
                if (used.contains (path) && attempt < 7) continue;
                used.add (path);
                if (auto s = loadSampleFile (juce::File (path)))
                {
                    setSample (g, p, s);
                    const juce::SpinLock::ScopedLockType sl (lock);
                    proj().params[g][p][pTime] = 1.0f;
                    break;
                }
                library->markUnreadable (path);
            }
        }
        ++randomCount;
        return;
    }
    pushUndo (g);
    juce::Random r;
    auto chance = [&r] (float p) { return r.nextFloat() < p; };
    auto rv = [&r] (float lo, float hi) { return lo + r.nextFloat() * (hi - lo); };

    if (what == rndFx)
    {
        setParam ("fxType", (float) r.nextInt (MasterFx::kTypes));
        setParam ("fxX", rv (0.15f, 0.9f));
        setParam ("fxY", rv (0.1f, 0.8f));
        ++randomCount;
        return;
    }

    const juce::SpinLock::ScopedLockType sl (lock);
    auto& P = proj();
    if (what == rndSound)
    {
        const int p = selPad.load();
        float* k = P.params[g][p];
        const bool drums = g == 0;
        k[pPitch] = (float) (drums ? r.nextInt (7) - 3 : (r.nextInt (5) - 2) * 12 / 2);
        k[pTime] = rv (0.35f, 1.0f);
        k[pLpf] = chance (0.6f) ? rv (0.55f, 1.0f) : 1.0f;
        k[pHpf] = chance (0.35f) ? rv (0.0f, 0.35f) : 0.0f;
        k[pSend] = chance (0.5f) ? rv (0.05f, 0.4f) : 0.0f;
        k[pAtk] = drums ? 0.0f : (chance (0.3f) ? rv (0.0f, 0.3f) : 0.0f);
        k[pRel] = rv (0.05f, drums ? 0.3f : 0.6f);
        k[pPan] = chance (0.5f) ? rv (-0.5f, 0.5f) : 0.0f;
        k[pMod] = chance (0.15f) ? rv (0.1f, 0.4f) : 0.0f;
        ++randomCount;
        return;
    }

    // ---- pattern
    auto& pt = P.pat[g][P.curPat[g]];
    pt.notes.clear();
    const int steps = pt.bars * 16;
    auto add = [&] (int s, int pad, float vel) { pt.insert ({ s * kTicksPer16, kTicksPer16, juce::jlimit (0.1f, 1.0f, vel), pad, 0 }); };

    if (g == 0)
    {
        const float hatDensity = rv (0.35f, 0.95f);
        const bool halfTime = chance (0.25f);
        for (int s = 0; s < steps; ++s)
        {
            const int b = s % 16;
            const float kickP = b == 0 ? 1.0f : (b == 8 && ! halfTime ? 0.7f : (b % 4 == 0 ? 0.2f : (b % 2 == 0 ? 0.18f : 0.07f)));
            if (chance (kickP)) add (s, 0, rv (0.8f, 1.0f));
            const bool backbeat = halfTime ? b == 8 : (b == 4 || b == 12);
            if (backbeat) { add (s, 1, rv (0.85f, 1.0f)); if (chance (0.35f)) add (s, 4, rv (0.6f, 0.9f)); }
            else if (chance (0.06f)) add (s, 1, rv (0.25f, 0.45f)); // ghost
            if (chance (b % 2 == 0 ? hatDensity : hatDensity * 0.55f)) add (s, 2, b % 4 == 0 ? rv (0.65f, 0.85f) : rv (0.35f, 0.6f));
            if ((b == 14 || b == 6) && chance (0.25f)) add (s, 3, rv (0.5f, 0.7f));
            for (int p = 5; p < kPads; ++p)
                if (chance (0.035f)) add (s, p, rv (0.4f, 0.8f));
        }
    }
    else
    {
        const int voicesN = 2 + r.nextInt (3);
        std::vector<int> pads;
        while ((int) pads.size() < voicesN) { const int p = r.nextInt (kPads); if (std::find (pads.begin(), pads.end(), p) == pads.end()) pads.push_back (p); }
        const float density = g == 1 ? rv (0.2f, 0.4f) : rv (0.08f, 0.25f);
        add (0, pads[0], 1.0f);
        for (int s = 1; s < steps; ++s)
        {
            const float boost = (s % 4 == 0) ? 1.5f : 1.0f;
            if (chance (density * boost)) add (s, pads[(size_t) r.nextInt ((int) pads.size())], rv (0.55f, 1.0f));
        }
    }
    ++randomCount;
}

void Punch12Processor::handleAsyncUpdate()
{
    const int a = pendingAction.exchange (0);
    if (a & 2) undo();
    if (a & 4) redo();
    if (a & 1) randomize (selGroup.load(), randomWhat.load());
}

void Punch12Processor::handleMidiIn (juce::MidiBuffer& midi)
{
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int off = meta.samplePosition;
        const int ch = m.getChannel();
        if (m.isController())
        {
            applyCc (m.getControllerNumber(), m.getControllerValue());
            continue;
        }
        if (m.isChannelPressure() || m.isAftertouch())
        {
            const float v = (m.isChannelPressure() ? m.getChannelPressureValue() : m.getAfterTouchValue()) / 127.0f;
            if (punch.load() >= 0) punchAmount = 0.35f + 0.65f * v;
            continue;
        }
        if (! m.isNoteOnOrOff()) continue;
        const bool on = m.isNoteOn();
        const int note = m.getNoteNumber();
        if (on) { lastNote = note; lastNoteCh = ch; ++midiActivity; }

        const int g = selGroup.load();
        if ((ch == 10 || ch == 15) && note >= 36 && note <= 51) // ch10 = Arturia mode pads, ch15 = Live's MiniLab 3 script pad translation
        {
            const int idx = note - 36;
            if (idx >= kPads) { if (on) events.push_back ({ off, evGroupSel, idx - kPads, 0, 0, 0, 0 }); continue; }
            if (punchMode.load())
            {
                if (on) events.push_back ({ off, evPunchOn, g, idx, m.getFloatVelocity(), 0, 0 });
                else if (punch.load() == idx) events.push_back ({ off, evPunchOff, g, idx, 0, 0, 0 });
                continue;
            }
            if (on) events.push_back ({ off, evNoteOn, g, idx, m.getFloatVelocity(), 0, -1 });
            else events.push_back ({ off, evNoteOff, g, idx, 0, 0, noteKey (g, idx, 0) });
            continue;
        }
        if (keysMode.load())
        {
            const int p = selPad.load();
            const int semis = note - 60;
            if (on) events.push_back ({ off, evNoteOn, g, p, m.getFloatVelocity(), semis, -1 });
            else events.push_back ({ off, evNoteOff, g, p, 0, semis, noteKey (g, p, semis) });
            continue;
        }
        // keys / clips: every key is a different pad; each octave is one group (C1 = A kick ... wraps outside 36-83)
        const int idx = ((note - 36) % (kGroups * kPads) + kGroups * kPads) % (kGroups * kPads);
        const int gg = idx / kPads, pp = idx % kPads;
        if (on) events.push_back ({ off, evNoteOn, gg, pp, m.getFloatVelocity(), 0, -1 });
        else events.push_back ({ off, evNoteOff, gg, pp, 0, 0, noteKey (gg, pp, 0) });
    }
}

void Punch12Processor::recordHit (int g, int p, float vel, int semis, double absTick)
{
    auto& P = proj();
    const int pi = P.curPat[g];
    auto& pt = P.pat[g][pi];
    const int Lt = pt.lengthTicks();
    double local = curTick[g].load() >= 0 ? curTick[g].load() + (absTick - blockTickStart) : std::fmod (absTick, (double) Lt);
    local = std::fmod (local, (double) Lt);
    if (local < 0) local += Lt;
    int tick = (int) local;
    if (quantize.load())
    {
        tick = (int) (std::lround (local / kTicksPer16) * kTicksPer16) % Lt;
        if (tick > local && tick - local < kTicksPer16) skipOnce[g][p] = tick;
    }
    // replace an existing hit on the same tick
    pt.notes.erase (std::remove_if (pt.notes.begin(), pt.notes.end(),
                                    [&] (const Note& n) { return n.tick == tick && n.pad == p && n.semis == semis; }),
                    pt.notes.end());
    pt.insert ({ tick, kTicksPer16, juce::jmax (0.05f, vel), p, semis });
    for (auto& r : recPend)
        if (! r.used) { r = { true, noteKey (g, p, semis), g, pi, tick, p, semis, absTick }; break; }
}

void Punch12Processor::noteOff (int key, double absTick, int off, juce::MidiBuffer& midiOut)
{
    for (auto& v : voices)
        if (v.active && v.key == key && ! v.fading && v.mode != modeOneShot) v.release();
    for (auto& o : offs)
        if (o.used && o.key == key && o.left > 1.0e11)
        {
            if (o.midiCh > 0) midiOut.addEvent (juce::MidiMessage::noteOff (o.midiCh, o.midiNote), off);
            o.used = false;
        }
    for (auto& r : recPend)
        if (r.used && r.key == key)
        {
            auto& pt = proj().pat[r.g][r.pat];
            for (auto& n : pt.notes)
                if (n.tick == r.tick && n.pad == r.pad && n.semis == r.semis)
                    n.len = juce::jlimit (6, pt.lengthTicks(), (int) std::lround (absTick - r.startAbs));
            r.used = false;
        }
}

void Punch12Processor::trigger (int g, int p, float vel, int semis, int len, int off, juce::MidiBuffer& midiOut)
{
    auto& P = proj();
    float prm[kParams];
    for (int k = 0; k < kParams; ++k) prm[k] = effectiveParam (g, p, k);
    const int key = noteKey (g, p, semis);
    trigCount[g][p].fetch_add (1);

    const int mch = juce::roundToInt (prm[pMidiCh]);
    if (mch > 0)
    {
        const int note = juce::jlimit (0, 127, 60 + juce::roundToInt (prm[pPitch]) + semis);
        midiOut.addEvent (juce::MidiMessage::noteOn (mch, note, (juce::uint8) juce::jlimit (1, 127, (int) (vel * 127))), off);
        addPendingOff (len > 0 ? off + len / blockTps : 1.0e12, key, mch, note);
        return;
    }

    auto smp = P.samples[g][p];
    if (smp == nullptr) smp = kit::get (g, p);
    if (prm[pScSend] > 0.0f) duckEnv = juce::jmax (duckEnv, prm[pScSend]);

    VoiceParams vp;
    std::copy (prm, prm + kParams, vp.p);
    vp.vel = vel;
    vp.semis = (float) semis + P.groupPitch[g];
    vp.groupGain = P.groupLevel[g];
    vp.groupSend = P.groupSend[g];

    // choke the previous hit of the same pad/note
    for (auto& v : voices)
        if (v.active && v.key == key && ! v.fading) v.kill (sr);

    // polyphony budget: 16 mono or 12 stereo voices (mono = 3 units, stereo = 4, budget 48)
    const int cost = smp->buf.getNumChannels() > 1 ? 4 : 3;
    for (;;)
    {
        int used = 0;
        Voice* oldest = nullptr;
        for (auto& v : voices)
            if (v.active && ! v.fading)
            {
                used += v.stereo ? 4 : 3;
                if (oldest == nullptr || v.age < oldest->age) oldest = &v;
            }
        if (used + cost <= 48 || oldest == nullptr) break;
        oldest->kill (sr);
    }

    Voice* target = nullptr;
    Voice* oldestAny = nullptr;
    for (auto& v : voices)
    {
        if (! v.active) { target = &v; break; }
        if (oldestAny == nullptr || v.age < oldestAny->age) oldestAny = &v;
    }
    if (target == nullptr) target = oldestAny;
    target->start (std::move (smp), g, p, key, vp, sr, ++voiceAge);
    if (target->mode != modeOneShot && len > 0) addPendingOff (off + len / blockTps, key, 0, 0);
}

//==============================================================================
void Punch12Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    lbInbox.take (midi);
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int numIn = getTotalNumInputChannels();
    if (inBuf.getNumSamples() < n) inBuf.setSize (2, n, false, false, true);
    if (sendBuf.getNumSamples() < n) sendBuf.setSize (2, n, false, false, true);
    inBuf.clear (0, n);
    for (int c = 0; c < juce::jmin (2, numIn); ++c) inBuf.copyFrom (c, 0, buffer, c, 0, n);
    if (numIn == 1) inBuf.copyFrom (1, 0, buffer, 0, 0, n);
    inputPeak = juce::jmax (inputPeak.load() * 0.9f, inBuf.getMagnitude (0, n));
    buffer.clear();
    sendBuf.clear();

    // ---- transport
    bool hostPlaying = false;
    double hostPpq = 0, hostBpm = 0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            hostPlaying = pos->getIsPlaying();
            if (auto b = pos->getBpm()) hostBpm = *b;
            if (auto q = pos->getPpqPosition()) hostPpq = *q;
        }
    if (resetInternal.exchange (false)) internalPpq = 0.0;

    bool playing = false;
    double bpm = hostBpm > 0 ? hostBpm : (double) param ("bpm"), ppqStart = 0; // Live's tempo always wins when hosted
    hostTempo = hostBpm > 0;
    if (hostPlaying)
    {
        playing = true;
        ppqStart = hostPpq;
        internalPpq = hostPpq;
    }
    else if (internalPlay.load())
    {
        playing = true;
        ppqStart = internalPpq;
    }
    const double pps = bpm / 60.0 / sr;
    const double ppqEnd = ppqStart + pps * n;
    if (playing && ! hostPlaying) internalPpq = ppqEnd;
    playingNow = playing;
    displayBpm = (float) bpm;
    const double tickStart = ppqStart * kTPQ, tps = pps * kTPQ;
    blockTickStart = tickStart; blockTps = tps; blockPlaying = playing;

    events.clear();
    {
        const juce::SpinLock::ScopedTryLockType tl (uiLock);
        if (tl.isLocked()) { for (auto& e : uiEvents) events.push_back (e); uiEvents.clear(); }
    }

    const juce::SpinLock::ScopedLockType dataLock (lock);
    auto& P = proj();
    if (killAll.exchange (false))
        for (auto& v : voices) v.active = false;

    handleMidiIn (midi);
    midi.clear();

    // ---- sequencer
    if (playing)
    {
        const int total = songMode.load() ? songTotalTicks() : 0;
        if (total > 0)
        {
            double t = tickStart;
            const double tEnd = tickStart + tps * n;
            bool first = true;
            while (t < tEnd - 1.0e-9)
            {
                double rel = std::fmod (t, (double) total);
                if (rel < 0) rel += total;
                int pos = 0, acc = 0;
                for (; pos < P.songLen; ++pos)
                {
                    const int L = sceneLenTicks (P.song[pos]);
                    if (rel < acc + L) break;
                    acc += L;
                }
                pos = juce::jmin (pos, P.songLen - 1);
                const int L = sceneLenTicks (P.song[pos]);
                const double segEnd = juce::jmin (tEnd, t + (acc + L - rel));
                const int sc = P.song[pos];
                for (int g = 0; g < kGroups; ++g)
                {
                    const int pi = P.scene[sc][g];
                    P.curPat[g] = pi;
                    gatherGroup (g, pi, rel - acc, segEnd - t, (t - tickStart) / tps, tps, n);
                    if (first)
                    {
                        const int Lt = P.pat[g][pi].lengthTicks();
                        curTick[g] = (int) std::fmod (rel - acc, (double) Lt);
                    }
                }
                if (first) { songPos = pos; P.curScene = sc; }
                first = false;
                t = juce::jmax (segEnd, t + 1.0e-6);
            }
        }
        else
        {
            for (int g = 0; g < kGroups; ++g)
            {
                const int pi = P.curPat[g];
                const double Lt = P.pat[g][pi].lengthTicks();
                double local = std::fmod (tickStart, Lt);
                if (local < 0) local += Lt;
                gatherGroup (g, pi, local, tps * n, 0.0, tps, n);
                curTick[g] = (int) local;
            }
        }
        if (param ("metro") > 0.0f)
            for (long long k = (long long) std::ceil (ppqStart); (double) k < ppqEnd; ++k)
                events.push_back ({ juce::jlimit (0, n - 1, (int) ((k - ppqStart) / pps)), evClick, 0, 0, (k % 4) == 0 ? 1.0f : 0.0f, 0, 0 });
    }
    else
        for (int g = 0; g < kGroups; ++g) curTick[g] = -1;

    // ---- scheduled note-offs
    for (auto& o : offs)
    {
        if (! o.used || o.left > 1.0e11) continue;
        if (o.left < n)
        {
            const int off = juce::jlimit (0, n - 1, (int) o.left);
            if (o.midiCh > 0) midi.addEvent (juce::MidiMessage::noteOff (o.midiCh, o.midiNote), off);
            else events.push_back ({ off, evNoteOff, 0, 0, 0, 0, o.key });
            o.used = false;
        }
    }

    std::stable_sort (events.begin(), events.end(), [] (const Ev& a, const Ev& b) { return a.off < b.off; });

    // ---- render
    float* L = buffer.getWritePointer (0);
    float* R = buffer.getWritePointer (1);
    float* SL = sendBuf.getWritePointer (0);
    float* SR = sendBuf.getWritePointer (1);
    const float metroLevel = param ("metro");
    size_t ei = 0;
    for (int i = 0; i < n; ++i)
    {
        while (ei < events.size() && events[ei].off <= i)
        {
            const auto e = events[ei++];
            switch (e.type)
            {
                case evClick: clickEnv = 1.0f; clickFreq = e.vel > 0.5f ? 1600.0f : 1000.0f; clickPh = 0; break;
                case evNoteOn:
                    if (e.len < 0 && playing && recording.load()) recordHit (e.g, e.p, e.vel, e.semis, tickStart + tps * i);
                    if (e.len < 0) selPad = e.semis == 0 ? e.p : selPad.load();
                    trigger (e.g, e.p, e.vel, e.semis, e.len < 0 ? 0 : e.len, i, midi);
                    break;
                case evNoteOff: noteOff (e.len, tickStart + tps * i, i, midi); break;
                case evFader: P.fader[e.g][e.p] = e.vel; break;
                case evGroupSel: selGroup = e.g; break;
                case evPunchOn: punch = e.p; punchAmount = 0.35f + 0.65f * e.vel; break;
                case evPunchOff: punch = -1; break;
                default: break;
            }
        }

        duckEnv *= duckMul;
        float l = 0, r = 0, sl = 0, sr2 = 0;
        for (auto& v : voices)
            if (v.active) v.render (l, r, sl, sr2, duckEnv);

        if (clickEnv > 0.0001f)
        {
            clickPh += clickFreq / (float) sr;
            const float c = std::sin (clickPh * juce::MathConstants<float>::twoPi) * clickEnv * metroLevel * 0.5f;
            clickEnv *= 0.9985f;
            l += c; r += c;
        }
        L[i] = l; R[i] = r; SL[i] = sl; SR[i] = sr2;
    }
    {
        int used = 0;
        for (auto& v : voices) if (v.active && ! v.fading) used += v.stereo ? 4 : 3;
        voicesUsed = used;
        for (auto& o : offs) if (o.used && o.left < 1.0e11) o.left -= n;
    }

    // ---- fx chain
    const int fx2 = (int) param ("fx2Type") - 1;
    if (fx2 >= 0)
    {
        masterFx.process (sendBuf, buffer, n, (int) param ("fxType"), param ("fxX"), param ("fxY"), bpm, false);
        masterFx2.process (sendBuf, buffer, n, fx2, param ("fx2X"), param ("fx2Y"), bpm);
    }
    else
        masterFx.process (sendBuf, buffer, n, (int) param ("fxType"), param ("fxX"), param ("fxY"), bpm);
    dj.process (L, R, n, param ("fader"), sr);
    punchFx.setActive (punch.load(), punch.load() >= 0 ? punchAmount.load() : 0.0f);
    punchFx.process (L, R, n, bpm);

    const float comp = param ("comp");
    if (comp > 0.01f)
    {
        masterComp.setThreshold (-30.0f * comp);
        masterComp.setRatio (1.0f + 5.0f * comp);
        juce::dsp::AudioBlock<float> blk (buffer.getArrayOfWritePointers(), 2, (size_t) n);
        masterComp.process (juce::dsp::ProcessContextReplacing<float> (blk));
        buffer.applyGain (0, n, juce::Decibels::decibelsToGain (8.0f * comp));
    }

    const float vol = param ("volume");
    for (int i = 0; i < n; ++i)
    {
        volSmooth += (vol - volSmooth) * 0.002f;
        const float g = volSmooth * volSmooth * 1.2f;
        L[i] = std::tanh (L[i] * g);
        R[i] = std::tanh (R[i] * g);
    }

    // ---- sampler
    const int st = samplerState.load();
    if (st == smpArmed || st == smpRecording)
    {
        const auto& src = samplerSource.load() == 0 ? inBuf : buffer;
        int start = 0;
        if (st == smpArmed)
        {
            start = -1;
            for (int i = 0; i < n && start < 0; ++i)
                if (std::abs (src.getSample (0, i)) > 0.02f || std::abs (src.getSample (1, i)) > 0.02f) start = i;
            if (start >= 0) { samplerState = smpRecording; recPos = 0; }
        }
        if (start >= 0)
        {
            const int cnt = juce::jmin (n - start, recBuf.getNumSamples() - recPos);
            for (int c = 0; c < 2; ++c) recBuf.copyFrom (c, recPos, src, c, start, cnt);
            recPos += cnt;
            recSamples = recPos;
            if (recPos >= recBuf.getNumSamples()) samplerState = smpDone;
        }
    }
}

//==============================================================================
// Persistence
std::unique_ptr<juce::XmlElement> Punch12Processor::projectToXml (int i)
{
    // The audio thread waits for this lock, so it is only ever held for a small copy at a time: never while text is made.
    auto copied = std::make_unique<Project>();
    auto& P = *copied;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        const auto& from = *projects[(size_t) i];
        std::memcpy (P.scene, from.scene, sizeof (P.scene));
        std::memcpy (P.song, from.song, sizeof (P.song));
        std::memcpy (P.curPat, from.curPat, sizeof (P.curPat));
        std::memcpy (P.params, from.params, sizeof (P.params));
        std::memcpy (P.groupLevel, from.groupLevel, sizeof (P.groupLevel));
        std::memcpy (P.groupSend, from.groupSend, sizeof (P.groupSend));
        std::memcpy (P.groupPitch, from.groupPitch, sizeof (P.groupPitch));
        std::memcpy (P.fader, from.fader, sizeof (P.fader));
        P.songLen = from.songLen;
        P.curScene = from.curScene;
    }
    for (int g = 0; g < kGroups; ++g)
    {
        SamplePtr held[kPads];
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            for (int p = 0; p < kPads; ++p) held[p] = projects[(size_t) i]->samples[g][p];
        }
        for (int p = 0; p < kPads; ++p) P.samples[g][p] = std::move (held[p]);
        for (int pi = 0; pi < kPatterns; ++pi)
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            const auto& from = projects[(size_t) i]->pat[g][pi];
            if (! from.isEmpty()) P.pat[g][pi] = from;
        }
    }
    auto x = std::make_unique<juce::XmlElement> ("PROJECT");
    x->setAttribute ("i", i);
    x->setAttribute ("songLen", P.songLen);
    x->setAttribute ("curScene", P.curScene);
    juce::StringArray song, scenes;
    for (int k = 0; k < P.songLen; ++k) song.add (juce::String (P.song[k]));
    for (int s = 0; s < kScenes; ++s)
        scenes.add (juce::String (P.scene[s][0]) + "." + juce::String (P.scene[s][1]) + "." + juce::String (P.scene[s][2]) + "." + juce::String (P.scene[s][3]));
    x->setAttribute ("song", song.joinIntoString (","));
    x->setAttribute ("scenes", scenes.joinIntoString (";"));

    for (int g = 0; g < kGroups; ++g)
    {
        auto* ge = x->createNewChildElement ("GROUP");
        ge->setAttribute ("i", g);
        ge->setAttribute ("level", P.groupLevel[g]);
        ge->setAttribute ("send", P.groupSend[g]);
        ge->setAttribute ("pitch", P.groupPitch[g]);
        ge->setAttribute ("curPat", P.curPat[g]);
        juce::StringArray fd;
        for (int k = 0; k < kPage1; ++k) fd.add (juce::String (P.fader[g][k], 3));
        ge->setAttribute ("fader", fd.joinIntoString (","));
        for (int p = 0; p < kPads; ++p)
        {
            auto* pe = ge->createNewChildElement ("PAD");
            pe->setAttribute ("i", p);
            juce::StringArray prm;
            for (int k = 0; k < kParams; ++k) prm.add (juce::String (P.params[g][p][k], 4));
            pe->setAttribute ("params", prm.joinIntoString (","));
            if (P.samples[g][p] != nullptr && P.samples[g][p]->path.isNotEmpty()) pe->setAttribute ("sample", P.samples[g][p]->path);
        }
        for (int pi = 0; pi < kPatterns; ++pi)
        {
            const auto& pt = P.pat[g][pi];
            if (pt.isEmpty()) continue;
            auto* te = ge->createNewChildElement ("PAT");
            te->setAttribute ("i", pi);
            te->setAttribute ("bars", pt.bars);
            juce::StringArray ns, ls;
            for (auto& nt : pt.notes)
                ns.add (juce::String (nt.tick) + "," + juce::String (nt.len) + "," + juce::String (nt.vel, 3) + "," + juce::String (nt.pad) + "," + juce::String (nt.semis));
            for (int k = 0; k < kPage1; ++k)
            {
                juce::StringArray pts;
                for (auto& f : pt.lanes[k]) pts.add (juce::String (f.step) + "=" + juce::String (f.v, 3));
                ls.add (pts.joinIntoString (","));
            }
            te->setAttribute ("notes", ns.joinIntoString (";"));
            te->setAttribute ("lanes", ls.joinIntoString ("|"));
        }
    }
    return x;
}

void Punch12Processor::projectFromXml (int i, const juce::XmlElement& x)
{
    auto fresh = std::make_unique<Project>();
    auto& P = *fresh;
    P.songLen = juce::jlimit (1, kSongMax, x.getIntAttribute ("songLen", 1));
    P.curScene = juce::jlimit (0, kScenes - 1, x.getIntAttribute ("curScene", 0));
    juce::StringArray song, scenes;
    song.addTokens (x.getStringAttribute ("song"), ",", "");
    for (int k = 0; k < song.size() && k < kSongMax; ++k) P.song[k] = juce::jlimit (0, kScenes - 1, song[k].getIntValue());
    scenes.addTokens (x.getStringAttribute ("scenes"), ";", "");
    for (int s = 0; s < scenes.size() && s < kScenes; ++s)
    {
        juce::StringArray q; q.addTokens (scenes[s], ".", "");
        for (int g = 0; g < kGroups && g < q.size(); ++g) P.scene[s][g] = juce::jlimit (0, kPatterns - 1, q[g].getIntValue());
    }
    for (auto* ge : x.getChildWithTagNameIterator ("GROUP"))
    {
        const int g = ge->getIntAttribute ("i", -1);
        if (g < 0 || g >= kGroups) continue;
        P.groupLevel[g] = (float) ge->getDoubleAttribute ("level", 1.0);
        P.groupSend[g] = (float) ge->getDoubleAttribute ("send", 0.0);
        P.groupPitch[g] = (float) ge->getDoubleAttribute ("pitch", 0.0);
        P.curPat[g] = juce::jlimit (0, kPatterns - 1, ge->getIntAttribute ("curPat", 0));
        juce::StringArray fd; fd.addTokens (ge->getStringAttribute ("fader"), ",", "");
        for (int k = 0; k < kPage1 && k < fd.size(); ++k) P.fader[g][k] = fd[k].getFloatValue();
        for (auto* pe : ge->getChildWithTagNameIterator ("PAD"))
        {
            const int p = pe->getIntAttribute ("i", -1);
            if (p < 0 || p >= kPads) continue;
            juce::StringArray prm; prm.addTokens (pe->getStringAttribute ("params"), ",", "");
            for (int k = 0; k < kParams && k < prm.size(); ++k) P.params[g][p][k] = prm[k].getFloatValue();
            const auto path = pe->getStringAttribute ("sample");
            if (path.isNotEmpty())
                if (auto s = loadSampleFile (juce::File (path))) P.samples[g][p] = s;
        }
        for (auto* te : ge->getChildWithTagNameIterator ("PAT"))
        {
            const int pi = te->getIntAttribute ("i", -1);
            if (pi < 0 || pi >= kPatterns) continue;
            auto& pt = P.pat[g][pi];
            pt.bars = juce::jlimit (1, kMaxBars, te->getIntAttribute ("bars", 1));
            juce::StringArray ns; ns.addTokens (te->getStringAttribute ("notes"), ";", "");
            for (auto& s : ns)
            {
                juce::StringArray f; f.addTokens (s, ",", "");
                if (f.size() < 5) continue;
                pt.insert ({ f[0].getIntValue(), f[1].getIntValue(), f[2].getFloatValue(), juce::jlimit (0, kPads - 1, f[3].getIntValue()), f[4].getIntValue() });
            }
            juce::StringArray ls; ls.addTokens (te->getStringAttribute ("lanes"), "|", "");
            for (int k = 0; k < kPage1 && k < ls.size(); ++k)
            {
                juce::StringArray pts; pts.addTokens (ls[k], ",", "");
                for (auto& s : pts)
                    if (s.contains ("="))
                        pt.lanes[k].push_back ({ s.upToFirstOccurrenceOf ("=", false, false).getIntValue(),
                                                 s.fromFirstOccurrenceOf ("=", false, false).getFloatValue() });
            }
        }
    }
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        std::swap (projects[(size_t) i], fresh);
        killAll = true;
    }
    // the old one goes here, after the lock
}

void Punch12Processor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root ("PUNCH12");
    root.setAttribute ("version", 2);
    root.setAttribute ("project", projIdx.load());
    root.setAttribute ("quantize", quantize.load());
    if (auto x = apvts.copyState().createXml()) root.addChildElement (x.release());
    juce::StringArray cc;
    for (int i = 0; i < 128; ++i) if (ccMap[i].load() != ccNone) cc.add (juce::String (i) + ":" + juce::String (ccMap[i].load()));
    root.setAttribute ("ccmap", cc.joinIntoString (","));
    for (int i = 0; i < kProjects; ++i) root.addChildElement (projectToXml (i).release());
    copyXmlToBinary (root, destData);
}

void Punch12Processor::setStateInformation (const void* data, int sizeInBytes)
{
    auto root = getXmlFromBinary (data, sizeInBytes);
    if (root == nullptr || ! root->hasTagName ("PUNCH12")) return;
    if (auto* ps = root->getChildByName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*ps));
    quantize = root->getBoolAttribute ("quantize", true);
    if (root->hasAttribute ("ccmap"))
    {
        for (auto& c : ccMap) c = ccNone;
        juce::StringArray cc; cc.addTokens (root->getStringAttribute ("ccmap"), ",", "");
        for (auto& s : cc)
        {
            const int num = s.upToFirstOccurrenceOf (":", false, false).getIntValue();
            if (num >= 0 && num < 128) ccMap[num] = s.fromFirstOccurrenceOf (":", false, false).getIntValue();
        }
    }
    for (auto* pe : root->getChildWithTagNameIterator ("PROJECT"))
    {
        const int i = pe->getIntAttribute ("i", -1);
        if (i >= 0 && i < kProjects) projectFromXml (i, *pe);
    }
    projIdx = juce::jlimit (0, kProjects - 1, root->getIntAttribute ("project", 0));
}

juce::AudioProcessorEditor* Punch12Processor::createEditor() { return lbskin::framed (new Punch12Editor (*this)); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Punch12Processor(); }
