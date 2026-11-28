// The parts of the CLAP plug-in interface that are used here, laid out as the published standard has them (version 1.x).
// CLAP is MIT licensed, by Alexandre Bique and contributors. Plain C structures; nothing here is code.
#pragma once
#include <cstdint>

namespace lb::clap
{
using Id = std::uint32_t;
constexpr Id kNoId = 0xffffffffu;
struct Version
{
    std::uint32_t major, minor, revision;
};
constexpr Version kVersion { 1, 2, 0 };

struct Plugin;
struct Host;
struct Process;

struct Descriptor
{
    Version version;
    const char *id, *name, *vendor, *url, *manualUrl, *supportUrl, *pluginVersion, *description;
    const char* const* features;      // ends with null
};

struct Plugin
{
    const Descriptor* desc;
    void* data;
    bool (*init) (const Plugin*);
    void (*destroy) (const Plugin*);
    bool (*activate) (const Plugin*, double rate, std::uint32_t minFrames, std::uint32_t maxFrames);
    void (*deactivate) (const Plugin*);
    bool (*startProcessing) (const Plugin*);
    void (*stopProcessing) (const Plugin*);
    void (*reset) (const Plugin*);
    std::int32_t (*process) (const Plugin*, const Process*);
    const void* (*getExtension) (const Plugin*, const char* id);
    void (*onMainThread) (const Plugin*);
};

struct Host
{
    Version version;
    void* data;
    const char *name, *vendor, *url, *hostVersion;
    const void* (*getExtension) (const Host*, const char* id);
    void (*requestRestart) (const Host*);
    void (*requestProcess) (const Host*);
    void (*requestCallback) (const Host*);
};

struct Factory
{
    std::uint32_t (*count) (const Factory*);
    const Descriptor* (*descriptor) (const Factory*, std::uint32_t index);
    const Plugin* (*create) (const Factory*, const Host*, const char* id);
};

struct Entry
{
    Version version;
    bool (*init) (const char* path);
    void (*deinit)();
    const void* (*getFactory) (const char* id);
};

// ---- events
enum EventType : std::uint16_t
{
    evNoteOn = 0,
    evNoteOff = 1,
    evNoteChoke = 2,
    evNoteEnd = 3,
    evNoteExpression = 4,
    evParamValue = 5,
    evParamMod = 6,
    evGestureBegin = 7,
    evGestureEnd = 8,
    evTransport = 9,
    evMidi = 10,
    evMidiSysex = 11,
    evMidi2 = 12
};
struct EventHeader
{
    std::uint32_t size, time;
    std::uint16_t space, type;
    std::uint32_t flags;
};
struct EventNote
{
    EventHeader header;
    std::int32_t noteId;
    std::int16_t port, channel, key;
    double velocity;
};
struct EventParam
{
    EventHeader header;
    Id param;
    void* cookie;
    std::int32_t noteId;
    std::int16_t port, channel, key;
    double value;
};
struct EventGesture
{
    EventHeader header;
    Id param;
};
struct EventMidi
{
    EventHeader header;
    std::uint16_t port;
    std::uint8_t data[3];
};
struct EventSysex
{
    EventHeader header;
    std::uint16_t port;
    const std::uint8_t* buffer;
    std::uint32_t size;
};
constexpr double kFixed = 2147483648.0;      // 1 << 31
enum TransportFlags : std::uint32_t
{
    hasTempo = 1,
    hasBeats = 2,
    hasSeconds = 4,
    hasSignature = 8,
    isPlaying = 16,
    isRecording = 32,
    isLooping = 64
};
struct EventTransport
{
    EventHeader header;
    std::uint32_t flags;
    std::int64_t beats, seconds;
    double tempo, tempoInc;
    std::int64_t loopStartBeats, loopEndBeats, loopStartSeconds, loopEndSeconds, barStart;
    std::int32_t barNumber;
    std::uint16_t sigNum, sigDenom;
};
struct InputEvents
{
    void* context;
    std::uint32_t (*size) (const InputEvents*);
    const EventHeader* (*get) (const InputEvents*, std::uint32_t);
};
struct OutputEvents
{
    void* context;
    bool (*push) (const OutputEvents*, const EventHeader*);
};
struct AudioBuffer
{
    float** data32;
    double** data64;
    std::uint32_t channels, latency;
    std::uint64_t constantMask;
};
struct Process
{
    std::int64_t steadyTime;
    std::uint32_t frames;
    const EventTransport* transport;
    const AudioBuffer* inputs;
    AudioBuffer* outputs;
    std::uint32_t inputCount, outputCount;
    const InputEvents* inEvents;
    const OutputEvents* outEvents;
};

// ---- extensions of the plug-in
struct AudioPortInfo
{
    Id id;
    char name[256];
    std::uint32_t flags;      // 1 = main
    std::uint32_t channels;
    const char* type;
    Id inPlacePair;
};
struct PluginAudioPorts
{
    std::uint32_t (*count) (const Plugin*, bool input);
    bool (*get) (const Plugin*, std::uint32_t, bool input, AudioPortInfo*);
};
struct NotePortInfo
{
    Id id;
    std::uint32_t dialects, preferred;      // 1 = CLAP, 2 = MIDI
    char name[256];
};
struct PluginNotePorts
{
    std::uint32_t (*count) (const Plugin*, bool input);
    bool (*get) (const Plugin*, std::uint32_t, bool input, NotePortInfo*);
};
enum ParamFlags : std::uint32_t
{
    stepped = 1,
    hidden = 4,
    readOnly = 8,
    bypassParam = 16,
    automatable = 32
};
struct ParamInfo
{
    Id id;
    std::uint32_t flags;
    void* cookie;
    char name[256], module[1024];
    double min, max, def;
};
struct PluginParams
{
    std::uint32_t (*count) (const Plugin*);
    bool (*info) (const Plugin*, std::uint32_t, ParamInfo*);
    bool (*value) (const Plugin*, Id, double*);
    bool (*toText) (const Plugin*, Id, double, char*, std::uint32_t);
    bool (*fromText) (const Plugin*, Id, const char*, double*);
    void (*flush) (const Plugin*, const InputEvents*, const OutputEvents*);
};
struct OStream
{
    void* context;
    std::int64_t (*write) (const OStream*, const void*, std::uint64_t);
};
struct IStream
{
    void* context;
    std::int64_t (*read) (const IStream*, void*, std::uint64_t);
};
struct PluginState
{
    bool (*save) (const Plugin*, const OStream*);
    bool (*load) (const Plugin*, const IStream*);
};
struct PluginLatency
{
    std::uint32_t (*get) (const Plugin*);
};
struct PluginTail
{
    std::uint32_t (*get) (const Plugin*);
};
struct PluginTimer
{
    void (*onTimer) (const Plugin*, Id);
};
struct Window
{
    const char* api;
    union
    {
        void* cocoa;
        unsigned long x11;
        void* win32;
        void* ptr;      // whichever of them it is
    };
};
struct PluginGui
{
    bool (*isApiSupported) (const Plugin*, const char* api, bool floating);
    bool (*preferredApi) (const Plugin*, const char** api, bool* floating);
    bool (*create) (const Plugin*, const char* api, bool floating);
    void (*destroy) (const Plugin*);
    bool (*setScale) (const Plugin*, double);
    bool (*getSize) (const Plugin*, std::uint32_t*, std::uint32_t*);
    bool (*canResize) (const Plugin*);
    bool (*resizeHints) (const Plugin*, void*);
    bool (*adjustSize) (const Plugin*, std::uint32_t*, std::uint32_t*);
    bool (*setSize) (const Plugin*, std::uint32_t, std::uint32_t);
    bool (*setParent) (const Plugin*, const Window*);
    bool (*setTransient) (const Plugin*, const Window*);
    void (*suggestTitle) (const Plugin*, const char*);
    bool (*show) (const Plugin*);
    bool (*hide) (const Plugin*);
};

// ---- extensions of the host
struct HostLog
{
    void (*log) (const Host*, std::int32_t severity, const char*);
};
struct HostThreads
{
    bool (*isMain) (const Host*);
    bool (*isAudio) (const Host*);
};
struct HostParams
{
    void (*rescan) (const Host*, std::uint32_t flags);
    void (*clear) (const Host*, Id, std::uint32_t flags);
    void (*requestFlush) (const Host*);
};
struct HostLatency
{
    void (*changed) (const Host*);
};
struct HostTail
{
    void (*changed) (const Host*);
};
struct HostState
{
    void (*markDirty) (const Host*);
};
struct HostGui
{
    void (*hintsChanged) (const Host*);
    bool (*requestResize) (const Host*, std::uint32_t, std::uint32_t);
    bool (*requestShow) (const Host*);
    bool (*requestHide) (const Host*);
    void (*closed) (const Host*, bool destroyed);
};
struct HostTimer
{
    bool (*add) (const Host*, std::uint32_t ms, Id*);
    bool (*remove) (const Host*, Id);
};
struct HostAudioPorts
{
    bool (*canRescan) (const Host*, std::uint32_t flag);
    void (*rescan) (const Host*, std::uint32_t flags);
};
struct HostNotePorts
{
    std::uint32_t (*dialects) (const Host*);
    void (*rescan) (const Host*, std::uint32_t flags);
};
}
