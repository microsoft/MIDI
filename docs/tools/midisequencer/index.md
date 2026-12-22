---
layout: tools_page
title: Windows MIDI Sequencer
tool: midisequencer
description: Arrange, record and play MIDI 2.0 music on a timeline, with a clip launcher for playing live
icon: /assets/images/midisequencer.png
categories:
  - General Purpose MIDI Tools
---

> **This guide is for [Windows MIDI Services Preview 17](https://github.com/microsoft/MIDI/releases/tag/inbox-preview-17).** Keep a copy of any sequence you care about. If something goes wrong, or you'd like something changed, tell us on [GitHub](https://github.com/microsoft/MIDI/issues).

> This page covers information about a Windows MIDI Services feature and application that will be released in 2027. It's currently available in preview at [https://aka.ms/midireleases](https://aka.ms/midireleases).

Windows MIDI Sequencer puts MIDI on a timeline, so you can build a song and play it back to your devices. Each track plays to one device. You can draw notes, set steps in a pattern, let a generator make a part for you, or record what you play. A clip launcher plays clips and scenes live, the way a groove box does.

It's made for MIDI 2.0. Notes keep their full detail, such as 16-bit velocity, and devices that speak MIDI 2.0 get MIDI 2.0. Devices that only speak MIDI 1.0 still play everything they can.

It doesn't record or play audio. To play sounds, it uses a synth or a device: the General MIDI Synth built into Windows, a hardware instrument, or a software instrument in another app.

**New in Preview 17:** Use [Stage view](#stage-view) to play a set, and [Record performance](#record-a-performance) to keep it as a MIDI file. Add [event lanes](#event-lanes-controllers-bend-and-programs) to a pattern to change a sound on a step. You can also [export a score](#musicxml-scores), [float an editor on another screen](#make-room-for-what-youre-working-on), or [find a command by name](#command-palette).

## Quick start

![The Windows MIDI Sequencer main window with the sample sequence open, and numbered callouts on the File menu button, the transport buttons, the position and tempo display, the Launch, Snap, Capture and Panic controls, Undo and Redo, the track list, the clip launcher, the timeline, the editor, and the status bar]({{ site.baseurl }}/assets/images/midisequencer-quick-start.png)

The picture shows an earlier layout, with a **File** button on the transport. That button is gone. Everything it held is in the menus at the top of the main window. **Undo** and **Redo** have moved up there too, and the clock button next to the tempo is gone.

1. **The menus at the top.** Use **File** to open, save, import or export a sequence. **Edit** has Undo, Redo, Paste special and Settings. **Sequence** has Key and chords, Remote control and the transport commands. **Studio** has device and clock settings. **View** shows or hides the arrangement, MIDI Mixer, event list, stage view and the Chords and Key windows, and opens the **Command palette**. **Help** opens this guide.
2. **The transport buttons** go to the start, go back a bar, play, stop, go forward a bar, go to the end, record, record a performance, loop and play the metronome. The tip of each button that has a key shows it, and follows any change you make in the keyboard shortcuts. The Record performance, Metronome and Speed buttons don't show one. Space plays and stops. The **Speed** button next to **Tap** plays the whole song faster or slower. To set where the loop goes, drag along the ruler above the timeline.
3. **The position and tempo display** shows where the playhead is, in bars and in time, and the tempo and meter. Select the position to type where the playhead goes, or press Ctrl+G. Select the tempo to change it. **Tap** beside it sets the tempo by tapping: select it, or press T, on each beat, at least four times. It shows the tempo as you tap, and two seconds after your last tap it sets the tempo at the playhead. To follow another device's clock or send MIDI Time Code, use **Studio** &rsaquo; **Clock and sync…**.
4. **Launch** sets when a clip you launch starts playing, such as at the next bar. **Snap** sets the grid that clips, notes, chords and keys snap to. It goes from 1/64 to 4 bars, with triplets too. To place a clip, a chord or a key off the grid, hold Alt while you drag it. **Capture** makes a clip from what you just played on the armed tracks, even if you weren't recording. **Panic**, in red, stops playback and every note on every device. It's a one-time action, not a mute switch.
5. **Undo** and **Redo** are in the title bar, right after the menus. They go back and forward through your changes, and their tips name the change. When there's nothing to undo or redo, the button dims. The chip at the end of the toolbar says whether the sequence is saved.
6. **The tracks.** Each track plays to one device. Select a track to set it up. **M**, **S** and **R** mute it, solo it, and arm it to record. **T** turns on [live transpose](#live-transpose) for it. Folders hold tracks, and the **Tempo and meter** track at the top holds tempo changes and tags that mark parts of the song.
7. **The clip launcher** plays clips live. Each column is a scene. Select the triangle at a clip's top left to start it on its track, or a scene at the top to start every clip in its column at once. When there are more scenes than fit, scroll over the scene names, or hold Shift and scroll over the clips, to see the rest.
8. **The timeline** is the song from start to end. Each block is a clip. A clip can loop, and one clip can be placed in many spots, so a change to it changes every copy.
9. **Clip editors** open in tabs. A notes clip has a piano roll, a pattern has a grid of steps, and a generator has its own settings. Opening another clip doesn't close the one you're editing.
10. **The status bar** shows whether the MIDI service is running, which clock the sequence follows, and how many devices it plays to. Select the number of devices to open **Studio setup**. When you point at a transport or toolbar button with the mouse or a pen, the middle of the status bar says what it does and which keys do the same, such as **Click or Space: Play or stop**. The keys are the ones you set in **Settings > Keyboard shortcuts**, and a button that can't do anything right now shows nothing.

### Make your first sequence

1. Open Windows MIDI Sequencer. A new sequence has one track that plays to the General MIDI Synth built into Windows.
2. Double-click the track's row on the timeline. A new clip appears there and opens in the editor.
3. Double-click in the piano roll to add a note. Drag a note to move it, or drag its end to make it longer.
4. Press Space to play, and Space again to stop.
5. Select **File**, then **Save**. Sequences are saved in **Documents &rsaquo; MIDI Sequences**.

To play a different device, select the track's name to open **Track setup**, and pick the device there. To play an app on the same PC, such as a DAW, pick **Default App Loopback (A)**, and set the app to listen to **Default App Loopback (B)**.

To look around first, select **File**, then **Open sample**.

To see every key command in one place, see [Key commands](#key-commands).

## Tracks and devices

Each track plays to one device, on one group and channel. **Track setup** picks them. While it's open, it shows the track you selected last, by its name or one of its clips. **As is** keeps each note on the channel it was recorded or drawn on. When a device has a timing offset set in MIDI Settings, the sequence sends to it a little early or late to line it up. You can turn that off in **Clock and sync**.

To move one track a little in time, use **Playback Offset** in **Track setup**. Below 0 plays the track sooner and above 0 plays it later, by up to 250 milliseconds either way. Use it when a device sounds a little late or early. You can also change it on the track's strip in the MIDI Mixer. It adds to the device's own offset from MIDI Settings. It only changes when the track plays: the notes stay where they are, and recording and exports don't change.

Devices show the picture and description you gave them in MIDI Settings, in the device lists, on each track and in **Studio setup**. A device without a picture shows one for how it's connected, such as USB or Bluetooth. On a device with more than one port, such as a MIDI interface, a track shows the name of the port it plays to.

To see what Windows MIDI Services knows about a device, select **ⓘ** next to it in **Track setup** or in **Studio setup**. That shows its groups and whether each one speaks MIDI 2.0 or MIDI 1.0, how early the sequencer sends to it, how often automation goes to it, and what in the sequence uses it. To change a device's name, picture, description, offset or automation interval, use MIDI Settings.

To see how much a track holds, point at its name. The tooltip says how many clips are on its timeline, and how many notes and other events they play. A clip that loops is counted each time it plays.

Folders keep tracks together. Muting or soloing a folder mutes or solos everything in it. Right-click a track for more, such as **Pin**, which keeps a track above everything that scrolls.

To mute or solo a track for just a moment, hold its **M** or **S** down. It switches while you hold it and switches back when you let go. A quick click still turns it on or off, as before. Use the mouse, a finger, or Enter while the button has the focus, in the track list or in the [MIDI Mixer](#the-midi-mixer). Space still plays and stops there, as it does everywhere. Holding a button doesn't change the saved sequence, so there's nothing to undo. A remote control can do it too, with controllers 26 and 27.

**Mute groups** let tracks take turns. In **Track setup**, or under a track's strip in the MIDI Mixer, pick a letter from A to H for **Mute group**. When you unmute a track, the other tracks with the same letter mute. For example, put three drum loops in group A, and unmuting one swaps it in for the others. Changing a track's group, and the mutes it causes, can be undone. Holding a muted track's **M** plays it, and quiets the rest of its group, only while you hold it.

<!-- screenshot needed: Track setup with Mute group set to A, and the MIDI Mixer strips with Group under Offset -->

To move a track, drag it by its name. Drop it on a folder to put it inside, or between two rows to put it there. To work on several tracks at once, hold Ctrl and select each one, or hold Shift and select the last one to get every track in between. Drag any of them and they all move, in the same order.

To give a track a color that isn't in the list, select **+** after the colors in **Track setup**, or right-click the track and select **Color**, then **Custom color…**. It's the same color picker as the one for the window's color. To match a color on your screen, select the eyedropper under the color boxes, then click the color on any monitor, or press Esc to keep the color you had.

To copy a track, right-click it and select **Duplicate track**. The copy goes right under it, with the same device, group, channel, sound, MIDI Mixer settings, automation and Playback Offset. Every clip on its timeline and in its launcher slots is copied too, so changing the copy doesn't change the original. One step undoes it.

To combine two tracks, right-click the one to fold in and select **Merge into**, then the track to keep. The track you keep keeps its device, channel, sound and color. Its clips stay as they are. Where both tracks play at the same time, what they play becomes one clip, and the same note playing twice at once becomes one longer note. Launcher slots are combined the same way, and automation lanes the kept track doesn't already have move across with everything else.

### Choose each track's sound

Most synths have many sounds, such as a piano, strings or a drum kit. A track can pick one of them for you each time playback starts. Select the track's name to open **Track setup**, then select **Sound** under **Start-up messages** to open the **Patch Browser**.

- Turn on **Sound**. Then pick a sound from the list, or type its program number. Some devices also need a bank. The device's manual says which.
- Choosing a sound sends it to the device right away, so you can hear it. **Cancel** puts the old one back.
- The list shows only names the sequencer knows the device has. The General MIDI Synth built into Windows gets the General MIDI names, or its drum kits on channel 10. Another device gets no list until it shares its own names, since it may have other sounds at those numbers; pick its sounds by number from its manual.
- A device that speaks MIDI-CI may share its own names for its sounds. To get them, select **Ask … for its sound names**. The sequencer asks only when you select that, and never asks a group whose **Play to** is off in **Studio setup**.
- When the sounds come in categories, such as the device's own or General MIDI's families, **All categories** beside the search box shows one at a time.

The track sends its sound as a program change, with its bank when you chose one, before anything else it sends when playback starts. **Start-up messages** lists anything else the track sends. Levels, such as volume, pan, reverb, chorus and modulation, show as a bar and a number, the way the mixer shows them. The [MIDI Mixer](#the-midi-mixer) changes volume, pan, expression, reverb, chorus and delay. Anything else is listed in words.

<!-- screenshot needed: a track header whose second line shows the device and the sound, such as "General MIDI Synth · 1 Acoustic Grand Piano" -->

Once a track has a sound, the second line of its header shows it after the device, such as **General MIDI Synth · Ch 1 · 1 Acoustic Grand Piano**. It isn't shown while the track is armed to record. When the header is too narrow, the line ends in "…". Point at it to see all of it. The mixer strip has less room, so it shows only the device, and its tooltip adds the sound.

### Make room for what you're working on

The toolbar starts above **Arrangement**, with the clip editors below it. Each clip you open gets its own tab. Open the same clip again to return to its tab. Select **MIDI Mixer** on the toolbar to add the mixer to the bottom group. To see the mixer and an editor at the same time, move one beside the other or into its own window.

- **Float a pane.** Right-click its tab and select **Float**. If it has no header, such as the Settings navigation or toolbar, right-click inside the pane or press Shift+F10. The menu opens where you right-click. Controls with their own menu keep it. You can move the floating window to another screen. A pane you've floated before goes back to where its window was, at the same size. If that screen isn't connected anymore, only the size comes back. The first time, Settings floats at its usual size, the toolbar in a long, narrow window that fits all its controls on one row, and **Arrangement** at the size it has in the main window, but never smaller than other floating panes start.
- **Move Settings together.** Drag the grip above the Settings navigation, or select its Float button, to move navigation and its attached pages together. Drag a page tab or page-group header to move only those pages. Open separate pages stay separate, even in the same window. Drop a page onto an attached page group's tabs to join it again. If you close a separate page, it goes straight back beside navigation, so it doesn't disappear. If navigation shows a different area, the page comes back when you pick its area. Docking it to a place you choose puts it there instead.
- **Show or hide a single tab.** A pane on its own, including Stage view, fills its floating window without changing the window size. To show its tab, open the pane menu in the title bar and select **Restore layout**. Select **Fill window** to hide the tab again. The layout remembers your choice for that pane. Adding another tab shows the tab row.
- **Dock a pane.** Drag its tab to a docking guide, or open its tab menu and select **Dock**. Choose the window and group, then **As a tab** to share the same space or **Left**, **Right**, **Above** or **Below** to see both panes. If you change your mind while a window follows the pointer, press Esc before you let go. Everything goes back where it was.
- **Move it with the keyboard.** With the pane in focus, press Alt+Minus to open its menu. This works from a text box too. Select **Move with the keyboard**. Tab picks the next place, the arrow keys pick a side, and Space picks **As a tab**. Press Enter to move it or Esc to cancel.
- **Show or hide a pane.** The **View** menu lists **Arrangement**, **MIDI Mixer**, **Event list**, **Stage view**, **Chords** and **Key**, with a check beside each one that's open. Select one to open it or close it. The toolbar and **Arrangement** can't be closed, so selecting **Arrangement** brings it forward instead. If you close a floating window that holds either of them, they come back in the main window.
- **Start over.** Select **View**, then **Layouts**, then **Reset to default layout**. To use a saved layout instead, select its name under **Load layout**.
- **Get a lost window back.** If a window is off the screen or you can't reach it, select **View**, then **Layouts**, then **Reset window positions and sizes**. You can also open the command palette, type *reset window*, and press Enter. Every window comes back onto your main screen at its usual size, including Settings and the main window. Your panes stay where they are, docked or floating. The sequencer also forgets where the windows were, so they don't go back there the next time you start it, and a pane you float again opens at its usual size. It has no shortcut, but you can give it one in **Settings > Keyboard shortcuts**.

### Command palette

The command palette finds any command by name, so you don't have to know which menu it's in. Select **View**, then **Command palette**, or press Ctrl+Shift+P in a sequence pane. Type part of a name, such as *score* or *save*, then press Enter or select the command. Up and Down move through the list, and Esc closes it. Each command shows its full name, where it lives, and its keys. A dimmed command can't run right now: select it to find out why. The command runs in the pane you opened the palette from, so Copy copies what you had selected there, not the palette's text. The shortcut leaves typing boxes and the Stage view alone. You can change it in **Settings > Keyboard shortcuts**.

The sequencer remembers where you put your panes. It saves places for clip editors, not the clips themselves. To change how much room each part of the arrangement gets:

- **The track names.** Drag the edge between the track names and the timeline to make the names wider or narrower.
- **The launcher.** Drag the edge between the timeline and the launcher to give either one more room.
- **Docked panes.** Drag the divider between two groups to give one more room.
- **One track.** Drag the bottom edge of a track to make it taller or shorter. **Tempo and meter** works the same way.
- **Compact tracks.** Right-click a track and select **Compact** to make it one line tall, so more tracks fit. If you selected several tracks, they all change. Select it again to put them back.

Double-click the edge beside the track names or the launcher, or the bottom edge of a track, to put it back the way it started. Track heights are saved with the sequence. The other sizes are saved with the app, so every sequence opens the same way.

### Move around and zoom

The bar under the timeline shows the whole sequence: a line for each track where its clips are, and the sections by name. The frame on it is what the timeline shows.

- **To move**, drag the frame, or select anywhere beside it to go there. Shift + mouse wheel scrolls through time too.
- **To zoom**, drag either end of the frame. You can also press Ctrl and turn the mouse wheel, or pinch on a touchpad or a touch screen, to zoom where you point. Dragging the frame up or down zooms too.
- **The keys at the bar's right end** zoom out, zoom in, and fit the whole sequence. On the timeline, Ctrl+plus and Ctrl+minus zoom, Ctrl+0 fits the sequence, and Ctrl+Shift+0 fits the selected clip.
- **Double-click the frame** to see the whole sequence, and again to go back.
- **Keys.** Home goes to the start of the song, and End goes to the end, where the last clip stops. The numeric keypad's minus and plus keys go to the bar line before or after the playhead, following the meter. When the timeline has focus, Ctrl+Left and Ctrl+Right move the playhead back or ahead one step of the **Snap** grid. With **Snap** off, they move one beat.
- **Drag the playhead.** Grab the playhead's handle at the top of the ruler and drag it. The pointer turns into a left-right arrow when you're on it. The playhead snaps to the **Snap** grid as you drag. Hold Alt to drag it freely. When the sequence is stopped, the playhead moves as you drag. When it's playing, the music jumps to where you let go, and any notes that were sounding stop first. Click anywhere else on the ruler to move the playhead there, or drag anywhere else to set the loop.
- **Hear the song at one spot.** Hold Ctrl and drag along the ruler. You hear every note playing under the pointer, on every track you can hear. Muted tracks stay quiet, and when a track is soloed, only soloed tracks play. Nothing moves: not the playhead and not the loop. Let go to stop the notes. The pointer turns into a hand while you hold Ctrl over the ruler.
- **Go to a position.** Select the position display, or press Ctrl+G, and type where to go as bar.beat.tick, such as 9.3.240. You can also type just the bar, like 9, or the bar and beat, like 9.3. Beats follow the meter at that bar. Press Enter to go there. If the position isn't in the song, such as beat 4 in a 3/4 bar, the box says so and the playhead stays where it was.
<!-- screenshot needed: the Go to position box under the position display, with a bad position and its message -->

The switch at the bar's left end changes it to a plain scroll bar. Right-click the bar to choose that, or to put it above the ruler instead. Both choices are also in **Settings**, under **Editing and display** &rsaquo; **Timeline scroll bar**.

### Choose a style

Select **Edit**, then **Settings** (Ctrl+Comma by default), or select the gear at the right of the title bar. Settings starts in a floating window, so you can keep your sequence in view. If you dock or close it, reopening keeps its saved place. The gear brings an open Settings window forward, or focuses its navigation if you docked it. It never closes Settings. Under **Appearance**, select **Style and color** and pick a style. Each one comes in light and dark, following the theme you choose there.

To match a color on your screen, turn on the custom window color and select the eyedropper. Click the color on any monitor, or press Esc to keep your current color.

- **Night drive** is the Sequencer's own look. It sits on the window's backdrop: solid, Mica or acrylic.
- **Tactile** is one warm gray material, with keys and clips pressed out of it and soft shadows.
- **Aluminum** is machined metal plates under a dark strip, with graphite pads and backlit readouts.
- **Vellum** is paper and ink: hairlines instead of boxes, one vermilion accent, and clips as watercolor washes.

If you pick a window color of your own, Tactile, Aluminum and Vellum take it into the material itself, so they don't use the backdrop.

## Clips, patterns and generators

There are three kinds of clips:

- **Notes clips** hold notes you draw, type, record or import. The piano roll edits them. Four tools sit together at the top of the editor: **Select** (the arrow, or V) picks and moves notes, **Draw** (the pencil, or B) adds notes, and **Erase** (or E) removes each note you click or drag across. The fourth, **Preview** (the speaker, or P), lets you hear the clip without changing it: hold the mouse button down and drag left or right, and you hear every note playing at that spot. The pointer turns into a hand while Preview is on. Draw is on to start with, and you can still drag a note to move it while you draw. **Q** moves notes onto the grid. Hold Shift while you drag notes to move them in time without changing their pitch. Drag a note's right end to make it longer or shorter, or its left end to change where it starts while its end stays put. The pointer turns into a two-way arrow over either end. When the note is selected, every selected note changes the same way. Very short notes have no ends to grab, so drag them to move them. Select **Other tracks** to see, faintly in their own colors, the notes the other unmuted tracks are playing at the same time. Solo doesn't hide them.
- **The piano roll counts the song's bars**, the same as the timeline. A clip that starts at bar 5 starts at 5 on the ruler, and the beats show as 5.2, 5.3 and so on when there's room. The grid follows the meter where the clip plays, so a clip after a meter change gets the new meter. A clip that's only in the launcher counts from 1. Every key on the left has its name when the rows are tall enough, and a note that's wide enough shows its name too.
- **Pattern clips** are step sequences, for drums or for melodies. Each lane has its own number of steps, so lanes can drift against each other and come back together. Steps can have a chance, or play only on some passes. **Swing** pushes every second step later. A step can be as short as 1/32 or as long as a whole note, with triplets in between. To change the order of the lanes, drag a lane by its name. The same **Select**, **Draw** and **Erase** tools sit at the top of a pattern: **Draw** turns steps on, **Erase** turns them off, and **Select** lets you click a step to change its settings without turning it off. With Draw, clicking a step that's already on only selects it. **Make notes** turns a pattern into a notes clip that plays the same thing.
- **Generator clips** make their notes as they play. A **Euclidean rhythm** spreads hits as evenly as it can over a number of steps. A **Chance melody** picks notes from a scale. An **Arpeggiator** plays the notes you hold, or another track's notes, one after another. A **Strum** strums the chords on the Key and chords row, or another track's, the way a guitar, a ukulele or a piano plays them. **Block chords** plays those chords as they are, on a rhythm you pick. Eight more grow, learn, and spell their notes: **Life**, **Life drums**, **Learn**, **Words**, **Evolve**, the **Infinity series**, **L-system**, and **Change ringing**.

Right-click the timeline or an empty launcher slot to make any of them. The generators are under **New generator**.

To move a clip, drag it to another time, another track, or another launcher slot. Hold Ctrl as you let go to place it again instead of moving it. Both spots then play the same clip, so a change to one changes both. Drag a clip from the launcher onto the timeline, or from the timeline into a launcher slot, to place it there too. Hold Shift while you drag to keep the clip on its own track, so it moves only in time, or between that track's launcher slots.

### Select several clips

You can select many clips at once, on one track or on several, and then move, copy or delete them together.

- **Ctrl+click** a clip to add it, or to take it out again.
- **Shift+click** a clip to select every clip from the selected one to it. On one track, that's the clips that start between the two. On different tracks, it's every clip that starts between the two, on those tracks and every track between them.
- **Drag across empty space** on the timeline to draw a box. Every clip the box touches is selected. Hold Ctrl as you start the box to add to what's already selected.
- **Ctrl+A** selects every clip, and **Esc** selects none. Click the timeline first, so it has the focus.
- **Drag any selected clip** to move them all. They move by the same amount, on the **Snap** grid, and each one keeps its place above or below the others. They stop at the start of the song and at the first and last track. If one of them would land on a folder, they don't move. Hold Ctrl to place them again instead of moving them, and Shift to keep each one on its own track. Several clips can't go into one launcher slot.
- **Delete** removes them all, and **Duplicate** (Ctrl+D) places them all again right after the last one ends. Each is one step to undo. Click one of the selected clips without dragging to select only that one.
- **Ctrl+C**, **Ctrl+X** and **Ctrl+V** copy, cut and paste the selected clips when the timeline has the focus. A paste goes at the playhead, with the top clip on the selected track, and the clips keep their spacing in time and between tracks. The pasted clips play the same clips as the ones you copied, like a Ctrl+drag, so a change to one changes both. Right-click one and select **Make unique** to change it on its own. Copied clips stay inside the Sequencer. Copying anything else, here or in another app, replaces them, and Ctrl+V pastes that instead.
- **Alt+Left** and **Alt+Right** move the selected clips back or ahead one step of the **Snap** grid. With **Snap** off, they move a sixteenth note.

From the keyboard, Left and Right go to the clip before or after on the selected track, and Up and Down go to the clip on the track above or below that's nearest in time. If that track has no clips, the track itself is selected, and the next Up or Down keeps looking near the same time. Each move is read out by a screen reader: the track, the clip, the bar and beat it starts on, and how many clips are selected.
<!-- screenshot needed: several clips on two tracks selected with a box, being dragged together -->

### Cut, join and resize clips
To cut a clip in two, select the razor (the scissors above the tracks), then select the clip where you want the cut. The cut lands on the grid. Press Esc or select the scissors again to put the razor away. You can also right-click a clip and select **Split here**. To join clips, select one, hold Ctrl and select the others on the same track, then right-click and select **Merge clips**. They become one clip, with the same gaps between them.

To make a clip longer or shorter, drag its right end. What happens depends on whether the clip loops. A **Linear** clip gets longer, with empty bars to draw in, or shorter. A clip set to **Loop** repeats to fill the space you drag out. To choose, right-click the clip and select **Loop** or **Linear**. You can also select the length (like **4 bars**) at the top of the clip editor, which has the Loop switch and lets you type an exact length in bars and beats. New notes clips on the timeline start out linear, and clips you make in the launcher start out looping. If a linear clip plays in more than one place, the sequencer asks whether to change only the one you dragged or every place it plays. Changing only one makes it a separate copy, with "(copy)" added to its name. It loses the link mark that shared clips show, so changing it no longer changes the others.

### Zoom and scroll the piano roll

<!-- screenshot needed: the clip editor's tool group with Select, Draw, Erase and Preview, Preview on, and the hand pointer over the notes -->

<!-- screenshot needed: the bar above the piano roll with Zoom out, the zoom slider, Zoom in, Show the whole clip, the Rows buttons, Follow and Hear, and the scroll bars under and beside the roll -->

The piano roll has a scroll bar under it, and one beside it when the note rows don't fit. The bar above the roll has buttons for the view:

- **Zoom out**, the zoom slider and **Zoom in** change how much of the clip you see. **Show the whole clip** fits all of it.
- **Rows** has buttons for shorter and taller note rows. Shorter rows show more notes at once. Taller rows make each note easier to see.
- **Follow** turns the page when the playhead leaves the view while the sequence plays. It starts off, and the app remembers your choice.
- **Hear** plays notes when you select or move them. Click a note to hear it, and drag it up or down to hear each new pitch. It starts off, and the app remembers your choice.

The keyboard, mouse and touch work too, while the piano roll has focus:

- Ctrl+plus and Ctrl+minus zoom in and out around the playhead, or the middle of the view. Ctrl+0 shows the whole clip.
- Ctrl and the mouse wheel, or a pinch, zoom where you point.
- Shift and the mouse wheel, or a two-finger swipe sideways, scroll through the clip. You can also drag along the ruler.
- Ctrl+Shift or Alt with the mouse wheel makes the note rows shorter or taller.

A clip longer than 8 bars opens with about 4 bars in view, so the notes aren't too small to work with. It opens at the playhead's bar when the playhead is in the clip, and at the first note when it isn't. Shorter clips open to fit.

The pattern editor gets a scroll bar too when its steps don't fit, and Shift and the mouse wheel scroll it.

### Cut, copy and paste notes

Select notes in the piano roll, then press Ctrl+C to copy them or Ctrl+X to cut them. Press Ctrl+V to paste. The **Edit** menu at the start of the bar above the roll has **Cut**, **Copy** and **Paste** too, and so does the top of the roll's right-click menu.

- **Where the notes land.** A paste goes at the playhead when you can see it in the roll, or at the start of the view when you can't. **Paste** on the right-click menu puts them where you right-clicked, on the grid. The clip gets longer if it needs to.
- **The pasted notes are selected**, so you can drag them where you want them.
- **To copy by dragging**, hold Ctrl and drag a selected note. The selected notes are copied to where you let go.
- **To make a new clip**, select a track and press Ctrl+V when the piano roll doesn't have focus. The notes go in a new notes clip at the playhead.

Each cut or paste is one step to undo.

Copied notes go on the clipboard in forms other apps can read, with their full MIDI 2.0 detail. You can paste notes from apps that use the same forms, and messages copied in Windows MIDI Monitor. If you make MIDI software, see [MIDI clipboard formats for copy and paste]({{ site.baseurl }}/kb/midi-clipboard-formats/).

**From Hooktheory.** Copy a melody, chords or both in Hooktheory, then press Ctrl+V in the sequencer. The melody goes into the open clip when the piano roll has focus, or into a new notes clip on the selected track at the playhead. The chords and keys go on the Key and chords row, in place of the chords already there. The status line says if anything was left out, or changed to the nearest chord or key the sequencer has. Tempo and meter don't come with it. You can't copy from the sequencer back to Hooktheory.

### Change many notes at once

<!-- screenshot needed: the Change selected notes dialog, with velocity set to Add and pitch set to Set to -->

The bar above the piano roll has tools that change notes for you. They change the notes you selected. If you didn't select any, they change the whole clip. The bar says how many notes are selected, so you always know which it will be. Right-click empty space in the piano roll, or a selected note, to get the same tools there. Right-clicking a note that isn't selected still deletes it.

Tools with settings open a small panel on the right. The piano roll shows what the tool will do as you change the settings, and nothing changes until you select **Apply**. Every tool is one step to undo.

- **Select** picks notes for the other tools: the top note of each chord (usually the melody), the bottom note (usually the bass), every second note, notes on or off the beat, notes in a range of velocities or pitches, or notes outside the song's key. **Notes before the playhead** and **Notes after the playhead** go by where each note starts. A note that starts before the playhead counts as before it, even if it's still sounding there. These two look at the whole clip and replace what was selected. **Move to a new track** puts the selected notes in a new clip on a new track that plays to the same device, so you can split a piano part into melody and chords.
- **Change selected notes**, under **Select**, changes the velocity, length, start or pitch of every selected note at once. For each one, pick **Keep**, **Set to**, **Add**, **Scale by %** or **Randomize ±**, and type a number. Velocity goes from 1 to 127. Lengths and starts are in ticks, and a quarter note is 960 ticks. **Set to** for the start puts the first note there, and the others keep their distance from it. **Scale by %** for the pitch spreads the notes out from the lowest one, or squeezes them together. Notes stay in range: a velocity from 1 to 127, a pitch from 0 to 127, and a start inside the clip. It's one step to undo.
- **Move to another track**, under **Select**, moves the selected notes to a track you pick. They keep their place in the song. If that track already plays a clip there that holds all of them, and doesn't play it anywhere else, they go into it. Otherwise they go into a new clip on that track, from the start of the bar. The clip you're editing has to be on the timeline. It's one step to undo for both tracks.
- **Timing** has **Quantize**, with a strength setting that tightens the timing but keeps some of the feel, and swing. **Humanize** adds small changes so a part drawn on the grid sounds played. It changes notes on the beat less than notes between beats. **Groove from another clip** copies the timing and accents of one clip onto another. **Speed up or slow down** pushes notes closer together or further apart as they go. **Ratchet** turns each note into fast repeats, for drum rolls. **Trill** turns each note into a fast back and forth between it and a note above it, such as the next note in the key. Pick how fast it goes, which note it starts on, and whether it ends on the main note. A note too short for a trill stays as it is. **Reverse** plays the notes backward.
- **Detect beat and insert tempo**, under **Timing**, is for a part you played without the metronome. It finds the beat you played and adds tempo changes so each of your beats lands on a beat of the song. Your notes move with the new tempo, so they still sound exactly when you played them, and now they line up with the bars. It listens to the selected notes, or the whole clip if none are selected. Tell it which note value you felt as the beat (quarter, eighth or half notes), about how fast you started, and how much your tempo moves: **Steady** keeps one smooth tempo, and **Free** follows every beat. Then pick what happens to the other tracks. **Keep other tracks on their beats** leaves them where they are in the bars, so they follow the new tempo. **Keep other tracks at the same real time** moves them too, so the song sounds the same as before. The clip has to be on the timeline, in one place, and not looping, because a clip that plays at more than one time can't follow one tempo. After the last beat, the tempo goes back to what it was. It's one step to undo.
<!-- screenshot needed: the Detect beat and insert tempo dialog, and the Tempo and meter row afterward with its new tempo changes -->
- **Length** has **Legato**, which makes each note last until the next one starts, plus a fixed length and a percent of each note's length. **Clean up** fixes notes that overlap the same note, removes duplicates, and removes very short notes.
- **Pitch** has semitone and octave steps, and steps by notes of the song's key, so a melody stays in key. **Fit to the chords** moves notes that clash with the chord on the Key and chords row. **Voicing** changes chords: inversions, close and open voicings, drop 2 and drop 3, an extra octave below, and **Smooth voice leading**, which picks the inversion of each chord that moves the least from the one before. **Invert** turns a melody upside down around a note you pick.
- **Velocity** sets, raises, ramps, accents or randomizes velocity. The same panel works for release velocity and for each note's chance of playing.
- **Strum**, under **Timing**, spreads the notes of each chord a few milliseconds apart, like a hand across strings. Pick a shape and drag the curve, or type the time. Choose the direction (or down on the beat and up off it), which note lands on the beat, and whether the bass stays on the beat. With the bass on the beat, the lowest note plays on the beat and the rest come after it, and which note lands on the beat doesn't apply. Each note's end stays where it was. Strumming again replaces the last strum, and **Remove strum** puts the notes back where they were. You can also select **Strum** in the bar and drag on a chord: drag right and the strum's last note follows the pointer, drag up to strum up, and let go to keep it.
- **Glide** and **Vibrato**, under **Pitch**, bend each note on its own with MIDI 2.0 per-note pitch bend. Glide slides each note in from the pitch of the note before it. Vibrato makes long notes waver after a moment. Only a MIDI 2.0 instrument hears them. Set the bend range to match your instrument, or send it. **Remove glide and vibrato** takes them away.

To draw velocities as a straight line, hold Ctrl and drag across the velocity lane under the roll. The selected notes under the line, or every note under it when none are selected, take their velocity from the line.

When two notes with the same number overlap on one channel, the bar shows a warning you can select to fix them. Most instruments stop the sound at the first note off, so the second note gets cut short.

### How velocities are shown

A note keeps its velocity as a 16-bit number, so it can be any of 65,535 steps instead of MIDI 1.0's 127. **High-resolution values** picks how that number is shown. It's in Settings, under **Editing and display** &rsaquo; **Note names**. Windows MIDI Glass, Windows MIDI Patchbay and Windows MIDI Monitor use the same choice.

- **0-100%**, the starting choice, shows a percentage, like 61.04%.
- **0-127** shows the same velocity on the MIDI 1.0 scale, like 77.52. A whole number from 1 to 127 that you type here plays as that exact MIDI 1.0 velocity.
- **Raw values** shows the exact 16-bit number, like 40,000, with the digits grouped the way your region groups them. It's handy when you're debugging.

For 0-100% and 0-127 you can also pick 0 to 4 decimal places. The default is 2. **Default for these MIDI apps** changes the choice for every app that uses it, and **In this app** picks one just for the sequencer. Other open apps use a new default after you restart them.

The choice changes the piano roll's velocity lane, the velocities in the note details beside the piano roll, and a pattern step's **Velocity** box. It only changes how the number looks. Your sequence files keep every velocity exactly as it was, and looking at a velocity never changes it. A velocity only changes when you type a new one, and then it's rounded to the nearest of the 65,535 steps. It can't go below the quietest step, so typing 0 gives the quietest velocity.

If you picked a **Value format** in an earlier version of the sequencer, the first time this version starts it moves your pick to **In this app**. MIDI 2.0 becomes **Raw values**, MIDI 1.0 becomes **0-127** with no decimal places, and Percent becomes **0-100%** with the default's decimal places.

Some places still use their own units: the event list and **Change selected notes** use 1 to 127, and the velocity settings in generators and the **Velocity** tool use a percent.

### Automation inside a clip

<!-- screenshot needed: a notes clip in the editor with a lane under the piano roll, a few points on it, and the + Lane button -->

A notes clip can have its own automation lanes, under the piano roll. They change a controller, pitch bend, pressure or program, the same as a track's lanes, but they belong to the clip. They go with it wherever it plays, and they line up with its notes.

- **To add a lane**, select **+ Lane** under the piano roll, then pick what it changes.
- **To add a point**, click the lane. Drag a point to move it. Hold Shift while you drag to keep its value, so it moves only in time.
- **To draw**, hold Ctrl and drag along the lane.
- **To change or delete a point**, double-click it or right-click it, then select **Set value…**, **Hold** or **Delete point**. You can also select a point and press Delete.
- **To rename, clear or delete a lane**, right-click it. Double-click a lane's name to rename it.
- **From the keyboard**, Alt and the arrow keys pick a point. Then Left and Right move it a step of the grid, Up and Down change its value (hold Shift for bigger steps), and Shift+F10 opens its menu.

Each change is one step to undo.

### Start a pattern from a template

Not sure where to start? **Templates**, at the top of a pattern, has starter patterns, like the presets on a drum machine.

- **For a drum pattern**: drum machine classics (four on the floor, rock, disco, funk, shuffle, and breakbeat), electronic styles (house, techno, electro, UK garage, drum and bass, and dubstep), hip hop (boom bap, lo-fi, trap, and drill), and Latin, Caribbean, and African rhythms (reggaeton, Afrobeats, bossa nova, reggae one drop, and son clave).
- **For a melodic pattern**: basslines (acid techno, acid house, rolling techno, offbeat house, disco octaves, synthwave, funk, electro, trance gallop, UK garage, dub, trap 808, walking bass, and minimal techno) and sequences (a Berlin school sequence and an up and down arpeggio). Pick a key first, under **Key**. The sequencer remembers it until you close the window.
- **New acid line**, right under **Key** in a melodic pattern's Templates, makes up a random acid bassline in that key: 16 sixteenth notes from the natural minor scale, starting on the root, with some notes an octave up and some accents and slides. Each click makes a different line. Like a template, it asks first if the pattern already has steps.

Point at a template to see the tempo the style is usually played at. Using a template doesn't change your sequence's tempo.

If the pattern already has steps, the sequencer asks what to do. **Replace** swaps them for the template. **Merge** keeps your steps and adds the template's. Each drum goes on the lane that already plays it, and a drum you don't have gets a new lane. Where you both have a step, the template's step is used. Either way, **Undo** puts the pattern back the way it was.

The drum templates use the General MIDI drum notes. They sound right on the General MIDI Synth built into Windows, and on most drum machines, when the track plays on channel 10.

### Hear the steps

To hear each step as you add it, leave **Hear steps** (the speaker button at the top of a pattern) on. When you turn a step on, its sound plays, so you know which drum a lane plays before you start the sequence. In a melodic pattern, the up and down arrow keys play a step's new note too. Turn the button off to add steps quietly. The sequencer remembers your choice.

To change a number such as **Steps** or **Swing**, type it, or click in the box and then scroll or use the up and down arrow keys. With touch or a pen, up and down buttons appear beside the box when you tap it.

### Drum timing

<!-- screenshot needed: a drum pattern with the Timing pop-up open, a lane's push or pull box next to M and S, a step with a nudge line, and a lane with its own step size -->

A drummer doesn't play every hit right on the grid. These settings change when the hits play, without changing the steps.

Select **Timing** at the top of the pattern for the whole pattern:

- **Swing on** picks what swing moves: **Every second step** (as before), **Eighth notes** or **Sixteenth notes**.
- **Groove** gives the pattern a feel, such as **Swing 62% (sixteenths)**, **Triplet shuffle**, **Laid back (beats 2 and 4 late)** or **Pushed (notes between the beats early)**. **From another clip** takes the feel of a clip you pick. **Groove amount (%)** sets how much of it you get.
- **Flam and drag spacing (ms)** and **Grace hit velocity (%)** set how far apart and how loud the extra hits of a flam or a drag are.

Each lane can have timing of its own. Select the box next to **M** and **S** in the lane's header, or select **Lane timing…** in the lane's menu:

- **Push or pull** plays the whole lane a little early or late, up to 50 ms either way. A snare played a touch late sounds relaxed. Set **Measured in** to **Ticks** to count in ticks instead.
- **Swing of its own** gives the lane its own **Lane swing (%)**.
- **Step size** gives a drum lane steps of their own length, like triplet hi-hats over a straight kick. The lane's cells are drawn by time, so they line up with the other lanes.

And each step:

- **To nudge a step**, hold Ctrl and drag across it. A line in the cell shows how far it moved. With a step selected, Ctrl+Left and Ctrl+Right nudge it too. Add Shift to move it one tick at a time.
- **Flam or drag**, in the step settings, plays one or two softer hits just before the step.
- **Ratchet timing**, in the step settings, makes a ratchet's repeats **Even**, **Speeding up** or **Slowing down**.

### Accents, ghost notes and fills

<!-- screenshot needed: a drum pattern with accented and ghost steps, the Accent row under the lanes, the velocity bars, a Fill step, and the Dynamics pop-up open -->

With **Draw**, a click turns a step on. With **Erase**, a click turns it off, and with **Select**, a click only picks the step. To change how hard a step hits, Shift+click it. Each Shift+click goes to the next level: **Accent**, then **Ghost**, then **Normal**. From the keyboard, press Shift+Space. The step settings have a **Level** box too. Accents are drawn bold with an amber edge. Ghost notes are faint, with a dashed edge.

- **The Accent row**, under the drum lanes, makes every lane louder on the steps you mark. Click a cell in it, or select a step and press A.
- **Velocity bars**, at the top of the pattern, shows a bar for each step of the selected lane. Drag across the bars to draw the velocities. Ctrl+Up and Ctrl+Down change a step's velocity. Add Shift for a smaller change.
- **Fill** and **Not fill** are step conditions. A Fill step plays only on the last pass of every few passes, and a Not fill step plays on the others. Use them for a drum fill at the end of each phrase.
- **Dynamics**, at the top of the pattern, sets how soft ghost notes are (**Ghost velocity (%)**), how loud accents are (**Accent amount (%)** and **Accent row amount (%)**), and how often fills come (**Fill every (passes)**).

### Slides in a melodic pattern

<!-- screenshot needed: a melodic pattern with Slide steps on, and the Slide pop-up open with MIDI 2.0 per-note pitch bend picked -->

In a melodic pattern, a step with **Slide** on slides into the next step, the way a 303-style bassline does. The **Slide** button at the top of a melodic pattern picks how the slide is played, because instruments do it in different ways. The button shows the way you picked, such as **Slide: portamento**.

- **Overlap notes** is the way it's always worked. The sliding note keeps sounding a little into the next one. Most 303-style synths glide when one note overlaps the next. Nothing else is sent.
- **Portamento controllers** keeps the overlap and also sends Portamento On/Off (CC 65) before every note: on for a note that's slid into, off for the rest. Before a slide it sends Portamento Time (CC 5) too. Set **Slide time (ms)** for how long a slide takes. There's no standard for what a CC 5 value means, so the sequencer just spreads 0 to 500 ms across 0 to 127. Synths read it their own way, so try a few times until it sounds right. This works on MIDI 1.0 and MIDI 2.0 synths that respond to portamento.
- **MIDI 2.0 per-note pitch bend** makes an exact slide. The notes don't overlap. Instead, the note slid into starts at the pitch of the note before it and bends to its own pitch over the **Slide time (ms)**, using per-note pitch bend on just that note. Set **Bend range (semitones)** to match the instrument's per-note pitch bend range. A jump wider than the range isn't bent. Only a MIDI 2.0 instrument hears per-note pitch bend.

The last step slides into the first step of the next pass, the same as the notes do. Humanize moves the slide messages along with their notes, and **Make notes**, Standard MIDI File and MIDI clip file export keep them. A DAWproject file gets the portamento controllers as automation, and the per-note pitch bend as each note's own pitch. A Standard MIDI File can't hold per-note pitch bend.

### Lane tools

Select or right-click a lane's name to open its menu. With a step selected, Shift+F10 opens it too. It has tools that change the lane's steps:

- **Shift steps left** and **Shift steps right** (Alt+Left and Alt+Right) move every step one place. A step pushed off one end comes back at the other.
- **Reverse steps** plays the lane backward.
- **Random fill** turns on steps at random, as many as you pick. They're new each time, and stay as they are after that.
- **Clear steps** turns every step off.
- **Copy steps** (Ctrl+C) and **Paste steps** (Ctrl+V) copy a lane's steps onto the selected lane, in this pattern or another. **Paste as a new lane** (Ctrl+Shift+V) adds them to a drum pattern as a new lane.

Copy steps also puts a text picture of the lane on the clipboard, which you can paste into a message. The sequencer doesn't read that text back.

### Event lanes: controllers, bend and programs

<!-- screenshot needed: a drum pattern with two event lanes under the drum lanes (a CC 74 lane and a pitch bend lane) with value bars in the steps, the + Add an event lane row, and the step settings showing a value -->

A pattern can change more than notes. An **event lane** is a row of steps under the note lanes. Each step that's on sends one message, such as a controller value, a pitch bend, a channel pressure, or a program change. Use them for a filter that opens on a beat, a bend on the last step, or a program change at the start of a bar. The notes and their lanes aren't changed. A pattern can have event lanes and no note lanes at all.

- **To add a lane**, select **+ Add an event lane** under the lanes. Pick **Control change (CC)**, **Pitch bend**, **Channel pressure**, **Program change**, **Registered parameter** or **Assignable parameter**, and what it changes. A name is optional. The channel box shows when the track keeps each message's own channel.
- **To turn a step on**, pick **Draw** and click it. It starts in the middle of the range. A program step starts at program 1. With **Erase**, a click turns it off.
- **To set a value**, drag up or down on a step that's on. The bar in the cell is as tall as the value. Or select the step and type it in the step settings: a percent, plus or minus 100 for pitch bend, or a program from 1 to 128, the same as in automation lanes.
- **The step settings** also have **Chance (%)**, **Condition** and **Nudge (ticks)**. They work the way they do for a note step.
- **The lane's header** shows its name, what it sends and its length. Select **M** to mute it. Select or right-click the name for its menu: **Rename lane…**, **Lane timing…**, **Mute lane**, shift, reverse, clear, copy and paste, **Steps**, move up and down, and delete. A copy of an event lane only pastes into an event lane, never into a note lane.

Each step sends its message once, where it lands after the pattern's swing and groove, the lane's push and the step's nudge. There's no length, velocity, ratchet or flam, and Humanize leaves event steps alone, so a controller change plays exactly where you drew it. When an event and a note land on the very same tick, the event goes first. Event steps play the same every time, because chance comes from the clip's seed.

A value stays until something else changes it: another event step, the matching automation lane when it changes, or when the automation starts again at the start of a clip, a jump or a loop. If a track or a clip has an automation lane that sends the same message on the same channel, the sequencer warns you. Both still play.

Two event lanes in one pattern can't send the same message on the same channel from one track. A change that would do that is refused, and the message names the lane. A track that sets every message to one channel can make two lanes the same. If your song already has that, or a file or a track change makes it, the sequencer warns you once and plays both lanes, in the order they're listed. Nothing else is blocked.

When you start playing in the middle of a song, event steps from before that point aren't sent. Playback doesn't catch the device up on them. **Make notes** and Standard MIDI File and MIDI clip file export keep event messages. A MusicXML file has no controllers, so the export leaves them out and counts them in its report.

A song with event lanes is saved in a newer file format. An older sequencer warns that the song is from a newer version, and doesn't know what event lanes are. A starter template keeps a pattern's event lanes when you replace its steps.

From the keyboard, press Down from the last drum lane to go to the first event lane. In a melodic pattern, press Page Down. In an event lane, Left and Right move between steps, and Up and Down move between lanes. Space and Enter turn a step on or off, and Delete turns it off. Ctrl+Up and Ctrl+Down change the value of a step that's on, by a percent, a program or a bend step (add Shift for ten). Ctrl+Left and Ctrl+Right nudge it, and Alt+Left and Alt+Right shift the lane. Ctrl+C, Ctrl+V and Ctrl+Shift+V copy and paste, and the menu key or Shift+F10 opens the lane's menu. Each change is one step to undo.

Copy and paste work the same way in a docked or floating editor, and **Edit** > **Copy** and **Paste** do it too. If you haven't copied an event lane, Ctrl+V pastes messages from the clipboard, the same as it does elsewhere. The editor remembers the selected event step when you switch to another tab or to another placement of the same pattern.

### Humanize patterns and generators

<!-- screenshot needed: the Humanize button at the top of a pattern, with its pop-up open -->

Every pattern and generator has a **Humanize** button at the top. It plays each note a little early or late, and a little louder or softer, the way a person would, so a part doesn't sound like a machine.

- **Timing (ms)** is how far each note can move. 0 turns it off. About 5 to 15 ms feels relaxed. 30 ms or more sounds sloppy.
- **Velocity (%)** is how much louder or softer each note can play. 0 turns it off.
- **Tighter on the beat**, on to start with, moves the notes on a beat less, so the beat stays steady.

It comes from the clip's seed, so it plays the same way every time, and **Make notes** and export match what you hear. A pattern moves a little differently each pass. A generator does too when **Each pass** is set to **Changes**.

### Enter a note

<!-- screenshot needed: a note field showing "E2 52", with its keyboard picker open below it, and a drum note field with its drum list open -->

Every place you enter a note number works the same way. That's a Euclidean ring's note, a pattern lane's note (**Change note…** in the lane's menu), a melodic step's note, a Life drums row (right-click a row and select **Choose the drum…**), a generator's lowest and highest note, the Strum's mute and open keys, the metronome's note, and the **Invert** note in the note tools.

- **What it shows.** The note's name and number, such as "E2 52". For drums it shows the General MIDI drum name instead, such as "Side stick 37". Middle C is C3 unless you change it under **Middle C** in Settings ([Where is Middle C?]({{ site.baseurl }}/kb/where-is-middle-c/)), and names use sharps or flats as **Note names** in Settings says.
- **Typing.** Type a number, or a name such as C#3 or Db3. In a drum field you can also type the start of a drum's name, such as "snare". Enter keeps what you typed, and Esc puts the old note back.
- **Keys.** Up and Down move a semitone. Page Up and Page Down move an octave.
- **The keyboard button** opens two octaves of keys to click, with arrows to change the octave. In a drum field it opens a list of drums instead, with a **Find a drum** box. Shift+click a key or a drum to hear it without picking it. From the keyboard, Left and Right move a semitone, Up and Down an octave, Enter picks the key and Space plays it.
- **Listen** picks the next key you play on the track's source, or on any input when the track has none. It shows "Play a key…" while it waits. It stops after 10 seconds, or when you press Esc.

### Generators

A generator shows all of its settings in the editor. Select **Type** to change what kind of generator it is. Where a generator has steps, **Each step** sets how long they are, from 1/32 up to a whole note, with triplets in between. The arpeggiator and Strum have the same choices.

- **A Euclidean rhythm** draws its rings. Each dot is a step, and the lit dots are the hits. Drag around a ring to turn it, so its hits start later. Scroll over a ring to add or take away hits. The table next to it sets each ring's note, hits (**Pulses**), steps, turn (**Rotate**), velocity and chance. **Preview (2 bars)** shows two bars of the result.
- **A chance melody** shows its first four passes, with new notes outlined, so you can see how much changes each time round.
- **An arpeggiator** is described in [Arpeggiator](#arpeggiator) below.
- **A Strum** is described in [Strum](#strum) below.
- **Block chords** is described in [Block chords](#block-chords) below.
- **Life** plays the Game of Life on a board with a column for each step and a row for each note of the key. Draw the first pass's cells on the board, or start with a scatter or a shape such as a glider. Each pass is the next generation: a cell with two or three neighbors lives on, and an empty cell with three is born. The edges wrap, so a glider that walks off the end of the bar comes back in at the start. Select any pass under the board to see it, and **Set as start** to begin there.
- **Life drums** does the same with a row for each drum. Select a drum's name on the board to change it.
- **Learn** learns which note tends to follow which (a Markov chain) from a tune, a clip you pick, or words you type, then makes up new melodies in that style, in the key you choose. **Memory** sets how many notes back it remembers. The drawing shows the moves it learned, with this pass's lit. It learns only from what you give it.
- **Words** spells what you type as a melody. The letters climb the scale, a space rests, a period ends on the root, a question ends on the fifth, and capitals are louder. You hear the changes as you type.
- **Evolve** makes eight changed copies of each pass and plays the one that best fits the rules you weight, such as small steps or a motif that comes back. The drawing shows the copies and which one won, and the line under it shows the score climbing.
- **The infinity series** plays Per Nørgård's endless melody, which contains itself: every fourth note is the whole series again. Add voices to hear it against itself at half speed.
- **An L-system** grows a drawing from a short rule, like a plant, and the melody follows the drawing up and down. Pick a shape, or open **Rules** to write your own.
- **Change ringing** rings bells the way bell towers do, in a new order every row, with methods such as Plain Bob and Grandsire. The drawing is the method's blue line.

The melodies have a **Key and range**. Pick the key and the scale, or **Song key** to follow the Key and chords row (see [Following the key and chords](#following-the-key-and-chords)), and drag either end of the lit part of the keyboard to set the range, or drag its middle to move it. Scroll over the keyboard to move the range an octave. A chance melody and Learn can also keep to a **Max interval**, and **Resolve to root**.

Life, Learn, Words, Evolve, the infinity series, L-systems, and change ringing also have a **Velocity** section. Its chips pick how loud each note plays. Each generator's own ideas come first, such as **By age** for Life (new cells loudest), **By surprise** for Learn, **As spoken** for Words, and **Handstroke/backstroke** for change ringing. **Steady**, **On the beat**, **Swell**, and **Random** work for all of them. After Learn learns from a clip, **As learned** plays the clip's loud and soft notes. The drawing shows this pass's notes over the range they play in. Drag the top or bottom edge of the band, or drag its middle to move it, or scroll over it to move it 10%.

Learn, Life, Life drums, Evolve, and change ringing can **Listen to** another clip or a whole track, even one that's a generator. Pick it from the list, and they learn from it straight away: Learn learns its melody, Life drops a pass of its notes onto the board as new cells, Evolve starts from it and gets a **Similarity** slider, and change ringing rings its most played notes as its bells. Turn on **Keep listening**, and each pass hears what the source played during the pass before, so it changes as the source does. A clip is heard as if both started together, and a track is heard where the listener plays. Two clips can even listen to each other, each a pass behind.

A generator plays the same notes on every pass, unless you set **Each pass** to **Changes**. The ones that grow, learn, and spell start out changing. The **Seed** is where its chances start. The same seed always plays the same way. You can type words as the seed, such as "Midnight drive," and the same words play the same way on any PC. To hear something different, select the button next to the seed to pick a new one.

### Play a generator live

You can move a generator's settings with the knobs and sliders on a MIDI controller while the music plays, keep a pass you like, and roll a new seed.

- **Learn a controller.** Right-click a setting (or press Shift+F10 or the Menu key on it), and select **Learn controller**. Then move a knob or slider on your controller. That knob now moves the setting. The menu shows which controller it is, and **Forget controller** takes it off again. Learn listens to every MIDI device on the PC and to the sequencer's own remote control endpoint. Press Esc to stop listening. It stops by itself after 30 seconds.
- **What you can learn:** **How busy** (the chance melody, Evolve and the infinity series), Life's **Density** and **Rule**, Evolve's **Changes to each copy**, **Each step** in the generator's header (the arpeggiator's rate, and every other generator's step), the **Rhythm** of Block chords, the Strum's shape, and in **Key and range**, the **Key** and the keyboard that shows the range. The keyboard moves the whole range an octave at a time. Moving the key turns **Song key** off, since the controller picks the key.
- **Each setting gets one controller.** The controllers are saved in the sequence, with the generator. The device is found by its name, so the sequence works on another PC with the same device.
- **What you hear.** A move is heard within about a tenth of a second, from the next step the sequencer hasn't sent yet. Notes already playing finish as they started, so nothing gets stuck. A controller that moves a setting isn't played or recorded on a track. A controller learned from the remote control endpoint moves the setting instead of doing what the remote control map says.
- **Undo.** Every move between Play and Stop is one step called **Controller moves**. It's made when you press Stop, or as soon as you change something else or press Undo. While stopped, it's made a second after the knob stops moving.
- **Both kinds of controller work.** A MIDI 1.0 controller has 128 positions and a MIDI 2.0 controller has about four billion, so a MIDI 2.0 knob can reach every value of a long setting. The bottom of a knob's travel is the lowest value and the top is the highest, and choices such as Life's rules each get an equal share of the travel.
- **Freeze** in the generator's header keeps playing the pass that's playing now, over and over, until you turn it off. It shows when **Each pass** is **Changes**. Moving a setting while a generator is frozen changes that pass, and turning Freeze off goes back to the passes as they come. Freeze isn't saved, and Stop doesn't turn it off. A generator that listens to another track still hears it while frozen, so its frozen pass can change when the track does.
- **New seed** is the button next to the seed. It picks a new seed, so chance and choices come out differently. You can undo it.
- **Remote control.** Controller 24 on a track's channel freezes the generators the track is playing (64 and up is on), and the sequencer sends it back, so a surface can light up.

![A generator setting's menu with Learn controller selected. Forget controller is off because no controller is assigned yet.]({{ site.baseurl }}/assets/images/midisequencer-learn-controller.png)

### Parts the chord generators share

The Arpeggiator, the Strum and Block chords are laid out the same way. Where the chords come from is always at the top of the first column, and **Transpose** is at the bottom. On a narrow window, the right column moves under the rhythm.

- **Chords from** (the Arpeggiator says **Notes from**) has three tiles, always in this order: **Chords row** plays the chords on the Key and chords row, **Another track** plays what another track is playing, and **Keys you hold** plays the keys you hold on the track's source. A choice a generator can't make is dimmed, with a tooltip that says why. Under the tiles you see the next five chords on the row, the track to follow, or where the keys come from. **Latch** keeps playing the last keys you held after you let go. Tab reaches the chosen tile, and the arrow keys move between them.
- **Transpose** moves every note up or down, as far as 48 semitones either way. The card says what it does now, such as "+12 semitones, 1 octave up". **Octave down** and **Octave up** move it 12 at a time, and **−** and **+** move it a semitone. The keyboard under them lights the chord it plays: the chord at the playhead while it plays, or its first chord. Drag the lit keys along the keyboard to transpose by semitones. A note pushed past the top or bottom of the MIDI range comes back by an octave.
- **Octave bounce**, on the Transpose card of Block chords and the Arpeggiator, plays every other hit an octave higher. It's the bouncing bass of 8-bit game music. The Arpeggiator counts its steps. Block chords counts its hits from each new chord, so every chord starts low.

### Arpeggiator

<!-- screenshot needed: an Arpeggiator's settings, with Rate next to Length in the header, Notes from, Octaves with its keyboard, What it plays, Order, and Transpose -->

An arpeggiator plays the notes of a chord one after another. Make one from **New generator**. It's in the **Plays along** group, with Strum and Block chords.

- **Rate** sets how long each step is. It's at the top of the editor, next to **Length**.
- **Chip speeds.** The **Rate** list starts with **Chip 1/256**, **Chip 1/128** and **Chip 1/64**. These are so fast that the notes blur into one buzzing sound, the way 8-bit game music played a whole chord on one voice. Picking one also sets **Each note sounds** to 100%, so the notes run into each other. At these speeds an arpeggiator can play up to 4,096 steps a pass.
- **Notes from** is the shared card. It can play the **Chords row**, **Another track**, or the **Keys you hold**, with **Latch**.
- **Octaves** climbs 1 to 4 octaves: the notes, then the same notes an octave up, and so on. The keyboard lights the notes it plays. The card's title says which notes they are and where they come from, such as "C E G held, 2 octaves".
- **What it plays** draws one pass, a note a step. It uses the keys you hold now. With none held, it uses the chord at the playhead. With neither, it shows a C major chord, and the title says it's an example. Drag the end of a note, or use **Each note sounds**, to set how long every note sounds.
- **Order** has five pictures: **Up**, **Down**, **Up/Down**, **As held** and **Random**. Point at one to see what it does.
- **Transpose** is the shared card. It moves every note the arpeggiator plays, held keys included.

### Strum

<!-- screenshot needed: a Strum generator's settings, with Chords from, Voiced for set to Guitar with the neck, the pattern lane with its Paint chips and Sounds row, The strum curve, and Transpose -->

A Strum generator plays chords the way a player strums them. Make one from **New generator**. It's in the **Plays along** group, with the arpeggiator.

- **Chords from** is the shared card. It can play the **Chords row**, **Another track**, or the **Keys you hold**, with **Latch**.
- **Voiced for** turns each chord into a shape a real instrument plays. Pick a tile. **Guitar** uses standard tuning and the lowest shape a hand can hold, with strings it can't use muted, so C is the open C chord and F is the barre chord. **Ukulele** uses all four strings, and a down stroke starts on the high G string, as on a real ukulele. **Piano** puts the bass in the left hand and the chord in the right. **Harp** plays every note of the chord over about three octaves. **Written** plays the chord's notes as they are. The title shows the chord and its shape, such as "F, shape at fret 1".
- **The neck.** For a guitar or a ukulele, the card shows the neck with the chord's shape on it. Drag the capo to play the shapes as if a capo were on that fret. Drag the shaded frets to keep the shapes near them, so higher frets give barre chords up the neck. The **Capo** and **Shapes near** lists under the neck do the same. With the neck selected, Left and Right move the shaded frets, and Up and Down move the capo. Piano, Harp and Written show the chord on a keyboard instead.
- **Pattern** is a lane with one cell for each step. Each cell shows its stroke, and a bar under it shows how loud it plays. Click a cell to go **Down**, **Up**, then **Ring on**. To put one stroke on many steps, pick a **Paint** chip, then click or drag across the cells. Click the chip again to go back to clicking. Right-click a cell for every stroke, and to add or remove a step. **Start from** fills in a style: folk, pop, ballad, muted chucks, reggae, funk, tremolo, rasgueado, a build-up, Travis picking, a fingerpicked arpeggio, or a harp glissando. **Each step** sets how long a step is.
- **The strokes.** **Down** strums every string and **Up** the top strings only, as a real up stroke does. **Soft down** and **Soft up** are quieter. **Muted** is a muted stroke. **Rasgueado** is a flamenco strum, with the fingers flicked down one after another. **Tremolo** is fast strokes that fill the step. **Bass** plucks the bass with the thumb, between the two lowest strings by turns, as in Travis picking. **String** plucks one string, 1 to 4, counted from the top. **Pinch** plucks the bass and the top string together. **Glissando up** and **Glissando down** sweep every string. **Ring on** lets the strings ring.
- **Loudness.** Two dashed lines on the lane are the **Strokes** and **Soft** levels. Drag their handles at the left to set how loud strokes and soft strokes play.
- **Sounds** is the row under the lane. It shows how long each stroke rings. With **Let strings ring** on, a stroke rings until the next one. With it off, drag the handle at the end of the first bar, or type the note length, to set how long each note sounds.
- **Edit as text** swaps the lane for a box where you type the pattern as letters, one for each step.
- **Rasgueado and tremolo** shows only when the pattern has a rasgueado or a tremolo. **Strokes in a step** sets how many strokes fit in the step. **R speed** picks how a rasgueado's strokes speed up or slow down inside its step.
- **Muted strokes** shows only when the pattern has a muted stroke. **Play them** picks **Short and quiet**, which works on any instrument, or **Key switch**, for an instrument with a muted sound on a key switch. With Key switch, set the **Mute key** and **Open key** note fields (see [Enter a note](#enter-a-note)). The Strum plays the mute key before a muted stroke, and the open key before the next open one. On an instrument without them, those keys play as notes.
- **The strum** shows how a strum spreads across the strings. Pick **Milliseconds**, so a strum sounds the same at any tempo, or **Ticks**, so strums get shorter as the tempo goes up. The shape chips set how the time between the notes changes: **Even**, **Speeding up** (most like a hand), **Slowing down**, **Ease** and **Rake**. In the curve, drag the end dot to change how long a strum takes, and drag the diamond to bend it. The green beat line shows which note lands on the beat. Pick it with **On the beat**: the first note, the middle of the strum, or the last note. Players start a strum a little early so its middle lands on the beat. **Bass on the beat** plays the lowest note on the beat and the rest of the strum after it, like a pianist's left hand. It works on down and up strokes. An up stroke plays the bass, then the rest from the top string down. While it's on, **On the beat** is dimmed, because the strum always starts from the bass. Your choice there comes back when you turn Bass on the beat off. The slider at the right sets **Louder first strings**, and the dots grow to match. **Loose hand** adds small changes from stroke to stroke, so it doesn't sound like a machine. The faint extra strums in the curve show how far it wanders.
- **Transpose** is the shared card. It moves every note after the chord is shaped.

Keys in the pattern lane, once it has focus:

- Left and Right, Home and End move between steps.
- D, U, d, u, x, R, T, B, P, G, g, 1 to 4 and - type a stroke and move on. Delete lets a step ring.
- Enter or Space clicks a step. Insert adds a step, and Backspace removes one.
- Page Up and Page Down set the Strokes level. Add Shift for the Soft level.
- The Menu key opens the right-click menu.

Keys in the strum curve: Left and Right change how long a strum takes, and Shift moves it by ten. Up and Down change the bend.

**Make notes** turns the Strum into ordinary notes you can edit, one clip for each place it plays. A Strum that plays the keys you hold has nothing to keep until you play; **Record** or **Capture** keeps what it plays.

### Block chords

<!-- screenshot needed: a Block chords generator's settings, with Chords from, the What to play and Voicing tiles, the Plays card set to A pattern with its hit lane, What one pass plays, and Transpose -->

A Block chords generator plays chords as they are, with every note at once, on a rhythm you pick. It's good for piano or pad parts. Make one from **New generator**. It's in the **Plays along** group, with Strum.

- **Chords from** is the shared card. It can play the **Chords row** or **Another track**. **Keys you hold** is dimmed, because Block chords can't play them yet.
- **What to play** has ten picture tiles. Each one shows the root, third, fifth and top of a chord, from the bottom, with the notes it plays lit. **Full chord** plays every note. **Root**, **Highest**, **Lowest** and **Third** play just that note. **Random** plays a random note of the chord. **Power** plays the root and fifth. **Bass note** plays the bass, such as the E of C/E. **No root** plays the chord without its root. **In turn** climbs the chord one note a hit. Point at a tile to see what it does.
- **Voicing** has four more tiles: **As written**, **Close**, **Open** and **Drop 2**.
- **Plays** sets the rhythm: **As each chord starts**, **Every beat**, **Every bar**, **Every step** or **A pattern**. **Each step** sets how long a step is.
- **The hit lane**, under the rhythm, works like the Strum's pattern lane. A filled square is a **Hit**, a fainter one is a **Soft hit**, and an empty cell is **Nothing new**. With **A pattern**, click a cell to go Hit, Soft hit, then Nothing new, or pick a **Paint** chip and click or drag across the cells. Right-click a cell for each choice, and to add or remove a step. **Edit as text** swaps the lane for a box of letters. With the other rhythms, the lane shows the hits that rhythm plays, and you can't change them there.
- **Loudness.** The **Hits** and **Soft** lines set how loud the hits and the soft hits play. Drag their handles at the left.
- **Sounds** is the row under the lane. Drag a note's end, or use **Each hit sounds**, to set how long each hit sounds. **Hold until the next chord** holds each hit until the next hit or the next chord, whichever comes first. **New chords** plays each new chord as it starts, even between hits.
- **What one pass plays** shows the notes it makes, with the chord names along the top and a line for each beat and bar.
- **Transpose** is the shared card.

Keys in the hit lane, once it has focus: Left and Right move between steps, and Home and End go to the first and last step. X or H types a hit, x or S a soft hit, and - or . nothing new. Delete clears a step. Insert adds a step, and Backspace removes one. Page Up and Page Down set the Hits level, with Shift for the Soft level.

The picture tiles work from the keyboard too. Left and Right move along a row, and Up and Down move to the other row.

A random note comes from the seed, so playback, jumping back, **Make notes** and export all play the same notes.

For a classic octave bass, set **What to play** to **Just the root**, **Plays** to **Every step**, **Each step** to 1/8, and turn on **Octave bounce**.

## Recording

Select **R** on the tracks you want to record into, then select **Record**. A track records from the device set in its **Track setup**. To play into it from the screen, **Record from MIDI Keyboard** opens Windows MIDI Keyboard, already set up to play into the track. If the device the track plays to lists its sounds, MIDI Keyboard shows that list, so you can pick a sound by name.

A track also records what it plays from the launcher: clips you launch on it, and a generator's notes as it makes them. They're merged with what comes in from its device into one new clip on the timeline, so you can play the launcher live and keep the performance. A track doesn't need a device to record from for that. What it plays from its timeline isn't recorded again, since it's already there.

If you played something good without recording, select **Capture**. It makes a clip from what you just played on the armed tracks.

### Keep played notes in the key

Not sure which notes fit the song? **Keep played notes in**, in a track's **Track setup** under the recording settings, moves each note you play to a note that fits, before you hear it. It's off for new tracks.

<!-- screenshot needed: Track setup's recording settings with Keep played notes in set to The key, under Input monitoring -->

- **The key** moves a note that isn't in the song's key to the nearest note that is. The key is the one on the [Key and chords row](#key-and-chords) where the music is playing. In C major, C♯ becomes D.
- **The chord** moves each note to the nearest note of the chord playing there, so you can only play notes of that chord. A chord's bass counts too, so in C/F♯ you can play F♯. If you're holding [chords from the keyboard](#chords-from-the-keyboard), it's the chord you hold. Where there's no chord, it uses the key.
- **When a note is right between two**, it goes up. In C major, F♯ becomes G.
- **What it changes:** what you hear through **Input monitoring**, what's recorded, what **Capture** keeps, what **Record performance** saves, and the keys an Arpeggiator plays from **Keys you hold**. Note offs, pressure and per-note expression follow the note your key was moved to, so a note never gets stuck, even if the key or chord changes while you hold it.
- **Two keys on one note.** If two keys you hold move to the same note, the note keeps sounding until you let go of both.
- **Live transpose.** On a track with **T** on, notes are kept in the key you hear, moved by [live transpose](#live-transpose). Your notes still aren't moved by the transpose amount. Keys used to set the transpose, or for a [live control](#play-a-generator-live), aren't played, so they're never moved.
- **While stopped**, it uses the key and chord where Play would start.
- If the Key and chords row has no key or chord, notes play as you play them.

### Record a performance

**Record performance** saves everything the sequencer plays as a MIDI file, the way you heard it. It's for keeping a set or a jam: every track's timeline and launched clips, generators and arpeggiators as they played that time, live transpose, the chords from the Key and chords row, what you played into armed tracks, and mixer moves and automation.

<!-- screenshot needed: the transport with the Record performance button lit next to Record, and the status bar saying "Recording performance 03:12" -->

- **Turn it on** with **Sequence** &rsaquo; **Record live performance**, or the button after **Record**. Its picture is a record dot inside a frame, so you won't mix it up with **Record**. It's off each time a window opens.
- **When it records.** Turned on while stopped, it starts at the next Play. Turned on while playing, it starts right then. The status bar says **Recording performance** and how long it's been going, in red.
- **One file for each Play to Stop.** Stop between songs and each song gets its own file. Moving the playhead, the loop going round and launching clips don't split it up. The file just keeps going, the way you heard it.
- **Saved by itself.** There's no dialog when you stop, so nothing gets in the way of a set. The file goes to **Documents\Windows MIDI Sequencer\Performances**, named after the sequence and the time, such as **Midnight drive 2026-12-07 21.14.05.mid**. Then the status bar says **Performance saved**, with **Open folder** and **Open as a new sequence**. Open as a new sequence opens it in a new window, the way any MIDI file opens.
- **In the file:** notes, controllers, pitch bend, pressure, program changes, each track's start-up messages, lyrics, the tempo as it played (tap tempo, [live tempo changes](#change-the-tempo-live) and changes while playing included), the meter, and the key from the Key and chords row. Notes still held when you stop end right then. Markers show each scene you launched (**Scene: Chorus**), each live transpose change (**Transpose +5**), each tag the music passed, and each time you moved the playhead (**Jump**).
- **Not in the file:** clock, start, stop, song position, time code, the metronome, remote control, MIDI-CI, and anything sent while stopped. A device group with **Play to** off in Studio setup isn't sent anything, so nothing is recorded for it.
- **Notes land on the beat.** The sequencer sends notes early to a device with an offset in MIDI Settings, or to a track with a **Playback Offset**. The file keeps each note where it belongs in the music, not when it was sent.
- **Nothing lost to a crash.** While it records, the sequencer writes what it has to a working file about once a second. If the app or the PC stops, the next time the sequencer starts it asks whether to **Finish** the recording, which saves it as a MIDI file, or **Discard** it. **Later** asks again next time.

To choose where the files go and what kind of file they are, use the **Performance recording** page in Settings, under **Files and saving** &rsaquo; **Performance recording**. **Performance recording settings…** on the **Sequence** menu opens Settings at that page, or brings it forward if it's already open. Each change is saved right away, and **Undo** takes it back. A recording that's already going keeps the kind of file it started with, and saves to the folder chosen when it stops.

- **Where recordings go** shows the folder. **Change…** picks another one. **Use the usual folder** goes back to **Documents\Windows MIDI Sequencer\Performances**. If the folder you chose isn't there when a recording is saved, such as a drive that's been unplugged, the recording goes to the usual folder instead.
- **Standard MIDI File** (the usual choice) opens in almost any music app. Each track gets its own track in the file, named after it, with the device it played to. MIDI 2.0 messages are turned into MIDI 1.0, the same way the sequencer does for a MIDI 1.0 device. Per-note controllers and per-note pitch bend have no MIDI 1.0 version, so they're left out.
- **MIDI 2.0 clip file** keeps groups, MIDI 2.0 velocity and controllers, and per-note expression. Every track goes into one clip, so track names and devices aren't kept, and neither is the key.

## Automation and tempo

Automation lanes change a controller, pitch bend, pressure or program over time. Right-click a track and select **Add automation…**, then draw on the new lane. Drag a point to move it, and double-click a point to delete it. Hold Shift while you drag a point to keep its value, so it moves only in time.

Right-click a track and select **Ask device for controller names** to use the names its output device shares over MIDI-CI (`AllCtrlList`). This also works with a virtual device that MIDI Patchbay creates from a Profile Builder file. For example, the device might call CC 74 **Filter cutoff**. The name follows the output group and channel, including when a clip plays on different tracks.

Names you type take priority. Sequencer doesn't save names from the device in your song or ask for them automatically. Ask again if you change sounds or reconnect the device.

A notes clip can have lanes of its own, too, which go with it wherever it plays. See [Automation inside a clip](#automation-inside-a-clip).

A ramp goes to a device in small steps, no more often than the automation interval set for that device in MIDI Settings, or every 10 ms when it has none. That keeps a slow device, or an old MIDI cable, from falling behind. When a device has its own interval, its lanes say so.

The **Tempo and meter** track holds the tempo map. Click its tempo line to add a tempo change, and drag a change to move it or to make it faster or slower. Hold Shift while you drag to keep its tempo and move it only in time. Double-click a change to delete it. A tempo change can jump or ramp to the next one, and the meter can change at the start of any bar.

To see every meter change at a glance, right-click **Tempo and meter** and select **Show Meter row**. The **Meter** row sits right under it, with a flag at each bar where the meter changes, such as **7/8**. Its header shows the meter at the playhead and how many changes there are.

- **To add a meter change**, double-click the row near the bar where it should start.
- **To change a meter**, double-click its flag, or right-click it.
- **To move a meter change**, drag its flag to another bar. The first meter starts the song, so it can't move.
- **To remove a meter change**, select its flag and press Delete, or right-click it.

Moving or removing a meter change moves the bar lines, not the notes. Notes keep their time, so a note can land on a different beat. Meter changes after the one you moved stay on the same bar numbers. To hide the row, right-click it and select **Hide Meter row**.

Tags mark parts of the song, like the verse and the chorus. They sit along the top of **Tempo and meter**. Double-click there to add one. Drag a tag to move it, and right-click it to rename it, change its color or delete it. To change where the loop starts and ends, drag its edges on the ruler, or drag the middle to move the whole loop.

## The MIDI Mixer

<!-- screenshot needed: the MIDI Mixer with the new Delay knob beside Exp, Rev and Cho on each strip, and the Offset box above the M, S and W buttons -->

![The MIDI Mixer, with a strip for each track. Each strip has small knobs for expression, reverb and chorus, a larger pan knob, a tall volume fader with a scale and a meter beside it, M, S and W buttons, and the track's name on its color at the bottom]({{ site.baseurl }}/assets/images/midisequencer-mixer.png)

Select **MIDI Mixer** on the toolbar to show a strip for each track. The mixer starts as a tab beside the clip editors. You can [move it](#make-room-for-what-youre-working-on) without closing an editor.

The mixer doesn't mix sound. It sends MIDI to each track's device, and the device changes its own volume and the rest. Each strip has the controls almost every synth responds to: volume, pan, expression, reverb and chorus. In MIDI, these are controllers 7, 10, 11, 91 and 93. You don't need to know those numbers to use them. Each strip also has a **Delay** knob, which sends controller 94. Many GS and XG synths use it for delay, but other synths may use it for something else, or not at all.

- **Moving a control** sends the change to the track's device right away, so you hear it. A device with an automation interval in MIDI Settings gets moves no more often than that, and always gets the last one.
- **The change is kept, too.** If the track has an automation lane for that control, the change sets the lane's point at the playhead. If it doesn't, it becomes the value the track sends when it starts playing.
- **While the sequence plays**, a lane keeps playing what it has. So a change to a control that has a lane is only heard, not kept, unless **W** is on.
- **To record your moves**, select **W** on a strip, then play the sequence and move the controls. Your moves are written into the track's automation lane for that control. If the track doesn't have one, it gets one.

A control shows where a lane has it at the playhead, so you can watch it move as the sequence plays. A faded control means the track hasn't set that value yet, so it shows where most synths start. **M** and **S** mute and solo the track (hold one down to switch it only while you hold it), **T** turns on its [live transpose](#live-transpose), the same as in the track list, **I** says whether the track follows [Intensity](#intensity-and-variation), and **E** says whether the [performance effects](#performance-effects) change it. After the last track's strip, the **Whole sequence** strip has the **Intensity** and **Variation** faders, which change the whole sequence.

To move a knob or the fader, drag it up or down, or use the mouse wheel. Hold Shift to move it in smaller steps. Double-click a control to put it back where most synths start. With the keyboard, press Tab to get to a control, then use the arrow keys.

- **Pan** says where the sound sits: **L** for left, **C** for center, or **R** for right, and how far. **L24** is 24 steps left of center. The pan knob lights up from the middle, and a screen reader says "left 24" or "center".
- **The fader's scale** runs from 0 to 127. The mark at 100 is where most synths start.
- **The meter** beside the fader shows how hard the track's notes are playing while the sequence plays. A note lights it from when the note starts until it's let go. It can't show how long the sound keeps ringing after that, because the device doesn't tell the sequencer.
- **Offset**, above the M, S and W buttons, is the track's **Playback Offset** in milliseconds, the same setting as in **Track setup**. Change it here to line up a device that sounds late or early while you listen to the mix. See [Tracks and devices](#tracks-and-devices) for more.
- **Group**, under Offset, is the track's mute group, the same setting as in **Track setup**. Tracks with the same letter take turns: unmuting one mutes the others. See [Tracks and devices](#tracks-and-devices) for more.
- **States**, in the mixer's header, saves the whole mix under a name and puts it back later. See [Performance states](#performance-states).
- **The track's name**, at the bottom of its strip, is on the track's color. Select it to select the track. The selected track's strip has an outline.

## Lyrics

![The Lyrics row under Tempo and meter, with numbered callouts on the Lyrics header, the lines of lyrics on the timeline, and the box near the bottom that shows the line being sung]({{ site.baseurl }}/assets/images/midisequencer-lyrics.png)

A sequence can have a lyrics track. Select **Sequence**, then **Lyrics…**, and type the words.

1. **The Lyrics row** sits under **Tempo and meter**. It shows how many syllables there are, and which track sings them. Select the pencil to change the words.
2. **On the timeline**, each line starts where it's sung. Zoom in to see each syllable.
3. **While the sequence plays**, a box near the bottom shows the line being sung, with the words sung so far in color, and the next line under it.

When you type the words, put a hyphen between the syllables of a word, like `hap-py birth-day`. A space goes between words, each line of the song goes on its own line, and a blank line goes between verses. An underscore (`_`) holds a syllable over more than one note. Each syllable goes on the next note of the track that sings. If you change words that are already placed, the ones that were there keep their times.

To show how to read a word in small type above it, like the kana over a kanji, put the reading in brackets right after it: `空[そら]`. This small reading text is called ruby. It shows above its syllable on the Lyrics row and in the box near the bottom, and it goes out with the lyrics.

Lyrics in a Standard MIDI File come in when you import it, including karaoke files (`.kar`). Exporting a Standard MIDI File writes them out again. While the sequence plays, the track that sings sends the words to its device as MIDI 2.0 lyric messages, if the device speaks MIDI 2.0. To use the lyrics in a music player or for subtitles, select **File**, then **Export**, then **Lyrics as LRC…**. A [MusicXML score](#musicxml-scores) writes them under the notes of the track that sings them.

Lyrics in a MIDI 2.0 clip file come in too, with their language and ruby, and the track the file makes is the one that sings them. The words show on the Lyrics row, where you can change them, and they're sent once, from there. A sequence has one set of lyrics, so if it already has lyrics, a file's lyrics are left out, and the status line says so.

## Key and chords

A sequence can have a **Key and chords** row, for writing down the song's key and its chords. New sequences start with the row showing, in C major, so chord tools and the piano roll's scale highlight work right away. To start without it, turn off **Key and chords in new sequences** under **Editing and display** in Settings. To show the row in a sequence that doesn't have it, select **Sequence**, then **Key and chords**, or right-click **Tempo and meter** and select **Show Key and chords**. The row starts in C major.

- **Keys** run along the top of the row, each one until the next. Double-click a key to change it in the [Key window](#the-key-window). To change key part way through the song, right-click the row and select **Add key change**.
- **Chords** sit under the keys. Double-click an empty spot to add a chord there, a bar long, on the key's root, and open the [Chords window](#the-chords-window) on it. Double-click a chord, or pick it and press Enter, to change it in the Chords window.
- **To try the next chord**, click **+ Add chord** after the last chord. You can hear suggestions before you pick one. Your pick adds the chord where the last one ends. If you close the window without picking, nothing is added. The button stays out of the way while the window follows playback.
- **Chords work like clips.** Drag one to move it, and drag its right end to make it longer or shorter. The pointer turns into a two-way arrow over a chord's right end. Chords and keys snap to the **Snap** grid. Hold Alt as you drag to place one off the grid. A chord dropped over others shortens them, or splits one it lands inside. Press Delete to remove the selected chord or key. Everything can be undone.
- **To pick several chords**, Shift+click to pick every chord from the first one to the one you click, or Ctrl+click to add or remove one. You can also drag along empty space on the row to pick every chord you drag across. Left and Right move the pick, Shift+Left and Shift+Right add to it, and Escape lets go. Drag any picked chord to move them all, or press Delete to remove them all.
- **Under each chord's name** is its place in the key, as a Roman numeral, like ii7 or V7, when there's room. A chord with notes from outside the key has a star and a warm outline. That isn't a mistake, just something worth seeing. To hide the numerals, turn off **Roman numerals** in the **View** menu or the row's right-click menu.
- **Note names**, under **Editing and display** in Settings, picks how note, chord and key names are written everywhere in the sequencer. **Follow the key**, the starting choice, writes them the way the key does, so it's F♯ in D major and G♭ in D♭ major. **Sharps (C♯)** and **Flats (D♭)** always use that one.
- **Custom**, the fourth choice under **Note names**, lets you pick sharp or flat for each of the five black keys. A row of five boxes shows up under it, one for C♯ or D♭, D♯ or E♭, F♯ or G♭, G♯ or A♭, and A♯ or B♭. The first time you pick Custom, it uses the most common names: C♯, E♭, F♯, A♭ and B♭. **Common** puts those back at any time. Custom changes how notes and chords are named. Key names still follow the key, so D♭ major is still called D♭ major and matches its key signature.
- **To hide the row**, select **Sequence**, then **Key and chords** again, so it's no longer checked, or right-click the row and select **Hide**. The keys and chords stay in the sequence, and come back when you show the row again.

<!-- screenshot needed: the Note names setting with Custom chosen, showing the five black key boxes and the Common button -->

### Cut, copy and paste chords

Click the Key and chords row, pick the chords you want, and press Ctrl+C to copy them or Ctrl+X to cut them. Press Ctrl+V to paste them at the playhead. The row's right-click menu has **Cut**, **Copy** and **Paste here**, which pastes where you right-clicked, on the **Snap** grid.

- Pasted chords keep their spacing, and replace the chords already in the time they cover. They're picked after the paste, so you can drag them.
- Key changes aren't copied, and a paste doesn't move them.
- Each cut or paste is one step to undo.

Copied chords go on the clipboard as chord names, such as "Am | F | C | G", and in a MIDI 2.0 form other apps can read. You can paste chord names like that from a message, too. A chord the sequencer doesn't have becomes the nearest one it does, and the status line says how many changed. For the details, see [MIDI clipboard formats for copy and paste]({{ site.baseurl }}/kb/midi-clipboard-formats/).

### The Chords window

Double-click a chord on the row to open **Chords**. You can also pick a chord and press Enter, right-click it and select **Edit chord…**, or select **View**, then **Chords**.

The first time you open the window, it floats below the row if there's room. On a smaller screen, it can open above the row or beside the chord. The [Key window](#the-key-window) opens as a tab beside **Chords** in a window called **Key and Chords**. You can move or dock either tab. Next time, the window opens where you left it.

![Chords in C major. Entry reads Dm7 as ii7 before you press Enter. Below the seven pads, the Map suggests chords to start the song.]({{ site.baseurl }}/assets/images/midisequencer-chords-map.png)

- **It follows the row.** The window shows the chord that's picked on the row. Pick another chord, and it shows that one. **‹** and **›**, or Alt+Left and Alt+Right, go to the chord before and after. With no chord picked, it shows **(No chord)**, and picking a chord adds one after the last chord. A new chord never covers the one before it: after a chord that ends partway through a bar, it starts there and runs to the bar line. With more than one chord picked, it says **Multiple chords selected** and doesn't let you change anything, so you can't change chords by accident.
- **Changes happen right away.** Each pick changes the song, and each one is a step you can undo. There's no OK button. Press Esc or select × to close the window.
- **The card at the top** shows the chord's name and Roman numeral, what it does (its **Function**), where it is, its notes and the key. Select the key to see it in the Key window. **More options** (…) has **Delete chord**, **Split chord** and **Follow playback**. With Follow playback on, the window shows the chord that's playing while the song plays.
- **Type a chord** you already know, like Dm7, F#m7b5 or G/B, and press Enter. The line under the box says what it read, such as "Reads as Dm7, ii7", and offers the nearest chord when there's a typo. Typing a letter from A to G anywhere in the window starts typing in the box. N.C. takes the chord away.
- **MIDI input.** Turn it on and play a chord on a MIDI keyboard. Its name shows up in the box, with any other names it could have beside it. Press Enter to use it. The keys still play as usual.
- **Step entry.** Turn it on, and each pick moves on to the next chord. After the last chord, it adds one the same length. Type C, Enter, Am, Enter, F, Enter, G, Enter, and you have four chords.
- **Hear a chord before you pick it.** Point at any chord in the window to hear it, or press and hold to keep it sounding. **Play** plays the chord on the card. Turn off **On hover** if you'd rather hear chords only when you ask. **In context** plays the chord before, this chord and the chord after, a beat each, so you hear how it fits. Chords play a little softer than your tracks, on **Default output** in Settings, and the line under the buttons names that device. Previews stop when you switch to another app, close the Chords window, hide the row, or select several chords. You can move between Sequencer windows without stopping a preview. Previews are off while you play or record the song.
- **Smooth voice leading** changes how you hear a progression or an **In context** preview. Turn it on to keep the upper notes close to where they were in the previous chord. The bass stays as written, including the B in G/B. Try the same progression with it off and on. The app remembers your choice, but it doesn't change the song or how a single chord sounds on its own.
- **The chords in the key** are under the top of the window, as seven large pads with their numerals. Each of them sounds good in the key, so they're a safe place to start. Press 1 to 7 to use one. **Triads** and **Sevenths** switch all seven, and the suggestions follow.
- **Theory terms**, the switch beside the pads, picks the words the window uses. When it's on, chords are called **Tonic**, **Predominant** and **Dominant**, the names a music theory class uses, and reasons say things like "resolves to C". A chord with notes from outside the key is **Chromatic**, and the line at the bottom of **Map** calls a chord with all its notes in the key diatonic. When it's off, you see plain words: **Home**, **Away** and **Tension**, reasons like "pulls home", and **Outside the key**. Each function also has a shape (● for tonic, ◆ for predominant and ▲ for dominant) and a color, so you never have to go by color alone. Only the words change. The suggestions stay the same.

**Theory terms** and **Play chords on hover** (the window's **On hover**) are also in Settings, under **Editing and display**, on the **Key and chords** tab.

#### Map: try the next chord

Choose **Map** under the pads to see a circle of fifths. The colors show what the chords do in the key. **Expected** shows chords that often follow the previous chord. **Colorful** adds notes from outside the key. **Bold** tries a bigger change, often leading into the next chord. **Variations** offers a different sound for the same spot, like Dm9 or Dsus2 in place of Dm7. Point at a card or a chord on the wheel to hear it. Click to use it.

**Try this on the Map.** In C major, put Am, Dm and G7 on the row. Pick Dm, select **Sevenths** and point at Fmaj7 on the wheel. The line under the wheel names the notes Fmaj7 shares with Am: A, C and E. These are called *common tones*. Keeping those notes can make the change sound smoother.

The line also tells you what's next: G7, the dominant. Turn off **Theory terms** to see its job in plain words: it adds tension. Turn on **In context** and point at Fmaj7 again to hear Am, Fmaj7 and G7 without replacing Dm.

The suggestions come from music theory rules, not AI. They take the key and nearby chords into account. Near the end of a four- or eight-bar phrase, chords that sound like an ending move to the front.

#### Builder: choose the notes of a chord

Choose **Builder** under the pads. Pick the **Root** on the keyboard. Dots mark the notes in the key. Under **Type**, the 37 chord types are grouped into four families. Each family lists the types that stay in the key first, then the ones with notes from outside it.

![Builder with C as the root, Triads selected and C, E and G highlighted on the keyboard. The Bass section offers C, E, G or another note.]({{ site.baseurl }}/assets/images/midisequencer-chords-builder.png)

For a slash chord like C/E, choose C as the root and E as the **Bass**. The chord's own notes come first. For any other bass note, select **Other note**. Under **Notes**, switch between **Keys**, **Guitar** and **Ukulele** to see how to play it.

#### Progressions: try several chords together

Choose **Progressions** under the pads. Each card shows a series of chords in the song's key. Pick a group such as **Jazz**, or choose **Saved** for [your own progressions](#save-a-progression-and-use-it-in-another-key). Point at a card or press its play button to hear the chords, one per beat.

![Progression cards in C major. The selected Pop card shows C, G, Am and F. Other choices include Jazz ii–V–I and 12-bar blues.]({{ site.baseurl }}/assets/images/midisequencer-chords-progressions.png)

Select a card, choose how often the chord changes under **Rate**, then select **Fill**. It starts at the chord you're on, in the key there, and replaces the chords it covers. To fill only the empty bars, use **Suggest** instead.

When the chords so far start a progression Sequencer knows, it suggests the next chord. For example, C, Am and Dm7 start a jazz turnaround. Select **Use G7** to put in just that chord.

You can also fill empty bars without opening the window. Select the light bulb on the row's header, or right-click the row and select **Suggest chords**. It fills the empty bars after the selected chord, or from the playhead, up to the next chord. When there's no chord after, it fills to the end of the four-bar phrase. Select it again to keep going. It's one step to undo.

### Save a progression and use it in another key

1. On the **Key and chords** row, select the chords you want to keep. Right-click one of them and select **Save chords as progression…**. Give it a unique name of up to 48 characters. You can save up to 32 progressions with up to 32 chords each.
2. Pick a single chord where you want the progression to start, or select **+ Add chord** to put it at the end. In **Chords**, choose **Progressions**, then **Saved**. Point at your card to hear it in the key at that spot.
3. Select the card, choose a **Rate**, then select **Fill**. The rate sets the timing. Sequencer doesn't copy the original chord lengths or gaps. Fill replaces the chords it covers. Press Ctrl+Z to undo the whole fill.

For example, save C and Am in C major. Use them in D major and you get D and Bm. Notice the same numerals under both pairs: I and vi.

![The Key and chords row shows C and Am under C major, then D and Bm under D major. Each pair is labeled I and vi.]({{ site.baseurl }}/assets/images/midisequencer-chord-keys.png)

Sequencer uses the key at the first selected chord as its starting point. It moves every root and bass note by the same amount. A minor chord stays minor, even if the new key is major. A slash chord like G/B in C major becomes A/C♯ in D major.

Saved progressions belong to the app, so you can use them in other songs. To remove one, select **…** on its card, then **Remove “name” from Saved**. Saving or removing a progression leaves the song alone.

### The Key window

The **Key** window changes a key on the row. To open it, double-click a key, pick a key change and press Enter, right-click a key and select **Edit key…**, or select **View**, then **Key**. It opens as a tab beside the Chords window.

![Key shows C major on the circle of fifths. Nearby keys are A minor, C minor, G major and F major. Each has its own key signature.]({{ site.baseurl }}/assets/images/midisequencer-chords-key.png)

- **The card at the top** shows the key, where it starts and how long it lasts, and its key signature. **‹** and **›**, or Alt+Left and Alt+Right, go to the key change before and after. **More options** (…) has **Delete key change**. When the row has no key yet, it has **Add key change** instead.
- **Pick a key** on the circle of fifths, with major keys outside and minor keys inside. **Scale** has the 11 scales the generators use, such as Dorian or minor pentatonic.
- **Nearby keys** are the keys songs most often change to, each with its key signature. The relative key has the same notes with a new home note. The parallel key has the same home note with a new mood. The keys a fifth up and a fifth down change only one note, and sound a little brighter or darker.
- **Transpose chords.** When it's on, changing the key moves the chords after this key change into the new key.
- **Find** listens to the notes in the song's clips and suggests the keys they most likely use. Nothing changes until you pick one.

Each change is one step to undo.

### Hearing the chords

To hear the chords, right-click the row and turn on **Play chords**. They play as the sequence plays, a little softer than your tracks. To choose the device, open **MIDI and studio** &rsaquo; **Default output** in Settings. Until you pick one, that's the General MIDI Synth, so there's nothing to set up. Play chords is a setting for the app, not for one sequence.

The keys and chords are saved in the sequence file.

### Following the key and chords

Generators and clips can follow the song's key, so a key change carries the whole song with it.

- **Generators.** In a generator's **Key and range**, pick **Song key** at the top of the key list. It plays in the key on the Key and chords row, and takes the scale from there too, wherever the key changes. New generators start on **Song key** when the sequence has a key. Where the row has no key, a generator plays in the key it had before.
- **Chord tones.** Turn this on in a generator's key settings, and the notes that start on a beat move to the nearest note of the chord playing then. The rest stay in the scale, so the melody fits the chords without sounding stiff.
- **The arpeggiator** can play the chords on the row. In its **Notes from** card, pick the **Chords row** tile.
- **A Strum** plays the chords on the row when its **Chords from** card is set to **Chords row**. Change a chord on the row and the strummed part changes with it.
- **Block chords** works the same way.
- **Notes clips and melodic patterns.** Turn on **Follow key** in the clip editor's header. The notes are taken as written in the key where the clip is first placed. Wherever the song is in a different key, they move by scale steps to fit it: E in C major plays as F♯ in D major, and as E♭ in C minor. Notes never change to fit chords. New melodic patterns follow the key when the sequence has one. Notes clips don't, until you turn it on.
- **See where a notes clip's notes play.** When a notes clip follows the key, the piano roll outlines each note the key moves, on the row where it really plays, with a thin line back to the note you wrote. You still edit the notes as written; the outlines are only there to look at. Point at a moved note to see where it plays, such as "Plays as F♯3". Select one note, and the inspector shows it next to **Plays as**. The outlines are for the copy of the clip that's selected on the timeline, or its first copy on the track. For a clip that loops, they're for the time round the playhead is in, so they change as the song plays into a new key. When the clip plays in more than one place, the label adds the bar, such as "Plays as F♯3 at bar 9". To hide the outlines, turn off **As played** in the editor's toolbar. The app remembers your choice.
- **Drum patterns, Euclidean rhythms and Life drums never follow.** Drums don't have a key.

A clip that follows the song's key has a small note mark on the timeline, so it's clear why it plays different notes in different places.

<!-- screenshot needed: the piano roll for a notes clip that follows the key, with As played on, outlines on the played rows joined to the written notes, and the "Plays as" label by one note -->

### Ask an AI assistant

An AI assistant can write the chords and the sections for a whole song with you. Select **Sequence**, then **Ask an AI assistant…**. You can also right-click the Key and chords row and select it there.

1. Select **Copy**, and paste the prompt into the AI assistant you use, such as a chat in your web browser. It asks you about the style, the song's sections and how long they are, the key, and how rich the chords should be, one question at a time.
2. When it gives you the song, copy its whole answer and paste it into **Answer**. Select **Check**. You see what's in it ("8 sections, 64 bars, 31 chords, 1 key change"), or exactly what's wrong, so you can ask the assistant to fix it.
3. Pick where it goes: in place of the keys, chords and tags there now, or from the bar at the playhead. Then select **Apply**. It's one step to undo.

The assistant writes the key, the chords and the sections, nothing else. Each section becomes a tag on **Tempo and meter**, colored by its kind, such as Verse or Chorus. To hear the chords, turn on **Play chords**, or set generators to **Song key**. Windows MIDI Sequencer never sends anything to an assistant itself. To hide **Ask an AI assistant…** from both menus, open **Assistance** in Settings and turn off **AI assistant**. Assistants follow the [guide for AI assistants]({{ site.baseurl }}/kb/midi-sequencer-key-and-chords-for-agents/).

### Help while writing notes

When the sequence has a key, the piano roll can show it:

- **Scale highlight** (on to start with) makes the rows of notes in the song's key lighter and the rest darker. Under each chord on the Key and chords row, the rows of that chord's notes are tinted, so you can see which notes fit right there.
- **Scale snap** (off to start with) puts notes you draw or drag onto notes in the key. Hold Alt for any note.

Both use the key where the clip is first placed. Turn them on or off in the clip editor's header.

### Find the key

Not sure what key a part is in? Right-click a notes clip or a melodic pattern on the timeline and point to **Find key**. You see the three keys its notes most likely belong to, the most likely first. It works out which notes sound longest and matches them to the typical shape of each key. Pick one to put it on the Key and chords row where the clip starts. Nothing changes unless you pick one.

### Chords to notes

To turn the chords into notes you can edit, right-click the row and select **Copy chords to new track**. You get a new track on **Default output** with one clip that holds every chord, each for its length, around middle C with the bass note an octave below. After that it's ordinary notes: changing a chord later doesn't change the clip.

### Keys in Standard MIDI Files

Exporting a Standard MIDI File writes each key on the row as a key signature. That kind of file only knows major and minor keys, so a mode such as D Dorian is written as the key signature it shares (no sharps or flats, so it reads back as A minor). Chords aren't written, because a Standard MIDI File has no standard way to hold them. Importing a file brings its key signatures in as keys. A [MusicXML score](#musicxml-scores) keeps the chords as chord symbols.

## The clip launcher

The launcher plays clips without following the timeline. Select **Launcher** above the track list, or select **View**, then **Launcher**, to show it or hide it. Both show a check while it's showing. Select the triangle at a clip's top left to play it on its track, and select it again to stop it. Select the rest of the clip to open it in the editor; it keeps playing, or not, as it was. Double-click an empty slot to make a clip there. A track playing a launched clip shows **Playing a launched clip** across its timeline. That stays after you stop, so the next Play carries on with what each track was playing. Select **Back to timeline** to go back to the timeline, whether or not the sequence is playing. **Launch** sets when a launched clip starts: now, or at the next sixteenth note, beat, bar, or more.

### Let a scene start the next one

A scene can start another scene by itself once it has played for a while. That way a song can play its own verse, chorus and bridge, and you only step in when you want to change something.

Right-click a scene's name at the top of the launcher (or press Shift+F10 or the Menu key while it has the focus) and select **Then…**. Choose what happens:

- **Nothing**: the scene keeps playing. This is how every scene starts out.
- **Next scene** or **Previous scene**: the scene to the right or left. After the last scene comes the first, and before the first comes the last.
- **First scene**, or **A scene you pick** from the list.
- **Random scene** (it can pick the same scene again) or **Random other scene** (never the same one). The pick is new each time, so it won't repeat the same way twice.
- **Stop**: every track stops. Playback keeps going, so you can start the next scene in time.

Then choose when: **After a number of bars** (1 to 64; 8 to start with), or **When its longest clip ends**, which is once its longest clip has played all the way through. Bars follow the song's meter, so a bar of 3/4 counts as one bar. If a scene starts part way through a bar, that bar counts as its first.

While a scene counts down, its name at the top of the launcher shows the next scene's name and a thin bar that fills up. Point at it to see how many bars are left. The next scene starts right on the bar line, with no gap. Launching a scene yourself, from the launcher, a key or remote control, takes over from what was waiting. Launching one clip doesn't. **Back to timeline** stops the countdown. Stop pauses it, and the next Play starts it again from the beginning, along with the scene's clips. When **Record performance** is on, a scene started by **Then** gets a marker in the file, just like one you start yourself.

![The After Verse dialog is set to start the next scene after two bars.]({{ site.baseurl }}/assets/images/midisequencer-scene-then.png)

![The launcher shows Verse counting down to Chorus. The clips in the Verse column show which bar is playing.]({{ site.baseurl }}/assets/images/midisequencer-launcher.png)

The **Then** choice is saved with the sequence. Changing it is a step you can undo.

### Stage view

The stage view shows the controls you need on stage, in type big enough to read from a few feet away. Select **Stage** on the transport, or press F11, to open it or bring it forward. **View** &rsaquo; **Stage view** opens it too, and closes it when it's open. It starts in its own window. You can dock it like the mixer or move it to the screen you use on stage.

With the stage view in focus, F11 switches its window to full screen. If it's docked, it floats first. Press F11 again to leave full screen. Esc leaves full screen first; press Esc when it's not full screen to hide the pane. The arrow at the top left works the same way as Esc.

![Four scene pads in Stage view. Verse is marked Playing and Chorus is marked Next.]({{ site.baseurl }}/assets/images/midisequencer-stage-scenes.png)

- **Scene pads.** Each scene is a big pad. Tap or click one to launch the scene, just like its name at the top of the launcher. It starts when **Launch** says, such as at the next bar. The pads grow and shrink to fit the window. When there are too many to fit, they scroll.
- **What each pad says.** **Playing** is the scene you hear. **Starting** is a scene you launched that's waiting for its start. **Next** is where the playing scene's **Then** goes. While stopped, **Ready** is the scene Play carries on with. The words are on the pad, so you don't have to tell colors apart.
- **Empty scenes.** A pad whose scene has nothing to launch is dimmed, says **Empty**, and can't be selected. The arrow keys skip it. It turns on as soon as the scene has a clip in one of its slots, a **Then**, or a performance state to recall.
- **The scene playing** is in large type at the top, such as **Verse**, with what comes next under it, such as **then Chorus in 3 bars**, and a bar that fills up as it gets closer. See [Let a scene start the next one](#let-a-scene-start-the-next-one).
- **The chord from the keyboard** shows at the right while you hold one. See [Chords from the keyboard](#chords-from-the-keyboard).
- **The setlist**, when one is open, is at the top right: the song's place, its name, what comes next, and big **Previous** and **Next** buttons. See [Play a setlist](#play-a-setlist).
- **Performance states** are in a **States** card at the bottom right, as big buttons. The side panel scrolls when its cards don't fit. See [Performance states](#performance-states).
- **Along the top**: Play, Stop, **Record performance** (it shows how long it's been recording), the **Transpose** button with the amount, the tempo, and the bar and beat. **Transpose** turns live transpose on or off for the sequence, like the button by the metronome.
- **Keys.** The arrow keys move between pads. Enter or Space launches the pad you're on. When no pad has the focus, Space plays and stops. Home, End and T work as usual. On the numeric keypad, 0 stops, minus and plus step back or forward a bar, / switches looping, and * switches recording. F7 and F8 step through the setlist. Keys that edit the sequence, such as Delete, Ctrl+Z and Ctrl+V, do nothing in the stage view, so you can't change something you can't see.

The stage view uses the window's style and theme. In high contrast, the pads use your high contrast colors, and the playing pad is highlighted.

### Output masters

The MIDI Mixer has an **Output masters** section after the track and sequence strips. It lists each output port or group the sequence currently uses. Tracks on the same port share one master. Enter a percentage in **Requested volume** to request a MIDI master-volume change for that port. This does not change any track's volume or expression.

The chord output is included only when **Play chords** is on and the row has visible chords. Enabled metronome, clock and time code outputs are included too. A device used only for input has no master.

Each master starts at **Unknown**. A number means only the last value you requested in this app session, not a reading or confirmation from the device. It is not saved with the song or settings, cannot be undone, and is not recorded as automation. Opening the mixer, changing songs, reconnecting a device or closing the app sends no master-volume change.

This sends standard MIDI Device Control to the selected port only. The General MIDI Synth supports it, but other devices may ignore it. A device may apply it to its whole sound engine, including other groups and other apps using it. It is not an audio mixer control.

### Performance effects

Hold a button while the music plays and the music changes. Let go and it goes back to where the song is now. The buttons are along the bottom of the stage view, and in the **Performance effects** pane opened by the **Effects** button (a lightning bolt) next to the transpose button in the transport. The pane starts floating. You can resize or dock it, and its buttons wrap to fit. Select **Effects** again to return to the same pane. Closing or moving it releases any physical holds started there.

![Stage view buttons for Repeat 1/4, Repeat 1/8, Repeat 1/16, Half time and Fill.]({{ site.baseurl }}/assets/images/midisequencer-stage-effects.png)

- **Repeat 1/4, Repeat 1/8, Repeat 1/16.** Each track with **Effects** on plays its last quarter, eighth or sixteenth note again and again, like a stutter. It starts at the next quarter, eighth or sixteenth note, so it stays in time. Hold Repeat 1/8 and then Repeat 1/16 for a roll that speeds up.
- **Half time.** Each track with **Effects** on plays at half speed from the next beat. The other tracks keep going as they were. To slow the whole song and its clock instead, use **Half tempo** (see [Change the tempo live](#change-the-tempo-live)).
- **Fill.** Every pattern plays its **Fill** steps instead of its **Not fill** steps, on each track with **Effects** on. See [Accents, ghost notes and fills](#accents-ghost-notes-and-fills). Hold Fill before you press Play and the song starts with a fill.
- **Which tracks.** Every track has its own **Effects** switch, and it's on for every track until you turn it off. It's in **Track setup** (**Performance effects**), and it's the **E** on the track's strip in the mixer. Turn it off for a track that should play straight through, such as a bass line under a stuttering drum track. Turning it on or off is a step you can undo. Live transpose's **T** has nothing to do with it.
- **One at a time.** Only one of Repeat and Half time plays at once: the one you pressed last. Let go of it and the one you're still holding takes over. Fill works with either.
- **Letting go** takes effect at the next sixteenth note. The music carries on from where the song is then, not from where the effect started.
- **Notes never hang.** A note that's playing when an effect starts or stops ends right there, and Stop ends everything.
- **Hold it with anything.** Use the mouse, a finger, or Space or Enter while the button has the focus. Several fingers can hold several buttons. A screen reader that can only select a button turns the effect on, and selecting it again turns it off. Stop turns it off too.
- **Record performance** records the effects as you hear them, and adds a marker such as "Repeat 1/8" where each one starts.
- **Remote control.** Notes 103 to 107 on channel 16 of group 1 hold Repeat 1/4, Repeat 1/8, Repeat 1/16, Half time and Fill while the note is down. The sequencer lights the note while the effect is held.

The sequencer hands notes to Windows a moment ahead, so an effect starts at the next spot on the grid that hasn't been sent yet. Press a little before the beat you want.

### Intensity and Variation

Two faders change the whole song at once, so you can build it up and bring it down with one hand. They're in the **Whole sequence** strip at the end of the [MIDI Mixer](#the-midi-mixer)'s strips, and in the same strip, larger, at the right of the stage view.

<!-- screenshot needed: the stage view's side panel with the Whole sequence strip, Intensity at 120% and Variation at 60% -->

<!-- screenshot needed: the end of the MIDI Mixer, with the Intensity and Variation strip after the last track's strip, and the I button lit on a track's strip -->

- **Intensity** makes notes louder or softer, from 0% to 150%. At 100%, notes play as written. At 50%, they play half as hard. A note never gets so soft that it doesn't play, and never louder than the loudest a note can be.
- **Variation** makes generators busier or quieter, from 0% to 200%. It changes **How busy** for the chance melody, Evolve and the infinity series, **Density** for Life, and the chance of each Euclidean ring. At 0%, they go almost silent. At 200%, they play about twice as many notes, up to as many as they can.
- **Which tracks and generators.** Every track follows Intensity until you turn its **I** off in the mixer, or turn off **Follow Intensity** in **Track setup**. Every generator follows Variation until you turn off **Variation** in the generator's header. Turn Intensity off for a drum track that should stay steady, for example.
- **What each one changes.** Each fader has its amount under it and, under that, what it changes: **Tracks** over a lit **I**, for the tracks with I on, and **Generators** over the lit picture from the generator's **Variation** switch. Point at them to read it in words. Drag a fader up or down, or use the mouse wheel.
- **When you hear it.** Intensity changes notes as they're sent, so you hear it right away. Variation changes the next notes a generator works out. The editor still shows the generator's own settings.
- **Back to 100%.** Double-click or double-tap a fader. With the keyboard, use the arrow keys, Page Up and Page Down, or Home and End.
- **Kept with the sequence.** Both are saved with the sequence. Moving them isn't an edit, so Undo doesn't change them.
- **Use a knob or a fader.** Right-click a fader and select **Learn controller**, then move the control. See [Play a generator live](#play-a-generator-live).
- **Remote control.** Controller 24 on channel 16 of group 1 sets Intensity, and controller 25 sets Variation, from the bottom of the control's travel to the top. The sequencer sends the values back, so a motorized fader follows.
- **Record performance** records notes as loud as you heard them.

Notes you play into an armed track are left as you play them.

### Change the tempo live

Speed up or slow down the whole song while it plays, the way a DJ moves from one song to the next. These are in the pop-up you get when you select the tempo display, and in a **Live tempo** card at the right of the stage view.

![Tempo and meter at 120 BPM in 4/4. The Live tempo section offers Half tempo, Double tempo, Tempo to and Back to song tempo.]({{ site.baseurl }}/assets/images/midisequencer-live-tempo.png)

<!-- screenshot needed: the tempo display while playing, showing ×2 and → 140 beside the meter -->

- **Tempo to…** asks for a new tempo and how many bars to take getting there, from 1 to 64. The change starts at the next bar line, then stays at the new tempo. It keeps going when the loop goes round or you move the playhead. It lasts until you stop, or until you select **Back to song tempo**, which goes back to the song's own tempo at the next bar line.
- **Write it into the song.** Check this in **Tempo to…** to put the ramp in the **Tempo and meter** track, where it plays every time. That's an edit, so Undo takes it back. While the music is stopped, Tempo to… always writes the ramp, from the next bar line at or after the playhead.
- **Half tempo** and **Double tempo** play the whole song at half or twice its tempo, from the next beat. The song's own ramps and tempo changes are halved or doubled too. They stay on when you stop, until you turn them off, and they aren't saved with the sequence.
- **Speed** plays the whole song at any percent of its tempo, from 10% to 400%, in steps of 5%. Select the **Speed** button beside **Tap** to open a slider, with **Slower**, **Faster** and **Normal speed** under it. Half tempo and Double tempo are the 50% and 200% speeds, so they and the slider move together. A new speed starts at the next beat. The song's saved tempo doesn't change, and the speed isn't saved or undone. It stays on when you stop or open the next song in a setlist, until you set it back to normal. **Play slower**, **Play faster** and **Play at normal speed** are in **Keyboard shortcuts**, with no key yet, and each step is 5%. A tempo can't go below 10 or above 999 BPM, so a very fast song at 400%, or a very slow song at 10%, plays at that limit instead.
- **Not the same as Half time.** The **Half time** performance effect slows only the tracks with **T** on, only while you hold it, and the tempo stays the same. **Half tempo** slows the whole song, and the clock with it.
- **What the display shows.** The tempo display shows the tempo you hear. Beside the meter, **×½** or **×2** means Half tempo or Double tempo is on, **75%** or another percent means a speed is on, **→ 140** means the tempo is on its way to 140, and **Live** means your own tempo is playing instead of the song's.
- **Devices follow.** Devices that follow the sequencer's clock speed up and slow down with it, and get the MIDI 2.0 tempo message if you turned that on. Time code keeps counting the time on the wall, so it doesn't jump. While the sequence follows another device's clock, that clock sets the tempo, so the speed and these buttons do nothing.
- **Scenes and effects keep up.** A scene's **Then** still counts bars, and performance effects still start on the beat, at the new tempo.
- **Record performance** records the tempo as you heard it.
- **Notes never hang.** A note that's already playing when the tempo changes still ends.
- **Following another device's clock?** Then that device sets the tempo, and these don't do anything.

### Play a setlist

A setlist is your songs for a gig, in the order you play them. Each song is a sequence file. Step through it with **Next** and **Previous**, a footswitch, or a remote control, and the next song is ready the moment you stop.

<!-- screenshot needed: the Setlist window with four songs, one with Transpose +2 and one with Tempo 128, the second song marked Open now -->

![The Stage view Setlist card shows the first of two songs, the name of the next song and the Next button.]({{ site.baseurl }}/assets/images/midisequencer-setlist.png)

- **Make one.** Select **File**, then **Setlist…**. Select **Add sequences…** to pick one or more `.midisequence` files, or **Add this sequence** for the one that's open. Use the arrows to change the order, and **×** to take a song off. Give the setlist a name and select **Save**.
- **Open one.** In the same window, select **Open…**, or pick one from **Recent**. Opening a setlist doesn't open a song. If the sequence that's open is in the setlist, that's where you are. Otherwise, **Next** opens the first song.
- **Transpose** is how far the song starts moved, in semitones, as if you pressed that key on the [transpose keyboard](#live-transpose). It moves the tracks that have **T** on, while live transpose is on for the song. After each Stop, the song goes back to this amount instead of no transpose. You can still press a key to change it.
- **Tempo** is the tempo the song starts at. Leave it empty for the song's own tempo. If the song speeds up or slows down later, those changes keep their shape. It's a live tempo, not an edit: the sequence file doesn't change, and Undo doesn't see it.
- **Edit an open setlist.** Select its name on the setlist bar, then **Edit setlist…**. To go to a song, select the play button at the end of its row.
- **Next and Previous** are in the setlist bar at the right of the transport, and in a **Setlist** card at the top of the stage view's side panel. F8 and F7 do the same, wherever you are in the window, so a footswitch or page turner that can send F7 and F8 works too. On a [remote control](#clock-sync-and-remote-control), notes 108 and 109 on channel 16 of group 1 are Next and Previous.
- **While a song plays,** Next and Previous wait. The setlist bar says **Next: Slow one, at Stop**, and the song opens when you press Stop. Press Next again to go further, or Previous to stay where you are. To have the music stop by itself at the end of the song and the next one open, select the setlist bar and then **Open it at the end of the song**, or check **When I press Next while a song plays, open the next song at the end of the song** in the setlist. The end of the song is where its last clip ends, the same as **Stop at the end of the song**.
- **The next song never starts by itself.** You press Play.
- **No waiting.** While you play one song, the sequencer has already read the next one, so it opens right away.
- **Your changes are safe.** Before another song opens, the one that's open is saved the way closing the window saves it. If it saves by itself, it's saved. If not, you're asked whether to save it.
- **Record performance** keeps working. Each Play to Stop is its own file, named after the song that played.
- **The setlist saves itself** when you close the Setlist window, once it has a file. A new setlist that hasn't been saved stays with the window until you save it or close the window. Select the setlist bar, then **Close the setlist**, to put it away.

The setlists you've opened or saved are kept for your Windows account on this PC, like your recent sequences.

### The setlist file

A setlist is saved as a `.midisetlist` file. It's plain JSON text, so other apps and scripts can make one. Here's a whole one:

```json
{
  "setlistVersion": 1,
  "name": "Friday at the Blue Room",
  "switchAtSongEnd": true,
  "songs": [
    { "path": "Songs\\Midnight drive.midisequence" },
    { "path": "Songs\\Slow one.midisequence", "transpose": -2, "tempo": 92 },
    { "path": "D:\\Shared\\Encore.midisequence", "transpose": 5 }
  ]
}
```

- **`setlistVersion`** (required) is 1. A newer number still opens, and what this version doesn't know is kept.
- **`songs`** (required) lists the songs in order. Each song is an object with:
  - **`path`** (required): the sequence file. A path that doesn't start with a drive or `\\server` is taken from the setlist's own folder, so a setlist and a folder of songs can move together. The sequencer writes paths this way when the songs are in the setlist's folder, or a folder inside it.
  - **`transpose`**: the semitones the song starts moved by, from -48 to 48. Leave it out for 0.
  - **`tempo`**: the tempo the song starts at, from 10 to 999 beats per minute. Leave it out for the song's own tempo.
- **`name`**: the setlist's name, up to 200 characters.
- **`switchAtSongEnd`**: `true` to open the next song at the end of the song when you press Next while it plays. Leave it out for `false`.

The sequencer checks every setlist it opens, because a setlist can come from anywhere:

- The file can be up to 1 MB, with up to 500 songs. Songs past 500 are left out.
- A song's path must end in `.midisequence` and be 1,024 characters or fewer. Paths that start with `\\?\` or `\\.\`, have a `:` anywhere but after the drive letter, start with `\` but no drive, or hold control characters or `< > " | ? *` are left out. The sequencer tells you how many songs it left out.
- A transpose or tempo out of range is brought into range. A value of the wrong kind is ignored.
- Keys it doesn't know are kept and written back when it saves.
- Opening a setlist reads only the song **Next** would open, ahead of time. It never opens or plays a song by itself.
- A song on a network share (a path that starts with `\\server`) isn't read ahead or checked until you go to it, so opening a setlist never reaches out to a server by itself. When you go to it, it opens without the head start.

### Performance states

A performance state is a snapshot of your mix with a name, like "Chorus lift" or "Breakdown". Save one, and later press it to put everything back the way it was, in one go. It's like a scene for the mixer.

![Performance states in the MIDI Mixer. The outline marks Chorus lift as the last state recalled. Wait for the next bar while playing is checked.]({{ site.baseurl }}/assets/images/midisequencer-states.png)

<!-- screenshot needed: the stage view's side panel with the States card at the bottom, showing big buttons "1  Verse", "2  Chorus lift" and "3  Breakdown" -->

![A scene's Recall a state menu with Chorus lift selected instead of Verse mix or None.]({{ site.baseurl }}/assets/images/midisequencer-scene-state.png)

- **What a state keeps.** For each track: mute, solo, **T**, **I**, **Effects**, and the volume, pan, expression, reverb, chorus and delay the track set in the [MIDI Mixer](#the-midi-mixer). For the whole sequence: the live transpose button, the transpose amount, and [Intensity and Variation](#intensity-and-variation).
- **What it doesn't keep.** The live tempo (Half tempo, Double tempo and Tempo to…). A tempo change is a move from one place to another, with its own timing, so a state leaves it alone. Holding **M** or **S** down isn't kept either, since that only lasts while you hold it.
- **Save one.** In the MIDI Mixer's header, select **States**, then **Save state…**, and give it a name. The stage view has the same list in a **States** card at the bottom of its side panel.
- **Recall one.** Select it in the list. While the music plays, it's heard from the next bar line. Turn off **Wait for the next bar while playing** to hear it straight away. While stopped, it happens right away. The state you recalled last has a colored edge.
- **Undo.** Recalling a state is one step to undo for the tracks' mute, solo, T, I and mixer values. The transpose amount, the live transpose button, Intensity and Variation aren't edits, so Undo doesn't change them back.
- **Change one.** Right-click a state for **Recall now**, **Update to what's set now**, **Rename…** and **Delete**.
- **Let a scene recall one.** Right-click a scene's name at the top of the launcher (or press Shift+F10 or the Menu key on it), select **Recall a state**, and pick one. When the scene launches, by you, by a remote control, or by another scene's **Then**, its state is recalled where the scene starts.
- **Remote control.** Notes 110 to 117 on channel 16 of group 1 recall states 1 to 8, in the order the list shows them. The first eight states have their number in front of their name, so you know which note is which.
- **Record performance** puts a marker where each state is recalled, like **State: Chorus lift**.
- **Saved with the sequence.** A sequence can keep up to 64 states. A track you add later isn't in the states you saved before, so recalling them leaves it alone.

The devices hear volume, pan and the other controls a moment before the bar line, because the sequencer sends them as soon as it puts the state in. A track that has an automation lane for a control keeps playing its lane.

## Live transpose

Live transpose lets you play a song in a new key while it plays, by moving chosen tracks up or down. It works only while the sequence plays. Editing, trying a sound and the piano roll's keys are never moved.

<!-- screenshot needed: a track header with M, S, R and T, T lit on a bass track, and the live transpose button by the metronome showing +5 -->

- **T on a track** turns live transpose on for that track. It sits after **R** on the track header, and on the track's strip in the MIDI Mixer. It's off for new tracks, because drums moved up a fifth play the wrong drums. Turn it on for the tracks that play notes in the song's key, such as bass, chords and lead. Folders don't have it. Turning it on or off can be undone, like **M**.
- **The live transpose button**, next to the metronome's, turns the feature on or off for the whole sequence. It's on unless you turn it off, and each sequence remembers it. It shows how far the music is moved: **0**, **+5** or **−3**. Turned off, every track plays as written, and turning it back on goes back to the same amount.
- **Stop** goes back to no transpose, so each Play starts as written. An amount set while the sequence is stopped is the one the next Play starts with. The button shows it dimmed until then.
- **What moves.** Everything a track with **T** plays: its clips on the timeline, clips from the launcher, patterns and generators. Chords heard from the Key and chords row move too. Generators that play from the Key and chords row, such as **Strum**, **Block chords**, the **Arpeggiator** playing the chords, and generators with **Song key**, play the moved chords in their own range, so a strum plays a new chord shape, not the old one slid up the neck. Pressure and other messages for one note move with their note.
- **What doesn't move.** Tracks with **T** off, notes you play live into an armed track, an arpeggiator or a strum playing the keys you hold, controllers, pitch bend, the metronome and the clock.
- **Notes that are already playing** keep their pitch, and always end on the note they started on, so nothing gets stuck.
- A note moved past the top or bottom of the range moves back by an octave until it fits.
- While the music is moved, the Key and chords row says the key it's playing in, such as **Playing in F major (+5)**, and a track's **T** says how far it's moving that track.

The arrow beside the button has more choices:

- **Back to no transpose** goes back to the music as written.
- **Back to the Key and chords row** shows when the keyboard plays chords. It goes back to the row's chords right away. See [Chords from the keyboard](#chords-from-the-keyboard).
- **When a key takes effect**: **Right away**, at the **Next beat**, or at the **Next bar**. The sequencer sends each note to the device a little early, about 40 milliseconds. So with **Right away**, a key pressed just before a note may miss that note. Press a little early, or choose **Next bar** to change key on the downbeat.
- **Move the music by**: **Semitones**, or **Scale steps** to stay in the song's key. See [Stay in the key](#stay-in-the-key).
- **Set transpose source…** picks the keyboard that sets the amount. See below.

The choices of when a key takes effect and what to move the music by belong to this PC, like the transpose keyboard, so every sequence uses them.

### Set transpose source

Open **Set transpose source…** from the arrow beside the live transpose button, or use the **Transpose source** column in **Studio** &rsaquo; **Studio setup…**. Choose the keyboard once, and every sequence on this PC uses it.

<!-- screenshot needed: the Set transpose source dialog with a keyboard chosen, Only these keys on from C1 to B1, and the Try it line showing "F1: down 19" -->

- **Device** lists every MIDI device that sends, with its picture. **No source** turns the keyboard off. The tracks keep their **T**, so choosing a keyboard again brings it all back.
- **Learn**, beside the device, waits for you to play a key. The first key you play fills in the device, its group and its channel. Clock and other messages that aren't keys are ignored. Select **Stop**, or press Esc, to stop waiting. It stops by itself after 30 seconds.
- **Group** and **Channel** can be **Any**, or one of them, if your keyboard sends on more than one.
- **What the keys do**: **Transpose** moves the music, as described here. **Chords** makes the keys play chords instead. See [Chords from the keyboard](#chords-from-the-keyboard).
- **No-transpose key** is the key that plays the music as written. It starts at middle C. Note names follow your [middle C setting]({{ site.baseurl }}/kb/where-is-middle-c/). Its **Learn** button waits for you to press the key.
- **Move the music by**: **Semitones** moves every note by the distance from the no-transpose key. **Scale steps** keeps every note in the song's key. See [Stay in the key](#stay-in-the-key).
- **Only these keys** lets one keyboard transpose and play. Only the keys from the **Lowest key** to the **Highest key** set the transpose. The rest of the keyboard plays as usual. Each has its own **Learn** button.
- **When a key takes effect** is the same choice as in the button's arrow menu.
- **When you let go of the key**: **Stays** keeps the transpose until you press another key, the way a step sequencer's transpose works. **While held** goes back to no transpose once you let go of every key.
- **Try it** shows what a key on the keyboard would do, such as **F3: up 5**, while the dialog is open. Nothing plays.

Keys that set the transpose don't play anything, aren't recorded, and don't reach an arpeggiator. A key you press while the sequence is stopped sets the amount the next Play starts with.

If a track that's armed to record listens to the same keyboard, the dialog tells you which keys it will still hear, such as "Keys from C1 to B1 set the transpose. The rest go to Lead as usual." If Studio setup has **Record from** off for the keyboard's group, the sequencer can't hear it, and the dialog says so.

### Stay in the key

Set **Move the music by** to **Scale steps**, in the arrow menu beside the live transpose button or in **Set transpose source…**, and every moved note stays in the song's key. Instead of counting semitones, the sequencer counts the notes of the song's scale. With C as the no-transpose key in C major, pressing D moves the music up one step, so C, E and G play as D, F and A, not D, F♯ and A.

<!-- screenshot needed: the live transpose button showing "+2 steps", with the arrow menu open at Move the music by, Scale steps checked -->

- **Which scale.** The key on the [Key and chords row](#key-and-chords) where each note plays. When the song changes key, notes after the change move in the new key. When the row has no key, the sequencer uses C major.
- **Keys you press** that aren't in the scale count as the scale note below them. In C major, C♯ is no transpose, and E♭ is one step up, the same as D.
- **Notes that aren't in the scale**, such as an F♯ in C major, move with the scale note below them and stay the same distance above it. Up one step, F♯ plays as G♯.
- **Chords** on the Key and chords row move by step too, so the Strum, Block chords and an Arpeggiator playing the row's chords play the chord on the new step. Up one step in C major, C plays as Dm, and G7 as Am7. The song's key stays the same, so generators with **Song key** make their notes in it, and then each note moves by steps like any other.
- The live transpose button shows the amount in steps, such as **+2 steps**, counted in the key at the playhead. **Try it** in **Set transpose source…** says what a key would do there, such as **E3: up 2 steps in C major**. **Record performance** marks each change the same way, such as "Transpose +2 steps".
- In **Chords** mode the keys make chords, so they don't move the music at all.

### Chords from the keyboard

Set **What the keys do** to **Chords** in **Set transpose source…**, and the transpose keyboard plays chords instead of moving the music. Hold a chord, and it takes the place of the chord on the [Key and chords row](#key-and-chords) on every track. The Strum, Block chords, an Arpeggiator that plays the **Chords row**, and generators with **Chord tones** all follow what you hold. It's like the Arpeggiator's **Keys you hold**, but for the whole song.

![Set transpose source with Chords selected under What the keys do.]({{ site.baseurl }}/assets/images/midisequencer-chords-source.png)

![The Key and chords row says Playing Dm from the keyboard.]({{ site.baseurl }}/assets/images/midisequencer-live-chord.png)

- **Two or more keys** make a chord. The sequencer names it with the same chord types the row uses. The lowest key is the bass when it isn't the root, so E, G and C make C/E. Keys that leave out a note, such as C, E and B♭ with no G, make the smallest chord that has them all (C7).
- **One key** plays that note with the type of the row's chord at that point. Where the row has no chord, it plays a major chord.
- **When you let go**: with **Stays**, the chord stays until you play another one. With **While held**, letting go of keys changes the chord to the keys still down, and letting go of all of them goes back to the row.
- **When a chord takes effect** follows the same choice as transpose: right away, at the next beat, or at the next bar. **Next bar** is the easiest way to change chords in time.
- **The key.** The song's key stays as the row has it. If the row has no key, the key follows the root of your chord, so tracks that follow the key move with you.
- **Only while playing.** A chord you play while the sequence is stopped is the one the next Play starts with. **Stop** goes back to the row's chords. To go back while playing, choose **Back to the Key and chords row** from the arrow beside the live transpose button.
- The Key and chords row's header shows the chord you're holding, such as **Playing C/E from the keyboard**. Notes from the old chord end where the new one starts, so nothing keeps ringing.
- **Record performance** marks each chord you play, such as "Chord C/E".

The row itself doesn't change, and neither does **Play chords**, which still plays the chords written on the row.

## Studio setup

Some devices need more than notes. A drum machine or an arpeggiator can follow the sequence's MIDI clock, and some devices start and stop with it. **Studio setup** lists every device and group the sequence plays to or records from, so you can choose that after you've made your tracks, instead of before. It's a page in Settings, under **MIDI and studio** &rsaquo; **Studio setup**. The **Studio** menu, the number of devices in the status bar, and the button in **Clock and sync** all open Settings at that page, or bring it forward if it's already open.

Each choice takes effect as soon as you make it. There's no OK or Cancel. Each change is one step you can undo, with **Edit** &rsaquo; **Undo** or the Undo button beside the main window's menus. Undo puts back the whole table as it was before that change, and turning off **Play to** by undoing stops playback first, the same as turning it off yourself. The page keeps itself up to date while it's open: when a device is plugged in or removed, or a track starts or stops using one, the table changes to match. An offset you've typed and haven't entered yet is kept first, and it's kept before Undo too, so Undo takes it back. A row you added and haven't picked a device for yet goes away when the table changes, so add it again.

For each device and group, choose whether the sequencer uses it. A group that only sends, such as a keyboard's, has only **Record from**. One that only receives, such as a synth's, has only **Play to**.

- **Play to** sends the group its notes and anything else it gets. Turn it off, and the sequencer sends nothing to that group, not even the clock. A device the sequencer uses for nothing else isn't even opened. If the sequence is playing when you turn it off, playback stops first. That ends the notes the group is playing while it can still hear the sequencer, so none of them gets stuck on. Turning it back on doesn't start playback again. Select **Play** when you're ready.
- **Record from** listens to what the group sends. Turn it off, and the sequencer ignores that group, including its clock.
- **Transpose source** shows on the row of the keyboard that sets [live transpose](#live-transpose): its channel, and the key that means no transpose (**Root C3**), or **Chords** when its keys [play chords](#chords-from-the-keyboard). Select the button beside it to open **Set transpose source…** over Settings. When you're done, the row shows what you chose. The keyboard gets a row of its own when no track uses it. A keyboard set to any group gets a row for each group it sends on. Studio setup is wider for this column. In a narrow window, the table scrolls sideways.

<!-- screenshot needed: Studio setup with the Transpose source column, showing "Ch 1" and "Root C3" on a keyboard's row -->

Then choose what else each group it plays to gets. All of these start off, so a device gets only notes until you turn them on. Only turn on what a device uses. The General MIDI Synth never gets them: it plays the notes it's sent and doesn't use the clock.

- **Clock** sends MIDI clock, so the device keeps time with the sequence.
- **Start/Stop** starts, stops and continues the device with the sequence.
- **Song position** tells the device where playback starts, so it starts in the same place.
- **Tempo** sends the tempo itself, as a MIDI 2.0 message, so the device knows a new tempo before the clock shows it. A group that speaks MIDI 1.0 can't take it, so its box is off.
- **Offset** sends the clock a little later or earlier, to line up a device that runs slow or quick.

To see what a group sends, select the eye on its row. That opens Windows MIDI Monitor on that device and group. MIDI Monitor only listens, so it sends the device nothing.

These choices belong to the PC, not the sequence, so every sequence that uses a device gives it the same. To send the clock to a device no track plays to, such as a drum machine that plays its own pattern, select **Add device**, pick the device, and turn on what it should get. **Other MIDI devices on this PC** lists every other device, so you can look at what any of them is, or watch what it sends.

### A device that stops working when an app talks to it

Some devices, such as some Arduino projects, stop working when an app sends them a message they don't expect. Some apps send every device a question when they start, such as MIDI-CI Discovery or a MIDI Identity Request, to find out what it is.

The sequencer doesn't ask a device what it is on its own. It opens only the devices the sequence uses, and sends a device nothing until you play, try a sound or move a mixer control. It asks a device for its sound names over MIDI-CI only when you select **Ask … for its sound names** in a track's **Sound**. If a device still has trouble, turn off **Play to** for its group, and the sequencer leaves it alone. It won't even ask that group for its sound names.

Windows MIDI Keyboard is different. When it opens on a device, it asks the device for its sound names with MIDI-CI. The sequencer opens MIDI Keyboard from **Preview in MIDI Keyboard**, **Record from MIDI Keyboard** and the editor's **MIDI Keyboard** button. It won't open it on a group whose **Play to** is off, or ask that group for sound names.

## Clock, sync and remote control

**Clock and sync** is a page in Settings, under **MIDI and studio** &rsaquo; **Clock and sync**. **Clock and sync…** on the **Studio** menu opens Settings at that page. It can follow another device's MIDI clock instead of the sequence's own tempo, and send MIDI Time Code for video and lighting gear. What each device gets of the sequence's own clock is chosen in **Studio setup**.

Each choice takes effect as soon as you make it. A time code start you type is kept when you press Enter, move to another control, or leave the page. Each change you make here is one step you can undo, with **Edit** &rsaquo; **Undo** or the Undo button beside the main window's menus. A start you've typed and haven't entered yet is kept before Undo, so Undo takes it back. If a choice can't work yet, such as following another device without picking one, the page says so under it, and a screen reader reads that out. Until you fix it, the page keeps what was there before. Your choice stays on the page even if the page changes while you fix it, such as when you plug in the device you want.

**Stop at the end of the song** is in **Clock and sync** too. It's off at first, so playback keeps going past the last clip, as it always has. Turn it on and playback stops where the last clip ends, and the playhead waits there. When the playhead is at the end, or past it, and you press Play, playback starts again from the beginning, so it doesn't run on past the end. With the setting off, Play always starts from the playhead, even past the end. When the loop is on, playback goes round the loop instead. A clip you started from the launcher, recording, or following another device's clock keeps playing. While you follow another device's clock, Play leaves the playhead where it is, because that device starts playback.

**Remote control** is a page of its own in Settings. **Remote control…** on the **Sequence** menu opens Settings at that page. Turn on **Remote control endpoint** there, and the sequencer makes a MIDI endpoint called **MIDI Sequencer**. A controller, another app, or a MIDI Glass layout can send to it to play, stop, launch clips and scenes, mute, solo or arm tracks, mute or solo a track only while a button is held, turn live transpose on or off for a track or the whole sequence, freeze a track's generators, hold the [performance effects](#performance-effects), set [Intensity and Variation](#intensity-and-variation), and step through a [setlist](#play-a-setlist). The sequencer sends back what's playing, so a surface can light up. The page can also make a [Windows MIDI Glass]({{ site.baseurl }}/tools/midiglass/) layout for the sequence, and it lists what each note and controller does: one table for the tracks, and one for the whole sequence.

The endpoint is the same device each time you turn on remote control, so other apps and MIDI Settings know it from last time. If you run more than one copy of Windows MIDI Sequencer with remote control on, each copy gets its own endpoint. Each copy takes the first one no other copy is using.

## Importing and exporting

**File**, then **Import**, brings in:

- A **Standard MIDI File** (`.mid` or `.kar`), with each of its tracks as a track. Its lyrics and copyright notice come too, and its key signatures become keys on the Key and chords row when the row doesn't have any yet.
- A **MIDI 2.0 clip file** (`.midi2`), as a new track. Its lyrics come too, when the sequence doesn't have any yet.
- A **DAWproject file** (`.dawproject`), which many DAWs can save. You pick a device for each of its instrument tracks.
- A **capture** from Windows MIDI Monitor or the `midi` console (`.csv`), with a track for each group.
- A **MusicXML score** (`.musicxml`, `.xml`, or compressed `.mxl`), which most notation apps can save. See [MusicXML scores](#musicxml-scores) below.
- **Messages copied in Windows MIDI Monitor.** Ctrl+V pastes them as a clip on the selected track.

**File**, then **Export**, writes a Standard MIDI File, a MIDI 2.0 clip file for each track, a DAWproject file, a MusicXML score, or the lyrics as an LRC file. Each format has room for some things and not others. For example, DAWproject has no place for lyrics, and a Standard MIDI File carries MIDI 1.0. The sequence file always keeps everything.

Notes and chords you copy go on the clipboard in forms other apps can read, including MIDI 2.0 notes. If you make MIDI software, see [MIDI clipboard formats for copy and paste]({{ site.baseurl }}/kb/midi-clipboard-formats/).

### DAWproject files

A DAWproject file can keep each note's own expression, so the MIDI 2.0 detail in a clip makes the trip to another DAW and back:

- **Per-note pitch bend**, such as Glide and Vibrato make, goes out as the note's own pitch, in semitones. To work out the semitones, the sequencer needs the bend range. It uses the range the clip sends, so if your instrument's range isn't 12 semitones, check **Send the bend range to the instrument** in Glide or Vibrato. A pattern's slides use the pattern's own bend range. Otherwise it uses 12 semitones, the same as Glide.
- **Per-note timbre and pan** (MIDI 2.0 registered per-note controllers 74 and 10) go out as the note's own timbre and pan.
- **Polyphonic pressure**, the aftertouch on one key, goes out as a pressure lane for that key. MIDI 1.0 and MIDI 2.0 pressure both go.
- Each value holds until the next one, the same way the messages play.

When you import a DAWproject file, these come back as MIDI 2.0 messages in the clip. A note's pitch becomes per-note pitch bend, its timbre and pan become registered per-note controllers 74 and 10, and its pressure becomes polyphonic pressure. Where the file says a value slides to the next point, it comes in as small steps, 32 to a beat. Where the file doesn't say, the value holds until the next point. If a note bends further than 12 semitones, the clip gets a bend range wide enough for it, at its start. Only a MIDI 2.0 instrument hears per-note messages.

Track polyphonic pressure also imports when its lane names a MIDI channel and key and uses `normalized` or `percent` units. It goes into one separate, non-looping clip per note track, at the times in the arrangement. Looping or reusing a note clip doesn't repeat that pressure. Unsupported or ambiguous lanes, and lanes with no usable points, are reported as left out.

Some things don't make the trip:

- **The file has no direct fields for them.** A DAWproject file has no direct fields for note attributes, per-note management, system exclusive, the bank and index of RPN and NRPN controllers, or most per-note controllers. The sequencer leaves these out. Export keeps only registered per-note controllers 74 and 10, as timbre and pan.
- **The sequencer doesn't carry them yet.** Export leaves out start-up messages, and a MIDI 2.0 program change keeps only its program number, not its bank. Import leaves out a note's gain and formant.

Export tells you how many messages and RPN or NRPN lanes it left out. That count doesn't cover everything. It doesn't count note attributes, or the bank of a program change. So a count of zero doesn't promise that everything made the trip. Import tells you what it left out.

### MusicXML scores

<!-- screenshot needed: the list of what was changed or left out after a MusicXML import -->

Select **File**, then **Import**, then **MusicXML score…**. You can also open a score with **Open…**, or drop it on the window.

- Each part that plays becomes a track with one clip. The track gets the part's sound, channel, volume and pan, when the score has them.
- The notes come in with their dynamics. Ties, grace notes, and instruments that are written in another key, such as a clarinet, are played the way they sound.
- Repeats and endings are written out, so the clip plays in the order you'd hear it. One D.C. or D.S. is followed too.
- Tempo and meter come in when the sequence still has its starting 120 BPM and 4/4. Lyrics come in when the sequence has none, and keys and chord symbols when the Key and chords row has none.
- If a score has several lyric lines, a line marked for this repeat takes priority. Otherwise the sequencer looks for the verse for this repeat. It doesn't treat a translation as the next verse just because it has the next number.
- When something was changed or left out, such as a quarter tone or a chord the sequencer doesn't have, a list says what.

It's one step to undo. A score's look, such as its layout, slurs and articulations, isn't brought in.

<!-- screenshot needed: the list of what was written another way or left out after a MusicXML export -->

To make a score of the sequence for a notation app, select **File**, then **Export**, then **MusicXML score…**. It writes a `.musicxml` file. The sequence doesn't change.

- Each track becomes a part, with the notes the track plays. Folders go out as the tracks in them. Patterns and generators go out as the notes they play.
- Muted and soloed tracks go out like the rest. Live transpose, playback offsets and performance states only change playback, so the score doesn't use them.
- Every note keeps its exact start and length. Nothing is moved onto the grid. A note that crosses a bar line is split and tied. Notes that overlap get voices of their own, so none are cut. How hard each note plays is kept too, with MIDI 1.0's detail.
- Pitched notes are spelled in the song's key, such as C♭ in G♭ major. A part with notes too low for a score is written an octave up and marked to sound an octave lower, the way a bass guitar part is. Every note still sounds where it played. If one part plays notes at both ends of MIDI's range, its very lowest notes are left out.
- The tempo, meter and keys go out. A tempo ramp becomes small hidden tempo changes, so the score still speeds up or slows down smoothly. A long ramp uses bigger steps. If a song has so many ramps that a score can't hold all the steps, some are written as a jump at each end. The list after the export says when that happens. The chords on the Key and chords row become chord symbols, above the part that sings the lyrics or above the first part.
- Lyrics go under the notes of the track that sings them. A syllable with no note starting where it's sung is written as words under the staff. The small reading text over a word (ruby) is left out. Song tags become rehearsal marks over the first part, and a track's tags become words over its part.
- This export leaves out controllers, pitch bend, program changes and other messages in clips that aren't notes, and automation lanes. Each part still starts with its channel's sound, volume and pan.

When the score had to write something another way or leave it out, a list says what. For example, a part with more than four voices is hard to read on one staff, and some score apps can't show it.

<!-- screenshot needed: a track's menu with Score notation open, showing Automatic (channel 10 is drums), Pitched notes and Drums -->

A score writes drums on a drum staff, with each drum as its own instrument, and other notes as pitches. A track whose notes all play on channel 10 is written as drums. To choose for yourself, right-click the track, select **Score notation**, then pick one:

- **Automatic (channel 10 is drums)** is what every track starts with.
- **Pitched notes** is for a track on channel 10 that plays notes, not drums.
- **Drums** is for a drum track on another channel.

It only changes how a score writes the track. The track's channel and how it plays stay the same. Folders don't have it. Changing it is a step you can undo, and it's saved with the sequence.

## The event list

<!-- screenshot needed: the Event list window beside the sequence, with Show events of, the filters, Follow, and the edit boxes under the list -->

The event list shows the events in the sequence, one row each, like a tracker. Select **View**, then **Event list**, or press Ctrl+E. It starts in a floating window. To keep it beside the timeline, [dock it](#make-room-for-what-youre-working-on) next to **Arrangement**.

- **Show events of** picks **Whole song** or **Selected tracks**.
- Each row has the time, track, group, channel, type, details and length. The button beside **Find** shows times as **Bar:beat** or **Min:sec**.
- To see fewer rows, pick a track, a channel, or **Types**, or type in **Find** (Ctrl+F).
- **Follow** marks the row playback has reached and keeps it in view. Scrolling the list pauses it.
- Press Ctrl+Enter, or double-click the track or type of a row, to move the playhead there. On a row you can't change, Enter and a double-click anywhere on it do that too.

The whole song includes tempo, meter, keys, chords and lyrics. Pattern and generator clips are listed as they play, marked "generated". You can't change those rows here. Change the clip's settings instead, or use **Make notes**.

<!-- screenshot needed: the Event list window with a note's velocity being typed in its row -->

To change a value, type it right in its row. Double-click the value, or pick the row and press Enter or F2. Enter starts in the same kind of value you changed last, such as velocity, so you can go down a column quickly.

- Press Enter to keep what you typed, or Esc to put the old value back.
- Tab and Shift+Tab keep it and go to the next or previous value. At the end of a row, Tab goes on to the next row you can change.
- Up and Down keep it and go to the same value in the row above or below.
- Clicking somewhere else in the event list, or scrolling the row out of view, keeps it too.
- If the sequencer can't use what you typed, such as a velocity of 200, the box turns red and the line under the list says why. Nothing changes until you fix it or press Esc.
- If the event moves, such as when you change its time, the list keeps it picked and in view.

You can also change an event in the boxes under the list. They show all of its values at once, and you can change several of them in one step. Change them and press Enter or select **Apply**. Esc puts them back.

You can change a note's time, channel, note, velocity and length, a controller's, program change's, pressure's or pitch bend's time, channel and values, and a tempo. To remove events, pick their rows and press Delete. Each change is one step to undo. Use **Edit** &rsaquo; **Undo** to put it back.

## About this sequence

**Sequence**, then **About this sequence…**, says who made the sequence and how. It's the same information Windows MIDI Glass and Windows MIDI Patchbay save with what you make: your name, your company or group, your website, and a license. It's what you say about your work. Windows doesn't check it.

**Copyright** is the notice that Standard MIDI Files, clip files and DAWproject files carry.

**Source** starts with a suggestion based on the clips. A sequence of recorded clips suggests **Recorded**, and a mix of kinds suggests **Mixed**. If any part was made with generative AI, choose an option that says so.

**Clip sources** lists every clip and how it began: recorded, drawn, generated, or imported. An imported clip keeps the name of its file and the file's copyright notice, which matters before you share or sell music that uses someone else's work.

**Help** &rsaquo; **About Windows MIDI Sequencer** is about the app, not your sequence. It lists the open-source software built into the Sequencer, with each one's full license, under **Third-party notices**.

## Your sequence files

Sequences are saved as `.midisequence` files in **Documents &rsaquo; MIDI Sequences**. A sequence that has been saved once saves itself again as you work, and when you close it. To save only when you choose **Save**, open **Edit** &rsaquo; **Settings**, select **Files and saving** &rsaquo; **Saving**, and turn off **Save automatically**. Closing then asks about unsaved changes. A file from a newer version of the app opens, but it can't be saved over, because it might hold settings this version doesn't know about. Use **Save as** to keep a copy. A newer version can also save a sequence that this version can't open at all. Opening it says so, and updating Windows MIDI Sequencer opens it.

To open a sequence you've used before, select **File**, then **Open recent**, or press Ctrl+Shift+O. It lists the last 100 sequences you opened or saved, newest first. Type in the box at the top to find one by its name or folder.

- Select the pin beside a sequence to keep it at the top of the list, so it never drops off. You can pin up to 100.
- **×** takes a sequence off the list. It doesn't delete the file.
- A sequence that was moved, renamed or deleted shows **Not found**. Open it from its new place with **Open…**, and it's back on the list.

The list and your pins are kept for your Windows account on this PC, not in the sequence files. Sharing a sequence doesn't share them.

## Key commands

The table lists the default shortcuts and mouse moves that use a key. **Everywhere** means the sequence panes, except where a control keeps a key for itself. The [stage view](#stage-view) has a shorter list so you don't edit the song by accident. **Track view** means the timeline has the focus, so click it first. The same goes for the clip editor, the pattern editor and the Key and chords row: click the one you want to use.

To change a shortcut, open **Edit** &rsaquo; **Settings**, then **Keyboard** &rsaquo; **Keyboard shortcuts**. Search for a command or a key, or use **Changed**, **Conflicts** or **Unassigned** to narrow the list. Pick the command, select **Add shortcut**, then press the keys you want. If another command uses them, the window tells you before you keep them. Press Enter to keep the shortcut or Esc to cancel. You can also remove a shortcut or select **Reset** to put just that command's defaults back.

F7 and F8 are fixed so a setlist footswitch keeps working. Keys that belong to a control, such as F2 to edit an event list cell, aren't changed here.

Keys without Ctrl, such as Space, Num * or Delete, don't work while you're typing in a box. They also don't work while a Strum or Block chords lane, the strum curve or the guitar neck has the focus, because those use the keys for themselves. Ctrl keys, such as Ctrl+Z, still work there. A few other parts of the window keep a key for themselves while they have the focus. Delete works on what's picked in the clip editor, the pattern editor or the clip launcher, and never deletes a clip on the timeline from there. A list, a slider and the bar under the timeline keep Home, End, Page Up and Page Down.

**Num** means a key on the numeric keypad, not the row of number keys above the letters. The transport defaults use Num 0, Num *, Num /, Num - and Num +. Earlier versions used R for Record, L for Loop, and Page Up and Page Down to step a bar. Saved shortcut changes are kept. Redo also accepts Ctrl+Shift+Z, Settings uses Ctrl+Comma, and F1 opens this guide.

| Keys | What it does | Where it works |
| --- | --- | --- |
| Space | Play, or stop if it's playing | Everywhere but a step you picked with the arrow keys in the pattern editor |
| Num 0 | Stop. Press it again to go back to the start | Everywhere |
| Home or Ctrl+Home | Move the playhead to the start of the song | Everywhere but a list, a slider or the bar under the timeline |
| End or Ctrl+End | Move the playhead to the end of the song, where the last clip stops | Everywhere but a list, a slider or the bar under the timeline |
| Num - or Num + | Move the playhead to the bar line before or after it | Everywhere |
| Num / | Turn the loop on or off | Everywhere |
| Num * | Turn recording on or off | Everywhere |
| T | Tap the tempo. Press it on each beat, at least four times | Everywhere |
| Ctrl+G | Type where the playhead goes, such as 9.3.240 | Everywhere |
| F11 | Open the stage view or bring it forward | Outside the stage view |
| F8 | Go to the next song in the setlist. While the music plays, it opens when you stop | Everywhere, even in a box you're typing in, and in the stage view |
| F7 | Go to the previous song in the setlist | Everywhere, even in a box you're typing in, and in the stage view |
| Enter, in the Go to position box | Move the playhead there | Everywhere |
| Ctrl+Z | Undo | Everywhere |
| Ctrl+Y or Ctrl+Shift+Z | Redo | Everywhere |
| Ctrl+A | Select all in the part you're editing | Text boxes, arrangement, clip editor and Key and chords row |
| Ctrl+Comma | Open Settings or bring it forward. Press it in the floating Settings window to close it | Outside the Stage view |
| Ctrl+Shift+P | Open the command palette | Sequence panes, except typing boxes and the Stage view |
| F1 | Open this guide | Outside the Stage view |
| Alt+F4 | Close the active window. Closing the main window exits the app | Native Windows shortcut |
| Ctrl+T | Add a track | Everywhere |
| Ctrl+N | Start a new sequence | Everywhere |
| Ctrl+O | Open a sequence | Everywhere |
| Ctrl+Shift+O | Open a sequence you used before | Everywhere |
| Ctrl+S | Save | Everywhere |
| Ctrl+Shift+S | Save as | Everywhere |
| Ctrl+E | Open the event list | Everywhere |
| Ctrl+V | Paste notes, or messages copied in Windows MIDI Monitor, as a new clip at the playhead on the selected track. The clip editor, the timeline and the Key and chords row paste their own things first | Everywhere |
| F6 or Shift+F6 | Go to the next or previous group of panes | Outside the stage view and boxes you type in |
| Ctrl+Tab or Ctrl+Shift+Tab | Show a list of every window and pane. Keep Ctrl down and press Tab to go down the list, or Shift+Tab to go up. Let go of Ctrl, or press Enter, to switch. Esc closes the list | Outside the stage view and boxes you type in |
| Ctrl+Page Down or Ctrl+Page Up | Show the next or previous tab in the group | Outside the stage view and boxes you type in |
| Ctrl+Shift+Page Down or Ctrl+Shift+Page Up | Move the tab one place right or left | Outside the stage view and boxes you type in |
| Alt+Minus (-) | Open the pane's menu, to float, dock, pin, fill or close the pane | Outside the stage view, even in a box you're typing in |
| Shift+Alt+Minus (-) | Open the same menu for the whole group of tabs | Outside the stage view, even in a box you're typing in |
| Ctrl+F4 | Close the pane. When you open it again, it comes back where it was | Outside the stage view and boxes you type in |
| Shift+Alt+Enter | Make the pane fill the window, or put the layout back. Esc puts it back too | Outside the stage view and boxes you type in |
| Up arrow or Down arrow | Go to the nearest clip on the track above or below. If that track has no clips, select the track | Track view |
| Left arrow or Right arrow | Go to the clip before or after on the selected track | Track view |
| Enter | Open the selected clip in the editor | Track view |
| Delete | Delete the selected clips, or the selected automation point, tempo change or meter change | Track view |
| Esc | Put the razor away, or select no clips | Track view |
| Ctrl+A | Select every clip | Track view |
| Ctrl+C or Ctrl+X | Copy or cut the selected clips | Track view |
| Ctrl+V | Paste copied clips at the playhead, starting on the selected track | Track view |
| Ctrl+D | Place the selected clips again, right after the last one | Track view |
| Alt+Left arrow or Alt+Right arrow | Move the selected clips one step of the Snap grid, or a sixteenth note with Snap off | Track view |
| Ctrl+Left arrow or Ctrl+Right arrow | Move the playhead one step of the Snap grid, or one beat with Snap off | Track view |
| Ctrl+Plus (+) or Ctrl+Minus (-) | Zoom in or out around the playhead | Track view |
| Ctrl+0 | Fit the whole sequence | Track view |
| Ctrl+Shift+0 | Fit the selected clip | Track view |
| Shift+F10 or the Menu key | Open the selected clip's menu, or the track's menu at the playhead | Track view |
| Ctrl+click a clip | Add it to the selection, or take it out | Track view |
| Shift+click a clip | Select every clip from the selected one to this one | Track view |
| Ctrl+drag across empty space | Draw a box that adds clips to the ones already selected | Track view |
| Ctrl+drag a clip | Place it again instead of moving it. Both places play the same clip. Hold Ctrl as you let go | Track view |
| Shift+drag a clip | Move it only in time, so it stays on its own track | Track view |
| Alt+drag a clip or a clip's end | Move it, or change its length, off the Snap grid | Track view |
| Ctrl+click a track's name | Add the track to the selection, or take it out | Track view |
| Shift+click a track's name | Select every track from the selected one to this one | Track view |
| Ctrl+drag along an automation lane | Draw the lane's values | Track view |
| Shift+drag an automation point | Move it only in time, so it keeps its value | Track view |
| Shift+drag a tempo change | Move it only in time, so it keeps its tempo | Track view |
| Ctrl+drag along the ruler | Hear every note under the pointer, on every track you can hear. Nothing moves | Track view |
| Alt+drag the playhead's handle | Move the playhead off the Snap grid | Track view |
| Ctrl+mouse wheel | Zoom in or out where you point. A pinch does too | Track view |
| Shift+mouse wheel | Scroll through time | Track view |
| Left arrow or Right arrow, on the edge beside the track names or the launcher | Make that side 10 pixels wider or narrower. Add Shift for 1 pixel | Track view |
| Left arrow or Right arrow | Scroll a little | Bar under the timeline |
| Page Up or Page Down | Scroll a screen at a time | Bar under the timeline |
| Home or End | Scroll to the start or the end of the sequence | Bar under the timeline |
| Ctrl+Right arrow, Ctrl+Up arrow or Ctrl+Plus (+) | Zoom in | Bar under the timeline |
| Ctrl+Left arrow, Ctrl+Down arrow or Ctrl+Minus (-) | Zoom out | Bar under the timeline |
| Ctrl+0 or Ctrl+Shift+0 | Fit the whole sequence, or the selected clip | Bar under the timeline |
| Arrow keys | Move between the cells | Clip launcher |
| Enter | Play or stop the clip in the cell. On an empty cell, open its menu | Clip launcher |
| Delete | Take the clip out of the cell, as the cell's Delete clip does. An empty cell has nothing to delete | Clip launcher |
| Shift+F10 or the Menu key | Open the cell's menu | Clip launcher |
| Shift+F10 or the Menu key, on a scene's name | Open the scene's menu: Rename, Then, Recall a state, Add and Delete | Clip launcher |
| Shift+mouse wheel | Scroll through the scenes | Clip launcher |
| Arrow keys | Move between the scene pads | Stage view |
| Enter or Space, on a pad | Launch its scene | Stage view |
| Space, with no pad picked | Play, or stop if it's playing | Stage view |
| F11 | Switch the stage window in or out of full screen | Stage view |
| Esc | Leave full screen, or hide the pane if it's not full screen | Stage view |
| Space or Enter, held on an effect button | Hold that performance effect | Stage view and the Performance effects pane |
| Enter, on a track's M or S | Press quickly to mute or solo it. Hold it down to mute or solo it only while it's held. Space plays and stops there, as everywhere | Track list and the MIDI Mixer |
| Arrow keys, Page Up, Page Down, Home or End, on Intensity or Variation | Move it a little, a lot, or to the bottom or top | Stage view and the MIDI Mixer |
| V | Use the Select tool | Clip editor |
| B | Use the Draw tool | Clip editor |
| E | Use the Erase tool. Press it again to go back to Draw | Clip editor |
| P | Use the Preview tool | Clip editor |
| Q | Move the selected notes onto the Snap grid | Clip editor |
| Ctrl+A | Select every note | Clip editor |
| Esc | Select no notes and no lane point | Clip editor |
| Delete or Backspace | Delete the selected notes | Clip editor |
| Delete or Backspace, with a lane point picked | Delete the point picked on a clip's lane | Clip editor |
| Left arrow or Right arrow | Move the selected notes one step of the Snap grid | Clip editor |
| Up arrow or Down arrow | Move the selected notes up or down a semitone | Clip editor |
| Shift+Up arrow or Shift+Down arrow | Move the selected notes up or down an octave | Clip editor |
| Ctrl+C or Ctrl+X | Copy or cut the selected notes | Clip editor |
| Ctrl+V | Paste notes at the playhead, or at the start of the view when the playhead is out of sight | Clip editor |
| Ctrl+Plus (+) or Ctrl+Minus (-) | Zoom in or out | Clip editor |
| Ctrl+0 | Show the whole clip | Clip editor |
| Alt+Left arrow or Alt+Right arrow | Pick the next or previous point on a clip's lane | Clip editor |
| Alt+Up arrow or Alt+Down arrow | Pick the nearest point on the lane above or below | Clip editor |
| Left arrow or Right arrow, with a lane point picked | Move the point one step of the Snap grid | Clip editor |
| Up arrow or Down arrow, with a lane point picked | Change the point's value a little. Add Shift for a bigger change | Clip editor |
| Shift+F10 or the Menu key | Open the note tools, or the menu for the picked lane or point | Clip editor |
| Shift+drag notes | Move them only in time, so they keep their pitch | Clip editor |
| Alt+drag or Alt+draw a note | Place it on any note, not only notes in the key, when Scale snap is on | Clip editor |
| Ctrl+click a note | Add it to the selection, or take it out | Clip editor |
| Shift+click a note | Add it to the selection | Clip editor |
| Ctrl+drag a selected note | Copy the selected notes to where you let go | Clip editor |
| Shift+drag or Ctrl+drag across empty space, with the Select tool | Draw a box that adds notes to the ones already selected | Clip editor |
| Ctrl+drag across the velocity lane | Draw a line the velocities follow | Clip editor |
| Ctrl+drag along a clip's lane | Draw the lane's values | Clip editor |
| Shift+drag a lane point | Move it only in time, so it keeps its value | Clip editor |
| Ctrl+mouse wheel | Zoom in or out where you point. A pinch does too | Clip editor |
| Shift+mouse wheel | Scroll through the clip | Clip editor |
| Ctrl+Shift+mouse wheel or Alt+mouse wheel | Make the note rows shorter or taller | Clip editor |
| V | Use the Select tool | Pattern editor |
| B | Use the Draw tool | Pattern editor |
| E | Use the Erase tool. Press it again to go back to Draw | Pattern editor |
| Any arrow key, with no step selected | Select the first step | Pattern editor |
| Left arrow or Right arrow | Select the step before or after | Pattern editor |
| Up arrow or Down arrow | In a drum pattern, select the step on the lane above or below. In a melodic pattern, move the step's note up or down a semitone | Pattern editor |
| Shift+Up arrow or Shift+Down arrow | Move a melodic step's note up or down an octave | Pattern editor |
| Enter | Turn the selected step on or off | Pattern editor |
| Space, after the arrow keys picked a step | Turn the selected step on or off. After you click a step, Space plays and stops instead. Press Esc to let go of the step | Pattern editor |
| Shift+Enter or Shift+Space | Change the step's level: Accent, then Ghost, then Normal | Pattern editor |
| Delete or Backspace | Turn the selected step off | Pattern editor |
| Esc | Select no step | Pattern editor |
| Ctrl+Up arrow or Ctrl+Down arrow | Change the step's velocity. Add Shift for a smaller change | Pattern editor |
| Ctrl+Left arrow or Ctrl+Right arrow | Nudge the step early or late. Add Shift to move it one tick | Pattern editor |
| Alt+Left arrow or Alt+Right arrow | Shift every step on the lane one place | Pattern editor |
| A | Mark or clear the accent row at the selected step, in a drum pattern | Pattern editor |
| Ctrl+C | Copy the lane's steps | Pattern editor |
| Ctrl+V | Paste copied steps into the selected lane | Pattern editor |
| Ctrl+Shift+V | Paste copied steps as a new lane | Pattern editor |
| Shift+F10 or the Menu key | Open the selected lane's menu | Pattern editor |
| Shift+click a step | Change the step's level: Accent, then Ghost, then Normal | Pattern editor |
| Ctrl+drag a step left or right | Nudge it early or late | Pattern editor |
| Shift+mouse wheel | Scroll across the steps when they don't fit | Pattern editor |
| Left arrow or Right arrow | Pick the chord before or after | Key and chords row |
| Shift+Left arrow or Shift+Right arrow | Add the chord before or after to what's picked | Key and chords row |
| Esc | Pick no chords | Key and chords row |
| Ctrl+A | Pick every chord | Key and chords row |
| Delete | Delete the picked chords, or the selected key change | Key and chords row |
| Ctrl+C or Ctrl+X | Copy or cut the picked chords | Key and chords row |
| Ctrl+V | Paste chords at the playhead | Key and chords row |
| Shift+click a chord | Pick every chord from the first one picked to this one | Key and chords row |
| Ctrl+click a chord | Add the chord to what's picked, or take it out | Key and chords row |
| Ctrl+Shift+click a chord | Add every chord from the first one picked to this one, and keep the others | Key and chords row |
| Alt+drag a chord or a key | Move it, or change its length, off the Snap grid | Key and chords row |
| Enter | Open the picked chord in the Chords window, or the picked key change in the Key window | Key and chords row |
| Alt+Left arrow or Alt+Right arrow | Go to the chord, or the key change, before or after | Chords and Key windows |
| Esc | Close the window | Chords and Key windows |
| 1 to 7 | Use one of the chords in the key | Chords window |
| A to G | Start typing a chord name | Chords window |
| Enter | Use the chord typed in the box | Chords window |
| Hold Space on a chord | Hear the chord while you hold it, then use it | Chords window |
| Ctrl+F | Go to the Find box | Event list |
| Enter | Start typing in the row's value. On a row you can't change, move the playhead to it | Event list |
| F2 | Start typing in the row's value | Event list |
| Ctrl+Enter | Move the playhead to the picked event | Event list |
| Delete | Delete the picked events | Event list |
| Enter, while typing a value | Keep what you typed | Event list |
| Esc, while typing a value | Put the old value back | Event list |
| Tab or Shift+Tab, while typing a value | Keep it and go to the next or previous value | Event list |
| Up arrow or Down arrow, while typing a value | Keep it and go to the same value in the row above or below | Event list |
| Enter, in the boxes under the list | Apply the change | Event list |
| Esc, in the boxes under the list | Put the boxes back and go back to the list | Event list |
| Left arrow or Right arrow | Go to the step before or after | Strum lane |
| Home or End | Go to the first or last step | Strum lane |
| D, U, d, u, x, R, T, B, P, G, g, 1 to 4, or - | Type that stroke on the step and go on to the next one | Strum lane |
| Enter or Space | Click the step: Down, then Up, then Ring on. With a Paint chip picked, put its stroke there | Strum lane |
| Delete | Let the step ring | Strum lane |
| Insert | Add a step | Strum lane |
| Backspace | Remove the step | Strum lane |
| Page Up or Page Down | Raise or lower the Strokes level. Add Shift for the Soft level | Strum lane |
| Shift+F10 or the Menu key | Open the step's menu | Strum lane |
| Enter, in the Edit as text box | Keep the pattern you typed | Strum lane |
| Left arrow or Right arrow | Make the strum longer or shorter. Add Shift to change it by ten | Strum curve |
| Up arrow or Down arrow | Change the strum's bend | Strum curve |
| Left arrow or Right arrow | Move the shaded frets | Strum neck |
| Up arrow or Down arrow | Move the capo | Strum neck |
| Left arrow or Right arrow | Go to the step before or after | Block chords lane |
| Home or End | Go to the first or last step | Block chords lane |
| X or H | Type a hit and go on to the next step | Block chords lane |
| x or S | Type a soft hit and go on to the next step | Block chords lane |
| - or . | Type nothing new and go on to the next step | Block chords lane |
| Enter or Space | Click the step: Hit, then Soft hit, then Nothing new. With a Paint chip picked, put it there | Block chords lane |
| Delete | Clear the step | Block chords lane |
| Insert | Add a step | Block chords lane |
| Backspace | Remove the step | Block chords lane |
| Page Up or Page Down | Raise or lower the Hits level. Add Shift for the Soft level | Block chords lane |
| Shift+F10 or the Menu key | Open the step's menu | Block chords lane |
| Enter, in the Edit as text box | Keep the pattern you typed | Block chords lane |
| Arrow keys | Move between the tiles in a group, such as Chords from, Voiced for or What to play | Generators |
| Mouse wheel over a Euclidean ring | Add or take away a hit. Hold Shift to add or take away a step | Generators |
| Enter, in the Seed box | Keep the seed you typed | Generators |
| Esc, in the Seed box | Put the old seed back | Generators |
| Shift+F10 or the Menu key, on a setting | Open Learn controller and Forget controller | Generators, Intensity and Variation |
| Esc, while Learn controller listens | Stop listening | Generators, Intensity and Variation |
| Enter, in an L-system's rule boxes | Keep what you typed | Generators |
| Up arrow or Down arrow | Move the note up or down a semitone | Note fields |
| Page Up or Page Down | Move the note up or down an octave | Note fields |
| Enter | Keep the note you typed | Note fields |
| Esc | Put the old note back, or stop listening for a key | Note fields |
| Left arrow or Right arrow, in the keyboard picker | Move a semitone | Note fields |
| Up arrow, Down arrow, Page Up or Page Down, in the keyboard picker | Move an octave | Note fields |
| Space, in the keyboard picker | Play the key | Note fields |
| Enter, in the keyboard picker | Pick the key | Note fields |
| Shift+click a key or a drum | Hear it without picking it | Note fields |
| Enter, in the Find a drum box | Pick the first drum in the list | Note fields |
| Down arrow, in the Find a drum box | Go to the list of drums | Note fields |
| Arrow keys | Move the control that has the focus | MIDI Mixer |
| Shift+drag or Shift+mouse wheel | Move a knob or the fader in smaller steps | MIDI Mixer |
| Enter, in the track's name | Keep the name you typed | Track setup |
| Esc, in the track's name | Put the old name back | Track setup |

<a id="not-built-yet"></a>

## Limits in Preview 17

- **Lyrics:** A song has one set of timed lyrics. [Ruby](#lyrics) can show how to read a word, but it isn't a second language track.
- **DAWproject:** Some MIDI data doesn't make the trip. See [DAWproject files](#dawproject-files) for what Preview 17 imports, what it exports, and what its count of skipped items misses.
- **MusicXML:** Export writes song tags as rehearsal marks and track tags as words above a staff. Preview 17 doesn't read those marks or words back as tags. Keep the `.midisequence` file if you need them.
- **Pattern and generator editors:** Playback follows the song's key changes, but a melodic pattern shows the notes you wrote. A generator's drawing can also differ from what you hear after a key change or with **Chord tones** on. A [notes clip's piano roll](#following-the-key-and-chords) can show both written and played pitches.

## Learn more

- [Windows MIDI Glass]({{ site.baseurl }}/tools/midiglass/), to build a control surface for the sequencer
- [Windows MIDI Monitor]({{ site.baseurl }}/tools/midi2monitor/), to see what the sequencer sends
- [Windows MIDI Keyboard]({{ site.baseurl }}/tools/midikeyboard/), to play notes into a track from the screen

## App provenance

This app was coded by AI using GitHub Copilot, guided by Pete Brown.
