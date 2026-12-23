---
layout: tools_page
title: Windows MIDI Player
tool: midiplayer
description: Play standard MIDI files to any MIDI device on your PC, and watch the notes as they play
icon: /assets/images/midiplayer.png
categories:
  - General Purpose MIDI Tools
---

> This page covers information about a Windows MIDI Services feature and application that will be released in 2027. It's currently available in preview at [https://aka.ms/midireleases](https://aka.ms/midireleases).

Windows MIDI Player plays standard MIDI files to any MIDI device on your PC: a hardware synth, a software instrument, a sound module, or the built-in General MIDI synthesizer. It shows you the music as it plays, so you can see which track is doing what rather than just hearing the result.

A MIDI file isn't audio. It's a list of instructions, and what it sounds like depends entirely on the instrument you send it to. That's the point of this app: the same file through your sound module and through the built-in synthesizer are two different performances, and you can switch between them while it plays.

## Quick start

![The Windows MIDI Player window playing a file, with numbered callouts on Add files, the Play to and Group lists, the transport buttons including the bar and start and end buttons, the track rail, the track roll with its zoom buttons, the queue, and the view, repeat and queue buttons]({{ site.baseurl }}/assets/images/midiplayer-quick-start.png)

1. **Add files** puts MIDI files in the queue. It's at the top of the queue, next to **Clear**. You can also drag files onto the window.
2. **Play to** chooses the instrument that plays the music, and **Group** chooses which part of it. Most MIDI 1.0 gear has a single group.
3. **Play** starts the music, and changes to **Pause** while it plays. **Stop**, **Previous**, and **Next** sit on either side of it, along with buttons that go to the start or end of the song, or back or forward one bar.
4. **The track rail** lists each track with its instrument. **M** mutes a track, and **S** plays only that track.
5. **The track roll** shows the notes, with time running left to right and each track in its own color. The zoom buttons in its top right corner show more or less of the song.
6. **The queue.** Files play one after another. Double-click a file to jump to it.
7. **Keyboard view** switches to notes falling towards a keyboard. **Repeat** starts the queue again from the top, and the last button shows or hides the list of queued files.

Until you add a file, the window shows only the empty queue, **Add files**, and the **Play to** and **Group** lists. Everything else appears once there's something to play, and goes away again when you clear the queue.

**Speed** and **Transpose**, under the transport buttons, play the music slower or faster, or in another key. See [Slowing down or speeding up](#slowing-down-or-speeding-up) and [Playing in another key](#playing-in-another-key). The transport buttons, speed, transpose, and repeat all have [keyboard shortcuts](#keyboard-shortcuts).

You can also open a MIDI file straight from File Explorer. Windows MIDI Player is added to the **Open with** menu for `.mid`, `.midi`, `.kar`, `.rmi`, and `.smf` files, and appears in **Settings &rsaquo; Apps &rsaquo; Default apps** if you want it to be the app that opens them. It deliberately doesn't take that over during installation &mdash; Windows doesn't allow an installer to claim a file type for you, and apps that try get reset.

Opening a file while the player is already running hands it to the window that's already open rather than starting a second one.

## Choosing where it plays

The **Play to** list at the bottom holds every MIDI output on the PC. Next to it, **Group** picks which group of that endpoint to play to, which matters for a MIDI 2.0 device with more than one. Most MIDI 1.0 gear has a single group and you can leave it alone.

Your choice is remembered, so the next time you open the player it's already pointing at the same instrument. If that instrument isn't connected when you start, the player tells you so rather than quietly playing to something else.

## Changing a track's playback channel

Pause or stop playback, then select the channel button under a track's name. Choose a channel from 1 to 16, or choose **Use file channel** to undo the change. `Ch. 3 → 7` means the file uses channel 3 and the player sends the track on channel 7. Tracks that use more than one channel can't be moved this way.

The change is for playback only. It stays with that queue entry when you replay it, but goes away when you remove the entry or close the player. The file and the Event List still show the original channel.

If two tracks play on the same channel, they share sounds and controls. Moving a track doesn't move sound or control messages from other tracks. On a General MIDI instrument, moving to or from channel 10 can change whether you hear drums.

To edit sounds, programs, or the notes themselves, select **Open in Windows MIDI Sequencer** in the file's **About** flyout. The Sequencer imports the original MIDI file, without the Player's channel changes.

## GM Reset

Some MIDI files never choose their sounds. Piano recordings made by playing straight into a sequencer are the usual example: they start with the notes and nothing else. An instrument that keeps its settings between files then plays them with whatever sounds the last file left behind, so your piano piece might come out on a church organ.

The **GM Reset** button next to **Group** fixes that (or press **Ctrl+R**). It sends the General MIDI reset message to the output you picked. The instrument goes back to its General MIDI starting point: piano on every channel, drums on channel 10, and every control, like volume, pan and pitch bend, back to normal.

- Before you play, it goes out straight away.
- While a file is playing, the player stops the sound the same way moving the position does, sends the reset, and then carries on from the same spot with the file's own sounds.
- While a file is paused, the reset goes out straight away. When you press **Play**, the player sets up the file's sounds again before it carries on.

To do this for every file, turn on **Send a GM Reset before each file** in the settings. The reset goes out just before each file starts, after the last file's notes have stopped, and the music waits a tenth of a second so the instrument has time to finish resetting. It doesn't go out again when you pause and resume.

That switch is off until you turn it on. Leave it off if you've set up sounds on your instrument by hand, because the reset clears them too. It also only makes sense for a General MIDI instrument, such as the General MIDI Synth that comes with Windows MIDI Services.

## Reading the display

The top of the window is the file that's playing.

| What you see | What it tells you |
|---|---|
| **File name** | The file currently playing |
| **Tracks and notes** | How many tracks the file has, and how many notes in total |
| **Lyrics** | The words at this point in the song. Only appears for files that have them |
| **TEMPO** | The tempo you hear *right now*, not a single number for the file |
| **CHORD** | The chord in force right now. Only appears for files that have chord symbols in them |

**Tempo changes as the music plays, and that's not a bug.** A MIDI file doesn't have a tempo, it has a tempo map. The sample file that ships with Windows changes tempo twenty times. The number shown is the tempo at the playhead, so it moves when the music does. If you've changed the speed, it's the tempo at that speed.

**Chord symbols and lyrics are only there if the file has them.** Both panels stay out of the way completely on a file that doesn't, rather than showing you an empty label. Chord symbols in particular are uncommon &mdash; they turn up in lead sheet and karaoke files.

**Japanese, Chinese and Korean text in older files shows correctly.** A MIDI file doesn't say how its text is stored, so the player works it out for each file. It reads UTF-8, Shift-JIS (older Japanese files), GBK and Big5 (older Simplified and Traditional Chinese files), code page 949 (older Korean files) and Latin-1 (older Western files). You don't need to pick one.

**The ⓘ button next to the title shows About for the file that's playing** (or press **Ctrl+I**). The flyout lists whatever the file says about itself: the title, composer, lyricist, artist and copyright, plus the file type, the number of tracks and notes, and the length. Anything the file doesn't include is left out. At the bottom, it says which text encoding the player used and how it chose it: because the file said so, or because the player worked it out. If names still look garbled, that line tells you why.

## The event list

<!-- screenshot needed: the Player's Event list window beside the main window, with the filters, Follow, and a row marked as playback reaches it -->

To see every event in the file, one row each, select the event list button beside the title, or press **Ctrl+E**. The list opens in its own window, which stays in front of the player and remembers its size and place.

- Each row has the time, track, group, channel, type, details and length. A note is one row, with how long it lasts. The button beside **Find** shows times as **Bar:beat** or **Min:sec**.
- To see fewer rows, pick a track, a channel, or **Types**, or type in **Find** (Ctrl+F).
- **Follow** marks the row playback has reached and keeps it in view. Scrolling the list pauses it.
- Press Enter, or double-click a row, to jump playback there.

The list shows the file as it's stored, so it doesn't show your speed or transpose changes. You can't change the file from the list.

## Moving around a file

The position bar under the file name shows where you are. Drag it, or tab to it and use the keys:

- The arrow keys move 5 seconds.
- Page Up and Page Down move 30 seconds.
- Home goes to the start, and End to the end.
- **Go to start** and **Go to end**, beside **Previous** and **Next**, jump to the start or end of the song. Going to the end while the music plays finishes the file, so the queue moves on to the next one.
- **Back one bar** and **Forward one bar** (the ◀◀ and ▶▶ buttons) move a bar (a measure) at a time. Back goes to the start of the bar you're in. Press it again right away to keep going back a bar at a time.
- **Ctrl+J** opens **Go to a time**. Type a time like 1:25, or a number of seconds, and press Enter. If it isn't a time, or it's past the end, the player says why and lets you try again.

**Bars come from the file.** A MIDI file has no bar lines of its own, so the player works them out from the file's time signatures, the same way it draws the bar lines on the note display. A file without a time signature is counted in 4/4. A file timed in video frames instead of beats has no bars, so the bar buttons are turned off. If a song was played in without a click track, its bars may not line up with the music.

Screen readers read the position as a time, such as "1:25 of 3:40". While the music plays and the position bar has focus, it moves once a second, when the time changes, so your screen reader doesn't talk over the music.

## Slowing down or speeding up

**Speed**, under the transport buttons, plays the music slower or faster without changing its pitch. It's there for learning a part by ear: slow a hard passage down, then bring it back up as you get it.

- Speed goes from 10% to 400%. 100% is the speed the file was written at. On Windows releases before this change, it goes from 25% to 200%.
- Very fast speeds work best with a software synth. A busy file played at 400% through a MIDI 1.0 cable can send more than the cable carries, so notes arrive late.
- You can change it while the music plays. The new speed starts within about a quarter of a second, and nothing that's sounding gets cut off.
- **Reset** puts it back to 100%.
- With the keyboard, tab to the slider. The arrow keys change it by 5%, and Page Up and Page Down change it by 25%. Screen readers call it "Playback speed, percent".
- From anywhere in the window, **Ctrl+Shift+S** slows it down by 5%, **Ctrl+Shift+G** speeds it up by 5%, and **Ctrl+Shift+N** puts it back to 100%.

Slowing down a MIDI file doesn't make it sound worse, the way slowing down a recording does. The file is a list of notes, so the instrument plays the same notes, just further apart.

**The times shown are the file's own.** At 50%, a three-minute song still says 3:00. It just takes six minutes to play. The position bar, the lyrics, the chords, and the note views all stay in step with the music. **TEMPO** shows the tempo you hear, so a 120 BPM song shows 60 BPM at 50%.

**The speed isn't saved.** It stays the same for every file in the queue until you change it, and it's back to 100% the next time you open the player.

## Playing in another key

**Transpose**, beside **Speed**, moves every note up or down so you can play or sing along in a key that suits you. It counts in semitones. A semitone is the step from one key on a piano to the next one, black or white.

- Transpose goes from 12 semitones down to 12 up. That's an octave each way. 0 is the key the file was written in.
- **Drums don't move.** On a drum kit, each note number is a different drum, so moving it would turn a snare into a tom. Channel 10 is always left alone. So is any other channel the file switches to a drum kit, which many GS and XG files do.
- You can change it while the music plays. The new key starts within about a quarter of a second. A note that's already sounding finishes in the old key, the way it does when you press transpose on a keyboard, so nothing gets cut off or left hanging.
- A note moved past the top or bottom of the MIDI range isn't played.
- The note views and the **CHORD** display show the music in the key you hear it in.
- **Reset** goes back to the original key.
- With the keyboard, tab to the slider. The arrow keys move it a semitone, and Page Up and Page Down move it an octave. Screen readers call it "Transpose, semitones".
- From anywhere in the window, **Ctrl+Shift+U** moves it up a semitone, **Ctrl+Shift+D** moves it down a semitone, and **Ctrl+Shift+K** goes back to the original key.

**Transpose isn't saved either.** It stays the same for every file in the queue until you change it, and it's back to 0 the next time you open the player.

## Keyboard shortcuts

These work from anywhere in the window. Most are the keys Windows Media Player has always used, so you may already know them.

| Press | To |
|---|---|
| **Ctrl+P** | Play or pause |
| **Ctrl+S** | Stop, and go back to the start |
| **Ctrl+B** | Start the file again, or go back to the one before it |
| **Ctrl+F** | Go to the next file |
| **Ctrl+Shift+B** | Go back 5 seconds |
| **Ctrl+Shift+F** | Go forward 5 seconds |
| **Ctrl+Left** | Go back to the start of the bar, or to the bar before it |
| **Ctrl+Right** | Go forward to the next bar |
| **Ctrl+Home** | Go to the start of the song |
| **Ctrl+End** | Go to the end of the song |
| **Ctrl+J** | Go to a time you type |
| **Ctrl+I** | Show **About** for the file that's playing |
| **Ctrl+E** | Open the [event list](#the-event-list) |
| **Ctrl+Shift+S** | Slow down by 5% |
| **Ctrl+Shift+G** | Speed up by 5% |
| **Ctrl+Shift+N** | Go back to normal speed |
| **Ctrl+Shift+U** | Transpose up a semitone |
| **Ctrl+Shift+D** | Transpose down a semitone |
| **Ctrl+Shift+K** | Go back to the original key |
| **Ctrl+T** | Turn repeat on or off |
| **Ctrl+R** | Send a [GM Reset](#gm-reset) to the output |
| **Ctrl+O** | Add files |
| **Page Up** | Zoom the notes in |
| **Page Down** | Zoom the notes out |

**With a screen reader, each shortcut says what it did.** Focus doesn't move when you use one, so the player tells your screen reader the result instead: "Paused", "Speed 80 percent", "Transposed up 2 semitones", "Bar 12", "Showing 14 seconds of music", the new position, such as "1:25 of 3:40", or the name of the file you moved to. When the slider a shortcut changes has focus, your screen reader reads the slider's new value instead, so you don't hear it twice.

Each control's tooltip shows its shortcuts, and screen readers read them when you move to the control. A shortcut does nothing when its control can't be used, such as **Ctrl+S** when nothing is playing.

## The two views

There are two ways to watch the music, and the button at the right of the transport row switches between them.

The **track roll** is the default. Time runs left to right, each track has its own color, and the playhead sits a little in from the left so you can see what's coming. Notes that have already played are drawn dimmer, so the playhead reads as a boundary rather than a line you have to find.

The **keyboard view** shows notes falling towards a piano keyboard, and each key lights in the color of the track playing it. A note meets the key at the moment it sounds.

![Notes falling towards the keyboard]({{ site.baseurl }}/assets/images/midiplayer-keyboard-view.png)

Both views draw bar lines and beat lines from the file's own time signatures, and beats are dropped automatically when the music gets too dense for them to be useful.

**Zoom in or out to see less or more of the song.** Press **Page Down**, or select the zoom out button in the top right corner of the notes, to fit more of the song on screen. The notes get smaller and move more slowly. Press **Page Up**, or select zoom in, for bigger notes that move faster. You can also roll the mouse wheel over the notes. Zoomed all the way out, the track roll shows almost two minutes of music, and the keyboard view shows a little over a minute.

Page Up and Page Down zoom only when the control you're on doesn't use them. On the position, speed and transpose sliders, they still move the slider. The zoom you pick is remembered.

Your choice is remembered between sessions.

## The track rail

Down the left of the note display is one row per track, and it's where most of the useful work happens.

| Part of the row | What it does |
|---|---|
| **Color bar** | Matches the color of that track's notes, and brightens as the track plays, so you can see at a glance which tracks are busy |
| **Name** | The track's name from the file, and the instrument it's set to |
| **M** | Mute the track |
| **S** | Play only this track |

**Tracks with no notes in them aren't listed.** A conductor track holding nothing but tempo changes has nothing to silence, so offering a mute button for it would be a lie.

The instrument name comes from the file itself where the file names it, and from the General MIDI instrument list where it doesn't.

**Muting only holds back the start of notes.** Notes already sounding still get their note off, and program changes and controllers still go out. If muting held everything back, unmuting would bring the track back playing the wrong sound, with a chord still hanging.

## The queue

The button at the right of the transport row shows and hides the queue.

Files play in order, and **Repeat** starts again from the top when the last one finishes. **Previous** restarts the file you're on if you're more than three seconds in, and goes back to the one before it if you're not, which is what a transport button usually does.

A file that couldn't be read stays in the list with a warning on it and says why &mdash; not a MIDI file, no longer there, couldn't be opened, or too large. That's more useful than silently dropping it, because the usual reason is that a file moved.

## Panic

Every MIDI file player has to deal with stuck notes, because MIDI notes are switched on and off separately and anything that interrupts the music between the two leaves a note sounding.

MIDI File Player sends note offs for everything that's sounding, then sustain off, all notes off, all sound off, and pitch bend back to center, **when you stop, pause, seek, mute, solo, load a new file, close the app, and at the end of a file**. That last one matters more than it sounds: real MIDI files are quite often missing their final note offs. Changing the speed or the key doesn't need any of this, so it doesn't cut anything off.

**It only does this on the channels the file actually uses.** Windows MIDI Services lets more than one application share a device, so blasting all sound off across all sixteen channels would silence whatever else is using the same instrument.

## Starting partway through

When you press **Play** after **Pause**, or move the position, the player first sets up each channel the way the file had it at that point: the bank, the program, every controller the file set, and pitch bend. That way, the music doesn't carry on with the wrong sound. It only sends values the file actually wrote. It never resets a controller to zero.

Notes that were already sounding at that point don't come back on their own, because a note only starts when the file says so. For most music, that's what you want. But some files hold a note down for a long time on purpose. Organ files often turn a stop on by holding a note on a control channel, and drones and pads hold notes for bars at a time. For those, turn on **Restart held notes when you resume or move the position** in the settings. The player then also restarts every note that should be sounding, at the same velocity it started with. Leave it off for piano and drums. Restarting a note partway through gives it a new attack, and on those instruments you hear it.

With that switch on, muting or soloing a track also brings back what the tracks you can still hear should be holding. That's needed because muting silences every channel, not just the muted track's. Unmuting a track brings back that track's held notes, too.

After you move the position, or press **Previous** or **Next**, while the music is playing, the player waits about a third of a second before it starts again. Part of the silence it sends is timed to land a moment later, and waiting for it means it can't cut off the first notes.

## Settings

The gear button at the top right opens the settings.

![The settings panel]({{ site.baseurl }}/assets/images/midiplayer-settings.png)

**Appearance** sets whether the app follows your Windows light or dark mode, and which window background to use. Mica and Acrylic pick up colors from your desktop; Acrylic is the one that lets what's behind the window show through.

**Playback** has two switches, and both are off until you turn them on. **Restart held notes when you resume or move the position** is explained in [Starting partway through](#starting-partway-through). **Send a GM Reset before each file** is explained in [GM Reset](#gm-reset).

The pin button next to the settings button keeps the player above your other windows.

## Starting from the command line

```
midiplayer.exe [files...] [options]

  [files...]             Optional. One or more MIDI files to add to the queue.

  --endpoint  id         Optional. The full endpoint device id to play to.

  --group     number     Optional. The group number, 1 through 16, to play to.

  --no-play              Optional. Add the files to the queue without starting
                         playback.
```

For example:

```
midiplayer.exe "C:\Windows\Media\onestop.mid" --group 1
```

You can find the endpoint device id for a device using the [MIDI Console]({{ site.baseurl }}/tools/console/) or the [MIDI Settings app]({{ site.baseurl }}/tools/settings/).

## Learn more

- [Windows MIDI Patchbay]({{ site.baseurl }}/tools/midipatchbay/) to route the player's output through filters and transforms on its way to an instrument
- [MIDI Monitor]({{ site.baseurl }}/tools/midi2monitor/) to see exactly what the player is sending
- The sequencing and file reading used here are available to your own applications as [Windows.Devices.Midi2.Utilities.Sequencing]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/) and [Windows.Devices.Midi2.Utilities.Files]({{ site.baseurl }}/sdk-reference/Utilities/Files/)

## App provenance

This app was coded by AI using GitHub Copilot, guided by Pete Brown.
