// Host/ClapAbi.h against the official headers (deps/clap), member by member. Wrong ones do not compile.
#include "Check.h"
#include "Host/ClapAbi.h"
#if __has_include(<clap/clap.h>)
#include <clap/clap.h>
#include <cstddef>
#ifdef _MSC_VER
#pragma warning(disable : 4505)
#endif
#include <type_traits>

namespace k = lb::clap;

namespace
{
// Two function pointers are alike when they take and give the same kinds of things: any pointer for any pointer, otherwise exactly the same.
template <typename A, typename B>
constexpr bool like()
{
    using X = std::remove_cv_t<A>;
    using Y = std::remove_cv_t<B>;
    if constexpr (std::is_pointer_v<X> || std::is_pointer_v<Y>)
        return std::is_pointer_v<X> && std::is_pointer_v<Y>;
    else if constexpr (std::is_integral_v<X> && std::is_integral_v<Y>)
        return sizeof (X) == sizeof (Y) && std::is_signed_v<X> == std::is_signed_v<Y> && std::is_same_v<X, bool> == std::is_same_v<Y, bool>;
    else if constexpr (std::is_class_v<X> && std::is_class_v<Y>)
        return sizeof (X) == sizeof (Y);
    else if constexpr (std::is_array_v<X> && std::is_array_v<Y>)
        return sizeof (X) == sizeof (Y);
    else
        return std::is_same_v<X, Y>;
}
template <typename A, typename B>
struct Alike
{
    static constexpr bool value = like<A, B>();
};
template <typename R, typename... P, typename S, typename... Q>
struct Alike<R (*) (P...), S (*) (Q...)>
{
    static constexpr bool value = []
    {
        if constexpr (sizeof...(P) != sizeof...(Q))
            return false;
        else
            return like<R, S>() && (like<P, Q>() && ...);
    }();
};
}

#define SIZE(mine, theirs) static_assert (sizeof (k::mine) == sizeof (theirs) && alignof (k::mine) == alignof (theirs))
#define SAME(mine, a, theirs, b)                                                                                                                                                   \
    static_assert (offsetof (k::mine, a) == offsetof (theirs, b) && sizeof (k::mine::a) == sizeof (theirs::b) && Alike<decltype (k::mine::a), decltype (theirs::b)>::value)

SIZE (Version, clap_version_t);
SAME (Version, major, clap_version_t, major);
SAME (Version, revision, clap_version_t, revision);

SIZE (Descriptor, clap_plugin_descriptor_t);
SAME (Descriptor, version, clap_plugin_descriptor_t, clap_version);
SAME (Descriptor, id, clap_plugin_descriptor_t, id);
SAME (Descriptor, name, clap_plugin_descriptor_t, name);
SAME (Descriptor, vendor, clap_plugin_descriptor_t, vendor);
SAME (Descriptor, pluginVersion, clap_plugin_descriptor_t, version);
SAME (Descriptor, description, clap_plugin_descriptor_t, description);
SAME (Descriptor, features, clap_plugin_descriptor_t, features);

SIZE (Plugin, clap_plugin_t);
SAME (Plugin, desc, clap_plugin_t, desc);
SAME (Plugin, data, clap_plugin_t, plugin_data);
SAME (Plugin, init, clap_plugin_t, init);
SAME (Plugin, destroy, clap_plugin_t, destroy);
SAME (Plugin, activate, clap_plugin_t, activate);
SAME (Plugin, deactivate, clap_plugin_t, deactivate);
SAME (Plugin, startProcessing, clap_plugin_t, start_processing);
SAME (Plugin, stopProcessing, clap_plugin_t, stop_processing);
SAME (Plugin, reset, clap_plugin_t, reset);
SAME (Plugin, process, clap_plugin_t, process);
SAME (Plugin, getExtension, clap_plugin_t, get_extension);
SAME (Plugin, onMainThread, clap_plugin_t, on_main_thread);

SIZE (Host, clap_host_t);
SAME (Host, version, clap_host_t, clap_version);
SAME (Host, data, clap_host_t, host_data);
SAME (Host, name, clap_host_t, name);
SAME (Host, vendor, clap_host_t, vendor);
SAME (Host, url, clap_host_t, url);
SAME (Host, hostVersion, clap_host_t, version);
SAME (Host, getExtension, clap_host_t, get_extension);
SAME (Host, requestRestart, clap_host_t, request_restart);
SAME (Host, requestProcess, clap_host_t, request_process);
SAME (Host, requestCallback, clap_host_t, request_callback);

SIZE (Factory, clap_plugin_factory_t);
SAME (Factory, count, clap_plugin_factory_t, get_plugin_count);
SAME (Factory, descriptor, clap_plugin_factory_t, get_plugin_descriptor);
SAME (Factory, create, clap_plugin_factory_t, create_plugin);
SIZE (Entry, clap_plugin_entry_t);
SAME (Entry, version, clap_plugin_entry_t, clap_version);
SAME (Entry, init, clap_plugin_entry_t, init);
SAME (Entry, deinit, clap_plugin_entry_t, deinit);
SAME (Entry, getFactory, clap_plugin_entry_t, get_factory);

// ---- events
SIZE (EventHeader, clap_event_header_t);
SAME (EventHeader, size, clap_event_header_t, size);
SAME (EventHeader, time, clap_event_header_t, time);
SAME (EventHeader, space, clap_event_header_t, space_id);
SAME (EventHeader, type, clap_event_header_t, type);
SAME (EventHeader, flags, clap_event_header_t, flags);
static_assert ((int) k::evNoteOn == (int) CLAP_EVENT_NOTE_ON && (int) k::evNoteOff == (int) CLAP_EVENT_NOTE_OFF && (int) k::evNoteChoke == (int) CLAP_EVENT_NOTE_CHOKE &&
               (int) k::evNoteEnd == (int) CLAP_EVENT_NOTE_END);
static_assert ((int) k::evNoteExpression == (int) CLAP_EVENT_NOTE_EXPRESSION && (int) k::evParamValue == (int) CLAP_EVENT_PARAM_VALUE &&
               (int) k::evParamMod == (int) CLAP_EVENT_PARAM_MOD);
static_assert ((int) k::evGestureBegin == (int) CLAP_EVENT_PARAM_GESTURE_BEGIN && (int) k::evGestureEnd == (int) CLAP_EVENT_PARAM_GESTURE_END &&
               (int) k::evTransport == (int) CLAP_EVENT_TRANSPORT);
static_assert ((int) k::evMidi == (int) CLAP_EVENT_MIDI && (int) k::evMidiSysex == (int) CLAP_EVENT_MIDI_SYSEX && (int) k::evMidi2 == (int) CLAP_EVENT_MIDI2 &&
               CLAP_CORE_EVENT_SPACE_ID == 0);
SIZE (EventNote, clap_event_note_t);
SAME (EventNote, noteId, clap_event_note_t, note_id);
SAME (EventNote, port, clap_event_note_t, port_index);
SAME (EventNote, channel, clap_event_note_t, channel);
SAME (EventNote, key, clap_event_note_t, key);
SAME (EventNote, velocity, clap_event_note_t, velocity);
SIZE (EventParam, clap_event_param_value_t);
SAME (EventParam, param, clap_event_param_value_t, param_id);
SAME (EventParam, cookie, clap_event_param_value_t, cookie);
SAME (EventParam, noteId, clap_event_param_value_t, note_id);
SAME (EventParam, port, clap_event_param_value_t, port_index);
SAME (EventParam, channel, clap_event_param_value_t, channel);
SAME (EventParam, key, clap_event_param_value_t, key);
SAME (EventParam, value, clap_event_param_value_t, value);
SIZE (EventGesture, clap_event_param_gesture_t);
SAME (EventGesture, param, clap_event_param_gesture_t, param_id);
SIZE (EventMidi, clap_event_midi_t);
SAME (EventMidi, port, clap_event_midi_t, port_index);
SAME (EventMidi, data, clap_event_midi_t, data);
SIZE (EventSysex, clap_event_midi_sysex_t);
SAME (EventSysex, port, clap_event_midi_sysex_t, port_index);
SAME (EventSysex, buffer, clap_event_midi_sysex_t, buffer);
SAME (EventSysex, size, clap_event_midi_sysex_t, size);
SIZE (EventTransport, clap_event_transport_t);
SAME (EventTransport, flags, clap_event_transport_t, flags);
SAME (EventTransport, beats, clap_event_transport_t, song_pos_beats);
SAME (EventTransport, seconds, clap_event_transport_t, song_pos_seconds);
SAME (EventTransport, tempo, clap_event_transport_t, tempo);
SAME (EventTransport, tempoInc, clap_event_transport_t, tempo_inc);
SAME (EventTransport, loopStartBeats, clap_event_transport_t, loop_start_beats);
SAME (EventTransport, loopEndBeats, clap_event_transport_t, loop_end_beats);
SAME (EventTransport, loopStartSeconds, clap_event_transport_t, loop_start_seconds);
SAME (EventTransport, loopEndSeconds, clap_event_transport_t, loop_end_seconds);
SAME (EventTransport, barStart, clap_event_transport_t, bar_start);
SAME (EventTransport, barNumber, clap_event_transport_t, bar_number);
SAME (EventTransport, sigNum, clap_event_transport_t, tsig_num);
SAME (EventTransport, sigDenom, clap_event_transport_t, tsig_denom);
static_assert ((int) k::hasTempo == (int) CLAP_TRANSPORT_HAS_TEMPO && (int) k::hasBeats == (int) CLAP_TRANSPORT_HAS_BEATS_TIMELINE &&
               (int) k::hasSeconds == (int) CLAP_TRANSPORT_HAS_SECONDS_TIMELINE);
static_assert ((int) k::hasSignature == (int) CLAP_TRANSPORT_HAS_TIME_SIGNATURE && (int) k::isPlaying == (int) CLAP_TRANSPORT_IS_PLAYING &&
               (int) k::isRecording == (int) CLAP_TRANSPORT_IS_RECORDING);
static_assert ((int) k::isLooping == (int) CLAP_TRANSPORT_IS_LOOP_ACTIVE);
static_assert ((double) CLAP_BEATTIME_FACTOR == k::kFixed && (double) CLAP_SECTIME_FACTOR == k::kFixed);
SIZE (InputEvents, clap_input_events_t);
SAME (InputEvents, context, clap_input_events_t, ctx);
SAME (InputEvents, size, clap_input_events_t, size);
SAME (InputEvents, get, clap_input_events_t, get);
SIZE (OutputEvents, clap_output_events_t);
SAME (OutputEvents, push, clap_output_events_t, try_push);

// ---- sound
SIZE (AudioBuffer, clap_audio_buffer_t);
SAME (AudioBuffer, data32, clap_audio_buffer_t, data32);
SAME (AudioBuffer, data64, clap_audio_buffer_t, data64);
SAME (AudioBuffer, channels, clap_audio_buffer_t, channel_count);
SAME (AudioBuffer, latency, clap_audio_buffer_t, latency);
SAME (AudioBuffer, constantMask, clap_audio_buffer_t, constant_mask);
SIZE (Process, clap_process_t);
SAME (Process, steadyTime, clap_process_t, steady_time);
SAME (Process, frames, clap_process_t, frames_count);
SAME (Process, transport, clap_process_t, transport);
SAME (Process, inputs, clap_process_t, audio_inputs);
SAME (Process, outputs, clap_process_t, audio_outputs);
SAME (Process, inputCount, clap_process_t, audio_inputs_count);
SAME (Process, outputCount, clap_process_t, audio_outputs_count);
SAME (Process, inEvents, clap_process_t, in_events);
SAME (Process, outEvents, clap_process_t, out_events);

// ---- the plug-in's extensions
SIZE (AudioPortInfo, clap_audio_port_info_t);
SAME (AudioPortInfo, id, clap_audio_port_info_t, id);
SAME (AudioPortInfo, name, clap_audio_port_info_t, name);
SAME (AudioPortInfo, flags, clap_audio_port_info_t, flags);
SAME (AudioPortInfo, channels, clap_audio_port_info_t, channel_count);
SAME (AudioPortInfo, type, clap_audio_port_info_t, port_type);
SAME (AudioPortInfo, inPlacePair, clap_audio_port_info_t, in_place_pair);
SIZE (PluginAudioPorts, clap_plugin_audio_ports_t);
SAME (PluginAudioPorts, count, clap_plugin_audio_ports_t, count);
SAME (PluginAudioPorts, get, clap_plugin_audio_ports_t, get);
SIZE (NotePortInfo, clap_note_port_info_t);
SAME (NotePortInfo, id, clap_note_port_info_t, id);
SAME (NotePortInfo, dialects, clap_note_port_info_t, supported_dialects);
SAME (NotePortInfo, preferred, clap_note_port_info_t, preferred_dialect);
SAME (NotePortInfo, name, clap_note_port_info_t, name);
static_assert (CLAP_NOTE_DIALECT_CLAP == 1 && CLAP_NOTE_DIALECT_MIDI == 2 && CLAP_AUDIO_PORT_IS_MAIN == 1 && CLAP_INVALID_ID == k::kNoId);
SIZE (PluginNotePorts, clap_plugin_note_ports_t);
SAME (PluginNotePorts, count, clap_plugin_note_ports_t, count);
SAME (PluginNotePorts, get, clap_plugin_note_ports_t, get);
SIZE (ParamInfo, clap_param_info_t);
SAME (ParamInfo, id, clap_param_info_t, id);
SAME (ParamInfo, flags, clap_param_info_t, flags);
SAME (ParamInfo, cookie, clap_param_info_t, cookie);
SAME (ParamInfo, name, clap_param_info_t, name);
SAME (ParamInfo, module, clap_param_info_t, module);
SAME (ParamInfo, min, clap_param_info_t, min_value);
SAME (ParamInfo, max, clap_param_info_t, max_value);
SAME (ParamInfo, def, clap_param_info_t, default_value);
static_assert ((int) k::stepped == (int) CLAP_PARAM_IS_STEPPED && (int) k::hidden == (int) CLAP_PARAM_IS_HIDDEN && (int) k::readOnly == (int) CLAP_PARAM_IS_READONLY &&
               (int) k::bypassParam == (int) CLAP_PARAM_IS_BYPASS);
static_assert ((int) k::automatable == (int) CLAP_PARAM_IS_AUTOMATABLE);
SIZE (PluginParams, clap_plugin_params_t);
SAME (PluginParams, count, clap_plugin_params_t, count);
SAME (PluginParams, info, clap_plugin_params_t, get_info);
SAME (PluginParams, value, clap_plugin_params_t, get_value);
SAME (PluginParams, toText, clap_plugin_params_t, value_to_text);
SAME (PluginParams, fromText, clap_plugin_params_t, text_to_value);
SAME (PluginParams, flush, clap_plugin_params_t, flush);
SIZE (OStream, clap_ostream_t);
SAME (OStream, write, clap_ostream_t, write);
SIZE (IStream, clap_istream_t);
SAME (IStream, read, clap_istream_t, read);
SIZE (PluginState, clap_plugin_state_t);
SAME (PluginState, save, clap_plugin_state_t, save);
SAME (PluginState, load, clap_plugin_state_t, load);
SIZE (PluginLatency, clap_plugin_latency_t);
SAME (PluginLatency, get, clap_plugin_latency_t, get);
SIZE (PluginTail, clap_plugin_tail_t);
SAME (PluginTail, get, clap_plugin_tail_t, get);
SIZE (PluginTimer, clap_plugin_timer_support_t);
SAME (PluginTimer, onTimer, clap_plugin_timer_support_t, on_timer);
SIZE (Window, clap_window_t);
SAME (Window, api, clap_window_t, api);
SAME (Window, win32, clap_window_t, win32);
SIZE (PluginGui, clap_plugin_gui_t);
SAME (PluginGui, isApiSupported, clap_plugin_gui_t, is_api_supported);
SAME (PluginGui, preferredApi, clap_plugin_gui_t, get_preferred_api);
SAME (PluginGui, create, clap_plugin_gui_t, create);
SAME (PluginGui, destroy, clap_plugin_gui_t, destroy);
SAME (PluginGui, setScale, clap_plugin_gui_t, set_scale);
SAME (PluginGui, getSize, clap_plugin_gui_t, get_size);
SAME (PluginGui, canResize, clap_plugin_gui_t, can_resize);
SAME (PluginGui, resizeHints, clap_plugin_gui_t, get_resize_hints);
SAME (PluginGui, adjustSize, clap_plugin_gui_t, adjust_size);
SAME (PluginGui, setSize, clap_plugin_gui_t, set_size);
SAME (PluginGui, setParent, clap_plugin_gui_t, set_parent);
SAME (PluginGui, setTransient, clap_plugin_gui_t, set_transient);
SAME (PluginGui, suggestTitle, clap_plugin_gui_t, suggest_title);
SAME (PluginGui, show, clap_plugin_gui_t, show);
SAME (PluginGui, hide, clap_plugin_gui_t, hide);

// ---- the host's
SIZE (HostLog, clap_host_log_t);
SAME (HostLog, log, clap_host_log_t, log);
SIZE (HostThreads, clap_host_thread_check_t);
SAME (HostThreads, isMain, clap_host_thread_check_t, is_main_thread);
SAME (HostThreads, isAudio, clap_host_thread_check_t, is_audio_thread);
SIZE (HostParams, clap_host_params_t);
SAME (HostParams, rescan, clap_host_params_t, rescan);
SAME (HostParams, clear, clap_host_params_t, clear);
SAME (HostParams, requestFlush, clap_host_params_t, request_flush);
SIZE (HostLatency, clap_host_latency_t);
SAME (HostLatency, changed, clap_host_latency_t, changed);
SIZE (HostTail, clap_host_tail_t);
SAME (HostTail, changed, clap_host_tail_t, changed);
SIZE (HostState, clap_host_state_t);
SAME (HostState, markDirty, clap_host_state_t, mark_dirty);
SIZE (HostGui, clap_host_gui_t);
SAME (HostGui, hintsChanged, clap_host_gui_t, resize_hints_changed);
SAME (HostGui, requestResize, clap_host_gui_t, request_resize);
SAME (HostGui, requestShow, clap_host_gui_t, request_show);
SAME (HostGui, requestHide, clap_host_gui_t, request_hide);
SAME (HostGui, closed, clap_host_gui_t, closed);
SIZE (HostTimer, clap_host_timer_support_t);
SAME (HostTimer, add, clap_host_timer_support_t, register_timer);
SAME (HostTimer, remove, clap_host_timer_support_t, unregister_timer);
SIZE (HostAudioPorts, clap_host_audio_ports_t);
SAME (HostAudioPorts, canRescan, clap_host_audio_ports_t, is_rescan_flag_supported);
SAME (HostAudioPorts, rescan, clap_host_audio_ports_t, rescan);
SIZE (HostNotePorts, clap_host_note_ports_t);
SAME (HostNotePorts, dialects, clap_host_note_ports_t, supported_dialects);
SAME (HostNotePorts, rescan, clap_host_note_ports_t, rescan);

using namespace lbtest;
TEST ("CLAP: the interface is laid out as the official headers have it")
{
    // the names that are looked up by text
    const std::pair<const char*, const char*> names[] = { { "clap.plugin-factory", CLAP_PLUGIN_FACTORY_ID },
                                                          { "clap.audio-ports", CLAP_EXT_AUDIO_PORTS },
                                                          { "clap.note-ports", CLAP_EXT_NOTE_PORTS },
                                                          { "clap.params", CLAP_EXT_PARAMS },
                                                          { "clap.state", CLAP_EXT_STATE },
                                                          { "clap.latency", CLAP_EXT_LATENCY },
                                                          { "clap.tail", CLAP_EXT_TAIL },
                                                          { "clap.gui", CLAP_EXT_GUI },
                                                          { "clap.timer-support", CLAP_EXT_TIMER_SUPPORT },
                                                          { "clap.log", CLAP_EXT_LOG },
                                                          { "clap.thread-check", CLAP_EXT_THREAD_CHECK },
                                                          { "win32", CLAP_WINDOW_API_WIN32 },
                                                          { "stereo", CLAP_PORT_STEREO },
                                                          { "instrument", CLAP_PLUGIN_FEATURE_INSTRUMENT } };
    for (auto& [mine, theirs] : names) CHECK (juce::String (mine) == theirs);
}
#endif
