# Windows MIDI Sequencer: design

This is the design for **Windows MIDI Sequencer**, a new app in the Windows MIDI Services tool family. It records and plays MIDI, MIDI 2.0 first, and it combines clip launching, step patterns, generators and an ordinary timeline in one window. The comps are the HTML pages in this folder (pictures in `shots/`). Your answers to the first round are in section 22, and the phases table in section 20 shows how far building has got.

It covers what the app is and isn't, how a sequence is organized, where step sequencers and generators belong, how MIDI 2.0 shapes the design, recording, automation, clock and timing, the metronome, files, import and export (including DAWproject), provenance, what we can reuse (including the Sequencing API question), how it fits with the other tools (including MIDI Keyboard and MIDI Glass), phases, risks, and decisions. It doesn't cover code structure below the level of "which engine owns what". That comes with phase 1.

## 1. What it is, and what it isn't

- **It records and plays MIDI. That's all it does with sound.** No audio engine, no WASAPI or ASIO, no plug-ins, no mixer. The sound comes from your devices, from the General MIDI Synth in Windows MIDI Services, or from another app reached through a loopback.
- **MIDI 2.0 first.** Clips hold MIDI 2.0 data at full resolution: 16-bit velocity, 32-bit controllers, per-note pitch bend and per-note controllers, note attributes such as exact pitch. MIDI 1.0 devices get MIDI 1.0, and the app says ahead of time what they'll miss (section 5).
- **One sequence per window.** A sequence is the document, saved as a `.midisequence` file. Tracks run down the left. Each track has a row of clip slots (the clip launcher) and a timeline, side by side, sharing the same row.
- **Three kinds of clip:** notes (recorded or drawn), pattern (a step sequencer) and generator (notes worked out as it plays, from settings and a seed). All three launch, loop, link and sit on the timeline the same way.
- **Any number of tracks and clips, within reason.** Limits exist only to protect against a damaged or hostile file, and they're set far above what a person builds. The real numbers come from measuring in phase 0, not from a guess.

It isn't a notation editor, a DAW, a router (MIDI Patchbay does that) or a control surface (MIDI Glass does that). If we build something with audio later, it should open these sequences. That's one of the reasons the file format is plain and documented (section 9).

## 2. The comps

| Comp | What it shows |
| --- | --- |
| [1-main.html](1-main.html) | The main window: pinned rows, folders, the launcher beside the timeline, a track playing a launched clip, linked clips, automation drawn on a track, tags on the Tempo and meter track and on a track, recording into a slot, the metronome and MIDI Keyboard buttons, the clip editor at the bottom. |
| [1-main.html?theme=light](1-main.html?theme=light) | The same window in the light theme (picture: `shots/1-main-light.png`). |
| [2-piano-roll.html](2-piano-roll.html) | A notes clip in its own window, playing to a MIDI 2.0 destination: per-note pitch bend drawn on the notes, exact pitch, 16-bit velocity, per-note pan, ghost notes, a scale, per-note chance. |
| [3-pattern-clip.html](3-pattern-clip.html) | Pattern clips: lanes with their own length, per-step chance, ratchets, conditions, nudges and locks, and a melodic mode with accent and slide. |
| [4-generator-clips.html](4-generator-clips.html) | Generator clips: Euclidean rhythm, a chance melody that drifts from pass to pass, an arpeggiator. |
| [5-track-setup.html](5-track-setup.html) | A track's source and destination, echo while armed, recording from MIDI Keyboard, MIDI 2.0 or MIDI 1.0 per destination, each device's offset from MIDI Settings, start-up messages, a missing device. The launcher is hidden here. |
| [6-clock-sync.html](6-clock-sync.html) | Internal tempo or another device's clock, sending clock to several devices with offsets, MIDI 2.0 tempo messages, MIDI Time Code out, and the metronome. |
| [7-import-export.html](7-import-export.html) | Importing a Standard MIDI File, a DAWproject file and a MIDI Monitor capture, pasting from MIDI Monitor, exporting MIDI 2.0 clip files, a Standard MIDI File or DAWproject. |
| [8-provenance.html](8-provenance.html) | About this sequence: the same provenance block as MIDI Glass and MIDI Patchbay, plus where each clip came from. |

**Light and dark.** The other comps are drawn in the dark theme. The app follows the rest of the family: light and dark themes (or the Windows setting), and the background color and backdrop from the appearance flyout, like MIDI Glass and MIDI Patchbay. When the app is built, I'll match the comps as closely as WinUI allows and call out anywhere it can't.

## 3. How a sequence is organized

**A sequence** has a Tempo and meter track, any number of tracks and folders, a set of scenes (the launcher's columns), the clips those refer to, and tags.

**A track** has a name, a color, a source (where it records from), a destination (where it plays to), M, S and R buttons (mute, solo, record arm), automation lanes and a short list of start-up messages. One destination per track keeps the model simple. To play the same part on two synths, duplicate the track: the clips stay linked, so an edit reaches both.

**Folders** hold tracks and other folders. M and S on a folder apply to everything in it. A closed folder draws an outline of what its tracks play, so the song's shape is still visible.

**Pinned rows** stay at the top of the track list, the launcher and the timeline while everything else scrolls, like frozen rows in Excel. Any track or folder can be pinned. The Tempo and meter track is pinned by default. A pinned track still belongs to its folder (the folder's M and S still apply). It's just drawn in the pinned area, with the folder's name in front of it.

**Clips.** A clip is notes, a pattern or a generator, with a length and a loop. Clips sit in launcher slots and on the timeline, and **a clip can appear in many places: it's the same clip each time.** Edit it once and every placement changes. Make a copy to break the link. The timeline shows a link mark and a count. I chose linked by default because it's what makes patterns and loops practical: a beat used forty times is one beat, not forty.

**Launcher or timeline, per track.** A track follows the timeline until you launch a clip on it. Then it plays that clip until you stop it or choose Back to timeline (per track, or for every track from the transport). This is how Bitwig Studio and Ableton Live handle the same choice, and it means the launcher and the timeline never fight over a track. Launching is quantized (next bar by default), so a clip starts in time.

**Scenes** are the launcher's columns. Launching a scene launches every clip in it. An empty slot stops its track when the scene launches, unless you take the stop button out of that slot.

**The launcher can be hidden.** Then the timeline gets the width (comp 5). Someone who only arranges never has to see it.

**Tags mark moments.** A tag is a short piece of text at a moment, drawn as a label on the timeline (comp 1). A tag on the Tempo and meter track is about the whole sequence, like "Chorus" or "Key change". A tag on a track is about that track, like "Filter opens here" or "Retake this". Tags can have a color, can be dragged, and are listed in a Go to tag menu, so they double as bookmarks. They're kept in the file and go out as markers when you export (sections 11 and 12). A tag never sends anything to a device.

## 4. Step sequencers and generators: my recommendation

You asked whether step sequencing, probability and algorithmic sequencers should be the source of looping clips, or a separate app. **My recommendation is clips, in this app: a pattern clip for classic step sequencing, and a generator clip for algorithmic parts.** Here's why.

1. **They need everything a clip already has.** A transport, a clock, a destination, looping, launching, a place on the timeline, export. A separate app would build all of that again, and the two apps could only stay in time through MIDI clock over a loopback, which is looser than sharing one clock (section 8).
2. **A song mixes them.** A step-sequenced beat, a played bass line and a generated texture belong in one arrangement. With clip kinds, you build that arrangement in one place and export it as one thing.
3. **Other sequencers settled on this shape.** Logic Pro puts step sequencer patterns in the same tracks and Live Loops cells as ordinary regions. FL Studio arranges step patterns and piano roll patterns in one playlist. Ableton Live 12 added generators that write notes into a clip. In all three, patterns live beside ordinary clips.
4. **Converting between them is one command.** Make notes turns any pattern or generator into an ordinary notes clip you can edit by hand.

What I considered and didn't recommend:

- **A separate app.** Its one real advantage is a focused, touch-first screen, like a hardware groovebox. I'd get that from MIDI Glass instead: a Glass layout can launch clips and scenes and toggle steps over MIDI once the sequencer has remote control (phase 8). MIDI Glass's own button sequences stay small on purpose. Its design says loops and branches belong in a real sequencer, and this is that sequencer.
- **Track effects only** (arpeggiator, chance, repeat as effects on a track). Useful later, and the natural place to reuse MIDI Patchbay's transform steps, but they change notes that already exist. They don't replace patterns as something you write.

**Pattern clips (comp 3)** in the first version: drum lanes (one note per lane) and a melodic mode (one note per step, with accent and slide rows). Steps per pattern, step size and swing. **Each lane can have its own length**, so a 12-step hat against a 16-step kick drifts and comes back. Per step: on, velocity (16-bit), chance, ratchet (2 to 8 quick repeats, with a shape), condition (every Nth pass, first pass only, not the first pass), nudge (early or late), length, and locks (a controller value for that step only; on a MIDI 2.0 destination a lock can be a per-note controller, so it changes only that hit).

**How pattern clips work, as built** (October 10). A click turns a step on or off, and a drag up or down on a step sets how hard it plays. A right click looks at a step without changing it. The arrow keys move between steps, Space turns one on or off, and the inspector beside the grid has every setting, so the grid works from a keyboard too. A lane's conditions count that lane's own passes, so a step every second pass of a 12-step lane plays every 24 steps. Accent plays at full velocity. Slide makes a note run a quarter step into the next one, so a synth set to glide on overlapping notes slides to it. There's no slide time, because the synth sets that. Vary picks a new seed. **Make notes** swaps the pattern on that track for an ordinary notes clip that plays the same thing, for as many bars as it takes the lanes and conditions to line up (at most 64). Each step's chance stays on its note. The pattern stays in the sequence while another track uses it, and undo brings it back. Lanes are named from the General MIDI drum map, or by their note, or by a name you give them. **Not built yet:** locks, and the comp's choice of lane names.

**Generator clips (comp 4)** in the first version:

- **Euclidean rhythm.** Rings of pulses spread as evenly as possible over a number of steps, each with a rotation, note, velocity and chance.
- **Chance melody.** Notes from a scale within a range, with how busy, note lengths, velocity range, and **Keep from the last pass**: 100% repeats, 0% is new every time, and anything between drifts slowly. That last setting covers the "evolving loop" idea without a separate type.
- **Arpeggiator.** Plays what you hold on the track's source, or another track's notes, in the usual orders, rates and octaves, with latch. While an arpeggiator clip plays, it listens to the track's source whether or not the track is armed.

**How generator clips work, as built** (October 10). New Euclidean rhythm and New chance melody are in an empty slot's menu and in the timeline's. The editor shows a generator's settings where the piano roll goes. A Euclidean rhythm is a table of up to 16 rings. Each ring has its own number of steps, so rings of different lengths drift against each other like a pattern's lanes. A chance melody is a form: key, scale, lowest and highest note, how busy, keep from the last pass, the velocity range and the note length. The header sets the type, the length (1 to 16 bars), the step size and **Changes each pass**. With it off, every pass plays the same, and a ring's chance only decides which hits that one pass has. With it on, each pass rolls again, and a chance melody keeps as much of the last pass as you ask. Vary picks a new seed. Make notes turns a generator into an ordinary notes clip four passes long (at most 64 bars). **Not built yet:** the arpeggiator (an arpeggiator clip keeps its settings and plays nothing), the comp's ring drawing, and its four-pass preview.

Later candidates, in the order I'd look at them: per-lane speed and a fill mode for patterns; polyrhythm and "bouncing ball" generators; a generator that learns note-to-note movement from a clip you give it.

**The rule that makes all of this work: a result depends only on the clip's seed and the pass number.** Chance, conditions and generators are worked out from a random sequence seeded by the clip's seed (saved in the sequence) plus which pass this is. So playing from the start always gives the same hits, jumping back replays what you heard, and export writes exactly that. "Same" uses the same seed every pass. "Changes" mixes in the pass number. Keep from the last pass needs the previous pass, which the engine works out by running the earlier passes forward. That's cheap: it's a few hundred numbers, not sound.

## 5. MIDI 2.0 first

**What a clip stores.** Notes go into a note list at MIDI 2.0 resolution: start, length, note number, channel, 16-bit velocity, release velocity, attribute type and value, per-note pitch bend and per-note controller curves, and chance. Everything else is stored as the Universal MIDI Packet (UMP) message that was recorded or drawn: 32-bit controllers, registered and assignable controllers (RPN and NRPN), program change with bank, pitch bend, pressure, system exclusive, and Flex Data. The group is not stored. It belongs to the destination.

**MIDI 1.0 input.** A MIDI 1.0 device's notes are paired into the note list with their velocities scaled up using the MIDI 2.0 bit scaling spec (M2-115). That spec says scaling a value down after scaling it up gives back the original, so a part recorded from a MIDI 1.0 keyboard plays back to a MIDI 1.0 synth exactly as played. The spec only promises that when one implementation does both directions, which is one reason the app does its own conversion (next paragraph). Other MIDI 1.0 messages are kept as they arrived.

**What goes on the wire is decided per destination.** For each destination (device and group), the app reads the function block, or the group terminal block when that's all there is, and sends MIDI 2.0 or MIDI 1.0 to match. It converts in both directions itself. Windows only downscales for some endpoints, never because of what a function block declares, and it doesn't scale MIDI 1.0 up to MIDI 2.0 at all ([data translation](../../../../docs/kb/data-translation.md)). A per-track setting can force one protocol for a device that describes itself wrongly.

**What MIDI 1.0 can't say.** Per-note pitch bend, per-note controllers and per-note management have no MIDI 1.0 equivalent (UMP spec, appendix D.2.8), and a note attribute such as exact pitch has nowhere to go in a MIDI 1.0 note. A MIDI 1.0 destination doesn't get them. The app says so before it happens: a bar in the clip editor (comp 2), and a count in the export dialog (comp 7). Translating per-note expression to MPE for MIDI 1.0 synths that support it is a reasonable later option. The UMP spec allows for alternate translations like that, but MPE takes over channels, so it has to be a choice.

**Flex Data.** Tempo, time signature, key signature, chord names, lyrics and text live on the Tempo and meter track and in clips, are written to MIDI 2.0 clip files, and can be sent live. Devices that speak MIDI 2.0 can get Set Tempo messages next to MIDI clock (comp 6).

**MIDI-CI.** Program names come from the device over MIDI-CI Property Exchange when it offers a program list. The API already has this (`MidiCapabilityInquirySession.GetProgramListAsync`). Controller names (the controller list resources in M2-117) would let an automation lane say "Cutoff" instead of "NRPN 7:54", but the API doesn't have them yet. That's an API gap to file when we get there. A MIDI 2.0 clip file can also ask for a profile to be on before it plays (section 11), which the sequencer can do on the destination later.

**Note names.** Note 60 is C3, the same as the WinRT API's `MidiMessageHelper` and every other tool in the family. I checked MIDI Glass, MIDI Keyboard, MIDI Monitor, MIDI Patchbay, MIDI Scratchpad and the console, and they already agree, so nothing had to change. Other apps and manuals call note 60 C4, so the editors show the note number next to the name.

## 6. Recording

- **Arm a track (R) and play.** What arrives on its source is recorded, filtered by group and channel and by kind of message. System exclusive is off by default, so a device's chatter doesn't fill clips.
- **Echo while armed.** What you play goes straight to the track's destination, through the same translation as playback, so you hear the sound you're recording for. One echo hop through the service is the latency cost.
- **No keyboard at hand?** The track's source list has **MIDI Keyboard** (comp 5). It sets the track to record from the built-in Default App Loopback (B) and opens Windows MIDI Keyboard playing into Default App Loopback (A), on the track's channel. Arm the track and play with the mouse, touch or the computer keyboard, and echo plays the track's destination.
- **Three places to record:** on the timeline at the playhead (with loop recording that layers or replaces), into an empty launcher slot (it records for the launch length, then loops straight away), or **Capture**: every armed track keeps the last few minutes of what you played, and Capture turns it into a clip, even if you never pressed record.
- **Timing.** Windows timestamps each incoming message when it arrives. The app converts that to a bar and beat with the transport's start time and the tempo map. The device's own delay isn't known, so each source gets an optional "recorded late by" offset.
- Several tracks can record from one source (to layer a part on two synths), and the app opens one connection per source device and shares it.
- **What a track plays from the launcher** (October 19, Pete). Recording on the timeline also keeps what an armed track plays from launched clips, a generator's notes as it makes them included, merged with what comes in on its source into the one take. So a launcher performance can be recorded onto the timeline, and a track needs no source for that. What it plays from its own timeline isn't kept again. The engine hands over the rendered messages for the tracks being recorded (`SetRecordedTracks`, `TakePlayed`), before the destination changes them; where a launch or a stop cuts a clip off, it hands over a marker, and the take ends every note the track played that sounds past it (`RecordingTake::CutPlayed`), as it does at the end of the take. Notes from the source are left as they were played.
- Count-in and punch in and out come in a later phase.

## 7. Automation

- **Drawn on the track itself** (comp 1). Lanes open under their track on the timeline, and the arrow beside a track's name shows or hides them. A lane changes one thing: a controller, pitch bend, channel pressure, program change, or a registered or assignable controller (RPN or NRPN). Add one with the + on a lane's header, or with Add automation in the track's menu.
- **Points.** Each point has a position and a value. Values are kept at 32 bits, so nothing is lost on a MIDI 2.0 device. The line ramps from one point to the next, unless a point is set to hold until the next one, which makes a step. Before the first point a lane holds the first value, and after the last it holds the last.
- **Editing.** Click a lane to add a point, and drag a point to move it. Hold Ctrl and drag to draw. Double-click or right-click a point to type a value or make it hold. Delete removes the selected point. Each of those is one undo step. The chip in the lane's header shows the value at the playhead.
- **Clips have lanes too.** A clip's lane travels with the clip and loops with it, which is what a launched clip needs. The file, playback and exports handle clip lanes now. The editor for them comes later. Until then, a clip's lane shows as a dashed line over the track's lane wherever the clip plays.
- **Which one wins.** While a track plays a launched clip, the clip's lanes apply and the track's automation waits. On the timeline, a clip's lane for a controller wins over the track's lane for the same controller, but only inside that clip. The innermost lane always wins, so it's predictable.
- **How often values are sent.** A ramp goes out as steps, no more often than the automation interval set for that device in MIDI Settings (every 10 ms when it has none). The steps sit at fixed beat positions, spaced for the fastest tempo in the sequence, so they never come faster than that interval. A step goes out only when the value changes at the destination's resolution: 7 bits for most controllers on a MIDI 1.0 device, 14 bits for pitch bend, RPN and NRPN there, and 32 bits on a MIDI 2.0 device. So a 7-bit lane can't send more than 128 different values in a ramp, and a dense lane going to a MIDI 1.0 device is thinned on purpose, because a MIDI 1.0 cable carries only about a thousand controller messages a second.
- **Starting part way.** Playing from the middle, a loop going round, an edit while playing and unmuting a track each send every lane's value at that point, so a device is never left where an earlier pass put it.
- **Tempo and meter.** The Tempo and meter track draws the tempo as a line with a handle on each change. Drag a handle to change the tempo or move the change (the first one stays at the start). Double-click one to type a tempo. Right-click the track to change the tempo or meter there, make a tempo ramp to the next change, or delete a change. Selecting the tempo display opens the tempo and meter in effect at the playhead. When a meter change is added or removed, later meter changes stay on the same bar.
- **Exports.** A Standard MIDI File or clip file export includes the automation as ordinary messages.
- **Not built yet:** line and curve tools, and filling a selection with an LFO shape from MIDI Glass and MIDI Patchbay (the shared LFO wave code).

## 8. Clock, sync and timing

**How playback works.** Like the MIDI Player, the app hands each message to the service with the time it's due, and the service sends it then. The engine looks a short time ahead. The catch is that **a message handed over can't be taken back**, so a note you delete, a track you mute or a clip you launch inside that window still plays once. That's also why the engine keeps each note's end until it's almost due, instead of handing it over with the start. An end handed over early can't be taken back either, so after a restart, a jump or a launched clip it would cut off a new note on the same key. The Player looks 250 ms ahead. An interactive sequencer needs to react faster. My hypothesis was 100 ms. Phase 0 measured it (section 20): a message handed to the service arrives within a fraction of a millisecond of its time, whatever the look-ahead, so the service isn't what limits it. What's left is the engine's own thread, which woke up to 2 ms late on an idle PC. So the look-ahead can be much shorter than the Player's. I'd start at 40 ms, and have the engine stretch it when it sees itself waking late on a busy PC, never below 20 ms or above 250 ms. Launches quantized to a bar are exact as long as the bar is further away than that. A launch set to Immediately starts one window from now.

**Each device's offset is applied by the app, for now.** MIDI Settings lets you set how early to send to each device, and some transports work out a value of their own (Bluetooth MIDI and Network MIDI 2.0 do). A newer version of the service's scheduler sends each message that much early, up to one second, but the service in Windows doesn't do that yet, and that's the service people will have when this app ships. So the engine does it. It reads each device's offset by the same rule as that scheduler (the value from MIDI Settings when you chose one, otherwise the transport's), sends that device's messages that much early, and starts playback late enough that the device needing its messages earliest still gets them in time. The look-ahead for each destination is the base look-ahead plus that destination's offset, so a device with a large offset makes edits on its track take effect a little later, and only on that track. The track setup shows each device's offset (comp 5). Once the service applies offsets itself, the app has to stop, or they're counted twice. Nothing tells the app which service it has, and a marker written by the service would only reach versions of Windows that have it (section 22). So it's a setting: **Send early for each device's offset**, under Timing in the clock menu, on by default. The help beside it explains why it's there, and says to turn it off once your version of Windows MIDI Services sends early by itself, which its release notes will say. With it off, a track's setup still shows the device's offset and says that sending early is off.

**Panic** (called Silence until October 20, renamed and tinted red when Pete took it for a mute switch) uses the Player's rules, which were measured: note offs for what's sounding, then sustain off before all notes off, then all sound off and pitch bend center, only on the channels the track uses (Windows MIDI Services is multi-client, so the app must not silence other apps), sent at once and again after the look-ahead. Starting in the middle of a song first sends each channel's bank, program, controllers and pitch bend, like the Player's seek.

**Internal clock.** The Tempo and meter track is the clock: tempo changes and ramps, and time signatures.

**Metronome.** With no audio, the click is a note sent to a destination you choose: endpoint, group, channel and note, with its own velocity for the first beat of each bar. By default it plays the General MIDI Synth's side stick, the rimshot-like click at note 37 on channel 10 in the General MIDI drum map, when that synth is present. The engine schedules it like any other note, so it lands on the beat and follows the tempo and meter. It can play always or only while recording. Count-in comes with punch in and out. It's a button on the transport, with its settings in a flyout (comp 6). The settings belong to the PC rather than the sequence, because they name a device.

**Sending clock** (comp 6). MIDI clock pulses are scheduled from the tempo map like any other message, so a ramp and the notes stay locked together. The shared clock generator assumes one tempo at a time, so it isn't the right tool here. Start, Continue and Stop go out with the transport, and Song Position Pointer goes out when you move the playhead. Each device gets its own offset, the same idea as MIDI Clock.

**Clock and sync, as built (October 10).** The clock button opens a Clock and sync dialog. Its settings belong to the PC, not the sequence, because they name devices.

- **Send clock to:** a table with a row for each device: the device, its group, and whether it gets clock pulses, start and stop, and song position, plus its own offset in milliseconds. Stop goes out after the last pulse that was already handed over, so a follower never sees pulses after it stopped. When the timeline loop goes round, followers get a song position for the loop start, just ahead of the next pulse.
- **Also send the tempo itself to devices that speak MIDI 2.0:** a MIDI 2.0 Set Tempo message where playback starts, at each tempo change and once a beat through a ramp, just ahead of the pulse at the same moment. A MIDI 1.0 device gets only the pulses.
- **MIDI Time Code:** one device and group, 24, 25, 29.97 drop frame or 30 frames a second, and the time code at the top of the sequence (01:00:00:00 unless you change it). Time code counts the time on the wall from the top of the sequence, so a tempo change doesn't change it. The engine schedules the quarter frames itself, with the shared time code math, so they stay in step with the notes and the loop. A full frame message goes out when playback starts, when the loop goes round, and where it stopped.
- **Tempo comes from:** this sequence, or another device's MIDI clock (below).

The status bar says where the clock goes, such as "Internal clock, 124 BPM, sent to 1 device". Clock and time code to the same device count as one device. Measured through Default App Loopback on October 10: 203 pulses over 4.07 seconds at exactly 124 BPM, every gap 20,161 microseconds; 100 quarter frames a second at 25 frames a second; a full frame for 01:00:00:00 at the start, and one for where it stopped after Stop; Set Tempo for 124 BPM just ahead of Start; and no note messages, because every track played to a missing device.

**Following another device's clock** reuses the clock follower MIDI Patchbay's LFO uses: it turns pulses into a position and a tempo, and handles Start, Continue, Stop and Song Position Pointer. The honest limit is in the comp: the app can only plan as far ahead as the next pulse it expects, so following is looser than the internal clock. When you can, let the sequencer be the clock. If the clock stops arriving, playback stops (or, by choice, carries on at the last tempo).

**Following, as built (October 10).** Choose **Another device's MIDI clock** in Clock and sync, then the device and group. While following:

- That device's pulses set the tempo, and its Start, Continue, Stop and song position run playback. The sequencer's Play button says playback waits for that device, and the loop is off.
- Each pulse that arrives says exactly where the music is, and the music moves on at the pace of the last few pulses. Nothing is planned further ahead than the pulse after next, so a pulse that comes late, or at a new tempo, can only put that much in the wrong place.
- When the device starts without having sent its clock first, nothing plays until the first pulse arrives and shows where the downbeat is.
- If the pulses stop for eight pulses' time, or three tenths of a second, whichever is longer, playback stops. Carrying on at the last tempo isn't built.
- The status bar says "Following (device), 100.0 BPM", or that it's waiting for that device's clock. Devices that get the sequencer's own clock get the followed tempo passed on.

Measured through Default App Loopback on October 10, with the MIDI console sending 100 BPM: all 41 notes landed exactly on their pulses, and Stop, Continue and the clock going quiet each stopped or restarted playback.

**Not planned: following incoming MIDI Time Code.** MIDI Clock made the same call: it takes a phase-locked receiver and a way to bend the service's clock.

## 9. Files

**The sequence file is JSON** (`.midisequence`, in `Documents\MIDI Sequences`). Reasons: it matches MIDI Glass and MIDI Patchbay, so an assistant can read and write it with an agent guide like theirs; differences between two versions are readable; and the provenance block is shared code. MIDI is small: 100,000 notes and 20,000 other messages make a 4.4 MB file that opens in about half a second (section 20). If a recording-heavy sequence ever opens too slowly, a reader written for this format would be the first fix.

The shape, as phase 1 writes it:

```json
{
  "fileVersion": 1,
  "name": "Night Drive Sketch",
  "provenance": { "author": "Pat Example", "license": "CC-BY-4.0", "digitalSourceType": "composite" },
  "ticksPerQuarterNote": 960,
  "tempo": [
    { "tick": 0, "bpm": 124 },
    { "tick": 61440, "bpm": 124, "rampToNext": true },
    { "tick": 69120, "bpm": 128 }
  ],
  "meter": [
    { "tick": 0, "numerator": 4, "denominator": 4 }
  ],
  "tags": [
    { "tick": 61440, "text": "Chorus", "color": "#F2C14E" }
  ],
  "scenes": [
    { "id": "s-intro", "name": "Intro" },
    { "id": "s-groove", "name": "Groove" }
  ],
  "tracks": [
    {
      "id": "f-synths",
      "kind": "folder",
      "name": "Synths",
      "color": "#9C8CFF",
      "tracks": [
        {
          "id": "t-bass",
          "kind": "track",
          "name": "Bass",
          "color": "#5BC0EB",
          "source": { "endpoint": { "name": "Keystep 37" }, "group": "any", "channels": "any" },
          "destination": { "endpoint": { "name": "Moog One" }, "group": 0, "channel": 1, "protocol": "automatic" },
          "startup": [ "20C15100", "20B10764" ],
          "timeline": [
            { "clip": "c-bass-a", "tick": 15360 },
            { "clip": "c-bass-a", "tick": 30720, "length": 30720 }
          ],
          "slots": [ null, "c-bass-a" ],
          "tags": [
            { "tick": 46080, "text": "Filter opens here" }
          ],
          "lanes": [
            {
              "id": "a-expression",
              "target": "controller",
              "number": 11,
              "channel": 1,
              "points": [ [0, 1503238553], [30720, 3435973836], [46080, 1288490189, "hold"], [61440, 2362232012] ]
            }
          ]
        }
      ]
    }
  ],
  "clips": [
    {
      "id": "c-bass-a",
      "kind": "notes",
      "name": "Bass line A",
      "length": 15360,
      "loop": true,
      "seed": 20266,
      "origin": { "how": "recorded", "detail": "Keystep 37" },
      "notes": [
        [0, 403, 1, 40, 65535],
        [480, 403, 1, 40, 36044, 0, 0, 0, 60]
      ],
      "events": [
        [0, "40B14A00 80000000"]
      ]
    }
  ]
}
```

Groups and channels in the file count from 0, like MIDI Glass and MIDI Patchbay files. People and screens count from 1. Folders hold their tracks, the same way DAWproject nests them. A note is `[tick, length, channel, note, velocity]`, with release velocity, attribute type, attribute data and chance after those only when a note needs them, which keeps a big recording small. Per-note pitch bend and per-note controllers are ordinary messages in the clip, because that's what they are on the wire. Other messages, and start-up messages, are written as their UMP words in hex, the way MIDI Monitor shows them. Their group is ignored, because the destination decides the group. A placement's `length` is only there when it plays longer than its clip, looping. A lane's `target` is `controller`, `pitchBend`, `channelPressure`, `program`, `registered` (RPN) or `assignable` (NRPN). A controller lane has a `number`, and RPN and NRPN lanes have a `bank` and an `index` instead. A lane can also have a `name`. A point is `[tick, value]`, with `"hold"` after them when the value holds until the next point instead of ramping. Values run from 0 to 4,294,967,295 whatever the device takes, and playback scales them down. A track writes `"lanesOpen": false` only when its lanes are hidden. A track or folder writes `"height"` only when someone has made its row taller or shorter (24 to 480), and the sequence writes `"tempoHeight"` for the Tempo and meter row the same way. Clips can have `lanes` too, with ticks counted from the clip's start. Generator settings go in a `settings` object too (below). A file written at another `ticksPerQuarterNote` (by hand, or by another tool) is scaled to 960 when it's read, and keys this version doesn't know are kept and written back.

**A pattern clip** keeps its steps in `settings`. Its notes aren't saved, because they come from the steps:

```json
{
  "id": "c-beat-a",
  "kind": "pattern",
  "name": "Beat A",
  "length": 3840,
  "loop": true,
  "seed": 11,
  "settings": {
    "mode": "drums",
    "stepCount": 16,
    "stepTicks": 240,
    "swing": 54,
    "lanesKeepLength": true,
    "channel": 9,
    "lanes": [
      { "id": "p-kick", "note": 36, "stepCount": 16, "steps": [ [0, 57671], [4, 57671], [8, 57671], [12, 57671] ] },
      { "id": "p-hat", "note": 42, "stepCount": 12, "steps": [ [0, 36044], [9, 19660, { "ratchet": 3, "shape": "softer" }] ] },
      { "id": "p-open", "note": 46, "stepCount": 16, "steps": [ [14, 36044, { "condition": "2:2" }] ] }
    ]
  }
}
```

A step is `[index, velocity]`, counted from 0, with an object after them for anything that isn't the default: `chance` (percent), `ratchet` (2 to 8) and `shape` (`softer` or `louder`), `condition` (`firstPass`, `notFirstPass`, or `"1:2"` for the first pass of every two), `nudge` (ticks, negative is early), `length` (percent of a step, 50 when it isn't there), and in melodic mode `note`, `accent` and `slide`. A lane has a `note` and a `stepCount`, and `name`, `mute` and `solo` when they're set. `mode` is `drums` or `melodic`, and `swing` runs from 50 (straight) to 75. The clip's `length` is written for other readers, but it always comes from `stepCount` times `stepTicks`.

**A generator clip** keeps its settings the same way, and its notes aren't saved either:

```json
{
  "id": "c-euclid",
  "kind": "generator",
  "name": "Euclid 5/16",
  "length": 3840,
  "loop": true,
  "seed": 23,
  "settings": {
    "type": "euclidean",
    "stepTicks": 240,
    "eachPass": "same",
    "channel": 0,
    "noteLength": 50,
    "rings": [
      { "note": 64, "pulses": 5, "steps": 16, "rotate": 0, "velocity": 58982, "chance": 100 },
      { "note": 79, "pulses": 3, "steps": 12, "rotate": 1, "velocity": 52428, "chance": 70 }
    ]
  }
}
```

A chance melody's `settings` look like this:

```json
{
  "type": "chanceMelody",
  "stepTicks": 240,
  "eachPass": "changes",
  "channel": 0,
  "noteLength": 80,
  "scale": "minorPentatonic",
  "root": 4,
  "low": 64,
  "high": 76,
  "busy": 50,
  "keep": 75,
  "velocity": [32768, 62258]
}
```

`type` is `euclidean`, `chanceMelody` or `arpeggiator`. `eachPass` is `same` or `changes`, and `noteLength` is a percent of a step. A ring has a `note`, `pulses` (how many hits), `steps` (1 to 64), `rotate` (how many steps later it starts), `velocity` (16-bit) and `chance` (percent). A chance melody has a `scale`, a `root` (0 is C), `low` and `high` notes, `busy` (about how many steps play, in percent), `keep` (the percent kept from the last pass, used only with `changes`), and `velocity` as the lowest and highest 16-bit values. `scale` is `major`, `minor`, `dorian`, `phrygian`, `lydian`, `mixolydian`, `harmonicMinor`, `majorPentatonic`, `minorPentatonic`, `blues` or `chromatic`. Each type writes only its own settings. The clip's `length` is how long one pass is.

Section 28's generators (October 18) add these types and settings. Every melodic one writes `scale`, `root`, `low`, and `high`, plus `jump` (the largest jump in semitones) and `rootEnds: true` when they're set; a chance melody writes those two as well.

- `life` and `lifeDrums`: `rule` (`life`, `highLife`, or `seeds`), `start` (`scatter` or `cells`), `density` (percent), `cells` as `[step, row]` pairs counted up from the bottom row (only with `cells`), `voice` (`lowest`, `highest`, or `all`), `births` (`plain` or `only`; an older file's `accent` plays like `plain`), `join`, `settled` (`startAgain`, `addCells`, or `hold`), `restartEvery` (passes, written when it's set), and for drums, `drums` as each row's note from the bottom up.
- `learn`: `from` (`tune`, `clip`, or `words`), `tune` (0 Ode to Joy, 1 Frère Jacques, 2 Twinkle, Twinkle, Little Star), `memory` (how many notes back, 1 to 3), `keep` (the chance a pass repeats the one before), `learned` as `[position, gap, hold]` triples (scale steps from the key note, seven to an octave, then steps), with a fourth number, how hard the note was played from 1 to 5, when the clip said, `learnedFrom` (the clip's name), and `text`.
- `words`: `text`. `evolve`: `busy`, `weights` (five percents: small steps, rise and fall, syncopation, motif, ending on the root), and `mutations`. `infinity`: `busy`, `interval` (scale steps per step of the series), and `voices`.
- `lSystem`: `axiom`, `grammar` as an object from each symbol to what it becomes, and `angle` in degrees. `changeRinging`: `bells`, `method` (`plainHunt`, `plainBob`, or `grandsire`), and `handstrokeGap`.
- All of them (October 19): `velocity` as the lowest and highest 16-bit values, as a chance melody has, and `velocityBy`: `steady`, `beat`, `swell`, or `random` for any of them, or the type's own: `age` or `crowding` (Life), `surprise` or `learned` (Learn), `speech` (Words), `evolved` (Evolve), `fourths` or `distance` (infinity), `climb` or `depth` (L-system), and `lead`, `strokes`, or `treble` (change ringing). Without it, a clip plays its type's first.
- Listening (October 19, section 29), for `learn`, `life`, `lifeDrums`, `evolve`, and `changeRinging`: `listen` (`clip` or `track`), `listenId`, and `keepListening: true` when it's on. Evolve and change ringing also keep what they learned once as `learned` and `learnedFrom`, as Learn does; Life keeps the cells it heard in `cells`, and `learnedFrom`. Evolve writes `soundsLike` (percent, 70 when it's missing).
- A clip whose seed was typed as words keeps them as `seedWords`, next to `seed`.

**Rules carried over from the other tools:** a file from an older version is converted with the original copied to an Earlier versions folder (MIDI Patchbay's rule). A file from a newer version is opened read-only rather than saved over, so newer settings aren't lost (the guard MIDI Patchbay and MIDI Glass got in October). A sequence or MIDI file can arrive by double-click from the internet, so every count and length in it is capped and checked, the way the SMF reader already does it.

**Undo.** MIDI Patchbay keeps a whole copy of the patch per undo step. That won't scale to a sequence with a hundred thousand notes, so the sequencer undoes by change: an edit to notes records only the notes it took out and put in, and small things (a track's settings, the tempo map) keep a before and after copy. The history stays under a memory ceiling by forgetting its oldest steps, but always keeps the newest.

## 10. Import

- **Standard MIDI Files** (.mid, .midi, .kar, .rmi, .smf) through the same reader as `MidiStandardFileReader`: formats 0, 1 and 2, karaoke text, chord symbols, and its limits for hostile files. Each file track becomes a clip on a new track (or clips on the selected track). The file's tempo is used when the sequence has none. Its program, volume and pan changes can become start-up messages. Its markers become tags. Its copyright text stays with the clips it came from.
- **MIDI 2.0 clip files** (.midi2). This needs a reader we don't have yet. It's the same reader the MIDI Player is waiting for, and both are waiting on reference files from another implementation to prove they read what others write.
- **DAWproject files** (.dawproject) from Bitwig Studio, Cubase, Studio One and the other apps that support the format (section 12).
- **Captures from MIDI Monitor and the console.** A CSV capture (MIDI Monitor's Save as CSV, or the console's `endpoint monitor --capture-format csv`) has exact times and every UMP message, so a jam you captured plays back exactly as it happened, one track per group. A .mid capture is MIDI 1.0 at 960 ticks per beat. Text captures with UMP words, and MIDI Monitor's .bin files, have no times, so they're laid out one message per step, which suits a set-up dump.
- **Paste.** UMP words copied in MIDI Monitor paste into a clip (comp 7).
- **Captures and paste, as built (October 10).** File > Import reads the CSV that MIDI Monitor and the console save (the console writes words as `0x1234ABCD`, MIDI Monitor without the `0x`), and Open and drag and drop take a `.csv` too. Each group becomes a track that keeps its messages' own channels, made the same way as recording, with times turned into ticks at the sequence's tempo. Clock, stream and utility messages are left out and counted. Ctrl+V, or File > Import > Messages copied in MIDI Monitor, puts MIDI Monitor's Copy as UMP words on the selected track at the playhead as a new clip: one message a step (1/32 to 1/4), or all at once for a set-up dump. A `.mid` capture already comes in as a Standard MIDI File. Code in `CaptureImport.cpp`, 5 tests. Not seen on screen yet. Not built: MIDI Monitor's text captures and `.bin` files.
- A small later change to MIDI Monitor could add "Open in Windows MIDI Sequencer" for a selection.

## 11. Export

**MIDI 2.0 clip files** (the MIDI Association's MIDI Clip File, M2-116-U, the format MIDI 2.0 calls SMF2). From the spec: the extension is `.midi2`; the file starts with `SMF2CLIP`; everything after that is UMP, big endian; any Set Profile On messages come first, then the ticks per quarter note message (the sequencer writes 960); every message after the profiles has a delta clockstamp in front of it; the configuration header may hold one Set Tempo, one Set Time Signature and set-up messages such as bank, program, volume and pan (our start-up messages); the sequence starts with Start of Clip and ends with End of Clip. Tempo changes in a standard MIDI file may only fall where a MIDI clock would (every 1/24 of a quarter note, per the UMP spec), so the exporter puts them there. The sequence name, clip name, composer and copyright go in as the standard Flex Data text messages (the sequence name as the one the spec calls Project Name). MIDI 2.0 has no marker message, so tags go in as the general text message the spec calls Unknown Metadata Text Event.

**Whole sequence.** The MIDI Container File, the format meant to hold several clip files as tracks, isn't published: the MIDI Association's clip file page still says it "will have" one. Until it is, the choices are one clip file per track in a folder (my default), or one clip file with every track on its own group and channel (which loses the track structure and fails when two tracks share a channel). When the container format is published, whole-sequence export should move to it.

**Standard MIDI Files** (.mid, format 1, one track per track) through `MidiStandardFileWriter`, which already turns MIDI 2.0 into MIDI 1.0 by the rules in the data translation article and counts what it had to leave out. The export dialog shows that count before you export (comp 7). Tags become marker events: the sequence's tags in the first track, and a track's tags in that track.

**DAWproject** keeps the most structure of the three (section 12).

**Patterns, generators and notes with chance** are written the way they play from bar 1, with their saved seeds. A file holds notes, not the settings that made them.

## 12. DAWproject

[DAWproject](https://github.com/bitwig/dawproject) is an open format (MIT license) for moving a song between music apps. Version 1.0 is stable, and Bitwig Studio, Studio One, Cubase, Cubasis, VST Live and n-Track Studio support it. A `.dawproject` file is a ZIP holding `project.xml` and `metadata.xml` (UTF-8 XML), plus any audio and plug-in files. Times are in beats or seconds.

It suits this app better than a Standard MIDI File because it keeps the structure. Tracks nest inside folder tracks, the arrangement has clips with loops, the clip launcher has scenes and slots, and there are markers, tempo changes and time signature changes. A note's velocity is a number from 0 to 1, and notes can carry per-note expressions, so MIDI 2.0 resolution survives.

| DAWproject | In the sequencer |
| --- | --- |
| `Track` with `contentType="notes"`, its `name` and `color`, and its `Channel`'s mute and solo | A track |
| `Track` holding other tracks | A folder |
| `Arrangement` lanes: a `Clip` holding `Notes`, with `playStart`, `loopStart` and `loopEnd` | Clips on the timeline |
| `Scenes`, with a `ClipSlot` for each track | Scenes and launcher slots |
| `Note`: `time`, `duration`, `channel`, `key`, `vel`, `rel` | A note, with 16-bit velocity and release velocity |
| `Points` for `channelController`, `pitchBend`, `channelPressure` and `programChange` | Automation lanes and clip lanes, at 32-bit resolution |
| `Points` inside a `Note`, for expressions such as `transpose`, `pressure`, `timbre` and `pan` | Per-note pitch bend, poly pressure, and Registered Per-Note Controllers 74 and 10 (section 61). Gain and formant are counted and left out. |
| The `Transport` tempo and time signature, `TempoAutomation`, `TimeSignatureAutomation` | The Tempo and meter track, with ramps from linear points |
| `Markers` on the arrangement, and markers in a track's lanes | Tags on the Tempo and meter track, and tags on tracks |
| `metadata.xml`: title, artist, composer, copyright, website, comment and others | The sequence name and the provenance block |

**Import.** Note tracks, folders, clips, scenes, automation, markers and the tempo map come in. Audio tracks and clips, plug-ins and mixer settings don't, and the import dialog says how many of each it left out. DAWproject has no MIDI devices, so imported tracks have no destination yet. The dialog lists them so you can choose one for each, with the name of the instrument the track played in the other app as a hint.

**Export.** Tracks, folders, clips, scenes, automation, tags and the tempo map go out. Patterns and generators go out as the notes they play, like the other exports. Linked clips go out as copies: the format can point one clip at another's content, but I'd write copies until we've seen other apps read that. What doesn't fit: destinations (there's nowhere to put a MIDI device, so the destination's name goes in the track's comment), system exclusive and other raw messages (the format leaves low-level MIDI events out on purpose), and registered and assignable controllers (RPN and NRPN). The export dialog counts them before you export, like the Standard MIDI File export.

**Two pieces of work it needs.** The files inside a ZIP are usually compressed. The family now has one ZIP implementation for this, with our own deflate code written from the spec (RFC 1951), and MIDI Glass and the Troubleshooter already use it (done October 10). So import can read compressed files, and export can compress them too. The XML is read with the XML reader built into Windows (XmlLite), which refuses DTDs by default. A file can come from anywhere, so sizes, counts and how far a file expands are capped, like every other import.

**Proving it works** needs files from the apps that write DAWproject. The format's repository has no sample project files (its test data is one audio file), so I'd open our exports in at least one of those apps and import files they wrote.

### DAWproject, as built

Import is on File > Import, and Open and drag and drop take a `.dawproject` file too. Export is on File > Export. The reader and writer (`DawProject.cpp`) don't use XAML, so the unit tests compile them unchanged.

- **Reading.** XmlLite with DTDs refused. A file is capped at 32 MB of project XML, 65,536 zip entries, 1.5 million elements, 96 levels deep and 1 MB of text, and what it makes is capped at the sequence limits. A damaged file and a file that's too large each get their own message. A file that isn't a zip with `project.xml` in it is "not a DAWproject file". Only `project.xml` and `metadata.xml` are ever extracted: audio and plug-in files in the zip are never opened.
- **What comes in.** Note tracks and folders (a track that holds tracks), with name, color, mute and solo. The master, effect returns and VCAs stay out. A track with no `contentType` counts as notes when it has an instrument. Clips on the timeline and in scene slots, in beats or seconds (seconds go through the tempo map). A loop that starts part way in is the same loop turned round, so it becomes a looping clip that starts at its own beginning. Clips that play the same content the same way become one linked clip. Clips inside a clip play as part of it. Notes straight on a track's lane become one clip at the start. Automation of controllers, pitch bend, channel pressure and program change becomes lanes on the track or in the clip, at 32 bits. Markers become tags. The tempo map and meter changes come in, with ramps from linear points, and a tempo point that doesn't say how it moves on holds. The title, artist and copyright come from `metadata.xml`.
- **The dialog.** It lists each note track with a device list, starting on the General MIDI Synth, and the instrument the track played in the other app. Right after the window opens it waits up to 4 seconds for the device list, so the lists aren't empty. Below that, it says what was left out: audio tracks, audio clips, instruments and effects, automation of mixer and plug-in settings, and per-note expressions. Into a new, untouched sequence, the file takes the sequence's place, scenes and all. Into a sequence with work in it, the file's tracks are added and its scenes come after the sequence's own. Either way it's one undo step.
- **What goes out.** Tracks and folders with mute, solo and color. Every timeline placement as its own clip (linked clips as copies). Scenes and slots. Track and clip lanes for controllers, pitch bend, pressure and program. Tags as markers (`Markers` on the arrangement, and `markers` in a track's lanes, as the schema spells them). The tempo and meter maps. A recorded clip's controllers, pitch bend, pressure and program changes go out as automation points that hold, so a recorded sustain pedal isn't lost. Patterns and generators go out as the notes Make notes would give, at most 64 bars. A track with a fixed channel writes that channel on its notes and points, because that's what plays. Each track's comment names its device ("Played on Moog One in Windows MIDI Sequencer"). Times, velocities and values have enough decimal places to come back exactly, and there are no timestamps, so the same sequence always gives the same file.
- **What an export leaves out** is counted in its message, after it's written: system exclusive, per-note and other messages in clips, start-up messages, and RPN and NRPN lanes.
- **Tests.** Seven: a round trip of the sample sequence; the exported XML's comments and escaping; a project shaped like another DAW's (plug-ins, an audio track, a group, the master, shared content, a loop turned round, automation, markers, tempo and meter changes, a scene); seconds on the timeline; patterns; what's counted; and junk (not a zip, no project, not XML, a DTD, too deep, half a file). 155 tests in all.
- **Checked in the app** (October 10): the import dialog, choosing a device, the import, and an export through the save dialog whose file names the right devices. The first run found three defects: the device lists were empty when the file was opened at start-up, four empty scenes came before the file's, and the tempo display didn't change after an import. All three are fixed, and the second run confirmed it. Tag labels now pick black or white text when a color from another app is too strong for the usual dark text.
- **Not built:** per-note expressions in either direction (counted and left out), poly pressure automation, and audio and video beyond counting them. Not yet tried with a file from Bitwig Studio, Cubase or Studio One: the check used a file in the same shape as the format's published Bitwig example.

## 13. Provenance

**The sequence carries the same provenance block as MIDI Glass and MIDI Patchbay** (the shared `ContentProvenance` code): id, version, author, organization, web page, license (SPDX), created, the tool, how it was made (`digitalSourceType`) and the AI disclosure. New sequences fill author and license from the same author profile the other tools use.

**Each clip remembers how it began** (comp 8). That's what lets the app suggest how the whole sequence was made, and it's what you need before you share or sell a piece that uses someone else's file.

| A clip that was | Is described as (IPTC digital source type) |
| --- | --- |
| Recorded from a performance | `digitalCapture` |
| Drawn, typed in, or set step by step in a pattern | `digitalCreation` |
| Made by a generator | `algorithmicMedia` |
| Imported from a file | kept with its `basedOn` source: the file name and the file's own copyright text |
| Written by an AI assistant | `trainedAlgorithmicMedia`, with the AI disclosure (who checked it, and the model when known) |

The sequence as a whole is usually a mix, which IPTC calls `composite`, or `compositeSynthetic` when at least one part was made with generative AI. The app suggests one, and you choose. The shared provenance code now knows `digitalCapture` and `composite` (done October 9). MIDI Glass shows them as "Recorded from a performance" and "Put together from several sources", and the layout and patch agent guides' checkers accept them.

**What reaches an exported file:** a MIDI 2.0 clip file has standard messages for the sequence name, clip name, composer and copyright, and a Standard MIDI File has text events for the same. A DAWproject file's `metadata.xml` has room for the title, artist, composer, copyright, website and a comment. None of them has room for the rest, so the full record stays in the sequence file. Signed packs for sharing sequences (like MIDI Glass's) can come later and reuse the same pack code.

**As built (October 11).**

- File > About this sequence opens the comp 8 dialog (`MainWindowProvenance.cpp`). It uses MIDI Glass's words for the shared fields: Made by, Company or group, Website and License. A website must be `https://` or empty, or Save stays on the dialog and says why.
- The copyright notice for exports is its own field, `"copyright"` in the sequence file. Standard MIDI File, clip file and DAWproject exports all write it.
- The suggestion comes from the clips in use (`SequenceProvenance.cpp`, 5 tests):
  - One kind of clip suggests that kind, and a mix suggests `composite`.
  - Any clip from an AI assistant suggests `trainedAlgorithmicMedia`, or `compositeWithTrainedAlgorithmicMedia` when other clips are there too. That's the term MIDI Glass uses for help from AI, so this replaces the `compositeSynthetic` named above.
  - Imported clips alone keep the default, `digitalCreation`.
- When a source type involves generative AI, the dialog asks how a person was involved and which AI model was used.
- An imported Standard MIDI File's copyright notice goes with each of its clips ("file.mid, “notice”"). When the file replaces a new, untouched sequence, its notice also becomes the sequence's.
- A sequence saved for the first time without a provenance block gets one, filled from Your info for sharing, with the suggested source type.
- "Save these as your info for sharing" updates the profile that all the tools share.
- Seen on screen (`seq-check-info.ps1`): open, reject an `http://` website, save, reopen with the values kept, and undo.

## 14. What it reuses

**Can it reuse the Sequencing WinRT API?** For files and the model, yes. For playback, no.

- **Use:** the Standard MIDI File reader and writer, the sequence model's tempo map, time signature map and bar and beat maths, and `MidiSequenceBuilder` for anything that hands a sequence to other code. In-repo tools compile these shared native sources directly, the way the MIDI Player does, so the app pays no cost for crossing the API boundary on hot paths. This is `src/in-box/Inc/midi_file_sequence.*`, `midi_file_smf_reader.*` and `midi_file_smf_writer.*`.
- **Don't use `MidiSequencePlayer` as the engine.** It plays one linear sequence with a fixed look-ahead. It has no loops, no launching, no edits while playing, no recording and no external clock. MIDI Glass's design already argued against adding a live mode to it, and I agree: a second way of working would make a stable, tested player worse. Instead, the sequencer gets its own engine, built on the Player's measured rules for scheduling, silence and chasing state (section 8).
- **API that could follow, after this release's API lock:** a MIDI 2.0 clip file reader and writer in `Windows.Devices.Midi2.Utilities.Files`, with this app as the first user and the MIDI Player as the second. That's the same way the Player shaped the file reader. A public live-sequencing engine is not something I'd offer until third parties ask for one.

From `midi-app-shared`: the endpoint catalog and endpoint matching (device presence, missing devices), service status, window chrome, settings, the appearance flyout, single instance and file handoff, provenance and author profile, the time code generator, the clock follower, LFO shapes, the channel voice message builders, and later the AI assistant prompt and the pack code. From the MIDI Player: the Composition drawing approach for notes and grids (a pool of visuals sized to what's on screen) and its General MIDI names.

## 15. How it fits with the other tools

- **MIDI Monitor and the console:** their captures import, and MIDI Monitor's copied messages paste (section 10).
- **MIDI Clock:** can be the master clock for the sequencer and your hardware through a loopback, or the sequencer can be the clock (comp 6).
- **MIDI Patchbay:** play a track to a loopback and use Patchbay's steps in between. Later, its transform steps could become track effects inside the sequencer.
- **MIDI Glass:** a touch surface for the sequencer once remote control exists (phase 8): launch clips and scenes, run the transport, toggle steps. The sequencer can make the layout for you (section 16).
- **MIDI Keyboard:** a keyboard button on each track, in the piano roll and in the pattern editor opens Windows MIDI Keyboard already set to that track's destination, group and channel, so you can try a sound without leaving the app. Record from MIDI Keyboard (section 6) opens it on a loopback instead, so what you play is recorded. The sequencer starts `midikeyboard.exe` by its full path in the sequencer's own folder, never through a search path. MIDI Keyboard opens a new window each time it starts, which is fine for a first version.
- **MIDI Player:** plays what the sequencer exports, and shares its reader and drawing approach.
- **MIDI Settings:** not on its toolbar. You said the toolbar is for utilities and setup, and the Player and Clock aren't there either.
- **Loopback Setup:** the destination list can make a loopback without leaving the app (comp 5).
- **AI assistants:** an agent guide for sequence files, like the MIDI Glass and MIDI Patchbay guides, is a later phase. The file format choices in section 9 are partly for this.

## 16. Remote control and MIDI Glass layouts

This is phase 8 work. You asked whether the sequencer could make a MIDI Glass controller for a sequence. It can, and it fits the way MIDI Glass layouts already work.

**Remote control.** The sequencer makes its own MIDI endpoint, named after the app, with the virtual device support in Windows MIDI Services. Anything that sends to that endpoint can control it: MIDI Glass, a hardware controller, or another app. The messages follow one published map, so a layout or a controller preset made for one sequence works with the next: launch a scene, launch a clip by track and scene, stop a track, run the transport, M, S and R for each track, and tempo. The sequencer sends state back on the same endpoint (playing, queued, recording, muted), so a surface can light up what's happening. The details of the map are a phase 8 job. I'd use messages that MIDI 1.0 controllers can send too.

**Make a MIDI Glass layout.** A command writes a `.midilayout` for the open sequence and opens it in MIDI Glass: a pad for each launcher slot, with the track names and colors and a column for each scene, a pad to launch each scene, stop pads, the transport, and M, S and R toggles for each track, all sending to the sequencer's endpoint. It follows the published layout format in the [layouts agent guide](../../../../docs/kb/midi-glass-layouts-for-agents.md) and passes that guide's checker. Because the layout finds the endpoint by name, it keeps working on another PC. Making it again after you add tracks writes a new file and leaves the old one alone, so changes you made in MIDI Glass aren't lost.

What I'll check in phase 8: MIDI Glass can already light a control from a note or controller it receives (its `feedback` block), which covers playing and stopped. Showing queued and recording as different states may need a small MIDI Glass change. A layout holds up to 64 pages of 1,024 controls, so a big sequence spreads over pages instead of making the pads tiny.

**As built (October 10).** Remote control is off until you turn it on in **File > Remote control and MIDI Glass**. Then the sequencer makes an endpoint named **MIDI Sequencer**, with one function block that covers all 16 groups. The map:

- Channels 1 to 15 of group 1 are tracks 1 to 15, in the order of the track list, with folders left out. Tracks 16 and up are on group 2 and up.
- On a track's channel, notes 0 to 63 launch the clips in scenes 1 to 64, note 64 stops the track, and note 65 sends it back to the timeline. Controllers 20, 21 and 22 mute, solo and arm it (64 and up is on).
- Channel 16 is the whole sequence. Notes 0 to 63 launch scenes 1 to 64, 64 stops every track, 65 sends every track back to the timeline, 96 plays, 97 stops, 98 records, 99 turns the loop on or off, 100 turns the metronome on or off, and 101 goes back to the start.

Notes act when they go on, so a MIDI 1.0 pad controller can send all of it. What goes back is the same notes and controllers: a note on at 127 for a clip that's playing or recording and for a transport button that's on, a note off when it isn't, and controllers at 127 or 0. When an app connects, it gets the whole state at once. A clip that sits in more than one slot lights only the slot it was launched from, in the launcher and on the surface. Queued clips aren't shown on the surface yet; that's the MIDI Glass change mentioned above.

**Make a MIDI Glass layout** writes a 1280 by 800 layout in the Studio Dark theme: 8 tracks by 8 scenes a page, up to 9 pages, with the transport and the page tabs in a band that stays on every page. Each track takes the theme's six colors in turn, so the layout follows any theme you switch it to; it doesn't copy the sequence's own track colors, which the layout guide keeps for controls that must be one exact color. It's saved where you choose, starting in `Documents\MIDI Layouts`, turns remote control on, and opens in MIDI Glass. The layout guide's checker finds no problems in it.

Checked on screen and on the wire through a loopback (October 10): the console's play, scene launch, mute and stop messages all acted, the lights came back for each, and the layout opened in MIDI Glass with the sequence's track and clip names.

## 17. Accessibility and keyboard

- Every grid has a keyboard path and a screen reader name: a launcher cell reads like "Bass line A, notes clip, scene 2, stopped", and a step reads like "Step 7, Closed hi-hat, on, velocity 73 percent, ratchet 3".
- No state is shown by color alone: M, S and R are letters, a playing clip has a triangle and an outline, a queued clip says which bar it starts on, and a recording slot says Recording.
- The piano roll can be used without a mouse: arrow keys move between notes, a cursor adds notes, and every value can be typed in the inspector.
- The family's existing rules apply (toggle state changes rather than clicks, names on template roots, the accessibility checker script).

## 18. Performance

- Notes, steps, automation and the timeline are drawn with Composition from pools of visuals, so the cost follows what's on screen, not the size of the sequence. The MIDI Player does this today.
- The engine runs on its own thread. The UI reads snapshots and never takes the engine's lock on a frame. In the MIDI Player, asking the engine from the frame code would have meant about 500 lock waits a second competing with playback, so it keeps its own copy for drawing.
- Targets to measure in phase 0: a 100,000-note sequence scrolls smoothly, 64 tracks by 16 scenes, and 16 tracks of dense automation going to MIDI 1.0 devices.

## 19. Where it lives and what it's called

| | Decided |
| --- | --- |
| Name | Windows MIDI Sequencer. Start menu shortcut: MIDI Sequencer. |
| Executable | `midisequencer.exe` |
| Source | `src/in-box/user-tools/midi-sequencer/`, in the Tools installer with the other tools for now. |
| Settings | `HKCU\Software\Microsoft\Windows MIDI Services\Tools\midisequencer` |
| Sequences | `.midisequence` files in `Documents\MIDI Sequences` |
| MIDI session name | The sequence name, so other tools can show who is using a device |

## 20. Phases

Each phase ends with something you can use.

| Phase | What lands | Status |
| --- | --- | --- |
| 0 | Spikes and measurements: look-ahead against edit and launch latency, how late the engine's thread wakes, JSON size and load time, following a clock from MIDI Clock through a loopback, drawing 100,000 notes. | Scheduling, thread wake-up, JSON and rendering measured (below). Drawing and clock following wait for the window. |
| 1 | The sequence model and file (with tags), undo by change, Standard MIDI File import and export, the MIDI 2.0 clip file writer and reader. A test project like MIDI Patchbay's and MIDI Glass's. No window needed. | Done: 38 tests. The clip file code still needs files from another implementation to prove it reads what others write. |
| 2 | The engine: timeline playback to many destinations, protocol per destination, mute, solo, silence, chase, internal clock, clock out, the metronome. | Done. Looping the timeline and choosing the protocol per group from function blocks landed October 10. The engine also applies each device's offset, because the service in Windows doesn't yet (section 8). 79 tests in all, and a run through the service (below). |
| 3 | The main window: tracks, folders, pins, tags, the timeline, the piano roll, recording with echo, the MIDI Keyboard buttons, light and dark themes, the Tools installer. | Mostly done (October 10). The window builds, runs and plays through the service. Checked on screen: the main window, playback, editing notes in the piano roll with undo, and the track setup panel. Written but not yet checked on screen: recording on the timeline with echo, the MIDI Keyboard buttons, the light theme. The Tools installer's file lists include the app. The icon is a stand-in. Drawing 100,000 notes isn't measured yet. |
| 4 | The clip launcher: scenes, quantized launching, recording into slots, Capture. | Mostly done (October 10). Select an empty slot on an armed track to record into it from the next launch point, for 1 to 16 bars (set in the slot's menu), and the take loops as soon as it ends. Selecting the slot again ends the take at the end of that bar. Checked on screen: recording into a slot, stopping part way, and Capture. Not yet seen on screen: a take looping as soon as it ends. |
| 5 | Automation lanes and tempo map editing. | Mostly done (October 10). Lanes under each track for controllers, pitch bend, channel pressure, program change, RPN and NRPN: click to add a point, drag to move it, Ctrl and drag to draw. Tempo and meter editing on the Tempo and meter track and from the tempo display. Lanes are in the file, in playback (stepped at each device's automation interval, thinned at its resolution, and sent again when playback starts part way) and in exports. The sample sequence has an Expression lane on Bass. 102 tests. Checked on screen: adding, moving and drawing points, undo, the tempo flyout, the add-lane dialog, and hiding lanes. Not built yet: an editor for a clip's own lanes, line and curve tools, and LFO fills. |
| 6 | Pattern clips. | Done (October 10), except locks. Drum and melodic patterns from the launcher's or the timeline's menu, edited in a grid like comp 3 with a step inspector beside it: velocity, chance, ratchet and its shape, condition, nudge and length, and note, accent and slide in melodic mode. Lanes with their own length, swing, step size, Vary and Make notes. The sample's Beat A is a pattern. 116 tests, including one that renders a busy pattern in small windows and matches the whole. Checked on screen: the grid, turning steps on, dragging velocity, the lane menu, adding a lane, and a melodic pattern made from a slot. |
| 7 | Generator clips. | Done. Euclidean rhythms, chance melodies and the arpeggiator, made from a slot's menu or the timeline's, with Vary and Make notes. Their settings take the piano roll's place in the editor. The comp's ring drawing and four-pass preview landed with the update in section 24. Checked on screen. |
| 8 | Following another clock, MIDI Time Code out, remote control, and making a MIDI Glass layout from a sequence. | Done (October 10). Clock out with choices for each device, MIDI 2.0 Set Tempo, MIDI Time Code out, following another device's clock, the Clock and sync dialog, the remote control endpoint, and Make a MIDI Glass layout (sections 8 and 16). Checked on screen and through a loopback. Not built: carrying on at the last tempo when a followed clock stops. 148 tests in all. |
| 9 | DAWproject import and export. | Done (October 10). File > Import and Export, and Open and drag and drop. A dialog picks a device for each track and says what was left out. Recorded controllers export as automation, and patterns and generators as notes (section 12). Checked on screen. Not built: per-note expressions (built December 4, section 61). Not yet tried with a file from another DAW. 155 tests in all. |
| 10 | Provenance screens, capture import and paste, docs, an agent guide, an accessibility pass. | Mostly done (October 11). Built: capture import and paste (section 10), About this sequence (section 13), and the lyrics track (section 23). Also done: the docs page with screenshots, `docs/tools/midisequencer`, which opens by saying the app is a very early preview. The security review bounded loops a file could make run for minutes, and the accessibility and en-US checks found nothing. Not built: an agent guide for `.midisequence` files. 181 tests in all. |

### Phase 0 results

Measured October 9 on a development PC, mostly idle, Release x64. The tests are in `src/in-box/Test/Apps/Midi2.MidiSequencer.unittests` (`MeasurementTests`, and `ServiceTimingTests`, which needs the service and runs only when asked).

| What | Result |
| --- | --- |
| A message scheduled 1 to 100 ms ahead, sent to Diagnostics Loopback A and timed when it arrives on B | Median 10 to 14 microseconds late, 95% within 42, worst 216. No message lost. |
| Sent with no time (immediately) | Median 38 microseconds, worst 106. |
| 200 messages due over the next half second, handed over at once (what an engine sweep does) | Median 11 microseconds late, worst 37. |
| The engine's thread asking to wake in 5 ms | `Sleep`: median 0.58 ms late, worst 1.9. High resolution waitable timer: median 0.51, worst 1.8. |
| The engine on its own thread, playing 16 notes at 240 BPM through the service to Diagnostics Loopback A, timed on B | All 16 on time: median 30 microseconds late, worst 104. Nothing dropped. |
| Working out what one track plays in a 10 ms window, for a 100,000-note clip | 0.0001 ms on average, 0.4 ms at worst. |
| A sequence file with 100,000 notes and 20,000 other messages | 4.4 MB. Written in 10 ms, read in 0.48 s. |
| 400,000 notes and 80,000 other messages | 17.7 MB. Read in 1.9 s. |

What this means:

- **The look-ahead is about the engine, not the service.** The service puts a scheduled message out within a fraction of a millisecond of its time. A 40 ms look-ahead covers the engine waking late with room to spare, so mutes, edits and launches can react about six times faster than the MIDI Player's 250 ms. I haven't measured a PC under heavy load yet, which is why the engine should stretch the look-ahead when it sees itself waking late.
- **JSON is fine for normal sequences.** Reading is where the time goes, almost all of it in the Windows JSON parser. A recording-heavy sequence of 400,000 notes takes about two seconds to open. If that turns out to matter, a reader written for this format would be faster. Writing is quick.
- **Still to measure:** drawing 100,000 notes (needs the window, phase 3), following MIDI Clock through a loopback (phase 8), and a busy PC.

## 21. Risks and unknowns

- **Look-ahead against responsiveness.** 100 ms is a guess until phase 0 measures it.
- **Following a clock.** How loose it is with real devices, and how much the clock follower's smoothing helps, is unmeasured.
- **MIDI 2.0 clip file interoperability.** We can write files that match the spec, but we can't prove other software reads them until we have files from another implementation.
- **The MIDI Container File.** Whole-sequence export waits on a spec with no date.
- **DAWproject interoperability.** Each app that supports it may write it a little differently. We need files from several of them.
- **The deflate decoder** is new code that reads files from anywhere. It has caps, tests with damaged files, and a fuzzing run of 18,000 damaged ZIP files with no errors (October 10).
- **Undo by change** is new work for this family and is easy to get subtly wrong.
- **Large recordings in JSON** might be slow to load. Measure before changing anything.
- **Demand for MPE output.** I don't know how many people would use it. It's a later phase either way.

## 22. Decisions

Your answers to the first round (October 9):

| Question | Decision |
| --- | --- |
| Step sequencers and generators | Clip kinds in this app (section 4). |
| Where it ships | The Tools installer, with the other tools, for now. |
| Names | Windows MIDI Sequencer, `midisequencer.exe`, `.midisequence` files in `Documents\MIDI Sequences`. The app calls the document a sequence. |
| Linked clips | By default, with Make a copy to break the link. |
| File format | JSON, because it's easy to read and parse. |
| Whole-sequence MIDI 2.0 export | One clip file per track until the MIDI Container File is published. No date is known. |
| Note names | C3 = 60 across the family and the WinRT API. They already matched, so nothing changed. |
| Look-ahead | Hypothesize, then measure, and allow for each device's offset from MIDI Settings (section 8). |
| Metronome | In the first version: endpoint, group, channel and note, defaulting to the General MIDI Synth's side stick. |
| Provenance terms | `digitalCapture` and `composite` added to the shared code (done). |
| Look | The family's light and dark themes, background color and backdrop, and as close to the comps as possible. |
| Also asked for | DAWproject import and export (section 12), tags (section 3), a MIDI Glass layout made from a sequence (section 16), and MIDI Keyboard buttons (section 15). |

Your answers to the second round (October 10):

| Question | Decision |
| --- | --- |
| Device offsets | The service in Windows doesn't apply them yet, so the engine does (section 8). |
| A deflate decoder for DAWproject import | Our own, and one ZIP implementation for the whole family. Done: MIDI Glass and the Troubleshooter use it, and the Troubleshooter no longer runs `tar.exe`. |
| MIDI Keyboard windows | A new window each time it starts is fine for now. |

Your answer to the third round (October 10):

| Question | Decision |
| --- | --- |
| How the app finds out that a service applies device offsets | It doesn't. A marker written by the service would only reach versions of Windows that have it, and these apps mostly won't be built into Windows. So sending early is a setting in the app, on by default, with help that says when to turn it off (section 8). Done. |

Nothing is open right now.

## 23. Update, October 11: a lyrics track

Pete asked for an optional lyrics track, looking at how Standard MIDI Files and MIDI 2.0 carry lyrics, and at how apps use lyrics today beyond karaoke.

### What the files say

- **Standard MIDI Files: the Lyric meta event (FF 05), as RP-017 defines it (1997).** One syllable per event, placed when its note starts. A space at the end of the text ends a word; no space means the word goes on in the next event. A carriage return (0x0D) ends a line and a line feed (0x0A) ends a paragraph. An event with no text is a melisma: the last syllable keeps being sung. A lyric event at bar 1 turns lyrics on in some players, a line should break within 40 characters, and `\ [ ] { }` are kept for later use.
- **RP-026 (SMF Language and Display Extensions)** uses those characters: `\r`, `\n` and `\t` as escapes, ruby (small reading text above a word, for Japanese) in `[ ]`, the character set in `{@LATIN}` or `{@JP}` (a byte order mark means Unicode), and song details in `{#Title=...}`, `{#Composer=...}`, `{#Lyrics=...}` and `{#Artist=...}`, closed by `{#}`.
- **Karaoke `.kar` files** (Soft Karaoke) put the words in ordinary text events (FF 01) instead, usually in a track of their own. They announce themselves with an `@K` text event, use `@` lines for the title and language, and start a syllable with `/` for a new line or `\` for a new paragraph. The shared Standard MIDI File reader already recognizes them.
- **MIDI 2.0: the Lyric Data message** (UMP and MIDI 2.0 Protocol 1.1, section 7.5.10). It's a Flex Data message (status bank 0x02, status 0x01) holding UTF-8 text, with the same rules: one syllable per message at the start of its note, a space ends a word, a carriage return ends a line, a carriage return and line feed end a paragraph, and a complete packet filled with 0x00 is a melisma. Lyrics Language (status 0x02) gives a BCP 47 language tag, and Ruby and Ruby Language (0x03 and 0x04) carry ruby. A Lyric Data message is addressed to a channel or a whole group, so one song can carry lyrics in two languages at once.
- **MIDI Clip Files** (M2-116) hold those same Flex Data messages, with every packet of one syllable at one delta clockstamp.
- **DAWproject** has no place for lyrics.

### How apps use lyrics beyond karaoke

- **A lyrics track and a lyrics display.** Studio One 6 added both: words typed into a track over the arrangement, and a big lyrics display for the singer and band on stage. That's the closest model for this app.
- **Words on notes, for notation.** Logic Pro, Dorico, MuseScore, Sibelius and Finale attach each syllable to a note, with hyphens and extender lines for melismas, and MusicXML carries them (`<lyric>` with begin, middle, end and single syllables).
- **Singing synthesis.** Vocaloid, Synthesizer V and UTAU sing whatever syllable sits on each note, so the lyric is part of what the instrument plays.
- **Lyrics in time with the music, outside music apps.** LRC files (one time stamp per line) for music players, subtitles for lyric videos and live streams, and the time-synced lyrics on streaming services.
- **Chord charts and lead sheets** for bands and worship teams, with chords above the words, and presentation software that shows the words on screens.
- **Arranger keyboards** that read lyrics from MIDI files and show them on their screens.

### The design

- **Model.** An optional lyrics track on the sequence: a language (BCP 47, such as `en` or `ja`), the track that sings the words, and syllables. Each syllable has a tick, its text, and what comes after it: more of the same word, the end of a word, the end of a line, or the end of a paragraph. A syllable with no text is a melisma.
- **Where it shows.** A Lyrics row under the Tempo and meter track, with each syllable at its moment. While the sequence plays, a lyrics bar shows the line being sung and the next one, with the current syllable lit, so the app works as a teleprompter.
- **Editing.** Type the words: a hyphen between syllables (`Hap-py birth-day`), a space between words, a new line for each line, a blank line between verses, and `_` for a melisma. Then choose the track that sings them, and the syllables go on that track's notes in order (notes that start together count once). With no track chosen, they go a beat apart from the playhead. Opening the editor again gives the same text back, and every change is one undo step.
- **Files.** The sequence file keeps the lyrics. Standard MIDI File import reads lyric events and karaoke text; export writes RP-017 lyric events. MIDI 2.0 clip file export writes Lyrics Language and Lyric Data messages. LRC export writes a line per time stamp, for music players and video tools. DAWproject export leaves lyrics out and says so.
- **Playback.** Lyrics go out as MIDI 2.0 Lyric Data messages to the singing track's device, when it speaks MIDI 2.0, so a display or a singing synth can follow along. MIDI 1.0 has no message for lyrics, so a MIDI 1.0 device gets none.
- **Not in this version:** ruby, lyrics in two languages at once, and dragging single syllables on the Lyrics row.

### As built (October 11)

- **Code.** `Lyrics.h` and `Lyrics.cpp` hold everything that isn't on screen, with 13 tests in `LyricsTests`. The row is drawn in `ArrangeRendererLyrics.cpp`, and the header, menu, editor, lyrics bar and LRC export are in `MainWindowLyrics.cpp`.
- **The sequence file.** The top-level `"lyrics"` key holds `language`, `track` (the id of the track that sings), and `syllables` as `[tick, text, end]`, where `end` is `"word"`, `"line"` or `"verse"`, or left out when the word goes on. An empty text is a melisma. Keys this version doesn't know are kept.
- **Typing.** A hyphen splits syllables, two hyphens are a hyphen in the word, `_` is a melisma, a new line ends a line, and a blank line ends a verse. A TextBox ends its lines with a carriage return alone, so that counts as a new line too.
- **Placing.** Syllables go on the singing track's note starts, as its timeline plays them, counting notes that start together once. When the notes run out, the rest go a beat apart. Editing words that were already placed keeps their times, and puts any new ones on the notes after the last.
- **Standard MIDI Files.** Import reads the track with the most lyric events, or the words of a karaoke file, and picks the track whose notes start where the most syllables do. It undoes RP-026 escapes, and drops tags and ruby. It reads UTF-16 with a byte order mark, Shift-JIS after `{@JP}`, UTF-8 when the text is valid UTF-8, and Windows-1252 otherwise. Export writes UTF-8 lyric events on the singing track, and escapes `\ [ ] { }`. If that track is left out of the export, so are the words.
- **MIDI 2.0.** Every Start and Continue packet is a full 12 bytes, because a 0 byte marks the end of the text. That can split one UTF-8 character across two packets. The language goes out before the first syllable, and again at each start, jump and loop. A launched clip sends no lyrics, because the lyrics follow the timeline.
- **LRC.** One `[mm:ss.xx]` line for each line of lyrics, with `[ti:]` and `[la:]` tags, in UTF-8 with a byte order mark. An empty time stamp clears the words between verses when there's a gap.
- **Seen on screen** with a probe (`seq-check-lyrics.ps1`, outside the repo): a song file with RP-017 lyrics comes in with its Lyrics row, and the words light up as it plays. The editor changes a word and keeps the times. Undo works, LRC export goes through the save dialog, and remove and undo work three times in a row.
- **Not built:** reading Lyric Data back from a clip file. Those messages come in as ordinary clip events, and they still play. (Built later, with ruby: see section 60.)

## 24. Update: changes from the first video review

A reviewer's first look at the app asked for four things: more of it should work with the mouse, the layout should be adjustable, the generator editors should look like comp 4, and there should be a mixer. He also found that MIDI Keyboard, opened from a drum track, showed no program names. This section says what changed.

### Layout

- **Columns.** The edge between the track names and the timeline drags, and so does the edge between the timeline and the launcher. With keyboard focus, the arrow keys move them. A double-click puts each one back. Both widths are app settings, not part of the sequence.
- **Rows.** Every track and folder, and Tempo and meter, has a grip along its bottom edge. Heights run from 24 to 480. At 36 or less, a header shows its name on one line. **Compact** (24) is in a track's menu.
- **Several tracks at once.** Ctrl and Shift select more than one track. Compact and dragging work on all of them.
- **In the file**, heights are `"height"` and `"tempoHeight"` (section 9). They're how the window looks rather than the music, so changing them marks the file as changed without being an undo step, the same as opening or closing a folder.

### Dragging

The reviewer's rule was "anywhere you can move or place things, dragging them should move them."

- **Tracks** drag into folders, out of them, and between rows, several at once, in the order they had. A folder can't go inside itself, and nothing nests deeper than a file allows. A drop is one undo step.
- **Clips** drag along the timeline, to other tracks, between launcher slots, and between the launcher and the timeline. Ctrl places the same clip again instead of moving it. A drag from the launcher to the timeline, or the other way, places the clip and leaves the original where it was. A faded copy shows where it will land, and nothing changes until it's let go.
- **Tags** drag along the top of Tempo and meter. Right-click renames one, changes its color or deletes it. Double-clicking the strip adds one.
- **The loop** drags on the ruler. Its edges set the start and end, and the middle moves it.
- **Tempo changes.** A click on the tempo line adds one, a drag moves it, and a double-click deletes it. A double-click deletes an automation point too, unless that same click made it.
- **Pattern lanes** drag by their names to a new place, with a line where they'd go. A click on a name still opens the lane's menu, and right-click opens it at once.

### Generators, now like comp 4

- **The header** has the type on the left, from a list that says what each one does, with the length in bars and the step size. On the right are the seed, a button for a new one, **Each pass** (Same or Changes) and Make notes. The seed shows in hex and can be typed. An arpeggiator's step size is its **Rate**, next to its octaves and note length as in comp 4. It shows the seed only with a random order, the only time it uses one.
- **A Euclidean rhythm** draws its rings next to a table of them. Dragging around a ring turns it, and the mouse wheel adds or takes away hits. Two bars of what it plays go next to the table when there's room, and under it when there isn't.
- **A chance melody** has its settings down the left, with sliders for how busy it is and how much it keeps. Its first four passes are on the right, with new notes outlined.
- **The inspector** is hidden for generators, because everything it showed is in the panel now.

### The mixer

The reviewer said: "It does not have any MIDI mixer so you need to use the classic CC's." A MIDI mixer is a strip for each track with the controllers that General MIDI synths and most others respond to: volume (CC 7), pan (CC 10), expression (CC 11), reverb send (CC 91) and chorus send (CC 93). With it, nobody has to know those numbers or draw a lane to set a level.

- **As built.** **Mixer** on the transport bar shows the strips where the editor goes. Each control shows the track's lane at the playhead when it has one, and the track's start-up value when it doesn't. When the track sets neither, it shows the General MIDI starting value, faded.
- **Moving a control** sends the value straight away, on the track's channel. It's kept on the lane at the playhead, or as the start-up value when there's no lane. While the sequence plays, a control with a lane is only heard, because the lane plays over it.
- **W** writes automation. While the sequence plays, moves go into the track's lane for that controller, which is made if it isn't there. A point goes in every 64th note, replacing what the lane had there, and the engine plays what's been written as it goes. Each gesture is one undo step. **M** and **S** are the track's own mute and solo.
- **Not built:** strips for folders, meters (the sequencer never hears the audio), MIDI 2.0 per-note controls, and choosing other controllers for a strip.

### MIDI Keyboard program names

**Record from MIDI Keyboard** points the keyboard at Default App Loopback (A), so the sequencer can record what it plays. The keyboard asked that endpoint for its program list, and a loopback has none. So the reviewer's drum track, playing on the General MIDI Synth, showed no names. MIDI Keyboard now takes `--programs-from <endpoint id>` and `--programs-group <1-16>`. It asks that endpoint for the program list over a second connection, while notes and program changes still go where it plays. The sequencer passes the track's destination.

### Proposed next

- **Setting a ring's note from the roll.** Clicking a key on the left of What it plays would give the selected ring that note, and play it.
- **A chance melody's range drawn on the keys.** Two handles on the pass rolls' keys, instead of two number boxes.
- **Make notes from one pass.** Right-click a pass in the preview to keep just that one as a notes clip.
- **Lane names in the pattern header**, as in comp 3 (General MIDI drums and others), and comp 3's legend under the lanes.
- **Moving a meter change by dragging it.** Today it's set and removed from the Tempo and meter menu.
- **A small volume and pan in each track header** when the row is tall enough, so the mixer isn't the only place to set them.

## 25. Update, October 17: Windows MIDI Services device properties and Studio setup

The ask: show what Windows MIDI Services knows about any device and use it throughout the app, the picture and description most of all, and also the automation interval and the function blocks (or group terminal blocks when there are none). And let each destination in use choose whether it gets the clock, start and stop, tempo and the rest, after the fact, in a Studio setup popup, rather than the way many DAWs make you set up the studio before you start.

### What was already there

The engine already used three of these, but nothing showed them: what each group speaks, from its function block or group terminal block (section 5), each device's offset (section 8), and its automation interval for ramps (section 7).

### Device details

- **Any device.** An info button next to Record from and Play to in the track setup, on every Studio setup row, and on every other device Studio setup lists opens a flyout about that device.
- **What it shows.** The picture and description from MIDI Settings, the transport and the protocol the endpoint settled on, and what in the sequence uses it. Then its groups: each function block, or each group terminal block when it has none, with its groups, which way its messages go, and whether it speaks MIDI 2.0, MIDI 1.0, or MIDI 1.0 at 5-pin cable speed. Then how the sequencer sends to it: the offset and where it came from, the automation interval, and whether MIDI Settings says it takes MPE or needs real note offs. Last, its identity: manufacturer, serial number, product instance, USB ids, system exclusive id, family and model, software version and UMP version, where it has them.
- **The same rules as the engine.** The details say MIDI 2.0 or MIDI 1.0 for a group by the same rules the engine uses to choose what to send, so what they say is what's sent.
- **Read off the UI thread.** Everything past the picture and description asks the service, so it's read in the background and added when it's back. The values MIDI Settings writes are read from the endpoint's property bag, not the newest SDK members, so an older copy of the SDK in Windows can't be asked for something it doesn't have.
- **MIDI Settings.** The flyout says where to change a device's name, picture, description, offset and automation interval, and opens MIDI Settings. MIDI Settings has no way to open at one device yet, which would be a good addition.
- **Needs nothing from the engine.** The service doesn't act on "requires note off translation" or "supports MPE". They're hints for apps. The sequencer always sends real note offs to MIDI 1.0 devices, so the first needs no change. MPE would matter once per-note expression can be translated to MPE (section 5).

### Pictures and descriptions throughout

- **Device lists** show each device's picture beside its name: the customer's own from MIDI Settings, otherwise the transport's default (USB, Bluetooth, network and so on). The description is the item's tooltip. An item stays one line, because a ComboBox draws its closed box with the same template as its items.
- **Track headers** show the picture of the device a track plays to, or records from while it's armed, when the row has room for two lines. A track without one keeps the space, so names line up. The description is the tooltip on the device line.
- **The track setup** shows the description under each device list.
- **Mixer strips** show the whole destination and the description as a tooltip.

### Function blocks and group terminal blocks

- **Which port.** On a device with several destination groups, such as an interface with several MIDI ports, a track's device line uses the block's name for its group ("mioXL · DIN 3 · Ch 1") instead of a number. Only when no other group has the same name, because one block can span several groups.
- **Group lists** already used block names. Studio setup rows show each group's name and protocol.

### The automation interval

- **Mixer moves** go to a device no more often than its interval. A move that comes sooner waits, the newest waiting move always goes, and building the strips again doesn't lose one. A device without an interval gets every move, as before.
- **Lanes** say "every 20 ms" when the device has an interval, with a tooltip that explains it, and the details say how often ramps go out either way.

### Studio setup

- **The rows.** One for each device and group the tracks play to or record from, in track order, with the tracks that use it. A track that records from any group gets a row for each group its device sends on. Then the metronome's device, then the clock the sequence follows, then devices only the PC's settings name, then where time code goes. A row that's in use stays even with nothing ticked.
- **The choices.** Clock, Start and stop, Song position and Tempo, and a clock offset in milliseconds. Tempo is off for a group that speaks MIDI 1.0. These were already in the engine for each device. Tempo used to be one switch for every device that got the clock. Now it's a choice for each one, and devices saved before keep what that switch said.
- **Add a device** adds a row with device and group lists, for something no track plays to, such as a drum machine that only follows the clock. Those rows, and rows only the settings name, can be removed.
- **Other MIDI devices on this PC** lists every other endpoint with its picture, description and an info button, so any device can be looked at.
- **Where it's kept.** The PC's settings, the same list Clock and sync kept before, because the choices describe the studio rather than the music. Every sequence that plays to a device uses them.
- **Clock and sync** keeps where the tempo comes from, MIDI Time Code and Timing. Its table of devices became a line saying where the clock goes and a button that keeps what's chosen and opens Studio setup.
- **Opening it.** File > Studio setup…, the device count in the status bar, and the button in Clock and sync.
- **As built.** The rows come from a function with no XAML (StudioSetup.cpp), tested on its own: order, merging the saved choices, the first saved choice winning, the metronome and time code sharing a device's row, and choices that come back on the same rows.

### Play to, Record from and MIDI Monitor

- **The ask.** Turn each group the sequencer uses on or off, each way it goes, and open MIDI Monitor on a group that sends. The worry behind it: devices, often Arduino projects, that hang when an app sends them something they don't expect, such as the MIDI-CI Discovery or Identity Request some DAWs send every port when they start.
- **What the sequencer sends unasked.** Nothing. It never sends MIDI-CI Discovery or an Identity Request on its own. Section 26 adds a button that asks a device for its sound names over MIDI-CI, and only that click sends it. It opens only the devices the sequence uses (where tracks play, the sources of armed tracks, the metronome, and the clock and time code devices), and sends nothing until play, an audition, a mixer move or MIDI Keyboard. So Studio setup isn't too late: when it's up, nothing has been sent to a device just because it's plugged in.
- **Play to off.** The output leaves out every message for that group: notes, clock, tempo and time code alike. A device with every group it's used on turned off isn't opened at all. Turning a group off while the music plays stops it first, so the notes that group holds end while it can still hear them.
- **Record from off.** What arrives on that group is dropped before recording, echo, the arpeggiators or the followed clock see it. A source with every group in use turned off isn't opened.
- **Which rows get which switch.** Play to for a group the device receives on, Record from for one it sends on. A device that isn't here goes by what uses it. Clock, start and stop, song position, tempo and offset are only on groups it plays to, and wait while Play to is off.
- **Shown where the device is.** Track headers, the editor's footer and mixer strips add "(turned off)", group lists mark turned-off groups, and the track setup and device details say so. Clock and sync leaves a turned-off group out of where the clock goes.
- **MIDI Keyboard.** It always runs MIDI-CI Discovery on the device it opens on, and on the one it gets program names from. The sequencer won't open it on a group whose Play to is off, and won't name a turned-off group as where program names come from. MIDI Keyboard still asks whatever device it's opened on by other means.
- **MIDI Monitor.** An eye button opens it on a device, and on the group where there's one: on each Studio setup row for a group that sends, on each other device that sends, and in the device details. MIDI Monitor sends nothing.
- **Where it's kept.** The PC's settings, beside the clock choices, only for groups with something turned off.
- **As built.** The same tested function makes the rows, now with sources, and keeps the switches. Which groups are turned off, and which group a message is for, are tested there too.

### Not built

- An app can't tell whether a device wants clock, or start and stop, from Windows MIDI Services. MidiDefs.h already lists "can receive MIDI clock" and similar as properties MIDI Settings could set for every app to read. That would need the service, the API and MIDI Settings, so it's an API gap for later.
- Clock while stopped, for devices that keep their arpeggiators and LFOs in time between takes.
- Time code to more than one device. The engine can do it, but the setting holds one.
- A way for MIDI Keyboard to skip MIDI-CI for a device, such as not asking a MIDI 1.0 device, or a switch. That's a change to MIDI Keyboard, not the sequencer.

## 26. Update, October 17: recent sequences, track sounds and the MIDI Mixer

The ask: keep the last 100 sequences for an Open recent popup, newest first, with pins kept outside the sequence files. Let the start-up messages in the track setup wrap. Give a track a way to pick its patch: an optional program change before the track plays, chosen from the device's own list when it speaks MIDI-CI. Rename Mixer to MIDI Mixer. Make pan read left, center and right, with no fill from 0. And make the mixer look like the ones in other DAWs: comp 9 (9-mixer.html), approved as shown.

### Recent sequences

- **The list.** Every sequence opened or saved goes to the front. The newest 100 unpinned ones are kept, and the oldest drops off. Pinned ones never drop off, up to 100 more. Paths compare without case, with / and \ the same.
- **Open recent…** on the File menu (Ctrl+Shift+O) opens a popup: a find box, then Pinned and Recent, newest first in each, with when each was last used, a pin, and a remove button. A file that's gone is marked after a check in the background, so a slow network drive doesn't hold up the popup. Opening it says where to look instead of failing quietly.
- **Which window.** Like Open…, a sequence opens in this window when it holds an untouched new sequence, and in a new window otherwise. The sequence already open in this window isn't opened again.
- **Where it's kept.** The app's settings for the Windows account, beside its other settings, not in the sequence files. Sharing a file shares no history. Two windows share the list: each change reads it again and writes it back under a named lock, so one window doesn't undo another's pin.
- **As built.** RecentSequences.cpp has no XAML, and 11 tests cover order, trimming, keeping pins, the pin limit, case and slashes, and reading a damaged list.

### Track sounds

- **Was it there?** Partly. A track's start-up messages already went out each time playback starts, but the track setup only showed them as raw words, and nothing chose a program. Comp 5 drew a Program row that was never built.
- **Where it is.** Track setup, under Start-up messages: a Sound button that shows the sound's name, or "No sound chosen". The rest of the start-up messages are now listed in words, and wrap.
- **Optional.** Off by default, and the device keeps whatever sound it has. When on, the start-up messages begin with one MIDI 2.0 program change, with the bank in it when one is chosen. A device that speaks MIDI 1.0 gets bank select MSB and LSB, then the program change, from the same translation as everything else. A program change or bank select already in the start-up messages, such as from an imported file, is read as the track's sound, and replaced when a new one is chosen.
- **Names.** Only names the sequencer knows the device has (October 19, Pete: "Don't supply a list of sounds unless we know that the synth has those sounds"). The General MIDI Synth built into Windows gets the General MIDI names from midi-app-shared, the same list MIDI Keyboard uses, with its nine drum kits on channel 10 (each once; programs without a kit of their own play the standard kit). Another device gets no list, only the numbers, until it shares its own names over MIDI-CI. When the sounds have categories, the device's own or General MIDI's sixteen families, a box beside the search shows one category at a time. The dialog is titled **Patch Browser: track name**. The name picked is saved with the track ("soundName"), so a device's own name still shows later without asking again. A number typed in has no name.
- **Hearing it.** Choosing a sound sends it to the device right away. Cancel sends the old one back.
- **Asking the device.** "Ask … for its sound names" sends MIDI-CI Discovery, then asks for the program list, with the same code MIDI Keyboard uses. The sequencer asks only on that click. It never asks a group whose Play to is off, or a device that isn't connected. The answer is kept for that device, group and channel while the window is open. Once it has asked, the sequencer answers Discovery as itself, with model number 4 (MIDI_DEVICE_FAMILY_MODEL_NUMBER_MIDI_SEQUENCER, a new constant in MidiDefs.h), until the window closes. So section 25 still holds: nothing goes to a device that nobody asked for.
- **As built.** TrackSound.cpp has no XAML, and 8 tests cover reading a sound back from start-up messages, setting it, banks, the saved name, and that a MIDI 1.0 device gets bank select and then the program change.

### MIDI-CI code shared with MIDI Keyboard

- MIDI Keyboard's MIDI-CI presence and program list query moved to midi-app-shared, as MidiCiAppPresence and MidiCiProgramListQuery. They were renamed because Inc\MidiCiProgramList.h is found first on the include path under the old name. MIDI Keyboard keeps two small headers with the old names and passes its own model number. Each app sends MIDI-CI errors to its own log.
- MIDI Keyboard should behave as it did. It builds, but it hasn't been run against a MIDI-CI device since the move.

### The MIDI Mixer

- **The name.** "MIDI Mixer" on the button, the panel and the docs, which also say it sends MIDI to each device rather than mixing sound.
- **The strip (comp 9).** Small knobs for expression, reverb and chorus. A larger pan knob, with L, C or R beside it. A long volume fader with a scale from 0 to 127, and the mark at 100 where General MIDI synths start. A meter beside the fader, the volume as a number, then M, S and W. At the bottom, the track's name on its color, in black or white, whichever has more contrast (WCAG). The selected track's strip has an outline in the accent color, and selecting the name selects the track.
- **Pan.** Reads L24, C or R18, and a screen reader says "left 24". The lit arc starts at the center, so nothing fills from 0.
- **Still sliders.** Each knob and the fader is a Slider whose template only shows what the code draws, so the keyboard, focus and screen readers work as they do for any slider. A drag moves from where the control was, so pressing it never makes it jump. Shift makes a drag four times finer. The wheel moves 2 steps, or 1 with Shift. A double-click puts the control back where General MIDI synths start.
- **A gate meter.** It had to be right or not be there. MIDI tells the sequencer when a note starts, how hard, and when it's let go. It doesn't say how long the sound rings. So the meter shows the velocity of the notes the track holds, from the engine's own note on and note off times, and drops at note off. Each note stays 120 ms after it ends, so a short one still shows. It shows nothing while stopped, and nothing for what's played in live. Its tooltip says so.
- **Colors.** The sizes and shapes are comp 9's, but not its plain grays. Pete asked for the strips to take on the app's colors, so the cards, knob bodies and grooves are see-through, like the editor, Track setup and the launcher's cells, and pick up the window's tint. The volume readout uses the same LCD fill as the position and tempo displays, and M, S and W match the track headers' buttons. The fader caps stay solid. The strips are built again when the theme changes.
- **As built.** MixerSlots.h holds the controllers and how each value reads. MainWindowMixerStrip.cpp draws the strips. The engine now keeps each note's velocity and lets go of it 120 ms after it ends, for PlaybackEngine::HeldNoteLevels, with a test (TheMeterShowsOnlyHeldNotes).

### Not built

- Sound names from a device that doesn't speak MIDI-CI, such as from a file of names.
- A meter for what's played in live, or one that knows how long the sound rings. The second can't be done from MIDI alone.
- Asking every device for its names at once. Each track asks on its own, and only when someone selects Ask.

## 27. Update, October 18: Shift while dragging, starter patterns, hearing steps, clip symbols, and spin buttons

You asked for five changes after using the app: Shift to keep a drag level, starter patterns for both kinds of pattern, a way to hear drums while adding steps, a different symbol for each kind of pattern and generator, and no spin button pop-up with the mouse. You also asked whether we should ship our own icons, and for more generator ideas. This section covers all of them.

### Shift while dragging

Holding Shift during a drag keeps the vertical value, so only the position changes. It's read on every move, so pressing or letting go of Shift partway through a drag works too.

- **Clips** stay on the track they came from. Left and right still move them along the timeline, between that track's launcher slots, and between the timeline and the launcher. The rows don't scroll up or down while Shift holds a clip.
- **Tempo changes** keep their tempo.
- **Notes in the piano roll** keep their pitch. Pressing Shift as you click a note still adds it to the selection.
- **Automation points**, on a track's lanes and on a clip's own lanes, keep their value. You didn't ask for these, but they're the same gesture on the same kind of line as a tempo change, and it would be odd if Shift worked on one and not the other.

### Starter patterns

**Templates** sits in a pattern's header, next to Vary. It lists the templates for the kind of pattern that's open, in groups:

| Kind | Group | Templates |
| --- | --- | --- |
| Drums | Drum machine classics | Four on the floor, Rock, Disco, Funk, Shuffle, Breakbeat |
| Drums | Electronic | House, Techno, Electro, UK garage (2-step), Drum and bass, Dubstep |
| Drums | Hip hop | Boom bap, Lo-fi hip hop, Trap, Drill |
| Drums | Latin, Caribbean, and African | Reggaeton, Afrobeats, Bossa nova, Reggae one drop, Son clave |
| Melodic | Basslines | Acid techno, Acid house, Rolling techno, Offbeat house, Disco octaves, Synthwave eighths, Funk, Electro, Trance gallop, UK garage, Dub, Trap 808, Walking bass, Minimal techno |
| Melodic | Sequences and arpeggios | Berlin school, Up and down arpeggio |

- **They use what patterns already do.** Accents, ghost notes, and soft hits are velocities. The trap hat rolls are ratchets. The lo-fi hats play by chance, so the loop doesn't repeat exactly. The shuffle styles use swing, or eighth-note steps swung to triplets. The acid lines use the melodic pattern's accent and slide rows, the way a TB-303 line does.
- **Melodic templates are in a key.** The menu starts with **Key**, C to B, kept while the window is open. The root goes in the octave nearest the template's C (C1 for basslines, C2 for sequences), so B is just below C1 rather than almost an octave above it.
- **Nothing changes the tempo.** Each template's tooltip says what the style is usually played at.
- **A pattern with steps asks first.** The dialog offers **Replace**, **Add on top**, and **Cancel**. Replace takes the template's steps, step size, swing, and lanes, and keeps the pattern's channel, because the template doesn't know which instrument plays it. Add on top keeps the pattern's step size, swing, and channel. The template's steps move to the pattern's step size by their time, each drum goes onto the lane with the same note or becomes a new lane, and where both have a step, the template's wins. The pattern gets longer if the template is, up to 64 steps. Either way it's one undo step.
- **Written as text.** A drum lane is a line of characters, one a step: "x" a hit, "X" an accent, "o" soft, "g" a ghost note, "?" half the time, a digit for a ratchet, and "." a rest. A melodic line is a word a step: semitones from the root ("0", "12~" to slide, "-5!" for an accent), "." for a rest, and "-" to hold. It reads like a drum machine's grid, so a change to one is easy to review.
- **As built.** PatternTemplates.h/.cpp holds the templates and the code that makes and overlays them, with no XAML, so PatternTemplatesTests checks that every template is well formed (lane lengths, characters, notes, one bar each, every word understood), that a drum template makes its lanes and plays, that a melodic one follows the key and holds, accents, and slides, and that Add on top keeps what was there, keeps time across step sizes, and works on melodic patterns. MainWindowPatternTemplates.cpp has the menu and the question.

### Hearing steps

There was no way to hear a step while adding it. Now **Hear steps**, a speaker toggle in the pattern header, is on by default and remembered on the PC. Turning a step on, with the mouse or with Space or Enter, plays its note on the track's destination. In a melodic pattern, the up and down arrow keys play the step's new note.

- **The right channel.** The note is on the pattern's channel unless the track's destination sets one, the same as playback, so a drum pattern on channel 10 sounds like drums. The piano roll's audition uses channel 1 when a destination keeps each message's channel, so the step preview doesn't reuse it.
- **No timer.** The note off is sent with the note on, timestamped 250 ms later, so the service sends it on time and the app doesn't have to remember the note.

### Clip symbols

Each kind of pattern and generator now has its own symbol: in the corner of its launcher slot, in the menus that make clips, and in the editor's header, which used to show the notes symbol for every kind.

| Kind | Symbol |
| --- | --- |
| Notes clip | Three bars, drawn (unchanged) |
| Drum pattern | GridviewGroup, F207 |
| Melodic pattern | MusicNote, EC4F |
| Euclidean rhythm | The ring with three hits the launcher already drew, now also a PathIcon in the menus |
| Chance melody | Shuffle, E8B1: notes picked by chance |
| Arpeggiator | SignalBars4, E86F: notes stepping up |

You weren't sure about the chance melody and the arpeggiator, so those two are my picks. I drew the candidates side by side. The others I looked at were a question mark (F142) and a dotted ring (F16A, too close to the Euclidean ring) for chance, and Sort (E8CB) and Equalizer (E9E9, already the mixer's symbol) for the arpeggiator. A die would be the clearest symbol for chance, but the font doesn't have one, and F207 already looks like a die showing four.

**F207 is on every supported PC.** Microsoft added it, with 59 other glyphs, to its Segoe Fluent Icons list only on February 19, 2026, after Windows 11 25H2 shipped, so I first had the app fall back to GridView (F0E2) when the font lacked it. You checked a 25H2 PC on October 18, and its Segoe Fluent Icons has F207. 25H2 is the oldest Windows these tools support, so the app uses F207 directly and the fallback is gone.

**New clip matches too.** New clip and New clip here showed a plus. They now show the notes symbol, as a notes clip's slot does, so every item that makes a clip shows the symbol its slot will have.

### Spin buttons and the mouse

Customers found the Compact NumberBox pop-up (large up and down buttons beside the box when it gets focus) confusing with a mouse, and it covered what was next to the box. WinUI's NumberBox opens the pop-up when it gets focus, and only if it's in Compact mode at that moment. A pointer always enters a box before it presses it, so the mode can follow the device. midiapp::UseTouchSpinButtons, in midi-app-shared/SpinButtons.h, sets Compact when a finger or a pen enters or presses the box, and Hidden for a mouse. The keyboard gets no pop-up either.

- **No setting is needed**, because every pointer event says which kind of device sent it.
- **The mouse wheel and the arrow keys** still change a box that has focus, and the docs say so.
- **Not Inline for the mouse.** Inline buttons always show, but they need a column about 72 pixels wide, and these boxes are 92.
- **Where.** All eight Compact boxes in the sequencer use it. The other apps still set Compact. Each can switch with one line per box.

### Pop-ups in the window's color

You asked for the flyouts, lists, and tooltips to match the context menus, which take on the color you pick in Appearance.

- **Menus** get WinUI's acrylic system backdrop from their presenter style, with a see-through background. A Flyout and a ComboBox's list get a plain gray fill instead, and a tooltip a gray of its own.
- **Flyouts** now take the menus' backdrop and background, through midiapp::UseMenuBackdrop in midi-app-shared/PopupBackdrop.h. A system backdrop needs a pop-up that's a window of its own, so they are, as menus are, which lets them reach past the window's edge. The Appearance flyout opens toward the middle of the window, so it doesn't.
- **Lists.** A ComboBox's list can't show a backdrop: WinUI draws the backdrop of a pop-up inside a control's template offset by the control's place in the window, so it never shows (microsoft-ui-xaml issue 10087). Instead, midiapp::UseMenuBackdropForLists fills every ComboBox list, AutoSuggestBox suggestion list, and NumberBox spin pop-up with the color the menus' acrylic shows over the window, worked out with WinUI's own acrylic recipe and the menus' settings: a #021B20 window gives #1C3135, against #1C3138 measured. The window's color sets it, so it follows the Appearance flyout. One call covers every list, in flyouts and dialogs too.
- **Tooltips** can't take a backdrop, so they take your color, lifted a little toward white as the menus' acrylic lifts it, through the app's light and dark theme dictionaries. High contrast keeps its own colors, and so does a window with no color picked.
- **Only the sequencer** does this so far. Another tool can opt in with two lines.

### The header's number boxes

The Steps, Swing %, and Bars boxes were WinUI's standard 14-point, 32-pixel number boxes, beside 12-point, 26-pixel lists. SmallNumberBoxStyle gives them the lists' font size. The text box inside a NumberBox takes its height and padding from TextControlThemeMinHeight and TextControlThemePadding, so the editor's header sets those, as the Euclidean rings' table already does.

### Our own icons: a font, or SVG files?

My recommendation is **SVG path data, not a font**, for the symbols that are ours, and Segoe Fluent Icons for the standard commands (play, stop, delete, and rename), so the apps still look like Windows.

- **Both of the places we draw icons take path data.** XAML's PathIcon takes it as Data, and Win2D can draw the same path, as a CanvasGeometry or with CanvasSvgDocument. One string per icon serves the launcher, the menus, and the header. The Euclidean ring is already done this way.
- **No build step and no extra file.** A font needs a tool to build it from the drawings (FontForge is GPL, so it would have to be one of the MIT-licensed builders), a .ttf in every installer, and care to load a private font in an unpackaged app. Path data is text in the source, so a change shows up in a diff.
- **We decide when a symbol changes.** A system font can gain or change glyphs in a Windows update, so each glyph we pick has to be checked against the oldest Windows we support, as F207 had to be.
- **When a font would win:** hundreds of icons, or icons inside lines of text. We have neither.

**Decided (October 18): yes, later.** Converting the current icons to purpose-designed SVG symbols is an open item, not started. You'll ask for help designing them. The plan is still a midi-app-shared/MidiIcons.h, with each symbol as a path on a 16-unit square, a MakePathIcon for XAML, and a DrawIcon for Win2D, starting with the symbols the comps draw: the Euclidean ring, notes, piano keys, the metronome, and the drum grid.

### More generators to consider

In the order I'd look at them:

1. **Shapes for automation lanes.** Fill a lane with a sine, triangle, saw, square, or random steps, in time with the tempo: a filter sweep every two bars, or a trance gate on volume. MIDI Patchbay's LFO code is already shared (LfoWave and LfoSweep), so this is the cheapest.
2. **Chords.** A key, a progression (such as I-V-vi-IV, ii-V-I, or i-VI-III-VII), a voicing, and a rhythm (pads, stabs, offbeat house stabs, or a strum). I think it's what people who don't play a keyboard need most, and it goes with the basslines.
3. **A bassline that follows chords.** Root, fifth, and octave patterns that follow another track's chords, the way the arpeggiator follows another track's notes.
4. **Fills.** A drum fill on the last bar of every 4 or 8, from a density setting, like the fill button on a drum machine.
5. **Polyrhythm.** Lanes in different subdivisions, such as 3 against 4 or 5 against 4. A Euclidean ring spreads hits over steps; this spreads steps over the bar.
6. **A melody learned from a clip.** It learns which note tends to follow which (a Markov chain) from a clip you give it, then wanders in that style. Section 4 already lists it. Its provenance is algorithmic and based on that clip, because nothing is trained on anyone else's music.
7. **MIDI 2.0 tunings.** A chance melody or arpeggiator in just intonation, maqam, or gamelan scales, using each note's pitch attribute (Pitch 7.9). Only a MIDI 2.0 destination can play it, such as the General MIDI Synth in Windows, which makes it a good showcase.
8. **A bouncing ball, and a looping random line.** Repeats that speed up or slow down like a dropped ball, and a short random line that changes a little each pass, which Eurorack players know from the Turing Machine module. The second could be a mode of the chance melody.

Your follow-up (October 18): the lane shapes, chords, and a bassline that follows chords may come later as effects on what a track sends, rather than as clips. Section 28 has more ideas for clips.

## 28. Proposal, October 18: clip generators that grow, learn, and spell

You asked for clip generators besides the Euclidean rhythm: something based on the Game of Life where each pass grows from the last, a Markov chain like the one in Xinwan Wang's "A Comprehensive Study on Algorithm-Based Music Generation" (ICMLCA 2023), perhaps learning from text someone types, and rules for key, scale, and octaves in every melodic generator. Nothing here uses a trained model. Each one is a short set of rules a person can read, and, like every generator here, a pass depends only on the clip's seed and the pass number (section 4).

### Key and range, for every melodic generator

The chance melody already has a key, a scale (11 of them), a lowest note, and a highest note. They become one shared group, **Key and range**, in every melodic generator. The generators below work in steps of the scale, not semitones, so every note they play is in the key without any correcting. Two more rules join it, off by default:

- **Largest jump**, an octave unless you pick less, so a line stays singable.
- **Start and end on the root**: a pass's first and last notes land on the key's root, which makes a loop sound finished.

A generator that learns from notes you give it also gets **Notes outside the key**: move each to the nearest note in the key (the default), or keep it.

### Life: a melody that grows like the Game of Life

- **The board.** A grid whose columns are the clip's steps and whose rows are the notes of the key and range, lowest at the bottom. A drum version has a row for each drum, like a pattern's lanes.
- **Each pass is the next generation.** Conway's rule is the default: a live cell with two or three live neighbors stays, an empty cell with exactly three is born, and every other cell is empty next time. Two other rules give different characters: HighLife (also born with six) runs a little busier, and Seeds (born with two, nothing stays) flickers, since every cell lasts one pass. The edges wrap, so a glider walks off the end of the bar and comes back in at the start, and off the top into the bass.
- **The start.** Drawn on the grid like a pattern, filled from the seed at a density you choose, or one of a few named starts: a glider, a blinker, or the R-pentomino. On an open board the R-pentomino keeps changing for 1,103 generations, but on a one-bar board of 16 steps it settles after 67.
- **Cells into notes.** Each live cell plays its row's note on its step. **Notes at once** keeps a step to its lowest, its highest, or up to a number of notes, so it can be a line or chords. Cells born this pass can be accented, or be the only cells played, which gives a sparse line that follows the board's growth. Live cells next to each other in a row can join into one longer note.
- **Keeping it going.** Small boards settle. In a quick test of random starts on a one-bar board of 16 steps, half had settled within 40 to 150 passes under Conway's rule, depending on the density and the number of rows. At 120 BPM that's 1 to 5 minutes. Up to 15% died out, and under Seeds none settled within 5,000 passes. **When it stops changing** can start again, add a few cells from the seed, or hold the last board. **Start again every** so many passes makes the whole growth repeat, so it fits a song's sections.
- **Cost.** A 16 by 24 board stepped ten thousand times is a few million cell checks, worked out when a pass is first needed and kept.

### Learn: a Markov melody from your own notes

Wang's Markov chain counts which note follows which in a piece, then walks those counts to make new notes. It needs something to learn from, so this one learns only from what the customer gives it:

- **A clip** in the sequence, notes or pattern. It learns two things separately: moves in steps of the scale, so it can play them in another key, and note lengths.
- **Words**, below.
- **How much it remembers:** one, two, or three notes back. One wanders furthest; three stays close to the source.
- The study points out that a Markov chain has no sense of longer form. **Keep from the last pass** (the chance melody's) holds most of a phrase while a few notes change, and **Phrase length** repeats a one- or two-bar phrase, with changes, inside the clip.
- The clip keeps the counts it learned, not a link to the source, so the result doesn't change when the source does until you select **Learn** again. Saved counts also keep the file whole on another PC.

### Words: a melody from typed text

Two separate ideas, both small:

1. **Seed from words.** The seed box takes words as well as a number, for every generator. "Midnight drive" always gives the same passes, on any PC. The words become the clip's seed through a fixed hash, and the clip keeps the words, so the box still shows them.
2. **Spell the words.** Letters become notes, much as composers have spelled names in music for centuries: the letters run up the scale, A on its first note, B on the second, and so on, starting again after the scale's last note. Each letter fills one step of the clip, a repeated letter holds its note, a space is a rest, a comma is a longer rest, a period ends the phrase on the root, a question mark ends it on the fifth, and a capital letter is accented. Played as it is, it's the words in music. With **Learn** on, the words are the source of a Markov melody, so they set the style and each pass varies it.

### Also worth considering

- **L-system (grows like a plant).** A short rewrite rule, such as A becomes AB and B becomes A, applied over and over, grows a string of letters that never repeats exactly but keeps echoing itself. Each letter is a move up or down the scale, a held note, or a rest, and each pass plays the next part of the string. (Restarting the string each pass wouldn't work: each new string starts with the one before, so a clip cut to length would stop changing after a few passes.)
- **Evolve (a genetic algorithm).** Each pass is the best of several changed copies of the last pass, scored by plain rules like the study's: small steps more often than leaps, a line that rises and falls, some syncopation, a motif that comes back, and an ending on the root. You weight the rules. Nothing is learned from other music.
- **Infinity series.** Per Nørgård's number rule makes an endless melody that hides copies of itself: every second note plays the whole melody upside down, and every fourth note plays it as it is. It's one line of arithmetic, placed in the key and range, and each pass plays the next part.
- **Change ringing.** Bell ringers play their bells in a new order each time round, following rules called methods, such as Plain Hunt and Plain Bob. Here the bells are four to eight notes of the key. Each pass plays the next few orders, no order comes twice, and after the last one the notes are back where they started.

### Provenance

All of these are algorithmicMedia (section 13). One that learned from a clip names that clip as its source, and one made from words keeps the words, so About this sequence can say where it came from.

### Decided (October 18)

You answered: all of them, Life first (melodic, then drums), then Learn and Words, then Evolve, the infinity series, L-systems, and change ringing. You asked for panels that are engaging and fun, not data entry and not much explanatory text, with drawings like the Euclidean rings wherever there's something to show.

### As built (October 18)

- **One engine file for each family**, free of XAML like the rest of the model: GeneratorKinds.h (the shared API and the key and range rules), GeneratorLife.cpp, GeneratorLearn.cpp (Learn and Words), GeneratorEvolve.cpp, and GeneratorStreams.cpp (the infinity series, L-systems, and change ringing). ForEachGeneratorNote sends the new types to GeneratedPass, which keeps recent passes, since playback asks for each pass in small pieces.
- **Generators that build on the pass before** (Life and Evolve) keep their latest pass and one every 32 or 64 passes, so playing on is one step a pass and jumping back starts from the nearest kept pass. They stop at pass 20,000, about 11 hours of a one-bar clip at 120 BPM, and play that pass from then on.
- **Life** treats a board as settled when it's empty or the same as one or two passes before (still, or blinking). Adding cells drops in a glider or an R-pentomino where the seed says. Joined cells play one longer note. The drum version's rows default to kick, snare, clap, closed and open hi-hats, two toms, and a ride, on channel 10.
- **Learn** works out a clip's key with Krumhansl and Kessler's key profiles, then learns each note as steps of that key's scale, so it plays in whatever key the generator is in. It keeps the melody's highest note where there are chords. Notes and rhythm are two chains with the same memory, and the learned notes loop, so every run of notes has a next one. The three tunes built in are in the public domain.
- **Words**: a seed typed as words is FNV-1a over the words in lowercase, so it's the same on every PC and the case doesn't matter. Up to eight hex digits are still a number.
- **Evolve** always moves on to the best of the eight copies, even when it scores lower than the pass before, so it keeps changing.
- **L-systems** grow until the melody is at least 3,000 steps long, at most 12 times. Each step of the turtle is a step of the melody, and its height is the note, reflected back into the range. The six shapes are the dragon curve, the Hilbert curve, a Koch curve, a plant, the Sierpiński triangle, and the Cantor set (a rhythm on one note). A drawing that stays on one line, as the Cantor set's does, is too long and thin to see whole, so it's drawn in rows, as text is, near square, with its gaps lined up down the rows. **Your own** shows, lit, only once the rules are edited to match none of the shapes; Life's does the same for cells drawn by hand.
- **Change ringing** reads methods as place notation. Grandsire on an even number of bells rings the odd number below it, with the last bell covering. The tenor is the key's root, and the other bells go up the scale from it.
- **The panels**: each puts a drawing that plays along on the left, its own chips in the middle, and the key and range with **Make notes** in a third column, which moves under the chips when the editor is narrow. The key and range is a keyboard whose lit part you drag, with number boxes beside it for the keyboard and screen readers. Life's board is drawn on directly, with a strip of the passes under it to select and Start from this pass. Learn draws the moves it learned round a circle, Words writes each letter over its note, Evolve draws the eight copies like a family tree with a line of the score climbing, the infinity series lights every fourth dot (where it hides itself), an L-system draws its turtle, and change ringing draws the method's blue line.
- **The type picker** is a grid of tiles in three groups (rhythms, melodies, and what plays along), each with its symbol, in a flyout wide enough that it never scrolls sideways. The timeline's and the launcher's menus put every generator under one **New generator** submenu in the same groups, which replaced the three generator items they had.
- **Symbols**: Words is Font (E8D2) and change ringing is Ringer (EA8F), from Segoe Fluent Icons. The others are drawn from dots, rings, lines, and boxes in ClipIcons.cpp, which give both the PathIcon's markup and the launcher's Win2D drawing: a glider for Life, a glider of rings (drum heads) for Life drums, three joined notes for Learn, a twist for Evolve, two rings for infinity, and a branching stem for L-systems. They're stand-ins until the purpose-designed SVG symbols in section 27.
- **Tests**: GeneratorKindsTests (22): a blinker blinks, a glider comes home after 704 passes on a 16 by 11 board, an R-pentomino settles on pass 70, Learn's moves are all moves the tune made, a G major clip learns as G major, the key rules hold, seeds from words match on every PC, spelling, Evolve picks its best copy and its score climbs, the series and its self-similarity, the L-system shapes, every course's length with no row twice, and the file round trip, including damaged files.

### Velocity, as built (October 19)

You asked what these generators could add to set velocity inside a range you choose. Each now has a **Velocity** section in its third column, under the key and range:

- **The range** is the clip's lowest and highest velocity, 50% to 95% unless you change it, drawn as a band behind the pass's notes, each a stem as tall as it's loud. Drag the band's top or bottom edge, or its middle to move it. Scroll moves it 10%. Dragged edges land on whole percents, and number boxes give the same edges for the keyboard and screen readers.
- **The shapes**: each generator's own come first, then four they all share:
  - **Steady** (every note in the middle of the range), **On the beat** (counted from the pass's start in 4/4: the bar's first step loudest, then each beat, then each half beat), **Swell** (rising to the middle of the pass, then falling), and **Random** (from the seed, so it plays the same each time).
  - Life and Life drums: **By age** (a cell is loudest the pass it's born and softer over its next three, which gives drums ghost notes) and **By neighbors** (louder the more crowded).
  - Learn: **By surprise** (how often the source made each move from the note before it, counted one note back whatever the memory: its usual moves soft, its rare ones loud) and **As learned**, a third chain beside the notes and the rhythm, from how hard the clip it learned from was played, in five levels. As learned shows only after learning from a clip.
  - Words: **As spoken** (each word's first letter stressed, rising through a sentence, capitals and "!" hardest).
  - Evolve: **Evolved** (each note's loudness mutates with it, starting with the downbeats louder; the rules don't score it).
  - The infinity series: **Every fourth** (the notes on every fourth step, which play the series again) and **By distance** (from the middle note).
  - L-systems: **Climbing** (a note above the one before louder, one below it softer, so the melody swells as the turtle climbs) and **By branch** (softer the deeper the branch). By branch shows only for rules that branch, such as the plant's, or while it's in use.
  - Change ringing: **Lead bell**, **Hand and back** (handstroke rows louder), and **Treble**.
- **How**: each generator works out a loudness from 0 to 1 and writes it as a velocity in the default range. GeneratedPass then moves it into the clip's own range, or replaces it with a shared shape. Life's **New cells** row lost **Louder**, which By age replaces.
- **The file** keeps `"velocity": [low, high]` and `"velocityBy"` for these types, and a learned note's level as a fourth number. A clip saved before this gets its type's first shape, so it plays with more light and shade than it did.
- **Tests**: seven more in GeneratorKindsTests, 29 in all: every shape stays in its range and plays the same again, the shared shapes, Life's new cells loudest, Learn's loud and soft as learned and by surprise (a built-in tune isn't one level throughout), Words' stress, the bells' three shapes, and an L-system climbing and branching.

## 29. Update, October 19: generators that listen to another clip or a track

You asked whether the generators that learn from a song could take another track or a generator as their input, for "some real fun chaos." You decided:

- **Both ways, as a choice on the clip.** Learn once, as Learn does now, or **Keep listening**: each pass learns again from what the source played during the pass before, so it changes as the source does, even when the source is another generator.
- **The source can be any clip** (notes, a pattern, or a generator) **or a whole track.**
- **Loops are allowed.** A can listen to B while B listens to A, or to the track A plays on. Each hears what the other played on the pass before, so it stays repeatable, and a jump far ahead works through the passes before it, as Life and Evolve do.
- **All four generators that can use it get it, Learn first:** Learn learns from it; Life drops the notes it heard onto the board as new cells; Evolve gets a **Sounds like** rule that favors copies close to what it heard; and change ringing rings the notes it heard as its bells.
- **How a source is heard.** A clip is heard **side by side**: pass n hears what that clip would have played during pass n − 1, as if both started together, so it's the same on the timeline, in the launcher, and in an export. A track is heard **where the listener plays**: whatever the track played during the listener's last pass, from its timeline or from a clip launched on it. An export hears each track's timeline. The first pass, or a pass that heard fewer than two notes, plays from what the clip learned last.

### Design

- **One source for every generator**: `listen` (a clip or a track), its id, and `keepListening`, in GeneratorSettings. What Learn learned once stays in `learned`, and every listening generator starts from it. Choosing a source learns once straight away, so there's always something to start from; **Learn** learns it again after the source changes.
- **Hearing uses the one render path.** A clip is rendered as if placed at tick 0 and looping, and a track is rendered as it is, so a listener hears exactly what plays, including chances, patterns, and other generators. Learned notes are worked out from what's heard with the same key finding as learning from a clip.
- **Kept results.** A pass's result depends on what it heard, so what's heard is kept by a fingerprint of the listener and of everything it can hear: the source's settings and notes, and for a track, its placements and their clips, followed through the whole listening graph. Learn's own results are kept by its settings with the notes it heard, as now.
- **Loops without deep recursion.** In a loop, before a pass is worked out, the passes before it that aren't kept are worked out in order, oldest first, so each one finds the pass it needs already kept. A depth limit stops anything else from running away, and a pass past the limit hears nothing.
- **Playback** passes the hearing in with the render options, like the arpeggiator's held keys. A track source in the launcher is heard as it played there.

### As built (October 19)

- **Learn and change ringing** learn afresh each pass from what they heard. Change ringing rings the source's most played notes (ties go to the one heard first), placed in its key and range the way Learn places learned notes, filled from its own bells when it heard fewer, highest first.
- **Life**, learning once, drops one pass of the source onto its start board: a clip's first pass, or a track's first pass that plays anything. Each note's step is its column, and its row is the row whose note it is, or the nearest, once it's moved an octave at a time into the rows' range, so a kick lands on the kick row. They're ordinary cells, so you can tap them off. Keeping listening, the notes heard before each pass land on that pass's board, after the step, as new cells.
- **Evolve** starts from what it learned, and a sixth rule, **Like what it hears** (`soundsLike`, 70 by default), scores each copy half on rhythm (of the steps either plays, how many both play) and half on pitch (how near the notes are where both play, an octave of scale steps being as far as it counts). The drawing outlines what it's aiming for over the pass on top. Keeping listening, each pass aims at what was heard before it, or at what it learned when it heard fewer than two notes.
- **Keep listening** turns on **Changes** each pass for Life and Evolve, since they hear only between passes.
- **Carrying what was heard.** Life and Evolve depend on every pass before, so they step with their lock held and hear the next 32 passes with it let go: hearing plays other clips, which in a loop can be this one. A board or a melody is kept by the listener, a print of everything it can hear, and, for a track, where its first pass starts. Playback's live hearing leaves out what's launched, so a board carries on through launches and loop cycles instead of starting over, and a pass more than 64 past what was worked out steps the earlier ones without hearing, so starting partway through a song doesn't stall playback.
- What's heard is kept both ways: as notes on the listener's steps, for Life and Evolve, and as learned notes, for Learn and change ringing.

## 30. Proposal, October 19: style studies

You asked for a handful of light and dark looks that stay familiar but don't look like every other agent-built DAW, with the soft-shadow hardware look in mind. The contra screenshots share flat navy or charcoal panels, clips filled with a tint of their track's color, a glowing stripe at the left of each track header, and pill chips everywhere.

The studies are CSS over the main comp, so they show the real layout: open `style-studies/index.html`, or the shots in `style-studies/shots/`. `style-studies/make.ps1` builds each page and captures it with Edge.

| Study | | The idea |
|---|---|---|
| **Porcelain** | light | One warm gray material. Every control is a key pressed out of it, lit from the top left, so shadows alone define it, as on the OP-1. Lanes are grooves, color only appears as small caps, and the transport is round keys on a raised deck. |
| **Aluminum** | light | Brushed plates with a graphite strip of domed keys and black readouts. M, S, and R are graphite keys with LEDs, and the launcher is a graphite pad bank. |
| **Vellum** | light | Paper and ink: Sitka for names, a ruled timeline, clips as watercolor washes, one vermilion accent, and section markers as rehearsal marks. |
| **Clay** | dark | Porcelain's recipe in violet charcoal: raised plates in carved slots, track color as small glowing rings, and a ring of light around a key that's on. |
| **Lantern** | dark | Paper lanterns in a dark room: one warm pool of light, clips as lit paper with their notes in ink, launcher clips that stay dark until they play, keys that light up from inside, and a flame for the playhead. |
| **Ink and Gold** | dark | Graphite and ivory with one gold for what's playing, what's selected, and the position, plus faint film grain. |

Two rounds of review, with fixes after each, ranked Porcelain first and Clay, its dark twin, second as the best fit for what you described, then Aluminum, Ink and Gold, and Vellum. Lantern began as blue glass and neon, which read as the contra look, so it became warm paper lanterns instead.

**What each takes in WinUI 3.** The arrange view, launcher, and editors are already drawn with Win2D, so most of a style is colors in `Palette` plus a few drawing changes. The XAML around them needs its own resources.

- **Shadows that define controls (Porcelain, Clay)** need two shadows per shape, a light one up and to the left and a dark one down and to the right, and pressed keys need inner shadows. In Win2D that's a blurred nine-slice bitmap per corner radius, drawn once and stretched, so hundreds of clips stay cheap. XAML buttons get the same from a Composition `DropShadow` pair behind each one, or from a Win2D canvas behind the transport.
- **Brushed metal and domes (Aluminum)** are gradient brushes, including WinUI's `RadialGradientBrush`, plus a tiled texture.
- **Paper and washes (Vellum)** are a texture baked once with Win2D's `TurbulenceEffect` and a radial gradient per clip. Sitka ships with Windows.
- **Glow (Lantern)** is a blurred nine-slice like the shadows, drawn additively, and a lit clip is a radial gradient from its middle.
- **Grain (Ink and Gold)** is the same baked noise at low opacity.

A style would be one setting that picks a `Palette`, a XAML resource dictionary, and a shadow recipe, alongside the light and dark theme it already follows.

### Aluminum, further (October 19)

You liked Aluminum's classic hardware feel and asked for a dark version that fits a dark mode desktop without being black, and for how light and dark could each take the window color. Open `style-studies/aluminum-variations.html`. The original Aluminum is unchanged; the new looks are two layers over it, `aluminum-dark.css` and `aluminum-tint.css`.

**Dark.** The same plates, engraved grooves, and graphite keys, anodized a dark gray at a dark mode window's depth: mid grays, not black. Every surface sits on one ladder of lightness (OKLCH L), with the light plates' whisper of warmth:

| Surface | L | Neutral |
|---|---|---|
| Engraved line | 0.155 | `#0C0C0B` |
| Chassis, between plates | 0.20 | `#161615` |
| Strips: title bar, transport, status bar | 0.235 | `#1E1E1C` |
| A box set into a plate | 0.255 | `#232321` |
| Timeline lanes | 0.30 | `#2E2E2C` |
| Plates: track headers, launcher, editor | 0.335 | `#373735` |
| Selected track header | 0.40 | `#484846` |

The timeline is a step darker than the headers, so clips, which are lighter plates with notes printed light, stand forward. The piano keys stay like real key caps.

**The window color.** The app keeps one color for light and dark, so Aluminum anodizes the metal in it: each surface keeps its lightness from the ladder above (or the light one) and takes only the color's hue and some of its chroma. That way a dark color, a light one, a vivid one, and a quiet one all work in both themes.

- The strips are anodized deep in it: the window's chassis. In dark, that's about the color as you picked it.
- The plates take a whisper of it: chroma = min(the color's chroma × 0.3 to 0.6, a cap of 0.011 to 0.020) × anodize. The cap keeps a vivid color from flooding large surfaces; it brought MIDI Clock's plum from pink to a mauve gray and left your aqua alone. Anodize is one knob from 1 (as shown) to 0 (plain metal, with only the strips, readouts, and lights in color).
- The LCD readouts are backlit in it: L 0.88 on dark glass, with a slight glow.
- The LEDs that mean "on", the selection, the loop, and toggled buttons light up in it, at a lightness that stays above 3:1 against the plates (light 0.53, dark 0.76) and a chroma that stays in sRGB for every hue (light 0.09, dark 0.11). Words in it, such as a toggled button's label in light, use a deeper ink (L 0.43) to stay above 4.5:1.
- The edges stay bare metal. The lit edges of the seams and the editor are neutral highlights, as on an anodized panel whose edges are cut after it's dyed, so the color reads as a finish on metal rather than paint.
- What stays as it is: what you made (track colors, clips, and notes), the keys and pads, which are objects on the panel, and the colors that mean something: play, record, mute, and solo.

**In the app.** It's arithmetic done once when the color or theme changes: sRGB to OKLCH and back for a dozen surfaces, which feed `Palette` for the Win2D drawing and theme brushes for the XAML, the way `TintToolTips` already sets the tooltip fill. With Mica or Acrylic, the strips are where the material shows, tinted with the strip color. A color that's nearly gray (chroma under about 0.01) has no hue to give, so the accents keep their defaults. Any of the new pages takes `?tint=RRGGBB` and `&anodize=0`, to try another color or plain metal.

### Porcelain, second pass (October 19)

You asked for another iteration of Porcelain: no raised border around the transport, which should be part of the window's chrome; no separate well for each track's lane, so one well for all of them or none; track headers that aren't raised, though the clips can stay as they are; and no raised frame around the clip editor, also part of the chrome, perhaps with a separator. Open `style-studies/porcelain-second-pass.html`, which shows Porcelain as it is beside both versions, with close-ups of each change. The original is unchanged; the second pass is a layer, `porcelain-2.css`.

- **The chrome is one flat surface.** The transport has no deck: its round keys stand straight up from the window, like the title bar's buttons. The clip editor has no frame; an engraved line, like the transport's separators, sets it apart from the busy arrange above it.
- **The track headers sit flush.** The selected track is lit, a soft highlight across its header, rather than pressed in. What's raised is what you touch and what you made: keys (including M, S, and R), clips, and launcher pads.
- **The timeline, two ways.** One well holds every track's lane, like a screen set into the case, with faint engraved lines between the tracks; or the timeline sits on the surface with its grid engraved in it, so only the clips stand out. The piano roll keeps its own well in both.

**Approved: no well** (October 19), with the timeline "slightly darker, like the piano roll background at the bottom": it sits on one flat field in the roll's color as it's drawn (its well, with the few percent of shading `seq.js` gives its rows: `#D5D4D0`), under all the tracks, with its grid engraved in it.

### Porcelain, dark, and the window color (October 19)

Then the same study as Aluminum's, for the approved Porcelain: light and dark, each with no color, your aqua, and MIDI Clock's plum. Open `style-studies/porcelain-variations.html`. The dark version and the window color are layers, `porcelain-dark.css` and `porcelain-tint.css`; the second pass's colors became variables so they could follow.

**Dark.** The same design in a dark, warm gray porcelain at a dark mode window's depth: mid grays, not black. The shadow recipe is tuned for dark, as Clay's is: soft shadows below and to the right, faint highlights above and to the left, so the keys are still defined by their shadows. The track caps brighten a little, and the graphite cap turns ivory.

| Surface | L | Neutral |
|---|---|---|
| Wells, the timeline field, the piano roll | 0.265 | `#262523` |
| A pressed key | 0.285 | `#2B2A28` |
| The body | 0.305 | `#302F2D` |
| Keys, top left to bottom right | 0.345 to 0.295 | `#3A3937` to `#2D2C2A` |
| Clip faces | 0.375 to 0.325 | `#42413F` to `#353432` |

**The window color glazes the porcelain.** Aluminum anodizes its strips deep; Porcelain is one material, so the color glazes all of it instead. As with Aluminum, your color brings the hue and the theme brings the lightness.

- The glaze covers the body, the keys (the piano keys too), and the clip faces, which are pressed out of the same porcelain. Because it covers everything, it stays low: chroma = min(the color's chroma × 0.32 to 0.5, a cap of 0.009 to 0.013 in light and 0.013 to 0.016 in dark) × glaze, where glaze runs from 1 (as shown) to 0 (plain porcelain).
- It pools in the hollows, as glaze does: the wells, the readouts, the timeline's field, and the piano roll take about half again as much (caps 0.018 in light, 0.021 in dark), so they read deeper and more colored.
- The shadows are a deep shade of it (L 0.42 in light, 0.13 in dark), and the light from the top left a pale tint of it.
- The LEDs on the keys, the selection, the loop, and toggled keys light up in it, at the same lightness and chroma limits as Aluminum's accents.
- The readouts' digits are printed in it: a deep ink in light (L 0.34) and a pale one in dark (L 0.90), both above 8:1.
- What stays as it is: the track caps, the notes, and the colors that mean something: play, record, mute, and solo.

In the app it's the same arithmetic as Aluminum's, done once when the color or theme changes. Any of these pages takes `?tint=RRGGBB` and `&glaze=0`.

**Softer shadows** (October 19). You found the dark shadows too dark and too deep: just below a key they were about 20 levels darker than the surface. Of three candidates, tried on dark in your aqua (`style-studies/porcelain-shadows.html`, each a set of shadows in `porcelain-soft.css`), you picked C: about half the strength, about half again the blur, a little less offset, and a faint 1 px contact shadow to keep edges crisp, all drawn in a deep shade of the window color instead of black. Every shadow is a variable. The same page now shows it carried over, before and after.

- **Dark** has C's shadows by default, in `porcelain-dark.css`. Just below a key or a pad, they're half to three fifths as deep as before, in every color.
- **Light** has the same idea, more gently, since dark was the bigger problem: shadows in the glaze's shade (the porcelain's warm gray, `#504C44`, with no window color), about three quarters as deep at the edge, and reaching 12 px instead of 8 or 9. Light leaves out the contact shadow, which on a light surface read as a dark rim.
- **The shade stays inside sRGB.** Your aqua's deep shade was just outside it, and Edge draws a blurred shadow in a color outside sRGB about a quarter lighter than its alpha says, so plain and plum came out deeper than the aqua you picked. The shade's chroma is now capped at sRGB's limit for the narrowest hue at its lightness (0.021 at L 0.13; the light's glint 0.004 at L 0.99), and dark's strengths are three quarters of C's numbers, which is how C drew on aqua. Dark aqua looks as it did; plain and plum now match it.
- **Fixed:** the dark pages had lost the glow on the track headers' LEDs, because a dark rule for the LEDs' dimples replaced it.

## 31. Proposal, October 19: the timeline's scroll bar and zoom

You asked for a scroll bar the app draws itself, probably with the whole timeline as one control, that zooms as well as scrolls. You wanted a pinch for time zoom on touch screens and touchpads, zoom controls at the bar, and a switch between a plain bar and a contextual one: an overview like Bitwig's or Visual Studio's map mode, with a few pixels per track and the sections by name. A setting puts it at the top or the bottom. The comps, in Tactile and Aluminum, light and dark in your aqua, are in `timeline-scroll/index.html`, with research on what eleven DAWs and video editors do.

- **Either kind:** drag the view to scroll and either end to zoom; Ctrl + wheel and a pinch zoom about the pointer; Shift + wheel scrolls in time; zoom keys or a slider at the bar's end; double-click to fit.
- **The overview** shows a line for each track where its clips are, the sections, the loop, the playhead, and where the selected clip's linked copies play. The view is a frame, and what's outside it is veiled.
- **Windows sends a touchpad's pinch as Ctrl + wheel** to apps that don't use DirectManipulation, so one handler covers both; a touch screen's pinch comes through manipulation events.
- **Building it:** a `TimelineView` that owns the time axis, and a `TimelineScrollBar` drawn through the theme engine's parts. The settings are `TimelineScrollBar` (overview or plain) and `TimelineScrollBarPlace` (bottom or top).
- **Built (October 19).** Approved as proposed. The bar is `TimelineBar.h/.cpp`, drawn with Win2D. A theme's `timeline.bar.*` parts draw it (Tactile has them), and without them it's drawn from the palette (Night drive). `TimelineBarHost` tells UI Automation it's a scroll bar whose value is the first bar in view, with "Bars 5 to 17 of 26" as its status. The time arithmetic is `TimelineView.h/.cpp`, with 8 tests. The time axis stays the window's (`m_barWidth`, `m_scrollX`), and every zoom goes through `SetTimelineView`, so zooming out stops at the sequence and four bars after it (at least 16 bars). Above the ruler, the switch and the zoom keys sit over the track list, as keys rather than the slider in the comp. The grid adds sixteenths and numbers the beats close in, and draws only every fourth bar strongly far out. Both settings are in the bar's menu and in Appearance.

## 32. Update, October 19: four styles in the app

The theme engine (`src/in-box/user-tools/theme-engine`, its README.md) draws four styles, each light and dark, picked from tiles in **Appearance** that show each style in its own colors:

- **Night drive**, the look the app has had, on the window's backdrop (solid, Mica or acrylic). Its theme file reproduces the old palette exactly; a unit test checks it.
- **Tactile**, the approved Porcelain comp, renamed. One warm gray material, glazed in your window color.
- **Aluminum**, the approved Aluminum comp and its dark and anodized variations. Its title bar, transport and status bar are a dark strip in light too, so they take the dark look, and the caption buttons are white.
- **Vellum**, second pass (`style-studies/vellum-2*.html`): Candara where the comp had Sitka, which you picked from Candara, Corbel and Segoe UI Variable; figures are asked for as lining and tabular, since Candara's default ones descend. A dark version (warm charcoal paper and cream ink) and your window color dyeing the paper are new, designed for this pass, and approved.

What's drawn as each comp has it: the timeline's clips and grid, the launcher's pads, the ruler, the timeline's scroll bar, the piano roll's and step editor's colors, and, behind the XAML controls, plates (`ThemePlates.h`) for the transport's keys and readouts, its buttons, fields and chips, the track list's toolbar, the editor's header, the track headers and the scene headers. A test checks that each style's text stays readable on its surfaces in light and dark across six window colors; it caught Aluminum's accent text at 3.16:1 on light plates.

The track headers, as each comp draws them (parts `header.track`, `header.cap`, `header.toggle`, `header.led` and `scene`, in a plate layer behind the track list and the scene headers):

- **Tactile:** the headers flush on the surface, the selected one lit; the track's color as a cap set in a ring; M, S and R as small round keys, pressed in and colored when on; the light as a dimple that glows green while the track plays; each scene a small key with its number in red.
- **Aluminum:** each header a plate, engraved under the one above; the track's color as a ring around a graphite knob; M, S and R as graphite keys whose light at the top right is lit amber, blue or red when on; the scenes cells in the ruler's plate, split by grooves.
- **Vellum:** no boxes; the track's color as an ink rule; M, S and R as ink circles, filled when on; the light a hollow circle, filled when playing; the scenes ruled with hairlines, their numbers in vermilion.
- **Night drive** keeps the app's own controls.

A row being dragged fades, plates and all.
## 33. Update, October 22: merging, splitting, ghost notes, and any track color

- **Merge selected clips.** Ctrl+click picks more clips on the selected track (Ctrl+drag still copies, so the pick happens on release without movement). Right-click, **Merge selected clips**: one notes clip from the first one's start to the last one's end, every note where it played, so the gaps stay. Patterns and generators become the notes they played (rendered the way playback renders them).
- **Razor.** Scissors toggle above the track list (Esc turns it off). A dashed line follows the pointer on the snap grid, inside a clip only; a click cuts there. Also **Split here** in the clip menu. A notes clip becomes two notes clips; a pattern or generator keeps playing on the left, shortened, and the right becomes notes. Clip placements have no start offset, which is why the right part is notes.
- **Merge a track into another.** Track menu, **Merge into**. The destination keeps its device, channel, sound and color. Placements that don't overlap move across still linked to their clips. Where both tracks play at once, what both play becomes one notes clip, and the same note sounding twice at once becomes one longer note. Launcher slots: an empty slot takes the other's clip; two different clips become one looping clip as long as the longer. Lanes the destination already has are skipped, with a message. The source track is removed.
- **Ghost notes.** **Other tracks** in the piano roll header (saved setting, off by default) draws what the other unmuted tracks play (track mute and folder mute; solo is ignored, so a solo left on doesn't hide them) while this clip plays on the timeline, as faint outlined notes in each track's color behind the clip's notes. They can't be picked. A clip only in the launcher has no ghosts.
- **Any track color.** A **+** after the ten swatches in Track setup, and **Custom color…** in the track menu's Color submenu, open the same WinUI ColorPicker the Appearance flyout uses. The track follows the picker while it's open; closing it makes one undo step.
- Code: SequenceMerge.h/.cpp (model, 10 tests), MainWindowClipEdits.cpp, MainWindowGhostNotes.cpp, MainWindowTrackColor.cpp.
## 34. Update, November 5: note tools in the piano roll

Pete asked for the editing tools from the strum proposal to be built into the piano roll, with whatever layout change they need: "like adding a toolbar or context menu that acts on the selection". Strum itself is still a proposal, now as a generator that follows the Key and chords row.

- **Layout.** A new row under the editor header, for notes clips only: how many notes are selected, **Quantize** (moved from the header), then **Select**, **Timing**, **Length**, **Pitch** and **Velocity** menus and **Clean up**. The header's **Transpose** button is gone; its four steps are at the top of **Pitch**. A right click on empty space or on a selected note opens the same five menus plus **Delete**. A right click on a note that isn't selected still deletes it. The menu key and Shift+F10 open them too, unless a point on one of the clip's lanes is picked.
- **Scope.** Every tool acts on the selection, or on the whole clip when nothing is selected, as Quantize already did.
- **Panels.** A tool with settings opens a flyout over the note inspector, so the notes stay in sight. The roll shows the result as a preview (removed notes hidden, new notes drawn selected) while the settings change. **Apply** is one undo step; closing the flyout drops the preview. Settings are kept while the app runs.
- **Tools.** Select: everything else, top or bottom note of each chord, same note numbers, every 2nd/3rd/4th, on or off the beat, by velocity, outside the key, and **Move to a new track** (a copy of the clip with only those notes, on the same placements and destination). Timing: quantize with strength, swing, a keep-close zone and ends; humanize in milliseconds, tighter on the beat; groove from another clip; speed up or slow down; ratchet. Length: legato, fixed, percent. Clean up: same-note overlaps, duplicates, very short notes. Pitch: steps in the key, transpose in the key, fit to the chords, voicing (inversions, close, open, drop 2, drop 3, octave below, smooth voice leading), mirror, reverse. Velocity: set, raise or lower, squeeze or spread, ramp with a curve, accent the beats, random; also for release velocity and chance.
- **Overlap warning.** When notes of the same number overlap on one channel, the row shows a count that fixes them in one step.
- **Rules.** Chords are notes that start within 30 ms of each other. Anything random uses a seed kept in the tool's settings, so the same settings give the same result; **Try another** changes the seed. Velocity never goes below 1 in 7 bits, because 0 is a note off to a MIDI 1.0 instrument. Times in milliseconds go through the tempo map.
- Not built: MIDI 2.0 per-note glide and vibrato, and drawing a velocity curve by dragging in the roll. Strum is in section 35.
- Code: NoteTools.h/.cpp (no XAML; 17 tests in NoteToolsTests), MainWindowNoteTools.cpp, PianoRoll preview (SetPreview/ClearPreview).
- **Trill** (added December 2026, Pete and #1352: "Break up notes and make a trill"). **Timing > Trill...** in the toolbar row and the right-click menu. Each note becomes a fast back and forth between itself and an upper note, inside its own length, previewed and applied as one undo step like Ratchet. Settings: **Upper note** (Next note in the key, the default, which is a whole step where the song has no key; Half step; Whole step; Minor third; or Semitones, 1 to 12, in **Semitones up**), **Upper note velocity (%)** (90), **Speed** (1/16, 1/32, the default, 1/16 triplet, 1/32 triplet, 1/64, or A number of notes, 2 to 128, in **Notes in each trill**), **Each note sounds (%)** (90), **Start on** (The main note or The upper note), **End on the main note** (on: when the trill would end on the upper note, the last main note is held over it instead, so the speed doesn't change), **Speed curve** (Straight, Speeding up, Slowing down, with **Amount (%)**, the same curves as Ratchet), and **Loose timing (%)** with **Try another**. A note value fits as many trill notes of that length as the note holds, at most 128, spread evenly over the whole note. A note too short for two notes of the trill, or whose upper note would be above 127, stays as it is. Every part keeps the note's channel, release velocity, chance and MIDI 2.0 attribute; a Pitch 7.9 attribute moves up with the upper note. Code: `Trill` and `TrillSettings` in NoteTools.h; 4 tests in NoteToolsTests.

## 35. Update, November 5: Strum

Pete's answers to the strum proposal: (1) add one field to each note; (2) milliseconds by default, with ticks as an option for people who want a strum to change with the tempo; (3) a generator clip, with Make notes to bake it into notes. Instruments in the order proposed (guitar, ukulele, piano), harp glissandos after.

- **Strum generator** (`GeneratorType::Strum`, `SequenceStrum.h/.cpp`). Plays the chord on the Key and chords row at each stroke, or the chord another track is playing (`ArpSource`, `ArpTrackId`, as the arpeggiator). Make notes and the "plays along" plumbing are shared with the arpeggiator (`PlaysAlong`); a track either one follows leaves both out.
- **Voicing.** Guitar searches standard tuning for the lowest shape a hand can hold: strings muted only below the bass, the bass on the lowest string that sounds, a reach of four frets, four fingers with one barre, no open string under a barre, no unisons. That gives the open C, G, D, E minor and A minor shapes and the F barre. Ukulele (G C E A, re-entrant) uses all four strings, and a down stroke starts on the G string. Piano is the bass in the left hand and the chord close together from G3 in the right. As written plays the row's close position or the track's own notes. Shapes are cached by instrument, notes and bass behind a lock, since the search runs on the playback thread too.
- **Pattern.** A character a step: D, U, d, u, x (muted), R (rasgueado: a burst of down flicks shaped by a curve), T (tremolo: alternating strokes), and - (ring). Nine styles fill it in. Up strokes hit the top strings only (four of six on a guitar).
- **Strokes.** Spread in milliseconds through the tempo map, or in ticks. Shapes: Even, Speeding up, Slowing down, Ease, Rake, with a bend. First, middle or last note on the beat. Keep the bass on the beat, which puts the lowest note on the beat and the rest after it (section 50). Tilt leans velocity across the strum; a loose hand adds seeded drift, the same each pass unless Each pass is set to Changes. Off-beat strokes are a little quieter. With Let strings ring, a string sounds until the next stroke that hits it, a muted stroke, the chord's end or the pass's end.
- **Muted strokes.** Short and quiet by default. Key switch sends the mute key before a muted stroke and the open key before the next open one and at the start of each pass. I recommended this default because a key switch is specific to one instrument and plays as a wrong note anywhere else.
- **The curve.** A drawing of the strum's notes along its shape; dragging sideways sets the spread and keeps the shape, as Pete asked. The generator commits on release (the panel is rebuilt by an edit); the piano roll tool updates the roll's preview while dragging.
- **Piano roll Strum** (`NoteTools`): spreads each chord, ends stay, and `Note::StrumOffset` keeps how far each start moved, so strumming again starts from the unstrummed chord and Remove strum is exact. The file writes it as the tenth number of a note, only when it isn't 0. Any other tool that moves a note in time clears it.
- Not built: a Strum that plays keys held live, harp glissandos, fingerpicking patterns, voice leading between guitar shapes, and dragging a strum directly on a chord in the roll.
- Code: SequenceStrum.h/.cpp, MainWindowStrum.cpp, NoteTools Strum/RemoveStrum, 15 tests in StrumTests.

## 36. Update, November 6: the rest of the strum and editing list

Pete: "Continue with the rest of the work." Everything left on the lists in sections 34 and 35:

- **Strum by dragging** (`RollTool::Strum`, the **Strum** toggle in the note tools' row). A press on a note picks its chord (notes whose starts before any strum are within 30 ms), or the selection when the note is in it. Dragging right sets the strum time in ticks so the last note sits under the pointer; dragging up more than 6 pixels makes it an up strum. The roll previews it, and letting go applies it as one undo step. The shape, bend, landing and bass come from the Strum panel's settings, which take the dragged time and direction.
- **Velocity line.** Ctrl+drag in the velocity lane draws a straight line; the selected notes under it, or every note under it with nothing selected, take its velocity (never below 1 in 7 bits).
- **Fingerpicking.** Pattern letters B (the thumb, between the two lowest voiced strings by turns, counted through the pass so playback from anywhere agrees), 1 to 4 (a string from the top) and P (a pinch). Styles: Travis picking, Fingerpicked arpeggio.
- **Harp.** `StrumInstrument::Harp`: every chord tone from 43 to 79. G and g are glissandos over 90% of the step. Style: Harp glissando.
- **Keys held live.** `ArpSource` Held now works for a Strum through the arpeggiator's plumbing (`PlaysHeldKeys` covers both), with Latch. Its notes are flagged so recording keeps them, and Make notes has nothing to keep.
- **Capo and neck position** (`StrumCapo`, `StrumPosition`, 0 to 9). The shape search measures from the capo and prefers shapes whose lowest fretted note is near the position, which also keeps changes between chords in one area of the neck. Real voice leading from shape to shape would need the previous chord's shape, which a stateless renderer doesn't have; position gives the same steadiness.
- **Glide and vibrato** (`NoteExpression.h/.cpp`): MIDI 2.0 Per-Note Pitch Bend in the clip's events (M2-104-UM 7.4.12), centered at 0x80000000. Glide sets the note before's pitch one tick before each note joined to it and eases to center over the slide time. Vibrato is a sine after a delay with a fade-in, 16 steps a cycle, back to center one tick before the note ends. Both first remove the bends already on those notes, so doing it again replaces it. The bend range is a setting that should match the instrument; **Send the bend range** adds Registered Controller bank 0 index 7 at the clip's start, written as 7.25 fixed point per 7.4.13.1 (12 semitones is 0x18000000). The example in 7.4.13.3 reads as 8 integer bits instead, so it's off by default until that's checked against an instrument. MIDI 1.0 destinations don't get these: the default translation doesn't carry them.
- Code: NoteExpression.h/.cpp (6 tests), `MakeClipEventsChange`, PianoRoll `VelocityLine`, MainWindowNoteTools strum drag; StrumTests +4.

## 37. Update, November 7: the Meter row

Pete asked for a time signature track like Cubase's Signature track, and chose to keep notes at the same time when bar lines move.

- **The row** (`ArrangeRowKind::Meter`, 26 pixels) is pinned straight under Tempo and meter when `Sequence::ShowMeterRow` is set. The file stores it as `"meterRow": true`, written only when shown. Showing and hiding is undoable (`MakeMeterRowChange`). With the row shown, the Tempo row stops drawing its small meter labels.
- **Flags.** One per meter change, the first too, with its meter. Click selects, Delete removes (not the first), double-click on a flag changes its meter, and double-click elsewhere adds a change at the nearest bar. The right-click menu changes, removes, or hides the row. The Tempo row's menu has **Show Meter row** while it's hidden.
- **Dragging** a flag (not the first) snaps to the nearest bar line as drawn, and shows where it will land. `MoveMeterChange` removes the change and sets it again at the new bar, so other changes keep their bar numbers, as `SetMeterAt` and `RemoveMeterChange` already do. Notes are stored in ticks, so they keep their time and can land on other beats. Moving notes with the bars is a possible later option.
- Code: MainWindowMeterRow.cpp, ArrangeRendererMeter.cpp; AutomationTests +2.

## 38. Update, November 30: Humanize for patterns and generators

Pete: "For each of the generators and even the patterns, a "humanize" amount would also be useful. This controls how sloppy the generated notes timings are."

- **Settings** (`HumanizeAmount` on `PatternSettings` and `GeneratorSettings`): Timing in milliseconds (0 to 50, 0 is off), Velocity in percent of the note's own velocity (0 to 50, 0 is off), and Tighter on the beat (on by default: notes within a twelfth of a beat of a beat move 0.35 as far). The file writes `humanizeMs`, `humanizeVelocity` and `humanizeTighterOnBeat` in the clip's `settings`, only when they aren't the default.
- **Repeatable.** Each note's amounts come from the clip's seed, the pass and the note (its step and its ring, lane or note number), through `GeneratorRoll`, as two rolls added so small moves are the most common, the same shape as the piano roll's Humanize tool, which shares the math (`HumanizeMs`, `HumanizeVelocity`). A pattern moves differently each pass. A generator does when Each pass is Changes, and moves the same way each pass otherwise.
- **Milliseconds to ticks** go through the tempo map where the note is written. A note never moves more than a sixteenth (240 ticks) whatever the tempo, and never out of its own pass: a note moved before the pass start plays at the start, as Nudge already does. Playback looks that far past each window for notes moved into it, and plays a note only in the window where it lands, so a render in small windows plays exactly what one big window does.
- **Where it applies** (`SequenceHumanize.h/.cpp`, `Humanizer`): `ForEachGeneratorNote` (every generator type that works out its notes), `ForEachPatternNote`, the arpeggiator, Strum (the whole stroke moves, on top of its own loose hand) and Block chords (a held chord lasts until the next hit, where it lands). Chord tones and Follow key look at a note where it was written, before it moves. Keys held live for the arpeggiator or a Strum get only the velocity part, since a note can't be played before its key is pressed.
- **UI** (`MainWindowHumanize.cpp`): a **Humanize** button in the pattern's header and the generator's header, for every type, shows the timing ("Humanize: 12 ms") and opens Timing (ms), Velocity (%) and Tighter on the beat. Each change is one undo step. Picking a starter pattern keeps the pattern's Humanize.
- Code: SequenceHumanize.h/.cpp, MainWindowHumanize.cpp; 6 tests in HumanizeTests.
## 39. Update, December 1: Timing for drum patterns

Pete: "For the drum patterns, in addition to a humanizing amount, let's offer some more timing options in there. Some drum sequencers let you indicate that a specific step is going to slightly lead or slightly trail the beat." He picked lane push or pull, showing and dragging step nudge, flams and drags, swing per lane on a grid of eighths or sixteenths, groove templates, ratchets that speed up or slow down, and lanes with a step size of their own.

- **Lane push or pull** (`PatternLane::Push`, `PushInTicks`): a whole lane plays early (negative) or late, from -50 to +50 ms or -240 to +240 ticks. Milliseconds go through the tempo map, and a lane never moves more than a sixteenth whatever the tempo. The lane's header shows it in a small box next to M and S ("-12 ms", or "+30 tk" in ticks). Clicking the box, or Lane timing in the lane's menu, opens the lane's timing pop-up.
- **Lane swing** (`PatternLane::Swing`): 0 follows the pattern's Swing %; 50 to 75 is the lane's own. **Swing on** (`PatternSettings::SwingEvery`): Every second step (the default, what patterns always did), Eighth notes, or Sixteenth notes. On a grid, only the notes exactly halfway between two eighths (or two quarters) move, by the swing's share of the grid.
- **Step nudge** is drawn in the cell: a line along the bottom from the step's middle to where it plays, with a mark there (half a step either way reaches the cell's edge). Ctrl+drag across a step that's on sets it, showing "Nudge: +12 ticks" above the step; letting go is one undo step. Ctrl+Left and Ctrl+Right nudge the selected step by a 24th of a step, or one tick with Shift. The step settings' Nudge box says so in its tooltip.
- **Flams and drags** (`PatternStep::Grace`: None, Flam, Drag): one or two softer hits just before the step's first hit, moving with it, including Humanize. Spacing (`GraceMs`, 5 to 60 ms, 30 by default) and loudness (`GraceVelocity`, 10 to 100% of the step's velocity, 50 by default) are set for the whole pattern in the Timing pop-up. A grace hit that would land before the pass starts (a flam on the very first step) isn't played, since there's nowhere for it to go. Cells show a dot for each grace hit.
- **Ratchet timing** (`PatternStep::Timing`: Even, Speeding up, Slowing down), separate from the velocity shape. A repeat starts at x of the step for Even, 1 - (1 - x)² for Speeding up and x² for Slowing down, with x = repeat / count. Each repeat is no longer than the gap to the next. Even plays exactly what ratchets always did. The cell's dashes are drawn where the repeats play.
- **Grooves** (`PatternSettings::Groove`, `GrooveAmount`, `GrooveClipId`), played over the steps as the pattern plays; the steps don't change. Built in, on a 4/4 bar of sixteenths: Swing 54, 58, 62, 66 and 71% (every second sixteenth late, the amounts drum machines use), Triplet shuffle (the eighth between the beats a third of a beat late), Laid back (beats 2 and 4 24 ticks late) and Pushed (the eighths between the beats 20 ticks early, the sixteenths between those 10). From another clip measures that clip's feel with the piano roll's `ExtractGroove`, from its start in 4/4 bars on the pattern's step size, and moves hits (up to half a grid step) and makes them louder or softer by its accents. The amount scales both. A hit more than an eighth of the groove's grid away from it, like a triplet over sixteenths, is left alone. Without the song (the arrange view's preview of a clip), or when the clip is gone, there's no clip groove.
- **Lanes with their own step size** (`PatternLane::StepTicks`, 0 is the pattern's): a drum lane can run any of the pattern step sizes, like sixteenth triplets over a straight kick. It always keeps its own number of steps. Each pass of the pattern it plays the steps that start inside the pass, counting on from the pass before, so its conditions and its length work as other lanes' do; `PatternCycleSteps` and Make notes count how many passes it takes to line up. Picking a size for a lane that filled the pass keeps it filling the pass (16 sixteenths become 24 sixteenth triplets), and so do new pattern step counts and step sizes. The editor draws its cells by time, so they line up with the other lanes, hatches the rest of the row past its end, and its header says "C1 (36) · 24 × 1/16T". The arrow keys keep the selection at the same time when moving between lanes.
- **Order and reach.** For each hit, in this order: where the step is written, swing, the groove, the lane's push, the step's nudge, then ratchet repeats and Humanize, with grace hits placed before the moved first hit. A step's first hit pushed past the end of its pass plays at the pass's last tick; repeats past it don't. Playback looks far enough past each window for every hit moved into it (`PatternTimer::Reach`) and plays a hit only in the window where it lands, so small windows play exactly what one big window does, and Make notes and export match playback.
- **File keys** (written only when not the default, older files load unchanged): in a pattern's `settings`, `swingEvery` ("8ths" or "16ths"), `graceMs`, `graceVelocity`, `groove` ("swing54", "swing58", "swing62", "swing66", "swing71", "tripletShuffle", "laidBack", "pushed" or "clip"), `grooveAmount` and `grooveClip` (a clip id); on a lane, `push`, `pushUnit` ("ticks"), `swing` and `stepTicks`; in a step's options, `grace` ("flam" or "drag") and `ratchetTiming` ("speedingUp" or "slowingDown").
- **UI** (`MainWindowPatternTiming.cpp`, `PatternEditorTiming.cpp`): a **Timing** button in the pattern's header after Humanize (it shows the groove, "Timing: Swing 62%") opens Swing on, Groove, the clip to take the feel from, Groove amount, Flam and drag spacing and Grace hit velocity. The lane's timing pop-up has Push or pull, Measured in (milliseconds or ticks; switching converts at 120 BPM), Swing of its own with Lane swing, and Step size (drum lanes). The step settings add Ratchet timing (on when there's a ratchet) and Flam or drag. The menu key and Shift+F10 open the selected lane's menu. Each change is one undo step. Picking a starter pattern keeps the pattern-wide timing.
- Code: SequencePatternTiming.h/.cpp, PatternEditorTiming.cpp, MainWindowPatternTiming.cpp; 8 tests in PatternTimingTests, including one that renders in 7, 37 and 500-tick windows.
## 40. Update, December 1: Dynamics, fills and lane tools for patterns

Pete picked ghost, normal and accent hits, an accent row, velocity bars, fill conditions, and shift, reverse, random fill and copy and paste for a lane.

- **Step levels** (`PatternStep::Ghost`, and the `Accent` flag melodic steps already had, now for drum steps too; never both, an accent wins): Normal, Accent or Ghost. A ghost plays at `GhostVelocity` percent of the step's velocity (5 to 90, 25 by default). An accent plays `AccentAmount` percent of the way from its velocity to full (0 to 100, 100 by default, which is exactly what a melodic accent always played). Cells draw a ghost faint with a dashed edge and an accent bold with an amber edge and a bar at its top.
- **Clicking.** A plain click still turns a step on or off, the way it always has, so programming and erasing a beat stays one click per step and the click-and-drag velocity gesture is unchanged. Shift+click goes through the levels: a step that's off goes on as an accent, then Accent, Ghost, Normal and round again. Shift+Space and Shift+Enter do the same from the keyboard, and the step settings have a **Level** box (Normal, Accent, Ghost), which replaces the melodic Accent check box. The melodic Accent row still toggles a step's accent.
- **Accent row** (`PatternSettings::AccentRow`, sorted step numbers, drum patterns only): a row named Accent under the drum lanes, above Add a lane. A marked step makes every lane that starts a hit inside that step of the pattern play `AccentRowAmount` percent of the way to full velocity (50 by default), on top of the step's own level. Click a cell, or select a step and press A, to mark or unmark it (it marks the pattern step the selected step starts in, so it works for lanes with their own step size).
- **Velocity bars**: a **Velocity bars** toggle in the pattern's header shows an 88-pixel strip under the steps with a bar for each step of the selected lane (the first lane with nothing selected, or a melodic pattern's line). Dragging across it draws the velocities of the steps that are on, filling in any steps a quick drag skips, and letting go is one undo step. Ctrl+Up and Ctrl+Down change the selected step's velocity by 8 of 127, or 1 with Shift, with or without the strip. The strip's on or off isn't saved.
- **Fill conditions** (`StepCondition::Fill` and `NotFill`, with `PatternSettings::FillEvery`, 2 to 16, 4 by default): Fill plays only on the last pass of every Fill every passes, and Not fill on the others. They count the clip's passes, not the lane's, so lanes of different lengths fill together. `PatternCycleSteps` and Make notes run until the fills come round again. Cells show "Fill" or "No fill". First pass and Not first pass already existed.
- **No live Fill button.** Playback works out notes a little ahead of time and Make notes and export must match playback, so a button held while playing would come in late and couldn't be saved or exported. Fill every covers the same need in a way that repeats.
- **Lane tools** (in the lane's menu, and in `SequencePatternDynamics.h`): Shift steps left and right (Alt+Left, Alt+Right), wrapping inside the lane's length; Reverse steps; Random fill at 10, 25, 40, 50 or 75% of steps, from a new seed each time, so the steps it makes are stored and play the same way every time; Clear steps; Copy steps (Ctrl+C); Paste steps (Ctrl+V), which replaces the selected lane's steps, in this pattern or another; and Paste as a new lane (Ctrl+Shift+V, drum patterns). Pasted drum steps play the lane's note; a melodic pattern keeps the copied notes. Each is one undo step.
- **Clipboard.** Copy keeps the lane inside the app, and pasting reads only that copy. It also puts a text picture of the lane on the Windows clipboard for people ("Snare: .... x... .... g...", x a step, X an accent, g a ghost). The app doesn't read that text back, and it isn't a format: the clipboard formats come later. With a lane copied, Ctrl+V in the pattern editor pastes steps; with nothing copied, it pastes messages as before.
- **Dynamics** button in the pattern's header, after Timing: Ghost velocity (%), Accent amount (%), Accent row amount (%) (drum patterns) and Fill every (passes). Each change is one undo step. Picking a starter pattern keeps these, but not the accent row.
- **Order.** A step's velocity is its own, then its level, then the accent row, then the groove's accent, then its ratchet shape, and grace hits take their share of that. All of it comes from the steps and the settings, so playback, Make notes and export match.
- **File keys** (written only when not the default; older files load unchanged): in a pattern's `settings`, `ghostVelocity`, `accentAmount`, `accentRowAmount`, `fillEvery` and `accentRow` (an array of step numbers, from 0); in a step's options, `ghost: true`; and the step conditions `"fill"` and `"notFill"`. An older version reads a Fill step as Every time.
- Code: SequencePatternDynamics.h/.cpp, PatternEditorDynamics.cpp, MainWindowPatternDynamics.cpp; 6 tests in PatternDynamicsTests.

## 41. Update, December 1: cut, copy and paste notes, and clipboard formats other apps can use

Pete: "Enable copying and pasting MIDI notes within the clips and across clips (right-click menu, also control-c/control-v), right from the piano roll at the bottom." And: "This feels like an opportunity to define a MIDI 2.0-friendly clipboard format for Windows." Issue #1351 also asked for Ctrl+X, an Edit menu, and Ctrl+drag to copy notes.

### What the app does

- **Keys.** Ctrl+C copies the selected notes and Ctrl+X cuts them. Ctrl+V pastes. All three are window shortcuts, skipped while typing in a text box.
- **Menus.** An **Edit** menu at the start of the note toolbar (after Quantize and Strum) has Cut, Copy and Paste. The roll's right-click menu (and the menu key and Shift+F10) has them at the top, above the note tool groups. Paste from the right-click menu lands where it was clicked, on the snap grid.
- **Ctrl+drag** on a note copies the selected notes to where they're let go, and leaves the originals in place (drawn as not selected while dragging). Ctrl+click without a drag still adds a note to the selection, or takes away a note that was already selected, as before. Shift still keeps the pitch while dragging.
- **Where a paste lands.** In the roll: at the playhead when it's inside the part of the clip in view, otherwise at the first grid line in view. Pitches stay as copied. The pasted notes become the selection. A clip grows to whole bars to hold notes pasted past its end, in the same undo step.
- **Where Ctrl+V goes**, in order: the pattern editor's copied lane steps (when the pattern editor has focus and a lane was copied, section 40); the open notes clip, when the roll has focus (clicking in the roll or double-clicking a clip gives it focus); a new notes clip named "Pasted n" on the selected track at the playhead, whole bars long, opened in the editor; and the paste messages dialog (section 10) for text that has no notes, or any text pasted outside the roll. Each paste is one undo step ("Paste notes"), and so are Cut and a Ctrl+drag copy.
- **Across clips** works the same way: copy in one clip, open another, paste.
- **Fine print.** Copying writes only notes. Per-note pitch bend, per-note controllers and the clip's other events stay behind. Chance and Strum offset aren't in any format; the app keeps the notes it last copied and uses them when the same clip file bytes come back, so a copy and paste inside one running app keeps them. Pasting into a pattern or generator clip isn't possible; Ctrl+V makes a new clip then.
- Code: NoteClipboard.h/.cpp (the formats, no XAML), MainWindowNoteClipboard.cpp (keys, menus, the Windows clipboard), PianoRoll.cpp (Ctrl+drag); 7 tests in NoteClipboardTests, including damaged and oversized data.

### The clipboard formats

Copy puts three formats on the clipboard at once. Paste reads the first one it finds that has notes, in this order. All three carry the same notes, in the same order.

| Clipboard format | What it holds | Timing |
| --- | --- | --- |
| `MIDI 2.0 Clip File` (registered name) | A MIDI Clip File (M2-116-U v1.0): MIDI 2.0 notes with 16-bit velocity, attribute and release velocity | Yes, 960 ticks per quarter note |
| `Standard MIDI File` (registered name) | A Standard MIDI File (RP-001), format 0, one track: MIDI 1.0 notes | Yes, 960 ticks per quarter note |
| `CF_UNICODETEXT` | Universal MIDI Packet words as hex text, one message a line | No |

**How the names work on Windows** (checked on Windows 11 with a test script): `DataPackage.SetData(L"MIDI 2.0 Clip File", stream)` makes a registered clipboard format with exactly that name, so a Win32 app reads it with `RegisterClipboardFormatW(L"MIDI 2.0 Clip File")` and `GetClipboardData`, and gets an `HGLOBAL` with the bytes. The other way works too: a Win32 app's `SetClipboardData(RegisterClipboardFormatW(L"MIDI 2.0 Clip File"), hglobal)` shows up in `DataPackageView.Contains` and `GetDataAsync`, which hands back an `IRandomAccessStream` of the memory. `GlobalSize` can be larger than the data, so a reader goes by the format's own lengths (End of Clip, the MTrk chunk length) and ignores bytes after them. `Clipboard.Flush` (which keeps the data after the app closes) can fail with `CLIPBRD_E_CANT_OPEN` (0x800401D0) just after `SetContent`, while something else has the clipboard open; the app tries four times, 50 ms apart. `SetText` puts `CF_UNICODETEXT` on the clipboard, and Windows makes `CF_TEXT`, `CF_OEMTEXT` and `CF_LOCALE` from it.

**Time 0 is where the copy starts**: the start of the earliest copied note, which becomes tick 0. Paste puts time 0 at the paste point, and every note keeps its distance from it. A writer that copies a range instead of notes puts time 0 at the start of the range. A reader keeps the times it reads from time 0 (it doesn't move the first note to time 0).

**Group and channel.** The notes go out on the group of the track they came from, and on the track's channel when the track sets one, otherwise on each note's own channel: the channel they play on. A reader that pastes onto a track ignores the group.

#### `MIDI 2.0 Clip File`

Exactly the bytes of a `.midi2` file, big endian, in this order. Every message after the header has its own Delta Clockstamp (DCS), 0 for messages at the same time.

1. `53 4D 46 32 43 4C 49 50`: "SMF2CLIP".
2. DCS 0 (`00400000`), then Delta Clockstamp Ticks Per Quarter Note 960 (`003003C0`). No Set Profile On messages.
3. Clip Configuration Header: DCS 0, Set Tempo (Flex Data, `D g 10 0000`, then the tempo in 10 ns units per quarter note, then two zero words); DCS 0, Set Time Signature (`D g 10 0001`, then numerator, denominator as a power of 2, and `08` thirty-second notes per quarter, then two zero words). They're the tempo and meter where the copy starts, for information. They aren't repeated after Start of Clip, as M2-116-U 7.1.1 and 7.1.2 recommend, because time 0 is the first note, not the start of a bar.
4. DCS 0, Start of Clip (`F0200000 00000000 00000000 00000000`).
5. DCS 0, MIDI Clip Name (Flex Data metadata text, status bank 1, status 3, UTF-8, as many packets as it needs), when the clip has a name.
6. The notes: for each note a MIDI 2.0 Note On `4g9c nn tt` `vvvv aaaa` (g group, c channel, nn note number, tt attribute type, vvvv velocity, aaaa attribute data) at its start, and a MIDI 2.0 Note Off `4g8c nn 00` `rrrr 0000` (rrrr release velocity) at its end. In time order; at the same time, note offs come before note ons, so a note that starts where the same note ends pairs up right. A note on with velocity 0 is a real note on (MIDI 2.0 has no velocity 0 note off). A gap longer than 1,048,575 ticks is a full DCS, a NOOP, then the rest (M2-116-U 3.2.2).
7. DCS to the end of the last note, then End of Clip (`F0210000 00000000 00000000 00000000`). Nothing follows it.

Example, one middle C (note 60) an eighth note long (480 ticks) at velocity `C000`, release `8000`, group 1 and channel 1 (both 0 in the bytes), 120 BPM 4/4, clip name "Riff":

```
53 4D 46 32 43 4C 49 50                          SMF2CLIP
00 40 00 00  00 30 03 C0                         DCS 0, DCTPQ 960
00 40 00 00  D0 10 00 00 02 FA F0 80 00..00       DCS 0, Set Tempo 50,000,000 x 10 ns
00 40 00 00  D0 10 00 01 04 02 08 00 00..00       DCS 0, Set Time Signature 4/4
00 40 00 00  F0 20 00 00 00..00                   DCS 0, Start of Clip
00 40 00 00  D0 10 01 03 52 69 66 66 00..00       DCS 0, MIDI Clip Name "Riff"
00 40 00 00  40 90 3C 00 C0 00 00 00              DCS 0, Note On
00 40 01 E0  40 80 3C 00 80 00 00 00              DCS 480, Note Off
00 40 00 00  F0 21 00 00 00..00                   DCS 0, End of Clip
```

What the Sequencer's reader does, and what any reader has to check, since the bytes come from any app:

- The first 8 bytes are "SMF2CLIP", or it isn't this format.
- Take the ticks per quarter note from the DCTPQ, whatever it is (0 is read as 960), and scale.
- Read each message's length from its message type (M2-104-UM), and stop cleanly if the data ends partway: keep the notes read so far and treat the end of the data as the end of the clip.
- Times are the running sum of DCS values. Use 64 bits: a hostile file can add up to far more than 32.
- Notes: MIDI 2.0 Note On and Note Off, and also MIDI 1.0 (message type 2) ones, where a note on at velocity 0 is a note off and 7-bit velocities scale up to 16 bits (M2-115). Pair each note off with the oldest open note on the same channel and note number. A note with no note off ends at End of Clip.
- Stop at End of Clip. Skip messages that aren't notes, and stream messages other than Start and End of Clip.
- Limits in the Sequencer: 16 MB of data, 4,000,000 messages, 500,000 notes, and no note past tick 2,147,483,647 at 960 per quarter note. Notes past those are left out and counted.

#### `Standard MIDI File`

Exactly the bytes of a `.mid` file, RP-001, for apps that only know MIDI 1.0:

- `MThd`, length 6, format 0, 1 track, division 960 ticks per quarter note.
- One `MTrk`: at time 0 a Sequence/Track Name (`FF 03`) when the clip has a name, Time Signature (`FF 58 04 nn dd 18 08`), and Set Tempo (`FF 51 03`), the same tempo and meter as the clip file; then note on (`9c`) and note off (`8c`) messages at the same times and in the same order as the clip file; then End of Track (`FF 2F 00`). No running status.
- Velocities are 16 bits scaled down to 7 (M2-115: the top 7 bits). A note on that would scale to 0 is written as 1, since 0 would be a note off. The note off's velocity is the release velocity scaled the same way. Attributes don't fit and are left out.

The same example note:

```
4D 54 68 64 00 00 00 06 00 00 00 01 03 C0        MThd, format 0, 1 track, 960
4D 54 72 6B 00 00 00 24                          MTrk, 36 bytes
00 FF 03 04 52 69 66 66                          name "Riff"
00 FF 58 04 04 02 18 08                          4/4
00 FF 51 03 07 A1 20                             500,000 microseconds a quarter note
00 90 3C 60                                      note on, velocity 96
83 60 80 3C 40                                   480 ticks later, note off, velocity 64
00 FF 2F 00                                      end of track
```

A reader checks the `MThd` header, reads format 0, 1 or 2, scales any division to its own, and treats every length in the file as a claim to check against the bytes there. The Sequencer reads it with the same Standard MIDI File reader as the MIDI Player, limited to 16 MB, puts every track's notes together, scales 7-bit velocities up to 16 bits, and keeps the times from the start of the file.

#### Text

What MIDI Monitor's **Copy as UMP words** writes, so the notes paste into MIDI Monitor's tools and the console: one message a line, each word as 8 uppercase hex digits, one space between words, and CR LF after each line. For the example note: `40903C00 C0000000` and `40803C00 80000000`. The lines are the note ons and note offs in the clip file's order. There are no times.

Reading text (the paste messages reader, section 10): words in hex with or without `0x`, separated by spaces, tabs or commas; a line can hold several messages; a line whose words don't make whole messages is skipped. With no times, the Sequencer lays notes out one step apart: each note on starts one step (the snap grid, at least a sixteenth) after the one before and lasts a step, and a note off gives its note the release velocity. Text with no note ons isn't notes, and goes to the paste messages dialog. Limits: 16 million characters and 1,000,000 messages.

### Not done yet

- Public documentation: done, `docs/kb/midi-clipboard-formats.md` (notes, chords, text, Hooktheory as read-only), with C++ and Rust samples in `samples/cpp-win32/midi-clipboard` and `samples/rust/midi-clipboard` that write the same bytes as this section.
- Reading Hooktheory's clipboard text. (Chords on the clipboard: section 42.)
- Not seen on screen: the Edit menu, the right-click items, Ctrl+drag drawing, and pasting between this app and other apps were checked only by the unit tests and a script that put the formats on the clipboard and read them back.

## 42. Update, December 1: pick several chords, and chords on the clipboard

Pete: "Also the ability to select multiple chords from the chord track and then paste them at the playhead".

### What the app does

- **Picking chords** on the Key and chords row. A click picks one chord. Shift+click picks every chord from the one picked first to the one clicked (Ctrl+Shift+click adds that range to what's picked). Ctrl+click adds a chord, or takes it out if it was picked. A drag along empty space under the keys picks every chord the dragged span touches, drawn as a see-through band while dragging. Picked chords have the selection outline.
- **Keys** (once the row was clicked, the timeline takes the keys): Left and Right pick the chord before the first picked one or after the last; Shift+Left and Shift+Right add it. The status line reads out the chord's name and how many are picked. Escape lets go of them all. Delete takes them all out.
- **Moving.** Dragging any picked chord moves them all together, the dragged one on the Snap grid and the rest keeping their spacing, no further left than the start. Where they land, the chords there are cut short, split or taken out, as when one chord moves. Changing a chord's length still works on one chord, and a click on a picked chord without dragging picks just that one.
- **Cut, copy and paste.** Ctrl+C, Ctrl+X and Ctrl+V work on the row after it was clicked last (a click on any other row, or in the piano roll, gives them back to notes). The row's right-click menu has **Cut**, **Copy** and **Paste here** at the top, and its Delete item says "Delete chords" when several are picked. A right-click on a picked chord keeps the selection.
- **Where a paste lands.** Ctrl+V: at the playhead, as it is. Paste here: where the menu was opened, on the Snap grid. The chords keep their spacing from the first one. Every chord already in the time the paste covers (from the paste point to the end of the last pasted chord, gaps included) is cut short, split or taken out. Key changes don't move and aren't copied. The pasted chords become the picked ones.
- **Undo.** Moving, deleting, cutting and pasting several chords are each one undo step: "Move chords", "Delete chords", "Cut chords", "Paste chords".
- **Where Ctrl+V goes** now: the pattern editor's copied steps, then the open notes clip when the roll has focus, then the Key and chords row when it was clicked last, then a new notes clip (section 41). A paste of copied chords into the roll says the clipboard has chords, not notes.
- Code: ChordClipboard.h/.cpp (formats and the edits for several chords, no XAML), MainWindowChordClipboard.cpp (picking, keys, menu, the Windows clipboard); 7 tests in ChordClipboardTests.

### The clipboard formats

Copy puts two formats on the clipboard. Paste reads the clip file first, then the text.

| Clipboard format | What it holds | Timing |
| --- | --- | --- |
| `MIDI 2.0 Clip File` (registered name, the same one notes use) | A MIDI Clip File (M2-116-U) of Flex Data Set Chord Name messages (M2-104-UM 7.5.8) | Yes, 960 ticks per quarter note |
| `CF_UNICODETEXT` | The chord names, like `Am \| F \| C \| G` | No |

There's no `Standard MIDI File` for chords: Standard MIDI Files have no chord event.

#### `MIDI 2.0 Clip File` with chords

The same layout as for notes (section 41): "SMF2CLIP", DCS 0 and DCTPQ 960, the Clip Configuration Header with Set Tempo and Set Time Signature where the copy starts, DCS 0 and Start of Clip, the messages, then End of Clip at the end of the last chord. Time 0 is the start of the first copied chord. A clip file can hold notes and chords together; this app writes chords only, and its notes copy writes notes only.

- **Set Chord Name** for each chord at its start: `D g 1 0 00 06` (Flex Data, group g, address 1 so the whole group, status bank 0, status 6), then `s t TT A1 A2` (tonic sharps or flats s as a 4-bit signed number, tonic letter t with A = 1 to G = 7, chord type TT, two alterations), then `A3 A4 00 00` (zero), then `bs bn 00 00 00` (bass sharps or flats and bass letter; `8` and `0` when the bass is the root). The app writes group 1 (0 in the bytes). Roots and basses are spelled in the key at the chord's place, the same way the row and the sequence file spell them; the Settings choice of sharps or flats changes only the text.
- **Clear Chord** (`D g 1 0 00 06`, then three zero words) where a chord ends when there's a gap before the next one. A chord otherwise lasts until the next Set Chord Name, and the last one until End of Clip.

Example: Am and F, a bar each, 120 BPM 4/4, in C major:

```
53 4D 46 32 43 4C 49 50                          SMF2CLIP
00 40 00 00  00 30 03 C0                         DCS 0, DCTPQ 960
00 40 00 00  D0 10 00 00 02 FA F0 80 00..00       DCS 0, Set Tempo
00 40 00 00  D0 10 00 01 04 02 08 00 00..00       DCS 0, Set Time Signature 4/4
00 40 00 00  F0 20 00 00 00..00                   DCS 0, Start of Clip
00 40 00 00  D0 10 00 06 01 07 00 00 00 00 00 00 80 00 00 00   DCS 0, Set Chord Name A minor
00 40 0F 00  D0 10 00 06 06 01 00 00 00 00 00 00 80 00 00 00   DCS 3840, Set Chord Name F major
00 40 0F 00  F0 21 00 00 00..00                   DCS 3840, End of Clip
```

**Chord types.** Each of the app's 37 chord types is written as the spec's chord type plus the alterations that make it (M2-104-UM Table 14; alteration types 1 add, 2 subtract, 3 raise, 4 lower, then the degree), so each reads back as itself:

| App | Spec type and alterations |
| --- | --- |
| C, Cm, C7, Cmaj7, Cm7, Cdim, Csus4, Csus2, C6, Cm6, C9, Cmaj9, Cm9 | Major, Minor, Dominant, Major 7th, Minor 7th, Diminished, Suspended 4th, Suspended 2nd, Major 6th, Minor 6th, Dominant ninth, Major 9th, Minor 9th |
| Caug, Cdim7, Cm7♭5, C7sus4, C11, C13 | Augmented, Diminished seventh, Half diminished, 7 Suspended 4th, Dominant 11th, Dominant 13th |
| Cm(maj7), Caug7, Cmaj11, Cmaj13, Cm11, Cm13, C5 | Major-minor, Augmented seventh, Major 11th, Major 13th, Minor 11th, Minor 13th, Power |
| Cadd9, Cmadd9 | Major add 9, Minor add 9 |
| C7sus2 | Dominant, subtract 3, add 2 |
| C7♭5, C(♭5), Cmaj7♭5 | Dominant, Major, Major 7th, each lower 5 |
| Cdim(maj7) | Major-minor, lower 5 |
| Caug(maj7) | Major 7th, raise 5 |
| C6/9, Cm6/9, Cm(maj9) | Major 6th, Minor 6th, Major-minor, each add 9 |

What doesn't fit, both ways:

- Written by this app: nothing is lost. Every chord type, root and bass goes out exactly; a chord's length becomes the time to the next message.
- Read from another app: a chord type with alterations this app has no type for (for example Dominant with a raised 9th) becomes the plain chord type (C7), and is counted as changed. A bass chord (a polychord, the bass chord type and its alterations in the last word) is dropped and the bass note kept, also counted as changed. **Pedal** (type `17`), reserved types, and a tonic or sharps and flats outside the spec's values (more than two either way) can't be read, so that chord is left out and counted; it still ends the chord before it. Clear Chord leaves a gap.
- Reading takes Set Chord Name on any group, and on a channel as well as the whole group. Two at the same time: the later one wins. A chord with no End of Clip after it lasts a 4/4 bar.
- Limits: 16 MB of data, 4,000,000 messages, 10,000 chords. Data that ends early keeps the chords read so far.

#### Text

The chord names the row shows, spelled the way Settings says (follow the key, sharps or flats), with ♯ and ♭, joined by ` | `: `Am | F | C | G`. A gap between copied chords is `N.C.`. There are no lengths.

Reading text: words are split at spaces, tabs, commas, semicolons and new lines, and each is read the way the chord picker reads a typed name (`Bb`, `F#m7b5`, `C/E`, `Cmaj7`, `CΔ7`, `C-7` and so on). With a `|` anywhere in the text, each part between bars is one bar of the meter at the paste point, and its chords share it equally (`| Am F | C G |` is two chords a bar). With no `|`, each chord is a bar. `N.C.` is a bar (or a share) with no chord, `%` repeats the chord before it, and repeat signs (`|:` and `:|`) are ignored. A word that isn't a chord is left out, takes no time, and is counted. Text where fewer than half the words are chords isn't read as chords at all, so ordinary text and the notes copy's UMP word text don't paste as chords. Limits: 1,000,000 characters and 10,000 chords.

### Not done yet

- Not seen on screen: picking, the sweep band, moving several chords, the menu items and pasting were checked only by the unit tests and builds. Pasting between this app and other apps wasn't tried.
- Ctrl+A for every chord on the row, and a way to reach the row by keyboard alone (Tab goes to the timeline, but Up and Down pick tracks, not the row).

## 43. Update, December 1: paste what Hooktheory copies

Pete: "Another paste format: whatever Hooktheory uses when you copy a melody, chords, or both. It appears to be a json format."

### What the app does

- When you copy a melody, chords or both in Hooktheory, it puts JSON text on the clipboard. Ctrl+V and the Paste menu items read the clipboard text with this reader first, wherever they paste. When the text is Hooktheory's, that wins over reading text as UMP words or chord names.
- **Melody:** into the open notes clip at the roll's paste point when the roll has focus (section 41), otherwise into a new notes clip on the selected track at the playhead. The new clip is whole bars long and named like other pasted clips; its origin says "Pasted from Hooktheory". Every note gets velocity 96 (MIDI 1.0 terms), on channel 1. Rests take no note.
- **Chords:** onto the Key and chords row at the same place (the playhead, or where the clip's paste lands in the song), replacing the chords in the time the paste covers, as a chord paste does (section 42). The pasted chords become the picked ones.
- **Keys:** onto the row too, when the paste has chords or the row is already showing. Keys already in the time the paste covers are taken out, and the key that was in force where the paste ends starts again there, so the rest of the song keeps its key. A key that only repeats the one before it is left out.
- If the row was hidden or not there, a paste with chords shows it. A melody-only paste doesn't add the row.
- Copy All pastes everything as one undo step, "Paste from Hooktheory". The status line says how many notes, chords and keys were pasted, and, when there were any, how many were left out, how many became the nearest chord or key this app has, and how many tempo, meter and other changes weren't pasted.
- This app only reads Hooktheory's text. It never writes it, so you can't copy from here to Hooktheory.
- Code: HooktheoryPaste.h/.cpp (the reader and placing keys, no XAML), MainWindowHooktheory.cpp (the paste); 7 tests in HooktheoryPasteTests, with small made-up songs.

### What's read

Hooktheory's clipboard text isn't documented, and it's Hooktheory's, not ours. This is only what this app reads from it, as seen in copies; it isn't a definition of the format.

- The text is one JSON object. It can hold the song twice: an older layout at the top level (`notes`, `chords`, `keys`, times as `beat` and `duration` in quarter notes, the first beat being 1) and a `modern` object with a `version` and a `payload` (`notes`, `chords`, `keys`, times as `startTick` and `durationTicks` at 480 ticks per quarter note, and `baseTick`). The modern one is read when `version` is `hooktheory-clipboard-v1`. Otherwise the older one is read; when there's no older one, a modern one with another `hooktheory-clipboard` version is read as if it were v1.
- When every start in the modern payload is at or after `baseTick`, times count from `baseTick`.
- **Keys:** `tonic` (a letter with `b` or `#`) and `scale`. Major, minor, Dorian, Phrygian, Lydian, Mixolydian and harmonic minor become those keys. Locrian, melodic minor, Phrygian dominant and Lydian dominant place notes and chords by their own steps, and the row shows the scale that shares the most notes with them (Phrygian, Dorian, Phrygian and Lydian), counted as changed. An unknown scale name is read as major, or natural minor when its name has "minor" in it, also counted. The first key starts at time 0.
- **Melody notes:** `sd` is a scale degree, `1` to `7`, with `b` or `#` in front to lower or raise it a semitone, in the key at the note's time; `octave` moves it by octaves. Degree 1 at octave 0 is the tonic nearest middle C: C to F♯ from middle C up (MIDI 60 to 66), G to B below it (55 to 59). `isRest` notes are skipped but count toward where the paste ends.
- **Chords:** `root` is a scale degree and `type` is 5 for a triad, 7 for a seventh (9, 11 and 13 stack further), built from the key's scale. Then:
  - `inversion` 1, 2 or 3 puts the third, fifth or seventh in the bass (a slash chord).
  - `applied` makes a secondary chord, like V/V. The older layout has the target degree in `root` and the secondary degree in `applied`; the modern layout has them the other way around, so the same chord reads the same from both. The chord is built on the target's major scale. A vii seventh before a minor chord is a diminished seventh (as in its harmonic minor); before a major one it's half diminished.
  - `suspensions` `[4]` or `[2]` turn the third into a perfect fourth or a major second.
  - `adds` `9` (or `2`), `11` (or `4`) and `13` (or `6`) add that scale note; `omits` `3` or `5` take the third or fifth out. A chord without its fifth keeps its name (G7 without the fifth is still G7).
  - `alterations` `b5`, `#5`, `b9`, `#9`, `#11` and `b13` change or add those notes.
  - `borrowed` is a mode name (the scales above), which changes the scale the chord is built from, or a list of seven semitone counts from the tonic, one for each degree (they can be below 0, for a lowered tonic).
  - `pedal` is a scale degree in the key, put in the bass.
  - Elevenths and thirteenths follow this app's spelling: an eleventh leaves out a major third, and a thirteenth leaves out the eleventh.
- What the chord ends up holding is matched to the app's 37 chord types. When no type holds exactly those notes, the nearest one is used (keeping the most notes, adding none if it can) and counted as changed. Also counted as changed: `substitutions`, other `type` values, unreadable alterations or borrowed scales, and an inversion whose note was left out.
- Not pasted, but counted: `tempos`, `meters`, `swings`, `sections`, `breaks` and `audioClips`. Also not read: `fp`, `id`, `voice`.

### Limits and bad text

- Text over 4 MB (4,194,304 characters) isn't read as Hooktheory's at all (it goes to the paste it would have gone to before).
- 100,000 notes, 10,000 chords and 1,000 keys; past those, the rest are left out and counted.
- A value of the wrong kind (a degree that isn't one, a time that isn't a number, a note outside 0 to 127, a length of 0 or less, a time past the end of a sequence) leaves that note, chord or key out and counts it. Text that isn't JSON, or JSON that doesn't look like Hooktheory's, is pasted as before.

### Not done yet

- Not seen on screen: the paste was checked only by the unit tests, the builds and a run of the reader over one real Hooktheory copy (not committed; it's someone's song). Pasting from Hooktheory itself in a running app wasn't tried.
- Tempo, meter and swing aren't applied. A future change could apply them when pasting into an empty song.
- Velocity, voices and note spelling aren't in the copy, so they aren't kept.

## 44. Update, December 1: import MusicXML scores

Pete asked whether the MIDI part of MusicXML could come in and go out, then decided: "Import is in and export is out for now."

### What the app does

- **File > Import > MusicXML score…** reads `.musicxml` and `.xml` files (MusicXML's `score-partwise` and `score-timewise`) and compressed `.mxl` files. The Open picker has a "MusicXML score" filter too, and dropping one of these files on the window imports it. A compressed file is told apart from plain XML by its first bytes, not its name.
- The file is read away from the window. Then the score lands the way a Standard MIDI File does: each part that plays a note becomes a track with one clip at the start, and every track plays to the synth until it's given a device. An untouched new sequence gives way to the score and takes its title (`movement-title`, or `work-title`) and copyright (`rights`). Tempo and meter come in when the sequence still has the default 120 BPM and 4/4; lyrics when it has none; keys and chord symbols when its Key and chords row has none. Everything is one undo step, "Import".
- When anything was changed or left out, a dialog lists it after the import (grace notes, cue notes, quarter tones, notes out of range, chords and keys changed or left out, meters, lyrics of other verses and parts, repeats written out, and anything past the limits). The status line says how many tracks were added, as other imports do.
- Import only. The app doesn't write MusicXML.
- Code: MusicXmlImport.h/.cpp (the reader, no XAML), MainWindowMusicXml.cpp (landing it and the dialog); 11 tests in MusicXmlImportTests, with small scores written for them.

### What's read

- **Parts:** `part-name` (or `part-abbreviation`) names the track; with neither it's "Part 1", "Part 2" and so on. A part's `midi-instrument` gives the channel (`midi-channel`), the start-up sound (`midi-program` and `midi-bank`, as people count them, from 1), volume (`volume`, a percent, sent as controller 7) and pan (`pan`, -90 left to 90 right, sent as controller 10). A part with no channel gets the first channel no other part asked for, skipping channel 10, so parts on one synth don't take each other's sounds. A drum part (`midi-unpitched`) with no channel gets channel 10. When a part's instruments use more than one channel, each note keeps its own, and the other instruments' sounds go at the start of the clip. A `midi-instrument` inside a `sound` partway through becomes a program change in the clip.
- **Notes:** `step`, `alter` and `octave` make the note number (C4 is 60). A quarter tone is rounded to the nearest semitone and counted. `duration` is in the part's `divisions`, which can change anywhere, and becomes ticks at 960 per quarter note. `chord` stacks a note on the one before, `backup` and `forward` move back and forth for other voices, and `rest` takes time. `tie` start and stop (or the drawn `tied`, when a file has no `tie`) join the pieces into one note, across bar lines too. Cue notes take time but don't play. Drum notes play the instrument's `midi-unpitched` note, or the note they're drawn on when there's none.
- **Grace notes** play as short notes, a 64th note (60 ticks) each, just before the note they lead to, in the same voice. They don't take time from anything else.
- **Velocity:** a note's `dynamics` attribute, or the last `sound dynamics`, as a percent of forte, which is velocity 90. A dynamics mark (pp, p, mf, f and so on) with no `sound` sets it too. A score that never says plays at velocity 102 (about 80% of 127). Velocities are scaled up to MIDI 2.0's 16 bits like a Standard MIDI File's.
- **Transposing instruments:** `transpose` (`chromatic` and `octave-change`) moves the notes so they sound right. The part's keys and chord symbols move with it.
- **Tempo:** `sound tempo`, and a `metronome` mark with no `sound` (a half note at 60 is 120 quarter notes a minute). A tempo at the very start goes at the start of the song.
- **Meter:** `time`, including several beats and beat types or beats like "3+2" added up. A measure shorter or longer than its meter gets a meter of its own (a short bar of 6/8 becomes 4/8), so every bar after it stays on the grid. A first measure that's short is a pickup: the song starts partway into the first bar so its notes land on the right beats. A meter with a beat that isn't a power of 2, or "senza misura", is left out and counted; its bars still play.
- **Keys:** `key` with `fifths` and `mode` (major, minor, Ionian, Aeolian, Dorian, Phrygian, Lydian and Mixolydian). Locrian becomes Phrygian, and a key written note by note is left out; both are counted. Keys come from the first part that has one.
- **Chord symbols:** `harmony` with `root`, `kind`, `bass`, `inversion` and `degree` (add, alter, subtract) at their place in the measure (`offset` too). Every common kind maps to one of the app's chord types; `degree` changes are matched to the type that holds exactly those notes, or the nearest one, counted. The Italian sixth is counted as changed, the Neapolitan is a major chord, the French sixth is a 7♭5, the German a seventh and the Tristan chord a half-diminished seventh. A chord lasts until the next one, or until a `kind` of "none". Chord symbols with no root (a Roman numeral or function), and pedal notes, are left out and counted. Two parts with a chord at the same time: the first part's.
- **Lyrics:** `lyric` with `syllabic` (begin and middle carry on into the next syllable; single and end finish a word), `text` (two joined by an `elision` show as "my‿own"), `extend` with no text (the syllable before keeps being sung), `end-line` and `end-paragraph`. The part with the most words sings; its track gets the lyrics row. On the second time through a repeat, verse 2 is sung when the note has one, and so on; otherwise verse 1 (or an unnumbered lyric). Lyrics of other verses and other parts are counted as left out.
- **Repeats:** `repeat` forward and backward (with `times`, at most 16) and numbered `ending`s are written out, so the clip plays the music in the order it's heard. One `sound dacapo` or `sound dalsegno` (to the matching `segno`) is followed, then `fine` and `tocoda` (to the matching `coda`) are honored. After the jump, repeats play once and only the last ending of each set plays, as is usual. A second jump isn't followed, and is counted.
- **Not read:** how the score looks (stems, beams, slurs, layout, fonts and the like), articulations, ornaments, `play` and `listen`, swing, figured bass and words with no `sound` (such as "D.C. al Fine" written only as text).

### Limits and bad files

- The XML is read with XmlLite, the reader the DAWproject import uses, with DTDs refused, so nothing in a file can be expanded or fetched from the internet. Most MusicXML files start with a DOCTYPE line naming MusicXML's DTD, which would make that reader refuse the whole file. So the DOCTYPE (with any internal subset) is blanked out with spaces before the file is read, and never read itself. That works in UTF-8 and UTF-16. An entity a file defines in its own DOCTYPE is then undefined, so a file that uses one is refused as damaged rather than expanded. Windows.Data.Xml.Dom can refuse DTDs too (`XmlLoadSettings.ProhibitDtd`), but it builds the whole document without the node, text and depth limits below, so the app uses the same reader as the DAWproject import.
- 64 MB for a file, and for the score inside a compressed one (1 MB for its `container.xml`, 4,096 files in the zip). 64 levels deep, 2,000,000 elements, 16 million characters of text. 256 parts, 20,000 measures a part, 100,000 measures once repeats are written out, 1,000,000 notes, and no further than a sequence can reach. Past the parts, notes and measures, the rest is left out and counted.
- Compressed files: the first score `META-INF/container.xml` names (a PDF listed before it is skipped). With no container, the only `.musicxml` or `.xml` file outside `META-INF`.
- A note whose duration isn't a number above 0, whose octave is past 9 or whose step isn't A to G doesn't play, and the rest of the file still does. Divisions of 0 or less are ignored. A file that isn't XML, or a zip that isn't a score, says so on the status line and changes nothing.

### Not done yet

- Not seen on screen: the menu item, the picker filter, dropping a file and the dialog were checked only by the unit tests and the builds. No real-world score from a notation app was tried.
- Export to MusicXML (Pete: "export is out for now").
- Key and chords row: keys only come from one part, so a score whose parts change key at different times keeps the first part's.

## 45. Update, December 1: the event list

Pete: "Include a floating tracker-like event list pane. Share this with the MIDI FIle Player as well, so it can have a pop-up floating window showing all MIDI events going through". Issue #1352 asked for an event list too, where an event's time, channel, key, velocity, duration, value and tempo can be changed. Pete left the docking windows library out, so the list is a window of its own.

### What the app does

- **File > Event list** (Ctrl+E) opens the event list beside the sequence. It belongs to the main window: it stays above it, isn't on the taskbar on its own, keeps its size and place, and closes with the app. Opening it again brings it forward.
- **Show events of:** Whole song (the default), or Selected tracks (a folder brings its tracks). The choice is kept.
- Columns: Time, Track, Group, Channel, Type, Details and Length. Time shows bar:beat:tick, or minutes and seconds (the toggle beside Find). Details are the words MIDI Monitor uses for a message. Numbers are in a fixed-width font.
- **Filters:** a track, a channel, the **Types** list (notes, controllers, program changes, pitch bend, pressure, system exclusive, "tempo, meter, key and text", and other messages), and **Find** (Ctrl+F), which matches the type, the details and the track name. The types picked, Follow and the time format are kept.
- **Follow** marks the row playback has reached and keeps it a third of the way down, ten times a second. Scrolling by hand (wheel, scroll bar, touch, or the arrow and page keys) pauses it; turning it back on, Enter on a row, or playback jumping picks it up again.
- **Enter** or a double-click on a row moves the playhead to it. Picking a note whose clip is open in the piano roll picks it there too.
- What's listed: each note of a notes clip with its length, once for each pass of a looping clip and cut where the pass or the placement ends, as playback cuts it; the clip's other messages; start-up messages at tick 0; automation points of track and clip lanes; and, for the whole song, tempo changes, meter changes, keys, chords and lyrics. Pattern and generator clips are listed as they play: the same render playback and export use (`RenderTrack`), with each note on and its note off made one row. Those rows say "generated".
- **Editing:** pick one row and change it in the boxes under the list, then press Enter or Apply. Notes: time, channel, note, velocity (1 to 127; the same number keeps the note's 16-bit velocity) and length in ticks. Controllers, program changes, pressure and pitch bend in a notes clip: time, channel, and their numbers and values (a MIDI 2.0 value is typed in MIDI 1.0 units and keeps its full resolution when it isn't changed). Tempo changes: the tempo. Time is typed as bar:beat:tick and has to stay inside the clip, since a note or message belongs to its clip. Each Apply is one undo step, "Edit event". F2 goes to the boxes, Esc puts them back.
- **Delete** removes the picked rows as one undo step, "Delete events". A note a looping clip plays many times is deleted once. Generated notes, start-up messages, automation points, meters, keys, chords, lyrics and the first tempo can't be deleted here, and the status line says so.
- Rows that can't be edited say where to change them instead (the clip's settings or Make notes, the track's sound, the lane, the rows at the top, the Lyrics editor).
- The list builds again 300 ms after the sequence or the selected tracks stop changing, and at once after an edit made from the list. An edit made from a list older than the sequence is refused, and the list catches up.
- Code: `SequenceEventList.h/.cpp` (rows, edits and deletes, no XAML), `MainWindowEventList.cpp` (the window's callbacks), and the shared window in `midi-app-shared\EventListWindow.h/.cpp` and `EventListRows.h/.cpp`; 8 tests in `EventListTests`.

### Windows MIDI Player

- The list button beside the title (Ctrl+E) opens the same window for the current file, read only. It lists the file as stored: each note on and its note off as one row with the note's length in the file's ticks, other messages, system exclusive (its length and first bytes), tempo, time and key signatures, and text events. The window says that speed and transpose aren't applied. It follows the engine's position while that file is the one loaded, and Enter jumps playback to a row. A file that isn't loaded yet is read again away from the window, the way About reads it. The playback engine isn't touched.

### Limits

- At most 1,000,000 rows; a longer list stops there and says so. A row's text is made only while it's on screen, and Find runs away from the window.
- Notes clips that follow the key are listed as written, not as moved into the song's key. Channels are the clips' own; a track's destination can change them.

### Not done yet

- Not seen on screen: the window, its layout, Follow, the edit boxes and the Player's button were checked only by the unit tests and the builds.
- Editing happens in boxes under the list, not by typing into a cell.
- Undo and redo work from the main window, not from the event list window.

## 46. Update, December 1: parts the generator panels share

Pete approved comps 10 to 12 (Strum, the parts every generator shares, Block chords and Arpeggiator): "I approve these designs. Please implement." His first ask: "The "Chords from" section should be presented the same way on the same part of the generator screen. Any note entry should work the same way." This round builds the shared parts of comp 11. Redoing the Strum, Block chords and Arpeggiator panels around them comes next.

### The note field (comp 11, part B)

- One control for every note number: Euclidean ring notes, the Strum's mute and open keys, a pattern lane's note (the lane menu's **Change note…** opens it in a flyout), a melodic step's note, a Life drum row (right-click a row, **Choose the drum…**; the menu keeps **Remove drum**), a generator's lowest and highest note under the range keyboard, the metronome's note, and the note tools' **Mirror** note. Each change is one undo step, as before. The saved settings didn't change.
- It shows the name and the number: "E2 52". On a drum channel (channel 10), in a drum pattern's lanes and in Life drums it shows the General MIDI drum name: "Side stick 37". Names follow **Note names** in Settings (sharps or flats), and middle C is C3, as everywhere in the app.
- Typing: a number, a name in any case ("C#3", "Db3", "c#3"), what the field shows, or on a drum field the start of a drum's name or of one of its words ("side", "snare"). Up and Down move a semitone, Page Up and Page Down an octave. Enter keeps what's typed; Esc puts it back.
- The keyboard button opens two octaves to click, with arrows for the octave. On a drum field it opens the drum list instead: a Find box and every General MIDI drum, grouped as kicks and snares, hi-hats, toms, cymbals and percussion. Shift+click plays the note on the track's destination first, without choosing it. From the keyboard: arrows move, Enter chooses, Space plays.
- **Listen** waits for the next key played on the track's source (its group and channels), or on any input when the track has none. It shows "Play a key…", gives up after 10 seconds or on Esc, and a screen reader hears when it starts, what it heard, and when it stopped. The key still plays and records as usual.
- Code: `NoteFieldText.h/.cpp` (the text, reading it back, the drum search, the note-on Listen waits for, and where the picker's keys are; no XAML), `NoteField.h` and `MainWindowNoteField.cpp` (`MakeNoteField`, the pickers, Listen). Tests: `NoteFieldTests`.

### Chords from (comp 11, part A)

- One card, at the top of the first column, in the Arpeggiator, Strum and Block chords: "Chords from" (the Arpeggiator says "Notes from"), then three tiles in this order: **Chords row**, **Another track**, **Keys you hold**. A choice the generator can't make is dimmed with a tooltip, never hidden: Block chords dims Keys you hold. The tiles are one radio group: Tab reaches the chosen one and the arrow keys move.
- Under the tiles, the chosen one's detail: the next five chords on the row where the clip first plays, as chips, with "and N more"; or the track to follow; or where the keys come from, with **Latch**. The Arpeggiator's Latch moved here from its right column.

### Areas, cards and Transpose (comp 11, part C)

- `MakeGeneratorAreas` lays a panel out in four areas: Source and What it plays (340 wide), The rhythm (820), and How it plays with Output in the rest. Below 1500 pixels wide the right column goes under the rhythm. `MakeGeneratorCard` draws the cards. The panels start using them in the next round.
- The Transpose card replaces the Transpose box in the Strum and Block chords: the title, what it does now ("+12 semitones, 1 octave up"), **Octave down**, **−**, **+** and **Octave up**, and a keyboard from C0 to C7 with the chord it plays lit under a bracket: the chord at the playhead while it plays, otherwise its first. Dragging the lit keys moves the transpose by semitones, as one undo step.
- Code: `GeneratorParts.h/.cpp` (which sources a generator offers, the chords ahead, the chord to light; tests in `GeneratorPartsTests`) and `MainWindowGeneratorParts.cpp`.

### Not done yet

- Not seen on screen: none of this was looked at running. The builds and the unit tests are all that checked it.
- The field shows "E2 52" in one color; the comp shows the number dimmer.
- The rest of each panel is as it was until the Strum, Block chords and Arpeggiator panels are redone.

## 47. Update, December 1: the Strum panel, redesigned

Pete approved comp 10: "I love the new Strum page. Please align height of boxes 3 and 6 so the layout looks more intentional. I approve these designs. Please implement." The Strum's settings are now seven cards in the generator areas of section 46. Every setting from the old panel is still there. The saved settings and the file format didn't change, and each change is one undo step.

### The cards

- **1, Chords from**: the card every chord generator shares (section 46).
- **2, Voiced for**: Guitar, Ukulele, Piano, Harp and Written as picture tiles (a radio group; the old help is the tooltip). At the right of the title: the chord at the playhead while the clip plays, otherwise its first, and for a guitar or ukulele its shape ("C, open shape" or "F, shape at fret 1"). A guitar or ukulele shows its neck: frets 0 to 12, the capo, the four shaded frets the shapes stay near, and the chord's shape (dots, open strings as rings, muted strings as ×). Drag the capo or the shaded frets; with the neck focused, Left and Right move the shaded frets and Up and Down move the capo. **Capo** and **Shapes near** lists under it do the same. Shapes near counts from the capo, as the voicing always did, and the list shows the fret from the nut. Piano, Harp and Written show the voiced chord on a keyboard instead.
- **3, Pattern**: **Start from** (the styles), **Each step**, how long the pattern is ("1 bar · 8 steps", in the meter where the clip starts), and **Edit as text**, which swaps the lane for the old letters box. The lane has a cell a step with beat numbers and "&" above, a picture of each stroke (soft ones fainter, muted ones in the mute color), a bar for how loud each stroke plays, and two dashed lines for the **Strokes** and **Soft** levels with handles on the axis to drag. The **Sounds** row shows how long each stroke rings: to the next stroke when strings ring, or the note length, with a handle at the end of the first bar to drag. A click goes Down, Up, Ring on. A **Paint** chip (every stroke; the four strings share one chip with a menu) paints its stroke over every cell clicked or dragged across, as one undo step; click the chip again to go back to clicking through. Right-click a cell for every stroke, **Add a step here** and **Remove this step**. Keys: arrows, Home and End move; D U d u x R T B P G g 1 to 4 and - type a stroke and move on; Delete lets a step ring; Enter or Space clicks it; Insert adds a step and Backspace removes one; Page Up and Page Down set the Strokes level, with Shift the Soft level; the menu key opens the menu. Under the lane: **Let strings ring**, and the note length when they don't.
- **4, Rasgueado and tremolo**, only when the pattern has R or T: **Strokes in a step** (−, the count, +) and **R speeds** (the five shapes, one strip).
- **5, Muted strokes**, only when the pattern has x: **Play them** (Short and quiet, Key switch), and the **Mute key** and **Open key** note fields (off for Short).
- **6, The strum**: **Milliseconds** or **Ticks**, the shape chips, and the curve. The curve shows the time along the bottom, the strings by name, the green beat line where **On the beat** puts the first, middle or last note, dot sizes for **Louder first strings** (the slider at the right), the bend diamond, and faint extra strums for a **Loose hand**. **Bass on the beat** pins the lowest dot to the beat, puts the rest after it, and dims On the beat (section 50). Drag the end dot (or anywhere) for the strum time and the diamond for the bend; with the curve focused, Left and Right change the time (Shift by ten, up to 500 ms or 960 ticks) and Up and Down the bend. Under it: On the beat, Bass on the beat and Loose hand.
- **7, Transpose**: the card from section 46.

The pattern card and the strum card share a top and a bottom while they're side by side. Below about 1500 pixels the strum card goes under the pattern, as section 46 says, and each card keeps its own height.

### Code

- `StrumLane.h/.cpp` (no XAML): stroke pictures and loudness, the click cycle, typed letters, painting, adding and removing steps, the level mapping, the Sounds row, hit testing, the neck's capo and shaded frets and the shape a voicing makes, and the curve's dots, span and handles. Tests: `StrumLaneTests`.
- `MainWindowStrum.cpp` lays out the panel and cards 4 and 5; `MainWindowStrumNeck.cpp`, `MainWindowStrumLane.cpp` and `MainWindowStrumCurve.cpp` build cards 2, 3 and 6. `MakeSegmented` and the `SegmentStyle` in MainWindow.xaml draw the segmented choices. `OpenStringNote` in SequenceStrum.h gives the tunings the neck needs.
- A drawing that takes letters, arrows and Page keys of its own is tagged so the window's one-key shortcuts (R, Delete, Space, Home, End, Page Up, Page Down) leave those keys to it. Ctrl shortcuts still work there.

### Differences from the comp, and what wasn't checked

- Not seen on screen: nothing here was looked at running. The builds and the unit tests are all that checked it.
- **Start from** is a label and a list; the comp shows "Start from: Folk" inside the list.
- Segmented choices use the chip's selected color rather than a solid accent fill.
- The neck shows 12 frets so the shaded frets fit above a high capo; the comp shows 9.
- R speeds has all five shapes on a line under its label; the comp shows three beside it.
- The Paint chips have Glissando up and Glissando down; the comp shows one Glissando chip.

## 48. Update, December 1: Block chords and the Arpeggiator, redesigned

Pete approved comp 12: "I approve these designs. Please implement." Both panels now use the four generator areas of section 46, like the Strum (section 47). Every setting from the old panels is still there, and each change is one undo step.

### Block chords

- **Chords from**: the shared card. Keys you hold is dimmed.
- **What to play**: ten picture tiles in two rows of five: Full chord, Root, Highest, Lowest, Random, Power, Bass note, Third, No root and In turn. Each is a small ladder of root, third, fifth and top from the bottom, with the notes it plays lit (Lowest is marked "low", Random "?", Bass note "/B"); In turn is a rising line of dots. The old help is in each tile's tooltip. **Voicing** has four more tiles: As written, Close, Open and Drop 2.
- **Plays**: one tall card. The rhythm is one strip (As each chord starts, Every beat, Every bar, Every step, A pattern), with **Each step** at the right. Under it is the lane the Strum uses, in its hits mode: a filled square for a hit, a fainter one for a soft hit, and nothing for nothing new, with **Hits** and **Soft** levels to drag and the **Sounds** row. With A pattern the lane is the pattern: a click goes Hit, Soft hit, Nothing new; the **Paint** chips (Hit, Soft hit, Nothing new) paint across steps; right-click has each choice and adding or removing a step; X or H, x or S, and - or . type a step. **Edit as text** swaps the lane for the letters box. With any other rhythm the lane shows the hits that rhythm plays on the steps, worked out from one pass without Humanize, and only the level handles and the Sounds row change. Under the lane: **Each hit sounds** (percent of a step, a beat, a bar or the chord, for the rhythm), **Hold until the next chord**, and **New chords** (play each new chord as it starts, even between hits).
- **What one pass plays**: the old preview, drawn larger, with a line each beat, a stronger one each bar, and the chord names along the top. While it's beside the Plays card, its card grows so it and the Transpose card end where the Plays card ends.
- **Transpose**: the shared card.

The old Velocity and Soft hits boxes are the lane's two levels now (Page Up and Page Down, with Shift for the soft level). The step list no longer goes dim for the rhythms that don't play on steps, because the lane is laid out on the steps.

### The Arpeggiator

- **Rate** is the header's step list, next to Length, labeled Rate for an arpeggiator. The panel's own Rate list is gone.
- **Notes from**: the shared card, with Latch.
- **Octaves**: a 1 to 4 strip, and a keyboard with the notes it plays over its octaves lit under a bracket. At the right of the title: the notes and where they come from ("C E G held, 2 octaves").
- **What it plays**: a roll of one pass, a note a step, from the keys held on the track's source now; with none held, from the chord at the playhead (the Key and chords row, or the other track for Another track); with neither, from a C major chord, and the title says it's an example. It follows the keys and the playhead as they change. Drag the end of a note, or use **Each note sounds**, for how long every note sounds.
- **Order**: Up, Down, Up/Down, As held and Random as five pictures of their shapes.
- **Transpose**: the shared card. The comp showed it as "Suggested"; it's built now. Transpose moves every note an arpeggiator plays, after the order and the octaves, whatever the notes come from, held keys included. A note pushed past 0 or 127 comes back by octaves, as it does for the Strum and Block chords. It's saved as `transpose` on the arpeggiator's generator, only when it isn't 0, as the Strum and Block chords already save it, so older files read the same.

### Code

- The Strum's lane moved to `MainWindowStrokeLane.cpp` (`MakeStrokeLane`, `MakeLanePaint`); the Strum's pattern card and Block chords' Plays card (`MainWindowBlockChordsPlays.cpp`) both use it. Its hits mode, `HitsFromStarts` and `HitSounds` are in `StrumLane.h/.cpp`, tested in `StrumLaneTests`.
- `MainWindowGeneratorPictures.cpp`: picture tiles (`MakePictureTiles`, a radio group in rows: Left and Right move, Up and Down move a row), ladders, contours and the pass roll.
- `MainWindowArpeggiatorCards.cpp`: the Arpeggiator's cards. `ArpeggiatorPreview` and `PickArpeggiatorStep` in SequenceArpeggiator.h give the preview the same notes playback gives. `PlaybackEngine::KeysHeld` reads the keys held. Tests: `ArpeggiatorTests::TransposeMovesEveryNoteItPlays`.

### Differences from the comp, and what wasn't checked

- Not seen on screen: nothing here was looked at running. The builds and the unit tests are all that checked it.
- The lane shows at most 64 steps; a long clip with short steps shows its first 64 when the rhythm isn't a pattern.
- The Order tiles have tooltips with what each order does; the comp has none.
- The Arpeggiator's Transpose card has the shared card's semitone buttons as well as Octave down and Octave up.

## 49. Update, December 1: when there are no chords, and the arpeggiator's passes

From Pete's review of section 48: "the Plays control in the middle here doesn't seem to do anything unless it is in Pattern mode", and "When "changes" is active for the random arpeggiator, I would expect "What it plays from the chord at the playhead" to change on each iteration so it always shows the pattern being played."

- **Block chords with no chords to play.** When the Key and chords row has no chord where the clip plays, or the chosen track plays nothing there, the Plays card shows the same message as the preview ("Nothing to play here yet...") in place of the lane for every rhythm but A pattern. A pattern keeps its lane, with a short line above it that it won't sound until there are chords. The Paint chips and the line about the Sounds row only show with the lane, and "Each hit sounds" then says just "% of a beat" (or a bar, a step, the chord).
- **The read-only lane.** Clicking a hit in a rhythm other than A pattern no longer moves the orange box. A small tip says "Choose A pattern to change single hits." The box shows only while the keyboard is in the lane; arrows, the level handles, Page Up and Page Down, and the Sounds row work as before.
- **The Strum** has the same line above its pattern when it has no chords to play. Its pattern, levels and Sounds row can still be changed.
- **The Arpeggiator's preview follows the pass.** With Changes each pass on, "What it plays" shows the pass that's playing, the same notes playback picks for Random, and changes as each pass starts. A chord that started in an earlier pass carries on through its order, as playback does, for every order. A line marks the playhead while it plays. When stopped it shows the pass picked in the panel, or the first.
- Code: `HasChordsToPlay` (SequenceBlockChords.h) answers whether a chord generator has anything to play in a pass; `ArpeggiatorPreview` takes the pass and where the chord's order starts (`ArpeggiatorOrderStep`); `DrawPassRoll` can draw a playhead.
- Not seen on screen. Checked by the builds and unit tests only.

## 50. Update, December 1: Bass on the beat leads the strum

From Pete's review: "is "on the beat" working as intended?" It wasn't. With **First note**, the bass and the next string both sounded on the beat. With **Middle** or **Last**, the rest of the strum moved early but the bass stayed, so strings played before the bass. And it only worked on down strokes.

- **The rule.** With **Bass on the beat** on, the lowest note plays exactly on the beat and every other note of the stroke comes after it, along the strum curve. Nothing sounds with the bass or before it. The strum time is the time from the bass to the last note, shaped by the curve and the bend. A down stroke goes up the strings after the bass. An up stroke plays the bass, then the rest from the top string down.
- **On the beat** doesn't apply while Bass on the beat is on. The panel dims it, with a tip that says why, and keeps its choice for when Bass on the beat is turned off.
- **Where it counts.** The Strum generator, the curve on its panel (the bass dot on the beat line, the rest after it, and the end dot at the strum time), and the piano roll's **Strum** note tool, including Up, By the beat and Random up strokes. The note tool's On the beat choice is kept but doesn't apply while Bass on the beat is checked.
- **Rasgueado and tremolo** flicks are ordinary strokes, so each one follows the rule, and tremolo's up strokes now do too. **Muted** strokes follow it as they did before. A **glissando**, a **thumb**, a **pinch** or a **finger** isn't a strum, so it plays as before. A stroke with no strum time plays all its notes together.
- When a curve bunches the first notes so tightly that one would land on the bass, it moves one tick after it. A loose hand can move the bass a little, and the rest stay after it.
- Code: `StrumLandsInUse` (SequenceStrum.h) gives the On the beat choice in use. `StrumCurveDots` and `StrumTimeDot` (StrumLane.h) follow the same rule as playback (SequenceStrum.cpp) and the note tool (NoteTools.cpp `Strum`).
- Not seen on screen. Checked by the builds and unit tests only.

## 51. Update, December 2: clip editor tools, song bars in the roll, and Playback Offset

From Pete's list of December 2.

- **Select, Draw and Erase.** The piano roll's Draw toggle is now a group of three joined buttons, like Same | Changes in the generator header: Select (the arrow, V), Draw (the pencil, B) and Erase (the eraser, E). One is always on, and Draw is on to start with. In Draw, a drag on a note still moves it. In Erase, a click on a note removes it, and a drag removes each note it passes over, as one undo step. Turning Strum off goes back to Draw.
- **The pattern editor gets the same group.** A click used to turn a step on or off, so clicking a step to look at its settings turned it off. Now Draw only turns steps on (a step that's on is only selected, and a drag up or down still sets its velocity), Erase only turns them off (and takes an accent or a slide off without turning the step off), and Select only picks. Right-click, Shift+click levels, the accent row, nudges and the keyboard work as before.
- **Song bars in the roll.** The ruler, the grid, the velocity lane and the clip's lanes used to read the song's meter at the clip's own ticks, so a clip placed after a meter change kept the meter of the song's start. They now read it where the clip plays (the selected placement, or the clip's first), and the ruler counts the song's bars, with each beat labeled (5.2, 5.3) when there's room. Beats follow the meter's beat, so 12/8 has 12 of them. The note inspector's Start uses the same song position. A clip that's only in the launcher counts from 1, as before.
- **Names.** Every key on the left is named when the rows are at least 10 pixels tall (otherwise only the Cs, as before), and a note wide enough for its name shows it, in dark or light ink, whichever reads on the note.
- **Note menu.** Reverse moved from Pitch to Timing. Mirror, which turns notes upside down, stays under Pitch and is now called Invert. 1/64 joined the Quantize tool's grids. The Humanize panels (note tool, pattern and generator) and the other boxes that showed the large Compact spin pop-up now show it only for touch and pen, like the rest of the app (`midiapp::UseTouchSpinButtons`).
- **Playback Offset.** A track setting in Track setup, under Play to: -250 to +250 ms, saved as `playbackOffsetMs` on the track (left out when 0). Positive plays later, negative sooner. The engine takes it off the device's own lead (`PlaybackEngine::TrackLeadMicroseconds`), so a negative offset makes the track's messages go out earlier, and playback starts late enough for it. No API change: the app already sends with timestamps. Recording, echo, export and the metronome aren't moved.
- Code: `PianoRoll::SetSongStart`, `MainWindow::EditorPlacement` (MainWindowGhostNotes.cpp), `RollTool::Erase`, `PatternTool` (PatternEditor.h), MainWindowPatternTools.cpp, MainWindowPlaybackOffset.cpp.
- Not seen on screen. Checked by the builds and unit tests only.

## 52. Update, December 2: chip speeds, octave bounce, and 303-style slides

From Pete's list of December 2: 8-bit game music sounds from the chord generators, and melodic patterns that slide like a 303.

- **Chip speeds.** The Arpeggiator's Rate list (the generator header's step combo) starts with Chip 1/256, Chip 1/128 and Chip 1/64 (15, 30 and 60 ticks, `ArpeggiatorChipRates` in SequenceArpeggiator.h). Picking one also sets the note length to 100%, so the notes run together and blur into one sound, the way 8-bit game music played chords on one voice. An arpeggiator can run up to 4096 steps a pass; other generators stay at 256.
- **Octave bounce.** A check box on the Transpose card of Block chords and the Arpeggiator (`GeneratorSettings::OctaveBounce`, file key `octaveBounce`, left out when off). Every other hit (Block chords, counted from each new chord so a chord starts low) or step (Arpeggiator) plays an octave higher, for the bouncing bass of 8-bit game music. A classic octave bass: Block chords, Just the root, Every step, 1/8 steps, Octave bounce on.
- **Slide styles.** A melodic pattern's `PatternSettings` gets `SlideStyle` (Overlap, Portamento, PerNoteBend), `SlideMs` (10 to 500, default 60) and `SlideBendRange` (1 to 96 semitones, default 12). A note is slid into when the global step before it, in the same lane, has Slide on and plays, so the last step slides into the next pass's first. Overlap is the old behavior: the sliding note lasts a step and a quarter. Portamento keeps the overlap and sends Portamento On/Off (CC 65) before every melodic note on, 127 for a note slid into and 0 otherwise, so playback is right from any start or loop point; a note slid into gets Portamento Time (CC 5) first, a straight line from 0 to 500 ms onto 0 to 127, since synths read CC 5 their own way. PerNoteBend drops the overlap (the sliding note lasts exactly a step) and gives the note slid into MIDI 2.0 Per-Note Pitch Bend on its own number, the same shape and step size as the note tools' Glide: bent to the note before's pitch at the note's own tick, ordered before the note on, then eased back to center over the slide time (converted with the song's tempo where the note plays, and kept inside the note and the pass). A jump wider than the bend range isn't slid, and the range RPN isn't sent (see the erratum note in NoteExpression.h). Drum patterns ignore all of it.
- **Order at one tick.** The render sorts by tick, then note offs, other messages and note ons (`RenderedKind`), and the engine sends in that order, so the controllers and the first bend reach the synth before the note. The slide messages move with their note when Humanize moves it.
- **Where they go.** Playback renders them (`RenderPass`). Make notes puts them in the new clip's events, so the notes clip plays the same. Standard MIDI File and MIDI clip file export render through the same path; per-note pitch bend has no MIDI 1.0 form, so a Standard MIDI File doesn't get it. DAWproject export uses Make notes, so the controllers come through as automation and the per-note bends as each note's `transpose`, at the pattern's own bend range (section 61).
- **The Slide button.** In a melodic pattern's header, after Dynamics and built the same way: a pop-up with the three styles as radio buttons, each with a line saying what it does, Slide time (ms) for Portamento and per-note bend, and Bend range (semitones) for per-note bend. Each change is one undo step. The button's label shows the style (Slide: overlap, portamento or bend). Picking a template or New acid line with Replace keeps the slide settings, like Humanize, timing and dynamics.
- **New acid line.** Right under the key picker in a melodic pattern's Templates menu. `MakeAcidLine` makes 16 sixteenths from the acid templates' root octave, in the natural minor scale plus the octave above the root: step 0 is always the root, about 70% of steps play, about a quarter of those are accented, about a fifth slide (never the last step) and about a fifth go up an octave. It's seeded (`GeneratorRoll`), and each click mixes a window counter with the clip's seed. It goes through the same replace, add on top or cancel question as a template (`MainWindow::UseMadePattern`, shared with `UsePatternTemplate`).
- **File format.** New pattern keys, written only for a melodic pattern and only when not the default: `slideStyle` (`overlap`, `portamento`, `perNoteBend`), `slideMs`, `slideBendRange`. Older files load unchanged.
- Code: SequencePatternSlide.h/.cpp (`AddSlideEvents`, `SlideClock`, `SlidingNoteLength`), the optional event callback on `ForEachPatternNote` (SequencePattern.h), MainWindowPatternSlide.cpp, `MakeAcidLine` (PatternTemplates.h), MainWindowPatternTemplates.cpp, tests in PatternSlideTests.cpp.
- **The pattern toolbar row.** On screen (December 2, a 1920 pixel window at 125% scaling) a pattern's header ran out of room: Dynamics, Velocity bars and Slide were hidden and Humanize was cut off. A pattern now has a toolbar row under its header, as a notes clip has the note tools: Select, Draw and Erase, then Humanize, Timing, Dynamics, Velocity bars and Slide (PatternToolbar in MainWindow.xaml). Steps, Each step, Swing and the rest stay in the header.
- **Generator panels at 125%.** The right column (Order, Transpose) was squeezed under 300 pixels and cut off. It now goes under the middle column whenever it would get less than 400 (MinimumRightColumnWidth in MainWindowGeneratorParts.cpp).
- Seen on screen through a UI Automation probe with captures (December 2): the roll's tools, song bars and beat labels, key and note names, the Invert and Quantize panels, the drum Select/Draw/Erase clicks, the Slide pop-up, New acid line, the chip speeds and octave bounce. Not seen: the Playback Offset box (the probe's double-click missed the track header) and what the slides sound like on a synth.

## 53. Update, December 4: a Delay knob and Playback Offset in the mixer, and a resize pointer on chord ends

From issue #1381, part of the #1374 list.

- **Delay knob.** A fourth small knob on each mixer strip, after Expression, Reverb and Chorus: Delay, controller 94, standard value 0 (`mixer::Delay` in MixerSlots.h). General MIDI leaves controller 94 unnamed, but many GS and XG synths use it as the delay send, so its tooltip says that rather than the plain "name (controller n)". It works exactly like reverb and chorus: a move sends the controller, sets the track's start-up value or its lane's point at the playhead, and is recorded with W. Nothing new in the file. Start-up lists, automation lanes and the Sound panel now call controller 94 Delay.
- **Strip width.** Four 24 pixel knobs didn't fit the old 92 pixel strip, so strips are 112 pixels wide, and the knob row's side padding went from 7 to 4 pixels (25.5 pixels a knob). The fader, scale and meter keep their places relative to the groove.
- **Playback Offset on the strip.** A small Offset box (ms) above M, S and W, from -250 to 250. It's the same `Track::PlaybackOffsetMs` that Track setup edits, through the same code (`MainWindow::SetPlaybackOffset`, one undo step, Undo Playback Offset), and a cleared box goes back to the track's value. Every document change refreshes the strips (`RefreshMixer` calls `ShowMixerOffset`) and the inspector, so the two boxes stay in step. The rounding and range are `TypedPlaybackOffset` in SequenceModel.h.
- **Resize pointer on chords.** Pointing at a chord's right end on the Key and chords row shows the two-way arrow (SizeWestEast), as a clip's end does. It uses the same hit test as a press (`IsOverChordEnd` calls `HitTestHarmony`), and shows the arrow only when a press would resize: not with Shift or Ctrl held, which pick chords instead. Key changes and meter changes can only be moved, and the lyrics row has nothing to drag, so they keep the normal arrow. Moving a clip in the arrange view doesn't change the pointer either, so moving a chord, key or meter doesn't.
- Code: MixerSlots.h, MainWindowMixerStrip.cpp, MainWindowMixerOffset.cpp, MainWindowPlaybackOffset.cpp, `IsOverChordEnd` in MainWindowHarmony.cpp and its call in `OnLaneMoved` (MainWindowArrange.cpp), test TypedPlaybackOffsetIsWholeAndInRange.
- Not seen on screen. Checked by the builds and unit tests only.

## 54. Update, December 4: the program name on the track header, and Custom note names

From issue #1380, part of the #1374 list.

- **Program name on the header.** Most of this came with the November 30 work: the header's second line already showed the start-up sound after the device (`HeaderDestinationText`, from `SoundDisplayName`). Now the join is a resource string (HeaderSoundFormat, "{0} · {1}"), so it reads "General MIDI Synth · Ch 1 · 1 Acoustic Grand Piano". The line trims with an ellipsis. Its tooltip is now `DestinationToolTip`, so it also says when the device is turned off. A track with no sound, or an armed track, shows what it did before. Any change to the sound or destination is a document change, and `DocumentChanged` rebuilds the headers and the mixer, so the line keeps up.
- **Mixer strip.** At 112 pixels the strip's 10-point line has no room for a sound name next to the device, so the line stays as it was. `DestinationToolTip` now starts with the same text as the header, so the strip's tooltip names the sound.
- **Custom note names.** A fourth choice, `NoteSpelling::Custom` (3), after Follow the key, Sharps and Flats. Five boxes under it pick sharp or flat for C♯/D♭, D♯/E♭, F♯/G♭, G♯/A♭ and A♯/B♭, and a Common button sets C♯, E♭, F♯, A♭ and B♭. The choice is a five-bit mask, one bit for each black key, set means flat (`CurrentCustomBlackKeys`, `CustomUsesFlat`, `CommonBlackKeys` = 0x1A in NoteSpelling.h). AppSettings keeps it in a new registry value, NoteNamesCustomFlats. When that value isn't there, it reads as Common, so the first time someone picks Custom they get Common. Older settings load unchanged. A saved NoteNames of 3 used to read as Follow the key and now reads as Custom; nothing older wrote 3.
- **What Custom changes.** Note names (`SpellPitchClass` and `PlainNoteName`, so the roll, the pattern editor, note fields and other labels) and chord names (`ChordName` goes through `SpellPitchClass`). Custom wins over the key for those, the same way Sharps and Flats do.
- **Key names follow the key under Custom.** `SpellKeyRoot` treats Custom like Follow the key, so D♭ major is still "D♭ major" and C♯ minor is still "C♯ minor", though Common would say C♯ for the first. A key's name has to match its key signature, and with Custom the person picked names for single notes, not for keys. Sharps and Flats still change key names, as before. The Key and chords part of the file still follows the key, whatever the choice.
- Changing a black key or pressing Common refreshes the same things the setting always did (`MainWindow::RefreshNoteNames`: the renderer's caches, the arrange view, the editor and the note inspector).
- Code: NoteSpelling.h/.cpp, AppSettings.h/.cpp, MainWindowNoteNames.cpp, MainWindowSound.cpp, MainWindowDevices.cpp, Resources.resw; tests CustomSpellsEachBlackKeyAsChosen and CustomNamesChordsButKeysFollowTheKey, and UnknownSavedChoiceFollowsTheKey now expects 3 to be Custom.
- Not seen on screen. Checked by the builds and unit tests only.

## 55. Update, December 4: drag the playhead, type a position, and stop at the end of the song

From issue #1376, part of the #1374 list.

- **Playhead handle.** A small pointed handle (`PlayheadHandle`, 9 by 11 pixels) sits at the top of the ruler on the playhead line and moves with it (`MovePlayheadLine`). The grab area is 6 pixels either side of the line, the whole height of the ruler, except where the loop's band at the bottom of the ruler has a loop end or middle there: the loop keeps those (`HitTestPlayheadHandle` asks `HitTestLoop` first). Pointing at it shows the two-way arrow (SizeWestEast). A press there starts a playhead drag instead of a loop; a press anywhere else still draws or moves the loop, and a click still moves the playhead.
- **Dragging.** The playhead snaps to the Snap grid, or follows the pointer with Alt held, the same no-snap key as dragging clips (`DragSnapGrid`). Stopped, every move calls `SetPosition`, so the engine is located as it goes. Playing, the drag moves only the line and the displays, and `OnFrame` stops taking the engine's position while `m_playheadDragging` is set. Letting go, or losing the pointer, calls `SetPosition` once, which restarts playback there; the engine's start sends all notes off to what was sounding first (`StartLocked` calls `SendSilence`). Restarting on every move would resend the start-up messages and the chase each time, so the jump waits for the release.
- **Ctrl+Left and Ctrl+Right** on the timeline step the playhead by the Snap grid (`StepPlayhead`, pure `StepTick` in TransportSteps.h). Plain Left and Right already pick clips there, and a later sub-issue (#1375) uses the arrows and Alt+arrows for clips, so the playhead takes Ctrl. With Snap off, a step is one beat of the meter, counted from where that meter starts so it keeps to its bars after an odd-length bar, and it stops at the next meter change. The timeline's own scroll bar keeps Ctrl+Left and Ctrl+Right for zoom while it has focus, and the piano roll keeps the arrows for moving notes. Each step is read out on the status line.
- **Go to position.** The position display is now a button (`PositionEditButton`), like the tempo display. It, or Ctrl+G (nothing used it), opens a flyout with a text box holding the current position. `ParsePosition` in TransportSteps.h reads bar.beat.tick, bar.beat or a bar, with dots or colons, counted from 1 like `PositionLabel` writes them. Beats and ticks are checked against the meter at that bar, so 3.4 in a 3/4 bar or a tick of 960 in a quarter-note beat is rejected. Bars stop at 100,000 and parts at 6 digits; the box takes 32 characters. A bad position shows a message in the flyout and on the status line and leaves the playhead; a good one closes the flyout and calls `GoToTick`, which scrolls the timeline when the playhead would be out of view.
- **Stop at the end of the song.** A new check box in Clock and sync, under End of the song (`AppSettings::StopAtSongEnd`, registry value StopAtSongEnd, default off, so nothing changes for anyone who doesn't turn it on). `StopAtSongEndIfDue` runs from `OnFrame`: when the position crosses `SequenceEndTick` (where the last clip stops, the same end End goes to) between two frames, it calls `Stop` and parks the playhead at the end. It doesn't stop when playback started at or past the end, when the loop is on and playback is inside it (it goes round instead), while recording, while a launcher clip plays, or while following another device's clock. The stop happens on the display frame after the end, so up to one frame late; the song has nothing left to play by then.
- Code: TransportSteps.h/.cpp, MainWindowPlayheadPosition.cpp (new), the ruler handlers in MainWindowArrange.cpp, `OnFrame` and the Ctrl+G accelerator in MainWindow.xaml.cpp, `OnTimelineKeyDown` in MainWindowKeyboard.cpp, MainWindowClock.cpp, AppSettings.h/.cpp, MainWindow.xaml, Resources.resw; tests GridStepsMoveThePlayhead and TypedPositionsFollowTheMeter.
- The piano roll's ruler has no click-to-locate (a drag there scrolls), so it gets no playhead handle.
- Not seen on screen. Checked by the builds and unit tests only.

## 56. Update, December 4: left-edge note resize, selecting around the playhead, and changing selected notes

From issue #1378, part of the #1374 list.

- **Left-edge resize.** A note now has a grab zone at each end (`NoteEdgeAt` in RollView.h). Each zone is up to 6 pixels inside the note but never more than a third of it, so on a short note the two never meet and the middle third still moves the note. A note narrower than 10 pixels has no zones, as before. The pointer shows the two-way arrow (SizeWestEast) over either end. A drag on the left end is the new `Gesture::ResizeStart`: the grabbed note's start goes to the nearest Snap grid line under the pointer (any tick with Snap off), and every selected note's start moves by the same amount while its end stays put (`MoveNoteStart` in NoteTools.h). A note never goes before the clip's start or below the right end's minimum length (10 ticks or a quarter of the grid, `ResizeMinimum`). A note already shorter than that can get longer from the left but not shorter. The pointer has to move 3 pixels first, so a click on the edge of a note that's off the grid changes nothing. Alt doesn't turn the grid off here: in the roll Alt only bypasses Scale snap, and the right end has no grid bypass either. One undo step, "Change note start" (UndoNoteStart, passed in through `RollStrings::ResizeStart`). A moved start clears the note's strum offset, as every other start change does. A selected note now shows a small bar at its left end too, when it's at least 12 pixels wide.
- **The right end** keeps its behavior, except that on notes from 10 to 18 pixels wide its zone is now a third of the note instead of 6 pixels, to leave room for the left zone and the middle.
- **Notes before and after the playhead** (Select menu). A note counts by its start: start before the playhead is before, start at or after it is after. A note that's still sounding at the playhead counts as before. They look at the whole clip and replace the selection (`SelectKind::StartsBefore` and `StartsFrom`, `SelectSettings::Tick`), the way Same notes and Everything else look at the whole clip. Menu items can't see Ctrl or Shift, so there's no add-to-selection form. The playhead is the roll's own when it's inside a placement or a launched clip, otherwise the song position measured from where the clip sits on the timeline (`RollPlayheadTick`). The items are off for a clip that's only in the launcher and isn't playing.
- **By pitch range** (Select menu) opens a dialog with From note and To note boxes, 0 to 127, each with its note name beside it (`NoteLabel`, so it follows the note-name choice). It picks from the selection when there is one, the whole clip otherwise, the same as **By velocity**, which already existed and stays as it was (a percent range in the note tools panel). `SelectKind::PitchRange` reuses `SelectSettings::Low` and `High` as note numbers.
- **Change selected notes** (Select menu, needs a selection) opens a dialog with a row each for velocity, length, start and pitch: Keep, Set to, Add, Scale by % or Randomize ±, and an amount (`ChangeNotes` in NoteTools.h, `ChangeNotesSettings`). Velocity counts in MIDI 1.0 steps (1 to 127, 512 in 16 bits) so it reads like the velocity people know, but Add, Scale and Randomize work on the 16-bit value, so a MIDI 2.0 note keeps its fine detail; it stays from 512 (MIDI 1.0's 1) to 65535 like every other tool. Length and start count in ticks; length never goes under 1 tick, and Scale length shares `ScaledLength` with the Percent length tool. Set start moves the first note there and keeps the others' distances from it, and Scale start stretches the distances from the first note; starts stay from 0 to the clip's last tick. Pitch stays 0 to 127, and Scale pitch stretches the distances from the lowest note. Randomize uses the same `Wobble` and `std::mt19937` seed as Humanize, with four draws for every note whatever changes, so randomizing one value doesn't change what another got. The seed lives in the window's `m_changeNotes` and goes up by one after each change, like Humanize's Try again, so a second randomize gives a new result and the same settings and seed always give the same notes. The amount boxes get limits and a starting value for each choice (`RangeFor`), and the pitch row shows the note name for Set to. The dialog remembers its choices while the app runs. One undo step, "Change notes", through `ApplyNoteToolResult`, so the selection follows the changed notes.
- **Move to another track** (Select menu, next to Move to a new track) asks for a track (every track but this one, no folders) and moves the selected notes there at the same song time (`PlanNoteMove` in NoteTools.h). The song time comes from where the clip sits on its track (`EditorPlacement`: the selected placement of this clip, or its first), so the clip has to be on the timeline; otherwise the status line says so. The notes go into a notes clip the target track already plays there when one placement of it covers every note without looping and nothing else uses that clip (`CountClipUses` is 1), because adding notes to a shared clip would change it in its other places too. Otherwise they go into a new notes clip on that track, from the start of the bar of the first note to the end of the bar of the last, named like Move to a new track's clips ("(part)"), with the source clip's origin. Overlapping another placement on that track is allowed, as it is when dragging clips. Taking the notes out of the source clip changes every placement of that clip, the same as Move to a new track. One undo step for both tracks: the note change in the source clip, then the note change in the target clip or the new clip and the track change.
- Code: NoteTools.h/.cpp, RollView.h/.cpp, PianoRoll.h/.cpp, MainWindowNoteEdits.cpp (new), the Select menu in MainWindowNoteTools.cpp, `RollStrings` in MainWindow.xaml.cpp, Resources.resw; tests NoteEdgeZonesNeverMeet, SelectingAroundThePlayheadAndByPitch, MovingANoteStartKeepsItsEnd, ChangeNotesSetsAddsAndScalesInRange, ChangeNotesRandomizesTheSameWayEachTime and MovedNotesKeepTheirPlaceInTheSong.
- Nothing new in the file.
- Not seen on screen. Checked by the builds and unit tests only.

## 57. Update, December 4: a Preview tool to hear the notes under the pointer

From issue #1377, part of the #1374 list.

- **Preview in the clip editor.** A fourth tool, **Preview** (a speaker, or P), joins Select, Draw and Erase in the piano roll's group (`RollTool::Preview`). P was free: nothing else in the editor or the window's accelerators uses it. Pressing and dragging anywhere right of the keys, over the ruler, the notes, the velocity lane or the clip's lanes, plays every note of the clip sounding at the pointer's tick: a scrub across time, so the pointer's height doesn't matter. A note sounds from its start up to, not including, its end. A looping clip goes round past its length and its notes stop where it goes round; a clip that doesn't loop plays once (`NotesSoundingInClip`). Notes play as written, like the editor shows them. They go to the track's destination on its group, on the destination's channel, or on each note's own channel when the destination keeps them, at the note's velocity. At most 32 notes sound at once (`MaximumClipPreviewNotes`). Preview never edits: a right click opens the note tools menu but never takes a note out, and a left press on the clip's lanes previews instead of editing them. The pointer is a hand everywhere over the roll while Preview is on, so it doesn't look like a tool that edits.
- **Preview in the track view.** The track view has no tool group (the razor is a toggle of its own), so the gesture is **Ctrl+drag on the ruler**, with a hand pointer while Ctrl is held. Ctrl was free on the ruler; Alt wasn't, because Alt drags the playhead off the grid (section 55). It plays every track's notes sounding at the pointer's tick, each on its own destination, as playback places them: placements, looping, a placement longer or shorter than its clip, and Follow key moving notes into the song's key (`AsPlayed`). Muted tracks, tracks in muted folders and, when anything is soloed, tracks that aren't soloed or in a soloed folder are left out, the same rule as playback (`SongVoicesAt`). Tracks with no destination are skipped. Launcher clips aren't included. At most 64 notes sound at once (`MaximumSongPreviewNotes`). The drag doesn't move the playhead or the loop.
- **No hanging notes.** Both previews share one helper, `PreviewVoices` (PreviewVoices.h/.cpp, no XAML). A voice is an endpoint, group, channel and note number; velocity doesn't make a voice different. Each move works out the notes wanted, sends note offs for those that are gone first, then note ons for the new ones up to the cap; a note in both keeps sounding without being sent again (`DiffVoices`). A voice is added to the list before its note on is sent, so a failed send still gets its note off. `StopAll` sends a note off for every voice and empties the list, catching each send, and is noexcept. It runs on release, on losing pointer capture (both handlers check for a preview first, before anything else that could throw), when the tool changes, when the editor closes or opens another clip, and when the window shuts down, before the outputs close. If working out the notes throws, every preview note stops.
- **Playing while the sequence plays.** Clicking the piano keys plays whether the sequence is playing or not, and so does Hear steps, so Preview and Hear follow the same rule and play either way.
- **Play notes when selecting or moving them.** Nothing like this existed for the piano roll (Hear steps is the pattern editor's). A new setting, `AppSettings::HearRollNotes`, off by default, saved as `HearRollNotes`, with a **Hear** toggle on the roll's view strip after Follow. When it's on, pressing a note (to select, move or resize it) plays it, and dragging it to another pitch plays each new pitch once (`PianoRoll::HeldNote`, the pressed note as the drag shows it). Each note is short: its note off is sent at once with a timestamp 250 ms later, the way Hear steps does it, so there's nothing to stop later.
- Code: PreviewVoices.h/.cpp (new), MainWindowPreview.cpp (new), PianoRoll.h/.cpp, MainWindowEditor.cpp, MainWindowArrange.cpp (ruler), MainWindowNoteTools.cpp (`UseRollTool`), MainWindowRollView.cpp, AppSettings.h/.cpp, MainWindow.xaml, Resources.resw; tests ClipNotesSoundFromTheirStartUntilTheirEnd, LoopingClipsGoRoundAndCutNotesAtTheirEnd, PlacementsPlayTheirClipAtTheirPlace, TheSongLeavesOutWhatPlaybackLeavesOut, VoicesTakeTheDestinationChannelAndAreCapped, MovingStopsOnlyTheNotesThatAreGone and StopAllEndsEveryNoteEvenWhenSendingFails.
- Nothing new in the file.
- Not seen or heard. Checked by the builds and unit tests only.

## 58. Update, December 4: several clips selected, moved and copied together, and clip-to-clip arrow keys

From issue #1375, part of the #1374 list.

- **One selection, one anchor.** The track view kept one selected clip (`m_selectedPlacement` on `m_selectedTrackId`) plus a same-track list picked with Ctrl, for Merge. That list now holds clips on any track (`m_morePlacements`, a list of `ClipRef` track id and index). The selected placement stays the anchor: the inspector, the editor, the resize handle and everything else that works on one clip still use it, and the rest hold only while it's still the selected one, as before. `SelectedClips()` is the anchor first, then the rest that still exist. Merge still works on the selected clips on the anchor's track. Any edit to the document clears the rest, as before, and the edits below select their results again after they commit.
- **Picking.** Ctrl+click adds or removes a clip on any track; removing the anchor makes the next one the anchor. Shift+click selects from the anchor to the clicked clip: on one track, the clips that start between the two starts; across tracks, the same time range on every track row from one to the other (folder rows hold none). A press on empty track or folder space that moves 4 pixels draws a box, and every clip it touches is selected, live as it's dragged; Ctrl at the press adds to the selection. A plain press on empty space only selected the track before, with no drag of its own; a double-click there still makes a clip. The box stays in the area it started in (pinned or scrolling) and doesn't scroll the view. Ctrl+A on the timeline selects every clip on every shown track; nothing else on the timeline used Ctrl+A, and the piano roll's Ctrl+A is its own canvas's key. Esc selects none. A plain click on one of several selected clips, without a drag, selects only it.
- **Moving and copying them.** Pressing any selected clip picks them all up. The pressed one follows the pointer as a single clip does (snap, Alt to drag freely, Shift to keep its track), and the rest keep their offset from it in time and in rows. The rows are the timeline's track and folder rows top to bottom (`ClipRows`, the keyboard's order). The move is clamped so no clip goes before 0 or past the first or last row; if a clip would land on a folder row the drop is refused and no ghost is drawn (`FitClipShift`). Every track holds every kind of clip, so folders are the only rows that refuse. Ctrl copies them all, as linked placements like a single Ctrl+drag. Dropping several clips on a launcher slot is refused. One undo step: Move clips or Copy clips.
- **Clip commands.** The clip menu's per-clip commands that make sense for several are Delete and Duplicate; they now act on every selected clip ("Delete 3 clips", "Duplicate 3 clips (Ctrl+D)") and so do the Delete key and Ctrl+D. Duplicate places the copies right after the last selected clip ends, keeping their spacing (`DuplicateClips`). There's no per-clip mute in the app (mute is per track), so nothing to extend there. Edit, Rename, Make unique, Loop/Linear, Find key and Split here still act on the clip right-clicked.
- **Cut, copy and paste clips.** Ctrl+C, Ctrl+X and Ctrl+V go to the clips when the timeline canvas has the focus and, for C and X, clips are selected, or for V, clips were copied. Otherwise the keys go where they did (Key and chords row first, then notes, steps and messages). A click on a pinned track now gives the timeline the focus, as a click on the Key and chords row already did. The clipboard for clips is in the app, not a new clipboard format: it keeps each placement with its time after the earliest one and its row under the top one (`CopyClips`), plus a copy of each clip. A paste puts the top row on the selected track and the earliest clip at the playhead, moved up if the rows would run off the bottom, and is refused if a clip would land on a folder (`PasteClips`). Pasted placements link to the same clips, like Ctrl+drag; a clip a cut took out of the sequence comes back from the copy. Copying writes nothing to the Windows clipboard, so the app keeps its sequence number (`GetClipboardSequenceNumber`) and Ctrl+V pastes clips only while that hasn't changed: anything copied later, here or in another app, wins.
- **Arrow keys.** Left and Right already picked the clip before or after on the selected track, and Up and Down picked a track with no clip. Up and Down now go to the clip nearest in time on the track above or below (the one playing at that time, or else the closest; `NearestClip`), or select the track when it has none or is a folder. The time is the selected clip's start; when Up and Down pass tracks with no clips, they keep looking near the same time. Alt+Left and Alt+Right move the selected clips one Snap step (a sixteenth with Snap off), clamped at 0, one undo step per press (Nudge clips); there's no undo merging helper. Alt and the arrows were free on the timeline. Ctrl+Left and Ctrl+Right still step the playhead (section 55).
- **Screen readers.** The timeline already reads out every keyboard move through the status line, which is a live region. That message now has the start's beat as well as its bar, and how many clips are selected when it's more than one. Ctrl+click, Shift+click, a box, Ctrl+A, a nudge and a paste read it out too.
- Code: ClipSelection.h/.cpp (new), MainWindowClipSelection.cpp (new), MainWindowArrange.cpp, MainWindowArrangeDrag.cpp, MainWindowClipEdits.cpp, MainWindowKeyboard.cpp, MainWindowNoteClipboard.cpp, ArrangeRenderer.h/.cpp, MainWindow.xaml.h, Resources.resw; tests in ClipSelectionTests: ShiftClickOnOneTrackPicksTheClipsBetween, ShiftClickAcrossTracksPicksTheRectangle, ABoxPicksTheClipsItTouches, MovingSeveralClipsKeepsTheirSpacingAndRows, AMoveStopsAtTheStartAndTheLastRow, AMoveOntoAFolderIsRefused, CopyingSeveralClipsLeavesTheOriginals, DuplicatingSeveralClipsPlacesThemAfterTheLast, PastedClipsKeepTheirTimeAndRowOffsets and TheNearestClipIsTheOnePlayingThenTheClosest.
- Nothing new in the file.
- Not seen. Checked by the builds and unit tests only.
## 59. Update, December 4: detect the beat in played notes, and tap tempo

From issue #1379, part of the #1374 list. Pete: "For beat detection and tap tempo, you should be able to share code with the Windows MIDI Multitool."

- **Detect beat and insert tempo**, in the piano roll's Timing menu after Trill. It listens to the selected notes, or the whole clip when none are selected. The dialog asks for the beat the person felt (quarter, eighth or half notes, quarter by default), about how fast they started (filled in from the tempo where the clip starts, always in quarter notes a minute like the tempo display), how much the tempo moves (Steady, Some or Free, Some by default), and what happens to other tracks (Keep other tracks on their beats, the default, or Keep other tracks at the same real time). The choices are kept while the app runs, except the tempo, which is filled in each time.
- **Finding the beat is shared** (midi-app-shared\BeatFinder.h/.cpp, namespace `midiapp`, no pch or WinRT, like TapTempo.h), so the MIDI Multitool's tapping with notes can use it too. Note starts in seconds (through the current tempo map) become onsets: notes within 30 ms of the first of a group are one onset, weighted by velocity (`FindOnsets`). The beat length is the one, between `TapTempo::OutlierLowFactor` and `OutlierHighFactor` times the guess (the same limits TapTempo uses to tell a new tempo from an uneven tap; those two constants are now public), that best explains the gaps between onsets in the first 16 guessed beats, with one-beat gaps counting most and a pull toward the guess (`EstimateBeatPeriod`). The tracker (`TrackBeats`) tries each onset in the first two beats as the first beat and keeps the one that lines up the most onsets; from there it predicts the next beat, moves it toward the strongest onset in reach (15 to 25% of a beat, so off-beat notes are out of reach), keeps the prediction when there's none (a missed beat), and lets the beat length follow: Steady moves 35% toward the onset and 5% of the length, within 0.85 to 1.18 of the start; Some 75% and 25%, within 0.65 to 1.5; Free all the way and 50%, within TapTempo's limits. `TemposForBeats` turns beat times into tempos: beats whose tempos are within 0.5 BPM of their group's average share one, which keeps each group's first and last beat exact; the tolerance doubles until there are no more than 2000.
- **The Sequencer's part** (BeatDetect.h/.cpp, `PlanBeatTempo`). The first beat goes on the beat of the chosen note value nearest it, counted from the start of its bar. A lead-in tempo change one grid beat before that takes up the difference, so the first beat lands at the moment it was played and nothing before the lead-in moves (a ramp into the lead-in is worked out a few times so it still fits). At the very start of the song there's no room for a lead-in, and the part moves by less than half a beat instead. Then a tempo change for each group of beats, and after the last beat the tempo goes back to what it was there. Tempo changes from the lead-in to the last beat are replaced.
- **Notes keep their time.** Every note, message and lane point in the clip, its length, and its placement's start and length move to the tick that sounds at the same moment under the new tempo map (old map to seconds, new map to the nearest tick). Notes inside a merged group can be up to about a hundredth of a beat off the grid; the group's ends are exact. Lyrics sung by this track inside the clip move with it.
- **Other tracks.** On their beats (default): nothing else changes, and tempo changes after the part stay at their bars. At the same real time: every other placement, track lane point, track marker, song marker, key change, chord and lyric moves to keep its time, tempo changes after the part move by as much as the part's end did, and other notes clips used once and not looping move their notes too. Patterns, generators, and clips that loop or play in more than one place only move their start, since their notes play at more than one time. The meter stays on its bars in both.
- **Refused** with a message, before the dialog: a clip that isn't on the timeline, one used in more than one place (placements or launcher slots), and one whose placement loops it. Also when fewer than four onsets are found, or no beat near the tempo.
- **One undo step**, Detect beat and insert tempo: the tempo map, each changed clip as a whole (`MakeWholeClipChange`, a snapshot of the clip), the track tree, and the lyrics, keys and chords, and markers when they changed. The status line says how many beats were found, how many tempo changes were added, and the slowest and fastest tempo.
- **Tap tempo**: a Tap button beside the tempo display, and the T key (free everywhere: only Ctrl+T was taken, and the Strum lane, which uses T for tremolo, is skipped by the `TakesOwnKeys` rule; keys don't fire in text boxes). The button fires on press, not release, for timing. It uses the shared `midiapp::TapTempo` the MIDI Clock app and the Multitool use (last eight taps, an interval far from the tempo in hand starts over), rounded to 0.01 BPM. The button shows the running tempo. Two seconds after the last tap, with at least four taps, it sets the tempo in effect at the playhead (the song's starting tempo when there are no tempo changes), the same one typing in the tempo display changes, as one undo step (Tap tempo). Fewer taps say so on the status line.
- Code: midi-app-shared\BeatFinder.h/.cpp (new), midi-app-shared\TapTempo.h (two constants made public), BeatDetect.h/.cpp (new), MainWindowBeatDetect.cpp (new), MainWindowNoteTools.cpp, MainWindow.xaml, MainWindow.xaml.cpp, MainWindow.xaml.h, MainWindowPlates.cpp, Resources.resw; tests in BeatDetectTests: NotesPlayedTogetherAreOneOnset, ASteadyPartIsFoundNearTheGuess, MissingBeatsAndOffBeatNotesDontLoseTheBeat, BeatsGiveTempoChangesThatMergeAndStayUnderTheCap, ASteadyPartLandsOnTheBeatsAndKeepsItsTime, AnAcceleratingPartLandsOnTheBeats, OtherTracksKeepTheirBeatsOrTheirTime and SharedAndLoopingClipsAreRefused. The MIDI Multitool and MIDI Clock apps and their unit tests build and pass.
- Nothing new in the file.
- Not seen or heard. Checked by the builds and unit tests only.

## 60. Update, December 4: lyrics from MIDI 2.0 clip files, clip lanes in the docs

From Pete's look through the "Not built yet" list on the docs page. Two of its bullets were out of date.

- **Clip lanes were already built.** A notes clip's lanes under the piano roll (ClipLaneStrip.h/.cpp, MainWindowClipLanes.cpp) take a click to add a point, a drag to move one (Shift keeps its value), Ctrl and a drag to draw (one undo step, Draw automation), right-click and double-click menus, Delete, and Alt and the arrow keys. The docs page now has an "Automation inside a clip" section, and the bullet is gone.
- **Reading lyrics back from a clip file was already built too** (LyricData.cpp, `TakeLyricsFromClip`, test ClipFilesBringTheirLyrics), along with ruby, so section 23's "Not built" line is out of date. It reads Lyrics, Lyrics Language, Ruby and Ruby Language (Flex Data, status bank 0x02, statuses 0x01 to 0x04, M2-104 sections 7.5.10 to 7.5.13), joins Start, Continue and End packets, keeps a Complete packet of all zeros as a melisma, and takes the channel or group with the most syllables. Text is UTF-8, capped at 4096 bytes a message and the sequence's lyric limits. The new track is the one that sings, because the words came from its clip; with one track, `TrackThatSings` would pick it or nothing.
- **What changed: no more two sets of words.** Before, a clip file imported into a sequence that already had lyrics kept its lyric messages in the clip, so they played beside the Lyrics row's. Now they always come out of the clip, and when the sequence already has lyrics they're left out, the way a Standard MIDI File's are. Both imports now add "This sequence already has lyrics, so the file's lyrics were left out." to the status line when that happens.
- **Lyric messages in the configuration header** (a Lyrics Language there, for example) used to become start-up messages, where the Lyrics row never saw them. `ImportClipFile` now puts status bank 0x02 messages from the header into the clip at tick 0, ahead of the words.
- The docs page also says how to type ruby, and that clip file lyrics come in. "Not built yet" keeps only "two languages at once".
- Code: MidiClipFile.cpp, MainWindowDocument.cpp, Resources.resw; new test ClipFileLyricsFromAnotherAppComeInOnce (a hand-written file at 480 ticks a beat with the language in the header, a one-packet syllable, a three-packet syllable with a UTF-8 character split across packets, and a melisma that ends a verse; it checks the ticks, that nothing is left in the clip, and that rendering sends each Lyric Data packet once).
- Nothing new in the file.
- Not seen on screen. Checked by the builds and unit tests only.
## 61. Update, December 4: DAWproject keeps per-note expressions and poly pressure

From Pete's look through the "Not built yet" list on the docs page: "DAWproject export leaves out per-note expressions and polyphonic pressure." The bullet was right. Export wrote every per-note message and all poly pressure as skipped, and import counted a note's own `Points` and left them out.

- **The format.** DAWproject is Bitwig's open format, https://github.com/bitwig/dawproject, MIT License. Its `Project.xsd` allows one timeline inside a `Note` (a `Points`, or `Lanes` holding several), and the `expressionType` values `gain`, `pan`, `transpose`, `timbre`, `formant`, `pressure`, `channelController`, `channelPressure`, `polyPressure`, `pitchBend` and `programChange`. A `Target` has `expression`, `channel`, `key` and `controller`; the schema's own documentation says `key` is "Used when expression="polyPressure"". `Points` has a `unit` from `linear`, `normalized`, `percent`, `decibel`, `hertz`, `semitones`, `seconds`, `beats` and `bpm`. The schema doesn't say what time a note's own points are counted from. Another reader (transit-audio/transit, Apache-2.0) counts them from the note's start, so that's what both directions use.
- **Export.** A clip's per-note messages go to the note they're for: the latest note on the same channel and number that's sounding at the message's tick, counting from one tick before it starts (Glide puts its first bend there), or else the latest that started before it. MIDI 2.0 Per-Note Pitch Bend (M2-104-UM 7.4.12) becomes `transpose` in `semitones`; Registered Per-Note Controller 74 (Sound Controller 5, Brightness, the controller MPE uses for timbre) becomes `timbre` and 10 becomes `pan`, both `normalized` (7.4.4 and Appendix A). Times are in beats from the note's start, values hold. The note's `channel` and `key` go on the `Target` too. One expression goes straight in the `Note`; two or more go in a `Lanes`. Poly pressure, MIDI 1.0 or MIDI 2.0 (7.4.3), becomes a clip-level `Points` with `expression="polyPressure"`, the channel and the key, `normalized`, one lane per key, the same way recorded controllers become lanes.
- **Semitones need a range.** A Per-Note Pitch Bend value means nothing without the instrument's range, which the sequence doesn't store. Export uses the range the clip sends (Registered Controller bank 0, index 7, 7.25 fixed point, as `PerNoteBendRange` writes it), the pattern's own `SlideBendRange` for a pattern's slides, and 12 semitones otherwise, the Glide default. Vibrato defaults to 2, so a vibrato clip without its range sent goes out six times as deep; the docs page says to send the range. The value converts with the inverse of `BendValue` (2147483647 steps up, 2147483648 down), written to ten places, so it comes back exactly. Timbre, pan and pressure go out as value / 4294967295 to ten places, which also comes back exactly.
- **Import.** `transpose` becomes Per-Note Pitch Bend, at 12 semitones, or on a channel that bends further, at the whole number of semitones that covers it (up to 127), with that range sent at the clip's start. A note's `pitchBend` (0 to 1, centered at 0.5) becomes Per-Note Pitch Bend directly, `timbre` and `pan` become Registered Per-Note Controllers 74 and 10, and `pressure` or `polyPressure` becomes MIDI 2.0 Poly Pressure on the note's key. `percent` values are divided by 100. A clip-level `polyPressure` lane becomes Poly Pressure messages for its key. A linear segment comes in as steps 30 ticks apart (32 to a beat), because messages don't glide; hold segments come in as one message per point. Messages are trimmed to the clip's loop or play range like notes and lane points.
- **Left out, and said so.** Export still counts as skipped: per-note controllers other than 74 and 10, assignable per-note controllers, per-note management, a per-note message with no note to go with, and the range message itself. Note attributes have no place in the format and aren't counted. Import counts a note's `gain`, `formant`, `channelController`, `channelPressure` and `programChange` in `NoteExpressions` (the dialog's line now reads "Expression on single notes that MIDI has no message for, such as one note's gain"), and track-level `polyPressure` in `OtherAutomation`, since a track has no messages.
- **Untrusted input.** The XML is read the same way as before (XmlLite, no DTD, size, depth and node caps). Every point and every ramp step counts against `MaximumLanePointsInSequence`, a clip with more than `MaximumEventsPerClip` messages makes the import too large, and non-finite numbers are ignored.
- Code: DawProject.h/.cpp, Resources.resw (one string changed); tests in DawProjectTests: NoteExpressionsAndPolyPressureComeBackFromARoundTrip (per-note bend and pan on one note, timbre on another, MIDI 2.0 and MIDI 1.0 poly pressure, two messages with no place; checks the exact `Target` attributes, the `Lanes` wrapper for two expressions, `unit="semitones"`, and that every `expression` and `unit` value written is in the schema's lists) and AnotherAppsNoteExpressionsBecomePerNoteMessages (a two-octave linear `transpose` ramp, `pressure`, `gain`, percent `polyPressure` in a clip and on a track). AnotherAppsProjectImports and ThingsTheFormatCantHoldAreCounted changed to match.
- Nothing new in the sequence file.
- Not seen on screen, and not tried with a file from Bitwig Studio or another DAW. Checked by the builds and unit tests only.

## 62. Update, December 4: the clip editor shows notes as they play when a clip follows the key

From Pete's look through the "Not built yet" list on the docs page: "The clip editor and a generator's drawing show the notes as written. Where a clip follows the song's key, it plays them moved to fit, which the editor doesn't show yet." Checked first: nothing drew the moved notes, and the bullet was right.

- **What the piano roll shows.** For a notes clip with Follow key on, each note whose played number differs from the written one gets an outline on the played row, in the clip's color with a light fill, and a thin line from the written note to it at the note's start. Notes that play as written get nothing. The written notes stay the only ones that can be picked or edited. The outlines are drawn behind the notes and hidden while notes are moved, stretched, drawn, erased or previewed by a note tool, since they'd show the old places.
- **The same answer as playback.** `seq::PlayedNumbers(sequence, clip, passStart)` (HarmonyFollow.h) runs every note through `AsPlayed` at `passStart + note.Tick`, which is exactly what RenderPass in SequenceRender.cpp does for a notes clip. Tests render the track and compare note for note: EditorShowsTheNotesAsTheyPlay (two placements, a key change inside the clip, a written key that isn't the first key) and EditorShowsThePassThePlayheadIsIn (a looping clip under four keys, every beat of the song).
- **Which placement and pass.** The placement is the one EditorPlacement picks (the selected one when it's this clip, otherwise the clip's first on the track). For a looping clip, `seq::ShownPlacementPass` picks the pass the playhead is in when it's inside that placement, and the first pass otherwise, so the outlines change as the song plays into a new key. A clip that's only in the launcher shows none: it has no one place in the song.
- **"Plays as".** Pointing at a moved note, on its written row or its played row, draws a small label by the outline: "Plays as F♯3", or "Plays as F♯3 at bar 9" when the clip is placed more than once or loops, so it's clear which place it means. The name is spelled in the key where the note plays, with the roll's octave numbers (C3 = 60). Selecting one moved note adds a **Plays as** row to the note inspector ("F♯3 at bar 9"), which a screen reader can reach. The label is drawn on the canvas rather than a XAML tooltip, so it follows the pointer from note to note without waiting for a new hover.
- **The toggle.** **As played** sits after **Other tracks** in the notes toolbar, shown only for a notes clip that follows the key. On by default, kept in `AppSettings::ShowAsPlayed` (`ShowAsPlayed` in the app's registry key).
- **Cost.** The outlines are worked out in `UpdatePlayedNotes`, called from the editor's draw, only when the key string changes: the sequence version, the clip, the track, the placement's start and length, and the pass. While playing, each frame only works out the pass number. Pointer moves search only the moved notes.
- **Not built.** The pattern editor still shows a melodic pattern's notes as written. Generator drawings (the "what it plays" rolls, the pass rolls, Learn's and the others') still draw the generator's own scale: Song key copies the song's key into the generator where it's first placed, so the drawings match that place, but not a later key change, a key changed on the row afterward, or Chord tones. Showing those would mean running each drawing's generator again in the song's key for the pass it shows, and Chord tones for each note on a beat, in every drawing. Both are listed under "Not built yet" on the docs page.
- Code: HarmonyFollow.h/.cpp (PlayedNumbers, ShownPlacementPass), PianoRoll.h and the new PianoRollPlayed.cpp (PlayedNote, SetPlayed, PlayedNoteAt, SetPlayedLabel, DrawPlayed, DrawPlayedLabel), the new MainWindowAsPlayed.cpp, AppSettings, MainWindow.xaml (EditorAsPlayedToggle), call sites in MainWindowClipLanes.cpp (draw), MainWindowEditor.cpp (hover, inspector row) and MainWindowArrange.cpp (pointer leaving the editor), Resources.resw (7 strings).
- Nothing new in the sequence file.
- Not seen on screen. Checked by the builds and unit tests only.

## 63. Update, December 4: typing a value in its row of the event list

From Pete's look through the "Not built yet" list on the docs page: "In the event list, you change an event in boxes under the list, not by typing in its row." Checked first: the shared window (midi-app-shared\EventListWindow.cpp) only edited through the strip under the list, and F2 went to the strip. The bullet was right.

- **Opt-in, so the Player is unchanged.** `EventListOptions::EditInRows` turns it on, and it also needs the `EditFields` and `ApplyEdit` callbacks the strip uses. Each `EventListEditField` now says which column it's typed in (`EventListColumn`: Time, Group, Channel, Details, Length, or None for the strip only) and has a short `Name`. Windows MIDI Player sets none of this, so its list stays read only. Its project builds with the new file; it has no unit tests and wasn't run.
- **Which cells.** In the Sequencer, Time goes in the Time column, Channel in the Channel column, Length in the Length column, and Note, Velocity, Controller, Program, Value and Tempo in Details. Details can hold two values, so its box has the value's name in front of it ("Velocity"). Group, Track and Type can't be typed in. The rows and values that can be edited are the same as the strip's: notes and messages in notes clips, and tempo.
- **Keys.** Double-click a value to type in it; a double-click anywhere else on the row still jumps playback there. Enter or F2 on a row starts in the value typed last, when the row has it, or else its first value. Ctrl+Enter now jumps playback (Enter still does on a row with nothing to type in). In the box: Enter saves, Esc puts the old value back, Tab and Shift+Tab save and go to the next or previous value (on to the next row with values, up to 200 rows away), and Up and Down save and go to the same value in the row above or below (the same column when it doesn't have that value, or just the row when it has neither). PageUp and PageDown do nothing while typing, so the selection can't leave the row.
- **One parser.** A typed value goes through the same `ApplyEdit` as the strip, one value at a time, so `seq::EditEvent` checks and parses it and each value is its own undo step named "Edit event". A problem shows on the status line (a live region) and as a red frame and tooltip on the box, which stays open with what was typed; the event keeps its old value.
- **Finding the row again.** Saving builds the list again, and the edited event can move. `seq::FindEditedEventRow` finds it by the note or message as it is after the edit (new `EventEditResult::EditedNote` and `EditedEvent`), from the same clip and pass, at its new time. Before, the app picked the first row at that time in that clip, which is the wrong note in a chord; the strip uses the new search too. The window keeps the list where it was unless the row moved out of view, and then puts it a third of the way down.
- **Virtualized rows.** The box is put into one row's container over its cell. A value is handed to the app later on the window's queue, never inside a key, focus or scrolling event, and it carries the snapshot its row came from. If the list got new rows in the meantime (a new scope, a rebuild), nothing is changed and the status line says so, so a value can't land on another event. Scrolling the row out of view, the container being used for another row, or clicking anywhere else in the window saves what was typed without moving the list. Focus moving into a pop-up, such as the box's own menu, doesn't. New rows (filters, Find, a rebuild) take the box away.
- **No rebuild while typing.** `EventListWindow::IsEditing()` is true while a box is open, about to open, or a value is waiting to be saved. The Sequencer's heartbeat doesn't build the list again then (the 300 ms settle and `GestureActive` checks are unchanged), and Follow marks the playing row without scrolling to it. A document change made meanwhile from the main window makes the save fail as "changed since the list was made", the same as the strip.
- **Found on the way.** While Find was still searching a new snapshot, the strip and the app's `SelectRow` read rows through the old filtered list, so they could pick or edit a different event. `RowAt` now returns nothing until the list's rows match the snapshot, and `SelectRow` waits for them.
- **The boxes under the list stay.** They show every value of the picked event at once and can change several in one step.
- **Accessibility.** Each box is named "Velocity, row 12" (`EventListCellNameFormat`), with the field's full label ("Velocity (1 to 127)") as help text, or the problem when there is one.
- Code: EventListRows.h/.cpp (EventListColumn, EventListCell, PickEventListCell, StepEventListCell), EventListWindow.h/.cpp (options, strings, call sites) and the new EventListWindowCells.cpp in midi-app-shared, added to both apps' projects; SequenceEventList.h/.cpp (EditedNote, EditedEvent, FindEditedEventRow); MainWindowEventList.cpp; Resources.resw in the Sequencer (4 new, 1 changed) and the Player (2 new, unused there). Tests in EventListTests: EditedEventIsFoundAgain (the upper note of a chord in a loop's second pass, then moved; fails with the old first-at-that-time search) and TypingInRowsPicksTheRightCell.
- Nothing new in the sequence file.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: the box sizes in 28-pixel rows, Tab not leaving the list, and saving then scrolling and moving down a long list.

## 64. Update, December 5: keys reach the part of the window that has the focus

Pete asked for the key conflicts a code reading found to be fixed, with a GUI pass later. The window's own shortcuts (KeyboardAccelerators on the root grid: Space, Delete, Home, End, Page Up, Page Down and the others) run before the focused part's KeyDown, so a key the focused part handles never reached it. Each conflict was checked in the code first.

- **One rule for every shortcut.** New KeyRouting.h has `FocusedPart` (Other, Text, OwnKeys, PageKeys, Timeline, Launcher, ClipEditor, PatternEditor), `WindowKey`, and the pure `FocusedPartTakesKey`. New MainWindowKeyRouting.cpp works out the focused part (`FocusedWindowPart`) and asks it (`FocusTakesWindowKey`). `OnKeyboardAccelerator` asks once, before anything else, and leaves the key unhandled when the part takes it. This replaces the three checks it had: typing in a box, the `TakesOwnKeys` tag, and `FocusTakesPageKeys` for End and the Page keys (removed).
- **Typing and drawings work as before.** A text box, number box or combo box takes every key, Ctrl ones too. A drawing tagged `TakesOwnKeys` (the Strum and Block chords lanes, the strum curve, the guitar neck) takes every key without Ctrl.
- **Home.** A list, a slider, a scroll viewer and the bar under the timeline keep Home now, as they already kept End, Page Up and Page Down. The comment in MainWindowTransportKeys.cpp said they did; the code didn't check Home.
- **Delete in the pattern editor** turns the selected step off. It went to the window's Delete, which deleted the selected clip on the timeline, because the pattern has no selected notes.
- **Delete on a clip lane's point** deletes the point. The window's Delete deleted the timeline clip, or the selected notes. The clip editor's own Delete already deleted the point first, then the notes; it now gets the key. Delete with nothing picked in the clip editor does nothing, where before it deleted the timeline clip.
- **Delete in the clip launcher** takes the clip out of the picked cell, the same `DeleteSlotClip` the cell's Delete clip menu item calls (one undo step, "Delete clip"). An empty cell does nothing. It used to delete the timeline clip. LauncherCanvasHelp says so.
- **Space in the pattern editor: a choice.** Section 4 promised "Space turns one on or off", and section 27's Hearing steps note says the same, and the pattern's key handler has always had it, but the window's Play/Stop always won. Space is also the most used shortcut there is, and a mouse user who clicks a step and presses Space expects to hear the song, not lose the step. So the pattern takes Space only once the arrow keys picked the step (`m_patternStepByKeys`, set when an arrow key is handled in the pattern, cleared by any press on the pattern). Esc lets go of the step, and Space plays again. Other step editors split the same way: the Strum's lane takes Space whenever it has focus because it is only ever used from the keyboard or by clicking cells, while most DAWs keep Space for play and stop even in their step grids. Shift+Space (the step's level) was never a window shortcut and is unchanged.
- **Ctrl+A on the Key and chords row** picks every chord when the row was clicked last (`ChordRowTakesClipboard`, the same test Ctrl+C, Ctrl+X and Ctrl+V use), and the status line says how many (`ChordsAllSelectedFormat`). Otherwise it still selects every clip. Ctrl+A was never a window shortcut; the timeline's own KeyDown handled it.
- **The Strum and Block chords lanes** only use Left and Right. The docs said "arrow keys". Up and Down have no clear meaning on a one-row lane (an up and a down stroke are already U and D), so the docs now say Left and Right.
- Code: KeyRouting.h (new, pure), MainWindowKeyRouting.cpp (new), MainWindow.xaml.cpp, MainWindowTransportKeys.cpp, MainWindowEditor.cpp, MainWindowPattern.cpp, MainWindowKeyboard.cpp, MainWindowChordClipboard.cpp, MainWindowStrumParts.h (comment), Resources.resw (1 new, 2 changed). Tests in KeyRoutingTests (5).
- Nothing new in the sequence file.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: each Delete above with a clip selected on the timeline (it must stay), Space after a click and after the arrow keys in the pattern editor, Home in the event list's and Studio setup's lists and in the bar under the timeline, Ctrl+A after clicking the chords row and after clicking a clip, and that clicking a lane point and the launcher gives them the focus.

## 65. Update, December 5: Undo and Redo say what they undo to a screen reader

- **The gap.** The Undo and Redo buttons named the step only in their tooltips ("Undo: Tap tempo (Ctrl+Z)"). A tooltip shows on hover, so a screen reader on the button heard just "Undo". A GUI check on December 5 read the buttons through UI Automation and found no step name at all.
- **The fix.** `UpdateUndoButtons` puts the same text in each button's `AutomationProperties.HelpText` as in its tooltip, every time the undo list changes. The buttons' names stay "Undo" and "Redo".
- Code: MainWindowDocument.cpp. Nothing new in the sequence file, no new strings.
- Needs a GUI check: Narrator on the Undo button after an edit reads the step's name.

## 66. Proposal, December 7: live transpose, recording a performance, and more for the stage

Pete's asks, December 7 2026: a live transpose that a keyboard drives, a T switch on each track header, a "Set transpose source…" window with MIDI Learn, a Transpose source column in Studio setup, a global on/off button by the transport, a "Record performance to MIDI" function, and other ideas for making playback more live. Pete's decisions of the same day are written in below where they apply. It's built in units, one after another; what unit 1 built is listed at the end, and each later unit adds its own section after this one.

Pete's words for the transpose and recording asks: "Include a transpose function for live performance. Show as T on any given track header, next to the other toggles. When enabled, it uses the global Transpose MIDI input (Endpoint, Group, Channel) to transpose all tracks that have the Transpose function enabled. This includes both clips on the track and in the launcher for those tracks. Add a menu item "Set transpose source..." which pops up a window which lets you pick a MIDI Input from the Studio Setup. It must also support picking the Group and channel, and support MIDI Learn. In that setup, you can use MIDI learn to get the transpose root note for the sequence by asking the user to press the key that represents no transpose. Anything relying on keys/chords is also transposed by this. Show this transpose device in the Studio Setup and add a new column for "Transpose Source". Make the popup wider if necessary. Transpose is only active during playback. A global button next to the transport, defaulting to on, decides if it is globally enabled or not during that playback. Add a "Record performance to MIDI" function which will record the entire performance, including all generator output, transposed notes, MIDI input into an armed track etc. and render a MIDI file."

### 66.1 Live transpose

#### What it does

While the sequence plays, pressing a key on the transpose keyboard moves every track with **T** on up or down. The amount is the distance from the "no transpose" key: with C3 as that key, pressing F3 moves those tracks up 5 semitones, and pressing A2 moves them down 3. It reaches everything the track plays: its timeline clips, clips launched from the launcher, patterns, and generators.

#### On the track header

- **T** sits after **R**, so a row reads M S R T. Same size and shape as the others, with its own color from the palette (a new `Transpose` color, violet, so it can't be mistaken for Solo's blue, Mute's yellow or Record's red). Tooltip and screen reader name: "Live transpose: Bass".
- **Saved in the sequence**, like Mute: `"transpose": true` on the track, left out when off. Turning it on or off is an edit to undo, like Mute.
- **Off for new tracks.** A drum track moved by a fifth plays the wrong drums, so nothing is on until someone turns it on.
- **Folders** get no T in the first version. They keep a blank where R and T would be.
- **Mixer strips** get the same T beside M and S, so it can be changed from either place.
- **While it's moving notes**, the T on a track shows the amount in its tooltip ("Live transpose: Bass, +5 now").

#### The global button

- A toggle button after the metronome's, before the first divider in the transport bar. It shows a transpose symbol and the amount: "0", "+5", "−3". It's lit when on.
- **Remembered per sequence** (Pete, December 7). Saved in the sequence file as `"liveTranspose": false` on the sequence, left out when on, so a new sequence and every older file start with it on. Turning it on or off isn't an edit to undo, like a track's height.
- **Off:** tracks with T play as written. Turning it off or on while playing takes effect from the next note. The amount is kept, so turning it back on goes back to where the keyboard left it.
- **Its drop-down** (a small arrow beside it, like the metronome's) has: Set transpose source…, Back to no transpose, and the choice of when a key takes effect (below).
- **Remote control:** note 102 on the sequence's channel (channel 16 of group 1) turns it on and off, and controller 23 on a track's channel is that track's T, following section 16's map. The MIDI Glass layout the sequencer writes gets a T button per track and the global button.

#### Only while playing

- Editing, auditioning, the Preview tool and the piano roll's keys never transpose. Nothing changes while stopped.
- **Keys pressed while stopped** set the amount the next Play starts with. The button shows it dimmed, so the performer can set the key before the count-in.
- **Stop goes back to no transpose** (Pete, December 7). Each Play starts as written unless a key was pressed while stopped.

#### When a pressed key takes effect

A choice in the drop-down and in the Set transpose source window:

- **Right away** (default): from the next note that starts.
- **Next beat** or **Next bar**: pressed any time during the bar, it lands on the next downbeat. Easier to play in time, and it sidesteps most of the look-ahead below.

The engine hands notes to the service 40 ms ahead (`LookAheadMicroseconds`), plus each device's offset. A note already handed over can't be taken back, so with **Right away**, a key pressed less than about 40 ms before a note misses that note. Pressing a little early, or using **Next bar**, avoids it. The docs say this in plain words.

#### Hold or latch

- **Stays** (default): the amount stays after the key is let go, the way a step sequencer's transpose works.
- **While held**: back to no transpose once every key is up.

#### What gets moved

| What | On a track with T on | Notes |
|---|---|---|
| Notes clips, patterns, generators, timeline and launcher | Moved by the amount | Moved once, as the last step before sending. |
| Clips with Follow key on | Moved by the amount | Once, not twice: the key they follow is the written one, then the result is moved. |
| Generators that read the Key and chords row (Strum, Block chords, the Arpeggiator from chords, Chord tones, and generators with Song key) | They read the chords and keys moved by the amount, then aren't moved again (Pete, December 7) | So they keep their range and voicing rules, instead of a voicing shoved up a fifth. |
| Play chords (the chords heard from the Key and chords row) | Moved whenever the global button is on | It plays nothing but the chords, so it counts as T on. |
| Per-note messages (poly pressure, per-note controllers, per-note pitch bend, per-note management) | Moved with their note | They name a note number, so they have to follow it, or they'd land on a note that isn't playing. |
| Channel messages (controllers, pitch bend, channel pressure, program change) | Unchanged | |
| What's played live on an armed track's source (echo) | Not moved (Pete, December 7) | The player is already playing the notes they mean. |
| An arpeggiator or Strum playing held keys | Not moved (Pete, December 7) | Same reason. |
| Tracks with T off, the metronome, clock, time code | Unchanged | |

- **Out of range.** A note moved past 0 or 127 is moved back by octaves until it fits, rather than dropped.
- **Notes already playing** keep their pitch. The engine remembers the number each note was sent with, so its note off always matches, however often the amount changes. A track can never be left with a stuck note.
- **The Key and chords row** shows the chords as written. While the amount isn't 0, the row's header adds "Playing in F major (+5)". The clip editor's As played outlines (section 62) keep showing the song's key, not the live amount, because the amount changes too fast to be useful there.
- **Recording into clips** keeps what was heard: a launched clip recorded into a take with T on is recorded moved. Echoed notes are recorded as played.

#### Set transpose source…

A dialog, opened from the menu that holds Studio setup… and from the global button's drop-down.

- **Device.** A list of every MIDI device on the PC that sends, with pictures and descriptions, the same list Studio setup's Add a device uses. Includes devices no track uses.
- **Group**: Any, or 1 to 16, named by its function block when the device has one, as elsewhere. **Channel**: Any, or 1 to 16.
- **Learn** beside the device list: "Play any key on the keyboard you want to transpose with." The first note on fills in the device, group and channel. Esc or Cancel stops listening. Note offs, velocity-0 note ons, clock and active sensing are ignored.
- **No-transpose key.** A note name (spelled with the Middle C setting, so "C3" or "C4" as the person chose) with a note list, and its own **Learn**: "Press the key that means no transpose." Default: middle C (note 60).
- **Only these keys** (optional, off by default): a lowest and highest key, each with Learn. Keys outside the range are left alone, so one keyboard can transpose with its bottom octave and play with the rest.
- **Keys used for transposing aren't played or recorded.** If an armed track records from the same device, group and channel, it doesn't hear the transpose keys. The dialog says so when that's the case: "Keys from C1 to B1 set the transpose. The rest go to Lead as usual."
- **Try it.** A line at the bottom shows what a pressed key would do: "F3: up 5". Nothing plays.
- **When a key takes effect** and **Stays / While held**, as above.
- **No source** is a choice too, which turns the feature off without losing the tracks' T switches.
- **Saved in the PC's settings**, like the clock choices in Studio setup, because it describes the studio, not the music. Every sequence uses it.
- **Record from off.** If Studio setup has Record from off for that device and group, the dialog says the transpose keyboard won't be heard, and links to Studio setup.

#### Studio setup

- **A new "Transpose source" column**, after the existing Record from switch. On the row for the transpose device and group, it shows the channel ("Ch 1", or "Any channel"), the no-transpose key, and a button that opens Set transpose source….
- **Its own row when nothing else uses it**, placed after the clock the sequence follows, like the metronome's. A source set to Any group gets a row for each group the device sends on, the same rule as a track that records from any group.
- `StudioInputs` gets `TransposeSource` and `TransposeSourceGroup`. `StudioRow` gets `bool Transpose`, and `RecordedFrom()` counts it, so the Record from switch and opening the device follow the existing rules. The tests for StudioRows get the new row order and the any-group case.
- **Wider pop-up.** About 130 DIPs more. If that no longer fits the window's smallest width, the table scrolls sideways rather than squeezing the columns.

#### How the engine does it

- An amount and the place it takes effect, in the engine, set from the input thread with the key's timestamp (`PlaybackEngine::SetTransposeAmount`). The amount is moved once per track, just before what the track rendered is recorded and sent, and the number each note was sent with is kept, so its note off matches.
- Generators that read chords get the amount through `RenderOptions::HarmonyShift`. A remembered pass from a different amount isn't reused, because what they remember is keyed by what they read.
- The input path already checks each incoming message against `m_echoRoutes`. The transpose source is checked first, and a key it takes doesn't continue to echo, recording or the arpeggiators.
- No servicing gate: the Sequencer is a user tool under `src/in-box/user-tools/`, so this is app code. Strings are all in Resources.resw; the code is split into the new MainWindowTranspose.cpp and LiveTranspose.h/.cpp (no XAML, so the tests use it).
- Tests: the amount from a key and a root; octave folding at 0 and 127; note offs matching after several changes; per-note messages following their note; Follow key moved once; Next bar timing; keys in and out of the range; T off untouched; StudioRows with the transpose source.

### 66.2 Record performance to MIDI

#### What it does

Records everything the sequencer sends to devices while the music plays, as it was heard, and saves it as a MIDI file. That includes every track's timeline and launched clips, generators and arpeggiators as they played that time, live transpose, Play chords, what was played into armed tracks (echo), mixer moves and automation.

#### Turning it on

- **File > Record performance**, a check item, and a toggle button in the transport bar after Record, with a distinct symbol (a record dot inside a frame) so it's never confused with Record.
- **Not saved.** Off each time a window opens.
- On while stopped: it starts recording at the next Play. On while playing: it starts now.
- The status bar shows "Recording performance 03:12" with the same red text Record uses.

#### What one recording is

- **One file per Play to Stop** (Pete, December 7). Stopping between songs in a set gives one file per song.
- **Wall-clock time from Play.** Jumping the playhead, the timeline loop and launches don't break it up: the file just keeps going, unrolled, the way it was heard.
- **Tempo as played.** The tempo map in the file is the sequence's tempo as it played, including tap tempo and changes while playing. When following another device's clock, it's the tempo measured from its pulses.

#### What's in the file and what isn't

- **In:** notes, controllers, pitch bend, pressure, program changes, each track's start-up messages and what playback sent to catch up a channel when Play started part way in, per-note expression (in the MIDI 2.0 file), lyrics, the meter, and the key from the Key and chords row (as written).
- **Markers** (meta event 6): each scene launch ("Scene: Chorus"), each transpose change ("Transpose +5"), each timeline tag passed, and each jump of the playhead.
- **Out:** clock, start, stop, song position, time code, the metronome, remote control feedback, MIDI-CI, and anything sent while stopped. A group with Play to off in Studio setup isn't sent anything, so nothing is recorded for it.
- **Notes still held at Stop** get their note off at the moment of Stop.

#### File formats

- **Standard MIDI File, type 1** (default): one track per sequencer track, named after it, with the device's name (meta event 9). Tempo, meter, key and markers go in the first track. MIDI 2.0 messages are turned into MIDI 1.0 with the same translation the sequencer already uses for MIDI 1.0 devices. 960 ticks per quarter note.
- **MIDI 2.0 clip file** (a choice): keeps groups, 16-bit velocity, 32-bit controllers and per-note expression, through the existing MidiClipFile code.

#### Where it's saved

- **No dialog at Stop** (Pete, December 7). A dialog in the middle of a set is the last thing a performer needs. Each file goes to Documents\Windows MIDI Sequencer\Performances, named after the sequence and the time: "Midnight drive 2026-12-07 21.14.mid". The folder can be changed in Settings.
- **When it's saved**, the status bar says "Performance saved" with Open folder and Open as a new sequence. Open as a new sequence imports it like any MIDI file.
- **Nothing lost to a crash.** While recording, what's captured is written to a working file every second. If the app or the PC stops, the next start offers to finish the recording. A Windows update in the middle of a gig shouldn't take the whole set with it.

#### How

- The engine already keeps what armed tracks play from launched clips (`SetRecordedTracks`, `TakePlayed`). This generalizes it: a performance tap that receives every message for every track with its track id, from the engine after live transpose, the Play chords track, and the app's `SendNow` calls for echo and mixer moves.
- The tap records the beat time, the timestamp before the device's offset and the track's Playback offset were taken off, so the file lines up with the music and not with what each device needed to sound in time.
- A new `PerformanceRecorder.h/.cpp` with no XAML, writing through StandardMidiFileBridge and MidiClipFile, so the tests can check: unrolled loops, a jump, held notes ended at Stop, tempo changes, markers, the type 1 track split and the MIDI 2.0 to MIDI 1.0 translation.

### 66.3 Other ideas for making playback more live

Ordered by how much they'd add for the effort. Pete wants 1 to 8 and 10 to 13 (December 7). Number 9, live swing, isn't wanted, and is kept here only so the numbers stay the same.

1. **Chords from the keyboard.** A second use of the transpose keyboard: hold a chord and it replaces the Key and chords row while held, so the Strum, Block chords, Arpeggiator and Follow key tracks follow what's played. It's the Arpeggiator's Held source for the whole song.
2. **Stay in the key.** A second transpose mode: the amount moves by steps of the song's scale, not semitones, so every moved note stays in the key. C to D in C major moves C E G to D F A, not D F♯ A.
3. **Next scene by itself.** On each scene: after a number of bars, go to the next scene, a chosen one, a random one, or stop. A song plays its own form, and the performer only steps in to change it. Ableton calls these follow actions; plain words here would be "Then".
4. **Live knobs for generators.** MIDI Learn on any generator setting (chance, density, Life's rule, Evolve's mutation, the Arpeggiator's rate), plus a **Freeze** button that keeps the pass playing now, and **New seed**. The generator panels already have the settings; this lets a controller reach them.
5. **A stage view.** A full-window view for the gig: the scene grid as big pads, the current and next scene in large type ("Chorus, then Bridge in 3 bars"), the transpose amount, the tempo and a bar counter, readable from a few feet away and usable by touch. Esc goes back.
6. **Performance effects on what tracks send.** Hold to repeat the last 1/4, 1/8 or 1/16 of every T track (a beat repeat), hold for half time, hold for a fill that switches drum patterns to their fill steps (section 40's fills).
7. **Intensity.** One master fader that scales the velocity of chosen tracks, and a matching control for generator chance, so a whole arrangement can build and drop with one hand.
8. **Momentary mute and solo.** Hold M or S (or a remote control button) to mute or solo only while held, and mute groups where turning one on turns the others off.
9. **Swing live.** Not wanted (Pete, December 7).
10. **Tempo to a target.** Ramp to a tempo over a number of bars, and a half-time / double-time switch, for DJ-style transitions.
11. **Keep played notes in the key.** On an armed track, notes played live snap to the song's scale or the current chord before they're echoed and recorded, for players who don't know the key.
12. **Setlist.** A list of sequences, each with a starting transpose and tempo, stepped through by a footswitch, with the next one loaded in the background so there's no wait between songs.
13. **Performance states.** Save the mixer, the T switches and the transpose amount as a named state, and recall it from a scene or a remote button.

### 66.4 As built in unit 1, December 7: the live transpose engine, the T switches and the global button

- **The file.** `Track::Transpose` (`"transpose": true`, left out when off, never written or read for a folder) and `Sequence::LiveTranspose` (`"liveTranspose": false`, left out when on). Older files open with every T off and the button on.
- **The arithmetic** is in the new LiveTranspose.h/.cpp: the amount from a key and the no-transpose key, moving a note number with octave folding, which UMP messages name a note (MIDI 1.0 and 2.0 note on, note off and poly pressure, and MIDI 2.0 per-note controllers, per-note pitch bend and per-note management; a MIDI 2.0 note with a pitch 7.9 attribute has the pitch moved too), where a key takes effect (now, the next beat or the next bar, from the meter), a key and a chord moved by an amount, the amount as text, and `TransposeKeyboard` for Stays and While held. `LiveTransposeSettings` holds when a key takes effect, Stays or While held, and the no-transpose key, with defaults Right away, Stays and middle C.
- **The engine.** `PlaybackEngine::SetTransposeAmount(timestamp, amount, rightAway)` is the entry point unit 2's keyboard input calls, and `SetTransposeSettings` takes the settings. While stopped, the amount waits for Play; Stop goes back to 0; a jump while playing keeps the amount. Each change is kept at the place it takes effect, on the unwrapped timeline so the loop doesn't confuse it, and a track's sweep is split there, so each piece renders at one amount. A key past the loop's end lands where the loop goes round.
- **Moved in one place.** `MoveForLiveTranspose` runs on what a track rendered, before it's recorded into a take and sent, only for tracks with T on while the button is on. A note's end comes out of the same render as its start, so each end gets the number its start was sent with; the `SoundingNote` the engine keeps holds that end, so Stop, the loop, a launch and Silence end the moved note. A per-track map of the number each note was last started as moves per-note messages with their note, even after the amount changes or T is turned off.
- **What the code says differs from the proposal.** "Generators that read the row" also includes generators with Song key, since they read the song's key. A generator with Chord tones and no Song key plays its own key, so it's moved afterward; for a semitone move, snapping to the written chord then moving gives the same notes as snapping to the moved chord. An arpeggiator, Strum or Block chords that follows another track is moved afterward too, like any notes. Generator memos needed no new field: Song key hands the generator a copy in the moved key, so its fingerprint differs, and the Strum's shape cache is keyed by the notes it voices. A chord-reading generator ignores whole octaves: up 12 plays as written, re-voiced within its range.
- **The window.** T after R on each track header (folders get two blanks), with the amount in its tooltip while it moves notes, and T on each mixer strip (the strip's buttons are 22 wide instead of 24 so four fit). The button after the metronome's shows the amount, dimmed while stopped with an amount waiting, and its drop-down has Set transpose source… (shown but turned off until unit 2 builds the window), Back to no transpose (right away, whatever the timing choice), and When a key takes effect (Right away, Next beat, Next bar; kept per window for now, unit 2 saves it). The Key and chords row header says "Playing in F major (+5)" while the amount isn't 0 during playback; the headers are rebuilt only when the amount changes, so the key shown is the one at the playhead then. Play chords' hidden track has T on.
- **The palette.** A new `Transpose` color, violet (#C5A3FF dark, #8661C5 light), and a `transpose` theme token.
- **Remote control and Glass.** Note 102 on channel 16 of group 1 turns the button on and off, controller 23 on a track's channel is its T, both with feedback. The Glass layout gets a Transpose button after the metronome's, and a T beside Mute, Solo and Arm (the four switches are 40 wide on a 48 pitch so they still fit before Stop).
- **Not built in unit 1.** The keyboard input, the Set transpose source window, its saved settings and Studio setup's column are unit 2. Nothing in this unit sets an amount other than 0 from the window, so the amount display, the dimmed amount and "Playing in" can't be seen until then.
- Code: LiveTranspose.h/.cpp (new), MainWindowTranspose.cpp (new), PlaybackEngine.h/.cpp, SequenceRender.h/.cpp, HarmonyFollow.h/.cpp, SequenceArpeggiator.h/.cpp, SequenceStrum.h/.cpp, SequenceBlockChords.h/.cpp, SequenceModel.h, SequenceSerializer.cpp, ThemePalette.h/.cpp, RemoteControl.h/.cpp, GlassLayoutWriter.h/.cpp, MainWindow.xaml(.h, .cpp), MainWindowArrange.cpp, MainWindowMixer.cpp, MainWindowMixerStrip.cpp, MainWindowHarmony.cpp, MainWindowChordPlayback.cpp, MainWindowRemote.cpp, MainWindowPlates.cpp, MainWindowPlayback.cpp, MainWindowDocument.cpp, Resources.resw (17 strings). Tests: the new LiveTransposeTests (13) and RemoteControlTests (one new, three changed).
- Not seen on screen. Checked by the builds and unit tests only.

## 67. Update, December 7: the transpose source window, MIDI Learn and the Studio setup column

Unit 2 of section 66. It wires the keyboard to unit 1's engine.

- **The PC's setting.** `AppSettings::TransposeSource` keeps a `TransposeSourceSettings` (new TransposeSource.h): the device (name and id, empty for No source), group and channel (each -1 for any), Only these keys with its lowest and highest key (off, C1 to B1 with middle C as C3), and unit 1's `LiveTransposeSettings` (when a key takes effect, Stays or While held, the no-transpose key). It's one JSON value, `TransposeSource`, under the sequencer's registry key, read with the same caps as the clock settings. The drop-down's When a key takes effect choice now writes this setting instead of a value kept per window, and `ApplyEngineSettings` hands it to the engine.
- **Which keys are taken.** `TransposeInput::Hear` (no XAML, tested) takes a note on from the source's group and channel inside the range, and returns the amount for unit 1's `TransposeKeyboard`. It remembers each key it took, by group, channel and key, so that key's note off, poly pressure and MIDI 2.0 per-note messages are taken too, even after the settings change. A key that played on before a change still gets its note off. That's what keeps the echo free of stuck notes. A MIDI 1.0 note on with no velocity is a note off. A MIDI 2.0 note on with no velocity sets nothing. Clock, active sensing and every other message go on as before. The same key held on two channels goes up only when both have.
- **The input path.** `OnSourceMessage` checks Learn and then the transpose source right after the followed clock, before the note field's Listen, the arpeggiators, echo, recording and Capture, so a taken key reaches none of them. Remote control has its own endpoint, so nothing changes there. The source's id, settings and `TransposeInput` are kept under `m_inputLock`; the engine is called after the lock is let go, with the key's timestamp (`SetTransposeAmount`), and the transport button is updated through the UI queue. While stopped, the engine keeps it for the next Play, as unit 1 built it.
- **Opening the keyboard.** `PrepareConnectionsAsync` adds the source to the devices it opens, on its group or on the groups it sends on for any group, like a track's source. `LeaveOutGroupsOff` then drops groups with Record from off, so that rule holds without new code. `UpdateEchoRoutes` refreshes the route after the sources open, and forgets held keys when the source moves to another device.
- **Set transpose source… (MainWindowTransposeSource.cpp).** A ContentDialog opened from the File menu under Studio setup…, from the button's drop-down (now turned on), and from Studio setup. The device list is Studio setup's (`FillEndpointCombo` with sources, its first entry renamed No source), the group list is `FillGroupCombo` with Any, the channel list is Any and 1 to 16, and the key lists are 128 notes named with the Middle C setting. Learn beside the device listens to every device that sends (at most 64) for the first note on and fills in device, group and channel; the key Learns listen to the chosen device's group and channel. Learn shows its prompt, turns into Stop, stops by itself after 30 seconds, and stops on Esc without closing the dialog. When a key takes effect and Stays or While held are radio buttons. Choosing No source sends the amount back to 0 when the dialog is closed with Done.
- **Try it.** While the dialog is open, its choices are tried live (`TryTransposeSource`): the device is opened, and the route stops moving the music and sends each note on from the group and channel to the Try it line instead ("F3: up 5", "C3: no transpose", "C5: plays as usual"). The keys are still taken, so nothing plays. Closing the dialog any way, even by an error, puts the saved choices back and stops Learn.
- **The notes in the dialog.** When an armed track records from the same device and its group and channels meet the source's (`TransposeSourceShares`), it says "Keys from C1 to B1 set the transpose. The rest go to Lead as usual.", or, with every key taken, that the track won't hear the keyboard. When Studio setup has Record from off for the source's group (all of its groups, for any group), it says the keyboard won't be heard.
- **Studio setup.** `StudioInputs` has `TransposeSource` and `TransposeSourceGroup`; `StudioRow` has `Transpose`, and `RecordedFrom()` counts it, so the row gets the Record from switch and the monitor button. Its row comes after the followed clock's when nothing else uses the device; any group gives a row for each group it sends on, or the first when that isn't known. Used by says "Live transpose". The new Transpose source column (130 wide, after Record from) shows the channel and "Root C3" on that row, with a button that opens Set transpose source…. Studio setup can't stay open under it (one ContentDialog at a time), so the button saves Studio setup's choices as Done would, closes it, and opens it again when Set transpose source closes. The table already scrolled sideways in a narrow window, and the dialog's width follows the columns.
- **What the code says differs from the proposal.** The proposal's link from the Record from note to Studio setup isn't there, for the same one-dialog reason; the note says to turn Record from back on in Studio setup. The menu that holds Studio setup… is the File menu.
- Code: TransposeSource.h/.cpp (new), MainWindowTransposeSource.cpp (new), AppSettings.h/.cpp, StudioSetup.h/.cpp, MainWindowStudio.cpp, MainWindowPlayback.cpp, MainWindowTranspose.cpp, LiveTranspose.h (comment), MainWindow.xaml, MainWindow.xaml.h, Resources.resw (45 strings). Tests: the new TransposeSourceTests (7) and two in StudioSetupTests.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: the dialog's layout at 520 wide, Learn with a real keyboard (device, group and channel filled in), Esc while learning, Try it, the armed-track note, the Studio setup column and the round trip from it, and a key on the keyboard moving the music while playing and while stopped.

## 68. Update, December 7: record performance to MIDI

Unit 3 of section 66, part 66.2, with Pete's decision: one file per Play to Stop, saved by itself.

- **Turning it on.** File > **Record performance** (a `ToggleMenuFlyoutItem`, after Export) and a transport toggle after Record, drawn as a record dot inside a rounded frame so it's never taken for Record's glyph. Both call `SetRecordPerformance`. It's window state, not saved, so it's off each time a window opens. On while stopped, the engine starts the recording at the next Play; on while playing, it starts now. Off while recording ends and saves it. The status bar shows "Recording performance 03:12" in `SeqRecordTextBrush`, or "Record performance: starts at Play" while it waits.
- **The tap (PerformanceRecorder.h).** `PerformanceTap` is a buffer with its own small lock, held only to add or to swap the vector out, and capped at 262,144 waiting events (Start and Stop are never dropped). `PlaybackEngine::SetPerformanceTap` hands it to the engine, which adds to it under its own lock; the tap never calls back, so the one-lock rule holds. The window empties it every 250 ms on a `DispatcherQueueTimer`.
- **What the engine puts in.** Each message `SendRendered` hands over for a track, after live transpose and `ApplyDestination`, at its beat (`TimestampAtTick`, before the device offset and Playback offset were taken off). Note offs go in when they're handed over (`QueueNoteOff`, `SendDueNoteOffs`, a launch cutting a note off, a track removed while playing), at `OffTimestamp + Lead`, so an off moved earlier is recorded where it really went. Start-up and chase messages go in at the start's beat; `SendStartup` and `SendChase` gained a beat and a send flag, so turning recording on while playing taps what each channel has by now without sending it again. The metronome's notes have no track and are left out; clock, start, stop, song position and time code never go through the tap. `Start` and `Stop` events come from `StartLocked` and `StopLocked`, so a Stop from a followed clock going quiet ends a recording too.
- **The music as played.** `SweepPerformance` runs with the tracks, up to the look-ahead, and adds the tempo map's changes (a ramp a step every sixteenth note), meter changes, keys from the Key and chords row, and the Tempo and meter track's tags the music passes. `TapStateAt` adds the tempo, meter and key in effect at a start, a jump and each pass of the loop. Tempo changed while playing (tap tempo, an edit) goes in from `SetSequence`. Following another clock, the tempo comes from `FollowPulse`, at most once a beat and only when it moves by 0.1 BPM or more. Scene launches (`LaunchScene` now takes the scene's name) and transpose changes (`SetTransposeAmount`, only while the sequence's live transpose button is on) wait at the unwrapped tick they take effect and go in when the music gets there. A start while playing is a Jump marker.
- **Why not `SetRecordedTracks` and `TakePlayed`.** Those keep what a launched clip plays on an armed track, before the destination, for a take that goes back into the sequence, with cut markers the take needs. A performance needs every track, after the destination, with note offs where they were really sent. So the tap sits in `SendRendered` and the handover points instead, beside the existing code rather than in place of it.
- **The window's part (MainWindowPerformance.cpp).** Start begins a `PerformanceRecorder` with the sequence's name, the clock's frequency, and each track's name and device from `PlayableSequence` (so the Key and chords row's own track is named). A message for a track whose group has Play to off in Studio setup (`GroupsTurnedOff`), or that plays to no device, is dropped. Markers get their words from resources: "Scene: Chorus" (or "Scene 3" for a scene with no name), "Transpose +5", "No transpose", "Jump". Echo of armed tracks and mixer moves go out from the window, so `TapPerformance` adds them, with the track's id and the time they went out, next to each `SendNow` for them, including the note offs sent when echo routes change.
- **Time in the file.** `BuildPerformanceTimeline` (tested) turns clock ticks into 960 to the quarter note with the tempo as it played. Each tempo change starts a segment whose start is placed with the file's own tempo, using the microseconds a Standard MIDI File can hold, so rounding never adds up over a long set. Messages are stable-sorted by time with note offs first at the same time. Notes are paired by track, group, channel and number: an end whose start came before the recording is dropped, a jump ends everything held at the jump, and Stop ends the rest. Everything after Stop is dropped; start-up messages before the first beat land at tick 0.
- **Writing.** `WritePerformanceStandardMidiFile`: type 1 through `midi_file_smf_writer`, a first track with the tempo map, meter, key signatures (`KeySignatureOf`, as written) and markers, then one track for each sequencer track that played, named, with its device name (meta event 9). Messages go through `TranslateToMidi1`, the translation used for MIDI 1.0 devices; what it can't say (per-note controllers and pitch bend) is counted and left out. Lyric Data packets become lyric events on their track. `WritePerformanceClipFile`: one clip through `MidiClipFile`, tempo and meter in the header and as Flex Data, markers as metadata text, and every message run through `Midi2ProtocolUpgrade` like the clip export. File > **Performance recording settings…** picks the folder (empty means Documents\Windows MIDI Sequencer\Performances) and the kind of file, kept as `AppSettings::PerformanceFolder` and `PerformanceAsClipFile` (registry values `PerformanceFolder`, `PerformanceFormat`). The file is named "<sequence> yyyy-MM-dd HH.mm.ss.mid" (`.midi2` for a clip file) with characters a file name can't hold replaced, and " (2)" added if the name is taken. It's written on a background thread; only closing the window while recording writes it on the window's thread, so it's saved before the process goes.
- **After saving.** The status bar shows "Performance saved" with Open folder (Explorer with the file selected) and Open as a new sequence (`OpenInNewWindow`, which imports a MIDI file like any other, so the sequence playing isn't touched), and a close button. "Nothing played, so no performance was saved." when nothing was recorded.
- **Crash safety.** While recording, `TakeWorkingBytes` hands over what's new about once a second, and it's appended on a background thread to `%LOCALAPPDATA%\Microsoft\Windows MIDI Sequencer\Unfinished performances\<process>-<start>.seqperf`, opened with no sharing so another window can't take it. The format is "SEQPERF" and a version, then records (type, 32-bit length, then the record): a header, tracks, messages, other events, and the end. When the recording is saved the file is deleted; when saving fails it's kept. Two seconds after a window opens, `OfferUnfinishedPerformancesAsync` opens each working file it can (one still open in another window can't be), reads it with `ReadPerformanceWorkingFile`, and asks: Finish (save it), Discard or Later. The reader treats the file as untrusted: magic and header first, every length checked against what's there, text at most 4,096 characters, at most 4,096 tracks, 4,000,000 messages and 200,000 other events, the clock rate checked, meters and keys checked, unknown record types skipped, and a record cut short ends the read with what came before. A file that isn't one, or holds nothing, is deleted.
- **What the code says differs from the proposal.** The proposal put the folder setting in Settings; the sequencer has no one settings page (the gear opens Appearance), so it's **Performance recording settings…** in the File menu, beside the check item. The proposal's tap is beside `SetRecordedTracks`, not a generalization of it, for the reason above. Track tags aren't markers, only the Tempo and meter track's. A clip file holds no key, since the clip file code has no key signature message yet.
- Code: PerformanceRecorder.h/.cpp (new), MainWindowPerformance.cpp (new), PlaybackEngine.h/.cpp, MainWindow.xaml, MainWindow.xaml.h, MainWindow.xaml.cpp (start and close), MainWindowPlayback.cpp (the engine gets the tap; echo), MainWindowMixer.cpp (mixer moves), MainWindowArrange.cpp (scene name), AppSettings.h/.cpp, Resources.resw (35 strings). Tests: the new PerformanceRecorderTests (10): the loop unrolled at the beat with a device offset, a jump ending held notes, held notes ended at Stop, tempo changes, markers for a tag, a scene and a transpose change (and the moved note kept), the type 1 track split with names, devices and MIDI 1.0 translation, the clip file keeping MIDI 2.0, the working file round trip, a truncated or lying working file, and file names.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: the transport button's picture next to Record in each theme, the menu item and the button staying in step, the status bar while waiting, while recording and after saving (Open folder, Open as a new sequence, close), the settings dialog and its folder picker, a real set played into a file and opened in another app, and the Finish, Discard and Later dialog after ending the process while recording.

## 69. Update, December 7: chords from the keyboard

Idea 1 of section 66.3. A second use of unit 2's transpose keyboard, built on unit 1's harmony plumbing rather than beside it.

- **The setting.** Set transpose source… has **What the keys do**: Transpose (the default) or Chords. It's `TransposeSourceSettings::KeysDo` (`TransposeKeysDo`), saved in the same `TransposeSource` JSON value as `keysDo`, left at 0 by older settings. The group, channel, Only these keys, When a key takes effect and Stays or While held all apply to Chords too. The no-transpose key and its Learn are turned off in Chords. Try it says "E3: part of a chord", and the Studio setup column says "Chords" in place of the root.
- **Naming the chord (LiveChords.h, no XAML, tested).** `ChordFromKeys` names the keys held with `midiapp::NameChords` from ChordTheory.h, so it knows exactly the chord types the Key and chords row knows: root, type, and the lowest key as the bass when it isn't the root (E G C is C/E). Keys that make no chord exactly, such as C E B♭ with no fifth, are the smallest chord on the lowest key that has them all (C7). One key, or one note name in several octaves, is a `KeyboardChord` with no type: it takes the type of the row's chord where it plays, or major where the row has none (`PlayedChord`).
- **Stays and While held.** `ChordKeyboard` keeps the keys held. Each key down makes the chord from every key held. With Stays, keys going up change nothing, and the next key after all are up starts a new chord. With While held, a key going up makes the chord from the keys still down, and the last one up goes back to the row. The same chord again (a doubled octave, a key let go that doesn't change the name) reports no change, so held block chords aren't struck again for nothing. `TransposeInput::Hear` uses it in Chords instead of `TransposeKeyboard`, keeping the rules for which keys are taken. A key going up is let go of in both, so one pressed before the setting changed isn't held for ever.
- **What reads it (`LiveHarmony`).** Unit 1 passed `int32_t harmonyShift` to `ForEachStrumNote`, `ForEachBlockChordNote`, `ForEachArpeggiatorNote`, `GeneratorInSongKey`, `ClipInSongKey` and `AsPlayed`. Those now take a `LiveHarmony`: the shift, the keyboard's chord with the song tick it started, and `ChordsEndBy`, where the next chord from the keyboard takes over. It converts from an `int32_t`, so unit 1's callers and tests are unchanged. Every place that read `ChordAt` on the row for playing now asks `PlayingChordAt` (the keyboard's chord, or the row's moved by the shift, either ending by `ChordsEndBy`), `NextChordStart` (for Block chords' chord changes) and `HasChordsToRead` (so a sequence with no chords on the row, or no row at all, still plays the keyboard's). The chord from the keyboard isn't moved by the shift: it's what the player holds. `RenderOptions` gains `LiveChord`, `LiveChordStart` and `ChordsEndBy`, and `RenderPass` builds the `LiveHarmony` for each clip. This is every track, not only T tracks.
- **The key.** `PlayingKeyAt` gives the row's key when the row has one. When it has none, it gives the chord's root, natural minor for a chord with a minor third and major otherwise, for everything played while the chord is held. So Song key generators and Follow key clips follow the chord only then. A Song key generator reads its key for the whole piece being rendered, so its pass follows a new chord at once. The generators' memo is keyed by their settings, and Song key writes the key into the settings it renders, so a pass from another chord is never reused.
- **When it plays (PlaybackEngineLiveChords.cpp).** `PlaybackEngine::SetLiveChord(timestamp, chord, rightAway)` works like `SetTransposeAmount`: the key's time, then the transpose settings' When a key takes effect (right away, next beat, next bar), capped at the loop's end. One more rule: it never takes effect inside what's already been handed over (`FurthestRendered`, as launches do), so the new chord's first notes can't be missed. Changes wait in a list at unwrapped ticks and settle into a base after eight beats. `SweepTrack` splits a piece at each change on every track, as it does at transpose changes on T tracks, and `SetLiveChordOptions` puts the chord in effect, where it started (as a song tick in this stretch of playback; a chord from before the loop went round starts again at the loop's start) and where the next one comes in.
- **No stuck notes, no ringing chords.** A note from the Strum, Block chords or the arpeggiator reading the row's chords is marked `ReadsChords` when it's rendered, and its `SoundingNote` keeps the mark. When a change is set, `EndChordNotesAt` moves the queued end of each marked note that hasn't been handed over to where the change takes effect (less the track's lead), never before its start. Since the change is always after what's been handed over, every such note started before it. Pieces rendered before the change but after it was set read chords that end at `ChordsEndBy`. Each note's end still goes to the number its start went to: nothing here changes a number. Going back to the row works the same way, and the row's chord sounding there starts again there (`LiveChordStart` with no chord), so Block chords strike it instead of falling silent until the next chord.
- **Start, Stop and jumps.** As with transpose: a chord played while stopped is the one the next Play starts with, Stop goes back to the row, and a jump keeps the chord playing and starts it again where the jump lands. `PlaybackEngine::LiveChord()` gives the chord in effect now, or the one waiting for Play.
- **What it shows.** The Key and chords row header's second line says "Playing C/E from the keyboard" while one plays, or "Dm from the keyboard at Play" while stopped, named in the row's key (`KeyboardChordName`). `UpdateLiveChordShown` runs with the transport button's update on each frame and rebuilds the headers only when the chord or playing changes. The transport button's drop-down has **Back to the Key and chords row** while the keys make chords; it takes effect right away. Choosing Transpose or No source in Set transpose source goes back to the row too. The headers don't show the row when the sequence has no Key and chords row or it's hidden, so then nothing says the chord; the music still follows it.
- **Record performance.** Each change is a marker in the recording where it takes effect: "Chord C/E", or "Chords from the Key and chords row" for going back (`PerformanceMarkerKind::Chord`, its name filled in by the engine with `KeyboardChordName`, its words from resources in the window). A chord set before Play is a marker at the start.
- **What the code says differs from the proposal.** Play chords (the chords heard from the row) still plays the row as written, because it plays a notes clip made from the row, not the row itself. The keyboard's chord doesn't change the row, so the clip editor's As played outlines (section 62) keep showing the row. Remote control and the Glass layout have nothing new.
- Code: LiveChords.h/.cpp (new), PlaybackEngineLiveChords.cpp (new), MainWindowLiveChords.cpp (new), SequenceRender.h/.cpp, SequenceStrum.h/.cpp, SequenceBlockChords.h/.cpp, SequenceArpeggiator.h/.cpp, HarmonyFollow.h/.cpp, PlaybackEngine.h/.cpp, TransposeSource.h/.cpp, AppSettings.cpp, PerformanceRecorder.h/.cpp (the marker kind), MainWindowPerformance.cpp, MainWindowTranspose.cpp, MainWindowTransposeSource.cpp, MainWindowHarmony.cpp, MainWindow.xaml.h, Resources.resw (10 strings). Tests: the new LiveChordsTests (9): chords named from keys, one key taking the row's type, Stays and While held, the transpose keyboard in Chords, the chord replacing the row until the next one, the key following the chord only with no key on the row, a chord set while stopped (also with no row at all), a chord taking effect at the next bar with the old notes ended there and going back to the row, and Stop going back to the row with the markers recorded.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: What the keys do in Set transpose source, the row header while a chord plays and while stopped, Back to the Key and chords row in the drop-down, and a real keyboard driving Strum, Block chords, an arpeggiator from chords and a Follow key clip while playing.

## 70. Update, December 7: transpose by scale steps

Idea 2 of section 66.3, "Stay in the key". A second way to count live transpose's amount, built into unit 1's engine path, unit 2's settings and unit 4's `LiveHarmony` rather than beside them.

- **The setting.** `LiveTransposeSettings::Mode` (`TransposeMode`, new TransposeSteps.h): `Semitones` (the default) or `ScaleSteps`. It's saved in the `TransposeSource` JSON value as `moveBy`, left at 0 by older settings, so it belongs to the PC like the rest of the transpose source. It's chosen in Set transpose source… (**Move the music by**, radio buttons under the no-transpose key, turned off in Chords) and in the global button's drop-down (a **Move the music by** submenu after When a key takes effect). Both hand it to the engine with `SetTransposeSettings`.
- **The engine keeps the semitones.** The amount the keyboard sets is still the key's distance from the no-transpose key, so `SetTransposeAmount`, Stays, While held, When a key takes effect, Stop, jumps and the 64-change cap are all unit 1's, unchanged. The steps are counted where they're used, in the scale where each note plays, as the proposal asks. So a key pressed in C major can be a different number of steps after the song changes key, and the music always stays in the key it's in.
- **The arithmetic (TransposeSteps.h/.cpp, no XAML, tested).** `TransposeScaleAt` is the Key and chords row's key at a song tick, or C major when there's none. `TransposeStepsForAmount` places the no-transpose key and the pressed key in the scale, each rounded down to the scale step at or below it, and subtracts. `MoveNoteByScaleSteps` places a note the same way, keeps how far above its step it is (a note outside the scale moves with the step below it plus its own offset), moves that many steps, and folds a result past 0 or 127 back by octaves. `ChordMovedByScaleSteps` moves each of a chord's notes (from `ChordIntervals`) and its bass, then finds the chord type with exactly those notes from the moved root, its own type first, so C in C major moved one step is Dm and G7 is Am7. Notes that make no known type keep the type on the moved root. Scales come from `midiapp::ScalePitchClasses`, so pentatonic, blues and chromatic work too; chromatic steps are semitones.
- **Where the engine moves notes.** `MoveForLiveTranspose` moves each note on with `TransposeScaleAt` at the message's tick (a song tick, also for launched clips) instead of `TransposeNoteNumber`. Note offs and per-note messages still take the number their note on was sent as, from the same render or from `m_transposedNotes`, so changing the mode, the amount or the song's key while a note sounds can't leave a stuck note.
- **What reads the row.** `RenderOptions` gains `HarmonyShiftInScaleSteps` and `NoTransposeKey`, and `LiveHarmony` gains `ShiftInScaleSteps` and `NoTransposeKey`. `PlayingChordAt` moves the row's chord by degree, counted in the key where the chord starts, so a chord that crosses a key change stays one chord. The Strum, Block chords and the Arpeggiator from chords read it through unit 4's path and re-voice, and their notes are still marked `SkipsLiveTranspose`. `PlayingKeyAt` doesn't move the key in steps mode, because the music stays in it. So a generator with Song key makes its notes in the written key and isn't marked to skip: the engine moves its notes by steps like any other track's, and Chord tones snaps to the written chord before the move, which lands on the moved chord. Follow key clips were already moved by the engine after following, so they're moved once.
- **With chords from the keyboard.** In Chords mode the keys set no amount, so nothing is moved by steps. A chord from the keyboard is what the player holds and is never moved, by semitones or by steps, as in section 69. The scale is always the row's key or C major, not the keyboard's chord, so the amount reads the same whatever is held.
- **What it shows.** `MainWindow::LiveTransposeAmountLabel` turns an amount into "+5" or, by steps, "+2 steps" ("+1 step"). `LiveTransposeAmountNow` counts the engine's amount in the key at the playhead for the transport button, and `UpdateLiveTransposeButton` rebuilds the headers when that text changes, so the button and a T's tooltip follow a key change. The Key and chords row header says "Playing in C major (+2 steps)", with the written key. Try it says "E3: up 2 steps in C major", counted at the playhead.
- **Record performance.** A new `PerformanceMarkerKind::TransposeSteps` carries the steps at the tick the change takes effect (`PlaybackEngine::TransposeMarker`, also used for the amount at Play). The window writes it as "Transpose +2 steps". The working file reader accepts the new kind; an older reader turns it into plain text, which is what it already holds.
- **What the code says differs from the proposal.** The proposal named no menu for the mode; it's **Move the music by** in the drop-down and the dialog. Play chords plays a notes clip made from the row on a track with T on, so by steps its chords move by step note by note, which is the same as moving the chord by degree.
- Code: TransposeSteps.h/.cpp (new), LiveTranspose.h, LiveChords.h/.cpp, SequenceRender.h/.cpp, PlaybackEngine.h/.cpp, PerformanceRecorder.h/.cpp, AppSettings.cpp, MainWindowTranspose.cpp, MainWindowTransposeSource.cpp, MainWindowPerformance.cpp, MainWindow.xaml.h, Resources.resw (8 strings). Tests: the new TransposeStepsTests (8): keys counted in steps (C major, a key outside the scale rounding down, A minor), notes moved up and down C major and A minor, a note outside the scale keeping its offset, folding at 0 and 127, chords moved by degree (and the row read that way with the key kept), each note counted in the key where it plays across a key change with a note's end matching after the amount and mode change while it sounds, Block chords reading C one step up playing what Dm plays, and the recorded markers.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: Move the music by in the drop-down and in Set transpose source (and turned off in Chords), the button showing "+2 steps" and changing at a key change while playing, the row header and a T's tooltip, Try it, and a real keyboard moving a song with a key change.

## 71. Update, December 7: scenes can launch the next scene by themselves

Idea 3 of section 66.3, "Next scene by itself". Ableton Live calls these follow actions; here a scene has a **Then**.

- **The setting.** `Scene::Then` (`SceneThen` in SequenceModel.h): `Action` (`SceneThenAction`: Nothing, Next, Previous, First, Pick, Random, RandomOther, Stop), `Scene` (the id of the scene Pick launches, so moving scenes doesn't lose it), `Bars` (1 to 64, 8 by default, kept in range by `NormalizeSequence`) and `AfterLongestClip`. It's after `Unknown` in the struct, so code that makes a scene as `{ id, name, unknown }` is unchanged.
- **In the file.** Scene keys, all left out while the action is Nothing: `"then"` (`"next"`, `"previous"`, `"first"`, `"scene"`, `"random"`, `"randomOther"`, `"stop"`), `"thenScene"` for a picked scene, `"thenBars"` when it isn't 8 and `"thenAfterLongestClip": true`. A `"then"` word from a newer version reads as Nothing and the four keys stay in the scene's unknown keys, written back as they were. `Members::Unknown` gained a list of keys already written, so a scene given a Then here never writes a key twice.
- **Which scene, and how long (SceneThen.h/.cpp, no XAML, tested).** `SceneAfter` gives the next scene for each action: Next and Previous go round at the ends, Pick finds the id (a deleted scene goes nowhere), Random takes any scene and Random other any but this one (nowhere with one scene), Stop stops. `TicksForBars` counts bar lines playback crosses with `BarPositionAtTick` and `TickAtBar`, so meter changes count right, and a scene launched part way through a bar counts that bar as its first. With the timeline loop on and playback before its end, the loop's end is a bar line and playback carries on from its start, as `QuantizePoint` treats it; a loop that isn't whole bars makes a short bar. `SceneThenTicks` uses the longest clip in the scene once through when `AfterLongestClip` is on and the scene has a clip, and the bars otherwise. `BarLinesBefore` gives the bars left for the view.
- **Random.** Plain random: the engine draws a number from a `std::minstd_rand` seeded from the clock at each launch. It isn't repeatable. The clip seed rules would need a seed per scene and a pass count, and a different set each night is what a performer asking for random wants anyway.
- **The engine launches it (PlaybackEngineSceneThen.cpp).** `LaunchScene` now remembers the scene by id (`SceneFollow`), where it takes over (the quantize point while playing, or Play's start), and a random draw, and `PlanSceneThenLocked` works out where it goes and the unwrapped tick it's due. Each sweep, `FireSceneThenIfDue` runs before and after `WrapLoopIfDue`. When the due tick is within the look-ahead plus the longest device offset plus two sweeps, it queues every track's launch at exactly that tick (an empty slot stops its track, Stop stops them all), clamped only by what tracks have really handed over, so it can't be late the way `QueueLaunchAt`'s look-ahead clamp could make it. The switch then happens in `SweepTrack` like any launch, which ends each note the track was playing there, so nothing is left stuck. The new scene's Then starts from that tick, so a chain of scenes plays its own form. Everything stays under the engine's one lock; the window only reads.
- **What changes it.** A scene launched by hand (launcher, keyboard, remote control, all through `MainWindow::LaunchScene`) replaces the waiting Then with its own. Launching or stopping one clip doesn't. **Back to timeline** for every track ends it. Stop pauses it; Play and a jump start it again from the start of the music, as they start the launched clips again. An edit (`SetSequence`) or a loop change (`SetSettings`) plans it again from where the scene started, so changing a scene's Then while it plays takes effect at once; deleting the scene ends it.
- **Record performance.** A scene launched by its Then puts the same Scene marker in the recording as one launched by hand, at the tick it takes over, with the scene's name ("Scene: Chorus", or "Scene 2" for one with no name).
- **What the window shows (MainWindowSceneThen.cpp).** Each scene header has a thin `ProgressBar` along its bottom edge and the next scene's name ("→ Chorus", or "→ Stop") between its own name and the play glyph, shown only while that scene counts. The tooltip and help text say "Launch scene 1, Verse. Then Chorus in 3 bars". `UpdateSceneThen` runs with each frame and after `RefreshLaunchViews`; it moves the bar every frame and sets words only when the scene, the next scene or the bars left change.
- **The editor.** The scene header's right-click menu has **Then…** (or "Then: Next scene, after 8 bars…" once it has one), which opens a dialog: Then (the eight choices), Scene (for A scene you pick), After a number of bars with a Bars box, or When its longest clip ends. OK makes one undo step, "Change what a scene does next", through `MakeScenesChange`.
- **For the stage view (unit 8).** `PlaybackEngine::SceneThenState()` returns a `SceneThenView` (SceneThen.h), callable from any thread: the scene launched last (`Scene`, -1 for none), whether its Then is counting while playing, `Stops` or `NextScene`, `BarsLeft` (the bar playing now counted, so 1 in the last bar) and `Progress` from 0 to 1. That's enough for "Chorus, then Bridge in 3 bars".
- **What the code says differs from the proposal.** The unit asked for a progress ring or bar; it's a bar, because a scene header is 32 pixels tall. Stop stops every track rather than the transport, so the bar grid keeps going and the next launch by hand lands in time; stopping the transport at an exact future tick would need the engine to stop rendering ahead, which nothing else does. Remote control has nothing new, as the unit says.
- Code: SceneThen.h/.cpp (new), PlaybackEngineSceneThen.cpp (new), MainWindowSceneThen.cpp (new), SequenceModel.h/.cpp, SequenceSerializer.cpp, PlaybackEngine.h/.cpp, MainWindowArrange.cpp (the menu item and the header parts), MainWindowLaunchState.cpp, MainWindow.xaml.cpp, MainWindow.xaml.h, Resources.resw (27 strings). Tests: the new SceneThenTests (8): each action's next scene with the wrap at both ends, a deleted pick and Random other; bars across a 4/4 to 3/4 change and part way through a bar; bars around a loop of two bars and of a bar and a half; the longest clip; the next scene's first note exactly on its bar line, the bars left and progress, and both scene markers in a recorded performance; a launch by hand replacing the waiting Then; Stop ending the held note on the bar with playback running on; and the file round trip, with a newer Then word kept.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: the Then… menu item and its summary, the editor (the Scene list turning on only for A scene you pick, Bars only for After a number of bars), the progress bar and the next scene's name on a header in each theme and style (Tactile scene keys especially), the tooltip, and a chain of scenes playing through with Record performance on.

## 72. Update, December 7: live knobs, Freeze and New seed for generators

Idea 4 of section 66.3. A controller's knob or slider, learned for a generator setting, moves it while the music plays; Freeze keeps a generator on the pass it's playing; New seed rolls the seed.

- **A general core (LiveControls.h/.cpp, no XAML, tested).** A setting is a target id and a `LiveControlRange` of whole numbers, so anything can be made learnable, not only generator panels (unit 10's Intensity and Variation can add their own targets). `ControllerMapping` (SequenceModel.h, beside `EndpointRef`, which moved up so the generator settings can use it) keeps the target, where the controller comes from (a device by name and id, or `Remote` for the sequencer's own remote control endpoint), the group, the channel and the controller number. `ControllerIn` reads a MIDI 1.0 controller (type 2, 7-bit value) and a MIDI 2.0 one (type 4, 32-bit value). `ScaleController` splits the travel into equal parts, one per value, so the bottom is the minimum and the top the maximum for both widths, and a MIDI 1.0 value made into a MIDI 2.0 one by shifting lands on the same value. `MappingHears` matches source kind, group, channel and number; the window matches the device by its id. `SetMapping` replaces a target's mapping, `ForgetMapping` removes it, and `NormalizeMappings` drops empty or over-long targets, a second mapping for a target, and anything past 32.
- **The generator settings (GeneratorControls.h/.cpp, tested).** Ids saved in files: `busy` (chance melody, Evolve, infinity series, 0 to 100), `density` (Life and Life drums, 1 to 90), `lifeRule` (three choices), `mutations` (Evolve, 1 to 4), `rate` (the header's step, every type; counted from the slowest so turning up plays faster, with the arpeggiator's chip speeds), `blockRhythm` (five choices), `strumShape` (five choices), `key` (0 to 11, for the types `GeneratorUsesKey` names; it turns Song key off, since the controller picks the key) and `octave` (the range's octave, keeping its width and note names, up to the highest octave that still fits under 127). `GeneratorControlRange` says whether a type has a setting; `SetGeneratorControl` writes a value and says whether anything changed. `GeneratorStepChoices` is the header's list, which the window now uses too.
- **Saved on the clip.** `GeneratorSettings::Controllers`, at most one mapping per setting, written as the generator's `"controllers"` array, left out when empty: `{ "target": "busy", "endpoint": { "name": ..., "id": ... }, "group": 0, "channel": 0, "number": 74 }`, or `"remote": true` in place of the endpoint. The reader skips (and counts) anything that isn't an object, has no target or one longer than 64, or has a number outside 0 to 127, then normalizes. Learn and Forget are undo steps through `MakeClipGeneratorChange` ("Learn controller", "Forget controller"). `SameGeneratorSettings` compares the mappings; the generator fingerprint doesn't, since they change nothing played.
- **Learn (MainWindowLiveControls.cpp).** `AttachControllerMenu` gives a control a `MenuFlyout`, filled as it opens for the clip the editor shows: the controller learned ("Controller 74 on channel 1 of KeyStep", or "No controller learned"), **Learn controller** and **Forget controller**. It's on the chance melody's How busy and key, Evolve's How busy row and mutations, the infinity series' How busy, Life's density and rule, the header's Each step, Block chords' rhythm strip, the Strum's shapes, and Key and range's key and range keyboard (whose press now ignores the right button, so it doesn't start a drag). Learn follows unit 2's pattern: every device that sends (at most 64) is opened, and the remote control is listened to when it's on; the first controller message wins; the status bar says what to do; Esc (a `PreviewKeyDown` on the root, only while listening) stops it, and it stops by itself after 30 seconds. The service's thread only takes the token under `m_inputLock` and queues `ControllerLearned` to the UI thread, which makes the mapping with the device's name from the directory.
- **Moving a setting.** `OnSourceMessage` checks controller Learn, then the learned controllers, right after the transpose source, so a controller that's taken isn't echoed, recorded or given to an arpeggiator. The routes (clip, mapping, resolved device id) are rebuilt by `UpdateLiveControlRoutes` from `Publish` and `UpdateEchoRoutes`, and `PrepareConnectionsAsync` opens each mapped device on its group. On the service's thread, a move only replaces the newest waiting value for its clip and setting (at most 256 wait) and queues one `ApplyLiveControls`. The remote control's messages come to `HearRemoteControls` on the UI thread before its own map, so a learned remote controller wins over the map. `ApplyLiveControls` scales each value, sets it, normalizes and refreshes the clip's drawn notes, straight into the sequence, without an undo step.
- **When the engine hears it.** At most every 100 ms (`CatchUpLiveControls`, on a 50 ms timer while anything waits), the engine gets a new snapshot through `SetSequence`, the timeline redraws, and the generator's header and panel rebuild if the editor shows the clip. The engine plays the new setting from the next piece it renders, so within the look-ahead plus the catch-up, and a pass worked out from settings (the section 28 generators' memo is keyed by their fingerprint) is worked out again. Every note handed over keeps the note off queued with it, and `SetSequence` already keeps notes sounding when a track's destination is unchanged, so no note can be left on. The proposal's "next pass or next step" is next step.
- **One undo step.** The unit left the timing open; it's at Stop, or at the next edit. `m_controlEdits` keeps each moved clip's generator from before the first move and as the last move left it. They become one step, "Controller moves", when playback stops (`Stop` calls `CommitLiveControlEdit`), when anything else is edited, undone or redone, and, while stopped, once no move has come for a second. For the second case, `UndoStack` gained `SetBeforeEdit`: a hook it calls (once, not again from inside itself) before `Commit`, `ApplyAndCommit`, `Undo` and `Redo`, so the moves land on the history before whatever comes next, and Undo takes them back first, as the mixer's waiting edit does. A new or opened sequence drops what's waiting (`ForgetLiveControls`).
- **Freeze (PlaybackEngineFreeze.cpp).** `FrozenPasses` (GeneratorControls.h) keeps frozen clip ids, each with the pass it's pinned to, at most 256. `RenderOptions::Frozen` is set only by playback, and `RenderPass` asks `PassToPlay` for a generator clip's pass: the first pass rendered after Freeze is pinned and played from then on, wherever the placement or launched clip is. A pass is worked out from the settings, the seed and the pass number, so the same number plays the same notes, and moving a setting while frozen changes that pass. `PlaybackEngine::SetGeneratorFrozen`, `IsGeneratorFrozen`, `FrozenPass` and `ThawAllGenerators` take the engine's one lock. Stop doesn't thaw; a new sequence does. The editor shows the frozen pass. A generator that keeps listening still hears its source live, so its frozen pass can change when the source does.
- **The buttons.** **Freeze** is a toggle after Each pass in the generator's header, shown when the generator changes each pass. **New seed** was already there, beside the seed (`VaryPattern`); its undo step is now named "New seed" for a generator.
- **Remote control.** Controller 24 on a track's channel freezes the generators the track plays now: a launched generator clip, or every generator clip on its timeline (64 and up is on). The feedback sends 24 back per track, on when any of them is frozen. The Glass layout the sequencer writes has no Freeze button yet.
- **What the code says differs from the proposal.** The proposal said "any generator setting"; the unit's starting list is what's built, and the chance melody's range has no octave control (its range is two number boxes, whose own menus would be lost). Learn listens to every device that sends rather than only the ones the sequence opens, as Set transpose source's Learn does.
- Code: LiveControls.h/.cpp, GeneratorControls.h/.cpp, PlaybackEngineFreeze.cpp, MainWindowLiveControls.cpp (all new), SequenceModel.h, SequenceSerializer.cpp, SequenceGenerator.cpp, GeneratorKinds.cpp, SequenceRender.h/.cpp, SequenceUndo.h/.cpp, PlaybackEngine.h/.cpp, RemoteControl.h/.cpp, MainWindow.xaml, MainWindow.xaml.h, MainWindow.xaml.cpp, MainWindowPlayback.cpp, MainWindowRemote.cpp, MainWindowDocument.cpp, MainWindowGenerator.cpp, MainWindowGeneratorKit.cpp, MainWindowLife.cpp, MainWindowEvolve.cpp, MainWindowStreams.cpp, MainWindowBlockChordsPlays.cpp, MainWindowStrumCurve.cpp, MainWindowPattern.cpp, Resources.resw (28 strings). Tests: the new LiveControlsTests (9): controllers read and scaled to each kind of setting; 7-bit and 32-bit agreeing on every MIDI 1.0 value; the octave, key and choices staying in range; mappings learned, heard, replaced, forgotten and capped; the file round trip with hostile mappings left out; Freeze repeating the first pass and a pass frozen part way; settings changed, frozen and thawed while playing with every note ended; moves becoming one undo step before the next edit and before Undo; and controller 24 on the remote control map. RemoteControlTests' full feedback count grew by the new switch.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: the right-click menu on each control (on the chance melody's slider and key, Life's and Evolve's chip rows, the Block chords strip, the Strum shapes, the range keyboard and the header's step), Shift+F10 on each, Learn with a real MIDI 1.0 and MIDI 2.0 controller and from the remote control, Esc and the 30 second stop, a knob moving each setting while playing with the panel following, the undo step at Stop and while stopped, and the Freeze button's look in each theme.

## 73. Update, December 7: the stage view

Idea 5 of section 66.3. A view of the whole window for playing live: the scenes as big pads, and what a performer needs to read from a few feet away.

- **Opening it.** **Stage view** in the File menu (after Remote control…, showing F11), a **Stage** button at the start of the transport's right side, and F11, a window shortcut added in `InitializeKeyboard`. Esc, F11 or the arrow button at its top left leaves. It's window state, not saved.
- **An overlay, not a window (MainWindowStage.cpp).** `BuildStageView` makes a `Grid` the first time it's needed and adds it to `RootGrid` over rows 1 to 4 (Z index 10). Showing it collapses `TransportBar`, `ArrangeGrid`, `EditorPanel` and `StatusBar`, so Tab, a screen reader and the pointer find only the stage; leaving puts them back, with the editor's own rule (`MixerShown()` or a clip open). The title bar stays. The overlay's background is transparent but hit-testable, so the window's backdrop and the style's surface show through and the stage has the theme's colors. `TabFocusNavigation` is Cycle and its landmark type is Main.
- **Regions, top to bottom.** (1) The transport strip: leave, Play (a toggle, checked while playing), Stop, Record performance (a toggle with a record dot and the status bar's own words, "Recording performance 03:12", or "Record performance"), and Transpose (a toggle for the sequence's live transpose switch, "Transpose +5", "Transpose +2 steps", "Transpose off", dimmed while an amount waits for Play, as the transport's button is); at the right the tempo ("120.00 BPM") and the bar and beat ("12.3"). (2) The headline: the scene playing in 64-point type, what its Then does next under it ("then Bridge in 3 bars"), and a progress bar; at the right, the chord from the keyboard (unit 4) in 56-point type with "Chord from the keyboard", or "Chord for the next Play" while stopped. (3) The pads in a `ScrollViewer`, and the side panel. (4) The effects strip.
- **Places for later units.** `StageEffectsStrip()` is a centered horizontal `StackPanel` under the pads, for unit 9's hold-to-use effects. `StageSidePanel()` is a 280-wide vertical `StackPanel` at the right of the pads, for unit 10's Intensity and Variation, unit 14's place in the setlist and unit 15's performance states. Both make the stage view if it isn't made yet, so they can be filled at startup, and both are hidden while empty: call `UpdateStageSlots()` after adding or removing children (`UpdateStageView` calls it too). Give each control an `AutomationProperties.Name` and a tooltip, and size it like the strip's buttons (at least 64 by 56) so it works by touch. A control that changes with playback can refresh from `UpdateStageView`, which runs every frame while playing.
- **Pad sizes (StageView.h, no XAML, tested).** `StagePadsFor(count, width, height, gap)` tries each number of columns and keeps the one whose cell holds the biggest 4 by 3 pad, with pads at least 140 by 96 and at most 520 by 340, never taller than wide or more than twice as wide as tall, and a 12 pixel gap. When they can't all fit, it uses as many columns as fit at the smallest width and the grid scrolls up and down. `LayOutStagePads` runs it on the scroller's size, sets the grid's columns and rows in pixels, and grows the scene name's type with the pad (18 to 48 points).
- **Which scene is which (`StageScenesFrom`, tested).** From `PlaybackEngine::SceneThenState()` (unit 6), whether playback runs, the slots `LaunchState()` says tracks are waiting to switch to, and the scene that was playing before. A launched scene a track is still waiting for is **Starting**, and the one before it stays **Playing**, because that's what's heard. **Next** is where the Then goes; a Then that stops says "then stop in 2 bars". While stopped, the scene launched last is **Ready**: what Play carries on with. Nothing launched says "Playing the timeline" or, stopped, "Tap a scene to start". A scene past the end (deleted) is none.
- **Pads.** Each is a `Button` (tag `StagePad`) holding a `Border` with the scene's number, its state in words, its name, and a progress bar shown while its Then counts. A tap calls `LaunchScene`, so the Launch quantize, the scene's Then and Record performance's scene marker all work as from the launcher. The name and tooltip are the scene header's ("Launch scene 2, Chorus"), and `ItemStatus` is the state word. Colors: the palette's `Play` for Playing (30% fill, 3 px edge), Starting and Ready (10% fill), `Accent` for Next, and `Text` at 6% with `Divider` for the rest. In high contrast (`AccessibilitySettings`), the system's ButtonFace and ButtonText, and Highlight and HighlightText for the scene playing, with Highlight edges for Starting (4 px) and Next (2 px). The state is in words too, so color is never the only sign.
- **Keeping it current.** `UpdateStageView` returns at once while the stage is hidden, and sets text and styles only when they change. It's called from `UpdateDisplays` (each frame while playing, and when the playhead moves while stopped), `UpdateTransport` (Play, Stop, launches through `RefreshLaunchViews`), `UpdateLiveTransposeButton` (a transpose key or chord while stopped), `UpdatePerformanceStatus` (the recording's clock, every 250 ms) and `RebuildSceneHeaders`. It makes the pads again when a scene is added, removed or renamed, a sequence is opened, or the palette's colors change (a theme or style change), and a pad with the focus keeps it. If something shows the editor under the stage, it's collapsed again.
- **Keys (KeyRouting.h).** A new `FocusedPart::StagePad` takes Space, so Space on a pad launches it (as Enter does, both the button's own), and Space with no pad focused plays and stops through the window's shortcut. The overlay's `PreviewKeyDown` handles Esc and the arrow keys; `StagePadAfterMove` (tested) moves along a row and on to the next, by a row up or down, stopping at the edges, and from the row above a short last row to its last pad. While the stage shows, `StageKeepsShortcut` lets only Space, Home, End, Page Up, Page Down, L, R, T and F11 through `OnKeyboardAccelerator`; editing keys (Delete, Ctrl+Z, Ctrl+V, Ctrl+D, Ctrl+T and the rest) do nothing, so nothing hidden is changed by a stray key.
- **What the code says differs from the proposal.** The unit said View > Stage view; the sequencer has no View menu, so it's in the File menu, plus the transport button. Status bar messages (`ShowMessage`) aren't shown in the stage view; they're in the status bar when it's left. Remote control and the Glass layout have nothing new.
- Code: StageView.h/.cpp and MainWindowStage.cpp (new), KeyRouting.h, MainWindowKeyRouting.cpp, MainWindow.xaml (menu item and button), MainWindow.xaml.h, MainWindow.xaml.cpp (F11 and the shortcut filter), MainWindowPlayback.cpp, MainWindowTranspose.cpp, MainWindowPerformance.cpp, MainWindowArrange.cpp (one call each), Resources.resw (37 strings). Tests: the new StageViewTests (4): pads filling the space near 4 by 3 with the size caps and empty or unusable space; many pads scrolling at the smallest size, and a space narrower than one pad; Playing, Starting, Next, a Then that stops, Ready while stopped and a deleted scene; and the arrow keys at the edges and a short last row. KeyRoutingTests gained one for the pad's Space.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: the layout at the app's default size and full screen on a big monitor, in each theme and style and in high contrast (the pads' colors, the transparent overlay over Mica and the material styles), touch on the pads, the arrow keys, Enter and Space on a pad and Space off one, Esc and F11 both ways, Tab staying inside the stage, a chain of scenes with Thens showing Starting, Playing and Next, the chord from the keyboard, Record performance and Transpose staying in step with the transport's buttons after leaving, the timeline and editor coming back as they were, and Narrator reading the pads' names and states.

## 74. Update, December 7: performance effects

Idea 6 of section 66.3. Buttons held to repeat a slice, play at half time or play a fill.

- **Which tracks.** Repeat and Half time change tracks with **T** on (`Track::Transpose`), whether or not the sequence's live transpose button is on. T is the switch the unit asked for, and a performer who wants a drum track to stutter turns on its T; with no key pressed it moves nothing. **Fill** changes every track, not only T tracks: drum tracks usually have T off (section 66 says why), and only patterns with Fill or Not fill steps sound different, so a separate switch would add nothing. A per-track effects switch wasn't added.
- **Which are held (PerformanceEffects.h/.cpp, no XAML, tested).** `PerformanceEffect` is the five buttons in order (Repeat 1/4, 1/8, 1/16, Half time, Fill). `EffectsHeld` keeps, per button, a bit for each place holding it (`EffectSource`: Stage, Transport, Remote, Latch) and the order buttons were first pressed. `Now()` is an `EffectsNow`: the time effect pressed last that's still held (`TimeEffect`), and Fill. A button held from two places is let go when both let go.
- **When a change takes effect.** `PlaybackEngine::SetPerformanceEffects` (PlaybackEngineEffects.cpp) puts a change in a list at an unwrapped tick from `QuantizePoint`, so never inside what's been handed over: Repeat on its slice's grid, Half time on the beat, and letting go and Fill at the next sixteenth note. Time effects and Fill have separate lists, so a quick Fill doesn't wipe out a repeat that's waiting for its beat. A change still waiting is replaced by a later one at or before it, so a button let go before its effect started never starts. At most 64 wait; the oldest settle into the base. While stopped, only Fill is kept, for the next Play; Start and Stop clear the rest (`ResetEffectsLocked`).
- **A cut, like a launch.** In `SweepTrack`, a change of time effect on a T track ends the stretch there (`NextTimeEffectChange`), with note ends clamped there, and the next stretch starts with `StartEffectRunIfDue`: if the track's `TrackEffectRun` differs from what's wanted there (the change, or T turned on or off), every note the track queued that hasn't been handed over ends there (`EndTrackNotesAt`), and the run starts with its anchor there. Lanes send where they are again. A launch at the same tick goes first. Fill changes only split pieces (`NextFillChange`), since a fill doesn't cut notes.
- **Repeat.** Each T track keeps what it played lately (`KeepEffectPlayed`: the last two beats, at most 4,096 messages, unwrapped ticks, before live transpose). At the run's start, `CaptureRepeatSlice` takes the slice before the anchor: messages in it, each note with its end (paired oldest first on group, channel and number), cut at the slice's end, and notes that started before it left out. `ReplayRepeatSlice` plays it every slice from the anchor, each start with its end in the same messages, as a render gives them. What a repeat plays is kept too, so holding 1/8 then 1/16 repeats the 1/16 of the repeat. The music is still rendered underneath and thrown away, so an arpeggiator playing held keys keeps its place (and the window still sends those keys to it), and generators carry on.
- **Half time.** `HalfTimeSource` gives the source range for an output range (source tick t plays at anchor + 2(t − anchor), rounded so back-to-back ranges meet exactly), and `RenderUnwrapped` renders it: a launched clip through `RenderMode`, the timeline through each stretch of playback the range was in (`m_history` and the current segment), so a loop that went round plays as it was heard. Note lengths double. A launch during Half time re-anchors the run where it takes over (`ReanchorEffect`), so the new clip plays from its start. Let go, the track carries on from where the song is then.
- **Fill.** `RenderOptions::Fill` goes to `ForEachPatternNote`'s new `fill` argument, which hands `FillPassOf(pass, FillEvery)` (the fill pass of the cycle) to the Fill and Not fill conditions only, so lanes of other lengths, chance and the other conditions are unchanged.
- **No stuck notes.** Every note an effect plays comes with its end from the same render, ends are only ever moved earlier, and live transpose moves effect output after it like anything else, so each end still goes to the number its start was sent as. Stop ends everything as before.
- **Record performance.** The effects' messages go through `SendRendered` and the note-off handover, so the tap records them as heard. A new `PerformanceMarkerKind::Effect` (Amount is the `PerformanceEffect`) is put in where each effect starts ("Repeat 1/8", "Half time", "Fill"), waiting with the other markers and dropped with its change if it never starts; Fill held at Play is a marker at the start. The working file reader accepts the new kind.
- **The window (MainWindowEffects.cpp).** `MakeEffectButton` makes a `Button` per effect: in the stage view's `StageEffectsStrip()` (filled at the end of `BuildStageView`, then `UpdateStageSlots()`; 112 by 56 at least), and in a `Flyout` from the new **Effects** button after the live transpose drop-down in the transport (`OnEffectsClick`). The pointer holds it (`AddHandler` with handled events, for pressed, released, canceled and capture lost); Space or Enter hold it in `PreviewKeyDown`/`PreviewKeyUp`, handled so they never click, and focus leaving lets a key hold go (a finger's doesn't, so two fingers can hold two buttons). A `Click` that isn't the pointer's own (none held, none let go in the last 500 ms) is a screen reader's Invoke and latches the effect until invoked again or Stop. The tag `EffectButton` makes Space the button's (`MainWindowKeyRouting.cpp`). A held effect gives every button for it an accent edge and the item status "On"; the style isn't changed, because re-templating a pressed button would lose the pointer. The flyout closing lets go of what it held.
- **Remote control.** Notes 103 to 107 on the sequence's channel are the five effects: a note on holds, a note off or a note on at velocity 0 lets go (`RemoteAction::Effect`, `RemoteCommand::Effect`). A note off anywhere else still does nothing. The feedback lights each note while its effect is held (`RemoteState::Effects`), and turning remote control off lets go of what it held. The Remote control dialog's map text says so. The Glass layout the sequencer writes has no effect buttons yet.
- **What the code says differs from the proposal.** The unit asked for a repeat of "the last slice of what it played"; it's the slice before the effect starts, kept for as long as it's held, not taken again each slice. Keyboard: none, as the unit says. A generator that listens to a T track hears the music underneath a repeat, not the repeat.
- Code: PerformanceEffects.h/.cpp, PlaybackEngineEffects.cpp and MainWindowEffects.cpp (new), PlaybackEngine.h/.cpp, SequenceRender.h/.cpp, SequencePattern.h/.cpp, SequencePatternDynamics.h/.cpp, PerformanceRecorder.h/.cpp, RemoteControl.h/.cpp, MainWindow.xaml (the Effects button), MainWindow.xaml.h, MainWindowStage.cpp, MainWindowPlayback.cpp, MainWindowRemote.cpp, MainWindowPerformance.cpp, MainWindowKeyRouting.cpp, Resources.resw (14 strings, one changed). Tests: the new PerformanceEffectsTests (6): buttons held from several places; a slice kept and played again in pieces as in one go, and half time ranges meeting; Repeat 1/8 and 1/16 playing the slice from the grid, a note cut where 1/16 starts part way through it, the music carrying on where it is when let go, every note end matching its start, Stop during a repeat, and the markers and repeated notes in a recorded performance; Half time at half speed with doubled lengths, the note sounding at its start cut, a note cut at the release before the same note plays again, and Stop; Fill held before Play and let go; and the remote control notes and their light. RemoteControlTests' full feedback count grew by the five effect notes.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: the strip under the pads at the app's default size and full screen, the Effects button and its pop-up, holding with the mouse, touch (two fingers on two buttons) and Space or Enter, the accent edge in each theme and in high contrast, Narrator's Invoke latching and Stop turning it off, a remote control surface holding a note, and how a repeat, a roll and half time sound on real devices.

## 75. Update, December 8: Intensity and Variation

Idea 7 of section 66.3. Two controls for the whole sequence, so an arrangement can build and drop with one hand.

- **The settings (SequenceModel.h).** `Sequence::Intensity` (0 to 150, percent) and `Sequence::Variation` (0 to 200), both 100 by default, written as `"intensity"` and `"variation"` and left out at 100, read with their ranges as caps. Like the live transpose button, they're kept in the file but aren't edits to undo: `SequenceControlsChanged` marks the sequence changed and starts the autosave timer. `Track::FollowsIntensity` (`"followsIntensity": false` when off, never written for a folder) and `GeneratorSettings::FollowsVariation` (`"followsVariation": false` when off) are on by default, so every track and generator follows until it's turned off; the unit's "default on for tracks with notes" is every track, since only note ons change. Both are undo steps ("Follow Intensity", "Don't follow Intensity", and the same for Variation). `SameGeneratorSettings` compares `FollowsVariation`.
- **The arithmetic (Intensity.h/.cpp, no XAML, tested).** `ScaleNoteVelocity` scales a note on's velocity by a percent, rounded: a MIDI 1.0 one's 7 bits (1 to 127) and a MIDI 2.0 one's 16 (1 to 65535), attribute kept. It never makes a velocity 0, and leaves a note on that already has velocity 0 (a MIDI 1.0 note off), note offs and everything else alone. `VaryGenerator` scales How busy (chance melody, Evolve, infinity series, 0 to 100), Life's and Life drums' density (1 to 90) and each Euclidean ring's chance (0 to 100); `GeneratorVaries` says whether a type has one. `ApplyVariation` varies every generator clip that follows, by the sequence's Variation.
- **Intensity in the engine.** `PlaybackEngine::SetIntensity` (any thread, under the one lock) and `SetSequence` (from the sequence) set `m_intensity`. `SendRendered` scales each note on of a track with `FollowsIntensity` after `ApplyDestination` and before it's sent, so Record performance's tap gets the velocities as heard. A note's end keeps its number, so a change while a note is held, Stop, a loop and a launch end notes as before. The effects' repeats are kept before this and scaled when they're sent again, so once. A MIDI 1.0 device gets at least velocity 1 from the translation that was already there. Echo of armed tracks, which the window sends, is left as played, like live transpose's decision 4.
- **Variation in the copy the engine plays.** `PlayableSequence` runs `ApplyVariation` on its copy when Variation isn't 100, so a generator plays varied from the next piece the engine renders, and its memo (keyed by its settings) works the new pass out. The editor's drawn notes and panels show the generator's own settings. While Variation moves, `SetVariation` starts a 100 ms one-shot timer, and `CatchUpVariation` hands the engine a new copy, so a fast slider sends at most ten copies a second.
- **The controls (MainWindowIntensity.cpp).** `MakeIntensityControl` makes a `Slider` (1% steps, 10% for Page Up and Page Down) with its name and the amount ("120%"), its tooltip saying the range, double-click for 100% and right-click to learn. In the mixer, `MakeMixerIntensityStrip` puts the two upright at the end of the strips (`RebuildMixer`; they're made again with the strips). In the stage view, `FillStageIntensity` puts them first in `StageSidePanel()` as cards with 18 and 36 point type and a 56 pixel tall slider, then calls `UpdateStageSlots()`; it's called at the end of `BuildStageView`. `m_intensityViews` holds every slider, and `UpdateIntensityControls` (from each change and from `Publish`, so an opened sequence shows its own) sets them with `m_showingIntensity` up so setting one isn't taken for a move. A slider with the focus keeps Home, End and the Page keys (`FocusedPart::PageKeys`), in the stage view too.
- **Who follows.** The mixer strip has a fifth flag, **I**, after T (the flags are 20 wide with 2 between, down from 22 and 3, to fit five in the strip). `ToggleTrackFlag` passes `I` to `SetTrackFollowsIntensity`, and `RefreshMixer` keeps it current. Track setup has **Follow Intensity**, a `ToggleSwitch` after Playback offset (`OnFollowsIntensityToggled`, set in `RefreshInspector`). The generator's header has a **Variation** toggle after Freeze (`OnGeneratorVariationClick`), shown for the types `GeneratorVaries` names, and updated with `UpdateFreezeButton`.
- **Learning a controller.** Unit 7's core fits as it is: a target id and a `LiveControlRange`. `SequenceControlRange` gives the ranges for the ids `intensity` and `variation`, and `Sequence::Controllers` keeps their mappings, written as the root's `"controllers"` array in the same form as a generator's, read and normalized the same way (a target this version doesn't know is kept, and does nothing). In MainWindowLiveControls.cpp, an empty clip id means the sequence: `AttachControllerMenu` reads the sequence's mappings for these targets, `StartControllerLearn`, `ControllerLearned` and `ForgetController` work on them (undo steps through the new `MakeSequenceControllersChange`, "Learn controller" and "Forget controller"), `UpdateLiveControlRoutes` and `LiveControlSources` add them with no clip, and `ApplyLiveControls` passes a move to `SetSequenceControl`, without the generator's "Controller moves" step.
- **A 7-bit controller over more than 128 values.** Unit 7's `ScaleController` split a 7-bit controller's travel into equal parts, which is right for 128 values or fewer, but over 151 or 201 values the top gave 149% and 199%. Now, for more than 128 values, a 7-bit value is spread from the bottom to the top (rounded), and a 32-bit one is unchanged. Settings with 128 values or fewer, every generator setting so far, are unchanged. `ControllerPosition` is the way back, for feedback: for any value a 7-bit controller can give, scaling its position gives the same value, so a motorized fader isn't pushed somewhere else.
- **Remote control.** RemoteControl.h checked: controller 24 is Freeze on a track's channel (unit 7), and controllers on channel 16 did nothing, so 24 and 25 on channel 16 of group 1 are free and are now Intensity and Variation (`RemoteControllerIntensity`, `RemoteControllerVariation`, `RemoteAction::Intensity` and `Variation`). `RemoteCommand` gained `Value` and `Wide`: a MIDI 1.0 controller's 7 bits or a MIDI 2.0 one's 32, scaled with `ScaleController` by `OnRemoteMessage`. A learned remote controller is heard first, as before. `RemoteState` gained `Intensity` and `Variation`, each `ControllerPosition`, sent back as controllers 24 and 25 when they change. The Remote control dialog's map text says so. The Glass layout the sequencer writes has no faders for them yet.
- **What the code says differs from the proposal.** The unit said "in the mixer strip / track setup" for the switch; it's both. It said "for chosen generators" without saying where they're chosen; it's a switch in the generator's header, on for every generator. Variation scales chance and density, as the unit says, and not Keep, which is the opposite of variation and would need a second rule. Keyboard: no new keys, as the slider's own keys work.
- Code: Intensity.h/.cpp and MainWindowIntensity.cpp (new), SequenceModel.h, SequenceSerializer.cpp, SequenceEdits.h/.cpp, GeneratorKinds.cpp, LiveControls.h/.cpp, PlaybackEngine.h/.cpp, RemoteControl.h/.cpp, MainWindow.xaml (the Variation toggle and the Follow Intensity switch), MainWindow.xaml.h, MainWindowLiveControls.cpp, MainWindowChordPlayback.cpp (`PlayableSequence`), MainWindowMixer.cpp, MainWindowMixerStrip.cpp, MainWindowArrange.cpp, MainWindowTrack.cpp, MainWindowStage.cpp, MainWindowRemote.cpp, MainWindowDocument.cpp (one call in `Publish`), Resources.resw (18 strings, one changed). Tests: the new IntensityTests (6): velocities scaled for MIDI 1.0 and 2.0, never to 0 and capped, note offs and a MIDI 1.0 note on at 0 left alone; generators varied in their ranges and only those that follow; a 7-bit controller reaching 150% and 200% and every position landing back on its value; the engine scaling only the track that follows, turned up part way with every note ended, and Record performance keeping the velocities as heard; the file round trip with defaults left out and out-of-range values capped; and controllers 24 and 25 on channel 16 (24 on a track's channel still Freeze) with their feedback. RemoteControlTests' full feedback count grew by the two controllers.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: the mixer's Intensity and Variation strip beside the custom strips in each theme (it uses the standard slider, not the mixer's own fader look), the five flags fitting in a strip, the stage view's side panel at the app's default size and full screen, touch on the sliders, double-click for 100%, the right-click menu and Learn with a real controller and from the remote control, the Follow Intensity switch in Track setup, the Variation toggle in the generator's header, and how Intensity and Variation sound on real devices while playing.

## 76. Update, December 8: momentary mute and solo, and mute groups

Idea 8 of section 66.3. Hold M or S to mute or solo only while it's held, and mute groups where unmuting one track mutes the others.

- **The rules (MuteGroups.h/.cpp, no XAML, tested).** `Track::MuteGroup` is 0 for none or 1 to 8 for A to H, written as `"muteGroup": "A"` and left out at none; anything else read is none (`MuteGroupFromLetter`), and older files load unchanged. `SetTrackMuted` sets a track's mute and, when it unmutes a track in a group, mutes every other track in that group, folders and tracks inside folders included. `ToggleTrackFlag` uses it for M, so a click on a header or a strip, and remote controller 20, all apply the group, as one undo step named as before ("Unmute"). Changing a track's group is its own undo step ("Mute group"). Setting a group never mutes anything by itself: only an unmute does.
- **Holds.** `HeldSwitches` keeps, per track, a bit for each place holding it (`MomentarySource`: Header, Mixer, Remote), so a switch held from two places is let go when both let go. `HeldMuteSolo` gives the tracks a hold changes and what to: a held switch flips the track's own mute or solo, so holding a muted track's M plays it, and a held mute that unmutes a grouped track mutes the rest of the group that isn't held itself. `ApplyMuteSolo` puts that on a copy's tracks. The unit said "on while held"; it's "the other way while held", so the same press works on a track that's muted and one that isn't, and mute groups can be auditioned by holding.
- **Live only.** A hold never touches `m_doc`. `PlayableSequence` (MainWindowChordPlayback.cpp) applies `HeldMuteSolo` to the copy the engine plays, and `HoldTrackFlag` hands the engine a new copy at each change, so the engine's own mute path does the rest: it's heard one look-ahead later, notes already handed over end as they were queued, and lanes send where they are when a track comes back, as for a click. No engine change.
- **Click or hold (MomentaryPress).** A press held `MomentaryHoldMilliseconds` (300) becomes a hold, once; letting go then is `LetGo`, earlier it's `Click`. `Cancel` (focus gone, button gone) lets a hold go and never clicks.
- **The buttons (MainWindowMuteGroups.cpp).** `AttachMomentaryFlag` gives an M or S `ToggleButton` its handlers; the header's `makeFlag` (MainWindowArrange.cpp) and the mixer strip's (MainWindowMixerStrip.cpp, which now registers no Click for M and S) call it. The pointer is heard with `AddHandler` for handled events (pressed, released, canceled, capture lost), a right mouse button ignored. A `DispatcherQueueTimer`, made on the first press, turns it into a hold, and starts again for the rest if it comes early. A short pointer press is left to the button's own Click, which `ClickTrackFlag` turns into `ToggleTrackFlag` with the opposite of what's saved, whatever a hold shows. At the end of a hold the button clicks itself; that Click is put back (`SwallowClick`, set at the release and cleared by a low-priority queued call, so it doesn't matter whether the Click or the release handler runs first), so a hold is never an undo step. Space and Enter are handled in `PreviewKeyDown`/`PreviewKeyUp`, so a short press clicks once and a held key holds without repeating; focus leaving lets a key's hold go, a finger's doesn't. A button unloaded while held (the header row or the mixer made again) lets go. The tag `MomentaryFlag` gives Space to the focused button (MainWindowKeyRouting.cpp), as the effect buttons have it. A screen reader's Invoke or Toggle is a click.
- **How it shows.** `m_momentaryButtons` holds a weak reference to every M and S that can hold, and `ShowHeldMuteSolo` sets each to the track's mute or solo as it plays now, with the item status "Held" while held; it runs at each hold change, after a click, and at the end of `RefreshMixer`. A button made while something is held starts that way. The M and S tooltips and help text say a hold switches only while held. The track's row and clips aren't dimmed by a hold.
- **Mute group pickers.** Track setup has **Mute group** after Follow Intensity: a `ComboBox` (`MuteGroupCombo`, `OnMuteGroupChanged`) filled by `FillMuteGroupChoices` with `NamedChoice` items from midi-app-shared's ChoiceList.h (None, then A to H, each valued 0 to 8), set in `RefreshInspector`. The mixer strip has a **Group** row under Offset (`MakeMixerMuteGroup`, kept in step by `ShowMixerMuteGroup` in `RefreshMixer`). Folders have no group in the window, since they have no Track setup or strip.
- **Remote control.** RemoteControl.h checked: on a track's channel, 20 to 23 are mute, solo, arm and T, and 24 is Freeze (unit 7); 25 is Variation only on the sequence's channel. So the momentary versions are controllers **26** (mute) and **27** (solo) on a track's channel: 64 and up holds, below 64 lets go (`RemoteControllerMomentaryMute`, `RemoteControllerMomentarySolo`, `RemoteAction::MomentaryMute` and `MomentarySolo`). 25 on a track's channel is left free. `RemoteState::MuteHeld` and `SoloHeld` send 26 and 27 back at 127 while held; 20 and 21 still show what's saved. Turning remote control off lets go of what it held. The Remote control dialog's map text says so, and now names 24 (Freeze) too. The Glass layout the sequencer writes has no momentary buttons.
- **Keyboard.** No new window keys. Space or Enter on a focused M or S clicks it, or holds it while held; added to the docs' Key commands table. Before, Space on a focused M or S played or stopped.
- Code: MuteGroups.h/.cpp and MainWindowMuteGroups.cpp (new), SequenceModel.h, SequenceSerializer.cpp, RemoteControl.h/.cpp, MainWindow.xaml (Mute group in Track setup), MainWindow.xaml.h, MainWindowArrange.cpp, MainWindowMixerStrip.cpp, MainWindowMixer.cpp, MainWindowTrack.cpp, MainWindowChordPlayback.cpp (`PlayableSequence`), MainWindowRemote.cpp, MainWindowKeyRouting.cpp, Resources.resw (12 strings, one changed). Tests: the new MuteGroupsTests (6): unmuting a grouped track mutes the rest of its group inside a folder and nothing else, and the letters; holds flipping mute and solo, a held mute letting a grouped track through and quieting the rest, two holds in one group, held from two places, and the saved sequence unchanged; a short press clicking, a long one holding once and letting go, and Cancel; the group in the file, left out at none, and a letter or number this version doesn't know read as none; the engine playing the held track and quieting the rest of its group from the next note, back again after letting go, with every note end matching its start and nothing sounding after Stop; and controllers 26 and 27, with 24 still Freeze and 25 doing nothing on a track's channel, and 26's light. RemoteControlTests' full feedback count grew by the two controllers per track.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: holding M and S on the header and the strip with the mouse, touch (two fingers on two tracks) and Space or Enter, a quick click still toggling with its undo step, the button's look while held in each theme and in high contrast, Narrator reading "Held" and Toggle still clicking, the Mute group row in Track setup and the Group row fitting in a strip, and a remote control surface holding 26 and 27.

## 77. Update, December 8: ramp to a tempo, half tempo and double tempo

Idea 10 of section 66.3. Tempo to… ramps the tempo to a target over a number of bars, and Half tempo and Double tempo play the whole song at half or twice its tempo, for DJ-style changes. They're named Half tempo and Double tempo, not Half time and Double time, so they can't be taken for section 74's **Half time** effect, which slows only T tracks while it's held and leaves the tempo alone.

- **The arithmetic (LiveTempo.h/.cpp, no XAML, tested).** A `LiveTempo` is a `TempoScale` (Normal, Half, Double) that playback started with, each `TempoScaleChange` after it, and a list of `LiveTempoPoint`s in the song's terms (before the scale): a tempo held or ramping to the next point, or `FollowSong`, the song's own tempo again. Places are unwrapped ticks, so a ramp under way carries on when the loop goes round. `LiveTempoMap` makes the tempo map a stretch of playback plays: the song's map, with the live points over it from the first one on, times the scale. It breaks at every song point, live point and scale change, and where a ramp is cut by a change somewhere else (a scale change part way through a song ramp), it ends the ramp a tick early at the ramp's own tempo, since `TempoPoint` ramps always end at the next point's tempo. Before a change the map is exactly what it was, so nothing already handed over moves. `AddLiveTempoRamp`, `ReturnToSongTempo` (a ramp under way stops where it got to), `SetLiveTempoScale`, `ShiftLiveTempo` (a jump: the tempo playing where it jumped from carries on, and what's still to come keeps its distance) and `ClearLiveTempo` (Stop: the song's tempo, with the scale last asked for) change it. `TempoRampLength` counts bars with the meter (1 to 64), and `WriteTempoRamp` puts a ramp pair in the song's tempo map, removing the points between.
- **The engine (PlaybackEngineLiveTempo.cpp).** The engine keeps `m_tempoPoints`, the map the current stretch plays, and makes `m_tempo` from it in `RebuildTempoLocked`: from `SetSequence`, Play, a jump, Stop, Locate, the loop going round and each live change. With no live tempo it's the song's map unchanged. Everything that read the song's map now reads this one: the tracks and the metronome through `TimestampAtTick`, the clock outputs' pulses, the MIDI 2.0 Set Tempo messages (`SendTempoChanges`), and Record performance's tempo events (`SweepPerformance`, a step every sixteenth note through a ramp), so a recorded performance has the tempo as played, halving, doubling and ramps included. A segment in `m_history` keeps the map it played with (`Segment::Tempo`), so a moment before the loop went round still finds its tick. A change starts past everything already handed over to the tracks, the metronome, the clock outputs and a performance being recorded (`LiveTempoEarliestLocked`): Tempo to… and Back to song tempo at the next bar line (past the loop's end, the loop's start), Half tempo and Double tempo at the next beat. While stopped, Half tempo and Double tempo change the map right away. `RampTempo` takes the tempo as heard and divides it by the scale there. A long list (64 changes) folds what has played into one point and starts a new stretch where the music is. Following another device's clock, they do nothing, and turning following on puts the scale back to Normal. `LiveTempoState` gives the window the scale last asked for, whether a tempo of its own plays or is coming, the tempo a ramp is going to, and the tempo heard now; `PlanTempoRamp` says where a ramp would go.
- **Time code** counts the time on the wall from where each stretch started, so a tempo change doesn't make it jump; it relocates only where it did before (the loop, a jump) or when a long list folds.
- **Notes.** A note's end is timed when the note is handed over, so a note that's sounding when the tempo changes ends when it was going to, and Stop, a loop and a jump end notes as before. Nothing reroutes or renumbers a note, so every end still goes to its start.
- **Scene Then and effects.** Section 71's Then counts bars in ticks and fires at an unwrapped tick, timed with the map, so it follows a live tempo with no change. Section 74's effects work in ticks too.
- **The controls (MainWindowLiveTempo.cpp).** The proposal put Tempo to… in "the transport tempo display's menu". The tempo display opens a flyout (`ShowTempoFlyout`, MainWindowAutomation.cpp), not a menu, so `AppendLiveTempoControls` adds a **Live tempo** part to it: Half tempo and Double tempo toggle buttons (one at a time), **Tempo to…** and **Back to song tempo** (enabled while a tempo of its own plays), and a line of help. The stage view gets the same as a card in `StageSidePanel()`, after Intensity and Variation, with 56 pixel buttons and a status line ("Double tempo · Going to 140 BPM"), filled by `FillStageLiveTempo` at the end of `BuildStageView`. **Tempo to…** (`PromptForTempoRamp`) is a dialog with the new tempo (as heard), the bars (remembered for the window) and **Write it into the song**; while stopped that's checked and can't be unchecked. Written, `WriteTempoRampIntoSong` takes the engine's plan, tells a live tempo to give way at the same bar line, and makes one undo step ("Tempo ramp") with `MakeTempoChange`; the ramp starts from the tempo playing at that bar line, in the song's terms.
- **The display.** `TempoNow` gives the tempo heard: the engine's while playing, the song's times the scale while stopped (the song's while following, as before). `UpdateDisplays` and the stage view use it. `UpdateLiveTempoDisplay`, each time the displays update, shows a tag beside the meter (`LiveTempoTagText` in MainWindow.xaml: ×½, ×2, → 140 or Live), puts the same in words in the tempo display's help text for a screen reader, and keeps the stage card's toggles and status line current.
- **Not saved, not undone.** Half tempo, Double tempo and a live ramp aren't in the sequence file. Half tempo and Double tempo stay on through Stop, and when another sequence is opened, until they're turned off; the display's tag says so.
- **Not added.** No keyboard shortcut, remote control mapping or Glass layout button; the unit didn't ask for them.
- Code: LiveTempo.h/.cpp, PlaybackEngineLiveTempo.cpp and MainWindowLiveTempo.cpp (new), PlaybackEngine.h/.cpp, MainWindow.xaml (the tag), MainWindow.xaml.h, MainWindowAutomation.cpp (one call in `ShowTempoFlyout`), MainWindowPlayback.cpp (`UpdateDisplays`), MainWindowStage.cpp (the tempo readout and one call in `BuildStageView`), Resources.resw (30 strings). Tests: the new LiveTempoTests (11): a ramp replacing the song's tempo and holding past the song's later change, with the time before it unchanged; Double tempo part way through a song ramp leaving the time before it unchanged; a ramp carrying on after the loop went round; a jump carrying a ramp along, Back to song tempo stopping it where it got, and Stop keeping the scale; writing a ramp into the song; ramp lengths across a meter change; and in the engine, Double tempo from the next beat with every clock pulse and the MIDI 2.0 Set Tempo message on time, Tempo to… from the next bar and back to the song's tempo with every pulse on time, a recorded performance's tempo events as played, a ramp round the loop reaching its tempo, and a scene's Then at Double tempo, each with every note end matching its start.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: the Live tempo part of the tempo display's flyout, the Tempo to… dialog while playing and while stopped, the tag beside the meter at the display's width (×2 → 140) in each theme and in high contrast, the stage view's Live tempo card under Intensity and Variation at the app's default size and full screen, touch on its buttons, Narrator reading the tempo display's help text, and a drum machine following the clock through a ramp and Double tempo.

## 78. Update, December 8: keep played notes in the key or the chord

Idea 11 of section 66.3. Notes played live on a track's source are moved to the nearest note of the song's key, or of the chord playing, before they're echoed, recorded, kept for Capture or given to the track's held-keys arpeggiator.

- **The setting.** `TrackSource::KeepNotes` (`KeepNotesIn`: Off, Key, Chord) in SequenceModel.h, off for new tracks. It's in the track's `"source"` object as `"keepNotesIn": "key"` or `"chord"`, left out when off; any other value reads as off, and older files load unchanged. It sits in the source because it's about what's played on it, next to Echo. Track setup's Recording section has **Keep played notes in** under Input monitoring: a `ComboBox` (`KeepNotesCombo`, `OnKeepNotesChanged`) filled by `FillKeepNotesChoices` with `NamedChoice` items from midi-app-shared's ChoiceList.h (Off, The key, The chord, valued as the enum), set in `RefreshInspector`. Changing it is one undo step ("Keep played notes in") through `EditTracks`.
- **The rules (KeepPlayedNotes.h/.cpp, no XAML, tested).** `KeepNotesMask` turns the setting and a `KeepNotesHarmony` (a key and a chord) into the pitch classes a note may land on: the key's scale (`midiapp::ScalePitchClasses`), or the chord's notes plus its slash bass. The chord with no chord playing falls back to the key; no key gives 0, which plays notes as played, and so does a chromatic key. `KeepNoteIn` finds the nearest note in the mask within 0 to 127, a tie going up; at the edges the nearer note that exists wins (G 127 in F♯ major is F♯ 126, not G♯ 128).
- **Note offs follow their note on (`PlayedNoteKeeper`).** A keeper remembers, by group, channel and key, the note each note on went to. The note off (MIDI 1.0 8n and 9n at velocity 0, MIDI 2.0 8n), poly pressure, and the MIDI 2.0 per-note controllers, per-note pitch bend and per-note management for that key go to that note, however the key or chord has changed since. Two keys moved to one note share it: a count per note, and only the last key let go sends its note off, so the note neither stops while a key is down nor sticks. A second note on for a key that's down keeps the note the first went to. A key that went down before anything was kept (the track wasn't armed, or the setting was off) is let go as played, like its note on was. Pressure and per-note messages for a key that isn't down go where its note on would go now. `KeepPlayedNote` runs a keeper per track from a `PlayedNoteKeepers` map, and forgets a keeper with nothing held on a track whose setting is off, so turning it off while a key is down still ends the right note.
- **Which key and chord (`PlaybackEngine::PlayedHarmonyAt`, PlaybackEngineKeepNotes.cpp).** Under the engine's lock, the song tick the note lands on (the playhead's place for its timestamp, as `LiveChord` finds it; while stopped, where the next Play starts), then `PlayingKeyAt` and `PlayingChordAt` from LiveChords.h with the chord from the keyboard in effect there (section 69), so The chord uses the live chord when it's on. It gives two answers, `PlayedHarmony::Written` and `Moved`: the second moved by live transpose's amount there (semitones or scale steps, section 70) while playing with the global button on. A track with **T** on keeps its notes in `Moved`, the key it's heard in; one with T off in `Written`. Decision 4 still holds: live input isn't moved by the amount, only kept in the key that's heard.
- **Where it runs (MainWindowPlayback.cpp `OnSourceMessage`, MainWindowArpeggiator.cpp `FeedArpeggiators`).** The order stays: the clock the sequence follows, then the transpose source and its Learn (section 67), then controller Learn and live controllers (section 72), so keys and controllers those take never reach this. Then `PlayedHarmonyFor` (MainWindowKeepNotes.cpp) asks the engine, before `m_inputLock`, only when `m_keepingNotes` says some track keeps notes (set by `UpdateKeepingNotes` from `UpdateEchoRoutes`, which `Publish` runs after each edit), and only for a note on, pressure or per-note message; a note off needs only its keeper. `EchoRoute` and `ArpeggiatorRoute` carry the track's `Keep` and `Transposes` (T). Under `m_inputLock`, each echo route moves a copy of the message with its keeper in `m_echoKeepers`, and that copy is what's echoed, tapped for Record performance (section 68, so a performance has the notes as heard), added to a take and a slot take, and kept in `m_heard` for Capture; `m_echoedNotes` is keyed by the moved note, so the note-offs `UpdateEchoRoutes` sends when a held key's route goes away are the moved ones. A shared note's first note off is dropped for that route. The arpeggiator path has its own keepers (`m_arpeggiatorKeepers`), because a track can be both armed and arpeggiating and the two paths see the same message: `FeedArpeggiators` presses and releases the moved number, and a dropped note off releases nothing. `ArpeggiatorInput` already treats a key pressed twice as one.
- **Cleaning up.** `UpdateEchoRoutes` forgets the keepers of tracks no longer armed, after their echoed notes were ended; `UpdateArpeggiatorRoutes` forgets those of tracks whose arpeggiator stopped listening, when the engine forgets their keys. A track that stays armed keeps its keeper through a change to the setting, the key, the chord, live transpose, Stop and the loop going round, so every held key's note off still matches.
- **What the proposal said differs from the code.** The unit said "per track (track setup, Record section)"; Track setup's section is **Recording**, and the setting lives on the track's source. The held-keys arpeggiator listens to its track's source whether or not the track is armed (as before), and its keys are kept in the key too, since the setting is the track's.
- **Not added.** No keyboard shortcut, remote control mapping, mixer strip control or Glass layout button; the unit didn't ask for them. The Key and chords row and the piano roll don't show which notes are kept.
- Code: KeepPlayedNotes.h/.cpp, PlaybackEngineKeepNotes.cpp and MainWindowKeepNotes.cpp (new), SequenceModel.h, SequenceSerializer.cpp, PlaybackEngine.h, MainWindow.xaml (the setting in Track setup), MainWindow.xaml.h, MainWindowPlayback.cpp (`OnSourceMessage`, `UpdateEchoRoutes`), MainWindowArpeggiator.cpp, MainWindowTrack.cpp (one call in `RefreshInspector`), Resources.resw (8 strings). Tests: the new KeepPlayedNotesTests (8): nearest notes with ties going up, the masks for Off, no key, the key and the chord falling back to the key; notes at 0 and 127 kept in range; the chord's slash bass counting; a held key's pressure and note off following its note on after the key changes, in MIDI 1.0 (velocity 0 too) and MIDI 2.0 (a per-note controller too), and another channel being another key; two keys on one note ending it once, and a repeated note on keeping its note; T on keeping notes in the moved key, and turning the setting off while a key is down still ending the moved note; the file round trip with Off left out and an unknown value read as off; and the engine giving the row's key and chord while stopped and playing, and the chord from the keyboard once it's held.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: the Keep played notes in row in Track setup at the inspector's width in each theme, Narrator reading it, and playing a real keyboard into an armed track with The key and The chord, through a chord change and live transpose, with Input monitoring, Record, Capture, Record performance and an Arpeggiator on Keys you hold, listening for stuck notes.

## 79. Update, December 8: setlists

Idea 12 of section 66.3. A list of sequence files in the order they're played, each with a starting transpose and tempo, stepped through by a footswitch, with the next song read ahead of time so there's no wait between songs.

- **The model and the file (Setlist.h/.cpp, no XAML, tested).** A `Setlist` has a name, its `SetlistEntry`s (a full path, `Transpose` in semitones, `BeatsPerMinute` or 0 for the song's own) and `SwitchAtSongEnd`. It's saved as a `.midisetlist` file, JSON through Windows.Data.Json: `"setlistVersion": 1` and a `"songs"` array are required; `"name"`, `"switchAtSongEnd"` and each song's `"transpose"` and `"tempo"` are left out at their defaults. Keys this version doesn't know, on the root and on each song, are kept as JSON text (up to 16,384 and 4,096 characters) and written back. A newer version is read for what this one knows. The format is documented for users in the docs' **The setlist file**.
- **A setlist file is untrusted.** `ReadSetlistJson` reads at most 1 MB of text (the window reads at most that many bytes) and 500 songs; songs past the cap and songs that can't be used are counted in `SkippedEntries` and the window says how many. `ResolveSetlistPath` takes a path only when it's 1 to 1,024 characters, has no control characters or `< > " | ? *`, isn't a device path (`\\?\`, `\\.\`, `\??\`), has a colon only after a drive letter (so no alternate data streams), isn't rooted on no drive (`\Music\…`) or drive-relative (`C:Song…`), and ends in `.midisequence` with a name before it. A relative path is taken from the setlist's folder and normalized, so a setlist and its songs move together; `SetlistPathForFile` writes a song relative when it's in the setlist's folder or under it. A transpose is rounded and kept within ±48, a tempo within the tempo range, a name within 200 characters, and a value of the wrong type is ignored. Songs added in the window go through the same check.
- **Places (`SetlistPositionOf`, `SetlistStep`).** The place of the sequence that's open is found by its path (`SameSequencePath`, so case and slashes don't matter), with the place it was opened from winning when a song is in the list twice. Next from no place is the first song; nothing goes past either end.
- **The window's part (MainWindowSetlist.cpp, new).** `SetlistWindowState` (made on first use, held by `m_setlist`) keeps the setlist, its file, whether it's changed and open, the song opened from it (`LoadedPath`, `Place`), the song waiting (`Waiting`, `WaitForSongEnd`) and the song read ahead. Only the UI thread touches it.
- **File > Setlist… (`ShowSetlistDialog`).** A `ContentDialog` 760 wide: New, Open…, Recent (a `DropDownButton` whose `MenuFlyout` lists up to 20 recent setlists when it opens), Save and Save as…; the name; a row per song with its place (in the accent color for the one open), name and folder ("Not found", "Open now" or "Opens next"), a `NumberBox` each for Transpose and Tempo (empty is the song's own), and up, down, remove and go-to buttons; Add sequences… (a multi-select Win32 file dialog), Add this sequence; and the Switch at the end of the song check. A row's go-to button closes the window and goes to that song. Closing it saves a setlist that has a file and changed, and gives the song open now from the setlist any new tempo, and any new transpose while stopped. A new setlist without a file stays with the window until it's saved. New, Open and Close count up Identity, so a save of the old setlist that's still writing doesn't give the new one its file. Missing songs are checked off the UI thread when it opens.
- **Next and Previous (`StepSetlist`, `GoToSetlistEntry`).** From the transport's setlist bar (a `StackPanel` in `TransportRight` before Stage: Previous, a button with the place and name, Next), the stage view's card, F8 and F7, and remote notes 108 and 109. Steps count from the song waiting when there is one, so pressing Next twice while playing goes two songs on, and stepping back to the song playing cancels the wait. While stopped, the song opens now; while playing it waits. The bar's button opens a menu: Edit setlist…, and while a song waits, **Open it at the end of the song** and **Don't open the next song**, then Close the setlist.
- **Switching (`SwitchToSetlistEntryAsync`).** One at a time. `KeepWorkBeforeSwitchAsync` follows the window's closing rules: the waiting mixer change and typed words are committed, a save in progress is waited for (5 seconds at most), a sequence with a file saves itself when Save automatically is on, and otherwise the window asks Save, Don't save or Cancel; Save picks a name for a new sequence or a file from a newer version. `WriteSequenceForSwitchAsync` writes it off the UI thread, again if it was edited while writing, and clears a save that was waiting so it can't write the old file after the new song opens. A close asked for while it wrote wins over the switch, and so does a Save as… asked for then. Edits made while the song was read go through the same rules again just before it opens. Play pressed while the window asked puts the song back to waiting. Then `DrainPerformance` takes what a performance being recorded still has, so it goes in with the song it was played on, and the song is taken from the read-ahead copy if the file's last write time hasn't changed, or read again. `OpenSequence` opens it as Open does (recent sequences, last folder, a read-only newer file), then the setlist's tempo and transpose are applied.
- **Reading ahead (`PreloadSetlistEntryAsync`).** The song waiting, or the one Next would open, is read and parsed on a background thread (`ReadFileBytes` with Open's 512 MB cap, `ReadSequenceJson`) after a setlist is opened, after each switch and when the list or the waiting song changes. A generation count drops a read that something newer replaced. A song on a `\\server\share` path is never read ahead, and the setlist window doesn't check whether it's there, because reaching a share sends the person's Windows sign-in to the server a setlist names (an untrusted file could name any server); it's read only when the person goes to it. Nothing is read until the person opens a setlist, and opening one never opens or plays a song: if the sequence open now is in it, that's the place, without the song's tempo or transpose.
- **Waiting for Stop or the end of the song.** `SetlistTransportChanged`, called at the end of `UpdateTransport`, sets the song's transpose again when playing turns to stopped and, whenever the music isn't playing and a song waits, queues the switch on the dispatcher queue. The switch takes the song off the wait as it starts, so Cancel in the save prompt doesn't ask again. `SetlistStopAtSongEndIfDue`, called in `OnFrame` after `StopAtSongEndIfDue`, stops playback where a waiting song with `WaitForSongEnd` reaches the end of the song, by the same rule (no launched clips, not following, not recording, not inside a loop it goes round), whatever **Stop at the end of the song** says. The next song never starts by itself.
- **Tempo: a live tempo, not an edit.** The setlist's tempo is `m_setlistTempo`, set when a song opens from the setlist and cleared by `OpenSequence` and `ShowNewDocument`. `PlayableSequence` scales the copy the engine plays with `ApplySetlistTempo` (every point times the setlist's tempo over the song's tempo at its start, each kept in range, ramps unchanged), so tempo changes keep their shape and the clock outputs, Record performance, Scene Then and section 77's live tempo all follow it. `TempoNow` scales the song's tempo by `SetlistTempoFactor` while stopped. The sequence and its file don't change and Undo doesn't see it. It stays through Stop for as long as that song is open.
- **Transpose: the amount the song starts with.** `ApplySetlistTranspose` calls `SetTransposeAmount(0, amount, true)` while stopped, after a song opens and after each Stop, so decision 2 (Stop goes back to no transpose) becomes "back to the song's amount" for a song from a setlist. A key pressed while stopped still changes what the next Play starts with. It's heard only on T tracks while the song's live transpose button is on, like any transpose.
- **Record performance** needs nothing new: each Play to Stop is a file named after the sequence at its Play, and the switch happens after Stop, once the tap has been drained.
- **Recent setlists.** `EditRecentSetlists` reads and writes `AppSettings::RecentSetlistsText` (registry value `RecentSetlists`) with RecentSequences.h's functions under its own named mutex, as the recent sequences are.
- **The stage view.** `FillStageSetlist`, called at the end of `BuildStageView`, puts a card at the top of `StageSidePanel()`: "Song 2 of 7", the song's name in 28-point type, what comes next ("Next: Slow one", "Slow one opens when you stop", "Last song", a live region), and Previous and Next buttons at least 64 by 56. It's hidden while no setlist is open, and `UpdateSetlistViews` keeps it and the transport's bar current; that runs from `UpdateTitle`, `UpdateTransport` and each setlist change.
- **Keys.** F7 and F8 were free (the docs' Key commands table and `InitializeKeyboard`). Footswitches and page turners can usually send them, where Page Up and Page Down (which many send by default) already move the playhead. `OnKeyboardAccelerator` handles them before the focus and stage view filters, so they work in a text box and in the stage view; they type nothing.
- **Remote control.** RemoteControl.h checked: notes 96 to 107 on the sequence's channel were taken, 108 and 109 were free. They're now `RemoteNoteSetlistNext` and `RemoteNoteSetlistPrevious` (`RemoteAction::SetlistNext`, `SetlistPrevious`), acting on note on. Nothing is sent back for them, so `RemoteFeedback` is unchanged. The Remote control dialog's map text says so. The Glass layout the sequencer writes has no setlist buttons.
- **What the code says differs from the unit.** The unit said "a small list window/flyout"; it's a `ContentDialog`, like Open recent, because it holds number boxes and a file picker. "Offers at the end of the song" is both the setlist's saved choice and the bar's menu for the song waiting. A tempo from the setlist written into the song with Tempo to… (section 77) is written in the heard tempo's terms, not the song's own; scaling it back isn't done. The clock status in the status bar still shows the song's own tempo.
- Code: Setlist.h/.cpp and MainWindowSetlist.cpp (new), RemoteControl.h/.cpp, AppSettings.h/.cpp, MainWindow.xaml (the menu item and the bar), MainWindow.xaml.h, MainWindow.xaml.cpp (F7 and F8, `OnFrame`, `UpdateTitle`), MainWindowPlayback.cpp (`UpdateTransport`), MainWindowChordPlayback.cpp (`PlayableSequence`), MainWindowLiveTempo.cpp (`TempoNow`), MainWindowDocument.cpp (two lines), MainWindowStage.cpp (one call), MainWindowRemote.cpp, Resources.resw (78 strings, one changed). Tests: the new SetlistTests (5): the file round trip with relative and full paths, unknown keys and defaults left out, a setlist moved to another folder taking its relative songs along, and a newer version; the caps and checks (not JSON, not a setlist, too large, device paths, streams, rooted and drive-relative paths, other file types, control and wildcard characters, too long, wrong types, values out of range, a long name, 520 songs, and what's written being readable); Next and Previous at the ends, a place that's gone, and a song listed twice; the setlist tempo scaling a tempo map with a ramp and the range cap, and a song with no tempo map; and remote notes 108 and 109 on the sequence's channel only, on note on only.
- Not seen on screen. Checked by the builds and unit tests only. Needs a GUI check: the Setlist window at its width in each theme (the number boxes, the row buttons, Recent's menu), adding several files at once, the transport's setlist bar beside Stage at the app's default size, its menu while a song waits, the stage view's card above Intensity, F7 and F8 from a real footswitch, a typing box and the stage view, the save prompt with Save automatically off, a song waiting for Stop and for the end of the song, the tempo display with a setlist tempo, the transpose coming back after Stop, and remote notes 108 and 109 from a surface.