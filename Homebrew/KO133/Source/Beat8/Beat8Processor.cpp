#include "LoopbladeSkin.h"
#include "Beat8Processor.h"
#include "Beat8Editor.h"

using namespace b8;

namespace
{
constexpr double kTwoPi = 6.283185307179586;
inline float noise (juce::Random& r) { return r.nextFloat() * 2.0f - 1.0f; }
inline float sq (double ph) { return (ph - std::floor (ph)) < 0.5 ? 1.0f : -1.0f; }
inline double mtof (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }
const char* kTrackIds[kTracks] = { "bd", "sd", "tom", "clap", "ch", "oh", "bass", "acc" };
}

bool Pattern::isEmpty() const
{
    for (auto& t : s) for (auto& st : t) if (st.on) return false;
    return true;
}

//==============================================================================
// Drum voices: 808 / 909 / 606 flavoured analog-style synthesis
void DrumVoice::start (int trk, int mdl, float a, float tn, float dc, double rate)
{
    active = true; track = trk; model = mdl; amp = a; tune = tn; decay = dc; sr = rate;
    t = 0; ph = 0; ph2 = 0.25; hp = lp = 0; choke = 1;
    f1.reset(); f2.reset();
}

float DrumVoice::render() noexcept
{
    const double ts = t / sr;
    t += 1.0;
    float s = 0;
    const float tn = 0.5f + tune;           // 0.5 .. 1.5
    switch (track)
    {
        case tBD:
        {
            const double base = (model == m808 ? 48.0 : model == m909 ? 52.0 : 64.0) * tn;
            const double sweep = model == m909 ? 3.5 : model == m808 ? 1.2 : 1.6;
            const double sweepT = model == m909 ? 0.018 : 0.03;
            ph += base * (1.0 + sweep * std::exp (-ts / sweepT)) / sr;
            const double dec = (model == m808 ? 0.12 : model == m909 ? 0.08 : 0.06) + decay * decay * (model == m808 ? 1.6 : 0.6);
            s = (float) std::sin (kTwoPi * ph) * (float) std::exp (-ts / dec);
            if (model == m909) s += noise (rnd) * (float) std::exp (-ts / 0.003) * 0.35f;
            if (model == m606) s += (float) std::sin (kTwoPi * ph * 2.0) * 0.15f * (float) std::exp (-ts / 0.02);
            s = std::tanh (s * (model == m909 ? 2.2f : 1.4f));
            if (ts > dec * 7) active = false;
            break;
        }
        case tSD:
        {
            const double f0 = (model == m808 ? 180.0 : model == m909 ? 200.0 : 240.0) * tn;
            ph += f0 / sr; ph2 += f0 * 1.62 / sr;
            const float tone = (float) (std::sin (kTwoPi * ph) * 0.7 + std::sin (kTwoPi * ph2) * 0.35) * (float) std::exp (-ts / (model == m808 ? 0.06 : 0.04));
            float lpo, bpo, hpo;
            f1.process (noise (rnd), p12::svfG (model == m606 ? 6500.0f : 4500.0f, sr), 1.0f, lpo, bpo, hpo);
            const double nd = 0.05 + decay * decay * 0.5;
            const float nz = (model == m909 ? hpo : bpo * 1.6f) * (float) std::exp (-ts / nd);
            s = tone * (model == m909 ? 0.55f : 0.8f) + nz * (model == m808 ? 0.6f : 0.9f);
            if (ts > nd * 7 && ts > 0.3) active = false;
            break;
        }
        case tTOM:
        {
            const double f0 = (model == m808 ? 95.0 : model == m909 ? 120.0 : 150.0) * tn;
            ph += f0 * (1.0 + 0.45 * std::exp (-ts / 0.05)) / sr;
            const double dec = 0.18 + decay * 0.5;
            s = (float) std::sin (kTwoPi * ph) * (float) std::exp (-ts / dec);
            if (model == m909) s += noise (rnd) * (float) std::exp (-ts / 0.01) * 0.15f;
            if (ts > dec * 7) active = false;
            break;
        }
        case tCLAP:
        {
            float env = 0;
            for (int k = 0; k < 4; ++k) { const double tk = ts - k * 0.0105; if (tk >= 0) env = juce::jmax (env, (float) std::exp (-tk / 0.0045)); }
            if (ts > 0.032) env = juce::jmax (env, (float) std::exp (-(ts - 0.032) / (0.08 + decay * 0.25)) * 0.7f);
            float lpo, bpo, hpo;
            f1.process (noise (rnd), p12::svfG ((model == m909 ? 1400.0f : 1100.0f) * tn, sr), 1.4f, lpo, bpo, hpo);
            s = bpo * env * 2.2f;
            if (ts > 1.2) active = false;
            break;
        }
        default: // hats
        {
            static const double fr[6] = { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
            float src;
            if (model == m808)
            {
                src = 0; for (double f : fr) src += sq (ts * f * tn * 1.0);
                src = src / 6.0f * 0.7f + noise (rnd) * 0.25f;
            }
            else if (model == m909) src = noise (rnd) * 0.8f + sq (ts * 3100.0 * tn) * 0.1f;
            else src = noise (rnd);
            float lpo, bpo, hpo;
            f1.process (src, p12::svfG ((model == m606 ? 9000.0f : 7500.0f) * tn, sr), 1.2f, lpo, bpo, hpo);
            f2.process (hpo, p12::svfG (6000.0f, sr), 1.4f, lpo, bpo, hpo);
            const double dec = track == tCH ? 0.015 + decay * 0.12 : 0.12 + decay * 0.9;
            s = hpo * (float) std::exp (-ts / dec) * 1.4f * choke;
            if (ts > dec * 8) active = false;
            break;
        }
    }
    return s * amp;
}

//==============================================================================
// 303-style bass: saw/square into a resonant 4-pole low-pass, filter env, accent, slide
void BassVoice::noteOn (int note, bool accent, bool slideIn)
{
    target = (float) mtof (note);
    if (! slideIn || ! gate) { freq = target; envF = 1.0f; }
    glide = slideIn && gate ? 0.9985f : 0.0f;
    gate = true;
    envA = juce::jmax (envA, 0.001f);
    accentEnv = accent ? 1.0f : 0.0f;
    if (accent) envF = 1.0f;
}

float BassVoice::render (float cutoff, float reso, float envMod, float decay, float accentAmt) noexcept
{
    if (! gate && envA < 0.0005f) { y[0] = y[1] = y[2] = y[3] = 0; return 0.0f; }
    if (glide > 0) freq = target + (freq - target) * glide; else freq = target;
    ph += freq / sr;
    if (ph >= 1.0) ph -= 1.0;
    float osc = square ? (ph < 0.5 ? 0.8f : -0.8f) : (float) (2.0 * ph - 1.0);

    // envelopes
    const float decSec = 0.08f + decay * decay * (accentEnv > 0 ? 0.6f : 2.2f);
    envF *= (float) std::exp (-1.0 / (decSec * sr));
    accentEnv *= (float) std::exp (-1.0 / (0.12 * sr));
    envA += gate ? (1.0f - envA) * 0.02f : -envA * 0.008f;

    // cutoff in Hz
    const float env = envF * (envMod + accentEnv * accentAmt * 0.6f);
    float fc = 40.0f * std::pow (2.0f, cutoff * 7.5f + env * 5.0f);
    fc = juce::jlimit (20.0f, (float) (sr * 0.42), fc);
    const float g = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * fc / (float) sr);
    const float k = reso * 4.2f;
    const float in = std::tanh (osc - k * y[3]);
    y[0] += g * (in - y[0]);
    y[1] += g * (y[0] - y[1]);
    y[2] += g * (y[1] - y[2]);
    y[3] += g * (y[2] - y[3]);
    return std::tanh (y[3] * (1.4f + reso)) * envA * (1.0f + accentEnv * accentAmt * 0.8f);
}


// The song's key, from Loopblade or by hand: Off plays as written. Notes move to the nearest step of the scale below.
namespace lbkey
{
inline int snap (int note, int root, bool major)
{
    static const int minorSteps[12] = { 0, 0, 2, 3, 3, 5, 5, 7, 8, 8, 10, 10 };
    static const int majorSteps[12] = { 0, 0, 2, 2, 4, 5, 5, 7, 7, 9, 9, 11 };
    const int rel = note - root;
    const int o = (int) std::floor (rel / 12.0), d = rel - o * 12;
    return juce::jlimit (0, 127, root + o * 12 + (major ? majorSteps : minorSteps)[d]);
}
inline juce::StringArray keyNames() { return { "Off", "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" }; }
}juce::File Beat8Processor::exportMidi (int pat)
{
    using namespace b8;
    Pattern P;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        P = patterns[(size_t) juce::jlimit (0, kPatterns - 1, pat)];
    }
    constexpr double step = 240.0;      // 960 a beat
    static const int gm[kDrums] = { 36, 38, 45, 39, 42, 46 };      // kick, snare, tom, clap, closed and open hihat
    juce::MidiMessageSequence drums, bass;
    drums.addEvent (juce::MidiMessage::textMetaEvent (3, "BEAT-8 drums"), 0);
    bass.addEvent (juce::MidiMessage::textMetaEvent (3, "BEAT-8 bass"), 0);
    const int last = juce::jlimit (1, kSteps, P.last);
    for (int i = 0; i < last; ++i)
    {
        const bool accent = P.s[tACC][i].on;
        for (int t = 0; t < kDrums; ++t)
        {
            const auto& s = P.s[t][i];
            if (! s.on) continue;
            const auto v = (juce::uint8) juce::jlimit (1, 127, accent ? 127 : (int) s.vel);
            drums.addEvent (juce::MidiMessage::noteOn (10, gm[t], v), i * step);
            drums.addEvent (juce::MidiMessage::noteOff (10, gm[t]), i * step + step * 0.5);
        }
        const auto& b = P.s[tBASS][i];
        if (! b.on) continue;
        int j = i;
        while (P.s[tBASS][j].slide && j + 1 < last && P.s[tBASS][j + 1].on) ++j;      // a slide holds into the next note
        const int note = inKey (b.note + juce::roundToInt ((param ("bassPitch") - 0.5f) * 24.0f));
        bass.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) (b.acc ? 120 : 90)), i * step);
        bass.addEvent (juce::MidiMessage::noteOff (1, note), j > i ? j * step + 30.0 : i * step + step * 0.5);
    }
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (960);
    juce::MidiMessageSequence head;
    head.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / juce::jlimit (40.0f, 300.0f, param ("bpm")))), 0);
    head.addEvent (juce::MidiMessage::endOfTrack(), last * step);
    mf.addTrack (head);
    for (auto* s : { &drums, &bass })
        if (s->getNumEvents() > 1)
        {
            s->addEvent (juce::MidiMessage::endOfTrack(), last * step);
            s->sort();
            s->updateMatchedPairs();
            mf.addTrack (*s);
        }
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("BEAT-8");
    dir.createDirectory();
    auto f = dir.getChildFile ("BEAT-8 pattern " + juce::String (pat + 1) + ".mid");
    f.deleteFile();
    juce::FileOutputStream os (f);
    if (! os.openedOk() || ! mf.writeTo (os)) return {};
    return f;
}

int Beat8Processor::inKey (int note) const
{
    const int k = (int) param ("key");
    return k <= 0 ? juce::jlimit (0, 127, note) : lbkey::snap (note, k - 1, (int) param ("scale") == 1);
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout Beat8Processor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto f = [&l] (const char* id, const char* name, float def) { l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, 0.0f, 1.0f, def)); };
    f ("bdLevel", "BD Level", 0.8f); f ("bdTune", "BD Tune", 0.5f); f ("bdDecay", "BD Decay", 0.5f);
    f ("sdLevel", "SD Level", 0.7f); f ("sdTune", "SD Tune", 0.5f); f ("sdDecay", "SD Decay", 0.4f);
    f ("tomLevel", "Tom/Clap Level", 0.7f); f ("tomTune", "Tom Tune", 0.5f); f ("clapTune", "Clap Tune", 0.5f);
    f ("hhLevel", "Hihat Level", 0.6f); f ("hhDecay", "Hihat Decay", 0.4f);
    f ("bassLevel", "Bass Level", 0.7f); f ("bassPitch", "Bass Pitch", 0.5f); f ("bassDecay", "Bass Decay", 0.4f);
    f ("cutoff", "Cutoff", 0.35f); f ("reso", "Reso", 0.6f); f ("envMod", "Env Mod", 0.5f);
    f ("delay", "Delay", 0.0f); f ("reverb", "Reverb", 0.0f); f ("volume", "Volume", 0.75f);
    f ("rAccent", "Rhythm Accent", 0.5f); f ("bAccent", "Bass Accent", 0.6f);
    f ("shuffle", "Shuffle", 0.0f); f ("drive", "Overdrive", 0.0f); f ("sidechain", "Sidechain", 0.0f);
    f ("delayTime", "Delay Time", 0.4f); f ("reverbTime", "Reverb Time", 0.5f); f ("masterProb", "Master Probability", 0.0f);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "bpm", 1 }, "Internal BPM", 40.0f, 300.0f, 125.0f));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "bassWave", 1 }, "Bass Wave", StringArray { "Saw", "Square" }, 0));
    for (int t = 0; t < kDrums; ++t)
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { String ("kit_") + kTrackIds[t], 1 }, String ("Kit ") + String (kTrackIds[t]).toUpperCase(),
                                                       StringArray { "808", "909", "606" }, t == tCLAP || t == tSD ? 1 : 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Key", lbkey::keyNames(), 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "scale", 1 }, "Scale", StringArray { "Minor", "Major" }, 0));
    return l;
}

Beat8Processor::Beat8Processor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    for (auto& m : mute) m = false;
    for (auto& t : trig) t = 0;
    // starter pattern 1: four-on-the-floor + offbeat hats + acid line
    auto& p = patterns[0];
    for (int s = 0; s < 16; s += 4) p.s[tBD][s].on = true;
    p.s[tSD][4].on = p.s[tSD][12].on = true;
    for (int s = 2; s < 16; s += 4) p.s[tOH][s].on = true;
    for (int s = 0; s < 16; s += 2) p.s[tCH][s].on = (s % 4) != 2;
    const int notes[16] = { 36, 36, 48, 36, 39, 36, 46, 36, 36, 43, 36, 48, 41, 36, 39, 34 };
    for (int s = 0; s < 16; ++s) { p.s[tBASS][s].on = s % 3 != 2; p.s[tBASS][s].note = (juce::int8) notes[s]; p.s[tBASS][s].slide = s == 5 || s == 11; }
    p.s[tACC][0].on = p.s[tACC][8].on = true;
    uiEvents.reserve (128);
    events.reserve (512);
}

void Beat8Processor::prepareToPlay (double rate, int block)
{
    sr = rate;
    for (auto& v : voices) v.active = false;
    bass = {};
    bass.sr = sr;
    delayFx.prepare (sr, block);
    reverbFx.prepare (sr, block);
    sendBuf.setSize (2, juce::jmax (1, block));
    duckMul = (float) std::exp (std::log (0.001) / (0.25 * sr));
}

void Beat8Processor::setParam (const char* id, float plain)
{
    if (auto* p = apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (plain));
}

//==============================================================================
void Beat8Processor::uiHit (int track, float vel)
{
    const juce::SpinLock::ScopedLockType sl (uiLock);
    uiEvents.push_back ({ 0, 3, track, vel, 0 });
}

void Beat8Processor::uiBassNote (int note, bool on)
{
    const juce::SpinLock::ScopedLockType sl (uiLock);
    uiEvents.push_back ({ 0, on ? 4 : 5, note, 0.8f, 0 });
}

void Beat8Processor::toggleStep (int track, int step)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& st = patterns[(size_t) curPat.load()].s[track][step];
    st.on = ! st.on;
    if (st.on && track == tBASS && st.note < 12) st.note = 36;
}

void Beat8Processor::clearPattern (int track)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& p = patterns[(size_t) curPat.load()];
    for (int t = 0; t < kTracks; ++t)
        if (track < 0 || t == track)
            for (auto& st : p.s[t]) st = Step();
}

void Beat8Processor::copyPattern (int from, int to)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    patterns[(size_t) to] = patterns[(size_t) from];
}

void Beat8Processor::randomRhythm()
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& p = patterns[(size_t) curPat.load()];
    juce::Random r;
    auto chance = [&r] (float x) { return r.nextFloat() < x; };
    const int style = r.nextInt (3); // 0 house, 1 breakbeat, 2 trap/half-time
    for (int t = 0; t < kDrums; ++t) for (auto& st : p.s[t]) st = Step();
    for (auto& st : p.s[tACC]) st = Step();
    for (int s = 0; s < p.last; ++s)
    {
        const int b = s % 16;
        bool kick = style == 0 ? b % 4 == 0 : style == 1 ? (b == 0 || b == 10 || (b == 7 && chance (0.5f))) : (b == 0 || (b == 11 && chance (0.6f)));
        if (! kick && chance (style == 0 ? 0.05f : 0.12f)) kick = true;
        p.s[tBD][s].on = kick;
        p.s[tSD][s].on = style == 2 ? b == 8 : (b == 4 || b == 12);
        if (chance (0.07f)) { p.s[tSD][s].on = true; p.s[tSD][s].vel = 55; }
        p.s[tCLAP][s].on = p.s[tSD][s].on && chance (0.35f);
        p.s[tCH][s].on = style == 2 ? true : (b % 2 == 0) || chance (0.3f);
        if (style == 2 && chance (0.15f)) p.s[tCH][s].sub = (juce::uint8) (2 + r.nextInt (3));
        p.s[tCH][s].vel = (juce::uint8) (b % 4 == 0 ? 110 : 70 + r.nextInt (30));
        p.s[tOH][s].on = style == 0 ? b % 4 == 2 : chance (0.08f);
        if (p.s[tOH][s].on) p.s[tCH][s].on = false;
        p.s[tTOM][s].on = chance (0.06f);
        p.s[tACC][s].on = b % 4 == 0 && chance (0.5f);
        if (chance (0.15f)) p.s[tCH][s].prob = (juce::uint8) (50 + r.nextInt (40));
    }
}

void Beat8Processor::randomBass()
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& p = patterns[(size_t) curPat.load()];
    juce::Random r;
    static const int minorPent[] = { 0, 3, 5, 7, 10, 12, 15 }, majorPent[] = { 0, 2, 4, 7, 9, 12, 14 };
    const int k = (int) param ("key");
    const int root = k > 0 ? 36 + (k - 1 <= 6 ? k - 1 : k - 13) : 33 + r.nextInt (7);
    const int* pent = k > 0 && (int) param ("scale") == 1 ? majorPent : minorPent;
    for (int s = 0; s < p.last; ++s)
    {
        auto& st = p.s[tBASS][s];
        st = Step();
        st.on = r.nextFloat() < 0.72f || s % 4 == 0;
        st.note = (juce::int8) (root + pent[r.nextInt (7)] + (r.nextFloat() < 0.2f ? 12 : 0));
        st.slide = r.nextFloat() < 0.2f;
        st.acc = r.nextFloat() < 0.2f;
    }
}

//==============================================================================
void Beat8Processor::triggerDrum (int track, float vel, bool accent)
{
    if (mute[track].load()) return;
    static const char* lv[kDrums] = { "bdLevel", "sdLevel", "tomLevel", "tomLevel", "hhLevel", "hhLevel" };
    static const char* tn[kDrums] = { "bdTune", "sdTune", "tomTune", "clapTune", "hhDecay", "hhDecay" };
    const float level = param (lv[track]);
    float amp = level * level * 1.3f * vel * (accent ? 1.0f + param ("rAccent") * 0.9f : 1.0f);
    const float tune = track >= tCH ? 0.5f : param (tn[track]);
    const float dec = track == tBD ? param ("bdDecay") : track == tSD ? param ("sdDecay") : track >= tCH ? param ("hhDecay") : 0.4f;
    const int model = (int) param ((juce::String ("kit_") + kTrackIds[track]).toRawUTF8());
    if (track == tCH) voices[tOH].choke = 0.0f; // closed hat chokes open hat
    voices[track].start (track, model, amp, tune, dec, sr);
    if (track == tBD) duck = 1.0f;
    trig[track].fetch_add (1);
}

void Beat8Processor::recordHit (int track, float vel, int note, double absStep)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto& p = patterns[(size_t) curPat.load()];
    const int len = juce::jlimit (1, kSteps, p.last);
    const int s = ((int) std::llround (absStep) % len + len) % len;
    auto& st = p.s[track][s];
    st.on = true;
    st.vel = (juce::uint8) juce::jlimit (1, 127, (int) (vel * 127));
    if (track == tBASS) st.note = (juce::int8) note;
}

void Beat8Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    buffer.clear();
    if (sendBuf.getNumSamples() < n) sendBuf.setSize (2, n, false, false, true);
    sendBuf.clear();

    // transport (host always wins)
    bool hostPlaying = false; double hostPpq = 0, hostBpm = 0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            hostPlaying = pos->getIsPlaying();
            if (auto b = pos->getBpm()) hostBpm = *b;
            if (auto q = pos->getPpqPosition()) hostPpq = *q;
        }
    if (resetInternal.exchange (false)) internalPpq = 0;
    const double bpm = hostBpm > 0 ? hostBpm : (double) param ("bpm");
    bool playing = hostPlaying || internalPlay.load();
    const double ppqStart = hostPlaying ? hostPpq : internalPpq;
    const double pps = bpm / 60.0 / sr, ppqEnd = ppqStart + pps * n;
    if (! hostPlaying && playing) internalPpq = ppqEnd;
    if (hostPlaying) internalPpq = hostPpq;
    playingNow = playing;
    displayBpm = (float) bpm;
    const double sps = pps * 4.0; // steps per sample

    events.clear();
    {
        const juce::SpinLock::ScopedTryLockType tl (uiLock);
        if (tl.isLocked()) { for (auto& e : uiEvents) events.push_back (e); uiEvents.clear(); }
    }
    // MIDI in: drums on ch10 / notes 36-41 (MiniLab pads), bass on other channels
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (! m.isNoteOnOrOff()) continue;
        const int nn = m.getNoteNumber(), ch = m.getChannel();
        static const int drumMap[] = { 36, 38, 45, 39, 42, 46 }; // GM-ish
        int drum = -1;
        if (ch == 10)
        {
            if (nn >= 36 && nn <= 41) drum = nn - 36;
            for (int d = 0; d < kDrums; ++d) if (drumMap[d] == nn) drum = d;
        }
        if (drum >= 0) { if (m.isNoteOn()) events.push_back ({ meta.samplePosition, 3, drum, m.getFloatVelocity(), 0 }); }
        else events.push_back ({ meta.samplePosition, m.isNoteOn() ? 4 : 5, nn, m.getFloatVelocity(), 0 });
    }
    midi.clear();

    // sequencer
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        auto& P = patterns[(size_t) curPat.load()];
        const int last = juce::jlimit (1, kSteps, P.last);
        const float shuffle = param ("shuffle");
        const float master = param ("masterProb");
        if (playing)
        {
            const long long k0 = (long long) std::floor (ppqStart * 4.0) - 1, k1 = (long long) std::ceil (ppqEnd * 4.0);
            for (long long k = k0; k <= k1; ++k)
            {
                double t = k * 0.25;
                if (k & 1) t += shuffle * 0.25 * 0.66;
                if (t < ppqStart || t >= ppqEnd) continue;
                const int off = juce::jlimit (0, n - 1, (int) ((t - ppqStart) / pps));
                int s = (int) (((k % last) + last) % last);
                if (s == 0 && nextPat.load() >= 0) { curPat = nextPat.exchange (-1); }
                auto& Q = patterns[(size_t) curPat.load()];
                const int ls = loopStart.load();
                if (ls >= 0) s = ls + (int) (((k % loopLen.load()) + loopLen.load()) % loopLen.load());
                curStep = s;
                const bool acc = Q.s[tACC][s].on;
                const bool fill = fillNow.load() && (k % last) >= last - 4;
                for (int d = 0; d < kDrums; ++d)
                {
                    auto st = Q.s[d][s];
                    if (fill && (d == tSD || d == tTOM) && rng.nextFloat() < 0.5f) { st.on = true; st.sub = (juce::uint8) (1 + rng.nextInt (3)); }
                    if (! st.on) continue;
                    if (st.prob < 100 && rng.nextInt (100) >= juce::jmin (100, st.prob + (int) (master * (100 - st.prob)))) continue;
                    const int sub = juce::jlimit (1, 5, (int) st.sub);
                    if (sub == 5) // flam
                    {
                        events.push_back ({ off, 0, d, st.vel / 127.0f * 0.6f, acc });
                        events.push_back ({ juce::jmin (n - 1, off + (int) (0.012 * sr)), 0, d, st.vel / 127.0f, acc });
                    }
                    else
                        for (int j = 0; j < sub; ++j)
                            events.push_back ({ juce::jmin (n - 1, off + (int) (j * (1.0 / sub) / sps)), 0, d, st.vel / 127.0f, acc });
                }
                const auto& bs = Q.s[tBASS][(int) (((k % last) + last) % last)];
                if (bs.on)
                {
                    const auto& prev = Q.s[tBASS][(int) ((((k - 1) % last) + last) % last)];
                    events.push_back ({ off, 1, inKey (bs.note + juce::roundToInt ((param ("bassPitch") - 0.5f) * 24.0f)), bs.acc ? 1.0f : 0.0f, prev.on && prev.slide ? 1 : 0 });
                    if (! bs.slide) events.push_back ({ juce::jmin (n - 1, off + (int) (0.5 / sps)), 2, 0, 0, 0 });
                }
                else if (s == 0 || ! Q.s[tBASS][(int) ((((k - 1) % last) + last) % last)].slide)
                    events.push_back ({ off, 2, 0, 0, 0 });
                if ((k % last) == last - 1) fillNow = autoFill.load() && ((k / last) % 4 == 2);
            }
        }
        else curStep = -1;
    }
    std::stable_sort (events.begin(), events.end(), [] (const Ev& a, const Ev& b) { return a.off < b.off; });

    // render
    bass.square = (int) param ("bassWave") == 1;
    const float cutoff = param ("cutoff"), reso = param ("reso"), envMod = param ("envMod"), bdec = param ("bassDecay"), bAcc = param ("bAccent");
    const float bassLv = param ("bassLevel"), dSend = param ("delay"), rSend = param ("reverb"), sc = param ("sidechain");
    float* L = buffer.getWritePointer (0); float* R = buffer.getWritePointer (1);
    float* SL = sendBuf.getWritePointer (0); float* SR = sendBuf.getWritePointer (1);
    size_t ei = 0;
    const double absStep0 = ppqStart * 4.0;
    for (int i = 0; i < n; ++i)
    {
        while (ei < events.size() && events[ei].off <= i)
        {
            const auto e = events[ei++];
            switch (e.type)
            {
                case 0: triggerDrum (e.a, e.v, e.b != 0); break;
                case 1: if (! mute[tBASS].load()) { bass.noteOn (e.a, e.v > 0.5f, e.b != 0); trig[tBASS].fetch_add (1); } break;
                case 2: bass.noteOff(); break;
                case 3:
                    triggerDrum (e.a, e.v, false);
                    if (playing && recording.load()) recordHit (e.a, e.v, 0, absStep0 + i * sps);
                    break;
                case 4:
                    heldBassNote = e.a;
                    bass.noteOn (e.a + 12 * bassOctave.load(), false, false);
                    trig[tBASS].fetch_add (1);
                    if (playing && recording.load()) recordHit (tBASS, e.v, e.a + 12 * bassOctave.load(), absStep0 + i * sps);
                    break;
                case 5: if (e.a == heldBassNote) { bass.noteOff(); heldBassNote = -1; } break;
                default: break;
            }
        }
        duck *= duckMul;
        float d = 0, other = 0;
        d += voices[tBD].active ? voices[tBD].render() : 0.0f;
        for (int v = 1; v < kDrums; ++v) if (voices[v].active) other += voices[v].render();
        float b = bass.render (cutoff, reso, envMod, bdec, bAcc) * bassLv * bassLv * 0.9f;
        const float ducked = 1.0f - sc * duck * 0.9f;
        b *= ducked; other *= (1.0f - sc * duck * 0.4f);
        const float mono = d + other + b;
        L[i] = R[i] = mono;
        const float snd = other * 0.8f + b;
        SL[i] = SR[i] = snd;
    }

    // send effects: delay and reverb (separate send levels)
    juce::AudioBuffer<float> rev (2, n);
    for (int c = 0; c < 2; ++c) rev.copyFrom (c, 0, sendBuf, c, 0, n);
    sendBuf.applyGain (0, n, dSend);
    rev.applyGain (0, n, rSend);
    delayFx.process (sendBuf, buffer, n, 0, param ("delayTime"), 0.45f, bpm);
    reverbFx.process (rev, buffer, n, 1, 0.3f + param ("reverbTime") * 0.7f, 0.4f, bpm);

    // overdrive + volume
    const float drive = 1.0f + param ("drive") * 12.0f, vol = param ("volume");
    const float g = vol * vol * 1.2f;
    for (int i = 0; i < n; ++i)
    {
        L[i] = std::tanh (L[i] * drive) / std::tanh (drive) * g;
        R[i] = std::tanh (R[i] * drive) / std::tanh (drive) * g;
    }
}

//==============================================================================
void Beat8Processor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement root ("BEAT8");
    if (auto x = apvts.copyState().createXml()) root.addChildElement (x.release());
    root.setAttribute ("cur", curPat.load());
    const juce::SpinLock::ScopedLockType sl (lock);
    for (int pi = 0; pi < kPatterns; ++pi)
    {
        const auto& p = patterns[(size_t) pi];
        if (p.isEmpty() && p.last == 16) continue;
        auto* pe = root.createNewChildElement ("PAT");
        pe->setAttribute ("i", pi);
        pe->setAttribute ("last", p.last);
        juce::StringArray steps;
        for (int t = 0; t < kTracks; ++t)
            for (int s = 0; s < kSteps; ++s)
            {
                const auto& st = p.s[t][s];
                if (! st.on) continue;
                steps.add (juce::String (t) + ":" + juce::String (s) + ":" + juce::String (st.vel) + ":" + juce::String (st.prob) + ":"
                           + juce::String (st.sub) + ":" + juce::String (st.note) + ":" + juce::String (st.slide ? 1 : 0) + ":" + juce::String (st.acc ? 1 : 0));
            }
        pe->setAttribute ("steps", steps.joinIntoString (","));
    }
    copyXmlToBinary (root, dest);
}

void Beat8Processor::setStateInformation (const void* data, int size)
{
    auto root = getXmlFromBinary (data, size);
    if (root == nullptr || ! root->hasTagName ("BEAT8")) return;
    if (auto* ps = root->getChildByName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*ps));
    const juce::SpinLock::ScopedLockType sl (lock);
    for (auto& p : patterns) { p = Pattern(); }
    for (auto* pe : root->getChildWithTagNameIterator ("PAT"))
    {
        const int pi = pe->getIntAttribute ("i", -1);
        if (pi < 0 || pi >= kPatterns) continue;
        auto& p = patterns[(size_t) pi];
        p.last = juce::jlimit (1, kSteps, pe->getIntAttribute ("last", 16));
        juce::StringArray steps; steps.addTokens (pe->getStringAttribute ("steps"), ",", "");
        for (auto& s : steps)
        {
            juce::StringArray f; f.addTokens (s, ":", "");
            if (f.size() < 7) continue;
            const int t = f[0].getIntValue(), i = f[1].getIntValue();
            if (t < 0 || t >= kTracks || i < 0 || i >= kSteps) continue;
            auto& st = p.s[t][i];
            st.on = true; st.vel = (juce::uint8) f[2].getIntValue(); st.prob = (juce::uint8) f[3].getIntValue();
            st.sub = (juce::uint8) f[4].getIntValue(); st.note = (juce::int8) f[5].getIntValue(); st.slide = f[6].getIntValue() != 0;
            st.acc = f.size() > 7 && f[7].getIntValue() != 0;
        }
    }
    curPat = juce::jlimit (0, kPatterns - 1, root->getIntAttribute ("cur", 0));
}

juce::AudioProcessorEditor* Beat8Processor::createEditor() { return lbskin::framed (new Beat8Editor (*this)); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Beat8Processor(); }
