LOOPBLADE - TEST BUILD
======================

Thanks for trying Loopblade. It is a music studio for Windows: FL Studio's step patterns,
piano roll and playlist, and Ableton Live's session view and warping, in one program, with
every VST3 and CLAP plug-in on your computer one double-click away.

This is a test build. Things may break; that is what it is for.


STARTING
--------
Setup: run LoopbladeSetup, then start Loopblade from the Start menu. No admin rights are
needed; it installs for your Windows user only.
Zip: unpack the whole folder anywhere and run Loopblade.exe. Keep the Homebrew folder
beside it.

Windows may say "Windows protected your PC", because this build is not signed. Click
"More info", then "Run anyway".

Loopblade needs Windows 10 or 11, 64-bit. The first start shows a short tour. To hear
everything at once, open Home > Sample song and press Play it.


WHAT IS NOT IN THIS BUILD
-------------------------
- ASIO. Loopblade uses Windows' own low-latency and exclusive modes instead. If it feels
  late, try Settings > Sound > Use the lowest latency.
- Taking a song apart into stems (in the Sampler and in SCRAPCAT): the networks for it are
  not included. Loopblade says so if you try.


IF SOMETHING GOES WRONG
-----------------------
If Loopblade crashes, it writes a report on your computer. Nothing is ever sent anywhere
by itself. The next time it starts, it says so. The reports are in:

    %LOCALAPPDATA%\Homebrew\Loopblade\Crash reports

Paste that line into the address bar of File Explorer to open the folder, or press Ctrl+K
in Loopblade and choose "Crash reports and the log". Please send the "Crash ... .txt" and
".dmp" files of the same name, and Loopblade log.txt, to whoever gave you Loopblade. The
log lists songs opened and plug-ins loaded, so look through it first if that matters to you.

Ctrl+Shift+P shows how Loopblade is doing (frames, sound dropouts, memory), which is useful
to mention when something feels slow.

Your songs are saved where you choose (Music\Loopblade Songs to begin with). Settings and
unsaved work are kept in %LOCALAPPDATA%\Homebrew\Loopblade. Uninstalling leaves both alone.


LICENCE
-------
Loopblade is free software under the GNU Affero General Public License, version 3 (see
LICENSE.txt). Its source code is in the Source folder, with the source of JUCE, the framework
it is built on. NOTICE.txt lists the other code it uses and their licences. There is no
warranty: use it at your own risk, and keep copies of songs that matter.

To build it yourself: unpack both zips from the Source folder, install the Visual Studio 2022
Build Tools (C++), and in a Developer Command Prompt, in the Loopblade folder, run

    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DLB_WITH_ASIO=OFF -DLB_JUCE=<the JUCE-8.0.4 folder>
    cmake --build build --target Loopblade

README.md in the Loopblade folder says more.
