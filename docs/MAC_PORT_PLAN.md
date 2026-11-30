# Loopblade on macOS: a porting plan

Written 2026-11-27 from a read of the code on Windows. Nothing here has been built or run on a Mac, so every size is an
estimate and every "should work" is a thing to check. No source file was changed to write this.

## The short version

- Loopblade is about 104,000 lines. About 11,500 of them are in the 23 files that call Windows directly, and only about
  3,500 of those lines are the Windows calls themselves. The rest (the model, the engine, the pages, the look) is JUCE and
  plain C++ and should carry over.
- The port is three kinds of work, in this order of size:
  1. **Making it compile with Apple's compiler.** The code has only ever met MSVC. Expect a long tail of small errors.
  2. **The plug-in sandbox** (`Host/Remote.cpp`, `Host/Wire.cpp`, `App/PluginProcess.cpp`): the one hard piece.
  3. **About fifteen small replacements** (keychain, codecs, crash report, controllers, and so on), most a day or less each.
- A first version friends can run (no sandbox, no stems, no loopback capture, no controller, no MP3 export) is roughly
  **2 to 3 weeks of work on a Mac**. Everything in this plan is roughly **6 to 9 weeks**.
- Three things need money or hardware: a Mac to build and test on, an Apple Developer account (US$99 a year) for a build
  friends can open without a fight, and time on a real Mac with real plug-ins and a sound card.

Sizes below: **S** = up to a day, **M** = two to four days, **L** = one to two weeks. "Lines" means new Mac code.

## The 23 files

`CLAUDE.md` rule 7 says to keep platform code isolated. The pattern proposed for every file below: keep the header as it
is, move the Windows body to `Name_win.cpp`, add `Name_mac.mm` (Objective-C++) or `Name_posix.cpp`, and let CMake pick.
Headers already hide the Windows types behind `void*`, so few headers change.

### The plug-in sandbox (the hard part)

| File | What it does | macOS replacement | Size | JUCE? |
| --- | --- | --- | --- | --- |
| `Host/Wire.cpp` (130 lines) | Messages between Loopblade and a plug-in's process over a named pipe; gives up when the other process dies or a deadline passes | A Unix domain socket (`socketpair` passed to the child, or `AF_UNIX` by path) with `poll()` on the socket and a stop pipe. A dead peer closes the socket, so "the other side died" comes for free | S, ~150 lines | No. JUCE's `NamedPipe`/`InterprocessConnection` exist but were left out on purpose (they can wait for ever on a dead process); the same reason holds on Mac |
| `Host/Remote.cpp` (728) | Loopblade's side: starts the child suspended, puts it in a job object so it dies with Loopblade, makes the shared memory and four events, hands each audio block over and waits at most 20 ms, notices exits and hangs | `posix_spawn` for the child. `shm_open` + `mmap` for `remote::Shared` (names must be under 31 characters on macOS; the present `Local\lb-<id>-mem` style names need checking). The four events are the real question, see below. No job objects: the child watches its parent with `kqueue` `EVFILT_PROC`/`NOTE_EXIT` and ends itself. `GetForegroundWindow` becomes `NSWorkspace.frontmostApplication`; `AllowSetForegroundWindow` becomes the child activating itself | L, ~500 lines changed | No |
| `App/PluginProcess.cpp` (562) | The child's side: opens the same memory and events, runs the plug-in's audio on a "Pro Audio" thread, shows the plug-in's window as its own top-level window | The same primitives from the other side. The plug-in windows are already separate top-level JUCE windows, which is the only arrangement that works on macOS (a view cannot be put inside another process's window). The audio thread should join Loopblade's audio workgroup (`os_workgroup`, passed over as a Mach port) so Apple Silicon schedules it on fast cores. `_BitScanForward64` becomes `std::countr_zero` | M | Windows: yes. Workgroups: JUCE 8 has `juce::AudioWorkgroup` in-process; passing one to another process is ours to write |

**The events.** Windows events can be waited on with a timeout by name from two processes. macOS has no direct match:
POSIX named semaphores exist but `sem_timedwait` does not. Two workable choices, to be measured on a Mac:

1. `os_sync_wait_on_address_with_timeout` with the shared flag, on an atomic that already lives in `Shared` (a futex).
   Clean and fast, but needs macOS 14.4 or later.
2. A pipe or socket pair per direction with `poll()`. Works everywhere; costs a system call per block each way, which
   other out-of-process hosts accept.

**The helper.** The child should not be `Loopblade` itself re-run, as on Windows, but a small helper bundle inside the
app (`Loopblade.app/Contents/Helpers/Loopblade Plugin Host.app`, same code, `LSUIElement` set so each plug-in does not
get a Dock icon). This also lets only the helper carry the "may load other people's code" entitlement (see signing).

**A bonus later.** Because plug-ins live in another process, an Apple Silicon Loopblade could start the helper under
Rosetta for Intel-only plug-ins. `Shared` is plain atomics and has the same layout on both. Not for the first version.

### Faults inside plug-ins

| File | What it does | macOS replacement | Size | JUCE? |
| --- | --- | --- | --- | --- |
| `Host/PluginDevice.cpp` (`guardedCall`) | Wraps every call into a plug-in in `__try/__except`, so a bad pointer inside an in-process plug-in bypasses it instead of ending Loopblade | **No equivalent.** macOS has no structured exceptions; jumping out of a `SIGSEGV` handler is not safe. On Mac `guarded` can catch C++ exceptions only. The sandbox (on by default) is then the only protection, which is a reason not to ship "let this plug-in inside" on Mac until it is understood | S for the code; a design limit to accept | No |
| `Host/PluginLibrary.cpp` | The scan child ends itself with `TerminateProcess`; `C:\Program Files\Common Files\VST3` and `...\CLAP` are added by hand | `_exit(0)`; `/Library/Audio/Plug-Ins/VST3`, `~/Library/Audio/Plug-Ins/VST3`, and the same for `CLAP` and `Components` (AU) | S | Scanning in a child (`juce::ChildProcess`) and the VST3 default folders: yes |
| `Host/FactoryScan.cpp` (88) | Reads a VST3's class list without creating it, with `LoadLibraryEx` on `Contents/x86_64-win/` | `CFBundle` on the `.vst3` bundle, call `bundleEntry`, then `GetPluginFactory`. The binary is in `Contents/MacOS/` | S, ~40 lines | No |
| `Host/Clap.cpp` (870, about 40 Windows lines) | CLAP hosting; makes a bare `HWND` for the plug-in's window and asks for the `"win32"` GUI | Load the `.clap` bundle with `CFBundle`; ask for the `"cocoa"` GUI and give it an `NSView`; `juce::NSViewComponent` in place of `juce::HWNDComponent`. `Host/ClapAbi.h` needs the `cocoa` field of the window union. `Tests/ClapTestPlugin.cpp` needs a Mac window too | M | `NSViewComponent`: yes. CLAP itself: no, as on Windows |

### Small system services

| File | What it does | macOS replacement | Size | JUCE? |
| --- | --- | --- | --- | --- |
| `App/Secrets.cpp` (51) | Keeps the Claude API key in Windows Credential Manager | Keychain: `SecItemAdd` / `SecItemCopyMatching` / `SecItemDelete`, generic password. The file already has an empty non-Windows branch waiting for it | S, ~60 lines | No |
| `App/Perf.cpp` (132) | Memory of Loopblade and of each plug-in process; time since the process was made | Own memory: `task_info` with `TASK_VM_INFO` (`phys_footprint`, what Activity Monitor shows). Children: `proc_pid_rusage`. Start time: `proc_pidinfo` or `sysctl` `KERN_PROC` | S, ~50 lines | No |
| `App/CrashLog.cpp` (514) | A watcher thread writes a readable report, a minidump and a named stack trace on any crash; five kinds of crash handled | `sigaction` for `SIGSEGV`, `SIGBUS`, `SIGILL`, `SIGFPE`, `SIGABRT` on an alternate stack (`sigaltstack`, which also covers stack overflow), `std::set_terminate`, then `backtrace()` into the report. No minidump: macOS writes its own `.ips` report to `~/Library/Logs/DiagnosticReports`, which a friend can send, and `atos` with the build's `.dSYM` turns addresses into names. A Mach exception handler is the fuller answer and can wait. The report-writing, the note ring and the reading side are portable and stay | M, ~250 lines | `SystemStats::setApplicationCrashHandler` is the same signal idea in a few lines; ours needs more |
| `Engine/Workers.cpp` (98) | Helper threads for the audio thread, woken with a semaphore, at "Pro Audio" priority | `dispatch_semaphore` (or a Mach semaphore; signalling one is safe on the audio thread). Threads join the device's audio workgroup. `_mm_pause` becomes `__builtin_arm_yield()` on Apple Silicon | S, but needs listening tests on a Mac: wrong priorities show as dropouts | `juce::AudioWorkgroup` and real-time thread options: yes |
| `App/Gamepad.cpp`, `Gamepad.h` (471 + 125) | Xbox pads through XInput and any other pad through the Windows joystick interface, read every 4 ms on a thread | `GameController` framework (`GCController`, polled on the same thread): Xbox, PlayStation and Switch Pro pads. Other pads: `IOHIDManager` behind the same `PadSource`. The `Gamepads` class, the button map and the teaching are portable already; only the two sources are Windows | M, ~250 lines | No |
| `App/MainWindow.cpp` (3 places) | Pointer mode: the controller's stick moves and clicks the real mouse with `SendInput` | `CGEventPost`. Clicking other programs' windows this way needs the user to allow Loopblade under Accessibility; moving alone (`CGWarpMouseCursorPosition`) does not | S | No |
| `App/Bluetooth.cpp` (256) | One button that finds a controller in pairing mode and pairs it | macOS gives programs no clean way to pair a controller. Replace with one button that opens System Settings > Bluetooth (the Windows build has the same button as its fallback) | S, ~20 lines | No |
| `Core/SampleIndex.cpp` (676, about 60 Windows lines) | Walks every drive for samples with `FindFirstFileEx`, at low thread priority; starts from `C:\` | `fts` or `readdir` (or `juce::RangedDirectoryIterator` if fast enough); roots become the home folder, `/Volumes` and the usual sample folders. macOS will ask the user before Loopblade may read Documents, Downloads, Desktop and external disks | S to M | The iterator: yes |
| `App/DeckBooth.cpp`, `App/DeckCrates.cpp` | `GetFileAttributes`, `GetLogicalDrives`, a thread priority | `juce::File`, `/Volumes`, `juce::Thread::setPriority` | S | Yes, all of it |
| `Social/Link.cpp` | Calls `select`/`recv`/`send` on JUCE's socket handle with Winsock types | The same three calls exist in POSIX; change the include and the `SOCKET` type | S, ~15 lines | The sockets themselves: yes |

### Media, networks and capture

| File | What it does | macOS replacement | Size | JUCE? |
| --- | --- | --- | --- | --- |
| `Engine/MediaEncoder.cpp` (188) | Writes MP3 and M4A, reads M4A/AAC/WMA, through Media Foundation | Reading: JUCE's `CoreAudioFormat` already reads M4A, AAC and MP3 on a Mac, so `decodeMedia` may become a few lines. Writing M4A: `ExtAudioFile` (AudioToolbox). **Writing MP3: Apple ships no MP3 encoder.** Either leave MP3 export out on Mac or bundle LAME (LGPL, fine beside AGPL) | S for M4A; MP3 is a decision | Reading: yes. Writing AAC: no |
| `Social/Crypto.cpp` (318) | The Social identity and encryption with Windows CNG: ECDSA and ECDH on P-256, SHA-256, AES-256-GCM, and DPAPI to seal the private key file | See "Crypto" below | M, ~250 lines | No |
| `Host/Separate.cpp` (484, about 60 Windows lines) | Runs the two ONNX stem networks through Windows' own machine learning | **ONNX Runtime** (MIT, ships universal Mac builds, has a Core ML back end for the GPU). It runs the same `.onnx` files; converting htdemucs to Core ML is a project of its own. Adds a 30 to 60 MB library. The friends' build already ships without the networks, so this can wait | M | No |
| `Host/Loopback.cpp` (255) | Records what the rest of the computer is playing (WASAPI process loopback), for Capture and Tune | Core Audio process taps (`AudioHardwareCreateProcessTap`, macOS 14.2+): sound only, and can leave Loopblade itself out as Windows does. ScreenCaptureKit (13+) also works but asks for screen-recording permission, which reads badly for a music program. `SoundMemory` in the same file is portable | M, ~200 lines, needs a recent macOS | No |

### Crypto

A Mac friend and a Windows friend must still be able to talk, so the bytes on the wire must match exactly:

- public keys as 64 raw bytes (X then Y), signatures as 64 raw bytes (r then s);
- session keys as `SHA-256 (shared secret, transcript, label)`, which is what `BCRYPT_KDF_HASH` with `KDF_SECRET_APPEND` does;
- AES-256-GCM with a 12-byte nonce (the counter, low byte first) and a 16-byte tag.

Apple's C interfaces are an awkward fit: CommonCrypto has SHA-256 but no public AES-GCM and no elliptic curves, and
`SecKey` gives DER signatures and a different public-key form. **CryptoKit** (macOS 10.15+) has all four with exactly
these raw forms, but only from Swift. Recommendation: one Swift file of about 150 lines exporting plain C functions
(CMake can build Swift), behind the present `Crypto.h`. The fallback is a small portable library such as Mbed TLS
(Apache 2.0) for the Mac only. The private key goes into the Keychain instead of a DPAPI-sealed file.

The first test on a Mac is a known-answer test: sign, agree and seal on Windows, verify on the Mac, and the other way
round. `EngineTest hub:` only proves a build can talk to itself.

## Windows habits outside those 23 files

- **SSE2** in `Engine/Effects.cpp`, `Engine/Rt.h`, `Engine/Stretch.cpp`, `Host/Remote.cpp` (46 uses). Apple Silicon has
  NEON instead. Quickest: the single-header `sse2neon` (MIT) on arm64. Tests that compare sound against stored numbers
  may differ in the last bit between Intel and ARM and need looking at one by one. S to M.
- **Paths.** `windowsLocalAppData` (Main, Clap, Pack) becomes `~/Library/Application Support/Homebrew/Loopblade`.
  "Beside the program" (`bin\Homebrew`, `bin\Models`) becomes `Loopblade.app/Contents/Resources`. VST2 `.dll` folders in
  Settings go. A song saved on Windows names its samples by `C:\` paths and will ask for them on a Mac.
- **MSVC-only spellings**: `<malloc.h>`, `_resetstkoflw`, `#pragma comment(lib, ...)`, and whatever Clang refuses that MSVC
  let through. Unknown until the first compile; plan for several days on 104,000 lines with warnings as errors.
- **Words on screen**: "Windows Firewall asks once", "Open Windows Bluetooth settings", Ctrl in shortcut help (JUCE maps
  the keys themselves to Cmd).
- **Tests.** `EngineRealtime.cpp` proves the audio thread never allocates by patching the program's import table, a
  Windows file format trick; on Mac the same idea is done by rebinding symbols in Mach-O or with `DYLD_INSERT_LIBRARIES`
  (M). `HostTest` and `WindowTest` use a handful of Windows calls each (S each). `WindowTest` parks its window at -4000;
  whether macOS lets it draw there needs trying.

## What JUCE already gives for nothing

Sound devices (Core Audio in place of WASAPI and ASIO; no SDK to fetch), MIDI, windows, menus, drawing, fonts, file
choosers, sockets, child processes, timers, VST3 hosting, AU hosting, reading WAV/AIFF/FLAC/OGG/MP3/M4A, the OSC module,
"show in Finder". None of the pages or the engine should need rewriting.

## The build

- **CMake.** The top `CMakeLists.txt` is MSVC throughout: `/W4 /WX /Z7`, `WIN32`, `Loopblade.rc`, the C++/WinRT include
  path, `JUCE_WASAPI`, `dbghelp`. Wrap those in `if(MSVC)` and add an `if(APPLE)` side: `-Wall -Wextra -Werror`,
  `-g` with a `.dSYM`, `JUCE_PLUGINHOST_AU=1`, frameworks (Security, AudioToolbox, GameController, IOKit, CoreAudio).
  The source globs must skip `*_win.cpp` on Mac and `*_mac.mm` on Windows.
- **The bundle.** A Mac program is a `.app` folder with an `Info.plist`, an `.icns` icon (from the PNGs
  `HostTest --symbol` writes) and usage strings for the microphone, the local network (Social's finding of friends) and
  audio capture. `juce_add_gui_app` writes all of that; today's plain `add_executable` does not.
- **Generators.** `cmake -G Ninja` for everyday builds (the same as now), `-G Xcode` when debugging or signing by hand.
  A `build.sh` beside `build.ps1`.
- **Universal.** `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` builds both in one go; ONNX Runtime and anything else bundled
  must be universal too. A sensible floor is `CMAKE_OSX_DEPLOYMENT_TARGET=13.0`, or 14.4 if the futex route is taken.
  Apple Silicon only would be simpler if no friend has an Intel Mac.
- **JUCE.** 8.0.4 is two years old; a current Xcode may need a later 8.0.x. That stays inside rule 2 (same framework)
  but is a download, so ask first.
- **Without a Mac.** GitHub's hosted Mac runners can compile, and can even sign and notarise with the certificate stored
  as a secret. They are free for public repositories. That makes the compile-fixing possible from Windows, slowly; it
  cannot tell whether sound, windows or plug-ins work.

## Hosting plug-ins: AU and VST3

- **VST3** on Mac is a bundle and JUCE hosts it as on Windows. Most Mac plug-ins come as VST3 as well as AU.
- **AU** is Apple's own format; some plug-ins and all of Apple's built-in effects are AU only. `juce::AudioUnitPluginFormat`
  hosts them. To add it: register the format in `PluginLibrary` and `PluginProcess`, scan `Components` folders, and carry
  "AudioUnit" through the places that assume "VST3" or "CLAP" (`Pack.cpp`, the Arsenal's filters, song files). AUv3
  plug-ins must be created asynchronously, which the open path does not do today. M. Leave out of the first version.
- **CLAP**: see the table. The tests have only ever met our own test plug-in.
- **Songs between Windows and Mac.** A VST3's saved settings are normally the same on both, so a song should open if
  the same plug-ins are installed; an AU's are not interchangeable with a VST3's.
- Plug-in windows on Mac may come up behind the main window or steal the keyboard; the pin and always-on-top logic in
  `PluginProcess` will need tuning by hand on a Mac.

## The Homebrew plug-ins

AC3D, BEAT-8, GRAIN-6, PUNCH-12, VOICE-4, SCRAPCAT and TRIVET are ordinary JUCE plug-ins (`Homebrew/CMakeLists.txt`,
`FORMATS VST3 Standalone`). They should build on a Mac with the same flag changes as above, and adding `AU` to `FORMATS`
is one word each. Two files call Windows:

- `Homebrew/ScrapCat/Source/StemNet.cpp`: the same Windows machine learning as `Host/Separate.cpp`; same answer (ONNX
  Runtime), or leave SCRAPCAT's stem feature off on Mac at first.
- `Homebrew/Trivet/Source/HostTitle.cpp`: reads the title of Ableton Live's window. Not needed inside Loopblade; return
  empty on Mac.

`Homebrew/build.ps1` and `tools/bundle-homebrew.ps1` need shell twins that copy the seven `.vst3` bundles into
`Loopblade.app/Contents/Resources/Homebrew` before signing. S to M, plus an hour of listening to each on a Mac.

## Signing and notarising

Since macOS 10.15 a downloaded program must be signed with a Developer ID and notarised by Apple, or Gatekeeper blocks
it. On macOS 15 and later the old right-click > Open way round is gone: the friend has to go to System Settings >
Privacy & Security > Open Anyway, or run `xattr -dr com.apple.quarantine /Applications/Loopblade.app` in Terminal.

- **Without an account**: the build is signed "ad hoc" (free, automatic). It runs, but every friend must do the step
  above once. Fine for two or three patient friends.
- **With the Apple Developer Program** (US$99 a year, in the user's own name; only the user can enrol):
  1. Make a "Developer ID Application" certificate.
  2. Sign from the inside out with the hardened runtime: each Homebrew plug-in, each bundled library, the helper, then
     the app (`codesign --options runtime --timestamp`).
  3. Entitlements: `com.apple.security.device.audio-input` (microphone) on the app;
     `com.apple.security.cs.disable-library-validation` on the plug-in helper, or it cannot load other makers' plug-ins;
     some plug-ins also need `allow-unsigned-executable-memory`. No App Sandbox: a DAW that loads plug-ins cannot live
     in it, which also rules out the Mac App Store.
  4. `xcrun notarytool submit Loopblade.dmg --wait`, then `xcrun stapler staple Loopblade.dmg`.
- The signing password and the notarisation key are the user's to type; they should not go through an assistant.

## How friends would install it

A `.dmg` that opens to the Loopblade icon and an arrow to Applications (`hdiutil create`, or the `create-dmg` script):
open, drag, done. No installer and no admin password. Inside the image, as in the Windows package: `LICENSE.txt`,
`NOTICE.txt`, a read-me-first, and the source or a written link to it (AGPL). `tools/make-friends.sh` would be the twin
of `make-friends.ps1`; keep the `.dSYM` at home as `dist\symbols` keeps the `.pdb`.

On first run macOS will ask the friend about the microphone, the local network (Social), and folders such as Documents.
The read-me-first should say so, so that nobody answers No and then wonders why nothing records.

## Ordered steps

Steps 1 and 2 can be done on Windows now and are worth doing even if the port never happens.

1. **Split the platform files** (`_win.cpp` beside each header, CMake `if(MSVC)`), with no change in behaviour. One full
   sweep afterwards. *Done on 2026-11-27 except for the sandbox; see "Step 1 as done" at the end.*
2. **Compile with Clang on Windows** (`clang-cl`, an optional part of the Visual Studio Build Tools; ask before
   installing). This finds most of what Apple's compiler will refuse, with the Windows tests still there to catch slips.
3. **On a Mac: the build.** CMake `if(APPLE)`, the bundle, `sse2neon`, stubs for every `_mac` file that return "not on
   this Mac yet". Goal: `lb_engine` and `EngineTest` build and pass (minus `real-time` and `hub:`).
4. **The window.** Loopblade.app opens, plays the sample song through Core Audio, draws every blade. `WindowTest`.
5. **Plug-ins inside.** VST3 scan (`FactoryScan`, folders) and in-process hosting, the seven Homebrew plug-ins built and
   bundled. *This is the smallest version worth giving to a friend.*
6. **Small services**: Secrets, Perf, CrashLog, SampleIndex, the Deck files, M4A export.
7. **The sandbox**: Wire, Remote, PluginProcess, the helper bundle. `HostTest --apart` and `--sandbox`.
8. **Social**: Crypto and Link, with the Windows-to-Mac known-answer test, then a real session between the two.
9. **Signing, notarising, the `.dmg`**, `make-friends.sh`.
10. **The rest, in any order**: controllers, CLAP, AU hosting, stems, loopback capture, MP3, the real-time test, Rosetta
    for Intel plug-ins.

## The smallest useful first version

Steps 1 to 5, part of 6, and 9. It has every blade, the built-in devices, the Homebrew plug-ins and other makers' VST3s.

Left out at first, each behind a plain "not on the Mac yet" where its button is:

| Left out | Cost of leaving it out |
| --- | --- |
| Plug-ins apart (the sandbox) | The largest: a crashing plug-in takes Loopblade with it, and on Mac `guarded` cannot soften that. Autosave every 30 seconds remains |
| Social | Mac friends cannot join parties or work on a song together |
| Stems | Already left out of the Windows friends' build |
| Loopback capture (Capture, Tune's ear) | Two panels |
| Controllers, Bluetooth pairing, pointer mode | Mouse and keyboard only |
| AU and CLAP | VST3 only |
| MP3 export | WAV and M4A remain |
| Crash report with names | macOS's own report is still written |

## What can only be done on a real Mac

- Any build that proves anything beyond "it compiles" (a hosted runner can do the compiling).
- Sound: Core Audio devices, latency, dropouts, the `Workers` threads' priority, the 20 ms hand-over to plug-in processes.
- Every window: Retina scaling, the themes, menus, plug-in windows staying in front.
- Real plug-ins: other makers' VST3 and AU, their copy protection, their windows in the helper process.
- The permission prompts (microphone, local network, files, audio capture, Accessibility).
- Signing and notarising, and trying the `.dmg` on a second Mac that has never seen it, since that is what a friend has.
- Controllers, loopback capture, the Windows-to-Mac Social test (needs both computers at once).
- Both kinds of Mac if the build is universal: Apple Silicon and Intel.

## Decisions for the user

1. Is there a Mac to work on (owned, borrowed, a friend willing to test, or hosted runners only)?
2. Pay for the Apple Developer Program, or ask friends to do the "Open Anyway" step?
3. Universal, or Apple Silicon only?
4. First version without the sandbox, or wait for it?
5. MP3 on Mac: bundle LAME or leave it out?
6. The oldest macOS to support (13, or 14.4 for the simpler sandbox and loopback).

## Step 1 as done

Where the Windows calls live now. A Mac build needs a twin for each file in the middle column.

| Header (unchanged unless said) | Windows side | What stayed portable |
| --- | --- | --- |
| `Core/Os.h` (new) | `Core/Os_win.cpp` | Used by `Engine/Workers`, `Core/SampleIndex`, `App/DeckBooth`, `App/DeckCrates`, `App/Gamepad`, `Host/PluginLibrary`: ending the process at once, thread priorities, listing a folder, cloud files, removable drives, the audio helpers' semaphore and priority |
| `Host/Wire.h` | `Host/Wire_win.cpp` (the whole file) | |
| `Host/FactoryScan.h` (one function added) | `Host/FactoryScan_win.cpp` | Reading the class list |
| `Host/PluginDevice.h` | `Host/PluginDevice_win.cpp` (`guardedCall`) | The device |
| `Host/ClapWindow.h` (new) | `Host/ClapWindow_win.cpp` | All of `Host/Clap.cpp` |
| `Host/StemNet.h` (new) | `Host/StemNet_win.cpp` | All of `Host/Separate.cpp` |
| `Host/Loopback.h` | `Host/Loopback_win.cpp` | `SoundMemory` |
| `Engine/MediaEncoder.h` | `Engine/MediaEncoder_win.cpp` (the whole file) | |
| `Social/Crypto.h` | `Social/Crypto_win.cpp` | Friend codes |
| `App/Secrets.h` | `App/Secrets_win.cpp` | `has` |
| `App/Perf.h` | `App/Perf_win.cpp` | The monitor and the start-up steps |
| `App/CrashLog.h` | `App/CrashLog_win.cpp` | Reading old reports, crashing on purpose |
| `App/Gamepad.h` | `App/Gamepad_win.cpp` (the two sources) | `Gamepads`, the maps, the dead zone |
| `App/Bluetooth.h` | `App/Bluetooth_win.cpp` | `isController` |
| `App/Pointer.h` (new) | `App/Pointer_win.cpp` | `MainWindow.cpp` no longer includes `windows.h` |

`Social/Link.cpp` has a four-line `#if` for the socket's type instead of a file of its own.

Not split, on purpose:

- **`Host/Remote.cpp` and `App/PluginProcess.cpp`.** Windows handles run through all of both (waiting on "this event or
  that process ending", duplicated process handles, the job object). Where to cut depends on the choice between a futex
  and pipes, which has to be measured on a Mac (step 7). Cutting blind would risk the audio hand-over for nothing.
- **Folder names** such as `C:\Program Files\Common Files\VST3` and `windowsLocalAppData`: they are data, not calls, and
  belong to step 3.
- **SSE2** (`emmintrin.h`) in the engine: step 3.
- **The tests** (`EngineRealtime`, `HostTest`, `WindowTest`, `ClapTestPlugin`) and the two Homebrew files.

## Step 2 as done

Everything (the program and the three tests) now builds with Clang 23.1.6 on Windows as well as with MSVC, with
warnings as errors under both. Clang here is `clang-cl`, unpacked into `Dev\LLVM-23.1.6` beside this folder (not
installed: nothing on PATH or in the registry). Its build lives in `build-Clang`, apart from `build-Release`:

```powershell
cmake -S . -B build-Clang -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=<clang-cl> -DCMAKE_CXX_COMPILER=<clang-cl> "-DCMAKE_CXX_FLAGS=/DWIN32 /D_WINDOWS /EHsc /clang:-fdelayed-template-parsing -Wno-delayed-template-parsing-in-cxx20"
```

(run from a shell with the Visual Studio environment, as `build.ps1` sets it up).

What Clang refused:

| What | Where | What was done |
| --- | --- | --- |
| `/MP` and `/Zc:preprocessor`, which only Microsoft's compiler knows | `CMakeLists.txt` | Given to MSVC alone |
| A template constructor in JUCE 8.0.4 that cannot compile (`AudioPluginInstance (const short [numLayouts][2])`); MSVC never looks at it | JUCE's `juce_AudioPluginInstance.h` | JUCE is untouched. The Clang build passes `-fdelayed-template-parsing`, which skips templates nobody uses. **For the Mac:** a newer Clang than Xcode's may be stricter here than Xcode is; check on the Mac, and prefer a later JUCE 8.0.x to the flag (the flag also hides mistakes in our own unused templates) |
| C++/WinRT names Windows' `GUID` without its definition | `Host/StemNet_win.cpp`, `App/Bluetooth_win.cpp` | `<unknwn.h>` first. Windows only; nothing for the Mac |
| Private fields nothing reads | `Engine.h` (`lastLive`), `Gamepad.h` (`lastMs`), and a kept `Studio&` or `Shell&` in seven pages and panels | The two values removed; the seven references marked `[[maybe_unused]]` |
| Constants nothing reads | `PageGroove.cpp` (`kHeight`), `PageSerrated.cpp` (`kClipsTab`) | Removed |
| `[=]` that took `this` without saying so | `PageMixer.cpp` | Captures the track's id by name |
| An `else` that could belong to either `if` | `PageSamples.cpp` | Braces; the meaning is as before |
| `keyPressed (key, component)` hid the component's own `keyPressed (key)` | `Palette.cpp` | A `using` line |
| A `this` captured and not used | `PageSerrated.cpp` | Dropped |
| `settings.setValue ("x", false)` can be read as "no XML" (both readings store the same) | `Tests/WindowTest.cpp`, eight places | `juce::var (false)` |
| `{ "kick" }` leaving a struct's later fields to their defaults | `Tests/EngineSamples.cpp`, and the code's habit | Clang's warning for it is switched off in `CMakeLists.txt` |

One difference in behaviour, in a test only: Clang may remove a `new` that is deleted at once, so the real-time trap's
own self-test caught nothing to count. The test now keeps the pointer where the compiler must look.

Not found, though the first survey expected some: no use of Microsoft-only language extensions in Loopblade's own
portable files. What this step cannot show: anything that depends on Apple's headers and standard library (libc++),
since `clang-cl` still reads Microsoft's. That is step 3 onwards, on a Mac.

Tests, Clang build: `EngineTest` in full (272 tests, 3,635,041 checks, 0 failures after the fix above), `HostTest`
`--clap` (84 checks), `--sandbox` (2,103 checks) and `--apart` (34 of 34 plug-ins); `WindowTest` and the other `HostTest`
modes were not run under Clang. MSVC build after the same changes: `EngineTest` in full, `HostTest --clap`, and
`WindowTest` (10,406 scripted checks, then its random-use section with 30 seconds of use), all passing.

## Step 3 as far as Windows can take it

Step 3's own goal (build and pass on a Mac) is still open: there is no Mac here, and the repository has no remote, so
not even a hosted runner has compiled it. What was done is the half that can be proven on Windows.

**Stand-ins.** Every `Name_win.cpp` now has a `Name_none.cpp` beside it that asks no system for anything, and says
"not on this system yet" where its feature would be. A system gets the stand-in until it has a file of its own
(`Name_mac.mm`, `Name_mac.cpp` or `Name_posix.cpp`), at which point CMake drops the stand-in by itself.
`-DLB_NO_SYSTEM=ON` builds with all of them on Windows:

```powershell
cmake -S . -B build-None -G Ninja -DCMAKE_BUILD_TYPE=Release -DLB_NO_SYSTEM=ON   # plus the Clang lines of step 2, if wanted
```

| Stand-in | What it does |
| --- | --- |
| `Core/Os_none` | Everything, in plain C++ and JUCE: listing folders, the audio helpers' semaphore (`std::counting_semaphore`), ending the process. No thread priorities, no cloud files, no removable drives |
| `App/Perf_none`, `App/CrashLog_none` | Time since the code was loaded; memory unknown. The log is kept; a crash is not caught |
| `App/Secrets_none` | Keeps nothing: the Claude key is typed each time. Never a file of our own |
| `App/Pointer_none`, `App/Gamepad_none`, `App/Bluetooth_none` | No controllers |
| `Engine/MediaEncoder_none` | No MP3 or M4A written; WAV works |
| `Host/StemNet_none`, `Host/Loopback_none`, `Host/FactoryScan_none`, `Host/ClapWindow_none` | Each says it is not there yet |
| `Host/PluginDevice_none` | A plug-in's C++ exception is caught; a fault is not |
| `Host/Wire_none`, `Host/Remote_none`, `App/PluginProcess_none` | No plug-in in a process of its own: `RemoteInstance::open` says so |
| `Social/Crypto_none` | SHA-256 (written out; the known-answer test passes) and random bytes are real. Signing, key agreement and encryption are deliberately not written by hand: no identity, so Social stays off |

**Also done.** `Host/Remote.cpp` and `App/PluginProcess.cpp` moved whole to `_win` files (how MIDI is laid out in the
shared memory stays in a small portable `Remote.cpp`). `windowsLocalAppData` is gone from portable code:
`os::userData()` and `os::userPlugins (kind)`. SSE2 comes through one header, `Engine/Simd.h`, which on ARM expects
`sse2neon.h` in `deps/sse2neon` (not fetched: a download). CMake takes `.mm` files on Apple. `SocialHub::addLink` no
longer assumes there is an identity.

**What the stand-in build shows** (Clang, `build-None`): everything builds and links. `EngineTest`, one group at a time:
81 of 85 groups run to the end, 260 tests and 3,634,291 checks, with one test failing (`MP3 and M4A`, no encoder).
The other three groups (`crypto:`, `hub:`, `link:`) fail and then crash the test program, because the tests use an
identity without looking; they are the ones step 3 already set aside. The real-time tests pass on the plain semaphore.

**Still to do on a Mac for step 3**: `if(APPLE)` in CMake beyond taking `.mm` files (the bundle, `JUCE_PLUGINHOST_AU`,
frameworks), fetching `sse2neon`, a newer JUCE if Xcode's Clang refuses 8.0.4, the tests' own Windows calls
(`EngineRealtime`, `HostTest`, `WindowTest` still include `windows.h`), and whatever libc++ and Apple's headers object to.

Tests after these changes, normal builds: MSVC `EngineTest` in full (272 tests, 3,635,041 checks), `HostTest` `--clap`,
`--sandbox` and `--apart`, `WindowTest` (10,548 checks with 30 seconds of random use), all passing. Clang `EngineTest`
in full and `HostTest --sandbox`, passing. No full sweep.

## Step 4 as far as Windows can take it

Step 4's own goal (Loopblade.app opens on a Mac, plays through Core Audio, draws every blade) is open for the same
reason as step 3's. What Windows can show is whether the windows and pages work with nothing but the stand-ins behind
them, and they do.

`WindowTest`, built on the stand-ins (Clang, `build-None`, the Homebrew plug-ins copied beside it): 37 of 39 sections
pass, 10,558 checks with 24 failures, all in the two sections that are meant to be off:

- `social` (21 checks): no identity without the system's cryptography, so nobody goes online.
- `copilot` (3 checks): the stand-in keeps no secrets. The rest of the Copilot section passes.

Two gaps showed on the way, both mended:

- **Scanning.** The quick scan reads a VST3's factory through a system call the stand-in lacks, and found nothing.
  Where `canOpenVst3Factory()` is false the scan now loads the plug-in whole, through JUCE (slower; Windows is as before).
- **Plug-ins apart.** Settings asks for every plug-in in a process of its own, and a song with a plug-in opened without
  it. Where `RemoteInstance::canRunApart()` is false, plug-ins now run inside Loopblade whatever Settings asks. Settings
  still shows the choice; on a Mac without the sandbox it should say that it does nothing yet.

Still to do on a Mac for step 4: the `.app` bundle and its `Info.plist`, sound through Core Audio, Retina drawing and
the themes, menus (the menu bar at the top of the screen), whether `WindowTest` can park its window off-screen, and
`WindowTest`'s own Windows calls.

Tests after these changes, normal builds: MSVC `HostTest` `--clap`, `--sandbox`, `--apart` and `--scan1000`, and
`WindowTest`'s `foundation` and `plug-ins` sections; Clang `HostTest --sandbox`. All passing. `EngineTest` was not run
again after the two mends (they are in the plug-in library, which it does not reach).

## Step 5 as far as Windows can take it

Step 5's own goal (other makers' VST3s and the seven Homebrew plug-ins working in Loopblade on a Mac) is open. What
Windows can show is that hosting inside the program works with nothing but the stand-ins, and it does.

`HostTest`, built on the stand-ins (Clang, `build-None`): every installed plug-in opened inside the program, played,
its window shown and its settings restored: 34 of 34, all 7 Homebrew present. The normal build's 34th, Loopcloud Drum,
fails only the "damaged state" check that this build cannot make without a process to lose.

- **The scan is slower and less forgiving without the quick scan.** It loads each plug-in whole: 45 found and 1
  unusable (Analog Lab V crashed while being checked), against 46 and 0 with the quick scan. The scan is in a process
  of its own, so nothing else suffers, but a Mac version of `openVst3Factory` (`CFBundle` and `bundleEntry`, a few
  lines) belongs early in step 5.
- **Folders.** `os::sharedPlugins (kind)` and `os::oldVst2Folders()` replace the `C:\Program Files\Common Files` names
  in `PluginLibrary`, `Clap` and Settings. The stand-in answers `/Library/Audio/Plug-Ins/<kind>` on a Mac, and
  `os::userPlugins` the same under `~/Library`. JUCE's own VST3 folders are still asked first.
- **Changed plug-ins.** A bundle's date is now also taken from `Contents/MacOS`, where a Mac keeps the binary.
- **Homebrew.** TRIVET's `HostTitle.cpp` answers nothing off Windows. SCRAPCAT's `StemNet.cpp` has its three Windows
  calls behind `#ifdef _WIN32` (thread priority, the processor check, opening a file by a wide name), and on a
  processor without AVX2 (Apple Silicon) compiles to "stems are not offered". Both off-Windows readings were checked for
  syntax with Clang; neither has been built for a Mac. Its CMake gives GCC and Clang `-mavx2 -mfma -ffast-math`.

Still to do on a Mac for step 5: the Mac `openVst3Factory`; CLAP plug-ins as bundles (`listPlugins` takes a `.clap`
only when it is a file); building the seven plug-ins (`FORMATS VST3 Standalone`, and `AU` if wanted) and copying them
into `Loopblade.app/Contents/Resources/Homebrew`; shell twins of `Homebrew/build.ps1` and `tools/bundle-homebrew.ps1`;
a build of SCRAPCAT for both kinds of Mac at once (the AVX2 switches are per file, not per architecture); and
listening to each.

Tests after these changes, normal builds: MSVC `HostTest` plain (33 of 34, as before: Loopcloud Drum), `--clap`,
`--apart` and `--scan1000`, `WindowTest`'s `plug-ins`, `settings` and `foundation` sections; Clang `HostTest --clap`.
The Homebrew plug-ins build; their own tests were not run. `EngineTest` was not run again. No full sweep.

## The first builds on a Mac

Built on one of GitHub's Apple Silicon Macs (`.github/workflows/mac.yml`, macOS 15, Apple's Clang, JUCE 8.0.4 as it is,
sse2neon 1.7.0 fetched there). Nobody has seen its window or heard it: this is what compiles and what the tests say.

**It builds.** The program, `EngineTest`, `HostTest`, `WindowTest` and the CLAP test plug-in all compile and link, with
warnings as errors. JUCE 8.0.4 needed no change and no special switch under Apple's Clang, unlike Clang 23 on Windows.
Getting there took three rounds: the sse2neon header's warning about an old GCC; a `const timeval` handed to `select`;
and Windows calls used directly in the tests, now behind `_WIN32`.

**The tests do not pass yet.** Both end with a crash (exit 139):

- `EngineTest` goes down in `hub:`, as the stand-in build did on Windows: there is no identity without `Crypto`.
  Before that it fails checks in `crates:` and `rekordbox:` (paths written the Windows way, `Q:\`) and at
  `EngineDsp.cpp:506` (writing a sound file in some kind that has no encoder here). What comes after `hub:` is not known.
- `HostTest --clap` fails `window()` six times, as expected (the test plug-in has no window off Windows), then crashes.

Weaker on the Mac for now, and said so in the code: the audio-thread trap sees only `new` and `delete`; the test
plug-in has no window; finding and moving another process's window is not tested.

The run's log can only be read when signed in to GitHub, so each step leaves its result as a note on the run's page.

## The tests on a Mac, after the first fixes

`tools/mac-tests.sh` runs `EngineTest` a group at a time (a crash in one no longer hides the rest, and says where it
was) and then `HostTest --clap`. On the Apple Silicon Mac: **280 tests and 3,634,984 checks run to the end, with 12
failures, all in `MP3 and M4A`; no group crashes. `HostTest --clap`: 39 checks, none failed.**

- **Paths.** A drive for CD players and a rekordbox collection were read with Windows' backslashes whatever the system;
  now in the system's own way (`DjLibrary.cpp`, `Rekordbox.cpp`). Windows' long-path prefix is given on Windows only.
- **Encryption** is `Social/Crypto_mac.cpp`: Apple's Security for the keys, CommonCrypto for SHA-256 and AES, and the
  GCM mode written out by hand on Apple's AES (the user's choice; Apple gives C++ none). The private key is a file only
  this Mac user can read, not the Keychain. One test holds both systems to the same bytes: NIST's cases 13 and 14, a
  5,003-byte message sealed by Windows, a signature made by Windows. Not tested by anything: that a Mac and a PC agree
  on the keys of a live connection (ECDH and what is derived from it). Only two real machines can show that.
- **Faults in a plug-in.** `canContainFaults()` is false off Windows: a plug-in that faults inside the program takes it
  down, until plug-ins run in a process of their own there. `HostTest --clap` skips that one case, and the parts that
  need a plug-in's window or a second process, which is why it makes 39 checks there and 84 on Windows.
- **Still failing: `MP3 and M4A`.** There is no `MediaEncoder_mac` yet. macOS can write M4A (AAC) but has no MP3 encoder
  of its own, so what the Mac offers for MP3 is a decision, not only code.

Found on the way, in code Windows shares and not fixed here: `SampleIndex::load` can damage the heap when the kept
index file is damaged in a particular way (seen when the samples test's damaged files changed).

## The engine tests pass on a Mac

With `Engine/MediaEncoder_mac.cpp` the last failing group is gone. On the Apple Silicon Mac: **`EngineTest`, 280 tests
and 3,635,003 checks, no failures and no group that crashes; `HostTest --clap`, 39 checks, none failed.**

- **M4A** is written and read by Apple's AudioToolbox.
- **MP3** is written by LAME (the user's choice; Apple has no MP3 encoder). It is not kept in this repository: the build
  looks for it (`brew install lame`) and without it refuses MP3 in plain words while the rest works. Homebrew's LAME
  also reads MP3 through mpg123, so both are built in. Both are LGPL: a Mac package handed to others has to carry
  their licence texts.

Not run on a Mac yet: `WindowTest` (it needs a screen; GitHub's Macs have a desktop, untried), `HostTest` beyond
`--clap` (there are no other makers' plug-ins there), and the Homebrew plug-ins' own builds. Still stand-ins there, so
missing in the program itself: `Os`, `Perf`, `CrashLog`, `Secrets`, `Pointer`, `Gamepad`, `Bluetooth`, `PluginProcess`,
`ClapWindow`, `FactoryScan`, `Loopback`, `PluginDevice`, `StemNet`, `Wire`, `Remote`. And nobody has seen or heard it.

## The window tests and the Homebrew plug-ins on a Mac

**`WindowTest` passes on GitHub's Mac**: 10,444 checks, none failing, all 39 sections (one run so far, 8d3466d). The seven
Homebrew plug-ins **build on a Mac as VST3s** (one line had to change: SCRAPCAT's song cache) and are put beside the
program by `tools/bundle-homebrew.sh`; the program scans and finds them.

New on the Mac for this: `Core/Os_mac.cpp` (a thread says what it is for; removable disks), `App/Secrets_mac.cpp` (the
Keychain), and the tests name the program as the system does (`Loopblade`, not `Loopblade.exe`).

What it took, and what is known:

- **Menus** were the last seven to nine failures. JUCE closes a menu when its program is not the one in front, and a
  test started from a script is not: macOS does not put a program in front until it has said it is an ordinary one
  with windows. `WindowTest` now says so as it starts (`becomeAnOrdinaryProgram`, through the Objective-C runtime from
  C++). Alone that made the test stand still: a save panel's own pretend click opened the Apple menu, where the pointer
  rests on a Mac nobody sits at. The pointer is moved to the left edge first. Asking from inside without this, waiting,
  and asking System Events from outside all did nothing. Loopblade itself, started from the Finder as an app, should
  not need any of this; it has no app bundle yet, so that is untried.
- **Fixed since:** an opening given up (the test waited, and a late machine had finished opening), five checks that
  looked once after a fixed moment, and a plug-in's window on a screen too small for it (GitHub's has 1024 by 681 free,
  the window is 1152 by 752; it is judged only where it would fit).
- A window test that stands still is stopped after fifteen minutes and `tools/mac-tests.sh` notes where its main thread
  stood.

That Mac is shared, has no graphics card (about 21 frames a second) and is not sat at. Three checks that only judge
speed are printed there and not judged (`LB_SLOW_MACHINE`): a press acted on within 14 ms, sixty presses of a hundredth
of a second all seen (43 to 52 were), a page pictured within 90 ms. **None of that says a real Mac is quick enough.**
Switching App Nap off for the run brought a press from 57 ms to 35: Loopblade itself should ask not to be napped on a
Mac, as programs that make sound do. Not done yet; it needs the first Objective-C file.

## The full Windows sweep on `mac-port` (2026-11-29)

Run in this folder, with its own build and its own copies of the seven Homebrew plug-ins beside the program. It has no
ASIO SDK and no stem networks, so those two are not covered here.

| Test | Result |
|---|---|
| Engine | 273 tests, 3,640,873 checks, 0 failures |
| Host | 34 of 34 plug-ins, 7 of 7 Homebrew present |
| Apart | 34 of 34 plug-ins |
| CLAP | 84 checks, 0 failures |
| scan1000 | 6 checks, 0 failures |
| Sandbox | 2,103 checks, 0 failures |
| Crash reports | 48 checks, 0 failures |
| Start-up | 11 checks, 0 failures |
| Song | 1 failure in the sweep (5 late blocks of 5,864, 3 allowed); 0 late in four runs alone afterwards |
| Window | 11,388 checks, 11 failures: 10 menu checks, 1 drawn LFO point |
| clang-tidy | the same notes as `main`, none new |

What failed, and what was done:

- **Menus (10).** The test was not the program in front: this computer was in use. The same checks pass when it is, and
  failed the same way before the Mac work. Not a fault, and not fixed.
- **A point drawn on the LFO (1).** The test clicked at a fixed place, which is sometimes within reach of a point that
  is already there; the click then takes hold of that point and adds none. The test now looks for a clear place. The
  section passes alone (460 checks); the sweep was not repeated.
- **Song: late blocks.** Five blocks of 5,864 took longer than 10.7 ms while the sweep ran; none did in four runs alone.
  The computer was busy. Left as it is.
- **Song: a silent export**, found on running it again. The test's busy minute mutes channels at random and ends by the
  clock, so how it leaves them depends on the computer's speed: 6 of 6 muted is a silent song. The test now says how
  many were muted and unmutes them before the export. Passes (exit 0).

None of the four was caused by the Mac changes, and nothing in `Source` was changed for them.

## Loopblade.app (2026-11-29)

`tools/mac-app.sh <build folder>/bin <where to put it>` makes `Loopblade.app` from a finished build. Inside it:

- the program, in `Contents/MacOS`;
- `Contents/Info.plist` from `tools/mac/Info.plist`: name, version, the sentence a Mac shows when it asks about the
  microphone, and the two kinds of file (`.loopblade`, `.loopbladepack`) that open in it;
- an icon made from the Windows one, which is only 256 dots wide, so it is soft at the largest sizes;
- the seven Homebrew plug-ins in `Contents/Resources/Homebrew`. The program looks there, and for the stem models in
  `Contents/Resources/Models`, when it runs from inside an application (`os::shippedWith`); the tests and a program run
  from its build folder still look beside themselves.

It is signed without a name. `LB_SIGN_AS="Developer ID Application: ..."` signs it with a name, the hardened runtime and
`tools/mac/Loopblade.entitlements` instead; that path has never been run, because nobody has such a name yet.

`tools/mac-app-check.sh` opens it as a double-click would. On GitHub's Mac (public `a7ce542`): it was running and in
front after 5 seconds with one window named Loopblade, listed all seven plug-ins from inside itself, and closed within 2
seconds of being asked. It needs no library that is not part of macOS. The run's page keeps the application (zipped by
`ditto`) and a picture of the screen for a few weeks, under "Loopblade-mac".

What this does not make it:

- **For macOS 15 and later, Apple Silicon only.** That is what GitHub's Mac builds for by default. An older macOS or an
  Intel Mac needs the build told so, and LAME built to match.
- **Not notarised.** A Mac that downloads it turns it away ("Gatekeeper: rejected") until its user allows it in System
  Settings, Privacy & Security.
- **Seen only as one picture, never heard.** The picture of the screen from public `4348628` shows the window drawn
  as on Windows: the transport bar, the Home tiles, the blades at the side, the welcome tour, "7 plug-ins" in the bar
  at the bottom, and Loopblade's icon in the Dock. It also showed a red warning that pairing a controller is not on
  this system, put up at every start by the Bluetooth stand-in; that now waits until pairing is asked for.
- The microphone question and opening a song by double-click are written but untried.
