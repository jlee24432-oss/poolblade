# Loopblade architecture

A plug-in-first desktop DAW. VST3 instruments and effects are the normal way to make and shape sound; the built-in
devices exist so that a project always makes sound, even on a machine with no plug-ins.

## Layers

| Layer | Folder | Knows about |
| --- | --- | --- |
| Core | `Source/Core` | The project as plain values, undo, saving. No audio, no windows |
| Engine | `Source/Engine` | Rendering a compiled plan of the project. No windows |
| Host | `Source/Host` | Finding, loading and protecting against VST3 plug-ins |
| App | `Source/App` | Windows, gamepad, themes |

## Model

`Project` is a plain value. An edit copies it, changes the copy, validates it and publishes it through `Document`, which
keeps the old value for undo. Patterns and plug-in states are shared and immutable, so a copy is cheap.
Times are 64-bit ticks, 960 per quarter note.

One idea joins the two workflows: a **lane** owns both a row of the playlist and a column of the session grid. A session
clip takes the lane over from the arrangement until "back to arrangement", and a pattern clip can play any channel.

## Threads

| Thread | Work |
| --- | --- |
| Message | Edits, plug-in creation, compiling plans |
| Audio | Renders the current plan. Never allocates, locks, logs, opens files or frees |
| Scanner | Runs the scan child process and watches plug-in folders |
| Loader / writer | Decodes samples; writes recordings |

`Engine::sync` compiles a project into an immutable `Plan` and publishes it with an atomic exchange. Retired plans return
through a lock-free queue and die on the message thread. Device state lives in `Device` objects shared between plans,
so a structural edit does not cut tails. Transport commands, notes and notifications all use single-producer queues.

## Time

The transport is anchored: `beat = anchorBeat + (sample - anchorSample) * bpm / (60 * rate)`. It never accumulates steps,
so timing does not depend on block size. Events are claimed by half-open beat intervals, which makes every event
occur exactly once whatever the blocks or tempo do. A block is split at loop ends, quantised launches and, when there
is automation, every 128 samples on an absolute grid.

## Graph and latency

Channels feed mixer tracks; tracks feed tracks (output, sends, side-chains) and finally the master. Tracks are sorted
topologically and cycles are refused when edited. Each edge has a delay line, so all paths into a node, side-chains
included, arrive aligned.

## Plug-ins

* Scanning happens in a child process per plug-in with a timeout. A crash or hang costs one entry, not the program.
* Folders are watched; a newly installed plug-in appears in the Arsenal without a restart.
* The name of a plug-in being opened is written down first. If it kills the program, the next start offers to skip it.
* Structured exceptions in a plug-in's audio callback bypass that plug-in and say so; the session keeps running.
* A missing plug-in becomes a placeholder that keeps its saved state.
* The last touched parameter can be automated or bound to a MIDI knob in one click. MiniLab 3 knobs are
  bound to the focused plug-in as soon as it is opened.

Plug-ins run in-process once loaded. That is the main robustness limit: memory corruption by a plug-in cannot be contained.

## Files

A project is a header line (magic, version, length, CRC) and JSON. Writes are atomic with a `.bak`. Damaged files are
reported and loaded as far as the data can be validated. Every loaded number is clamped, every reference checked.
Autosave and the crash marker live in `%LOCALAPPDATA%\Homebrew\Loopblade`.

## Licences

JUCE 8 is AGPLv3 or the commercial JUCE 8 licence; the VST3 SDK inside JUCE is GPLv3 or Steinberg's licence. For private use
nothing is needed. Before giving the program to anyone, either publish the source under AGPLv3 or hold a JUCE licence
and accept Steinberg's VST3 agreement. ASIO needs Steinberg's SDK, which is not on this machine, so audio uses
WASAPI (shared, low-latency and exclusive) or DirectSound.

## Plan

1. Engine, transport, undo, files. 2. Patterns and instruments. 3. Playlist and session. 4. Mixer and effects.
5. VST3, recording, stretch, export. 6. Window, gamepad, tour. Each builds and passes tests before the next.


## Social

* `Link` is one encrypted connection: ECDSA P-256 identities, ephemeral ECDH, AES-256-GCM with counted nonces, all from Windows
  CNG. Callbacks come on the link's threads; `SocialHub` turns them into events on the message thread. Speech is the exception:
  it goes straight to `VoiceChat` under `voiceLock`, and nobody else may hold a link's last reference while holding that lock.
* A stranger may send six small messages, of which only a friend request does anything. A friend may chat, invite, look at the
  shelf and ask for what is on it. Only members of a party the user is in may send voice; only people working on the open song
  may send edits or ask for its samples. Every other path, name and number from outside is ignored or cleaned.
* A party is a star around its host, who passes chat and speech on. If the host leaves, it ends.
* Working together: the host's song is the truth. A member sends its whole song (without plug-in settings) and which revision it
  was made from; the host merges (`Core/Merge`), keeps 256 revisions for that, and sends the result to everyone. Each person
  makes new ids in a range of their own. Remote edits are merged into the undo history as well.
* Samples travel as `share:<sha-256>/<name>` and are checked against the hash on arrival. Files that are missing, over 200 MB or
  not audio travel as a name only, and nobody sees anybody's folders. Plug-ins are opened only from the local library.
* Plug-in settings from a friend are given to the plug-ins here, as opening their song file would do.

## Plug-ins apart

* `RemoteInstance` is a `juce::AudioPluginInstance` whose plug-in lives in another copy of this program (`--plugin-host`), so the
  rest of the program does not know the difference. `PluginProcess` is the other side.
* Sound: one block at a time through shared memory (`remote::Shared`). The audio thread writes the block, sets an event and waits
  for the answer, at most 20 ms and never on a lock. This adds no latency. It is the one place where the audio thread waits for
  another process, and so the one exception to the rule; the alternative is a block of delay for every plug-in in a chain.
  After one late block a plug-in is not waited for until it has caught up; after 8 seconds it is given up on.
* Parameters: atomics in shared memory with dirty bits, applied at the start of the next block, or by a timer when nothing plays.
* Everything else: `Wire`, a named pipe that always gives up when the other process ends. JUCE's own drops a quiet connection
  and can wait for ever on a dead process, which is why it is not used.
* Both processes treat what they read as possibly damaged. A job object ends the plug-ins with the program.

## Streaming

* `Stream` is a table of atomic page pointers (16384 frames). The audio thread reads what is there and leaves notes; `Streamer`'s
  one thread reads pages, asks `Engine::askAhead` what will be needed, and drops pages nobody has wanted for four seconds. Pages
  are reused but never freed while the program runs, so a late read never touches freed memory.
* Before a piece of a clip is rendered, `Engine::clipReady` checks every page it can touch. A missing one means the clip fades
  out and later in again. An export waits instead.
* Streamed and resident audio go through the same code and give the same bits; the tests hold that.

## Fades and automation

* A clip has a fade-in and fade-out in ticks with a shape (0 = equal power). Where a clip starts inside the one before on its lane,
  its fade-in is a crossfade: `LaneRt::under` goes on playing the one below, with the same grains, at the complementary gain.
* Plug-ins and devices get moves at every 32nd sample of the song that changes something, and exactly at each point of a curve.
  Only the device that moves is processed in pieces (`Device::processMoving`); one in its own process gets the moves with the block
  and is cut there, so it still costs one trip.
* Faders and pans follow a straight line between 32-sample grid points, per sample. The tempo moves every 128 samples.
* All grids are in samples of the song, so results do not depend on the sound card's block size; the tests hold that.
* Resetting a plug-in (Silence everything) can take it many milliseconds, so it is silent at once and reset on its message thread.
  Reading a plug-in's settings can hold up its sound too (PUNCH-12's state lock), so autosave in mid-song asks only those that were
  touched; the rest follow when the song stops. `HostTest --slow [--small] [--alone] [--inside]` measures all this.

## CLAP

* `Host/ClapAbi.h` is the interface, written out from the published standard (MIT) because the official headers are not on this
  computer. `Host/Clap.cpp` makes a CLAP plug-in a `juce::AudioPluginInstance`, so scanning, the sandbox, automation, songs and
  windows treat it like a VST3. Extensions used: audio-ports, note-ports, params, state, latency, tail, gui (win32), timer-support.
  Not used: note expressions, parameter modulation, polyphonic voices, MIDI 2, remote controls, presets.
* It has been tested only against `Tests/ClapTestPlugin.cpp`: there was no CLAP plug-in by anyone else to try.

## SIMD

* SSE2, which every 64-bit computer has: the warp search (`Stretcher::nextGrain`), the EQ (`Biquad::runStereo`), the reverb, the delay
  lines. `EngineTest busiest` prints what they cost.

## Timeline, grid and look

* `Grid` is the arithmetic of the editing grid (adaptive, fixed, custom; triplets; snapping); the playlist and the piano roll each keep one.
  Locators are in the project and merge like clips. `PlaylistView::paintTimeline` draws the overview, locators, loop, beats and time.
* Everything is drawn by `Theme.cpp`: `drawGloss` (cut-corner panels), `drawInset`, `drawIcon`, `drawSymbol`. `HostTest --symbol folder`
  writes the symbol as PNGs, from which `Loopblade.ico` was made. Loading plug-in presets and CLAP headers: see above; the official CLAP
  headers are in `deps/clap` and `Tests/EngineClapAbi.cpp` holds ours to them.

## Count-in, clip section, groove, audio to MIDI, samples

- **Count-in**: `Engine::play (beats)`. The audio thread counts with the song stopped (`counting`, `countAt` in beats) and starts it on the exact sample. A note within a quarter beat of the first beat is recorded on it. Options: `Engine::Click`, kept in the settings by Studio.
- **Groove** (`Core/Groove`): a pattern holds its own copy of a groove plus timing, velocity and chance; `played()` gives what is really played, used by `PlanBuilder`. The song's own pool is `Project::grooves`. Chance is a hash of the note, so renders repeat.
- **Clip section** (`App/PageGroove.cpp`, `ClipDock`): shows `Studio::clip`, shared by playlist and session.
- **Audio to MIDI** (`Engine/Transcribe`): Loopblade's own. Drums: energy jumps in three bands. Melody: the lag at which sound repeats. Chords: harmonic sums, strongest first, each taken out of the spectrum. Runs on a thread owned by `Studio::Listening`; the file name's kind decides between them when it says. Full mixes, vocals and wet or detuned synths come out rough. The third-party noteGRABBER plug-in is not used or copied.
- **Samples** (`Core/SampleIndex`, `App/PageSamples.cpp`): lists files where they are, never opens or changes them while indexing; doubles (same name and size) are shown once. `HostTest --samples` and `HostTest --hear <files>` try both on this computer.
## Remote, party, loops, sampler, velocity, modulation

- **Controllers** are read on their own thread every 4 ms (`Gamepads::run`); changes are queued, so a busy window loses none. What was already held when the program came in front is ignored; everything is let go when it leaves. Holding A on a slider makes directions change it. Holding Back toggles recording.
- **Party** pop-ups: `App/Popup`, from `MainComponent::watchParty`; the laser is synthesised (`laserSound`).
- **Loopers** (`Engine/Loopers`): Looper keeps the sound under each overdub (`before`, `pass`, `undone`) so that undo costs nothing on the audio thread. Its content is not saved; To playlist makes a clip. Beat repeat is deterministic from the song position.
- **Stems** (`Host/Separate`): a bundled MDX network (`bin/Models/vocals.onnx`, put there by tools/bundle-models.ps1) run by Windows' own machine learning, GPU first. Drums, bass, other: median filtering of the rest. `HostTest --stemscore <MUSDB folder>` measures it: vocals 8.6 dB, drums 3.1, bass 0.5, other 2.4 (middle SDR, 17 songs of 7 s).
- **Sampler** (`App/PageSampler`, `Engine/Chop`): slices, good parts, keys; `DeviceKind::slicer` plays `DeviceModel::cuts`, the first on key 36.
- **Velocity** (`Core/Velocity`): `Channel::velocity` shapes every note on its way; notes have deviation, chance and release.
- **Modulation** (`Core/Modulation`, `Engine::gatherModulation`): `Project::modulators`, on top of automation; also while stopped.
- **Recording** (`App/PageRecord`, `Studio::Takes`): up to 16 armed lanes, each with its own input, gain and file; `Engine::hearInputs` plays armed inputs through their track (never offline). Once round the loop is one take; takes that are not used are muted on '<lane> takes'. `DeviceKind::amp` (Engine/Amp). kindInfo looks devices up by position: new kinds go last in the enum and in the table.

- **Recording** (`App/PageRecord`, two pages: Record and Vocals; `Studio::Takes`): up to 16 armed lanes, each with its own input, gain and file; `Engine::hearInputs` plays armed inputs through their track (never offline). Once round the loop is one take; takes that are not used are muted on '<lane> takes'. `Lane::role` 1 instrument, 2 voice. Connect: `Core/InputKind` recognises devices by name. Devices: amp, ten pedals (`Engine/Amp`, `Engine/Pedals`), de-esser. kindInfo looks devices up by position: new kinds go last in the enum and in the table.

- **Four stems** (later on 2026-11-24): voices out with the MDX network first, the rest by Demucs v4 (htdemucs, ONNX conversion by StemSplitio, marked MIT; `bin/Models/four.onnx`). Middle SDR over the same 17 songs: vocals 8.6, drums 9.1, bass 8.9, other 6.0 dB. The licence of the weights for giving the program to others has not been checked by a lawyer.
- **Generators** (`Core/Generate`): pure functions of a wish with seeds, so the same wish gives the same notes. `App/PageCreate` shows them and writes them into patterns. `Engine/Growl` is the FM and formant bass.
- **Singing** (`App/PageVocals`): `Studio::recordSection` hears the bars before, stops by itself and trims the take to the section (a beat of pick-up where nothing else is sung). `Engine::booth` (music, me, room) changes only what is heard live, never recordings or exports. A songStopped notice from earlier playing must not end a newer recording.
- **Sections** (`App/Slides`): moving is two still pictures and a sweeping edge under an opaque cover, timed by the clock and the screen's frames; pages are never drawn over each other. Looking at a section changes nothing: WindowTest compares the sound sample for sample. Ids repeat between songs, so what a page keeps is tied to `Studio::songNumber`.
- **LivePilot** (`App/LivePilot`): answers LivePilot's JSON-lines commands on 127.0.0.1:9879 (Live has 9878; LivePilot is pointed here with LIVE_MCP_PORT). Commands run on the message thread as ordinary edits. Track = lane + its channel (same name, else most notes) + mixer track. No command opens, saves or deletes files. A first line that is not JSON is hung up on.
- **Locked samples**: Ableton packs are AIFC with codec 'able'; `lockedByAbleton` recognises them, and they are counted but not listed. `HostTest --readsamples` reads every sample of the computer.
- **Freezing** (`Engine/Freeze`): `MixTrack::frozen` is a file with beat markers. `Engine::sync` plays `asPlayed (song)`: the track's channels and effects are left out (devices kept, `PlanBuilder::resting`) and a hidden lane plays the file before the fader. Rendering goes through `Shell::work`. Exports run to `soundingLength`. Bounces: `App/Bounce`.
- **Drops** (`App/Drops`): one set of rules for what is dragged (file, plugin, clip, slot, pattern); sections without a place of their own fall back to `dropOnPage`; holding over a blade opens it.

## Crashes, the log and performance

* `App/CrashLog`: installed first thing in `Main.cpp`. A thread made at the start waits for a crash; the crashed thread only wakes it
  and waits, because it may have no stack left. That thread writes a plain report (what, where, which thread, memory, the last 48
  things noted) into a buffer set aside for it, then a minidump, then the stack with names from `Loopblade.pdb` (built with `/Z7` and
  `/DEBUG`, optimised the same). Handled: unhandled exceptions, `std::terminate`, pure virtual calls, bad CRT arguments, `abort`.
  The process then ends with `TerminateProcess`, so Windows Error Reporting is not asked to send anything. Fail-fast crashes
  (heap damage detected by Windows) go straight to Windows and leave no report; the recovery marker still notices them.
* `crash::note` adds a line to `Crash reports\Loopblade log.txt` and to the ring the report prints: songs opened and saved, plug-ins
  opened, warnings, dropouts, freezes, the start-up time. Never from the audio thread.
* `App/Perf`: the audio thread only counts (`Engine::getLateBlocks`, a block that took longer to make than it lasts, and
  `takeWorstLoad`, both relaxed atomics). Frames come from the window's VBlank (its 60 Hz timer when there is none);
  memory from `GetProcessMemoryInfo` for Loopblade and each plug-in process. `Studio::measure` gathers it once a second.
* Start-up is timed from the process's creation (`GetProcessTimes`) to the first frame plus one turn of the message loop.
  `HostTest --startup` and `--crash` run the real program; `--test-crash N` and `--quit-after-start` exist for them.
