// The words of the tour: every blade, what it can do, and something to try.
#include "App/Help.h"

namespace lb
{
const std::vector<TourStop>& tourStops()
{
    static const std::vector<TourStop> t {
        { "Home", "Welcome to Loopblade",
          "Each blade at the side is one part of the studio, in the order a song is made: sounds, ideas, notes, the song, voices, the mix, the stage.\n\nThis tour visits all of "
          "them. Next goes on; "
          "Next blade skips the rest of a blade; Escape ends it. You can take it again from Home or Help.",
          "", "" },
        { "Home", "The bar at the top", "Play, stop, record and loop work the same on every blade, and so do undo, redo, the click and the count-in. Space plays.",
          "Hold the tempo and drag it. Double-click to type a number.", "Tempo" },
        { "Home", "One key for all blades",
          "The Key button is the key of the song. House and Dubstep write in it, samples can be shown in it, and Auto tune sings in it. Any of them can set it.",
          "Press Key and choose one, or let it be found from your notes or by listening.", "Key of the song" },
        { "Home", "Find anything", "Ctrl+K finds blades, plug-ins, tracks, patterns, places in the song, help, and things to do. Type a few letters and press Enter.",
          "After the tour, press Ctrl+K and type 'reverb'.", "" },
        { "Home", "Starting, saving, exporting",
          "Home holds new songs, starters, recent songs and favourites. Export writes the whole song or part of it, from one bar to another, with or without every track apart. "
          "Work is kept by itself "
          "every half minute in case something goes wrong.",
          "", "Export" },

        { "Arsenal", "Arsenal: every instrument and effect",
          "Every VST3 and CLAP plug-in on this computer, the seven Homebrew ones, and those built in. Each plug-in runs on its own, so one that crashes does not take the song "
          "with it.",
          "Type in the search. Double-click a tile to add it and open it.", "" },
        { "Arsenal", "Where things go",
          "An instrument becomes a row in the Rack with its own mixer track. An effect goes on the selected mixer track. Or drag a tile onto any blade: hold it over a blade and "
          "that section opens. A star keeps favourites at the front, and new plug-ins appear by themselves a few seconds after they are installed.",
          "", "" },

        { "Sampler", "Sampler: cut sounds up",
          "Opens any recording, finds its hits, tempo and key, and cuts it into slices. Kit puts the slices on keys, As it was and Flip make patterns, Clips lays them out in the "
          "song.",
          "Drop a song here and press Good parts.", "" },
        { "Sampler", "From a browser",
          "Sample hears what any other program plays (YouTube, a player), Loopblade itself, or a microphone, and keeps the last bars or a part you drag over. Nothing is downloaded or sent.", "",
          "Sample" },
        { "Sampler", "Taking a song apart",
          "Two parts gives voice and music; four gives drums, bass, the rest and voice. It happens on this computer and nothing is sent anywhere. Each part can be heard, cut up "
          "here, or put on a lane of its own. Good for a remix, or to study how a song is made.",
          "", "" },
        { "Sampler", "The sample library",
          "Ctrl+B opens every sample on this computer. Search by words, kind, tempo or key, switch off what you do not want, and show only what fits the key of the song. "
          "Right-click for Send to.",
          "", "" },

        { "Serrated Blade", "Serrated Blade",
      "Loopblade's own big synth, with a rave generator inside: wavetable oscillators on the Synth tab, sixteen sample layers on the Rave tab, and drag-to-move modulation: "
      "drag an envelope, LFO or macro onto any knob.",
      "Press Random, then play the keyboard at the bottom.", "Random" },
        { "Arsenal", "The Dubstep plug-in: ideas with bass",
          "New idea throws drums, growls, chords and leads in a style. Keep holds the parts you like while the rest change. Each part can have other notes or another sound.",
          "Double-click Dubstep here: it opens in a window of its own. Press New idea, then Play it.", "" },
        { "Arsenal", "Dubstep: from idea to song",
          "With a fill makes a turn-around. Build a song lays out intro, builds, drops, breakdown and outro with markers. Drag a row to the Playlist or the Session.", "",
          "" },

        { "Arsenal", "The House plug-in: chords that go together",
          "Choose a style and a key; New idea writes chords, bass, tune, arpeggio and drums. Click a chord to hear and keep it, right-click for others.",
          "Double-click House here: it opens in a window of its own. Press New idea, then Play it.", "" },
        { "Arsenal", "House listens to your song", "Listen to my song finds the key of your notes and chooses chords to go with them. Fill gaps adds to bars that have only drums.", "",
          "" },
        { "Arsenal", "House: from idea to song", "Build a song lays the idea out in parts: a club song, drops, pop, a short one, or parts like the song on a CD Blade deck.", "",
          "" },

        { "Rack", "Rack: beats and melodies",
          "Each row is an instrument. Click steps for a beat. Below, the piano roll holds melodies and chords; next to it are Sound, Velocity and Groove.",
          "Click some steps in a row and press Space.", "" },
        { "Rack", "Patterns",
          "A pattern is a loop of any instruments and any length. Make as many as you like: one for drums, one for chords, or one for all. They go into the Playlist or the "
          "Session by dragging. Play: song and Play: pattern switch between this loop and the whole song.",
          "", "Pattern" },
        { "Rack", "You played something good?",
          "Catch writes down what you just played on your keyboard, also when nothing was recording. With an empty song it finds the tempo too.",
          "Play a few notes, then press Catch.", "Catch" },
        { "Rack", "From loop to song",
          "The ... menu beside the pattern has Build a song. Your sounds are laid out in parts with markers, each with what belongs in it: an intro without bass, a breakdown "
          "without drums, a drop with everything. Shapes are club, drops, pop, short, or like a song on a CD Blade deck. One undo takes it back.",
          "", "" },

        { "Playlist", "Playlist: the whole song",
          "Patterns, recordings and automation lie along time on lanes. Drag to move, pull an edge for length, right-click for more. Markers name the parts.",
          "Drag a pattern from the Rack onto a lane.", "" },
        { "Playlist", "Recordings that follow",
          "Audio clips can follow the tempo, be cut, faded and crossfaded, and turned into notes. Send to passes a clip on to the Sampler, a deck or the key finder.", "", "" },
        { "Playlist", "Automation",
          "Right-click nearly any control and choose Automate. Its curve appears as a clip in the playlist that you can draw in, copy and move like any other. Plug-in controls, "
          "mixer faders, the tempo and the key of Auto tune can all move this way.",
          "", "" },

        { "Session", "Session: launch clips live",
          "Clips wait in slots and start on the next bar, so they always fit. A row is a scene and starts together; a column is a lane. It is the place to try what goes with what "
          "before deciding on an order. Record to playlist writes down what you launch, so that a jam becomes a song.",
          "Click a slot to launch it.", "" },

        { "Record", "Record: instruments",
          "Add a lane for a guitar, bass or another instrument; choose its input and watch the level. There is a tuner, an amp and ten pedals, and you can hear yourself through "
          "them. Loop recording keeps every take; choose the best, turn a take into notes, or open it in the Sampler.",
          "", "" },

        { "Vocals", "Vocals: for singing",
          "Set me up finds the microphone, makes a lane and sets the level while you sing. Choose a section and press Record: it plays in, stops by itself, and keeps every take "
          "with stars.",
          "", "Set me up" },
        { "Vocals", "Auto tune",
          "Pulls a voice to the notes of the key. Natural helps without being noticed, Pop is clean, Tight is straight, Robot is the hard effect. Speed is how quickly notes are "
          "pulled, Human keeps held notes alive, Flex leaves bends alone. Click a note to leave it out. Grey is what you sang, pink what comes out.",
          "", "Auto tune" },
        { "Vocals", "The key finder",
          "In the same place: My song listens while your song plays, Other sound listens to a browser, and File reads a recording. It tells the key, how sure it is, the tempo and "
          "the tuning. Send to tuners gives the key to the whole song and every tuner in it; Key changes writes them into the song.",
          "", "Auto tune" },

        { "Mixer", "Mixer: levels and effects",
          "A strip for each track, then returns and the master. Click an effect's name to open, switch off or remove it. Drag effects between tracks; hold Ctrl to copy.",
          "Select a strip and look below it.", "" },
        { "Mixer", "Ready-made sound",
          "FX CORE is a rack of six effects with one big knob each and twenty ready-made sounds. Modulation moves any control by itself: LFOs, steps, random, or the loudness of "
          "another track. Freeze turns a heavy track into a recording for a while, and back again whenever you like.",
          "", "Modulation" },
        { "Mixer", "Check my mix",
          "The Check tab measures loudness, peaks, width and balance, says what stands out in plain words, and compares with a finished song at the same loudness.",
          "Play your drop with Check open.", "Check" },

        { "CD Blade", "CD Blade: two decks",
          "Play songs like a DJ: sync, loops, hot cues, beat jump, effects, key lock, and a mixer. A DDJ-FLX4 works by itself when no other program holds it; any controller can "
          "be taught.",
          "Load a song on each deck, press Sync, and move the crossfader.", "View: Play" },
        { "CD Blade", "Library, set lists and USB",
          "Library holds your songs, rekordbox playlists, set lists and USB drives. Set lists can be put in the best order, played mixed by themselves, or made into a mix.", "",
          "View: Library" },
        { "CD Blade", "Keys",
          "Finds key, energy, tempo and cue points of your songs, and how sure it is of each key. Click the wheel to see only what goes with a key; choose a song to see what "
          "mixes best with it. What you know better, Fix puts right. Your files themselves are not changed.",
          "", "View: Keys" },
        { "CD Blade", "Back to your own song",
          "Record mix keeps what you do. Right-click a song to give its tempo and key to your song, to cut it up in the Sampler, or to use it as the reference of your mix.", "",
          "Record mix" },

        { "Social", "Social: friends",
          "Friends, parties with voice, songs to share, and working on one song at the same time, straight between your computers with no server between. You can send a friend a "
          "song with everything it needs, and keep favourites of theirs. Nothing goes online until you say so.",
          "", "" },
        { "Settings",
          "Sound card and buffer, recording, MIDI and game controllers, colours, text size and high contrast, plug-in folders, LivePilot, and which blades are shown. If sound "
          "crackles, a larger buffer helps; if playing feels late, a smaller one does.",
          "Sound card, recording, MIDI and game controllers, colours, text size and high contrast, plug-in folders, and which blades are shown.", "", "" },
        { "Help", "Help is always near",
          "F1 opens Help, F2 the bar that explains what you point at, F3 the steps to a first song, F11 the full screen, and Ctrl+K finds anything.", "", "" },
        { "Home", "The sample song",
          "One short song that uses both halves at once. The FL way: step patterns with swing, a bassline that slides, and a playlist with an automation clip. The Ableton way: "
          "scenes with follow actions, a breakbeat warped to the tempo, a clip envelope and a rack with macros. Everything in it is built in.\n\nThat was the tour: listen to "
          "it, or make something of your own.",
          "Click Sample song, then Play it.", "Sample song" },
    };
    return t;
}
}
