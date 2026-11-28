# Loopblade

A plug-in-first studio for Windows: a channel rack, piano roll, patterns and playlist; clip launching, warped audio and
device chains; a mixer; and every VST3 and CLAP plug-in on the computer one double-click away. Standalone program, C++20 and JUCE 8.

Run `build-Release\bin\Loopblade.exe`. Nothing needs installing.

| Blade | What it does |
| --- | --- |
| Home | Start, open, save, export, templates, the getting-started helper, the tour |
| Arsenal | Every plug-in, searchable, with favourites. New plug-ins appear by themselves |
| Rack | Instruments as rows, steps, the piano roll, the focused instrument's knobs |
| Playlist | Pattern, audio and automation clips along time |
| Session | Launch clips and scenes; record the performance into the playlist |
| Mixer | Strips, sends, side-chains, effects |
| Record | Guitars, basses and other instruments: amp, ten pedals, tuner, takes |
| Vocals | For a singer: Set me up, sections, big words, takes with stars, a headphone mix of your own. Details has every lane |
| Sampler | Chop, find and key samples; take a song apart into stems |
| Dubstep | Makes drums, talking basses and whole songs; every part can be kept or thrown again |
| House | Chord progressions with bass, tune and drums; follows your song's key and fills its gaps; saves MIDI |
| Social | Friends, parties with voice chat, songs to like and save, and several people working on one song |
| Settings | Sound, MIDI and surfaces, controllers and Bluetooth, look, accessibility, plug-ins, services |
| Help | Searchable help. F1 help, F2 info bar, F3 helper |

`docs/ARCHITECTURE.md` explains the design, the threads, and the licences (JUCE is AGPLv3 or commercial; the VST3 SDK is
GPLv3 or Steinberg's. Private use needs nothing; read it before giving the program to anyone).

## Homebrew tools

AC3D, BEAT-8, GRAIN-6, PUNCH-12, SCRAPCAT, TRIVET and VOICE-4 are part of the program: they live in `bin\Homebrew` and work
without being installed. If a newer version is installed, that one is used. After updating a plug-in, run
`tools\bundle-homebrew.ps1`. The Arsenal and the menus have a Homebrew section, and Home has a Homebrew starter.

## Ways round the limits

* Several cores: `Workers` helps the audio thread; Settings > Sound chooses how many. Output is identical to the bit.
* MP3 (320) and M4A (256) are written, and M4A read, by Windows' own codecs.
* Settings > Sound > Use the lowest latency finds the quickest driver. ASIO is built in (Steinberg's SDK 2.3.4 is in `deps\asiosdk`; leave it out to build without). Realtek ASIO is left out on purpose: it never returns from being closed.
* Settings > Plug-ins says which VST2 plug-ins you already have as VST3.
* A paired controller that is asleep is named, so that it can be woken instead of paired.

## Social

There is no server: everything goes directly between computers, encrypted, and only after Go online. Friends on the same
network find each other. From elsewhere, type `CODE address` in Add friend; the other router has to pass TCP port 47360, or
both computers use the same private network program. Windows Firewall asks once. A friend code is a fingerprint of a key kept
in `%LOCALAPPDATA%\Homebrew\Loopblade\Social`, so nobody else can answer to it. Songs on the shelf can be seen while their
owner is online. Design, limits and what a friend can and cannot do: `docs\ARCHITECTURE.md`.

## Plug-ins apart

Every plug-in runs in a process of its own (Settings > Plug-ins > Keep plug-ins apart; one plug-in can be let inside from the
Arsenal). A crash or freeze is contained, reported, and the plug-in is started again once by itself with its last known
settings; after a second crash within a minute it stays off until it is opened. Its window belongs to its own process too.

## Long audio files

Files over 30 seconds are played from disk. What is not WAV or AIFF at the sound card's rate is converted once into
`%LOCALAPPDATA%\Homebrew\Loopblade\Cache` (32-bit float; at most 20 GB, unused for a month goes). Up to five hours a file.
The built-in sampler still holds its sound in memory.

## Groove, clips, audio to MIDI and samples

The Groove tab of the Rack, the clip section under the Playlist and Session (To notes = audio to MIDI), Count beside Click for the count-in, and Ctrl+B for every sample on the computer.

## Files

* `.loopblade` is a song. The version before is kept as `.bak`. Unsaved work is copied every 30 seconds to
  `%LOCALAPPDATA%\Homebrew\Loopblade\Recovery`.
* `.loopbladepack` is a song to give away: samples, plug-in settings, rendered tracks, and plug-ins whose maker is listed
  under Settings > Plug-ins > Makers I am. Other plug-ins are never copied; the receiver gets a link to the maker.
  Opening a pack runs and installs nothing; installing a bundled plug-in takes two deliberate presses.

## Building and testing

    powershell -File build.ps1 all            # or: build.ps1 all Debug

| Test | Covers |
| --- | --- |
| `EngineTest [name]` | Model, undo, files, damage; sample-accurate timing, latency, sessions, automation; DSP; warping; real-time safety; stress; an hour's soak |
| `HostTest [name]` | Scans every installed VST3, then drives each in its own process |
| `HostTest --apart [name]` | The same, with each plug-in in a process of its own |
| `HostTest --clap` | CLAP hosting, against CLAP plug-ins of our own that watch whether the host keeps the rules |
| `HostTest --sandbox` | Kills and freezes plug-ins while a song plays; same sound apart as inside |
| `HostTest --song` | Thirteen plug-ins at once: play, edit, save, reopen, export, pack (run `HostTest` once before) |
| `EngineTest hub:` (part of the above) | Two and three copies talking over this computer: friends, parties, voice, shelf, editing together, hostile messages |
| `WindowTest folder [seconds]` | Draws every blade, uses it by mouse and controller, packs, surfaces, themes, then random use |

`.clang-format` and `.clang-tidy` are in the root; warnings are errors.

## Giving it to friends

`tools\make-friends.ps1` makes a test build in `dist\`: a setup .exe (Inno Setup, for the Windows user alone) and a zip.
It is built without ASIO (`-DLB_WITH_ASIO=OFF`, in `build-Friends`) and without the stem networks, and it carries the source,
JUCE's source, `LICENSE.txt` (GNU AGPL v3) and `NOTICE.txt`. `dist\symbols` keeps the matching `Loopblade.pdb` for reading
friends' crash dumps. Commit first: the source comes from the last commit.

## Rules worth keeping

* The audio thread never allocates, locks, waits or touches files. `EngineTest real-time` patches the program's imports and
  fails if it does. JUCE's `ThreadedWriter` locks, which is why `Recorder` has its own ring.
* Edit the project only through `Document::edit`; `validate` runs on every edit and every load.
* Add a device parameter at the end of its list in `Model.cpp`: files store names, but plans use positions.
* Foreign code is only called through `guarded`. It catches exceptions; it cannot undo memory corruption.
* A plug-in's parameters include 2048 MIDI stand-ins from JUCE's wrapper: use `Studio::usefulParams`.
