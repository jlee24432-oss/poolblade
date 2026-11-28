# Loopblade roadmap status

Audit of `LOOPBLADE_ROADMAP.md` against the code on 2026-11-26. No code was changed for this audit.

`[x]` done · `[~]` partly done (what is missing is said) · `[ ]` not started

Stack, for reference: C++20, JUCE 8, CMake + Ninja, MSVC, Windows. Source in `Source/App` (windows and pages), `Source/Core`
(the project model, saving, undo), `Source/Engine` (audio), `Source/Host` (plug-in hosting and sandbox), `Source/Social`.
Tests in `Tests/` (EngineTest, HostTest, WindowTest; full sweep `build-Release/final.ps1`).

## Before any phase: two things to settle

1. ~~No git.~~ Settled 2026-11-26: Git for Windows 2.56.1 is installed and Loopblade is a repository (branch `main`, first
   commit 7e5927f). Build output, test pictures, the stem model and the ASIO SDK are kept out by `.gitignore`.
2. ~~The AI bridge is on by default.~~ Settled 2026-11-27: the LivePilot bridge (`App/LivePilot.cpp`, port 9879, localhost
   only) is off by default for new installs. Settings from before then that never said either way keep it on, as the user
   asked (`Studio` writes `livePilot` = on into them once; WindowTest `LivePilot default` checks all three cases).

## Summary

| Phase | Done | Partly | Not started | Note |
|---|---|---|---|---|
| 0 Foundation | 8 | 0 | 0 | done 2026-11-26 |
| 1 Plugin sandbox | 10 | 0 | 0 | done 2026-11-26 |
| 2 FL side | 12 | 0 | 0 | done 2026-11-26 |
| 3 Ableton side | 10 | 0 | 0 | done 2026-11-26 |
| 4 Mixer + routing | 10 | 0 | 0 | done 2026-11-26 |
| 5 Browser + workflow | 8 | 0 | 0 | done 2026-11-26 |
| 6 Retro themes | 9 | 0 | 0 | done 2026-11-26 |
| 7 Controllers + LivePilot | 4 | 0 | 0 | done 2026-11-27 |
| 8 Claude inside | 15 | 0 | 0 | done 2026-11-27 |
| 9 Polish | 5 | 0 | 0 | done 2026-11-27 |

Counting each piano-roll sub-item and each built-in theme separately.

---

## PHASE 0 — Foundation check

- [x] Audio engine: play / stop / loop / record, tempo, time signature (n/4), metronome, count-in. `Engine/Engine.*`, `App/Studio.cpp`
- [x] Device selection: ASIO (Realtek ASIO filtered out: its driver hangs), WASAPI and DirectSound, buffer size, sample rate
  (JUCE device selector in Settings), latency shown, and "Use the lowest latency" tries every driver. `App/Studio.cpp` (AudioHost), `App/PageSettings.cpp`
- [x] Reconnect the interface automatically (Phase 0, 2026-11-26). A card missing at launch, or pulled out while in use, is
  watched for every two seconds (less often if it shows up but will not open) and used again when it is back. The stand-in
  is never saved as your choice, and picking another card by hand ends the wait. `App/Studio.cpp` (AudioHost::tryWantedDevice)
- [x] Versioned file format with migrations (Phase 0): files start `LOOPBLADE <version> <length> <crc>`; an older file is
  brought up to date one version at a time by `migrations()` before it is read, and a newer one is refused. Version 1 is
  still the only one, so the list is empty until the format first changes. `Core/ProjectIO.*`
- [x] Autosave + crash recovery: a recovery copy every 30 s (adjustable), three kept, "restore?" after a crash. Since Phase 0
  the last 30 undo steps are kept beside it, so the steps before a crash can still be undone. `Core/Document.*` (Recovery), `App/MainWindow.cpp` offerRecovery
- [x] Global undo/redo (200 steps, drags joined into one step, AI edits too), and since Phase 0 an undo history panel:
  Ctrl+H, right-click Undo or Redo, or "Undo history" in Ctrl+K. Click any step to go straight back (or forward) to it. `Core/Document.*` (jump), `App/MainWindow.cpp` (HistoryDialog)
- [x] Cancel while opening a song (Phase 0): the file is read, then its plug-ins open one at a time while the window stays live
  and the song before plays on; Cancel keeps that song. `App/Studio.cpp` (beginOpen, stepOpen, cancelOpen), `App/MainWindow.cpp` (OpeningDialog)
- [x] Export WAV (16/24/32f), FLAC, MP3, M4A; whole mix, mix + stems, or stems only; bar to bar. `App/MainWindow.cpp` RenderDialog, `Engine/Render.*`, `Engine/MediaEncoder.*`

**Done when** check: make, save, kill, reopen, recover, undo 20, export stems.
- EngineTest "recovery: made, saved, killed, reopened, recovered, and twenty steps undone": a song saved, more work autosaved,
  the program "killed" (no clean close), a new run finds the crash, brings back the work and its history, undoes 20 steps,
  and the saved file is untouched.
- WindowTest "foundation": stems exported (the mix and a file for each track), the history panel, opening with Cancel, and a
  pretend USB card plugged in, pulled out and replaced.
- Not tried by hand with a real crash or a real USB interface.
- Full sweep after Phase 0: engine 246 tests and plug-ins 34 of 34 (in-process and apart), CLAP and sandbox, all with 0 failures;
  window 10,980 checks with 0 failures. One sweep run had two problems that did not come back:
  - Loopcloud Drum crashed on damaged settings in-process. It passed on the rerun.
  - The song test's export once came out silent (HostTest line 1776). It passed in four reruns, including one with the new
    plug-in pre-opening switched off.
  - The song test's pack now holds 2 rendered tracks where earlier runs had 3. It is the same with pre-opening off, so it is
    not from this phase. Not yet explained.

## PHASE 1 — Plugin sandbox

- [x] VST3 hosting, and CLAP (`Host/Clap*`, ABI checked against the official headers). CLAP has never been tried with a real third-party CLAP plug-in.
- [x] Out-of-process sandboxing: each plug-in can run in its own process (`Host/Remote.*`, `App/PluginProcess.cpp`, `Host/Wire.*`).
  A crash shows "<name> crashed... it is being started again" and restarts it; a second crash within a minute switches it off.
  HostTest kills plug-in processes on purpose and checks the app lives on.
- [x] Sandbox modes per plug-in (Phase 1): as Settings says / its own process / the shared process / inside Loopblade. Set from
  "Runs: ..." in the Arsenal or a right-click on a plug-in, kept in plugins.xml; older files' "inside" still read.
  The shared process is one helper process that hosts several plug-ins, each on its own memory and pipe. It is started when
  first needed and ends with its last plug-in. A crash there takes the plug-ins in it (they start again), never Loopblade.
  `Host/PluginLibrary.h` (Sandbox, placeOf), `Host/Remote.cpp` (Process::join), `App/PluginProcess.cpp` (Msg::host)
- [x] Background scanner at 1000+ (Phase 1): HostTest --scan1000 scans 1,100 pretend plug-ins through a pretend scanner, some
  of which crash. It finished in 53 s, listed the 1,087, set the 13 crashing ones aside with a reason, and held the window's
  thread up at most 34 ms. The list is now written and the pages told at most twice a second during a scan, not after every
  file. `Host/PluginLibrary.cpp` (handleAsyncUpdate)
- [x] Plugin manager (Phase 1): your own tags, as many as you like (right-click a plug-in > Tags; the Tags button shows one
  tag's plug-ins; search finds tags), and hiding a plug-in (right-click > Hide; the Hidden filter shows them; songs that use it
  still open it), on top of favourites, search and the type groups. `App/PageHome.cpp`, `Host/PluginLibrary.*`
- [x] Internal plugin API: built-in devices and hosted plug-ins share one interface (`Engine/Device.h`; `Host/PluginDevice.*` wraps external ones).
- [x] Plugin MIDI output routed to another channel ("Send notes" on a rack row; every short MIDI message, so bend and CC too). `Engine/Engine.cpp`, `Channel::midiTo`
- [x] Pin plugin windows, positions per project (Phase 1): a Pin button in every plug-in window keeps it above every window,
  even another program's. Where each window was, and whether it is pinned, is kept with the song (`Project::editors`), not as
  an edit to undo, and it opens there again if that place is still on a screen. Works for plug-ins in their own process too
  (Msg::editorMoved, Msg::pinned). `App/Studio.cpp` (rememberEditor, PluginWindow), `App/EditorPanel.*`, `App/PluginProcess.cpp`
- [x] Plugin delay compensation across the graph, side-chains included (engine latency tests).
- [x] CPU per plug-in and per track (Phase 1): every device times its own processing on the audio thread (a clock read and an
  atomic store: nothing that waits) as a share of the block's time. The mixer shows each effect's share and each track's
  total (its effects plus the instruments playing into it); the rack shows each instrument's. `Engine/Device.h` (run, load),
  `App/Studio.cpp` (deviceLoad, trackLoad), `App/PageMixer.cpp`, `App/PageRack.cpp`

**Done when** check: a crashing plug-in cannot take down the app (HostTest --sandbox kills and freezes plug-in processes,
own and shared, while the song plays), and a 1000-plug-in scan finishes without freezing the UI (HostTest --scan1000).
Not tried by hand: a real crashing third-party plug-in, or a real library of 1000 plug-ins (the test uses pretend ones).

## PHASE 2 — FL side

- [x] Channel rack / step sequencer with per-note velocity, pitch, chance (probability), velocity range and release, and
  shift by moving notes. `App/PageRack.cpp`, `Core/Model.h` Note.
  Per-step pan (Phase 2): Alt-drag a lit step up (right) or down (left); Alt-right-click puts it back in the middle. A small
  bar in the step shows it. The row's menu has "Pan its steps": all in the middle, left-right, a little, spread, here and
  there. `Core/NoteTools.*` (stepPan, panSteps), `App/PageRack.cpp` (RackGrid)
- [x] Patterns: create, clone ("Double it"), rename, colour, delete, put in the playlist, save as MIDI.
- Piano roll (`App/PageRack.cpp` PianoRoll; the note logic is `Core/NoteTools.*`, tested on its own in `Tests/EngineNoteTools.cpp`):
  - [x] Draw / move / resize / delete, lasso, velocity lane plus range, chance and release lanes
  - [x] Ghost notes from other channels (drawn faintly)
  - [x] Split notes (Phase 2): "Draw: Cut" (or C) is a pair of scissors. A click cuts a note in two on the grid (Alt: exactly
    there). Tools > Chop cuts the chosen notes into grid steps.
  - [x] Per-note pan and slide (Phase 2): two new lanes, Pan and Slide. A note's pan holds for its instrument from that note
    on, gliding over 1 ms. A slide bends the pitch smoothly over the note's length, up to 12 semitones either way in the lane.
    It is sent as pitch bend, so the instrument's bend range must match the channel's "Slide range" (Tools menu, 2 by
    default). Both are kept in the song file (note fields 7 and 8). Pan is applied after the instrument, per sample; bend steps
    every 64 samples; nothing allocates. Chords pan and bend together, because a plug-in has one pitch wheel per channel.
    `Engine/Engine.cpp` (startNote, renderChannel), `Engine/Plan.h` (ChannelRt pans, Slide)
  - [x] Scale and key highlighting, and snap to scale (Phase 2): the "Key" button sets the song's key and switches the
    highlighting on (Alt+M). The key's rows are lighter, with its root in green and a mark on the keyboard. While it is on,
    new notes, chords and up/down moves keep to the key. Tools > Move into the key fixes notes already there.
  - [x] Chord detection (Phase 2): the names of the chords the notes make are along the top of the roll ("Cm", "G7", "F/A",
    "Dsus4", 19 kinds, a missing fifth allowed). Click a name to choose its notes.
  - [x] Chord and arpeggio stamps (Phase 2): "Draw: <chord>" (or H) adds a whole chord with one click, in any of 19 kinds.
    "How a chord is played" makes it an arpeggio instead: up, down or up-down, one grid step a note.
    Tools > Arpeggiate turns chords already drawn into arpeggios.
  - [x] Strum, humanise, quantise, legato (Phase 2): the Tools menu (and Alt+S, H, Q, L) works on the chosen notes, or all of
    them, which stay chosen. Quantise takes 25-100% strength. Humanise moves timing and velocity a little. Strum spreads
    chords up or down, keeping their ends. Legato makes each note last to the next. Each is one undo step.
  - [x] Chords of the key (Phase 2): Draw > Chords > "Of the key" stacks thirds from the scale (triads, sevenths, ninths),
    so every chord fits the song: in C minor a click on D gives Ddim.
- [x] Playlist: pattern, audio and automation clips on any lane. `App/PagePlaylist.cpp`
- [x] Unlimited mixer inserts (`MixTrack::fx` is a list).

**Done when** check: WindowTest "notes: drums, chords and the arrangement" does it with the mouse and keys, as a person would.
In a new song it clicks a kick, snare and hat pattern into the channel rack (14 steps) and pans a hat step with Alt-drag.
It lights C minor and draws four chords with the chord tool (each root lands in the key), then makes them legato and reads
their names along the top. It strums and undoes, cuts a note with the scissors and undoes, and draws pan and slide in their
lanes. It drops the pattern on the playlist through the same drop code a drag uses, plays the song, and hears notes from
all four instruments. The pattern goes through a song file and back unchanged.
Not tried by hand: a slide on a real plug-in. A plug-in's own pitch bend range must be set to match "Slide range".
Full sweep after Phase 2: engine 252 tests, host 34/34, apart 34/34, CLAP 84, scan1000 OK, sandbox 2,103, window 10,936
checks, song test exit 0 (its pack had 3 stems this time), all without failures.

## PHASE 3 — Ableton side

- [x] Session View grid (lanes × scenes), launch clips/scenes, launch quantization. `App/PagePlaylist.cpp` SessionGrid/SessionPage
- [x] Waveform previews on audio clips in Session View (same drawing as the playlist).
- [x] Follow actions (Phase 3): right-click a slot > Follow action.
  - Choose A and B from: nothing, again, next, previous, first, last, any, any other, stop.
  - Choose the chance of A, and when it happens: once round, or 1-16 bars.
  - The engine schedules the next launch on the exact beat, not on the launch grid, so a chain plays without a gap. It
    chooses with its own seeded random, so a song plays the same way each time.
  - Recording the session writes these launches into the playlist like any other.
  - A slot with an action shows an arrow. `Engine/Engine.cpp` (applyFollow), `Core/Model.h` (Follow, Clip::followA)
- [x] Record a Session performance into the arrangement ("Record to playlist"). `Studio::recordSession`
- [x] Toggle Session / Arrangement with Tab (Phase 3). From any other page, Tab goes to whichever of the two was last.
  `App/MainWindow.cpp` (keyPressed)
- [x] Warping: warp markers, tempo guessed for each file, and three modes (Phase 3 added Complex). The clip section's
  mode button offers Beats, Tonal and Complex.
  - Beats and Tonal are the existing WSOLA.
  - Complex is a phase vocoder (2048-point FFT, four times overlap). Each output hop reads the frame the song needs and
    gives it the phase the sound would have had there. The peaks carry the bins around them (phase locking), and the
    phases start again at each attack.
  - Everything is preallocated; the FFT is built when the first stretcher is made, never on the audio thread.
  - The test stretches and squeezes a two-note chord: both notes keep their pitch and level, with nothing in between.
  - `Engine/Stretch.cpp` (spectralFrame, renderSpectral)
- [x] Groove pool: grooves kept with the song, applied per pattern (timing, velocity, random). `App/PageGroove.cpp`, `Core/Groove.*`
- [x] Device racks (Phase 3): a Rack effect (in the effect list) holds up to 8 parallel chains and 8 macros.
  - Any effect of the track goes into a chain from its "..." menu: Put in a rack > Chain n, or "A new rack, with this in
    its first chain".
  - A chain with nothing in it plays the dry sound, which is how parallel compression is done.
  - The quicker chains are held back to the slowest, so they stay together, and the track's delay compensation counts
    the rack as its slowest chain.
  - Each chain has a level and an on switch (rack controls 9-24). Macros (controls 1-8) can be named, and each moves any
    number of controls, of this track's effects or instruments, from one value to another.
  - Members stay flat in the track's effect list, marked with their rack and chain, so saving, plug-in state, undo and
    merging work unchanged.
  - `Engine/Engine.cpp` (renderRack), `Engine/Plan.cpp`, `App/PageMixer.cpp` (rackChoice), `Core/Model.h` (MacroMap,
    DeviceModel::rack)
- [x] Clip envelopes (Phase 3): the clip section's Envelope button gives a pattern or audio clip its own automation.
  - It can move any control of the clip's instruments or its lane's track: faders, effects, rack macros.
  - Click adds a point, drag moves one, right-click removes it.
  - The envelope goes round with the clip (a pattern's length, or the audio loop), in the playlist and in session slots.
  - Arranged clips become automation clips when the song is compiled. Slots are followed from their launch beat.
  - `Engine/Plan.cpp` (envelopesOf), `Engine/Engine.cpp` (gatherMoves, partAt), `App/PageGroove.cpp`
- [x] Takes and comping (Phase 3): loop recording keeps takes with star ratings (Record and Vocals). Shift-drag across a
  kept take in the playlist, and just that part goes onto its lane, with short crossfades at the joints.
  - A whole take that gets cut into is first kept whole among the takes, so nothing is lost.
  - One undo takes it back. `App/Studio.cpp` (compTake), `App/PagePlaylist.cpp` (Drag::comp)

**Done when** check: WindowTest "session: jam, record, warp, racks, comping".
- It goes to the Session page with Tab and presses Record to playlist.
- It launches the beats and the chords from the grid. The beats move on to their second slot by a follow action and come
  back by another.
- It stops recording: the playlist holds A, B, A exactly a bar apart, and the chords with their envelope.
- It then drops a WAV of clicks at 100 BPM on the playlist, presses Find tempo, and plays it in a 120 BPM song. The
  clicks come every half second (24,000 samples, within 300).
- Engine tests cover the rest at the sample:
  - follow actions on the beat, by chance, and stop
  - envelopes in the playlist and in slots, round again with the clip
  - rack chains held together, levels, switches, macros, and saving
  - the complex mode at 60, 120 and 190 BPM
  - no allocation on the audio thread with a complex clip playing (the real-time test)
- Not driven by the mouse in a test:
  - the menus (follow action, rack, macro, envelope target): window tests cannot open pop-up menus, so the test sets
    those in the song
  - drawing envelope points
  - the Shift-drag of comping: `compTake` itself is tested, and undo with it
- None of it has been heard by ear.

Full sweep after Phase 3 (all exited 0):

| Test | Result |
|---|---|
| Engine | 256 tests, 0 failures |
| Apart | 34 of 34 plug-ins |
| CLAP | 84 checks |
| scan1000 | OK |
| Sandbox | 2,103 checks |
| Window | 11,192 checks, 0 failures |
| Song | exit 0; its pack had 2 stems this time, as noted under Phase 0 |
| Host | 33 of 34 in the sweep, then 34 of 34 on its own when run again |

The host miss was Loopcloud Drum. It crashed inside its own code while being given damaged saved settings, in the
in-process run only; Loopblade itself was not affected.

## PHASE 4 — Mixer + routing

- [x] Mixer: volume, pan, mute, solo, peak meters, LUFS, width and balance in Mixer Check (Phase 4 added the rest).
  - Width knob: every strip has one beside its pan. 0 is mono, the middle as it is, the right end twice as wide.
  - The track's sound is split into what both sides share (mid) and what differs (side). The side is scaled and the two
    are put back together, after the effects, gliding over 20 ms so a move does not click.
  - RMS: the meters show a blue mark for the average level (about 300 ms) under the peaks.
  - `Engine/Engine.cpp` (renderTrack), `App/PageMixer.cpp` (Strip)
- [x] Sends/returns (Phase 4: in any order). Drag a return strip left or right among the returns, or use its right-click
  menu, Move left / Move right. The order is the order of the tracks in the song. `App/PageMixer.cpp` (moveReturn)
- [x] Groups and folder tracks (Phase 4). A track that others go into shows a fold button.
  - Folded, the tracks inside it, at any depth, leave the mixer, and the button counts them ("+2").
  - The right-click menu has "Fold the tracks that go into it".
  - Kept with the song (`MixTrack::folded`).
- [x] Mono tracks (Phase 4): right-click a strip > Mono. Both sides become one after the effects, and the strip says MONO.
- [x] One-click side-chain (Phase 4 made it three clicks from nothing).
  - Right-click the bass strip, Duck under, the kick track. That puts a compressor on the bass set for ducking (-30 dB,
    6:1, 2 ms attack, 150 ms release) listening to the kick, or points the bass's existing compressor at it.
  - Right-clicking any effect's panel opens its menu too, so Side-chain from is also three clicks away.
  - `App/PageMixer.cpp` (duckUnder)
- [x] Volume-shaper ducking (a pumping effect in FX CORE; a duck shape in the velocity shaper).
- [x] Clip gain automation (Phase 4): Envelope > Clip gain on an audio clip draws its own loudness curve.
  - It acts like a fader: the top of the drawing is the clip as recorded.
  - It goes round with the clip's loop, and stacks on its fades.
  - A new target kind, `clipGain`, is allowed only in an audio clip's envelope.
  - `Engine/Engine.cpp` (renderLanes), `Engine/Plan.cpp` (gainPoints)
- [x] Mid/side mode on the stock EQ (Phase 4): a new control, Apply to: Stereo, Mid or Side.
  - Mid or Side filters only that part and leaves the other untouched.
  - EQs saved before it have no such control and work on both, as before.
  - `Engine/Effects.cpp` (Eq)
- [x] Automation (Phase 4 added writing): draw, curves (each point bends), learning from a MIDI knob, and writing it by
  moving controls.
  - The new Auto button in the top bar turns writing on.
  - While the song plays, every knob or fader moved by hand writes into its automation clip (made if there is none, as
    it stood until then). Each move replaces what the automation said since the last moment of that move, and the rest
    is left as it was.
  - Holding Shift while moving leaves the automation alone.
  - One undo step per move.
  - `App/Studio.cpp` (writeInto, writesNow), `App/MainWindow.cpp`
- [x] Freeze / flatten / bounce-in-place. `Engine/Freeze.*`, `App/Bounce.cpp`

**Done when** check: WindowTest "mixer: duck in three clicks, width, folds, returns, writing".
- It right-clicks the Bass strip, presses "Duck under (side-chain from)" and "Kick" in the real pop-up menus, counts
  three clicks, and finds the bass's new compressor listening to the kick.
- Playing the song, the bass track is at 0.004 just after each kick and 0.011 just before the next.
- The other way (right-click the compressor's panel, Side-chain from, a track) works too.
- The same test turns the width knob, picks Mono, folds and unfolds a bus, drags a return into another place, and
  writes three fader moves with Auto on (with Shift held, nothing is written).
- Engine tests check:
  - width 0, 1, 2 and mono at the sample
  - the EQ's Mid and Side modes on a sound that is half middle, half side
  - a clip gain curve going round with its loop
- Menus in window tests: the test now opens real pop-up menus and presses their items by name, through the items'
  accessibility handlers (`pickMenu`).
- Not heard by ear.

Full sweep after Phase 4, with no failures anywhere:

| Test | Result |
|---|---|
| Engine | 259 tests |
| Host | 34 of 34 plug-ins |
| Apart | 34 of 34 plug-ins |
| CLAP | 84 checks |
| scan1000 | OK |
| Sandbox | 2,103 checks |
| Window | 11,006 checks |
| Song | exit 0 |

## PHASE 5 — Browser + workflow

- [x] Sample browser (Phase 5 added the rest): about 31,800 samples indexed in place, searched by words, kind, bpm and key.
  - Collections: as many as you like, each with a name. A sample can be in any number of them.
  - Right-click a sample > Collections (tick to put it in or take it out, or New collection...). The Collection box shows
    only one. The ... menu renames or deletes them; the samples themselves stay.
  - Favourites is one collection; the favourites list from before is moved into it.
  - Kept in `sample-collections.txt` in the data folder.
  - At song tempo (on by default): a loop with a known tempo is heard at the song's tempo, stretched once, offline, with
    the same pitch.
  - `Core/SampleCollections.*`, `Engine/Stretch.cpp` (stretchedTo), `App/PageSamples.cpp`
- [x] Drag and drop from the browser onto tracks, pads, rack rows and plug-in slots. `App/Drops.cpp`
- [x] Sample and preset auditioning (click to hear).
- [x] Shortcut editing: every controller button can be remapped, with a Shift layer and scripts (`App/PanelButtons.cpp`,
  `App/PadScripts.*`). Phase 5 added keyboard shortcuts:
  - Settings > Keyboard lists every action with its key. Click one, then press the new key; Escape leaves it as it was.
  - Right-click: no key, or its own again.
  - A key taken from another action leaves that one with none, and says so.
  - Export writes them all to a JSON file; Import reads one back (a file that is partly wrong changes nothing).
  - The main window's keys now all go through this one table (`App/Shortcuts.*`, `MainComponent::buildShortcuts`).
    Arrows, Enter, Escape, Page up/down and Alt+number stay fixed, as they move around the screen.
- [x] Command palette, Ctrl+K. `App/Palette.*`
- [x] Multi-monitor (Phase 5): any section, or the samples browser, can go into a window of its own, for another screen.
  - Ways in: right-click its blade; the every-blade menu, also in the two-at-a-time accordion blades; the Window button on
    the browser; Ctrl+K "... in a window of its own"; or a key you set for the Mixer or the Rack.
  - The section's blade stays in the accordion, marked with a small window. Clicking it brings that window to the front.
  - Closing the window puts the section back.
  - The section is moved, not copied: a mixer or piano roll in another window is the same one, kept up to date with the
    song.
  - Where the main window is, the page it shows, and where each section's window is are saved with the song when it is
    saved, as `layout`, not as an edit to undo.
  - Opening the song puts them back, at once. A window whose screen is gone goes to a screen that is there.
  - `App/MainWindow.cpp` (detach, dock, currentLayout, applyLayout), `Core/Model.h` (WindowPlace)
- [x] High-DPI: JUCE scaling plus a "Size of everything" setting.
- [x] Templates: Empty, House starter, Bass starter, Homebrew starter.

**Done when** check: WindowTest "workflow: windows on other screens, kept with the song; keys; collections".
- With the House starter and the Rack (piano roll) in the main window, it right-clicks the Mixer's blade and chooses "In a
  window of its own" from the real menu.
- It puts that window on the last screen this computer has (this one has one), saves the song, sends the mixer home,
  starts an empty song, and opens the saved one. The mixer is back in its own window at exactly the same place, and the
  main window shows the Rack again.
- The window's close button puts the mixer back.
- The same test:
  - does it in the two-at-a-time accordion blades through the every-blade menu
  - uses the browser's Window button both ways
  - changes Undo to Ctrl+J in Settings > Keyboard by clicking and pressing (Ctrl+Z then does nothing, Ctrl+J undoes)
  - exports and imports shortcuts
  - hears a 100 BPM loop at 120
- Engine tests check collections, the stretch keeping 440 Hz at 440, and the layout through a song file.
- Not tried: a real second monitor (this computer has one screen), and choosing a file in Export/Import by hand.

Found on the way:
- Window tests leave a native file chooser open, and while it is in front pop-up menus close at once. The tests now close
  it first.
- Restoring a layout a moment after a song opened could change the page after the person had moved on, so it is done at
  once.

Full sweep after Phase 5:

| Test | Result |
|---|---|
| Engine | 262 tests, 0 failures |
| Host | 34 of 34 plug-ins |
| Apart | 34 of 34 plug-ins |
| CLAP | 84 checks |
| scan1000 | OK |
| Sandbox | 2,103 checks |
| Song | exit 0 |
| Window | 5 failures, all in the new workflow test |

In the long run, that test's menus closed as soon as they opened, because another window was in front. The test now brings
Loopblade to the front and gives a menu a moment to appear. Run again on its own, the window test passed with 0
failures. The sweep was not repeated: only the test changed.

## PHASE 6 — Retro UI themes

- [x] Theme engine (Phase 6, 2026-11-26). A theme is a JSON file in the Themes folder of Loopblade's data folder, one file
  per theme. The built-in ones are written there the first time, so they can be changed too. A theme sets:
  - colours by name (31 of them: accent, panel, text, frame, metal, rows, the backdrop...)
  - letters (the first of a list this computer has) and their size
  - knobs (ring, flat, pixel, chrome, dial), faders (slot, pixel, chrome, vintage), panels and buttons (glass, flat, pixel,
    bubble, brushed metal) and corners (cut, square, round)
  - a texture over the backdrop (scanlines, brushed metal, pixels, noise) and how strong it is
  - meters (bar, LEDs, blocks), scanlines over everything, readouts in hexadecimal, and a palette
  - how every other colour is brought into it: as it is, tinted, the nearest colour of the palette, or a shade of one phosphor.

  No colour is fixed in code any more. About 30 named colours replace the values that were written into the drawing, and
  every other colour (a page's own, a plug-in type's, a deck's, a hot cue's) goes through `col::themed` when it is drawn.
  `App/Theme.*`, `App/ThemeEditor.cpp`
- [x] Hot reload: the file of the theme in use is looked at once a second, and a change shows at once. A file with a mistake
  leaves the theme as it was and says what is wrong. `App/MainWindow.cpp` (timerCallback)
- [x] 8-bit / pixel ("Pixel"): every colour snaps to a 16-colour palette; pixel knobs, faders and panels, square corners, a
  pixel texture and block meters.
- [x] 90s tracker ("Tracker"): dark blue, monospace letters, flat panels, block meters, the clock in hexadecimal.
- [x] Y2K chrome ("Chrome"): light silver colours, chrome knobs and faders, round bubbly buttons.
- [x] Hardware rack ("Rack"): a brushed-metal backdrop, dial knobs with ticks, vintage fader caps, LED meters, an amber tint.
- [x] CRT terminal ("CRT" green and "CRT amber"): every colour a shade of one phosphor, scanlines over the whole window.
- [x] Theme editor, at the foot of Settings > Look, under the Theme choice:
  - every colour as a swatch: click opens a colour picker, right-click lets the theme work it out again
  - every style as a list, the tint and texture as sliders, the letters, the toggles, and the palette (add or remove colours)
  - what changes shows at once everywhere
  - Save writes the theme's file; Save as a new theme makes another; a built-in one can go back to how it came, and one of
    your own can be deleted (to the Recycle Bin). The Themes folder opens from there.
- [x] Track/clip palettes per theme: a theme's palette colours new tracks, channels, patterns and lanes. "Recolour tracks,
  channels, patterns and lanes from the palette" in the editor does it to the whole song as one step to undo.
  `Core/Model.cpp` (setPalette), `App/ThemeEditor.cpp` (recolourFromPalette)

How a switch works: the theme's colours are worked out again, then every control that was given a colour by hand is moved
from the old theme's colours to the new ones (`recolourTree`; a few keep the original colour beside them, `setThemedColour`).
The sections are made again at the next quiet moment. Sections in windows of their own come home first and go back out to
the same place, and windows that are not made again (House, Dubstep, the browser, the helper) are recoloured where they are.

**Done when** check: WindowTest "retro themes: switched live, nothing keeps the old colours".
- House (a plug-in window), the browser and the helper are opened in Blade, then every built-in theme is switched to while
  the program runs. There is no restart.
- In CRT, every page (with the browser and the helper open beside it) and House are checked pixel by pixel. Fewer than one
  pixel in a thousand may be a colour other than the phosphor's, and every one passed.
- Back in Blade, every page matches its picture from before the first switch (fewer than 1 in 200 pixels may differ).
- A theme file changed on disk shows within a second. A broken one changes nothing.
- In the editor it sets Knobs to Dial and picks a panel colour in the real colour picker; both show at once, and Save puts
  both in the file.
- It recolours the song from the Pixel palette and undoes it.
- Every built-in file reads back as it was written, and three broken theme files are refused with the reason.

Found on the way:
- A crash (heap corruption). Telling a window of its own to change its look makes JUCE put it on the desktop anew; with that
  window hidden and the colour picker open, the heap was damaged. Now only what is inside such windows is told.
- The plug-in type colours and the CD Blade's deck colours were worked out once, at start-up, so they kept the first
  theme's colours. In CRT the Arsenal showed pink and the CD Blade pink and cyan. They are worked out each time now.
- The sections are now made again only when no menu, picker or file dialog is open. A menu or a file dialog answers to the
  section that opened it, and that section would be gone.
- The long window test crashed with heap corruption in the themes check, but only on some runs. The cause was in the test.
  JUCE closes a colour picker (and pop-up menus) at once while another program is in front, as when someone works during
  the tests. The test went on using the closed picker. Corrected after the Phase 6 commit, during the Motion work:
  - The test now holds the picker only through safe pointers.
  - When the picker has closed, it sets the colour directly and says so in the log.
  - The tests also press Cancel on file dialogs left open by earlier checks, waiting for the dialog to appear first.
  - The heap is checked after every check.
- The same thing explains Phase 5's "menus close at once" in the mixer and workflow checks: they fail on runs where
  Loopblade is not the program in front. That is the test environment, not Loopblade.

Not covered:
- Plug-ins' own windows keep their own look: they are the plug-ins'.
- While the editor is open, a few controls that take their colour when they are made follow only on Save.
- In a tinted theme, raised panels come out a little more tinted than flat colours: the tint is applied twice there.
- The Pixel theme asks for the "Press Start 2P" font, then Fixedsys. This computer has neither, so Lucida Console is used.
  Nothing was downloaded.

Full sweep after Phase 6:

| Test | Result |
|---|---|
| Engine | 262 tests, 0 failures |
| Host | 34 of 34 plug-ins |
| Apart | 34 of 34 plug-ins |
| CLAP | 84 checks |
| scan1000 | OK |
| Sandbox | 2,103 checks |
| Song | exit 0 |
| Window | crashed in the themes check (see above) |

After the fixes, only the window test was run again, since the fixes touched only the window code and the tests. It passed
with 200 seconds of random use: 11,371 checks, 0 failures. The rest of the sweep was not repeated.

## Extra — Motion, smart automation (asked for 2026-11-26, between Phases 6 and 7)

Not in the roadmap. Asked for as "a smart automation engine that pushes the limits of sound design with ease".

- [x] What a control does, read from its name and its device (`motion::roleOf`): brightness, resonance, space, dirt,
  width, level, pitch, rate, envelope, pan, feedback, timbre, macro. "Mix" means space on a reverb, dirt on a distortion,
  width on a chorus and timbre on a synth. Switches, programs, modes, MIDI channels and bypass are never moved.
- [x] Shapes in time with the song for any one control: rise, fall, swell, sine, triangle, saw up and down, square, random
  steps, drift, Euclidean gate, side-chain pump and bounce. Each has a rate (1/32 to 4 bars, triplets and dotted), a depth
  and a curve, and can grow from nothing or speed up to four times as fast. A swinging shape stays inside the range
  instead of flattening at an end. Random ones come out the same for the same dice number.
- [x] Gestures, one click for a whole musical move over every fitting control of a track: Build, Drop, Wobble, Pump,
  Evolve, Glitch, Tension, Open up and Darken. At most two controls of each kind are moved (one fader, one pan, one pitch),
  and Motion never makes anything louder than it was set.
- [x] Sound design between two sounds: Take A and Take B and morph from one to the other, or Mutate and morph, which makes
  a new sound near this one (tone and timbre wander most, pitch least, loudness never) and morphs to it.
- [x] Everything becomes ordinary automation clips, on a "Motion:" lane for each control. They play on the same
  sample-accurate automation as always, show in the playlist and can be changed by hand.
  - A clip of the control that covers the span has its points there replaced. Its curve before and after the span stays
    as it was.
  - Clips of the control that only reach into the span give up the overlap.
  - Each press is one step to undo.
- [x] Where: the Mixer's new Motion tab (for the selected track), the Motion submenu of a strip's menu, and Ctrl+K
  ("Motion: Build" and the rest). The tab draws the shape about to be made over its span. The span is the loop, or 4, 8
  or 16 bars from the playhead.

How it works: `Core/Motion.*` is pure code (names to roles, shapes to points, gestures, mutate, morph, and placing moves
into a Project). `Studio::motionControls` lists a track's fader, pan, instruments and effects (plug-in switches and lists
left out), and `Studio::applyMotion` places the moves in one `doc.edit`. Nothing new runs on the audio thread.
`App/PanelMotion.cpp` is the tab and the menu.

**Checked by:**
- EngineTest "motion: ..." (6 tests, 4,495 checks): roles from names; every shape's timing, range and determinism; a
  Euclidean five of eight; gestures choosing the right controls and never raising loudness; mutate and morph end points;
  placing, splicing and overlap; kept in a song file.
- EngineTest "a pump made by Motion ducks a tone on every beat": rendered, the tone is under 60% of its level just after
  each beat and full again by the end of it.
- WindowTest "motion: automation made for you":
  - Wobble on the Bass track from the tab moves only Bass controls, and one undo takes it all back.
  - Build from the strip's real menu, and Pump from Ctrl+K.
  - A pump shape on the fader never goes above where the fader was set.
  - Mutate and morph on the Bass synth moves 13 controls.

Full sweep after Motion:

| Test | Result |
|---|---|
| Engine | 268 tests, 0 failures |
| Host | 33 of 34 plug-ins: Loopcloud Drum crashed in its own process on the damaged-state step (it passed in Apart and in the Phase 6 sweep) |
| Apart | 34 of 34 plug-ins |
| CLAP | 84 checks |
| scan1000 | OK |
| Sandbox | 2,103 checks |
| Song | exit 0 |
| Window | crashed in the themes check: the colour-picker bug in the test, explained under Phase 6 |

After the test was corrected, only the window test was run again, with 200 seconds of random use: 11,173 checks and 1
failure. That failure was in the freezing check: the engine still said it was playing just after a press of Play during
a freeze. It is the stale `isPlaying` noted in Phase 3, is not touched by Motion, and has not been seen in other runs.
The themes check was run once more on its own after the last test change: 246 checks, 0 failures.

Not covered: none of it has been heard by ear. Plug-ins' parameters are read from their names, so a plug-in that names
its cutoff oddly is not recognised; the control list in the tab shows what each one was read as.

## PHASE 7 — Controllers + LivePilot

- [x] MIDI learn: right-click a control → "Learn from a MIDI knob", then turn a hardware knob. Plug-in parameters too.
  A MiniLab's knobs and faders can be taught like any other.
- [x] MiniLab 3 profile (Phase 7, 2026-11-27). Its ports are recognised by name. "Minilab3 MIDI" gets the new "MiniLab 3"
  role, and its MCU/HUI port the Mackie role:
  - Pads (channel 10, notes 36–51): pad n plays channel n of the channel rack, at that channel's own pitch, whatever
    channel is selected. Recorded like keys.
  - Keys, mod wheel and touch strips: the selected instrument, as before.
  - Eight knobs: the macros of a rack on the selected channel's track (or the selected track), else the selected
    instrument's main controls.
  - Four faders: the volumes of the first four tracks.
  - Main encoder: next or previous channel. With Shift: pattern. Press: open the plug-in. Shift-press: song or pattern.
  - Shift and the pads: play, stop, record and loop, through its MCU/HUI port as a Mackie surface.
  - The CCs and notes were checked on the user's own MiniLab during the PUNCH-12 work (2026-11-22). Not tried on the
    hardware in Loopblade itself, and the encoder's turning direction is from Arturia's usual relative mode, not checked.
  - Code: `App/Surfaces.*` (role, handleMiniLab), `Engine::padIn` (pads go straight into the engine's lock-free queue
    and are mapped to the rack's order on the audio thread, so a pad costs no more than a key), `Studio::macroKnob`.
- [x] Control-surface API: the LivePilot bridge answers the same commands LivePilot sends to Live (about 60 named commands,
  `App/LivePilot.cpp`), tested with the real LivePilot MCP server. Mackie-style surfaces too (`App/Surfaces.*`).
- [x] OSC (`App/Osc.*`, JUCE's own OSC module). Off until it is turned on in Settings > MIDI:
  - It listens on one UDP port (9000 unless changed), on this computer alone unless "from other devices on the network"
    is ticked.
  - Addresses: play, stop, record, loop, tempo, track volume, pan, mute and solo, master volume, pads, notes on a channel,
    scenes, the eight knobs, any device control, selecting a track or channel, Motion's gestures, undo and redo. The full
    list is in the settings section.
  - It answers on another port, if one is given, with playing, tempo and the beat.
  - Messages are handled on the window's thread, as clicks are, so every change is a step to undo.

**Done when** check: WindowTest "controllers: MiniLab 3 pads, LivePilot, OSC" (208 checks).
- With the Chords channel selected, the MiniLab's first pad plays the first channel of the rack (the kick) at the kick's
  own pitch; its keys and mod wheel still go to the selected instrument.
- Over the wire, as LivePilot talks to Live: start_playback (the song plays), set_track_volume to 0.4 (read back as 0.4
  through get_track_info), stop_playback (the song stops).
- The MiniLab's knobs move a rack's macros, its second fader the second track, its encoder the channel, and Shift-pads
  on its MCU/HUI port play and stop.
- OSC from another program on this computer sets the tempo, a track's volume and mute, a macro, plays and stops, runs a
  Motion gesture and undoes it, and ignores what it does not understand. The answers port hears playing, the tempo and
  the beat.
- EngineTest "controllers: pads play the channel rack": the second pad plays the second channel at its pitch with the
  third selected; a pad with no channel plays nothing; keys still play the selected channel.

Found on the way:
- The plan keeps channels in the order MIDI flows between them, not the rack's order, so the first pads played the wrong
  channels. The plan now also keeps the rack's order.
- OSC's "playing" answer was only sent when the state changed between two of its checks, so a song started before the
  first check was never reported. The first check now always tells.
- Adding the pad to each queued MIDI event made the engine's built-in queue larger. HostTest --clap, which keeps engines
  on the stack, then crashed with a stack overflow before printing anything. The pad now sits in a spare byte, and a
  compile-time check keeps the event at 16 bytes.
- The freezing check sometimes failed because "is it playing" was still true from an earlier check: the window test has
  no audio thread to update it. It now stops, and lets the engine run twice, before freezing. The same thing caused the
  single failure noted after Motion.

Full sweep after Phase 7:

| Test | Result |
|---|---|
| Engine | 269 tests, 0 failures |
| Host | 34 of 34 plug-ins |
| Apart | 34 of 34 plug-ins |
| CLAP | no output: the stack overflow above |
| scan1000 | OK |
| Sandbox | 2,103 checks |
| Song | exit 0 |
| Window | 11,220 checks, 1 failure (the freezing check above) |

After the two fixes, the engine tests (269, 0 failures), HostTest --clap (84 checks, 0 failures; it still ends with the
AMD driver's access violation after printing, as before) and the window test with 200 seconds of random use (11,216
checks, 0 failures) were run again. Host, Apart, scan1000, Sandbox and Song were not repeated: the event's size is back to
what it was when they passed.

Not covered: no real MiniLab was plugged in for this phase, and no phone or tablet was tried over the network (only
another program on this computer).

## PHASE 8 — Claude inside Loopblade

Done 2026-11-27.

### 8a. MCP server
- [x] Loopblade runs its own MCP server (`App/McpServer.*`). It speaks MCP over Streamable HTTP: JSON-RPC posted to
  `http://127.0.0.1:9880/mcp`.
  - It handles initialize (versions 2025-11-25, 2025-06-18, 2025-03-26 and 2024-11-05), tools/list, tools/call and
    ping, and gives each client a session.
  - It is off by default, with a switch, a port and the connect command in Settings > AI:
    `claude mcp add --transport http loopblade http://127.0.0.1:9880/mcp`.
  - It listens on 127.0.0.1 only. It refuses requests with a web page's origin, or a host name other than this
    computer's (DNS rebinding), with 403.
  - Tools run on the window's thread, as clicks do, and the server waits for them.
- [x] Read tools: get_project_info (tempo, signature, key, playing, loop, tracks by track_index, scenes, selection),
  get_track, list_clips, get_notes, list_plugins (built-in and installed), get_device_parameters, get_mixer.
- [x] Write tools: create_track (MIDI with any instrument, or audio), create_clip (arrangement or session), write_notes,
  edit_notes, load_plugin, set_parameter, set_volume_pan, set_track (name, colour, mute, solo), delete_track,
  add_automation (points, or one of Motion's shapes), motion_gesture, sidechain, set_tempo, set_key. Also transport
  (play/stop) and launch (clip or scene).
  - Most forward to the tested LivePilot commands (`App/AiHub.cpp`), with JSON Schemas and plain descriptions written
    for an AI.
- [x] Every AI request is one undo step labelled "AI: <what>" (`Document::openGroup`/`closeGroup`). While a request's
  tool runs, every edit joins its step, whatever the edit calls itself.
  - A Copilot request is labelled with what the person typed.
  - An MCP session's calls within 20 seconds of each other are one request, labelled after its first change.
  - An edit of your own in between starts a new step.
- [x] Permission levels, in Settings > AI: read only, ask before each change (the default), or full control. "Ask"
  shows a dialog with three answers: Allow, Allow the rest (of this request), and Don't. Closing it means no.
- [x] Action log: every tool any AI used, with source (Copilot, or "MCP: <client>"), what it did and the outcome
  (done, failed, refused, denied). Shown under Actions in the Copilot panel.

### 8b. Built-in chat panel
- [x] The Copilot panel (`App/PanelCopilot.cpp`):
  - It opens with the AI button in the top bar, F4, or Ctrl+K "Copilot".
  - It sits at the right of the window, or in a window of its own (Window button).
  - The conversation lives in Studio (`App/AiChat.*`), so closing the panel or switching theme keeps it.
- [x] Claude through the Anthropic Messages API, over HTTPS (C++ has no official SDK):
  - Model `claude-opus-5-5` by default; Sonnet 5.5 and Haiku 5.5 can be chosen in Settings.
  - `anthropic-version: 2026-10-21`, effort medium, and a manual tool loop. Each answer is kept unchanged in the
    history, and all tool results go back in one message.
  - Busy (429/529) and server errors are retried, following retry-after.
  - Server-side refusal fallbacks (`fallbacks: "default"`) are on.
  - The API key is kept in Windows Credential Manager (`App/Secrets.*`, for this Windows user), never in a song, the
    settings or a log.
- [x] A model on this computer through an OpenAI-style endpoint, LM Studio's by default (`http://localhost:1234/v1`),
  fully offline. With no model named, it asks the server which one is loaded.
- [x] The chat uses the same tools and permissions as the MCP server (AiHub).
- [x] Context: each request carries where things stand (song, tempo, key, playing, loop, every track by index) and
  what is selected (channel and its instrument, mixer track and its effects, pattern).
- [x] Low-CPU mode: while the audio's CPU is above a limit (75% unless changed in Settings > AI), nothing is sent and
  the panel says it is waiting. The request goes on when it calms down.

### 8c. Learning modes
- [x] Teach me: the AI does at most one change per message and explains it, then it is the person's turn. A second
  change in the same message is refused by Loopblade itself, not only asked for in the prompt.
- [x] Just do it: it makes the change and answers in one line.
- [x] Quick actions under the chat: Suggest chords for this clip, Make a drum pattern in this style, Why is my mix
  muddy?, Organize and color my tracks, Set up sidechain from kick.

**Done when** check: WindowTest "copilot: a bassline typed, played, undone; MCP" (206 checks).
- "make a 4-bar disco bassline in A minor on a new track" is typed in the Copilot's box and sent with Enter.
- A local server stands in for Claude, answering with the tool calls a model makes. It checks every request has the key,
  the API version, the model, all the tools and the song's context.
- Then: a new track "Disco bass" with a four-bar clip from bar 1 holding 32 notes, every one in A minor.
- Soloed, it sounds when the song plays (the rendered audio peaks above silence).
- One Ctrl+Z, the real key press, takes away the track, the clip and the notes: the step was "AI: make a 4-bar disco
  bassline in A minor on a new track".
- The same test:
  - Teach me refuses a second change.
  - The Allow dialog appears and is answered both ways.
  - Low-CPU mode holds the request back while the CPU reads 95%.
  - A stand-in LM Studio is asked which model is loaded, then used with tools.
  - The Credential Manager round trip works (a test entry, deleted after).
- The MCP server, over raw HTTP as a client talks to it:
  - initialize echoes the client's protocol version and gives a session.
  - The notification is accepted (202), every tool is listed with its schema, and get_project_info reads.
  - create_track and set_volume_pan are one undo step.
  - Unknown tools and methods get JSON-RPC errors, a web page's origin gets 403, and GET gets 405.
  - In read-only mode, changes are refused.
- EngineTest "document: a group of edits is one step to undo".

Found on the way:
- An MCP session's step to undo was named after its first call even when that call only looked ("AI: get project
  info"). It is now named after the first change.
- The AI button made the top bar too full in the smallest window, 1000 pixels wide: a check found a button squeezed
  under 40 pixels. Below 1180 pixels, the Bluetooth button now steps aside, as Info and Help already did. Pairing is
  also in Settings > Controller.

Full sweep after Phase 8:

| Test | Result |
|---|---|
| Engine | 270 tests, 0 failures |
| Host | 33 of 34: Loopcloud Drum crashed in its own process on the damaged-state step, as once before; it passed in Apart |
| Apart | 34 of 34 plug-ins |
| CLAP | 84 checks |
| scan1000 | OK |
| Sandbox | 2,103 checks |
| Song | exit 0 |
| Window | 11,303 checks, 1 failure: the squeezed top-bar button above |

After the fix, the check that failed was run again on its own: 460 checks, 0 failures. The sweep was not repeated.

Not covered:
- No real Claude was asked: there is no API key on this computer, and asking would cost money. Everything on
  Loopblade's side of the wire is tested, but how well a real model chooses notes is not.
- No real LM Studio model was run. LM Studio is installed but its server was not running, and loading a model would
  have taken much of the computer while Live may be open.
- The LivePilot bridge (port 9879) was still on by default, as the audit found. The new MCP server is off by default.
  Settled after Phase 9: the bridge is off by default for new installs, and kept on for the user's own.

## PHASE 9 — Polish + stability

Done 2026-11-27. There is no "Done when" for this phase, so each item was checked on its own, by running the real program
where it mattered.

- [x] **Crash reporter**, local only. `App/CrashLog.*`, installed first thing in `App/Main.cpp`. When Loopblade itself
  crashes, a thread made for this at the start writes a report anyone can read: what happened, where (the program, or a
  plug-in's own code), which thread, memory, the last 48 things Loopblade did, and the calls that led there with the
  names of the functions and lines. A minidump for a debugger goes beside it. Both go in `<data folder>/Crash reports`.
  - Handled: bad memory access, stack overflow, C++ exceptions nothing caught, `std::terminate`, pure virtual calls, bad
    runtime arguments, `abort`.
  - The program then ends itself quietly, so Windows Error Reporting is not asked to send anything. Nothing is uploaded,
    ever.
  - The next start says what happened and offers to show the report, once.
  - The same folder keeps `Loopblade log.txt`: songs opened and saved, plug-ins opened, warnings, dropouts, freezes, the
    start-up time. Ctrl+K > "Crash reports and the log" opens it.
  - The Release build now has symbols (`/Z7`, `/DEBUG`; still optimised the same) so reports can name functions.
- [x] **Performance profiling pass.** `App/Perf.*` measures while Loopblade runs:
  - frames a second from the screen's refreshes, and freezes over a tenth of a second;
  - audio dropouts, counted on the audio thread with two relaxed atomics in `Engine::process` (a block that took longer
    to make than it lasts, and the slowest block);
  - memory for Loopblade and for each plug-in process;
  - the start-up time.

  Ctrl+Shift+P, or a click on the CPU figure, shows them in a box; the bottom bar shows dropouts when there are any. The
  pass itself is WindowTest's "polish" check: every blade in turn while the sample song plays on a stand-in sound card
  thread at 5.3 ms blocks, then three more rounds of opening the song and visiting every blade. Results are below. It
  found nothing that needed fixing. The one spot over a frame, opening Record for the first time (about 40 ms to list
  the sound card's inputs), stays as it is.
- [x] **Automated tests for save/load, undo and the audio graph**, as the audit found. Added for this phase: the sample
  song saved and read back exactly, valid, and played (EngineDemo), the five crashes (`HostTest --crash`), and start-up
  (`HostTest --startup`). Both HostTest checks are now in the full sweep.
- [x] **Startup under 5 s with plug-ins cached: 1.7 s.** `HostTest --startup` starts the real program four times with a
  list of 34 plug-ins already made, and reads its time from the log (from Windows making the process to the first
  frame, plus one turn of the message loop). The first start in a new folder took 2.3 s; the next three took 1.65 to
  1.67 s. About 0.7 s is opening the sound card and setting up, and 0.7 s is building the window. Started once with a
  copy of the user's real 31,800-sample index, it took 1.8 s.
- [x] **Onboarding.** The first-launch tour was already there (now 40 stops). Its last stop points at the new **Sample
  song** tile on Home, also in Ctrl+K and Help. `Core/Demo.*` builds it from code, 124 bpm in A minor, using only
  built-in sounds:
  - The FL side: step patterns with swing, a chance and a pan on single steps, a bassline that slides from chord to
    chord, and 32 bars of playlist with automation clips on the chords' filter.
  - The Ableton side: five scenes; follow actions that play a fill every fourth bar; a breakbeat recorded at 96 bpm
    (written by code, the same file every time) warped to 124; a clip envelope in the breakdown; a rack on the lead with
    a clean and a dirty-echo chain and two macros, Grit and Echo. There are also a return reverb, a side-chain and
    locators.
  - It opens as a new unsaved song, so saving asks where and the sample itself never changes. A box lists what to try,
    with Play it.

Full sweep after Phase 9:

| Test | Result |
|---|---|
| Engine | 272 tests, 0 failures |
| Host | 33 of 34: Loopcloud Drum crashed in its own process on the damaged-state step, the third time; it passed in Apart |
| Apart | 34 of 34 plug-ins |
| CLAP | 84 checks |
| scan1000 | OK |
| Sandbox | 2,103 checks |
| Crash on purpose | 48 checks, 0 failures: all five kinds of crash left a full report and a minidump |
| Start-up | 11 checks, 0 failures: 2.26 s new, 1.66 to 1.67 s with the plug-ins known |
| Song | exit 0 |
| Window | 11,528 checks, 3 failures: the tour check pressed the Help blade's own Next instead of the tour's (a test fault, below) |

The tour check was fixed and run again on its own: 384 checks, 0 failures. The sweep was not repeated.

The profiling pass, from that sweep:

| | |
|---|---|
| Frames | 61 a second; no freeze over 100 ms during the pass |
| Slowest blade to draw | Serrated Blade, 15.5 ms (the others 9 to 14 ms) |
| Longest the window was held up | 16 ms (Settings) |
| Audio | 3,184 blocks of 5.3 ms, 0 late; the slowest used 12% of its time |
| Memory | 475 MB before the pass, 489 MB after it, 466 MB after three more rounds: nothing piles up |

Fixed along the way:
- A stack overflow's report stopped inside thousands of identical calls before reaching where they began. Repeated
  calls are now one line with a count.
- An exception's "Where" was Windows' own `KERNELBASE.dll`, which only raised it. A "Caused in:" line now names the first
  code that is Loopblade's own or a plug-in's, and the notice uses that.
- The frame counter read 0 in the test window, which sits off every screen, where Windows sends no refreshes. It now
  falls back to the window's own 60 Hz timer.
- With the tour one stop longer, the check pressed the Help blade's "Next" button, not the tour's. It now looks in the
  open dialog first.

Not covered, honestly:
- Some crashes cannot be caught from inside: Windows ends a program on its own when it finds damaged memory. Those leave
  no report, though the "did not close properly" notice still appears. Whether Windows itself reports a crash is a
  Windows setting, not Loopblade's.
- The 90 freezes counted before the pass (the longest 7.6 s) were during the hour of earlier checks, which open
  plug-ins, file choosers and dialogs on purpose. They are not ordinary use, and were not looked at one by one.
- The sample song has not been heard by ear; the tests check it is loud enough, not clipped, and that the break lands on
  the beat.
- The start-up test opens a Loopblade window on the screen for a moment, four times.

---

## Where things stand

Every phase, 0 to 9, is done (Phases 7 to 9 on 2026-11-27), and Motion (smart automation) was added after Phase 6 at the
user's request. The roadmap has nothing after Phase 9.

AI access is off by default for new installs: the MCP server, and since 2026-11-27 the LivePilot bridge too (kept on for
the user's own settings). Not done anywhere: anything heard by ear, a real Claude or LM Studio model, a real MiniLab or phone OSC.
