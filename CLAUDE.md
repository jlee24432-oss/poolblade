# Loopblade

Loopblade is a standalone, plug-in-first DAW for Windows: FL Studio's channel rack, step patterns, piano roll and playlist,
and Ableton Live's session view, warping and device racks, in one program. Almost everything is a plug-in (VST3 and CLAP,
each in a sandboxed process of its own by default). It has retro UI themes, game-controller and MIDI-surface control, and
Claude built in (the Copilot panel and an MCP server). C++20, JUCE 8, CMake + Ninja, MSVC.

- `README.md`: what each blade does, and the test programs.
- `docs/ARCHITECTURE.md`: the design, the threads, the licences.
- `LOOPBLADE_ROADMAP.md`: the plan.
- `ROADMAP_STATUS.md`: where each roadmap item stands, with every phase's test results. Phases 0 to 9 are done.

## Layout

| Folder | What | Knows about |
| --- | --- | --- |
| `Source/Core` | The project as plain values, undo (`Document`), saving (`ProjectIO`), the sample song (`Demo`) | No audio, no windows |
| `Source/Engine` | Rendering a compiled `Plan` of the project, DSP, built-in devices | No windows |
| `Source/Host` | Finding, loading and sandboxing plug-ins | |
| `Source/App` | Windows and pages (`Page*.cpp`), `Studio` (everything the windows act on), AI, crash log, performance | |
| `Source/Social` | Peer-to-peer friends, voice, working together | |
| `Tests` | `EngineTest` (all `Engine*.cpp`), `HostTest`, `WindowTest` | |
| `Homebrew` | Loopblade's own copies of the seven Homebrew plug-ins, built separately (`Homebrew\build.ps1`) | |

JUCE comes from `../KO133/deps/JUCE-8.0.4`. ASIO needs Steinberg's SDK in `deps/asiosdk`, which is not in git.

## Building

```powershell
.\build.ps1 all            # everything, Release, into build-Release\bin
.\build.ps1 all Debug      # Debug, into build-Debug\bin
.\build.ps1 WindowTest     # one target (the default target is lb_engine)
```

- `build.ps1` sets up the Visual Studio 2022 Build Tools environment itself. It prints only errors, warnings and the exit code.
- Warnings are errors (`/W4 /WX`): a shadowed local (C4456/C4458) fails the build. Rename it.
- Release carries symbols (`/Z7`, and `/DEBUG` for `Loopblade.exe`), so crash reports can name functions. The code is
  optimised the same.
- The program is `build-Release\bin\Loopblade.exe`. While it is open its files are locked: rename the running exe rather
  than closing the user's Loopblade.
- Git is at `C:\Program Files\Git\cmd\git.exe`; it is not on PATH in every shell.
- Loopblade is free software under the GNU AGPL v3 (`LICENSE.txt`). `tools\make-friends.ps1` makes the test build for friends
  (no ASIO, no stem networks, with the source) in `dist\`; see the README.

## Testing

- `EngineTest "<words>"` runs only the tests whose names contain the words. With no argument it runs all of them.
- `HostTest` drives every installed plug-in. Its modes: `--apart`, `--clap`, `--scan1000`, `--sandbox`, `--song`,
  `--crash` (crashes Loopblade.exe on purpose, five ways) and `--startup` (times four real starts). `--song` and
  `--startup` need a plain `HostTest` run first. Plug-in runs print private account details on stderr: always redirect stderr.
- `WindowTest <shots folder> <seconds of random use> [name filter]`, e.g. `WindowTest shots 0 polish`. Run it with
  `Start-Process` and redirected output. Its window sits off-screen at -4000, so JUCE pop-ups close at once if
  another program is in front.
- The full sweep is `build-Release\final.ps1`: every test, about 30 minutes, run in the background. It lives in the build
  folder, so it is not in git. Never build while it runs: it locks the exes.
- Be sparing: one full sweep per phase. After that, run only the tests that cover what changed, and say so.

## The roadmap's rules

From `LOOPBLADE_ROADMAP.md`. They hold for all work here.

1. **Audit before building.** Mark each checklist item `[x]` done, `[~]` partly (say what is missing) or `[ ]` not started,
   in `ROADMAP_STATUS.md`, and show it before changing code.
2. **Keep the existing stack**: the language, frameworks, folder layout and naming already here. No framework switches
   or rewrites of working systems without the user's approval.
3. **One phase at a time.** Finish it, run its "Done when" checks, commit, update `ROADMAP_STATUS.md`, then stop and give a
   short summary before the next phase.
4. **Teach as you go.** For each feature, 2 to 3 plain lines on how it works and which files hold it. The user is learning
   the codebase.
5. **Never break the audio thread**: no memory allocation, locks, file I/O or logging there. Talk to it through lock-free
   queues and atomics. `EngineTest real-time` checks this.
6. **Everything is undoable**, including what an AI does. Edits go through `Document::edit`. An AI request is one undo step
   (`Document::openGroup` / `closeGroup`).
7. **Windows first** (ASIO, then WASAPI). Keep platform-specific code isolated.

## Rules of the code

- `validate` runs on every edit and every load.
- Append, never reorder. New device parameters go at the end of their list in `Core/Model.cpp`: files store names, but
  plans use positions. New `DeviceKind`s go at the end, and Serrated Blade parameters after its matrix slots.
- Engines live on the stack in tests: keep large members off `Engine`. `Engine::LiveMidi` must stay 16 bytes.
- Serrated Blade must stay deterministic (seeded random, an absolute 32-sample control grid), or the freeze and bounce
  tests fail.
- Plug-in code is only called through `guarded`. For a plug-in's real parameters use `Studio::usefulParams`, which skips
  JUCE's 2048 MIDI stand-ins.
- Colours go through `col::themed` / `col::` tokens, worked out where they are used. A colour stored at static init
  freezes the first theme. Never call `sendLookAndFeelChange` on a top-level `DocumentWindow`.
- What is asked of Windows directly lives in `Name_win.cpp`, behind a header that names no Windows type (`Core/Os.h` for
  the small things). A Mac twin would be `Name_mac.mm` or `Name_posix.cpp`; CMake gives each build only its own. Each has
  a stand-in, `Name_none.cpp`, that asks no system for anything: when a `_win` file gains or changes a function, do the
  same in its stand-in. `-DLB_NO_SYSTEM=ON` builds with the stand-ins on Windows. Not yet split: the tests and the
  Homebrew plug-ins (`docs/MAC_PORT_PLAN.md`).
- Source files use LF line endings. Comments and names are plain words that say why. User-facing text is plain English
  with no jargon.

## Working with the user

- Build tools and JUCE are already on this computer: ask before any download.
- Do not change or delete the user's Live sets, plug-ins or samples. The rekordbox files and the USB stick are read-only.
  Turn levels down before any test that makes sound.
- Live may be open with unsaved work: never close it. Never force-close the user's own Loopblade.
- Do not clone commercial plug-ins. Build original designs that follow their features.
- No password or API-key handling for the user: they type their own Claude key into Settings > AI.
- Reports are plain and honest: say what was tested, what was not, and any failure as it happened. The user prefers
  unattended progress with few questions.
