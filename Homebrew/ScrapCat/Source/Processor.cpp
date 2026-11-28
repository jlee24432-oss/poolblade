#include "Processor.h"
#include <algorithm>
#include <cmath>
#include <limits>
using namespace juce;

namespace
{
constexpr float kUnity = 0.8f;
const double kArpRates[6] = { 1, 2, 3, 4, 6, 8 };

// Leaves anything below the ceiling alone and rounds off what would clip.
float safety (float x)
{
    constexpr float knee = 0.98f;
    const float a = std::abs (x);
    if (a <= knee) return x;
    return std::copysign (knee + (1 - knee) * std::tanh ((a - knee) / (1 - knee)), x);
}
}

// ------------------------------------------------------------------ construction and parameters
AudioProcessorValueTreeState::ParameterLayout ScrapCatProcessor::layout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    const auto percent = [] (float v, int) { return String (roundToInt (v * 100)) + " %"; };
    const auto knob = [&] (int p, float def)
    {
        auto attributes = AudioParameterFloatAttributes().withStringFromValueFunction (percent);
        if (p == pMaster)
            attributes = AudioParameterFloatAttributes().withStringFromValueFunction (
                [] (float v, int)
                {
                    const float gain = masterGain (v);
                    return gain <= 0 ? String ("off") : String (Decibels::gainToDecibels (gain), 1) + " dB";
                });
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { kParamIds[p], 1 }, kParamNames[p], NormalisableRange<float> (0, 1), def, attributes));
    };
    const auto toggle = [&] (int p, bool def) { l.add (std::make_unique<AudioParameterBool> (ParameterID { kParamIds[p], 1 }, kParamNames[p], def)); };
    const auto choice = [&] (int p, const StringArray& s, int def) { l.add (std::make_unique<AudioParameterChoice> (ParameterID { kParamIds[p], 1 }, kParamNames[p], s, def)); };

    const float defaults[8] = { 0.62f, 0.15f, 0.02f, 0.35f, 0.35f, 0.5f, 0.0f, 0.65f };
    for (int i = 0; i < 8; ++i) knob (i, defaults[i]);
    choice (pSound, StringArray (kSoundNames, kSounds), 0);
    choice (pKey, StringArray (kNoteNames, 12), 0);
    choice (pScale, StringArray (kScaleNames, kNumScales), 1);
    choice (pDir, { "RIGHT", "DOWN", "CLOCKWISE", "COUNTER" }, 0);
    choice (pPages, { "1", "2", "3", "4", "5", "6", "7", "8" }, 0);
    toggle (pArpOn, false);
    knob (pArpX, 0.5f);
    knob (pArpY, 0.1f);
    toggle (pDlyOn, false);
    knob (pDlyX, 0.5f);
    knob (pDlyY, 0.4f);
    toggle (pDckOn, false);
    knob (pDckX, 0.6f);
    knob (pDckY, 0.7f);
    toggle (pSync, true);
    toggle (pKeyPads, true);
    toggle (pSynthOn, true);
    StringArray numbers;
    for (int i = 1; i <= kPatterns; ++i) numbers.add (String (i));
    choice (pPattern, numbers, 0);
    toggle (pChain, false);
    knob (pMaster, kUnity);
    toggle (pFxOn, true);
    knob (pFxCore, 0.5f);
    toggle (pFxShared, false);
    knob (pSampleLevel, 0.4f);      // leaves room for several stems of a mastered song
    choice (pPadTarget, { "CHORDS", "SAMPLES" }, 0);
    knob (pUnfold, 0.0f);
    toggle (pKeyMatch, false);
    return l;
}

ScrapCatProcessor::ScrapCatProcessor() : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)), apvts (*this, nullptr, "STATE", layout())
{
    lbInbox.onMessage = [this] (int what, int, const juce::File& f)
    {
        if (what == lblink::kLoad) loadSong (f);
    };
    for (int p = 0; p < kNumParams; ++p)
    {
        raw[p] = apvts.getRawParameterValue (kParamIds[p]);
        par[p] = apvts.getParameter (kParamIds[p]);
    }
    for (auto& x : pending) x = -1.0f;
    for (auto& x : actions) x = 0;
    for (auto& x : padDown) x = false;
    for (auto& x : noteBits) x = 0;
    for (auto& x : lootFit) x = 0;
    for (auto& x : loot) x = 0;
    for (auto& x : outLevel) x = 0;
    std::fill (std::begin (heldLead), std::end (heldLead), -1);
    std::fill (std::begin (recordStart), std::end (recordStart), -1);
    std::fill (std::begin (recordCell), std::end (recordCell), -1);
    if (! midi.loadDefault()) midi.loadMiniLab();
    for (int p = 0; p < kPads; ++p) bank.pads[p] = deckChord (0, p, ival (pScale)).pack();
    roll();
    startTimerHz (60);
}

ScrapCatProcessor::~ScrapCatProcessor()
{
    stopTimer();
    library.cancel();
    ++clipGeneration;
    clipBuilder.removeAllJobs (true, 10000);
}

void ScrapCatProcessor::setNorm (int p, float n)
{
    par[p]->beginChangeGesture();
    par[p]->setValueNotifyingHost (jlimit (0.0f, 1.0f, n));
    par[p]->endChangeGesture();
}

float ScrapCatProcessor::masterGain (float c)
{
    return c <= 0.0005f ? 0.0f : std::pow (c / kUnity, 3.0f);
}

// ------------------------------------------------------------------ chord loot
// Suggests chords that follow the selected pad: shared tones, smooth voice leading and key fit, plus luck.
void ScrapCatProcessor::roll()
{
    const int scale = ival (pScale);
    const Chord previous = bank.padChord ((selPad + kPads - 1) % kPads);      // builds on the pad to the left
    lootFrom = previous.pack();
    const int previousMask = previous.noteMask();
    struct Candidate
    {
        float score;
        Chord chord;
        int fit;
    };
    std::vector<Candidate> list;
    for (int i = 0; i < 90; ++i)
    {
        Chord c;
        c.root = lootRandom.nextInt (12);
        c.type = lootRandom.nextInt (kNumTypes);
        c.inversion = lootRandom.nextInt (3);
        if (c.root == previous.root && c.type == previous.type) continue;
        const int mask = c.noteMask();
        int shared = 0, inKeyNotes = 0, size = 0, leading = 0;
        for (int k = 0; k < 12; ++k)
        {
            if (! (mask >> k & 1)) continue;
            ++size;
            shared += previousMask >> k & 1;
            inKeyNotes += noteInScale (scale, k) ? 1 : 0;
            leading += (previousMask >> ((k + 1) % 12) & 1) | (previousMask >> ((k + 11) % 12) & 1);
        }
        const int move = (c.root - previous.root + 12) % 12;
        const bool strong = move == 3 || move == 5 || move == 7 || move == 8 || move == 9;
        const float fit = 0.62f * (float) inKeyNotes / (float) size + 0.09f * (float) jmin (2, shared) + 0.05f * (float) jmin (2, leading) + (strong ? 0.1f : 0.0f);
        list.push_back ({ fit + lootRandom.nextFloat() * 0.35f, c, jlimit (1, 99, roundToInt (fit * 96)) });
    }
    std::sort (list.begin(), list.end(), [] (const Candidate& a, const Candidate& b) { return a.score > b.score; });
    int n = 0;
    for (auto& k : list)
    {
        bool sameRoot = false;
        for (int i = 0; i < n; ++i) sameRoot |= Chord::unpack (loot[i]).root == k.chord.root;
        if (sameRoot) continue;
        loot[n] = k.chord.pack();
        lootFit[n] = k.fit;
        if (++n == kLoot) break;
    }
    lootSel = -1;
}

void ScrapCatProcessor::audition (int card)
{
    lootSel = card;
    preview (Chord::unpack (loot[card]));
}

void ScrapCatProcessor::equip()
{
    const int s = lootSel;
    if (s < 0)      // nothing picked yet: hear the first card
    {
        audition (0);
        return;
    }
    const auto c = Chord::unpack (loot[s]);
    bank.pushUndo();
    xp += 10 * (1 + rarity (c));
    bank.pads[selPad] = c.pack();
    selPad = (selPad + 1) % kPads;
    roll();
}

void ScrapCatProcessor::setPadChord (int pad, Chord c)
{
    bank.pushUndo();
    bank.pads[pad] = c.pack();
    selPad = pad;
    lootSel = -1;
    preview (c);
}

void ScrapCatProcessor::deal (int deck)
{
    bank.pushUndo();
    for (int p = 0; p < kPads; ++p) bank.pads[p] = deckChord (deck, p, ival (pScale)).pack();
}

// ------------------------------------------------------------------ actions
void ScrapCatProcessor::push (Event e)
{
    const auto scope = fifo.write (1);
    if (scope.blockSize1 > 0) events[scope.startIndex1] = e;
}

void ScrapCatProcessor::pressPad (int pad, bool down)
{
    selPad = pad;
    push ({ Event::pad, pad, down, 0 });
}

void ScrapCatProcessor::pressSample (int pad, bool down)
{
    selSample = pad;
    push ({ Event::sample, pad, down, 0 });
}

void ScrapCatProcessor::holdFx (int slot, bool down)
{
    if (down)
        fxHeld.fetch_or (1 << slot);
    else
        fxHeld.fetch_and (~(1 << slot));
}

void ScrapCatProcessor::preview (Chord c)
{
    push ({ Event::previewOn, 0, true, c.pack() });
    previewTicks = 60;
}

void ScrapCatProcessor::setFx (int slot, int field, float value)
{
    fx::RackState r;
    const int f = slot * fx::kFieldsPerSlot + field;
    r.set (f, value);
    bank.rack[fxPattern()][f] = r.get (f);
}

void ScrapCatProcessor::setFxStrip (int field, float value)
{
    fx::RackState r;
    const int f = fx::kSlots * fx::kFieldsPerSlot + field;
    r.set (f, value);
    bank.rack[fxPattern()][f] = r.get (f);
}

void ScrapCatProcessor::loadRig (int rig)
{
    currentRig = (rig % fx::kNumRigs + fx::kNumRigs) % fx::kNumRigs;
    bank.pushUndo();
    bank.setRack (fxPattern(), fx::factoryRig (currentRig));
}

void ScrapCatProcessor::stepRig (int by)
{
    const int rig = shownRig();
    loadRig ((rig >= 0 ? rig : currentRig.load()) + by);
}

void ScrapCatProcessor::undo()
{
    if (bank.undo()) rebuildClips();
}

void ScrapCatProcessor::redo()
{
    if (bank.redo()) rebuildClips();
}

void ScrapCatProcessor::doAction (int t)
{
    if (t == tPlay)
    {
        if (running && ! run && on (pSync))
            setNorm (pSync, 0);      // mute while following the DAW
        else
            run = ! run;
    }
    else if (t == tRec)
    {
        if (! rec) bank.pushUndo();      // undo takes back the whole recording
        rec = ! rec;
    }
    else if (t == tRoll)
        roll();
    else if (t == tEquip)
        equip();
    else if (t == tFxNext)
        xyMode = (xyMode + 1) % 3;
    else if (inRange (t, tLoot0, kLoot))
        audition (t - tLoot0);
    else if (inRange (t, tPat0, kPatterns))
        selectPattern (t - tPat0);
    else if (t == tPatPrev)
        selectPattern (pattern() - 1);
    else if (t == tPatNext)
        selectPattern (pattern() + 1);
    else if (t == tChainAdd)
        bank.chainAdd (pattern());
    else if (t == tUndo)
        undo();
    else if (t == tRedo)
        redo();
    else if (t == tRigPrev)
        stepRig (-1);
    else if (t == tRigNext)
        stepRig (1);
}

void ScrapCatProcessor::timerCallback()
{
    for (int t = 0; t < kNumTargets; ++t)
    {
        const float v = pending[t].exchange (-1.0f);
        if (v >= 0)
        {
            if (t < kNumParams)
                setNorm (t, v);
            else if (isFxAmount (t))
                setFx (t - tFxAmount0, 1, v);
            else
                setNorm (pArpX + 3 * xyMode + (t - tXyX), v);
        }
        if (t >= tPlay && ! isHeld (t) && ! isFxAmount (t) && actions[t].exchange (0) > 0) doAction (t);
    }
    if (const int d = encoder.exchange (0)) selPad = ((selPad + d) % kPads + kPads) % kPads;
    if (previewTicks > 0 && --previewTicks == 0) push ({ Event::previewOff, 0, false, 0 });
    if (ival (pPages) != lastPages)      // the Pages parameter sets the selected pattern's length
    {
        lastPages = ival (pPages);
        bank.length[pattern()] = lastPages + 1;
    }
    player.collectGarbage();
    if (auto loaded = library.takeResult())
    {
        setSong (loaded);
        songFolder = loaded->folder.getFullPathName();
        if (std::exchange (dealWhenLoaded, false))
            dealSong();
        else
            rebuildClips();
    }
}

// ------------------------------------------------------------------ songs and samples
void ScrapCatProcessor::setSong (std::shared_ptr<const LoadedSong> s)
{
    songKey = s == nullptr ? -1 : s->info.key + (s->info.minor ? 12 : 0);
    const ScopedLock sl (songLock);
    songNow = std::move (s);
}

std::shared_ptr<const LoadedSong> ScrapCatProcessor::currentSong() const
{
    const ScopedLock sl (songLock);
    return songNow;
}

void ScrapCatProcessor::loadSong (const File& f)
{
    dealWhenLoaded = true;
    library.load (f);
}

void ScrapCatProcessor::cancelSong()
{
    dealWhenLoaded = false;
    library.cancel();
}

void ScrapCatProcessor::dealSong()
{
    const auto song = currentSong();
    if (song == nullptr) return;
    bank.pushUndo();
    const auto pads = song::dealPads (song->candidates);
    for (int i = 0; i < kPads; ++i)
    {
        bank.samples[(size_t) i] = pads[(size_t) i];
        bank.sampleGain[i] = 0.75f;
        bank.sampleSemitones[i] = 0;
        bank.sampleLoop[i] = pads[(size_t) i].loop;
    }
    unfoldPatterns (song->separated);
    rebuildClips();
}

// Writes eight two-bar patterns that build the song up, drop it, break it down and bring it back.
void ScrapCatProcessor::unfoldPatterns (bool separated)
{
    enum
    {
        vox = 0,
        drum = 4,
        music = 8,
        bassline = 12,
        hook = 14,
        hit = 15
    };
    struct Step
    {
        int pad, step;
    };
    using Steps = std::vector<Step>;
    const std::vector<Steps> split = {
        { { music, 0 } },
        { { music, 0 }, { drum, 0 } },
        { { drum, 0 }, { bassline, 0 }, { music + 1, 0 } },
        { { drum, 0 }, { bassline, 0 }, { music + 1, 0 }, { vox, 0 }, { vox + 1, 16 } },
        { { drum + 1, 0 }, { bassline + 1, 0 }, { music + 2, 0 }, { vox + 2, 0 }, { vox + 2, 6 }, { vox + 2, 12 }, { vox + 2, 16 }, { vox + 2, 22 }, { hit, 28 }, { hit, 30 } },
        { { drum + 2, 0 }, { drum + 1, 16 }, { bassline + 1, 0 }, { music + 2, 0 }, { music + 3, 16 }, { vox, 8 }, { vox + 3, 24 } },
        { { music + 3, 0 }, { vox + 1, 0 } },
        { { hook, 0 } }
    };
    const std::vector<Steps> whole = { // without stems: hooks, then chops of hooks
                                       { { 0, 0 } },
                                       { { 1, 0 } },
                                       { { 2, 0 }, { 2, 16 } },
                                       { { 3, 0 }, { 3, 8 }, { 3, 16 }, { 3, 24 } },
                                       { { 4, 0 }, { 5, 8 }, { 4, 16 }, { 5, 24 } },
                                       { { 6, 0 }, { 6, 6 }, { 6, 12 }, { 7, 16 }, { 7, 22 }, { 7, 28 } },
                                       { { 8, 0 } },
                                       { { 0, 0 }, { 1, 16 } }
    };
    const auto& plan = separated ? split : whole;
    const int direction = ival (pDir);
    for (int p = 0; p < (int) plan.size(); ++p)
    {
        for (int i = 0; i < kSteps; ++i) bank.sampleSteps[p * kSteps + i] = 0;
        if (! bank.hasChords (p)) bank.length[p] = 2;      // patterns with chords keep their own length
        for (auto& s : plan[(size_t) p])
        {
            if (bank.samples[(size_t) s.pad].beats == 0) continue;
            const int cell = p * kSteps + (s.step / 16) * 16 + stepCell (direction, s.step % 16);
            bank.sampleSteps[cell].fetch_or (1 << s.pad);
        }
    }
    if (bank.chainLength == 0)
    {
        const int order[9] = { 0, 1, 2, 3, 4, 5, 6, 4, 7 };
        for (int i = 0; i < 9; ++i)
        {
            bank.chainPattern[i] = order[i];
            bank.chainRepeat[i] = 1;
        }
        bank.chainLength = 9;
    }
}

void ScrapCatProcessor::nextSample (int pad)
{
    const auto song = currentSong();
    if (song == nullptr) return;
    auto& current = bank.samples[(size_t) pad];
    const auto& row = song->candidates.row[current.beats > 0 ? current.part : song::mix];
    std::vector<song::Sample> options;
    for (auto& s : row)
        if (current.beats == 0 || (s.beats == 1) == (current.beats == 1)) options.push_back (s);
    if (options.empty()) return;
    size_t at = options.size() - 1;
    for (size_t i = 0; i < options.size(); ++i)
        if (options[i].beat == current.beat && options[i].part == current.part) at = i;
    bank.pushUndo();
    const auto label = current.label;
    current = options[(at + 1) % options.size()];
    current.label = label;
    rebuildClips();
}

// Reading the clips from disk happens on a background thread; only the newest request is delivered.
void ScrapCatProcessor::rebuildClips()
{
    const int generation = ++clipGeneration;
    auto s = currentSong();
    auto samples = bank.samples;
    clipBuilder.addJob (
        [this, generation, s, samples]
        {
            auto fresh = std::make_unique<smp::Bank>();
            for (size_t i = 0; i < kPads; ++i)
            {
                if (clipGeneration != generation) return;
                if (s != nullptr && samples[i].beats > 0) fresh->clip[i] = s->makeClip (samples[i]);
            }
            if (clipGeneration == generation) player.setBank (std::move (fresh));
        });
}

int ScrapCatProcessor::keyShift() const
{
    const int packed = songKey;
    if (! on (pKeyMatch) || packed < 0) return 0;
    const bool minor = scaleIsMinor (ival (pScale)), songMinor = packed >= 12;
    int root = packed % 12;
    if (songMinor != minor) root += minor ? 9 : 3;      // compare like with like: use the relative key
    return (((ival (pKey) - root + 6) % 12) + 12) % 12 - 6;
}

// ------------------------------------------------------------------ audio: notes
void ScrapCatProcessor::prepareToPlay (double rate, int)
{
    sampleRate = rate;
    synth.prepare (rate);
    rack.prepare (rate);
    player.prepare (rate);
    for (auto& s : slots) s = {};
    zeromem (noteRefs, sizeof noteRefs);
    std::fill (std::begin (heldLead), std::end (heldLead), -1);
    curStep = -1;
    arpNote = -1;
    arpIndex = -1;
    wasRunning = false;
    rackPattern = -1;
    masterSmooth = masterGain (val (pMaster));
    limiter.prepare (rate);
    midiOut.ensureSize (4096);
}

void ScrapCatProcessor::noteOn (int n, float velocity, bool bass, int pos)
{
    if (n < 0 || n > 127) return;
    const bool alreadySounding = noteRefs[bass][n] > 0;
    ++noteRefs[bass][n];
    if (alreadySounding) return;
    midiOut.addEvent (MidiMessage::noteOn (bass ? 2 : 1, n, velocity), pos);
    synth.noteOn (n, velocity, bass);
}

void ScrapCatProcessor::noteOff (int n, bool bass, int pos)
{
    if (n < 0 || n > 127 || noteRefs[bass][n] == 0) return;
    --noteRefs[bass][n];
    if (noteRefs[bass][n] > 0) return;      // another pad still holds it
    midiOut.addEvent (MidiMessage::noteOff (bass ? 2 : 1, n), pos);
    synth.noteOff (n, bass);
}

void ScrapCatProcessor::allOff (int pos)
{
    for (int b = 0; b < 2; ++b)
        for (int n = 0; n < 128; ++n)
            if (noteRefs[b][n] > 0)
            {
                noteRefs[b][n] = 1;
                noteOff (n, b == 1, pos);
            }
    for (auto& s : slots) s = {};
    std::fill (std::begin (heldLead), std::end (heldLead), -1);
    for (auto& d : padDown) d = false;
    arpNote = -1;
    fxHeld = 0;
    player.stopAll();
}

void ScrapCatProcessor::setSlotDirect (Slot& s, bool direct, int pos)
{
    if (s.direct == direct) return;
    s.direct = direct;
    for (int i = 0; i < s.size; ++i)
    {
        if (direct)
            noteOn (s.notes[i], s.velocity, false, pos);
        else
            noteOff (s.notes[i], false, pos);
    }
}

void ScrapCatProcessor::slotOn (int index, Chord c, float velocity, int pos)
{
    slotOff (index, pos);
    auto& s = slots[index];
    const int key = ival (pKey);
    s.on = true;
    s.size = kTypes[c.type].size;
    s.velocity = velocity;
    for (int i = 0; i < s.size; ++i) s.notes[i] = c.note (i, key);
    s.bass = c.rootNote (key) - 12;
    noteOn (s.bass, velocity, true, pos);
    setSlotDirect (s, ! on (pArpOn), pos);
    shown = c.pack();
    ++hits;
    hitPad = index < kPads ? index : -1;
    if (index < kPads) ++xp;
}

void ScrapCatProcessor::slotOff (int index, int pos)
{
    auto& s = slots[index];
    if (! s.on) return;
    setSlotDirect (s, false, pos);
    noteOff (s.bass, true, pos);
    s.on = false;
    s.size = 0;
}

int ScrapCatProcessor::recordingCell() const
{
    const auto step = (int64_t) std::floor (ppq * 4.0 + 0.5);
    const auto at = bank.locate (step, liveChain, livePattern, patternStart);
    return at.pattern * kSteps + (at.index / 16) * 16 + stepCell (ival (pDir), at.index % 16);
}

void ScrapCatProcessor::pushPad (int p, bool down, float velocity, int pos)
{
    padDown[p] = down;
    if (down)
    {
        selPad = p;
        slotOn (p, bank.padChord (p), velocity, pos);
        if (rec && isRunning)
        {
            const int cell = recordingCell();
            bank.steps[cell] = p;
            bank.lens[cell] = 4;
            recordStart[p] = (int) std::floor (ppq * 4.0 + 0.5);
            recordCell[p] = cell;
        }
        return;
    }
    slotOff (p, pos);
    if (recordCell[p] >= 0) bank.lens[recordCell[p]] = jlimit (1, 16, (int) std::floor (ppq * 4.0 + 0.5) - recordStart[p]);
    recordStart[p] = recordCell[p] = -1;
}

void ScrapCatProcessor::pushSample (int p, bool down, float velocity)
{
    if (! down) return;
    selSample = p;
    if (bank.sampleLoop[p])
        player.launch (p, velocity);
    else
        player.trigger (p, velocity, false);
    if (rec && isRunning) bank.sampleSteps[recordingCell()].fetch_or (1 << p);
}

// ------------------------------------------------------------------ audio: MIDI
void ScrapCatProcessor::handleMidi (const MidiMessage& m, int pos)
{
    if (m.isNoteOn() || m.isController()) ++midiCount;
    if (m.isController())
        handleCc (m.getControllerNumber(), m.getControllerValue(), pos);
    else if (m.isAllNotesOff() || m.isAllSoundOff())
        allOff (pos);
    else if (m.isNoteOnOrOff())
        handleNote (m.getNoteNumber(), m.isNoteOn(), m.getFloatVelocity(), pos);
}

void ScrapCatProcessor::handleCc (int cc, int v, int pos)
{
    if (cc >= 120)
    {
        if (cc == 120 || cc == 123) allOff (pos);
        return;
    }
    midi.lastCc = cc;
    if (midi.learnCc (cc)) return;
    const int t = midi.cc[cc];
    if (t < 0) return;
    // Arturia relative encoders send 64 +/- n; used for pad select and the MiniLab's shift-turn key change
    if (t == tEncPad)
        encoder += v > 64 ? 1 : v < 64 ? -1 : 0;
    else if (t == pKey && cc == 112)
    {
        if (v != 64) pending[pKey] = (float) ((ival (pKey) + (v > 64 ? 1 : 11)) % 12) / 11.0f;
    }
    else if (isContinuous (t))
    {
        const bool isToggle = t < kNumParams && dynamic_cast<AudioParameterBool*> (par[t]) != nullptr;
        if (! isToggle)
            pending[t] = (float) v / 127.0f;
        else if (v >= 64)
            pending[t] = on (t) ? 0.0f : 1.0f;
    }
    else if (isHeld (t))
        controlPressed (t, v >= 64, 0.8f, pos);
    else if (v >= 64)
        ++actions[t];
}

void ScrapCatProcessor::controlPressed (int t, bool down, float velocity, int pos)
{
    if (isChordPad (t))
    {
        const int p = t - tPad0;
        if (down != padDown[p].load()) pushPad (p, down, velocity, pos);
    }
    else if (isSamplePad (t))
        pushSample (t - tSample0, down, velocity);
    else if (isFxTrigger (t))
        holdFx (t - tFxTrigger0, down);
}

void ScrapCatProcessor::handleNote (int n, bool down, float velocity, int pos)
{
    if (down && midi.learnNote (n)) return;
    if (! down && heldLead[n] >= 0)
    {
        noteOff (heldLead[n], false, pos);
        heldLead[n] = -1;
        return;
    }
    int t = midi.note[n];
    if (t < 0 && n >= 36 && n < 52 && on (pKeyPads)) t = (ival (pPadTarget) == 1 ? (int) tSample0 : (int) tPad0) + n - 36;
    if (t >= 0 && isHeld (t))
    {
        controlPressed (t, down, velocity, pos);
        return;
    }
    if (t >= 0)
    {
        if (! down) return;
        if (t == tEncPad)
            ++encoder;
        else if (t < kNumParams && par[t] != nullptr && par[t]->isDiscrete())      // notes step through switches and lists
        {
            const float next = par[t]->getValue() + 1.0f / (float) (par[t]->getNumSteps() - 1);
            pending[t] = next > 1.001f ? 0.0f : next;
        }
        else if (isContinuous (t))
            pending[t] = velocity;
        else
            ++actions[t];
        return;
    }
    if (! down) return;
    int locked = n;      // the lead is locked to the scale
    while (! noteInScale (ival (pScale), locked - ival (pKey) + 120) && locked > n - 6) --locked;
    if (heldLead[n] >= 0) noteOff (heldLead[n], false, pos);
    heldLead[n] = locked;
    noteOn (locked, velocity, false, pos);
    ++hits;
    hitPad = -1;
}

// ------------------------------------------------------------------ audio: sequencer and arpeggiator
void ScrapCatProcessor::tickSequencer (int pos)
{
    const int wanted = pattern();
    if (! isRunning)
    {
        if (wasRunning)
        {
            slotOff (kSeqSlot, pos);
            curStep = -1;
            playCell = -1;
        }
        wasRunning = false;
        livePattern = wanted;
        liveChain = chainActive();
        patternStart = 0;
        playPattern = wanted;
        playBlock = -1;
        return;
    }
    if (! wasRunning)
    {
        curStep = std::numeric_limits<int64_t>::min();
        wasRunning = true;
    }
    const double position = ppq * 4.0 + 1.0e-6;
    auto step = (int64_t) std::floor (position);
    if ((step & 1) && position - (double) step < val (pSwing) * 0.6) --step;
    if (step == curStep) return;

    const bool jumped = step != curStep + 1, barLine = (step % 16) == 0;
    if (jumped || step >= sequencerOff) slotOff (kSeqSlot, pos);
    curStep = step;
    if (jumped)      // start from the song position
    {
        livePattern = wanted;
        liveChain = chainActive();
        patternStart = 0;
    }
    else if (barLine)      // changes wait for the next bar line
    {
        const bool chain = chainActive();
        const bool leftChain = liveChain && ! chain;
        liveChain = chain;
        if (leftChain || (! chain && wanted != livePattern)) patternStart = step;
        livePattern = wanted;
    }
    if (liveChain && bank.chainLength == 0)      // the chain was emptied while it played
    {
        liveChain = false;
        livePattern = wanted;
        patternStart = step - ((step % 16) + 16) % 16;
    }
    const auto at = bank.locate (step, liveChain, livePattern, patternStart);
    const int cell = at.pattern * kSteps + (at.index / 16) * 16 + stepCell (ival (pDir), at.index % 16);
    playCell = cell;
    playPattern = at.pattern;
    playBlock = at.block;

    const int pad = bank.steps[cell];
    if (pad >= 0 && pad < kPads && ! (rec && padDown[pad]))      // don't double a pad that is being recorded right now
    {
        slotOn (kSeqSlot, bank.padChord (pad), 0.8f, pos);
        sequencerOff = step + jmax (1, bank.lens[cell].load());
    }
    if (const int mask = bank.sampleSteps[cell])
        for (int i = 0; i < kPads; ++i)
            if (mask >> i & 1) player.trigger (i, 0.85f, false);
}

void ScrapCatProcessor::tickArp (int pos)
{
    const bool active = on (pArpOn);
    if (active != wasArp)
    {
        for (auto& s : slots)
            if (s.on) setSlotDirect (s, ! active, pos);
        if (! active && arpNote >= 0)
        {
            noteOff (arpNote, false, pos);
            arpNote = -1;
        }
        wasArp = active;
        arpWasEmpty = true;
    }
    if (! active) return;

    int pool[128], n = 0;
    for (auto& s : slots)
        if (s.on)
            for (int i = 0; i < s.size && n < 60; ++i) pool[n++] = s.notes[i];
    if (n == 0)
    {
        if (arpNote >= 0) noteOff (arpNote, false, pos);
        arpNote = -1;
        arpWasEmpty = true;
        return;
    }
    std::sort (pool, pool + n);
    n = (int) (std::unique (pool, pool + n) - pool);
    if (arpWasEmpty)
    {
        arpWasEmpty = false;
        arpCount = 0;
        arpIndex = -1;
        if (! isRunning) freePpq = 0;
    }
    const double x = (isRunning ? ppq : freePpq) * kArpRates[jmin (5, (int) (val (pArpX) * 6))] + 1.0e-6;
    const auto index = (int64_t) std::floor (x);
    if (index == arpIndex)
    {
        if (arpNote >= 0 && x - (double) index > 0.6)
        {
            noteOff (arpNote, false, pos);
            arpNote = -1;
        }
        return;
    }
    arpIndex = index;
    if (arpNote >= 0) noteOff (arpNote, false, pos);
    const float y = val (pArpY) * 4.0f;
    const int shape = jmin (3, (int) y);
    if (y - (float) shape > 0.5f)      // upper half of each zone adds an octave
    {
        const int base = n;
        for (int i = 0; i < base; ++i) pool[n++] = pool[i] + 12;
    }
    int k = 0;
    if (shape == 0)
        k = arpCount % n;
    else if (shape == 1)
        k = n - 1 - arpCount % n;
    else if (shape == 2)
    {
        const int length = jmax (1, 2 * n - 2);
        k = arpCount % length;
        if (k >= n) k = length - k;
    }
    else
        k = arpRandom.nextInt (n);
    ++arpCount;
    arpNote = pool[k];
    noteOn (arpNote, 0.8f, false, pos);
}

// ------------------------------------------------------------------ audio: rendering
SynthSettings ScrapCatProcessor::synthSettings() const
{
    SynthSettings s;
    s.sound = jlimit (0, kSounds - 1, ival (pSound));
    s.cutoff = val (pCutoff);
    s.resonance = val (pRes);
    s.attack = val (pAttack);
    s.release = val (pRelease);
    s.color = val (pColor);
    s.bass = val (pBass);
    s.volume = val (pVolume);
    s.synthOn = on (pSynthOn);
    s.delayOn = on (pDlyOn);
    s.delayTime = val (pDlyX);
    s.delayAmount = val (pDlyY);
    s.duckOn = on (pDckOn);
    s.duckLength = val (pDckX);
    s.duckDepth = val (pDckY);
    return s;
}

void ScrapCatProcessor::renderChunk (float* left, float* right, int n)
{
    const double beat = isRunning ? ppq : freePpq;
    synth.render (left, right, n, synthSettings(), beat, bpm);

    std::array<smp::PadSettings, kPads> pads;
    for (int i = 0; i < kPads; ++i) pads[(size_t) i] = { bank.sampleGain[i], bank.sampleSemitones[i], bank.sampleLoop[i] };
    player.process (left, right, n, { ppq, bpm, isRunning }, pads, sampleShift, val (pUnfold), val (pSampleLevel) * 1.3333f);

    const int wanted = on (pFxShared) ? 0 : playPattern.load();
    if (wanted != rackPattern)
    {
        rackPattern = wanted;
        rackState = bank.rackState (wanted);
    }
    fx::Clock clock;
    clock.ppq = beat;
    clock.bpm = bpm;
    clock.running = isRunning;
    clock.step = isRunning ? (int) (((int64_t) std::floor (ppq * 4.0 + 1.0e-6) % 16 + 16) % 16) : -1;
    rack.process (left, right, n, rackState, val (pFxCore), on (pFxOn), fxHeld, clock);

    const float target = masterGain (val (pMaster));
    float peak[2] {};
    for (int i = 0; i < n; ++i)
    {
        masterSmooth += 0.002f * (target - masterSmooth);
        left[i] *= masterSmooth;
        right[i] *= masterSmooth;
        limiter.process (left[i], right[i]);
        left[i] = safety (left[i]);
        right[i] = safety (right[i]);
        peak[0] = jmax (peak[0], std::abs (left[i]));
        peak[1] = jmax (peak[1], std::abs (right[i]));
    }
    for (int c = 0; c < 2; ++c) outLevel[c] = jmax (peak[c], outLevel[c].load() * 0.9985f);
}

void ScrapCatProcessor::refreshNoteBits()
{
    uint64_t bits[2] {};
    for (auto& refs : noteRefs)
        for (int n = 0; n < 128; ++n)
            if (refs[n] > 0) bits[n / 64] |= (uint64_t) 1 << (n % 64);
    noteBits[0] = bits[0];
    noteBits[1] = bits[1];
}

void ScrapCatProcessor::drainEvents()
{
    const auto scope = fifo.read (fifo.getNumReady());
    const auto apply = [this] (int start, int count)
    {
        for (int i = start; i < start + count; ++i)
        {
            const auto& e = events[i];
            switch (e.kind)
            {
                case Event::pad: pushPad (e.index, e.down, 0.85f, 0); break;
                case Event::sample: pushSample (e.index, e.down, 0.85f); break;
                case Event::previewOn: slotOn (kPreviewSlot, Chord::unpack (e.chord), 0.8f, 0); break;
                case Event::previewOff: slotOff (kPreviewSlot, 0); break;
            }
        }
    };
    apply (scope.startIndex1, scope.blockSize1);
    apply (scope.startIndex2, scope.blockSize2);
}

void ScrapCatProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midiBuffer)
{
    lbInbox.take (midiBuffer);
    const ScopedNoDenormals noDenormals;
    buffer.clear();
    midiOut.clear();
    const int total = buffer.getNumSamples();
    if (total == 0 || buffer.getNumChannels() < 2) return;

    bool hostPlaying = false;
    double hostPpq = 0;
    if (auto* head = getPlayHead())
        if (const auto p = head->getPosition())
        {
            if (const auto b = p->getBpm()) bpm = jlimit (20.0, 400.0, *b);
            if (const auto q = p->getPpqPosition())
            {
                hostPlaying = p->getIsPlaying();
                hostPpq = *q;
            }
        }
    bpmShown = bpm;
    const bool follow = hostPlaying && (on (pSync) || run);
    const bool nowRunning = follow || run;
    if (follow)
        ppq = hostPpq;
    else if (nowRunning && ! isRunning)
        ppq = 0;
    isRunning = nowRunning;
    running = nowRunning;
    rackPattern = -1;      // picks up edits made since the last block
    sampleShift = keyShift();
    drainEvents();

    constexpr int chunk = 32;
    const double beatsPerSample = bpm / 60.0 / sampleRate;
    auto event = midiBuffer.cbegin();
    for (int pos = 0; pos < total;)
    {
        while (event != midiBuffer.cend() && (*event).samplePosition <= pos)
        {
            handleMidi ((*event).getMessage(), pos);
            ++event;
        }
        int end = jmin (total, pos + chunk);
        if (event != midiBuffer.cend()) end = jmin (end, (*event).samplePosition);
        tickSequencer (pos);
        tickArp (pos);
        renderChunk (buffer.getWritePointer (0) + pos, buffer.getWritePointer (1) + pos, end - pos);
        ppq += beatsPerSample * (end - pos);
        freePpq += beatsPerSample * (end - pos);
        pos = end;
    }
    for (; event != midiBuffer.cend(); ++event) handleMidi ((*event).getMessage(), total - 1);
    refreshNoteBits();
    midiBuffer.swapWith (midiOut);
}

// ------------------------------------------------------------------ state and MIDI export
void ScrapCatProcessor::getStateInformation (MemoryBlock& out)
{
    auto v = apvts.copyState();
    bank.save (v);
    v.setProperty ("cc", midi.ccText(), nullptr);
    v.setProperty ("notes", midi.noteText(), nullptr);
    v.setProperty ("mapVer", MidiMap::kVersion, nullptr);
    v.setProperty ("xp", xp.load(), nullptr);
    v.setProperty ("songFolder", songFolder, nullptr);
    v.setProperty ("rig", currentRig.load(), nullptr);
    if (const auto xml = v.createXml()) copyXmlToBinary (*xml, out);
}

void ScrapCatProcessor::setStateInformation (const void* data, int size)
{
    // a damaged state can hold broken UTF-8, which JUCE's parser would read past the end of
    constexpr int header = 8;
    if (data == nullptr || size <= header || ! CharPointer_UTF8::isValidString (static_cast<const char*> (data) + header, size - header)) return;
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    const auto v = ValueTree::fromXml (*xml);
    if (! v.isValid() || ! v.hasType (apvts.state.getType())) return;
    apvts.replaceState (v);
    lastPages = ival (pPages);
    bank.load (v, lastPages + 1);
    if (v.hasProperty ("cc")) midi.fromText (v["cc"].toString(), v["notes"].toString(), v.getProperty ("mapVer", 1));
    xp = v.getProperty ("xp", 0);
    currentRig = jlimit (0, fx::kNumRigs - 1, (int) v.getProperty ("rig", 0));

    songFolder = v["songFolder"].toString();
    setSong (nullptr);
    dealWhenLoaded = false;
    rebuildClips();
    if (songFolder.isNotEmpty()) library.reopen (File (songFolder));
}

File ScrapCatProcessor::writeMidiFile() const
{
    constexpr int ticksPerStep = 240;
    std::vector<int> cells;      // the whole chain when it is on, otherwise the selected pattern
    const auto addPattern = [&] (int p)
    {
        for (int i = 0; i < bank.length[p] * 16; ++i) cells.push_back (p * kSteps + (i / 16) * 16 + stepCell (ival (pDir), i % 16));
    };
    if (chainActive())
    {
        for (int k = 0; k < bank.chainLength; ++k)
            for (int r = 0; r < bank.chainRepeat[k]; ++r) addPattern (bank.chainPattern[k]);
    }
    else
        addPattern (pattern());

    MidiMessageSequence sequence;
    const int total = (int) cells.size(), key = ival (pKey);
    const auto tick = [&] (int step) { return (double) step * ticksPerStep + ((step & 1) ? val (pSwing) * 0.6 * ticksPerStep : 0.0); };
    for (int i = 0; i < total; ++i)
    {
        const int cell = cells[(size_t) i], pad = bank.steps[cell];
        if (pad < 0) continue;
        int end = jmin (total, i + jmax (1, bank.lens[cell].load()));
        for (int j = i + 1; j < end; ++j)
            if (bank.steps[cells[(size_t) j]] >= 0) end = j;
        const auto chord = bank.padChord (pad);
        for (int k = 0; k < kTypes[chord.type].size; ++k)
        {
            sequence.addEvent (MidiMessage::noteOn (1, chord.note (k, key), 0.8f).withTimeStamp (tick (i)));
            sequence.addEvent (MidiMessage::noteOff (1, chord.note (k, key)).withTimeStamp (tick (end) - 2));
        }
    }
    sequence.sort();
    sequence.updateMatchedPairs();
    MidiFile file;
    file.setTicksPerQuarterNote (960);
    file.addTrack (sequence);
    const auto target = File::getSpecialLocation (File::tempDirectory).getChildFile ("SCRAPCAT chords.mid");
    target.deleteFile();
    FileOutputStream stream (target);
    if (stream.openedOk()) file.writeTo (stream);
    return target;
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ScrapCatProcessor();
}
