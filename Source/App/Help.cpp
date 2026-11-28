#include "App/Help.h"
#include "App/Studio.h"

namespace lb
{
const std::vector<HelpTopic>& helpTopics()
{
    static const std::vector<HelpTopic> t {
        { "Your first minute",
          "Open the Arsenal, double-click an instrument, and play your keyboard. In the Rack, click steps to make a beat or draw notes in the piano roll. Press the space bar to "
          "hear it.",
          "Arsenal" },
        { "Adding a plug-in",
          "Every VST3 and CLAP plug-in on this computer is in the Arsenal. An instrument gets its own row in the Rack and its own mixer track. An effect goes on the mixer track "
          "you have selected. "
          "You can also drag a plug-in onto the Rack or the Mixer.",
          "Arsenal" },
        { "New or updated plug-ins",
          "Install a plug-in while Loopblade is open and it appears by itself within a few seconds. If it lives in an unusual folder, add that folder in Settings > Plug-ins.",
          "Settings" },
        { "A plug-in is missing or switched off",
          "A song keeps the settings of a plug-in that is not installed, and they come back when it is. A plug-in that closed Loopblade while opening is switched off; choose "
          "Allow again in the Arsenal to retry.",
          "Arsenal" },
        { "When a plug-in crashes",
          "Each plug-in has a process of its own, so a crash does not touch Loopblade or the others. It is started again by itself with the settings from the last save or "
          "autosave. If it "
          "crashes again within a minute it is switched off; open it to start it once more. Settings > Plug-ins can keep plug-ins together, and the Arsenal can let a single one "
          "inside.",
          "Settings" },
        { "Long audio files",
          "Anything over 30 seconds plays from disk, so hours of audio take little memory. A long MP3 or FLAC is prepared once in the background, and its clip is silent until "
          "then. If the disk "
          "cannot keep up, that clip fades out and comes back; nothing else is affected.",
          "Playlist" },
        { "Patterns and steps",
          "A pattern can play any number of instruments. Click a step to switch it on; drag to paint. The length buttons add or remove bars. Swing delays the off-beats.", "Rack" },
        { "Piano roll",
          "Click to add a note, drag to move, drag its right edge for length, right-click to delete. Ctrl-drag selects. Up and Down transpose the selection, Ctrl+D duplicates it. "
          "Alt ignores the grid.",
          "Rack" },
        { "Velocity",
          "Under the piano roll, choose Velocity, Range, Chance or Release. Drag to draw, Shift-drag for a straight ramp, and drag the marker of a chosen note to move all the "
          "chosen "
          "ones together. Range lets a note stray a little each time, Chance leaves it out now and then. The Velocity tab has tools for many notes, and a shaper for the whole "
          "instrument: drive, compand, out low and high, range and lowest, random, and clip, gate or fixed.",
          "Rack" },
        { "The tempo",
          "Hold the tempo and drag up or down for whole steps, or use the wheel. Double-click it to type any number. With a controller, go to it, hold A and push up or down.",
          "Home" },
        { "The timeline",
          "Along the top of the Playlist: the whole song, where you drag the window to look somewhere else and drag it up or down to zoom; locators, where a double-click adds one "
          "and a click jumps to it; "
          "the loop, whose ends and middle can be dragged; and the beats, where dragging along scrolls, dragging up or down zooms, and a click moves the playhead. Minutes and "
          "seconds are at the bottom.",
          "Playlist" },
        { "The loop",
          "The bar under the Playlist's buttons has the loop in numbers. /2 and x2, or [ and ], change its length; < and >, or Shift with them, move it by its own length. Clip "
          "loops "
          "the selected clip (Ctrl+L), Part loops between the markers round the playhead. In and Out limit what is recorded on a lane to the loop.",
          "Playlist" },
        { "Looper and beat repeat",
          "Two effects for any mixer track. Looper: one button records, finishes, overdubs and plays; Undo takes the last overdub back; To playlist keeps it as a clip, because "
          "what "
          "is in a looper is not saved with the song. Beat repeat catches a slice and repeats it in time, by chance if you like.",
          "Mixer" },
        { "The grid",
          "The Grid button, or the right-click menu, chooses a grid that follows the zoom, a fixed one from 8 bars to 1/256, triplets, or any number to a bar. Ctrl+1 makes it "
          "narrower, Ctrl+2 wider, "
          "Ctrl+3 triplets, Ctrl+4 snapping on or off, Ctrl+5 fixed or following. Alt while dragging ignores it. The piano roll has a grid of its own. Alt and the wheel change "
          "how tall rows are.",
          "Playlist" },
        { "Arranging a song",
          "In the Playlist, click to place the selected pattern. Drag clips and their edges, right-click deletes. Right-drag in the ruler sets a loop. Ctrl+wheel zooms, "
          "Shift+wheel scrolls.",
          "Playlist" },
        { "Launching clips",
          "In the Session, click a slot to launch it on the next bar, or a scene to launch a row. A lane played from the session ignores the playlist until you press Back to "
          "arrangement.",
          "Session" },
        { "Recording a performance", "Press Record to playlist in the Session and launch clips. When you stop, what you did is in the Playlist.", "Session" },
        { "Audio clips and warping",
          "Drop an audio file on the Playlist or Session. Select it to set its tempo, pitch, gain, loop and warp markers in the clip section below. Warped clips follow the song's "
          "tempo.",
          "Playlist" },
        { "The sample library",
          "Samples on the Rack, Playlist or Session, or Ctrl+B anywhere, opens every sample on this computer: search by name, kind, one-shot or loop, tempo and key. Select to "
          "hear it, double-click or drag to use it, right-click for a sampler or a favourite. Nothing is copied or moved. The ... button adds folders, or leaves one out.",
          "Rack" },
        { "The Sampler section",
          "Drop a song or a sample on it, or right-click a sample or an audio clip and choose Open in the Sampler. Cut it at its hits, at beats or into equal parts; drag, add and "
          "remove edges by hand. Kit makes an instrument with a slice on each key, As it was and Flip make patterns, Clips puts the pieces on a lane. Good parts lists what loops "
          "best; Goes with it lists your samples that fit its tempo and key.",
          "Sampler" },
        { "Taking a song apart",
          "In the Sampler: Vocals + music, or Four stems. It happens on this computer, on the graphics card when that works, in well under the time the song lasts. Added "
          "together the stems are exactly the song. The voices are taken out by UVR-MDX-NET (the Ultimate Vocal Remover project), the rest by Demucs v4 (Meta, MIT licence), both "
          "on this computer.",
          "Sampler" },
        { "Fades and crossfades",
          "Select an audio clip in the Playlist and drag the orange dots at its top corners. The clip section has their length and shape in numbers. Drag a clip so that it "
          "starts inside the one "
          "before, then right-click it and choose Crossfade with the clip before.",
          "Playlist" },
        { "Metronome and count-in",
          "Click, at the top, switches the metronome. The button beside it chooses how many bars are counted before recording starts, and how the click sounds. While it counts, "
          "the song stands still; a note played just ahead of the first beat is put on it. All of it is in Settings > Recording too.",
          "Rack" },
        { "The clip section",
          "At the foot of the Playlist and the Session: everything about the selected clip. The Clip button shows and hides it. Audio clips have their tempo, warp markers, gain, "
          "pitch, loop and fades there; pattern clips their groove, and Make unique.",
          "Playlist" },
        { "Swing and groove",
          "In the Rack, the Groove tab under the steps. Choose a groove, or drag its steps: sideways is earlier or later, up and down is how hard. Timing, Velocity and Chance say "
          "how much. Keep it saves the feel of a pattern for others; Keep groove in the clip section takes it from a recording. Write into notes makes it permanent.",
          "Rack" },
        { "Audio to MIDI",
          "Select an audio clip and press To notes in the clip section. Drums, one-note melodies and chords are each listened for in their own way; the notes come as a new "
          "pattern "
          "beside the recording, which stays as it is. Clean, dry recordings work best; chords and full mixes always need checking in the piano roll.",
          "Playlist" },
        { "Recording notes", "Press Record, then Play. Notes from your keyboard go into the selected pattern. Rounding to sixteenths can be switched off in Settings > Recording.",
          "Rack" },
        { "What do I plug in?",
          "An electric guitar or bass: an audio interface, into an input marked INST or Hi-Z, or a USB guitar cable or amplifier. A voice: a microphone into an audio interface, "
          "or a USB "
          "microphone. The computer's own sockets are quiet and noisy, and Bluetooth is no good for recording. Connect, in Record and Vocals, lists what is plugged in, marks what "
          "it is "
          "good for, checks the level, and finds the quickest driver.",
          "Record" },
        { "Singing a song",
          "Press Set me up once: it finds the best microphone, makes a lane, asks about headphones and sets the level while you sing. Choose a section at the left (the markers of "
          "your song) and "
          "press Record: the bars before play, you sing, and it stops by itself. Then Hear it, Again, or Keep, which goes on to the next section. Every take is kept; choose "
          "between them under "
          "the words and give stars. Music, Me and Room change only what you hear. Words under a line such as [Chorus] show up with the marker of that name. R records, H plays "
          "back, K keeps.",
          "Vocals" },
        { "The Vocals section in detail",
          "Press Details. Lanes for a lead, doubles, harmonies and ad-libs, each with a place in the stereo picture. Chain gives the chosen lane a sound: natural, pop, rap, airy, "
          "warm or "
          "telephone. The "
          "pitch you sing runs by at the top right, and Lyrics keeps the words with the song. Takes work as in Record.",
          "Vocals" },
        { "The Record section",
          "For guitars, basses, voices and anything else that comes in through the sound card. Choose the input device, add a lane for the instrument, pick its input and watch "
          "its "
          "meter; the tuner is on the right (click it for another input). Hear it plays you back through the lane's effects: use headphones, and a small buffer. Several lanes can "
          "be armed at once. With Loop takes on, every time round is a take; double-click one to use it, and the one it replaces is kept.",
          "Record" },
        { "The Loopblade ten",
          "Ten plug-ins that come with the program, so there is nothing to install. Loom is a synth of two threads that change shape. Ember levels slowly and warmly; Spark is a "
          "fast, punchy compressor. Both can be keyed from another track. Poise is an EQ that moves only when the sound passes its threshold. Cinder adds warmth in three bands. "
          "Vast is a very large reverb. Drift is an echo that wobbles and ages. Snap changes the front and the rest of every hit. Strata presses three layers from above and lifts "
          "them from below. Pulse cuts the rhythm of the song into a sound. They are in the Arsenal and in the Mixer's effect menu.",
          "Arsenal" },
        { "FX CORE",
          "Six effects side by side on one track. 1. Pick a ready-made sound at the top, or click a slot's name to choose an effect. 2. Turn its Amount. 3. Turn CORE to move all "
          "six "
          "together: left is less, right is more. On and Off switch one effect and keep its amount; Stutter and Power cut have a Hold button instead. Point at any knob and the "
          "info bar "
          "says what it does to the effect that is in now. Fine-tune shows two more knobs for each effect and the output knobs: In (level into the effects), Filter (left cuts "
          "highs, right "
          "cuts lows), Width, Tone (darker or brighter), Mix and Out. The same effects are in SCRAPCAT.",
          "Arsenal" },
        { "Removing an effect",
          "In the Mixer, click the effect's name at the top of the track's strip and choose Remove. It is also in the menu of a lane in the Playlist, and behind the three dots on "
          "the effect "
          "itself. Ctrl+Z brings it back.",
          "Mixer" },
        { "CD Blade",
          "Two decks and a mixer. Choose a song and press Load A or Load B (or drag it there), press Play, press Sync on the other deck, and move the crossfader. Every song is "
          "listened to when "
          "it is loaded: tempo, beats, key, energy (1 calm to 10 all out) and where its parts begin. Goes with A sorts the list by what mixes best; In key with A leaves only "
          "songs whose key "
          "goes with it. Match key shifts a song by as few semitones as it takes. Auto cues puts the hot cues where the song changes. Record mix keeps what you hear; Last mix "
          "puts it in the "
          "playlist or saves it. A DDJ-FLX4 is used by itself when no other program holds it; Controller teaches any other, and shows what came from it last. The eight pads have "
          "modes, on screen and on the controller: hot cues, beat jump, beat loop, two pages of effects that last while a pad is held, and key shift. < and > jump by the number "
          "of beats between them. The effect is so many beats long as < and > beside it say, on deck A, B or both. Loop in held for half a second loops four beats. BPMs, beats "
          "and hot cues in a collection exported from rekordbox (an XML in Documents) are read by themselves; the rest are found by listening.",
          "CD Blade" },
        { "Set lists, drives and mixes",
          "In CD Blade, Library gives songs all the room. On the left are your songs, your set lists, the playlists of a rekordbox collection, and every USB drive with its own playlists. "
          "Drag songs onto a set list, or right-click them. Set list puts them in the best order, plays them mixed by itself, or makes a mix of them as a file. USB takes playlists in and puts "
          "yours on a drive, in a folder called Loopblade; what is on the drive already is never changed. CD players find those songs by folder; for playlists on their screens, import the "
          "file For rekordbox.xml into rekordbox and export from there.",
          "CD Blade" },
        { "Keys of songs",
          "In CD Blade, press Keys, then Listen. Every song gets a key, how sure that is, what else it may be, its energy, tempo and cue points. Keys next to each other on the wheel sound well "
          "together: click one to see only what goes with it. Choose a song to see what mixes best with it. Fix sets a key by hand or halves and doubles a tempo. Your files are not changed.",
          "CD Blade" },        { "Auto tune and keys",
          "In Vocals, press Auto tune. Tune this voice puts it on the chosen voice; Natural, Pop, Tight and Robot are ready-made. Speed is how quickly notes are pulled (0 is the robot), Human "
          "keeps held notes alive, Flex leaves bends alone. Click a note to leave it out. My song and Other sound find the key while something plays, File finds it in a recording; Send to "
          "tuners gives it to every tuner in the song. Key changes writes them as automation. It adds about 25 ms, so while recording you hear yourself a little late.",
          "Vocals" },        { "How the blades work together",
          "From left to right as a song is made: sounds (Arsenal, Sampler, Serrated Blade), ideas (the House and Dubstep plug-ins, in Arsenal), notes (Rack), the song (Playlist, Session), voices and instruments (Record, Vocals), the mix "
          "(Mixer), and the stage (CD Blade). One tempo and one key at the top go for all: House and Dubstep write in that key, the sample library can show only what fits it, Auto tune "
          "tunes to it, and any of them can set it. Right-click a sound anywhere for Send to: the playlist, a sampler, a deck, or the key finder. Or drag it onto a blade.",
          "Home" },        { "Find anything",
          "Ctrl+K opens a box that finds blades, plug-ins, tracks, instruments, patterns, markers, help and things to do. Type a few letters, choose with the arrows, and press Enter.", "Home" },
        { "Catch what you played",
          "Loopblade remembers the last two minutes you played. Press Catch in the Rack, or Ctrl+Shift+R, and the last phrase becomes a pattern. In an empty song its tempo is found too.", "Rack" },
        { "Build a song",
          "From a loop to a song: in the House plug-in press Build a song, or in the Rack open the menu beside the pattern. The sounds are laid out in parts with markers: a club song, drops, pop, a short "
          "one, or parts like the song on a deck of CD Blade. It goes after what is there, and one undo takes it back.",
          "Rack" },
        { "Check my mix",
          "In the Mixer, press Check and play. It shows how loud the song sounds (LUFS), its peaks, width and balance, and says what stands out. Choose a reference song, or send one there, to "
          "compare at the same loudness with Hear the reference. Numbers help; your ears decide.",
          "Mixer" },        { "Serrated Blade",
          "Serrated Blade is Loopblade's own big synth with a rave generator inside. Synth: three oscillators, each in one of four modes: Wavetable (14 tables, or a WAV of your own, "
          "unison up to 16, ten warps), Granular (grains from a sample or the table: size, spray, scan speed), Spectral (a table's or a sample's harmonics moved, stretched, cut and "
          "tilted) or Multisample (a folder of samples, placed on the keys by the notes in their names); plus a sub and noise. Tables: draw your own wavetable, frame by frame or by "
          "its harmonics, then use it on an oscillator. Clips: eight clips of notes that play with the song or while a key is held. "
          "Rave: sixteen sample layers like an old rave sampler: drop sounds from the list or your files, set start and loop points on the waveform (Ctrl+click, Ctrl+right-click, Shift+click), "
          "reverse, dirt, a stretched voice, pitch envelopes, and a delay in time. Synth to layer plays the synth once and keeps it as a layer. Filters: two, twelve kinds. "
          "Mod: four envelopes and eight LFOs, made by knobs or drawn by hand (click the picture); drag any of them, or a macro, onto a knob to make it move that knob. Matrix: 32 slots. "
          "FX: a six-slot rack, an EQ and a three-band compressor, in the order you choose. Play: voices, glide, arpeggiator, MPE (each note bends, presses and "
          "slides on its own; Slide and Note pressure are sources to drag onto knobs) and a pad that plays Macro 1 and 2 at once. Double-click a macro's name to "
          "name it. Hover over any knob: the line at the bottom says what it does. Sounds > Share this sound makes one file with every sample in it; Open a "
          "shared sound unpacks one into your sounds.",
          "Serrated Blade" },
        { "Sending a sound to a pad",
          "Right-click a sample, an audio clip or a song and choose Send to: PUNCH-12, GRAIN-6 and AC3D in the song take it on their chosen pad, and SCRAPCAT finds its chords.",
          "Sampler" },
        { "Controller buttons and scripts",
          "Settings > Buttons chooses what each controller button does: any blade or thing Find anything knows, or a script. Pick a Shift button and every other button gets a second job "
          "while it is held. A script is a few lines that run one after another: names from Find anything, wait 2 beats, wait next bar, key ctrl + s, tempo +2, say words, run another "
          "script. Give a script keys of its own, such as Ctrl+1, and it runs from the keyboard too.",
          "Settings" },
        { "Dragging MIDI and combining patterns",
          "Drag a pattern out of the Rack or the Playlist into another program or a plug-in: it goes as a MIDI file, one track for each instrument. Drop a MIDI file on the window, a row "
          "of the Rack or a lane of the Playlist to bring it in; on a row every note plays on that instrument. In the Playlist, right-click a clip and choose Combine with what plays "
          "with it: everything heard there becomes one pattern.",
          "Playlist" },
        { "Sampling from a browser",
          "In the Sampler, press Sample, choose what to hear (other programs, Loopblade itself, or a microphone), then Listen, and play something. Press Detect for its tempo and Last "
          "4 bars to keep "
          "what you just heard, or drag over the picture and press Take, or use Record. Each one is saved in Music, Loopblade, Captures and opens in the Sampler. Nothing is "
          "downloaded: it is "
          "what your computer plays, as it plays. Whether you may release music made with someone's recording is up to its owner.",
          "Sampler" },
        { "Finding samples",
          "Words must all be there, in any order: deep kick. A minus leaves out: snare -roll. A bar means either: clap|snap. Quotes keep words together. bpm:120-130, key:Am and "
          "kind:bass work "
          "too, and everyday words are understood: bd, hh, vox, 808, fx. The key box keeps what sounds well in a key. Untick a sample to leave it out of every search; the ... "
          "button switches "
          "whole folders off and on, and lets Loopblade listen for the keys that names do not say.",
          "Playlist" },
        { "Pedals",
          "Ten pedals for guitars and basses: overdrive, distortion, fuzz, squeezer, wah, chorus, flanger, phaser, tremolo and octaver. In Record, choose a lane by its name and "
          "press "
          "Pedals. The first click on a pedal shows its knobs, the next switch it on and off. For a bass, turn Blend down on the dirty ones to keep the low end. They are in the "
          "Mixer's effect menu too.",
          "Record" },
        { "Freezing and bouncing",
          "Right-click a mixer strip, a row of the rack or the name of a lane. Freeze records what the track plays in the playlist, effects and tails included, and plays that "
          "instead, so its "
          "plug-ins rest; the fader, pan and sends still work, and Unfreeze brings everything back. Session clips and the loop of one pattern are silent on a frozen track. "
          "Flatten makes it "
          "audio for good. Bounce makes an audio copy: of a track, of a clip (right-click it), or of a pattern or one row of it (right-click the row).",
          "Mixer" },
        { "Dragging things about",
          "Samples, plug-ins, clips, takes, slices and ideas can be dragged. Hold them over a blade and that section opens. On a lane or a session slot they become clips; on a "
          "mixer strip a sound "
          "gets a lane that plays through it and an effect goes on it; on the name of a row in the rack a sound replaces its sound, elsewhere a new sampler is made. Pull a clip "
          "out of the "
          "playlist, or a slice out of the waveform, to take it along. Sounds can come from Explorer, and go to it.",
          "Playlist" },
        { "LivePilot",
          "LivePilot can work on the song that is open here as it does in Live. It is let in through port 9879 of this computer (Settings, Services); Live keeps 9878. A LivePilot "
          "set up with "
          "LIVE_MCP_PORT=9879 talks to Loopblade. A track is a lane with its instrument and mixer track, a clip slot is a session slot. Everything it does can be undone.",
          "Settings" },
        { "Samples that are locked",
          "Ableton packs are encoded for Live alone, so Loopblade cannot read them and does not list them; the sample list says how many. To use one, put it in a set in Live and "
          "export or "
          "freeze and flatten it to WAV.",
          "Sampler" },
        { "The Dubstep plug-in",
          "Double-click Dubstep in Arsenal, or find it with Ctrl+K: it opens in a window of its own and stays open while you work. New idea throws drums, sub, three basses that talk to each other, and a lead, chords and riser if you switch them on. Keep holds a part while the rest is thrown again; "
          "Notes and "
          "Sound throw one alone. Play it puts the idea in a pattern and changes it as you go. Build a song lays out an intro, builds, drops and breakdown with markers. The "
          "basses are the "
          "Growl synth: open it in the Rack to shape them.",
          "Arsenal" },
        { "The House plug-in",
          "Double-click House in Arsenal, or find it with Ctrl+K: it opens in a window of its own. A progression of chords with bass, tune, arpeggio and drums. Click a chord to hear and keep it, right-click for another. Listen to my song finds your key and chooses "
          "chords that "
          "go with the notes at the playhead. Fill gaps finds the bars with nothing but drums and writes chords and bass there. Save MIDI is for other programs.",
          "Arsenal" },
        { "Recording audio",
          "Press R on a playlist lane, press Record, then Play. The take appears on that lane when you stop. Use headphones so the microphone does not hear the speakers.",
          "Playlist" },
        { "Automation",
          "Move a control in any plug-in, then press Automate at the top of its window. Built-in knobs and faders: right-click and choose Automate. The curve appears at the "
          "bottom of the Playlist.",
          "Playlist" },
        { "Several tracks at once",
          "In the Mixer, press Select and click tracks, or Ctrl-click and Shift-click any time. The chosen button sets their level, resets, mutes, solos, routes, or deletes them "
          "all; "
          "Ctrl+Z brings them back. Their faders move together. Returns and the master are apart, on the right.",
          "Mixer" },
        { "Modulation",
          "Right-click any knob, or a strip for its volume and pan, and choose Modulate with. The Modulation tab of the Mixer has LFOs, random, drawn steps and envelope "
          "followers; each "
          "can move many controls by its own amount, on top of automation. For a control inside a plug-in, touch it and press Move last touched.",
          "Mixer" },
        { "Mixing",
          "Select a strip to see its effects below. Right-click it for sends and its output. A compressor, or a plug-in with a side-chain, can listen to another track: use its "
          "... menu.",
          "Mixer" },
        { "MIDI keyboards and knobs",
          "Plug one in and play. A MiniLab 3 is found by itself: its pads play the channel rack, one channel each; its knobs move the macros of a rack on the track, else the selected instrument; its faders the first four tracks; Shift and the pads play, stop, record and loop. Right-click any knob and choose Learn to bind your own. Other programs, phones and tablets can play Loopblade over OSC (Settings > MIDI).", "Settings" },
        { "Control surfaces",
          "In Settings > MIDI, choose Mixer surface for a Mackie Control device. Use Commands to make any pad or button start playback, launch scenes and so on.", "Settings" },
        { "Using a game controller",
          "D-pad or left stick moves, A selects, B goes back, X and Y act on the thing, LB and RB change blade, Start plays, Back stops and, held, switches recording on or off; "
          "the right stick adjusts. Press the left stick to use "
          "it as a mouse, for plug-in windows.",
          "Settings" },
        { "Parties",
          "Start party in the Social blade makes eight places. Click an empty one to invite a friend who is online. The bars show who is talking. A pop-up with a short laser "
          "sound tells you when someone joins; the ... button switches either off.",
          "Social" },
        { "Exporting", "Export on the Home blade writes WAV or FLAC, and every mixer track as its own file if you ask for stems.", "Home" },
        { "Splice, Loopcloud and SoundCloud",
          "Settings > Services opens each one. You sign in on its own page or in its own plug-in; Loopblade never sees your password. Downloaded samples show up under Places in "
          "the sample browser.",
          "Settings" },
        { "Something sounds wrong",
          "Stuck note: press Silence everything in Settings > Sound. Crackling: choose a larger buffer. No sound: check the output in Settings > Sound and that the master is not "
          "muted.",
          "Settings" },
        { "Friends and parties",
          "In Social, press Go online and give a friend your code. Friends on the same network are found by themselves. Over the internet, type their address after the code; "
          "their "
          "router must pass TCP port 47360 to their computer, or both use the same private network program. Invite a friend to a party to write, talk and work together.",
          "Social" },
        { "Voice chat",
          "Join voice in a party. Your microphone is only on while you are in voice and not muted, and voices are never recorded into your song. Use headphones. The microphone is "
          "the "
          "input chosen in Settings > Sound.",
          "Social" },
        { "Working on a song together",
          "The party's host presses Work on this song together; the others press Join the song. Notes, clips, samples and mixer moves appear for everyone, and Undo takes back "
          "only your "
          "own. When two people change the very same thing, one of the changes wins. Send plug-in settings sends what is inside the plug-ins. Everyone needs the same plug-ins to "
          "hear them.",
          "Social" },
        { "Sharing songs with friends",
          "Put this song on my shelf makes a pack that friends can see, like, favourite and save while you are online. Only what is on your shelf can be seen.", "Social" },
        { "Saving and recovery",
          "Ctrl+S saves, and the version before is kept beside it as a .bak file. An unsaved song is copied every thirty seconds and offered back after a crash.", "Home" },
        { "The sample song",
          "Home > Sample song opens a short song that shows the FL side (step patterns, slides, the playlist, an automation clip) and the Ableton side (scenes, follow "
          "actions, a warped break, a clip envelope, a rack with macros) together. It opens as a new song, so saving it asks where and the sample stays as it is.",
          "Home" },
        { "Crash reports",
          "Should Loopblade itself crash, it writes what happened and where into a report, with a minidump for a debugger, in its Crash reports folder, and says so the "
          "next time it starts. Both stay on this computer: nothing is ever sent anywhere. The same folder keeps Loopblade log.txt, a line for each song opened, plug-in "
          "loaded or warning given. Ctrl+K > Crash reports and the log opens it.",
          "Help" },
        { "Performance numbers",
          "Ctrl+Shift+P, or a click on the CPU figure at the bottom right, shows how Loopblade is doing: frames a second and any freezes, how much of its time the "
          "sound takes and any dropouts (the bottom bar counts them too), memory for Loopblade and for the plug-ins in processes of their own, and how long it took to start.",
          "Help" },
        { "Keyboard shortcuts",
          "Space: play or stop. Ctrl+S save, Ctrl+Shift+S save as, Ctrl+O open, Ctrl+N new, Ctrl+Z undo, Ctrl+Y redo, Ctrl+H the undo history (or right-click Undo), Ctrl+E export. F1 help, F2 info, F3 helper, F4 Copilot, Ctrl+Shift+P performance numbers. Alt+1 to Alt+9: "
          "blades. Ctrl+R record, Ctrl+L loop, Ctrl+B samples, Ctrl+F find a plug-in. The bottom two letter rows play notes while Typing plays notes is on.",
          "Help" },
    };
    return t;
}

const std::vector<HelperStep>& helperSteps()
{
    static const std::vector<HelperStep> s {
        { "Check your sound", "Pick your speakers or headphones in Settings. If you can hear the starter song, this is done.", "Settings",
          [] (const Studio& st) { return st.audio.devices.getCurrentAudioDevice() != nullptr; } },
        { "Add a plug-in instrument", "In the Arsenal, double-click any green tile.", "Arsenal",
          [] (const Studio& st)
          {
              for (auto& c : st.doc.get().channels)
                  if (c.inst.kind == DeviceKind::plugin) return true;
              return false;
          } },
        { "Make a beat or a melody", "In the Rack, click some steps, or draw notes in the piano roll.", "Rack",
          [] (const Studio& st)
          {
              for (auto& c : st.doc.get().channels)
                  if (c.inst.kind == DeviceKind::plugin)
                      for (auto& p : st.doc.get().patterns)
                          if (p->notes.contains (c.id) && ! p->notes.at (c.id).empty()) return true;
              return false;
          } },
        { "Add a plug-in effect", "Select a mixer track, then press + Effect.", "Mixer",
          [] (const Studio& st)
          {
              for (auto& t : st.doc.get().tracks)
                  for (auto& d : t.fx)
                      if (d.kind == DeviceKind::plugin) return true;
              return false;
          } },
        { "Launch something live", "In the Session, put a pattern in a slot and click it.", "Session",
          [] (const Studio& st)
          {
              for (auto& l : st.doc.get().lanes)
                  if (auto* rt = st.engine.builder.lane (l.id); rt != nullptr && rt->uiPlaying != 0) return true;
              return false;
          } },
        { "Arrange eight bars", "In the Playlist, place clips until the song is at least eight bars long.", "Playlist",
          [] (const Studio& st) { return st.doc.get().songLength() >= st.doc.get().barLength() * 8; } },
        { "Save it", "Press Save on the Home blade.", "Home", [] (const Studio& st) { return st.doc.getFile() != juce::File(); } },
    };
    return s;
}

void setInfo (juce::Component& c, const juce::String& s)
{
    c.getProperties().set ("info", s);
}

juce::String infoFor (juce::Component* c, juce::Point<int> screen)
{
    for (; c != nullptr; c = c->getParentComponent())
    {
        if (auto* i = dynamic_cast<InfoClient*> (c))
            if (const auto s = i->infoAt (c->getLocalPoint (nullptr, screen)); s.isNotEmpty()) return s;
        juce::String tip;
        if (auto* t = dynamic_cast<juce::TooltipClient*> (c)) tip = t->getTooltip();
        if (tip.isNotEmpty() && dynamic_cast<juce::Slider*> (c) == nullptr) return tip;
        if (c->getProperties().contains ("info")) return c->getProperties()["info"].toString();
        const auto name = c->getTitle().isNotEmpty() ? c->getTitle() : c->getName();
        if (dynamic_cast<juce::Slider*> (c) != nullptr)
            return (tip.isNotEmpty() ? tip : name.isNotEmpty() ? name : juce::String ("Control")) + ". Drag up or down; double-click to reset; right-click for automation.";
        if (tip.isNotEmpty()) return tip;
        if (auto* b = dynamic_cast<juce::Button*> (c))
        {
            const auto label = b->getButtonText().isNotEmpty() ? b->getButtonText() : name;
            if (label.length() > 1) return label;
        }
        if (dynamic_cast<juce::TextEditor*> (c) != nullptr && name.isNotEmpty()) return name + ". Click, then type.";
        if (dynamic_cast<juce::ComboBox*> (c) != nullptr && name.isNotEmpty()) return name + ". Click to choose.";
    }
    return {};
}
}
