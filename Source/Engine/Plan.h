// An immutable compilation of the project that the audio thread can walk without searching or allocating.
#pragma once
#include <set>
#include "Engine/Device.h"
#include "Engine/Stretch.h"
#include <map>
#include <tuple>

namespace lb
{
inline constexpr double kEps = 1e-7;      // beats

struct MidiEvent
{
    int offset = 0;
    juce::uint8 data[3] {};
    int size = 3;
    bool isOff() const { return (data[0] & 0xf0) == 0x80; }
};

// A fader's way through one chunk, at every 32nd sample of the song.
struct LevelPath
{
    static constexpr int kGrid = 32, kMost = kMaxBlock / kGrid + 3;
    float gain[kMost], pan[kMost];
    bool on = false;
};

// State that outlives plans. Only the audio thread touches the plain members.
struct ChannelRt
{
    static constexpr int kMaxEvents = 512;
    MidiEvent events[kMaxEvents];
    int count = 0;
    struct Held
    {
        bool on = false, session = false;
        Id lane = 0;
        double off = 0;      // in session beats
        juce::uint8 release = 0;
    };
    Held held[128];
    int heldCount = 0;
    Smooth l, r;
    // a note's own pan: from the sample it starts, gliding there so it does not click
    struct PanAt
    {
        int at;
        float pan;
    };
    static constexpr int kMostPans = 32;
    PanAt pans[kMostPans];
    int panCount = 0;
    Smooth notePan;
    // a sliding note: the pitch bends from where it starts to where it ends, in samples of the song
    struct Slide
    {
        juce::int64 from = 0, to = 0;
        float semis = 0;
        int range = 2, sent = 8192;
        bool on = false;
    } slide;
    bool bent = false;      // a slide left the bend off centre: the next note puts it back
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> audio { 2, kMaxBlock };
    float gainOverride = -1, panOverride = -2;
    LevelPath path;
    bool started = false;
    std::atomic<float> level { 0 };
    std::atomic<int> noteCount { 0 };
    ChannelRt()
    {
        midi.ensureSize (16384);
        audio.clear();
    }
    void add (int offset, juce::uint8 a, juce::uint8 b, juce::uint8 c, int size = 3)
    {
        if (count < kMaxEvents) events[count++] = { offset, { a, b, c }, size };
    }
};

struct EdgeRt
{
    DelayLine line;
    Smooth gain;
    juce::AudioBuffer<float> scratch { 2, kMaxBlock }, side { 2, kMaxBlock };      // its own, so edges can be mixed on any thread
    int lastDelay = 0;
    bool started = false;
};

struct TrackRt
{
    juce::AudioBuffer<float> audio { 2, kMaxBlock };
    Smooth l, r, open;
    float gainOverride = -1, panOverride = -2;
    LevelPath path;
    std::atomic<float> peakL { 0 }, peakR { 0 };
    std::atomic<float> power { 0 };      // the loudest block's mean square since the window last looked, for the RMS meter
    Smooth width;
    bool widthStarted = false;
    bool started = false;
    juce::MidiBuffer noMidi;
    TrackRt()
    {
        audio.clear();
        noMidi.ensureSize (16384);
    }
};

struct LaneRt
{
    ClipPlayer player, under;      // under: the clip being crossfaded away from
    bool session = false;          // the session grid owns the lane
    Id slotClip = 0;               // playing
    double launchBeat = 0;         // session beats
    bool pending = false;
    Id pendingClip = 0;      // 0 = stop
    double pendingBeat = 0;
    std::atomic<Id> uiPlaying { 0 }, uiQueued { 0 };
    std::atomic<bool> uiSession { false }, uiStopping { false };
    std::atomic<float> uiProgress { 0 };
    std::atomic<bool> armed { false };
    float monitorGain = 0;      // what is heard of the input now
    double followDue = -1;      // session beats: when the playing slot's follow action is due; below 0 none
};

// A rack's own state: buffers for its chains, and lines that delay the quicker chains to the slowest.
struct RackRt
{
    static constexpr int kChains = 8, kMostMaps = 128;
    juce::AudioBuffer<float> in { 2, kMaxBlock }, sum { 2, kMaxBlock }, chain { 2, kMaxBlock };
    DelayLine lines[kChains];
    Smooth level[kChains];
    float lastMap[kMostMaps];
    bool started = false;
    int prepared = -1;      // the longest delay the lines can take
    RackRt()
    {
        in.clear();
        sum.clear();
        chain.clear();
        for (auto& v : lastMap) v = -1;
    }
};

struct PlanNote
{
    double start, end;
    juce::uint8 key;
    float velocity;
    float deviation = 0, chance = 1, release = 0.5f;
    float pan = 0, slide = 0;
};

struct PlanPattern
{
    Id id = 0;
    double length = 4;
    struct Part
    {
        int channel;
        std::vector<PlanNote> notes;
    };
    std::vector<Part> parts;
};

struct PlanClip
{
    Id id = 0;
    ClipType type = ClipType::pattern;
    double start = 0, end = 0, offset = 0, length = 4;
    int pattern = -1;
    AudioPlan audio;
    Target target;
    DevicePtr device;
    std::vector<Point> points;
    double fadeIn = 0, fadeOut = 0;      // beats
    float fadeInBend = 0, fadeOutBend = 0;
    // session slots
    Follow followA = Follow::none, followB = Follow::none;
    float followChance = 1;
    double followAfter = 0;      // beats; 0 none
    bool follows() const { return followAfter > 0 && (followA != Follow::none || followB != Follow::none); }
    std::vector<Point> gainPoints;      // an audio clip's own gain over its content, as fader positions; empty when none
    float fadeAt (double local) const
    {
        float g = 1;
        if (local < fadeIn) g = fadeShape ((float) (local / fadeIn), fadeInBend);
        if (const double left = end - start - local; left < fadeOut) g *= fadeShape ((float) (left / fadeOut), fadeOutBend);
        return g;
    }
};

// The clips that move one device, channel or track, and what was last sent.
struct PlanAuto
{
    DevicePtr device;      // or
    int channel = -1, track = -1;
    struct Part
    {
        int lane, clip;
        float last = -1;
        bool slot = false;      // a session slot's envelope: clip indexes the lane's slotEnvs
        double period = 0;      // beats the envelope goes round in; 0 does not
    };
    std::vector<Part> parts;
};



// A modulator and what it moves.
struct PlanMod
{
    Modulator m;
    int source = -1;      // track followed
    std::shared_ptr<std::atomic<float>> shown;      // for the window
    std::shared_ptr<float> level;                   // the follower's own memory; audio thread
    struct Route
    {
        DevicePtr device;      // or
        int channel = -1, track = -1, param = 0;
        bool pan = false;
        float amount = 0, base = 0.5f;
    };
    std::vector<Route> routes;
};

struct PlanLane
{
    Id id = 0;
    std::shared_ptr<LaneRt> rt;
    bool audible = true;
    int track = 0;
    int input = 0, monitor = 0;
    bool voice = false;
    float inputGain = 1;
    std::vector<PlanClip> clips;
    std::vector<PlanClip> slots;
    std::vector<PlanClip> slotEnvs;      // the envelopes of slots: automation clips whose id is their slot's
};

struct PlanEdge
{
    int track = -1;
    float gain = 1;
    int delay = 0;
    std::shared_ptr<EdgeRt> rt;
};

struct PlanChannel
{
    Id id = 0;
    DevicePtr device;
    std::shared_ptr<ChannelRt> rt;
    float gain = 1, pan = 0;
    bool audible = true;
    VelocityShape velocity;
    int midiTo = -1;
    int bendRange = 2;
    int rootKey = 60;      // the pitch a pad plays it at
    PlanEdge out;
};

struct PlanFx
{
    Id id = 0;
    DevicePtr device;
    PlanEdge side;      // track = source, or -1
    int inRack = -1;      // a member of the rack at this index of the track's effects: the rack runs it
    // a rack: its members by chain (indices of the track's effects), whether each chain exists, and how late each is held
    std::vector<int> chains[RackRt::kChains];
    bool chainOn[RackRt::kChains] {};
    int chainDelay[RackRt::kChains] {};
    std::shared_ptr<RackRt> rack;
    struct Map
    {
        DevicePtr device;
        int macro = 0, param = 0;
        float from = 0, to = 1;
    };
    std::vector<Map> maps;
};

struct PlanTrack
{
    Id id = 0;
    std::shared_ptr<TrackRt> rt;
    std::vector<PlanFx> fx;
    float gain = 1, pan = 0;
    float width = 1;      // 0 when it is mono
    bool audible = true;
    int latency = 0;                 // of its output
    std::vector<PlanEdge> outs;      // main output first, then sends
};

struct Plan
{
    double bpm = 120;
    int beatsPerBar = 4;
    bool loop = false;
    double loopStart = 0, loopEnd = 16, launchQuantum = 4, songEnd = 0;
    std::vector<PlanChannel> channels;      // in processing order
    std::vector<PlanTrack> tracks;          // in processing order; the master is last
    std::vector<PlanPattern> patterns;
    std::vector<PlanLane> lanes;
    std::vector<std::shared_ptr<EdgeRt>> laneEdges;
    std::vector<int> laneDelays;
    std::vector<double> audioEdges;      // beats where an arranged audio clip starts or ends
    bool hasAutomation = false, hasTempo = false, worthSharing = false;
    std::vector<PlanAuto> autos;
    std::vector<PlanMod> mods;
    std::vector<std::pair<int, int>> channelStages, trackStages;      // ranges whose members do not depend on each other
    int latency = 0;
    int master() const { return (int) tracks.size() - 1; }
    std::vector<int> rackOrder;      // the index here of each channel, in the order of the channel rack: for pads
    int findChannel (Id id) const
    {
        for (size_t i = 0; i < channels.size(); ++i)
            if (channels[i].id == id) return (int) i;
        return -1;
    }
    int findLane (Id id) const
    {
        for (size_t i = 0; i < lanes.size(); ++i)
            if (lanes[i].id == id) return (int) i;
        return -1;
    }
};

// Owns everything that outlives plans and builds new ones. Message thread.
class PlanBuilder
{
public:
    using PluginFactory = std::function<DevicePtr (const DeviceModel&)>;
    PluginFactory makePlugin;
    std::function<void (Id, Device&)> onDeviceRemoved;      // last chance to keep a plug-in's state

    void setRate (double rate);      // prepares every device again; nothing may be rendering
    double getRate() const { return rate; }
    std::unique_ptr<Plan> build (const Project&, AssetPool&);
    void retryPlugin (Id id);      // forget a device so the next build makes it anew

    Device* device (Id) const;
    TrackRt* track (Id) const;
    ChannelRt* channel (Id) const;
    LaneRt* lane (Id) const;
    template <typename F>
    void forEachDevice (F&& f)
    {
        for (auto& [id, d] : devices) f (id, *d.device);
    }

private:
    struct Entry
    {
        DevicePtr device;
        DeviceKind kind = DeviceKind::none;
        juce::String identifier;
    };
    using EdgeKey = std::tuple<int, Id, Id>;
    DevicePtr ensure (const DeviceModel&, AssetPool&);
    std::shared_ptr<EdgeRt> edge (EdgeKey, int delay);
    double rate = 48000;
    std::map<Id, Entry> devices;
    std::map<Id, std::shared_ptr<ChannelRt>> channels;
    std::map<Id, std::shared_ptr<TrackRt>> tracks;
    std::map<Id, std::shared_ptr<LaneRt>> lanes;
    std::map<Id, std::shared_ptr<RackRt>> racks;
    std::map<EdgeKey, std::shared_ptr<EdgeRt>> edges, usedEdges;
    struct ModKept
    {
        std::shared_ptr<std::atomic<float>> shown;
        std::shared_ptr<float> level;
    };
    std::map<Id, ModKept> modsKept;

public:
    std::set<Id> resting;      // devices that are not played now, but are kept as they are
    float modLevel (Id id) const      // message thread
    {
        auto it = modsKept.find (id);
        return it == modsKept.end() ? 0.0f : it->second.shown->load();
    }
};

float faderToGain (float norm);
float gainToFader (float gain);
double normToBpm (float norm);
float bpmToNorm (double bpm);
}
