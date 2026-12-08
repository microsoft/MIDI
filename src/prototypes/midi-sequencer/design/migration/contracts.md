# Sequencer windowing migration: contracts

Status: **draft from step 0.** These rules become frozen when the migration coordinator approves them. After that, a change needs a written request to session B and a ledger update, so every session builds against the same rules.

The word "session" here means one of the sessions doing the migration: B (shell and integration), C (application and commands), D (Settings and shortcuts), E (clip editors) and F (Mixer, Event list and Stage view).

This page says what must stay true. The list of everything the app does today is the [feature ledger](feature-ledger.csv). Who owns each source file is in [partial-ownership.md](partial-ownership.md). [README.md](README.md) explains every file in this folder. [performance-baseline.md](performance-baseline.md) says how speed and memory are measured.

Everything below was written from reading the current source. Where the new design adds a rule that the old code doesn't follow yet, the text says so.

## 1. Ground rules

- The Windows MIDI Services API is not changed by this work. No new or changed `Windows.Devices.Midi2` types.
- Every behavior in the ledger is kept, or its removal is a decision made by the person who owns the product. "Not yet checked" is not the same as "kept".
- Behavior moves once. When code moves to the new design, the old copy is deleted in the same change. No second implementation is left behind.
- The remote-control wire map (the header comment in `RemoteControl.h`) does not change.
- All text a person sees comes from the resource files. All new text is en-US.
- Bug fixes can land in the old UI during the migration if the ledger row is updated by B. New UI features wait for the command registry (the end of step 1). Changes to the song model alone can land with a ledger row.

## 2. Panes

A pane is a piece of the window that can be shown, hidden, moved or docked. Each has a permanent ID. Saved layouts and commands refer to the ID, so it never changes once frozen.

| Pane ID | What it is | Default place | How many | Owner |
| --- | --- | --- | --- | --- |
| `menu.main` | Main menu: File, Edit, Sequence, Studio, View, Help | Top of the window | One | B (registers), each owner adds its items |
| `bar.toolbar` | Toolbar: transport, position, snap, tempo and the other always-visible controls | Under the menu | One | B |
| `pane.arrangement` | Track headers, timeline and clip launcher as one view, with its rows (Key and chords, tempo, meter and automation, lyrics) | Center | One | C |
| `pane.clipEditor:<clipId>` | One open clip: piano roll, pattern editor, note tools or a generator | Bottom tab group, one tab per open clip | One per clip | E |
| `pane.mixer` | MIDI Mixer | Bottom tab group | One | F |
| `pane.eventList` | Event list | Floating, can dock | One | F |
| `pane.settings` | Settings with its pages | Floating, not modal | One | D |
| `pane.stage` | Stage view | Floating, can dock, can fill the main window, can go full screen on its own monitor | One | F |

Rules for every pane:

- A pane gets its song, selection and commands through the context described in section 4. It does not read or write `MainWindow` members.
- A pane says which key behavior it has (the `FocusedPart` values in `KeyRouting.h`) and keeps it after it moves into a new host. Section 7 lists them.
- Closing a pane never loses song data. A pane holds only view state (scroll, zoom, size), and view state is saved in the layout, never in the song.
- The tab ID of a clip editor contains the clip ID. A saved layout stores that the group exists, not which clips were open.
- Modal dialogs (save changes, file pickers, the text prompt, the Transpose source dialog) stay dialogs. They are shell services, not panes. They are shown through `MainWindowDialogs` (owner B).

How the ledger names the places maps to these IDs like this:

| Ledger text | Pane ID |
| --- | --- |
| Main menu: File (and the other menus as they are added) | `menu.main` |
| Toolbar, Toolbar: transport | `bar.toolbar` |
| Arrangement and every row or part that begins with "Arrangement:" | `pane.arrangement` |
| Clip editor tab and every part that begins with "Clip editor tab:" | `pane.clipEditor:<clipId>` |
| MIDI Mixer tab | `pane.mixer` |
| Stage view pane | `pane.stage` |
| MIDI Mixer tab and Stage view pane | Both (live controls that appear in each) |
| Settings and every page that begins with "Settings:" | `pane.settings` |
| Shell: window, Shell: key routing | Not a pane: the shell (B) |

Settings pages: Appearance, Editing and display, Files and saving, MIDI and studio, Playback and performance, Assistance. The gear popup items map to these pages.

## 3. Commands

A command is one thing a person can ask the app to do. Menus, toolbar buttons, shortcuts, the remote control and tests all invoke commands the same way.

### 3.1 Command IDs

- The format is `<domain>.<verb>[Object]` in lower camel case, for example `transport.playStop` or `arrange.deleteSlotClip`.
- An ID is permanent. If a command is renamed, the old ID stays as an alias. An ID is never reused for something else.
- The domains in use are listed here. A new domain needs B's agreement.

| Domain | What it covers | Mostly owned by |
| --- | --- | --- |
| `file`, `app`, `edit`, `layout` | Documents, imports, exports, application behavior, undo and redo, layouts | C (B for `layout`) |
| `transport`, `clock` | Play, stop, position, snap, clock and sync | C (B for toolbar placement) |
| `arrange`, `track`, `clip`, `tempo`, `harmony`, `record`, `remote`, `device`, `provenance`, `clipboard` | Arrangement, tracks, tempo, meter, automation, harmony, recording, remote control, devices, provenance, clipboard | C |
| `notes`, `pattern`, `generator`, `lyrics` | Piano roll, note tools, pattern editor, the 13 generators, lyrics | E |
| `mixer`, `eventlist`, `perform`, `stage` | Mixer, Event list, live performance, setlists, Stage view | F |
| `settings`, `studio` | Settings pages, studio setup | D |

The ledger's command ID column is a starting list. IDs that came from the generator have the source `generated` and are placeholders until the owner confirms them.

### 3.2 What a command has

- **A stable ID** and a localized display name (from a resource file).
- **Typed arguments.** Allowed types: a song object ID (track, clip, scene), a position or length in ticks (64-bit whole number), a whole number or decimal with a stated range, a true/false value, an enumeration written as its name, text, and a file path that the caller already chose. A command never asks for a XAML object, and never reads the selection on its own.
- **A result.** One of: `Done`, `Canceled`, `NotAvailable` or `Failed`. It carries a resource key for the message, the name of the undo step if it made one, and the IDs of anything it created.
- **Enablement.** Given a context, a command says whether it can run, and if not, why, as a resource key. A disabled command shows its reason in the menu or tooltip.
- **A scope.** `Window` (always available), `Document` (needs a song), `Pane` (needs a particular pane), or `Editor` (needs a focused clip editor of one type).
- **Shortcuts.** Defaults live with the command as data. People change them in Settings.

### 3.3 Rules for running a command

- It receives its context explicitly (section 4). A command that starts slow or asynchronous work copies the context first.
- When async work finishes, it checks that the song is still the same (same `DocumentId`, same `DocumentVersion`) and that the objects it touches still exist. If not, it quietly does nothing and returns `Canceled`.
- Questions to the person (save changes, confirm delete, pick a file) are separate from the work. The command asks through the shell and then calls a plain function that does the work. That function can be tested and called by the remote control without a dialog.
- A command that changes the song makes exactly one undo step, through the existing undo stack (section 6). It does not record a second copy of the change.
- It never throws out of the UI thread or a thread body. A failure becomes `Failed` plus a message.
- **Live MIDI events do not go through commands.** Notes, controllers, pads held down and the clock are handled directly. A command may start or stop that handling (play, hold an effect), but it is not in the path of each event.

## 4. Context and selection

The context passed to every command is:

- `DocumentId`: a number assigned each time the song is replaced (section 5). New.
- `DocumentVersion`: the document change counter the app already keeps (`m_version`). It goes up on every edit and on every song switch.
- The selection (below).
- Which pane is focused, and its `FocusedPart` value.
- The focused clip editor, if there is one.

Selection rules:

- The arrangement owns the track and clip selection: the selected track IDs, the anchor track, and the selected placement. Today a placement is picked by its position in the track's list, so a command that takes one must also check `DocumentVersion`. Giving placements IDs is an open question (section 10).
- Each clip editor owns the selection inside its own clip: notes, pattern steps, strokes.
- The Mixer and Event list show and act on the track selection. They change it only through a selection command, like any other pane.
- A command reads the selection once, when it is invoked, and works on that copy.
- If a clip-scoped command has no focused clip editor, it is disabled with the reason "No clip editor is focused", not hidden.
- A read-only song (one saved by a newer version) disables every command that changes the song, with a reason.

## 5. Object lifetimes and song switching

| Thing | Lives as long as | Notes |
| --- | --- | --- |
| Command registry, key map, layout manager, settings store | The app window | Created by B at startup. |
| The song, its undo history, selection, mixer edit in progress, armed automation, live-control state, state recalls | One song | All replaced on a song switch. |
| Playback engine and the MIDI session | Owned by C | A pane never creates, keeps or closes them. |
| A pane and its view state | Until the pane is closed | Floating and docked panes are the same pane. |
| A clip editor | The open clip | Closed when its song is replaced. |

A song switch is anything that replaces the song: New, Open, a recent file, a dropped file, file activation, the sample, and setlist next and previous.

Today the switch (`MainWindow::OpenSequence`) does this, in this order, and the new design keeps it:

1. Stops playback and forgets the playback state.
2. Replaces the song and its path. Sets "unsaved changes" to false. Sets the read-only flag if the file came from a newer version. Resets the setlist tempo and the autosave state.
3. Clears the undo history, live-control state, state recalls, track and clip selection, mixer edit in progress, armed automation, playhead position and scroll.
4. Counts a new document version.
5. Closes the clip editor, rebuilds the layout, publishes the song to the engine, opens the first clip in the editor, rebuilds the track headers, the Mixer and the Event list, and starts getting the device connections ready in the background.
6. Updates the title, saved state, undo buttons and displays. Shows a message if the file was from a newer version or had skipped items. Remembers the folder and the recent list.

New rules on top of that:

- The "Save changes?" question is asked once, before step 1, by the command that starts the switch. Cancel stops the whole switch and changes nothing. A song with a file and AutoSave on saves and continues without asking.
- All clip-editor tabs, including floating ones, close in step 5 without asking again.
- The Mixer, Event list, toolbar and Stage view rebind through one "song replaced" notification. No pane is rebuilt by a direct call from the command.
- Floating panes (Event list, Stage view, Settings) stay open through a switch and show the new song.
- Edits that are pending (a slider drag, a mixer edit) are committed or canceled before step 1. They are never applied to the new song.
- Background work started for the old song checks the `DocumentId` when it finishes and drops its result if the song changed.
- A setlist switch keeps its current timing: the next song is prepared ahead of time and the switch happens at the safe moment. It is not slowed down by this work.
- Closing the window goes through the same "ready to close" check as today. It can cancel the close.

## 6. Storage and undo

| What | Where it is kept | Dirties the song | Goes on the song undo list |
| --- | --- | --- | --- |
| Song data (tracks, clips, notes, tempo, tags, scenes) | The song file | Yes | Yes |
| Song changes made while it plays (live controls, mixer moves) | The song file | Yes | Yes, as one step, through the before-edit hook and the mixer commit |
| Selection, scroll, zoom | The layout (view state) or nowhere | No | No |
| App choices (the Settings pages, window placement, recent files) | The app's own settings (`AppSettings`) | No | No |
| Pane layouts | Layout files, one per layout name | No | Under View > Layouts only |
| Play, stop, position, hold and launch | Nowhere | No | No |

- `AppSettings` stays the settings store for now. Only the Settings pane and its owner (D) change what is stored there. Anything that needs to be shared (like the acrylic appearance) is designed first as a shared setting, not copied into a pane.
- The song undo list is the existing `UndoStack`: each step is named, each change finds its target by ID, and the list stays under a memory ceiling by forgetting the oldest steps. Keep all of that.
- Two hooks exist today and must keep working. `m_undo.SetBeforeEdit` commits a pending live-control edit as its own step before any new step, undo or redo. `CommitMixerEdit` commits a mixer edit before save, close, play changes and song switches. Commands bridge to them. They do not copy them.
- Saved layouts store pane kinds, places and sizes, not clip IDs or songs. They carry a format version. A layout from a newer version, or one that is damaged, is not used and not deleted: the app starts with the default layout and leaves the file as it is.
- With two windows open, the last to close writes the layout. Neither window may leave a partial file behind (write to a temporary file, then replace).
- Nothing reads or writes the MIDI Services configuration file. Anything that needs that configuration uses the Windows MIDI Services API.

## 7. Keyboard focus

Keys are decided in this order. The first rule that takes the key wins.

1. **F7 and F8** step to the previous and next song in the setlist. They work everywhere, including text boxes and the Stage view.
2. **While the Stage view is shown,** only Space, Home, End, Page Up, Page Down, L, R, T and F11 are kept, and only without Ctrl. The rest wait.
3. **The focused part decides next** (`FocusedPartTakesKey`). With Ctrl held, only a text control takes the key, so Ctrl shortcuts such as Undo work everywhere else. Without Ctrl:
   - Text, number and combo boxes take every key.
   - A part tagged `TakesOwnKeys` (such as the Strum stroke lane) takes every key.
   - A list or scroll area takes Home, End, Page Up and Page Down.
   - The pattern editor takes Delete, and takes Space once a step was picked with the arrow keys, until the next click.
   - A clip editor and the launcher take Delete.
   - A Stage view pad or an effect button takes Space: it launches the pad, or holds the effect while Space is down.
   - The timeline takes none of the window keys. Its own keys are in the ledger.
   - A track flag button takes nothing, so Space still plays and stops. Enter clicks or holds the flag.
   - A control with no keys of its own never takes a window shortcut.
4. **Shortcuts the person assigned** replace the default for a command at this level. They never win over a part that takes the key in rule 3.
5. **The Sequencer's documented shortcuts** (the defaults in the ledger).
6. **Docking defaults** come last. If a docking default collides with a documented Sequencer shortcut, the docking default moves or ships unassigned. Every collision is written in the ledger at step 2.

Bindings are scoped by editor type, including the dynamic `pane.clipEditor:<clipId>` tabs.

Cases that must still pass after each step (the ledger rows `route:*`, `key:*` and `gesture:*` have the detail):

- Space toggles keyboard-selected pattern steps, otherwise plays and stops.
- Space launches a focused Stage view pad.
- Space still plays and stops while a mute or solo button has focus and Enter is held on it.
- Delete acts on the focused editor, the launcher, or the selection in the arrangement.
- F7 and F8 work while typing in a text box.
- Ctrl+E in the Settings search box wins over the Event list shortcut. This is a new rule: today Ctrl+E opens the Event list and Settings has no search box yet.
- Key-up and loss of focus end any hold (held effects, held Enter, a pad held with Space).

## 8. AutomationId names

These are what screen readers, UI tests and the measuring script use to find controls.

- **Existing IDs do not change.** In WinUI 3 the `x:Name` is the AutomationId by default (for example `PlayButton`, `StopButton`, `MixerToggle`, `PositionText`). Tests and the performance script depend on them.
- **New structural parts** use `<PaneName><Part><Role>` in Pascal case, for example `ArrangementTimelineRuler`, `MixerStripList`, `EventListTable`. A pane's root is `<PaneName>Pane`, such as `StagePane`.
- **Controls that run a command** use the command ID as the AutomationId when they are set in code, for example `transport.playStop`. The same command in a menu uses `menu.<commandId>`.
- **Repeated items** add the object ID after a colon: `track.mute:<trackId>`, `pane.clipEditor:<clipId>`.
- Names a person hears (the `Name` property) come from resource files. They are not the AutomationId.
- Every new interactive control has an AutomationId and an accessible name. A control with no ID is a defect in review.

## 9. Who owns which MainWindow file

There are 99 `MainWindow*.cpp` partial files. Each has one owning session, listed in full in [partial-ownership.md](partial-ownership.md) (made from `ledger-map.psd1`). To change an owner, change the map and run the generator again.

| Owner | Role | Files | Examples |
| --- | --- | ---: | --- |
| B | Shell and integration | 4 | `MainWindow.xaml(.cpp)`, `Dialogs`, `Plates`, `KeyRouting` |
| C | Application and commands | 37 | `Document`, `Recent`, `AutoSave`, `Import`, `Playback`, `Arrange`, `Track`, `Automation`, `Harmony`, `Chord*`, `Remote`, `Performance` |
| D | Settings and shortcuts | 6 | `Style`, `NoteNames`, `Studio`, `Clock`, `Ports`, `TransposeSource` |
| E | Clip editors | 38 | `RollView`, `NoteEdits`, `Pattern*`, `Strum*`, `Block*`, `Arpeggiator*`, `Generator*`, `Life`, `Lyrics` |
| F | Mixer, Event list and Stage view | 14 | `Mixer*`, `EventList`, `Stage`, `Setlist`, `Intensity`, `MuteGroups`, `PerformanceStates`, `Effects` |

How ownership works:

- B owns the shell, the lists of panes and menus, the project files and the resource manifests. Others send B their additions.
- C extracts the application state out of `MainWindow.xaml.h` first. After that C hands the shell to B.
- D, E and F add focused modules in new files and ask B to register them. A big existing file gets only a call site, not a rewrite.
- A partial that two sessions need (for example `Setlist`, which touches song switching) is owned by one, and the other asks in writing.
- Judgment calls that the coordinator should confirm: `SceneThen` (the scene header is filed with C, the behavior with F), `LiveControls`, `Lyrics` and `LiveChords`. Several live-performance parts span the Mixer, the Stage view and the toolbar.

## 10. Decisions still open

- **Stage view keys (needs the product owner before step 3).** Proposed: F11, the Stage button and View > Stage view show the pane and focus it. F11 while it is focused switches between pane size and full screen. Esc, or the arrow at the pane's top left, leaves full screen first and then hides the pane. Today F11 toggles the view and Esc hides it.
- The owner split in section 9 is a proposal.
- Transport has no family of its own in the F01 to F27 list, so its rows are filed under F06 and F27.
- Placements are found by their position in a track today. Decide whether commands get placement IDs or keep the position plus `DocumentVersion`.
- Docking default keys that collide with documented shortcuts are recorded at step 2.
- The AutomationId scheme in section 8 for new controls needs B and C to agree.
