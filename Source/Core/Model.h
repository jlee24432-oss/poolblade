// The project as plain values. Nothing here knows about audio devices, plug-in instances or windows.
#pragma once
#include <juce_core/juce_core.h>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace lb
{
using Id = juce::uint32;
using Tick = juce::int64;

inline constexpr Tick kPpq = 960;
inline constexpr Tick kStep = kPpq / 4;
inline constexpr Tick kMaxTick = kPpq * 4 * 10000;
inline constexpr int kMaxChannels = 256;
inline constexpr int kMaxTracks = 256;
inline constexpr int kMaxLanes = 256;
inline constexpr int kMaxScenes = 128;
inline constexpr int kMaxFx = 32;
inline constexpr float kMaxGain = 2.0f;
inline constexpr double kMinBpm = 20, kMaxBpm = 400;

using Blob = std::shared_ptr<const juce::MemoryBlock>;

enum class DeviceKind
{
    none,
    plugin,
    sampler,
    drums,
    synth,
    eq,
    compressor,
    reverb,
    delay,
    limiter,
    filter,
    utility,
    looper,
    beatRepeat,
    slicer,
    amp,
    overdrive,      // the pedals
    distortion,
    fuzz,
    squeezer,
    wah,
    chorus,
    flanger,
    phaser,
    tremolo,
    octaver,
    deesser,
    growl,
    loom,      // the ten that come with the program
    ember,
    spark,
    poise,
    cinder,
    vast,
    drift,
    snap,
    strata,
    pulse,
    core,      // the Homebrew effects rack
    tune,      // a voice to the notes of a key
    serrated,      // Serrated Blade, the big synth and rave generator
    rack           // the last: parallel chains of the effects after it, and eight macros
};

// One adjustable value of a built-in device.
struct ParamInfo
{
    enum class Curve
    {
        linear,
        logarithmic,
        choice,
        toggle
    };
    const char* id;
    const char* name;
    float min, max, def;
    Curve curve = Curve::linear;
    const char* unit = "";
    const char* choices = "";      // separated by |

    float toNorm (float value) const;
    float fromNorm (float norm) const;
    juce::String text (float value) const;
};

struct KindInfo
{
    DeviceKind kind;
    const char* id;
    const char* name;
    const char* blurb;
    bool instrument;
    std::vector<ParamInfo> params;
};

inline bool isPedal (DeviceKind k)
{
    return k >= DeviceKind::overdrive && k <= DeviceKind::octaver;
}
inline bool isTen (DeviceKind k)
{
    return k >= DeviceKind::loom && k <= DeviceKind::pulse;
}
// The ten and the rack: listed with the plug-ins.
inline bool isOwn (DeviceKind k)
{
    return k >= DeviceKind::loom;
}
const KindInfo& kindInfo (DeviceKind);
const std::vector<KindInfo>& allKinds();

struct PluginRef
{
    juce::String identifier, name, vendor, file;
    int uid = 0;
    bool instrument = false;
    bool operator== (const PluginRef&) const = default;
};

// A rack's macro moving one control of any device: from at 0 to to at 1.
struct MacroMap
{
    int macro = 0;
    Id device = 0;
    int param = 0;
    float from = 0, to = 1;
    bool operator== (const MacroMap&) const = default;
};

struct DeviceModel
{
    Id id = 0;
    DeviceKind kind = DeviceKind::none;
    bool bypass = false;
    std::vector<float> params;
    PluginRef plugin;
    Blob state;
    Id sidechain = 0;         // mixer track feeding the side-chain input
    juce::String sample;           // sampler and slicer
    std::vector<double> cuts;      // slicer: where its slices begin, in seconds
    // in a rack: the rack (an earlier effect of the same track) and which of its parallel chains
    Id rack = 0;
    int chain = 0;
    // a rack's own: what its macros move, and the names of its macros (0..7) and chains (8..15)
    std::vector<MacroMap> maps;
    std::vector<juce::String> labels;
    juce::String label() const;
};

// What is done to how hard an instrument is played.
struct VelocityShape
{
    bool on = false;
    int mode = 0;      // outside the range: 0 clip, 1 gate, 2 fixed
    float drive = 0, compand = 0, outHigh = 1, outLow = 1.0f / 127, lowest = 0, range = 1, random = 0;
    bool operator== (const VelocityShape&) const = default;
};

struct Channel
{
    Id id = 0;
    juce::String name;
    juce::uint32 colour = 0;
    DeviceModel inst;
    Id track = 1;
    float gain = 0.8f, pan = 0;
    bool mute = false, solo = false;
    int rootKey = 60;
    VelocityShape velocity;
    Id midiTo = 0;      // also send the notes this plug-in produces to another channel
    int bendRange = 2;      // semitones a full pitch bend moves its instrument, for sliding notes
};

struct Send
{
    Id to = 0;
    float gain = 0;
};

struct WarpMarker
{
    double beat = 0, seconds = 0;
    bool operator== (const WarpMarker&) const = default;
};

// A track that plays a recording of itself, so that its instruments and effects can rest.
struct Frozen
{
    juce::String file;
    std::vector<WarpMarker> markers;
    Tick length = 0;
    bool on() const { return file.isNotEmpty(); }
    bool operator== (const Frozen&) const = default;
};

struct MixTrack
{
    Id id = 0;
    juce::String name;
    juce::uint32 colour = 0;
    std::vector<DeviceModel> fx;
    float gain = 1, pan = 0;
    float width = 1;      // stereo width: 0 mono, 1 as it is, 2 twice as wide
    bool mono = false;    // both sides as one
    bool folded = false;  // a group: the tracks that go into it are hidden in the mixer
    bool mute = false, solo = false, isReturn = false;
    Id output = 1;
    std::vector<Send> sends;
    Frozen frozen;
};

struct Note
{
    Tick start = 0, length = kStep;
    int key = 60;
    float velocity = 0.8f;
    float deviation = 0;      // up to this much harder or softer each time
    float chance = 1;         // of being played
    float release = 0.5f;     // how fast the key is let go
    float pan = 0;            // -1 left .. 1 right: the instrument is panned there from this note on
    float slide = 0;          // semitones: the pitch bends this far over the note's length
    bool operator== (const Note&) const = default;
};

struct GrooveStep
{
    float shift = 0;         // later, in steps; below zero earlier
    float velocity = 1;      // times
    bool operator== (const GrooveStep&) const = default;
};

struct Groove
{
    Id id = 0;      // only those kept with the song have one
    juce::String name;
    int perBeat = 4;
    std::vector<GrooveStep> steps;      // empty: none
    bool operator== (const Groove&) const = default;
};

struct Pattern
{
    Id id = 0;
    juce::String name;
    juce::uint32 colour = 0;
    Tick length = kPpq * 4;
    float swing = 0;
    Groove groove;
    float grooveTiming = 1, grooveVelocity = 0.5f, grooveRandom = 0;      // how much of it
    std::map<Id, std::vector<Note>> notes;      // by channel, sorted by start
};
using PatternPtr = std::shared_ptr<const Pattern>;

struct Target
{
    enum class Kind
    {
        none,
        device,
        trackGain,
        trackPan,
        channelGain,
        channelPan,
        tempo,
        clipGain      // an audio clip's own loudness: only in that clip's envelope
    };
    Kind kind = Kind::none;
    Id id = 0;
    int param = 0;
    bool operator== (const Target&) const = default;
};

struct ModRoute
{
    Target target;
    float amount = 0.3f;      // of the whole range, either way
    float base = 0.5f;        // where a plug-in's control stood; built-in ones know themselves
    bool operator== (const ModRoute&) const = default;
};

// Moves controls by itself.
struct Modulator
{
    enum class Kind
    {
        lfo,
        random,
        steps,
        follower
    };
    Id id = 0;
    juce::String name;
    Kind kind = Kind::lfo;
    bool on = true, sync = true, bipolar = true;
    int rate = 7, shape = 0;
    float hz = 1, phase = 0, smooth = 0, attack = 5, release = 120;
    Id source = 1;      // follower: whose loudness
    std::vector<float> steps;
    std::vector<ModRoute> routes;
    bool operator== (const Modulator&) const = default;
};

struct Point
{
    Tick at = 0;
    float value = 0.5f;      // 0..1
    float bend = 0;          // -1..1
};

struct AudioPart
{
    juce::String file;
    bool warp = true;
    bool tonal = false;      // longer grains for sustained material
    bool complex = false;    // spectral: for whole mixes, and anything with both hits and held notes
    bool reverse = false;
    float gain = 1, semitones = 0;
    std::vector<WarpMarker> markers;      // at least two when warped, ascending
};

// What a session slot does once it has played for a while.
enum class Follow
{
    none,
    again,       // from its start
    next,        // the slot below, round to the top
    previous,
    first,
    last,
    any,         // any slot of the lane, this one too
    other,       // any but this one
    stop
};

// A clip's own automation: moves one control while the clip plays, from the clip's content start, round again with it.
struct Envelope
{
    Target target;
    std::vector<Point> points;      // ticks of the clip's content
};

enum class ClipType
{
    pattern,
    audio,
    automation
};

struct Clip
{
    Id id = 0;
    ClipType type = ClipType::pattern;
    juce::String name;
    Tick start = 0, length = kPpq * 4, offset = 0;
    Tick loopLength = 0;                        // audio: repeat after this long; 0 = do not
    Tick fadeIn = 0, fadeOut = 0;               // audio; where a clip starts inside the one before, its fade-in is a crossfade
    float fadeInBend = 0, fadeOutBend = 0;      // -1 late .. 1 early; 0 = equal power
    bool mute = false;
    int rating = 0;      // a take: 0..3 stars
    // session: after followAfter (0: its own length), A with followChance, otherwise B
    Follow followA = Follow::none, followB = Follow::none;
    float followChance = 1;
    Tick followAfter = 0;
    std::vector<Envelope> envelopes;
    Id pattern = 0;
    AudioPart audio;
    Target target;
    std::vector<Point> points;
};

struct Lane
{
    Id id = 0;
    juce::String name;
    juce::uint32 colour = 0;
    Id track = 1;      // where this lane's audio clips go
    int input = 0;      // recording: 0 = inputs 1 and 2, n = input n alone, -n = inputs n and n+1
    int role = 0;      // recording: 0 anything, 1 an instrument, 2 a voice
    int monitor = 0;      // 0 not heard, 1 when armed, 2 always
    float inputGain = 0;      // dB
    bool mute = false, solo = false;
    std::vector<Clip> clips;
    std::vector<std::optional<Clip>> slots;      // one per scene
};

// A named place in the song.
struct Locator
{
    Id id = 0;
    Tick at = 0;
    juce::String name;
};

struct MidiBinding
{
    int cc = 0;
    Target target;
};

// Where a plug-in's window was on the screen, and whether it stays above everything (pinned). Kept with the song.
struct EditorPlace
{
    int x = 0, y = 0;
    bool placed = false;      // false: centred, as the first time
    bool pinned = false;
    bool operator== (const EditorPlace&) const = default;
};

// Where a window of the song's layout was: the main window (what "Main", with the page it showed) or a section taken out
// into a window of its own ("Mixer", "Rack", "Browser"...). Kept with the song, not as an edit to undo.
struct WindowPlace
{
    juce::String what, page;
    int x = 0, y = 0, w = 0, h = 0;
    bool operator== (const WindowPlace&) const = default;
};

struct Project
{
    juce::String title = "Untitled";
    double bpm = 124;
    int beatsPerBar = 4;
    int key = -1;      // 0 = C; -1: not known
    bool minor = true;
    Tick loopStart = 0, loopEnd = kPpq * 16;
    bool loop = false;
    bool punchIn = false, punchOut = false;      // audio is recorded from where the loop starts, and to where it ends
    Tick launchQuantum = kPpq * 4;
    std::vector<Channel> channels;
    std::vector<MixTrack> tracks;      // tracks[0] is the master, id 1
    std::vector<PatternPtr> patterns;
    std::vector<Lane> lanes;
    std::vector<juce::String> scenes;
    std::vector<Locator> locators;      // in order
    std::vector<MidiBinding> bindings;
    std::map<Id, EditorPlace> editors;      // by device
    std::vector<WindowPlace> layout;        // empty: whatever the windows are now stays
    std::vector<Groove> grooves;      // the song's own
    std::vector<Modulator> modulators;
    juce::String lyrics;
    Id nextId = 2;
    Id idBase = 0;      // while working with others, new ids come from this person's own range (see Merge.h); not saved

    Id newId() { return nextId++; }
    Tick barLength() const { return kPpq * beatsPerBar; }
    Tick songLength() const;

    Channel* channel (Id);
    MixTrack* track (Id);
    Lane* lane (Id);
    const Channel* channel (Id) const;
    const MixTrack* track (Id) const;
    const Lane* lane (Id) const;
    PatternPtr pattern (Id) const;
    Pattern* editPattern (Id);      // clones, so undo keeps the old one
    DeviceModel* device (Id);
    const DeviceModel* device (Id) const;
    Clip* clip (Id);
    const Clip* clip (Id) const;
    bool usesPlugin() const;
    template <typename F>
    void forEachDevice (F&& f)
    {
        for (auto& c : channels) f (c.inst);
        for (auto& t : tracks)
            for (auto& d : t.fx) f (d);
    }
    template <typename F>
    void forEachDevice (F&& f) const
    {
        for (auto& c : channels) f (c.inst);
        for (auto& t : tracks)
            for (auto& d : t.fx) f (d);
    }

    // Editing helpers shared by the window, templates and tests.
    DeviceModel makeDevice (DeviceKind);
    Channel& addChannel (DeviceKind, const juce::String& name);
    Channel& addPluginChannel (const PluginRef&);
    MixTrack& addTrack (const juce::String& name, bool isReturn = false);
    Pattern& addPattern (const juce::String& name);
    Lane& addLane (const juce::String& name);
    void addScene();
    Clip makePatternClip (Id pattern, Tick start);
    void removeChannel (Id);
    bool removeTrack (Id);
    void removePattern (Id);
    bool canRoute (Id from, Id to) const;      // false when it would make a loop
    bool hasRoutingCycle() const;

    static Project blank();
    static Project houseTemplate();
    static Project bassTemplate();
};

// Forces every number into range and drops references to things that do not exist. Returns what it changed.
juce::StringArray validate (Project&);

void sortNotes (std::vector<Note>&);
bool hasStep (const Pattern&, Id channel, int step);
void toggleStep (Pattern&, Id channel, int step, int key, float velocity = 0.8f);
float evaluate (const std::vector<Point>&, Tick at);
float evaluateAt (const std::vector<Point>&, double at);      // between ticks too
float fadeShape (float x, float bend);                        // 0..1
juce::uint32 paletteColour (int index);
void setPalette (const std::vector<juce::uint32>&);      // the theme's colours for new tracks and clips; empty: the usual
}
