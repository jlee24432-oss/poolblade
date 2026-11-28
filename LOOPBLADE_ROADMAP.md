# LOOPBLADE ROADMAP

> **Loopblade** = FL Studio + Ableton Live in one DAW.
> FL's pattern/step-sequencer speed + Ableton's Session View and warping,
> built as a **plugin sandbox** (almost everything is a plugin),
> wrapped in **retro UI themes**, with **Claude built in**.

---

## INSTRUCTIONS FOR CLAUDE CODE (read first)

1. **Audit before building.** Scan the whole repo. For every checklist item below, mark it:
   - `[x]` already done
   - `[~]` partly done (say what's missing)
   - `[ ]` not started
   Write the result to `ROADMAP_STATUS.md` and show it to me **before changing any code**.
2. **Keep the existing stack.** Use the language, frameworks, folder layout and naming that Loopblade already has. Don't switch frameworks or rewrite working systems unless I approve it.
3. **One phase at a time.** Finish a phase, run its **Done when** checks, commit, update `ROADMAP_STATUS.md`, then stop and give me a short summary before starting the next phase.
4. **Teach as you go.** For each feature, give me a 2–3 line plain-language explanation of how it works and which files hold it. I'm learning the codebase, not just collecting features.
5. **Never break the audio thread.** No memory allocation, locks, file I/O or logging on the real-time audio thread. Use lock-free queues to talk to it.
6. **Everything is undoable**, including actions taken by AI.
7. Target **Windows first** (ASIO). Keep platform-specific code isolated.

---

## PHASE 0 — Foundation check

- [ ] Audio engine: play / stop / loop / record, tempo, time signature, metronome
- [ ] Audio device selection (ASIO preferred, WASAPI fallback), buffer size, sample rate, latency display
- [ ] Reconnect the audio interface automatically if it was missing at launch
- [ ] Project save / load (versioned file format with migrations)
- [ ] Autosave + crash recovery ("Restore unsaved session?" on next launch)
- [ ] Global undo / redo history (with an undo history panel)
- [ ] Cancel button while loading a project
- [ ] Export: WAV / MP3 / FLAC, full mix + stems per track

**Done when:** I can make a project, save it, kill the app, reopen it, recover it, undo 20 steps and export stems.

---

## PHASE 1 — Plugin sandbox (Loopblade's core)

Everything is a plugin: instruments, effects, MIDI tools, even built-in devices.

- [ ] VST3 hosting (+ CLAP if the stack allows)
- [ ] **Out-of-process plugin sandboxing:** plugins run in separate host processes, so a crashing plugin shows a "plugin crashed — reload?" message instead of killing Loopblade
- [ ] Sandbox modes per plugin: shared process / own process / in-process (for low-latency trusted plugins)
- [ ] Background plugin scanner that never freezes the UI, handles 1000+ plugins, blacklists plugins that crash during scanning, and offers a rescan button
- [ ] Plugin manager: favorites, tags (unlimited, user-defined), search, hide
- [ ] Internal plugin API so Loopblade's own devices (EQ, comp, sampler etc.) are built the same way as third-party plugins
- [ ] Plugin MIDI output (incl. pitch bend + CC) can be routed to other tracks
- [ ] **Pin plugin window** (always on top) + remember window positions per project
- [ ] Plugin delay compensation (PDC) across the whole graph
- [ ] CPU meter per plugin and per track

**Done when:** a deliberately crashing test plugin can't take down the app, and a 1000-plugin scan finishes without freezing the UI.

---

## PHASE 2 — The FL side (patterns + fast beatmaking)

- [ ] Channel rack / step sequencer (per-step velocity, pan, pitch, shift, probability)
- [ ] Patterns: create, clone, rename, color; patterns can be placed in the arrangement
- [ ] Piano roll:
  - [ ] Draw / move / resize / delete, velocity lane
  - [ ] **Ghost notes** from other channels
  - [ ] **Split notes (scissors tool)**
  - [ ] **Per-note pitch / slide / glide**
  - [ ] Scale + key highlighting and snap-to-scale
  - [ ] **Chord detection** (shows chord names above the notes)
  - [ ] Chord + arpeggio stamp tools
  - [ ] Strum, humanize, quantize, legato tools
- [ ] Playlist-style arrangement where patterns, audio clips and automation clips all live on any track
- [ ] Unlimited mixer inserts

**Done when:** I can program a full drum pattern + chords in the channel rack/piano roll and drop it into the arrangement.

---

## PHASE 3 — The Ableton side (Session View + warping)

- [ ] Session View clip grid (tracks × scenes), launch clips/scenes, launch quantization
- [ ] **Waveform previews on audio clips in Session View**
- [ ] Follow actions (next, random, any, with chance %)
- [ ] Record Session View performances into the arrangement
- [ ] Toggle between Session and Arrangement with one key (Tab)
- [ ] Warping / time-stretch modes (beats, tones, complex), warp markers, auto tempo detection
- [ ] Groove pool (apply swing/groove templates to clips)
- [ ] Device racks: chain plugins, parallel chains, **8+ macros** mapped to any parameter
- [ ] Clip envelopes (per-clip automation)
- [ ] **Takes / comping** (record multiple takes, pick the best parts)

**Done when:** I can jam in Session View, record that jam into the arrangement, and warp a sample to project tempo.

---

## PHASE 4 — Mixer + routing (where both DAWs annoy people)

- [ ] Mixer: volume, pan, mute, solo, meters (peak + RMS/LUFS), stereo width
- [ ] Sends/returns, and **return tracks can be dragged into any order**
- [ ] Group tracks / folder tracks
- [ ] Mono tracks option
- [ ] **One-click sidechain:** right-click any compressor/gate → "Sidechain from…" → pick a track. Done.
- [ ] Built-in volume-shaper ducking (LFO-tool style) as a lighter alternative to sidechain compression
- [ ] **Clip gain + clip gain automation** on audio clips
- [ ] Mid/side mode on the stock EQ
- [ ] Automation lanes: draw, curves, record, and a **modifier key to temporarily disable automation recording**
- [ ] Freeze / flatten / bounce-in-place

**Done when:** sidechaining a bass to a kick takes 3 clicks or fewer.

---

## PHASE 5 — Browser + workflow

- [ ] Browser with **unlimited collections/tags** (not capped at 7), search, preview at project tempo
- [ ] Drag-and-drop from the browser onto tracks, pads, or plugin slots
- [ ] Sample + preset auditioning
- [ ] **Full keyboard shortcut editor** (user-remappable, exportable)
- [ ] Command palette (Ctrl+K: type any action by name)
- [ ] **Real multi-monitor support:** detach mixer, piano roll, browser, plugins to other screens; layout saved per project
- [ ] 4K / high-DPI scaling
- [ ] Project templates

**Done when:** I can put the mixer on monitor 2 and the piano roll on monitor 1, close the project, reopen it, and the layout is back.

---

## PHASE 6 — Retro UI themes

- [ ] Theme engine: colors, fonts, textures, knob/fader styles, all loaded from theme files (JSON or similar), no hardcoded colors
- [ ] Hot-reload themes while the app is running
- [ ] Built-in themes (examples; use originals, no copied branding):
  - [ ] **8-bit / pixel** (chunky pixel fonts, limited palette)
  - [ ] **90s tracker** (dark blue, monospace, hex-style readouts)
  - [ ] **Y2K chrome** (glossy metal, bubbly buttons)
  - [ ] **Hardware rack** (brushed metal, LEDs, VU meters)
  - [ ] **CRT terminal** (green/amber phosphor + optional scanlines)
- [ ] Theme editor inside the app
- [ ] Track/clip color palettes per theme

**Done when:** I can switch themes live with no restart and nothing in the UI keeps the old colors.

---

## PHASE 7 — Controllers + LivePilot

- [ ] MIDI learn for any parameter (click a knob, twist a hardware knob, done)
- [ ] Controller profile for the **Arturia MiniLab 3** (pads → drum rack/channel rack, knobs → macros, transport)
- [ ] Generic control-surface API, so **LivePilot** can control Loopblade like it controls Ableton
- [ ] OSC support

**Done when:** MiniLab 3 pads play the channel rack, and LivePilot can start/stop transport and change a track's volume.

---

## PHASE 8 — Claude inside Loopblade (the killer feature)

### 8a. MCP server (lets any AI control Loopblade)
- [ ] Loopblade runs a local **MCP server** (localhost only, off by default, toggle in settings)
- [ ] Read tools: get project info (tempo, key, tracks), list clips, read notes in a clip, list plugins + parameters, get mixer state
- [ ] Write tools: create track, create clip, write/edit notes, load plugin, set parameter, set volume/pan, add automation, set tempo, launch clip/scene
- [ ] **Every AI edit is grouped into one undo step** labelled "AI: <what it did>"
- [ ] Permission levels: read-only / ask before each edit / full control
- [ ] Action log panel showing everything the AI did

### 8b. Built-in chat panel
- [ ] Dockable "Copilot" panel inside Loopblade
- [ ] Backends:
  - [ ] **Claude** via the Anthropic API (API key stored in Windows Credential Manager, never in project files)
  - [ ] **Local model** via LM Studio's OpenAI-compatible endpoint (e.g. Gemma), fully offline
- [ ] The chat panel uses the same MCP tools, so Claude can actually edit the project
- [ ] Context awareness: knows the selected track/clip/plugin
- [ ] Low-CPU mode: pause AI requests while the CPU meter is high so audio never glitches

### 8c. Learning modes
- [ ] **"Teach me" mode:** the AI explains each step, then lets me do the next one myself (take turns)
- [ ] **"Just do it" mode:** the AI makes the change and shows a one-line summary
- [ ] Quick actions: "suggest chords for this clip", "make a drum pattern in this style", "why is my mix muddy?", "organize and color my tracks", "set up sidechain from kick"

**Done when:** I can type "make a 4-bar disco bassline in A minor on a new track" and it appears, plays, and undoes in one Ctrl+Z.

---

## PHASE 9 — Polish + stability

- [ ] Crash reporter (local log file, nothing uploaded without asking)
- [ ] Performance profiling pass (UI frame rate, audio dropouts, memory)
- [ ] Automated tests for project save/load, undo, and the audio graph
- [ ] Startup time under 5 seconds with plugins cached
- [ ] Onboarding: first-launch tour, and a sample project that shows off FL + Ableton features together

---

## ORDER OF WORK

`Audit → 0 → 1 → 2 → 3 → 4 → 5 → 6 → 7 → 8 → 9`

If the audit shows a later phase is mostly done, finish it up first. Otherwise, go in order.
