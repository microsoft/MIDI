# Sequencer windowing migration: contracts

Status: **infrastructure contracts frozen for step 1 after the coordinator's review and the corrections below.** The performance baseline is still unmeasured, so step 0 as a whole is not complete. This page separates:

- **Infrastructure contracts** are the pane IDs, the shape of a command and its results, the context and selection rules, placement identity, song switching, the edit journal, the key order, the AutomationId rules and file ownership. These rules are accepted and frozen for step 1. Changing them needs a written request to session B and a ledger update, so every session builds against the same rules.
- **Per-feature command IDs** are the IDs in the ledger's command ID column. They are not frozen by this page. Each one is a candidate until its owner maps it to a real operation (section 3.1).
- **Stage view F11/Esc behavior** is accepted by the product owner, including restoring its last presentation and monitor. Section 7.1 records the requirement. The hosted implementation is connected in the source activation candidate; runtime checks remain pending.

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
| `settings:tree` | Settings navigation tree | Floating Settings window, not modal | One | D |
| `settings:<tabId>` | One Settings catalog tab, including Keyboard shortcuts | Beside the Settings tree; can move to another host | One per tab | D |
| `pane.stage` | Stage view | Floating, can dock, can fill the main window, can go full screen on its own monitor | One | F |
| `pane.script` | Script source, permission, run/stop and output | Floating, can dock | One | B |
| `pane.effects` | Performance effects from the transport | Floating, can dock; controls wrap to the available width | One | B |

Rules for every pane:

- A pane gets its song, selection and commands through the context described in section 4. It does not read or write `MainWindow` members.
- A pane says which key behavior it has (the `FocusedPart` values in `KeyRouting.h`) and keeps it after it moves into a new host. Section 7 lists them.
- Closing, hiding or moving a pane never loses song data and never changes the selection.
- The selection and each clip editor's state belong to the app, not to the pane's controls (section 4). Editor state means which clip it shows, on which track and placement, the selection inside the clip, and the tool in use. When a pane is hidden and shown again, or its controls are rebuilt (it moves to another host, docks, floats, or its theme changes), it reads that state back and shows the same thing. This is new: today much of this state is kept in `MainWindow` members next to the controls.
- A pane's own look (scroll, zoom, size, which tab is in front) is layout state. It's saved with the layout, not in the song.
- Some values that look like view state are saved in the song today and stay there, because this work doesn't change the file format: track heights, the tempo row height, which folders are open, and whether the Meter and the Key and chords rows are shown. Section 6 says how each one is undone.
- The tab ID of a clip editor contains the clip ID. A saved layout stores that the group exists, not which clips were open.
- Modal dialogs (save changes, file pickers, the text prompt, the Transpose source dialog) stay dialogs. They are shell services, not panes. They are shown through `MainWindowDialogs` (owner B).
- Script source, output, edit permission and the running controller live outside the pane's XAML. Moving, rebuilding or closing its view does not cancel a run. Every run captures the current document ID; switching songs or closing the app cancels it. Edit permission is granted separately for each run. These values are not saved to the song or app settings.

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
| Settings and every page that begins with "Settings:" | `settings:tree` and the matching `settings:<tabId>` |
| Shell: window, Shell: key routing | Not a pane: the shell (B) |

Settings pages: Appearance, Editing and display, Files and saving, MIDI and studio, Playback and performance, Assistance. The title gear opens or focuses Settings without toggling it closed or moving a deliberately docked navigation pane. Headerless groups expose their normal pane menu through unhandled context requests. The navigation grip and Float action move navigation and its explicitly attached pages together. A page or page-group move without navigation detaches only that selection. Independent pages stay independent in the same host; a center drop into an attached group can reattach eligible catalog pages.

Settings attachments are model data, copied by layout history and saved as optional `moveUnits` metadata. The catalog supplies exact eligible IDs, never a prefix sweep. Whole-unit movement retains tab state and split proportions and includes collapsed members; unrelated panes are not collected. Area switches manage attached pages and leave independently open pages alone. Closing a page ends its separation: an explicit reopen joins an attached page group (visible first, otherwise a collapsed one, which expands) or creates one beside navigation, never within navigation's tab group. A user close of a separate page applies that return at once, in the same history step, while navigation is open, not collapsed and showing the page's area; the page group keeps its shown tab, and otherwise the page waits for its area or an explicit reopen. Generic pane opening follows the same policy and opens navigation in the same candidate change if needed. A Dock command with a chosen open destination overrides it: the page goes there, detaches, and joins an attached group only by a center drop into it. A closed or missing target keeps the default return. A failing default callback may leave the candidate changed, so callers discard it. Missing metadata is adopted only for an intact dedicated floating owner/page host; an undecided closed owner is not marked decided until it opens. Loading does not adopt closed pages or reset ambiguous layouts, and saved empty decisions remain intact until an explicit attachment. AutomationIds are `SettingsMoveTogetherGrip` and `SettingsFloatTogether`. Fake model, file and history coverage is separate from pending live UI acceptance.

The Settings identity refinement keeps the shared tree-and-tabs host. `pane.settings` is only the logical destination of `settings.open`, not a registered pane, another renderer or an ID shared by all tabs. Focus, close and layout handling use the actual physical IDs. For example, the Style tab is `settings:appearance.style` and Keyboard shortcuts is `settings:keyboard.shortcuts`.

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

The ledger's command ID column is a list of candidates, not frozen IDs. Every ID in it, whether the script made it (source `auto`) or a person wrote it (source `curated`), stays a candidate until its owner maps it to one canonical operation: the one model or service call that every way of starting it (menu, button, key, context menu, remote control, Stage view) uses. Rows that do the same thing get one ID. When the owner maps an ID, it goes at the end of `MappedCommandList` in `AppCommand.cpp`, and the ledger script gives its rows the source `mapped`. From then on the ID is permanent under the rules above. `mapped` means the ID was checked against the source. It doesn't mean the behavior was checked, so the row's evidence status doesn't change.

`MappedCommandList` is application metadata, not a second command registry. C coordinates changes to this one list. Other owners send C their canonical operation mappings rather than editing the list at the same time. B owns the shared CommandKit registry and shell bindings; C supplies the application registration and handlers.

The mapped Undo, Redo, Cut, Copy and Paste commands carry `Standard = true` into CommandKit because they do the usual Windows job for their keys. Play/Stop does not: Space normally presses the focused button, so its expected-key note stays. This metadata change does not add a shortcut or change focus routing.

The documented Home, End, Page Up, Page Down, L, T, Ctrl+G, Ctrl+T and Delete keys now have application mappings. Ctrl+D maps to the existing `edit.duplicate`, not a second duplicate operation. Ctrl+A stays with the pane or native control. The mappings reuse the existing navigation, loop, tap, track and deletion operations. Home still does not scroll; the Go-to-start button still does. The loop button supplies its checked value, so it does not toggle twice. B owns activating the registry's Effective bindings and retiring the old fixed accelerators together; an overridden or removed key must not reach a fixed-key fallback. Floating-root dispatch and live behavior are not verified by these source changes.

Ctrl+Shift+V maps to the existing `clipboard.pasteAsNewPatternLane` only in the focused pattern editor. It needs a captured lane and an internal lane copy. Drum patterns need room for a new lane; melodic patterns keep the old shortcut behavior of pasting into their one existing lane. `Editing.PatternIsMelodic` captures that distinction, without a second command or a fixed-key fallback. Text controls and other panes keep their own keys.

The arrangement Delete operation captures its target before running: tempo or automation, then harmony, meter, notes and placements, in the existing order. A protected first tempo or meter point, or selected notes that cannot be edited, never falls through to delete placements. `Editing.SelectedNotesEditor` keeps the notes' owner when focus leaves that editor; a missing or mismatched owner refuses deletion instead of deleting placements. Per-pane readers capture this owner with their notes and lifetime validator. Point indices are checked against the captured document version. Add track captures the primary arrangement track for its destination and insertion point, not the Shift-selection anchor or the focused clip editor's track. Per-pane context readers keep those arrangement values while capturing their own editor and selections.

Go to position uses the originating host and document, and reports its actual dialog result. Same-document edits may continue while it is open. It parses the entered position against the current meter again before moving, with no wait between that check and the move. A retired host or replaced document refuses the move.

### 3.2 What a command has

- **A stable ID** and a localized display name (from a resource file).
- **Typed arguments.** Allowed types: a song object reference (a track, clip or scene ID, or a placement reference from section 4.2), a position or length in ticks (64-bit whole number), a whole number or decimal with a stated range, a true/false value, an enumeration written as its name, text, and a file path that the caller already chose. A command never asks for a XAML object, and never reads the selection on its own.
- **A result.** One of:
  - `Done`: the work was done. It carries the name of the undo step if it made one, and the IDs of anything it created.
  - `Canceled`: the person said no, or the app stopped the work. It carries why: the person canceled, a newer request of the same kind replaced it, or the window is closing.
  - `Stale`: the song or an object the command was given changed before the work could be applied, so nothing was changed. It carries why: `DocumentChanged` (a different song is open now), `ObjectGone` (the track, clip, placement or scene no longer exists), `TrackChanged` (a placement moved from the track required by this command), `VersionChanged` (the object is still there but was edited since the work started, and the work can't be applied on top of that edit) or `SettingChanged` (a Settings value was changed somewhere else since).
  - `NotAvailable`: the command can't run in this context. It carries the reason.
  - `Failed`: something went wrong. It carries a message.

  Every result except `Done` carries a resource key for its message.
- **Already-shown messages.** `MessageShown` defaults to false. An operation that already displayed its refusal sets it true so the shell still records the result but does not show the same error again. Sequence Info uses this for a refused commit; other dialog errors still reach the shell's error surface.
- **Enablement.** Given a context, a command says whether it can run, and if not, why, as a resource key. A disabled command shows its reason in the menu or tooltip.
- **A scope.** `Window` (always available), `Document` (needs a song), `Pane` (needs a particular pane), or `Editor` (needs a focused clip editor of one type).
- **Shortcuts.** Defaults live with the command as data. People change them in Settings.

### 3.3 Rules for running a command

- It receives its context explicitly (section 4). A command that starts slow or asynchronous work copies the context first.
- When async work finishes, it checks before it touches anything: the `DocumentId` is the same, every object it names still resolves (section 4.2), and any required track or version still matches. Validation and application run together on C's serialized edit path, with no asynchronous wait between them. If a check fails, it changes nothing and returns `Stale` with the reason. It never reports `Done` for work it dropped.
- A stale result is found by these checks, not by catching the error a missing object would cause. The caller decides what to show (a status message for something the person asked for, nothing for a background refresh), but every `Canceled` and `Stale` result is logged with its reason.
- Questions to the person (save changes, confirm delete, pick a file) are separate from the work. The command asks through the shell and then calls a plain function that does the work. That function can be tested and called by the remote control without a dialog.
- A command that changes the song makes exactly one undo step, through the existing undo stack and the edit journal (section 6). It does not record a second copy of the change.
- A command catches only the failures it expects, and turns each into `Failed` with a message. Nothing may escape the UI thread or a thread body, so the shell keeps one last catch at those edges. Reaching that last catch is a `Failed` result and a logged defect, never a quiet `Canceled` or `Done`.
- **Live MIDI events do not go through commands.** Notes, controllers, pads held down and the clock are handled directly. A command may start or stop that handling (play, hold an effect), but it is not in the path of each event.

## 4. Context and selection

The context passed to every command is:

- `DocumentId`: a number assigned each time the song is replaced (section 5). New.
- `DocumentVersion`: the document change counter the app already keeps (`m_version`). It goes up on every edit and on every song switch. A command can use it to notice that something changed, but it is not a way to name an object.
- The selection (4.1).
- Which pane is focused, and its `FocusedPart` value.
- The focused clip editor and its context (4.3), if there is one.
- Whether the song was saved by a newer version (today's `m_readOnly`). This is about protecting the file when saving (section 6.8). It doesn't turn off commands that change the song.
- The originating shell host lease, when the command needs one (4.4).

### 4.1 Selection

- The app owns the selection, in one selection service (owner C). Panes read it, and change it only through selection commands. This is new: today the selection is kept in `MainWindow` members (`m_selectedTrackId`, `m_selectedPlacement`, `m_morePlacements`).
- The arrangement's selection is the selected track IDs, the anchor track, and a list of placement references (4.2), one of which is the main one.
- Each clip editor's selection inside its clip (notes, pattern steps, strokes) is also kept by the app, per editor context, not inside the editor's controls. E decides how notes and steps are named in it and what survives an edit to the clip.
- The selection survives a pane being hidden, shown again, moved, docked, floated or rebuilt.
- The selection survives an edit. A placement reference still points at the same placement after an edit moves it in its track's list. An entry that no longer resolves (its placement was deleted, or undone away) is dropped, and the change is announced like any other selection change. This is new: today every edit clears the extra Ctrl selection, and undo and redo clear the selected placement, because both are kept as list positions.
- The Mixer and Event list show and act on the track selection. They change it only through a selection command, like any other pane.
- A command reads the selection once, when it is invoked, and works on that copy.
- If a clip-scoped command has no focused clip editor, it is disabled with the reason "No clip editor is focused", not hidden.
- A song saved by a newer version doesn't disable song changes as a group. Each operation keeps the permission it has today, including the few that already do nothing for such a song (section 6.8).

### 4.2 Placement identity

A placement is one use of a clip on a track's timeline. Today it is `{ ClipId, Tick, Length }` (`SequenceModel.h`), kept in a list per track, with no ID of its own. Code finds one by its position in that list (`ClipRef` in `ClipSelection.h`). Those positions change after many edits, because the list is sorted again by position in the song. That's why `CommitClipChange` clears the selection and picks the changed placements again.

The new design gives each placement a **runtime placement ID**. This is a new rule, owned by C, and it doesn't change the song file:

- Each placement in memory has a 64-bit placement ID. The ID is not written to the song file, so the file format does not change. A song read from a file gets fresh IDs.
- IDs come from a counter that the app keeps for each window, outside the song. Undo never winds it back, and an ID is never used twice in a window. (Each window is its own process today.)
- Comparing two placements still compares the clip, position and length only, not the ID. Code that finds a placement by what it contains, such as adding placements, beat detection and the file tests, works as it does today. Where code finds a placement it has just added by comparing contents, it should find it by its new ID instead, which removes any doubt when two placements are the same.
- Assign initial IDs at document load, before exposing selection or taking any undo snapshot. A creation, copy, paste, import, split or join assigns new IDs explicitly before its after-state is captured by `MakeTracksChange` or another undo delta. A move keeps the ID. The before-state already contains valid IDs. Assigning IDs only before engine publication would be too late: `CommitClipChange` captures the tracks before it calls `Commit`.
- Validate every proposed edit before committing it: all placement IDs are nonzero and unique in the document. An invalid edit returns `Failed` with a reason and a logged invariant failure in Release as well as Debug. It leaves the previous valid document, selection and journal unchanged. A duplicate found in an existing live document stops that operation and is reported; it is never repaired by renumbering whichever placement was encountered second. A copy can sort before its source, so that repair could redirect existing references. Engine publication never assigns or silently repairs IDs.

What happens to the ID:

| Action | Placement ID |
| --- | --- |
| Move along the timeline or to another track, by drag, keys or command | Kept |
| Change its length, trim it or loop it | Kept |
| Copy, paste, duplicate, Duplicate track, or a drag that copies | The creation path gives each copy a fresh ID before any after-state snapshot. The source keeps its ID even if the copy sorts before it. |
| Place a clip from the launcher, record a take, import | New ID |
| Split | The left part keeps the ID. The right part gets a new one. |
| Join | The result gets a new ID. The joined placements are gone. |
| Delete | Gone. A reference to it now resolves to `Stale` (`ObjectGone`). |
| Undo or redo | Restore the saved IDs without allocating new ones. `MakeTracksChange` saves whole tracks, so both snapshots must have valid IDs before the step is recorded. Any other delta that creates or removes a placement keeps its ID too. |
| Song switch | The new song has a new `DocumentId`. Every reference from the old song resolves to `Stale` (`DocumentChanged`). |
| Save, then open again | IDs are not kept in the file. Opening is a song switch. |

A command, the selection and the remote control name a placement with a **placement reference**: `{ DocumentId, PlacementId }`. This is its canonical identity. Resolve it across the document to find its current track and list position; that list position is used only inside the current edit step. A cross-track move keeps the reference valid and updates the app-owned selection and editor context to the new track. A list position plus `DocumentVersion` is never a lasting reference.

`TrackId` is context, not part of placement identity. An operation that requires a particular track also takes `ExpectedTrackId`. Resolve the placement first, then compare its current track with that precondition. A mismatch returns `Stale` (`TrackChanged`); never search the old track for a similar placement or target whatever now occupies the old list position. A missing placement returns `ObjectGone`, and a different document returns `DocumentChanged`.

### 4.3 Clip editor and playback context

A clip can be placed many times, on one track or several (linked placements). So a clip ID alone doesn't say where the clip plays.

- A clip editor's context is `{ DocumentId, ClipId, TrackId, PlacementId }`. The placement ID can be empty. `TrackId` is the playback context and follows cross-track moves; it is not part of the placement's identity.
- With a placement ID, the editor resolves that placement and uses its current track and position for the playhead, ghost notes, the Key and chords row, and the tempo and meter. If the placement is deleted, clear that reference and show that its playback context was lost; pending commands using it return `Stale`. Do not silently substitute another linked placement for an explicit reference.
- When an editor is opened without a placement reference, the app may choose the first placement on the requested track, matching today's `EditorPlacement` rule in `MainWindowGhostNotes.cpp`. Record the resolved reference in editor state. If there is no placement, the editor shows the clip with no song position.
- Opening an editor from a placement sets the placement ID. Selecting another placement of the same clip on the same track moves the editor to it, as today.
- The context is kept by the app (4.1), so the editor shows the same clip, track and placement after it's hidden, shown again or rebuilt.
- Closing an editor never removes a clip or a placement.
- Anything that shows what's playing in a clip (the editor's playhead, the notes as they are played) names the placement by its placement ID, not by its list position. Copies the playback engine makes of launched clips are not placements and don't get IDs.

The app's caller adapters take command context from the app-owned editor tab, not arrangement selection. Song edits reconcile the tabs after the version changes, and a song switch resets them before replacing the document. Note Copy uses the captured placement and song tick for tempo and meter. The existing unplaced rules stay separate: Copy uses tick zero; Hooktheory uses the song cursor. This is source-only evidence, not verification of the on-screen behavior.

Opening or focusing a clip editor from the arrangement leaves an independently hosted Mixer visible. The three legacy Mixer-hide calls run only before the shell panes are ready. This is source-only evidence; the visible behavior still needs verification.

### 4.4 Captured shell host (approved amendment)

`CommandContext::ShellTarget` is an optional `std::shared_ptr<ShellCommandTarget const>`. The app-only target holds an opaque, nonzero `uint64_t Id`; an empty pointer or ID 0 means there is no host target. No XAML object, window handle or root is part of the command context. This is separate from `NativeTextTarget`, which identifies a captured text control and selection.

B creates a distinct host lease before each menu opening transfers focus. B keeps the weak-root record and validates it before showing UI. Context capture, clipboard preparation and pending invocations keep that same lease. `FocusedPane`, current focus and the most recent menu cannot replace it. About returns `NotAvailable` when no usable host was captured, or `Stale` if that host went away while the operation was pending; it never falls back to the main root. This adds no CommandKit or public API surface.

`ReadApplicationCommandContext(root)` creates the immutable lease through `ShellCommandTargets::Capture`. `IsShellCommandTargetCurrent(context, root)` checks that lease, the root and its original content, prior unload, and window shutdown. Dialog commands use it before display and after awaits; a root loading again does not restore an invalidated capture. Shutdown clears all captures. Floating hosts must also call `ReleaseRoot` before teardown when the shell connects their close callbacks.

## 5. Object lifetimes and song switching

| Thing | Lives as long as | Notes |
| --- | --- | --- |
| Command registry, key map, layout manager, settings store, edit journal, placement ID counter | The app window | Created by B at startup, except the journal and the counter, which C creates. Each window is its own process today. |
| The song, its `DocumentId`, its placement IDs, its entries in the edit journal, the selection, clip editor state, mixer edit in progress, armed automation, live-control state, state recalls | One song | All replaced on a song switch. |
| Settings entries in the edit journal | The app window | Not removed by a song switch, because Settings belong to the app (section 6.4). |
| Playback engine and the MIDI session | Owned by C | A pane never creates, keeps or closes them. |
| A pane and its look (scroll, zoom, size) | Until the pane is closed | Floating and docked panes are the same pane. Its content can be rebuilt without losing app-owned state (section 2). |
| A clip editor | The open clip | Closed when its song is replaced. |

A song switch is anything that replaces the song: New, Open, a recent file, a dropped file, file activation, the sample, and setlist next and previous.

There is one song-switch service, owned by C. Every way of switching calls it. That includes the setlist: F owns how the setlist is shown and stepped through, and asks C's service to make the switch. F never replaces the song itself.

Today the switch (`MainWindow::OpenSequence`) does this, in this order, and the new design keeps it:

1. Stops playback and forgets the playback state.
2. Replaces the song and its path. Sets "unsaved changes" to false. Marks the song if the file came from a newer version, which changes how it's saved (section 6.8). Resets the setlist tempo and the autosave state.
3. Clears the undo history, live-control state, state recalls, track and clip selection, mixer edit in progress, armed automation, playhead position and scroll.
4. Counts a new document version.
5. Closes the clip editor, rebuilds the layout, publishes the song to the engine, opens the first clip in the editor, rebuilds the track headers, the Mixer and the Event list, and starts getting the device connections ready in the background.
6. Updates the title, saved state, undo buttons and displays. Shows a message if the file was from a newer version or had skipped items. Remembers the folder and the recent list.

New rules on top of that:

- The "Save changes?" question is asked once, before step 1, by the command that starts the switch. Cancel stops the whole switch and changes nothing. A song with a file and AutoSave on saves and continues without asking.
- In step 3, the old song's entries leave the edit journal. Settings entries stay (section 6.4).
- All clip-editor tabs, including floating ones, close in step 5 without asking again.
- The Mixer, Event list, toolbar and Stage view rebind through one "song replaced" notification. No pane is rebuilt by a direct call from the command.
- Floating panes (Event list, Stage view, Settings) stay open through a switch and show the new song.
- Edits that are pending (a slider drag, a mixer edit) are committed or canceled before step 1. They are never applied to the new song.
- `PrepareSongTransition` first finishes any custom Settings color edit, then asks the Event list to finish its edit. A refusal stops the remaining preflight. A queued Event list commit or unresolved draft returns `NotAvailable` without committing the Mixer, saving, discarding or replacing the song. On success it asks the Mixer to finish its controls and typed playback offset, then finishes clip editor drafts; an unresolved draft returns `NotAvailable`. Callers then read dirty/version and make their save or replacement decision. Recheck after a wait. Stage and Mixer hold controls are released only after the final decision, immediately before replacement. These caller changes and fake cases are source-only evidence until the combined app is exercised.
- The new song gets a new `DocumentId`. Placement references, editor contexts and async work from the old song resolve to `Stale` (`DocumentChanged`). Background work started for the old song checks the `DocumentId` when it finishes, drops its result and reports `Stale`.
- A setlist switch keeps its current timing: the next song is prepared ahead of time and the switch happens at the safe moment. It is not slowed down by this work.
- Closing the window goes through the same "ready to close" check as today. It can cancel the close.

## 6. Storage, undo and the edit journal

### 6.1 Where things are kept

| What | Where it is kept | Marks the song changed | Undo |
| --- | --- | --- | --- |
| Song data (tracks, clips, placements, notes, tempo, meter, tags, scenes, Key and chords, lyrics) | The song file | Yes | Edit journal, one entry per step |
| Live changes that are song edits today: a state recall, Learn or Forget controller, a mute group letter, Keep notes, showing or hiding the Meter or Key and chords row, "Tempo to…" written into the song or made while stopped, mixer moves, learned controller moves | The song file | Yes | Edit journal, as today (6.6) |
| Live values kept in the song but not undone today: Live transpose on or off, Intensity, Variation, track heights, the tempo row height, open folders, open automation lanes | The song file | Yes | Not undoable, as today |
| Live state that isn't saved: held mute and solo, performance effects, the live tempo ramp while playing, Half and Double tempo, the setlist tempo | Nowhere | No | Not undoable |
| Output-port master volume | Process memory only: initially Unknown, then the last Requested value per resolved endpoint and group | No | Not undoable; only an explicit adjustment sends, never opening, reconnecting, switching songs, closing or resetting |
| Settings values a person changes | The app's own settings (`AppSettings`) | No | Edit journal when reversible (6.4) |
| App records: window placement, recent lists, the last folder, autosave state | `AppSettings` | No | Not undoable |
| Selection and clip editor state | The app, in memory, for one song | No | Not undoable |
| A pane's look (scroll, zoom, size, which tab is in front) | The layout | No | Not undoable |
| Pane layouts | Layout files, one per layout name | No | View > Layouts only (6.5) |
| Play, stop, position, launch | Nowhere | No | Not undoable |

These three kinds of live control stay as they are. A live control is not made a song edit just because it moved into a pane or became a command. Two more rules from today stay: a state recall doesn't undo the live values, and holds survive a recall. Moving the track color preview makes no step; the color chosen makes one.

### 6.2 One edit journal

This is the approved policy for the new design.

- Edit > Undo and Edit > Redo (Ctrl+Z and Ctrl+Y) work on one list per window, in the order things were done. Song steps and reversible Settings changes are in the same list. Each entry has a label from the resource files, such as "Undo Move clip" or "Undo Theme".
- Song entries are not copied into the journal. Each one points at a step in the existing `UndoStack`, which keeps its named steps, its changes that find their target by ID, its memory ceiling and its hooks. Undoing a song entry calls `UndoStack::Undo`. When `UndoStack` forgets its oldest steps to stay under the ceiling, the journal drops the entries that pointed at them.
- A Settings entry holds the setting's name, its old value and its new value.
- A new entry of either kind clears everything on the redo side, including redo steps held by the underlying song stack, because there's one list. Journal entries use stable undo-step handles, not vector positions; trimming or clearing the song stack invalidates the corresponding handles.
- Undo and redo wait while a drag or other gesture is in progress, as today (`GestureActive`).
- Before an undo or redo, anything still waiting is finished first, as today: text still being typed is committed (`FlushGeneratorText`), a waiting mixer edit is recorded (`RecordMixerEdit`), and waiting controller moves are committed. Each becomes an entry, so it's the first thing undone.
- A drag, an automation write pass, a recording take, a paste and an import each make one entry, as today.
- A command that is canceled or fails takes back only what it started. It leaves no entry and doesn't touch any other entry.
- **User-directed clipboard change:** Cut publishes the copy first, then checks the captured document, version and target again before removing anything. A publication failure returns `Failed`, shows a localized message and leaves the song, selection and history unchanged. A stale target after publication returns `Stale` and removes nothing. Copy reports publication failures too. This replaces the earlier note and chord Cut behavior; it is not preserved baseline behavior.
- The publication-failure message that says nothing was cut applies only before publication succeeds. An exception after publication uses the generic failure message; it must not claim that a Cut did not happen.
- Windows clipboard publication requires both `SetContent` and `Flush` to succeed. `PublishAsync(DataPackage)` keeps the four Flush attempts, 50 ms apart, but stops if the clipboard sequence changes during a wait. Exhausted retries count as failure: Cut must not remove data that might disappear when the app closes. Nothing is cut between awaits. The clipboard itself may already hold a temporary copy when Flush fails; the app does not replace newer clipboard content to undo that failure.
- Notes, chords, pattern steps and the native text adapter share this checked publisher. Arrangement placements keep their existing in-app clipboard: all placement and clip-body copies are prepared before publication, and only then may Cut remove the captured placements. This does not invent a Windows clipboard format for placements. Pattern Copy still keeps its full internal step data, but only after its Windows text publication succeeds. Existing menu, context-menu and keyboard routes use the same operations.
- Undo and redo of a song entry keep placement IDs (section 4.2). The selection keeps every entry that still resolves.
- Undo and redo clear the Mixer's touch-display overrides without canceling physical mute or solo holds. Song replacement still releases those holds.

### 6.3 Unsaved changes

- Whether the song has unsaved changes is tracked apart from the journal. Song entries mark it, and so do the live values in 6.1 that are kept in the song. Settings entries never mark it, and undoing a Settings entry never clears it.
- Today any song edit, undo or redo marks the song as changed, and saving clears it. That rule stays.
- After writing a snapshot, Save checks the same document identity and finishes pending pane drafts again before updating saved state or deciding to close. Accepted drafts advance the current version, so that snapshot cannot mark them saved. A refusal keeps saved-state bookkeeping unchanged, completes the save and close requests with the reported result, and lets queued saves proceed without approving a close. It does not release physical holds.

### 6.4 Settings in the journal

- A Settings change goes in the journal when it's reversible: putting the old value back restores the old behavior completely. D records, for each Settings row in the ledger, whether it's journaled. Until D does, each row's journal status is "not yet decided".
- App records (window placement, recent lists, the last folder, autosave state) are never journaled.
- Journal policy belongs to the setting or canonical operation, not to the control that invokes it. A toolbar switch and a Settings control that change the same setting use the same apply path and undo policy. D can classify individual operations as reversible or non-journaled, but not give the same operation two policies solely because it appears in two places.
- Undoing a Settings entry goes through the same path as changing the value in Settings. So any MIDI connection that the setting controls is prepared or closed the same way.
- Undo expects the stored value to equal the entry's new value, then applies the old value. Redo expects the old value, then applies the new value. The shared setting path checks that precondition before applying. If another operation or window changed the expected value, return `Stale` (`SettingChanged`), change nothing, and remove that stale entry. Neither undo nor redo may overwrite an unexpected value.
- A song switch removes the old song's entries but keeps Settings entries.
- `settings.set` takes a catalog `Path` and typed `Value`; `settings.reset` takes either a setting `Path` or a `Tab`. Both use `ApplySequencerSetting` and notify the Settings store only on `Done`. They never use `Store::Set` to translate a refusal into an exception or create a second undo record. Tab reset skips the middle C default shared by all tools. It applies the other values in catalog order, with one entry per changed reversible setting; a refused step stops the reset, and earlier successful steps remain undoable. If earlier steps completed, the tab reset reports `Failed` rather than claiming that a stale request changed nothing; the log keeps the refused step's result.
- `settings.alwaysOnTop` and `app.alwaysOnTop` are aliases for one non-journaled window-state operation. `harmony.romanNumerals` changes `settings.showRomanNumerals` and records a Settings entry, not a song edit. Both toggles pass a Boolean value through `ApplySequencerSetting` and notify the canonical Settings row once on `Done`, just like `settings.set`. They do not require the captured song to remain open. The shared color-edit gate still prevents overlapping setting changes.

### 6.5 Text boxes and layouts

The dormant `layout.load` command takes `Name` as nonempty text without an embedded null; it names a `LayoutStore` entry, not an arbitrary path. `layout.reset` takes no arguments and applies the same default retained at startup. Both use `ApplyShellLayout`, which registers saved editor slots and requires its completed transition receipt. The View > Layouts menu reloads the named entries once when View opens and passes the captured host to the command. A missing or unreadable layout reports failure without applying a fallback. The host is checked before Apply; successful removal of that host by the chosen layout does not turn success into a stale result. Monitor-adjustment warnings are logged. These commands do not make a song edit or re-enable automatic saves after a failed startup read. Named-save controls and the separate layout-history menu actions are not connected in this slice.

- While a text box has focus, Ctrl+Z and Ctrl+Y belong to the text box and use its own undo. When the text is committed (Enter, or focus leaves), the change becomes one journal entry. This matches rule 3 in section 7.
- Pane layouts have their own history. Undo layout change and Redo layout change are under View > Layouts (B sets the final names), and use the docking library's layout history. Ctrl+Z never moves panes, and a layout change never goes in the edit journal.
- Reset window positions and sizes (`window.resetPlacements`) is a docking-library command, under View > Layouts after Reset to default layout and in the command palette. It forgets every window's place, in the layout and in every layout-history step, and brings every window back onto the primary monitor at its usual size. Panes stay where they are. It isn't a layout change or a journal entry, so there's nothing to undo. It has no default key. The shell's `windowPlacesReset` hook saves the main window's place again, so the next start doesn't bring back the old one. Named layouts and key overrides don't change.

### 6.6 Hooks that exist today

These keep working, and commands call them rather than copying what they do:

- `m_undo.SetBeforeEdit` commits waiting learned controller moves as one "Controller moves" step before any new step, undo or redo. Those moves are also committed on stop, or after one second at rest while stopped.
- `RecordMixerEdit` and `CommitMixerEdit` record a waiting mixer edit as its own step. `Commit` records it first, before the new step, and it's also committed before save, close, playback changes and song switches.

### 6.7 Files

- `AppSettings` stays the settings store for now. D owns the storage adapter; every caller, including a toolbar control, uses the setting's canonical apply path and journal policy. Anything that needs to be shared (like the acrylic appearance) is designed first as a shared setting, not copied into a pane.
- Saved layouts store pane kinds, places and sizes, not clip IDs or songs. They carry a format version. A layout from a newer version, or one that is damaged, is not used and not deleted: the app starts with the default layout and leaves the file as it is.
- With two windows open, the last to close writes the layout. Neither window may leave a partial file behind (write to a temporary file, then replace).
- Nothing reads or writes the MIDI Services configuration file. Anything that needs that configuration uses the Windows MIDI Services API.

`MakeStoredSequencerLayout` prepares the docking model for storage without changing the live layout. Each docked, floating or collapsed editor group gets one layout-only `pane.clipEditorSlot:<groupId>` marker. It retains the group, split weights, active fixed tab or editor slot, window placement, pin and filled state. References from collapsed groups and closed fixed panes are remapped to those slots; closed editor IDs and references to gone editors are removed. A loaded layout passes through the same conversion before pane registration, so a saved clip ID can never reopen a clip in another song. These markers are not document editor IDs. The shell still has to connect the conversion to `LayoutStore`, register its empty-slot views and replace them when editors open.

### 6.8 Songs saved by a newer version

A song file can say that a newer version of the app saved it. Today the app marks that song (`m_readOnly`, set when the file is opened) so it isn't saved over by mistake: the newer version may have saved things this version doesn't know about. This protects the file. It isn't a ban on editing, and the migration doesn't add one. Line numbers below are at the baseline.

What happens today, and stays the same:

- **Opening** shows the `OpenedNewerVersion` message: the person can play and change the song, but should save it under a new name. The saved-state chip shows `ChipReadOnly`.
- **Save** works like Save As (`MainWindowDocument.cpp:1030`): it opens the file picker with a suggested name. Today's code doesn't stop the person from choosing the original file in the picker, and the new design doesn't add that check. After a save succeeds, the song is no longer marked.
- **Saving by itself is off** for that song (`MainWindowDocument.cpp:1158`). The autosave timer isn't started for it either.
- **Closing** asks about unsaved changes instead of saving in place (`MainWindow.xaml.cpp:933`). Choosing Save opens the file picker (`MainWindow.xaml.cpp:986`). Canceling the picker cancels the close, as today.
- **A setlist song switch** asks instead of saving in place (`MainWindowSetlist.cpp:550`). Its save, cancel and timing behavior don't change.
- **Most edits go ahead.** For example, notes, pattern steps, clip automation lanes, generator settings, pasted notes, a Hooktheory paste, and editing or deleting rows in the Event list. Several of these show the `ReadOnlyEdit` message ("saving asks for a new name") and then make the edit with its undo step as usual. Others, such as moving clips in the arrangement, make the edit without the message.

A few gestures already behave differently. These stay exactly as they are:

| Where | What happens today |
| --- | --- |
| Life generator board, press (`MainWindowLife.cpp:155`) | Does nothing. Other Life controls, such as Start here (`:443`), still change the generator. |
| Generator velocity range drawing, press and drag (`MainWindowVelocity.cpp:174`) | Does nothing. The wheel on the drawing (`:297`) and the two velocity boxes still change it. |
| Key and range keyboards, press and drag (`MainWindowGeneratorKit.cpp:590`) | Does nothing. The wheel on the keyboards (`:723`) still changes it. |
| Euclid ring, press and drag (`MainWindowGenerator.cpp:1072`) and wheel (`:1207`) | Does nothing. |
| A MIDI Mixer control (`MainWindowMixer.cpp:508` to `512`) | Sends the new value out right away, so it's heard, then stops. Nothing is written to the song, and there is no undo step. |

Rules for the migration:

- E and F keep each of these as it is. They don't add a block where there isn't one, and they don't remove one that's there.
- These are limits on a gesture, not on the operation behind it. Where the same setting can still be changed another way today, the command for it stays available.
- The flag in the command context (section 4) is about saving. A command isn't turned off just because it's set. A command may refuse only where today's operation does nothing for such a song, and only after its owner checks that in the source and records it in the ledger.
- There's no message for a command refused because of this flag, because no command is refused that way today. If a checked case ever needs one, its owner adds the resource key with it.

## 7. Keyboard focus

Keys are decided in this order. The first rule that takes the key wins.

1. **Unmodified F7 and F8** step to the previous and next song in the setlist. They work everywhere, including text boxes and the Stage view. Ctrl, Shift, Alt or Windows makes a different shortcut, not a setlist step.
2. **While the Stage view has focus,** Space, Home, End, T, F11 and the numeric-keypad transport keys are kept, and only without Ctrl. Page Up, Page Down, L and R remain allowed for saved overrides, not as defaults. Keys that would edit the song or the arrangement do nothing. The legacy overlay applies the same filter whenever Stage is shown (`m_stageShown` in `MainWindow.xaml.cpp`), because it covers the whole window. In the new design Stage is a pane that can float, so this rule applies only while focus is inside it. When focus is in another pane or window, keys work there as usual, even with Stage open on another screen. Section 7.1 defines the accepted F11 and Esc behavior.
3. **The focused part decides next** (`FocusedPartTakesKey`). With Ctrl held, a text control takes the key, so Ctrl shortcuts such as Undo work elsewhere. The hosted Event list also keeps Ctrl+A for its list selection, Ctrl+F for Find and Ctrl+Enter for Jump. Its Enter, Delete and F2 stay with row editing, and its unmodified Space and navigation keys stay local. Without Ctrl, the other parts keep these rules:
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

The shared registry does not prioritize assigned keys over defaults. The consumer enforces rules 4 through 6 before dispatch instead of adding another key dispatcher. Assignment uses the existing `ShortcutsView` path: it calls `ConflictsFor`, tells the person which command loses the shortcut, and removes that exact whole shortcut from each overlapping command with `SetOverride`. An empty override means no shortcut. After loading, `SequencerShortcutStore` takes a snapshot of which commands had user overrides, then removes their exact shortcuts from overlapping defaults. Generated overrides can be saved later. Each removal is logged. Two user overrides that conflict stay unchanged, are logged, and remain visible through `FindConflicts`. Single-chord versus two-chord-prefix collisions also stay and are reported, both at assignment and load. This is an explicit exception to conflict-free effective keys; the registry's existing dispatch order still decides those unresolved conflicts.

The stock Sequencer and docking defaults have no cross-family conflict allow-list. A model test registers the real Sequencer command metadata before a source-pinned snapshot of all 12 keyed docking commands and checks `FindConflicts`. Keep the snapshot aligned with `app-components\windowing\src\view\DockCommands.cpp`. Shared-library follow-up, outside this migration: `ShortcutsPolicy.h:130-147` marks another command as overridden even when only a prefix collided and no shortcut was removed. B keeps that behavior; A's owner can review it separately.

The default changes below use standard Windows editing keys and numeric-keypad transport keys. Existing saved overrides are not rewritten; an override replaces both primary and alternate defaults. Home and End stay on start and end. Alt+F4 stays with Windows so it closes the active host rather than always exiting from a floating pane. There is no mapped Find command, so no Ctrl+F command is added. The phase-2 command palette remains unassigned. No nearest-free exception or library-default change is needed.

| Action | Old default | New default | Reason |
| --- | --- | --- | --- |
| Redo | Ctrl+Y | Ctrl+Y and Ctrl+Shift+Z | Support both common editing shortcuts. |
| Select all | Local Ctrl+A handlers only | Registered Ctrl+A, with the same local selection | Use the same command in the menu and shortcut registry. |
| Settings | None | Ctrl+Comma | Use the standard Settings shortcut. |
| Online help | None | F1 | Use the standard Help shortcut. |
| Stop | None | Num 0 | Keep transport actions together on the numeric keypad. |
| Record | R | Num * | Use the numeric-keypad Record shortcut. |
| Loop | L | Num / | Use the numeric-keypad Loop shortcut. |
| Previous bar | Page Up | Num - | Use the numeric-keypad backward shortcut. |
| Next bar | Page Down | Num + | Use the numeric-keypad forward shortcut. |

The legacy accelerator path changes with these defaults, but remains the only dispatcher until hosted routing replaces it. Stage allows the new transport keys and still allows R, L, Page Up and Page Down for saved overrides; allowing a key does not assign it. The basic focus rules, F7/F8, F11/Esc and held-key release are unchanged. Menus display all effective alternatives, and the key catalog, tooltips, help and feature ledger record the new defaults.

C's focus adapter (`FocusRouting.h`) puts this order into code that can be tested without the window. The dormant hosted path resolves the incoming `ShortcutKeyEvent.window` to its actual root. It reads the focused retained editor's context and pattern-step selection, not the legacy editor's state. F7/F8 call `StepSetlistInRoot` with that root. Other eligible keys go to the provider's existing registry dispatcher; its synchronous `KeyWindow()` supplies the same root when the command captures context. Missing hosts are logged and never replaced with the main root.

Preparation installs routing and loads effective shortcuts before retiring the legacy root and File-menu accelerator collections together. It snapshots those collections for rollback and sets `m_shellInputReady` only after all removals succeed. Until then, the hosted router leaves keys to controls and the legacy path remains available. Stage F11 and Event list Ctrl+E have mapped window commands and View-menu entries; saved overrides use the same registry. No startup caller activates this preparation yet.

Each host observes native text controls immediately when it has a root and again on Loaded, keeping clipboard-first Cut interception. Its narrow Escape handler is attached after the provider's handler. Docking modes, slide-out, popups and native text editors keep their priority. The remaining plain Escape cancels Learn before invoking Stage's Escape behavior. Fixed panes, retained editors, empty editor slots and Settings reserve that key through `usesEscape` while Learn is active; Stage always reserves it. Settings registrations keep their existing search predicate when the consumer adds its predicate before startup. Host cleanup removes input handlers on normal detach; terminal teardown drops the cleanup without new consumer XAML calls. All live key and lifetime cases below remain unverified. Section 10 tracks this.

Cases that must still pass after each step (the ledger rows `route:*`, `key:*` and `gesture:*` have the detail):

- Space toggles keyboard-selected pattern steps, otherwise plays and stops.
- Space launches a focused Stage view pad.
- Space still plays and stops while a mute or solo button has focus and Enter is held on it.
- Delete acts on the focused editor, the launcher, or the selection in the arrangement.
- F7 and F8 work while typing in a text box.
- Ctrl+E in the Settings search box wins over the Event list shortcut. This is a new rule: today Ctrl+E opens the Event list and Settings has no search box yet.
- While the Stage view has focus, keys that edit the song do nothing. With the Stage view open but focus in the main window, the same keys work there.
- Key-up, pointer release and loss of focus end any hold (held effects, held Enter, a pad held with Space, a momentary mute or solo). The floating Stage view adds three more: a hold started in it also ends when the Stage view is hidden, is moved or docked, or has its controls rebuilt. The transport's Performance effects pane ends its physical holds when it unloads or rebuilds; latch and other sources remain separate.

### 7.1 Stage keys and remembered presentation

The product owner accepted these rules for F's pane migration. They are requirements, not claims about the current overlay:

- F11 opens and focuses Stage when it is hidden, or focuses it when it is open elsewhere. When Stage already has focus, F11 toggles full screen on its own monitor.
- Esc leaves full screen first. A later Esc hides the pane. Higher-priority docking modes and Escape owners still take the key first.
- Opening or reopening Stage restores its last docked, floating or full-screen presentation, its monitor and its usable bounds. It does not force the default docked presentation. Hiding or tearing down the pane must not erase that state.
- If the saved monitor is unavailable, restore Stage to a safe, visible place on an available monitor. Use the existing placement and layout facilities where possible. Remembering Stage presentation is view state, not song data.

## 8. AutomationId names

These are what screen readers, UI tests and the measuring script use to find controls.

- **Existing IDs do not change,** including when a control moves into a pane or is wired to a command. In WinUI 3 the `x:Name` is the AutomationId by default (for example `PlayButton`, `StopButton`, `MixerToggle`, `PositionText`). Tests and the performance script depend on them.
- **New structural parts** use `<PaneName><Part><Role>` in Pascal case, for example `ArrangementTimelineRuler`, `MixerStripList`, `EventListTable`. A pane's root is `<PaneName>Pane`, such as `StagePane`.
- **New controls that run a command** use `<commandId>@<paneId>` as the AutomationId, for example `transport.playStop@pane.stage` or `file.save@menu.main`. Only new controls get these IDs, and only once the command ID is mapped (section 3.1), not while it's a candidate. Because the pane ID is part of it, the same command shown in two places in one window (the toolbar and the Stage view's top bar) gets two different IDs.
- **Repeated items** add the object ID after a colon: `track.mute@pane.mixer:<trackId>`. A clip editor tab is `pane.clipEditor:<clipId>`.
- **A View menu pane item** that has no command of its own uses `<paneId>@menu.main`, for example `pane.arrangement@menu.main`. One that has a command keeps the command form, for example `eventlist.eventList@menu.main`.
- Settings setters use `settings.set@settings:<tabId>:<canonicalSettingKey>`. Repeated style choices append their style ID; black-key choices append `pitch-<pitchClass>`, and Common appends `common`. Structural roots and groups keep Pascal-case IDs. None of these IDs depend on the host window, translated label or current list order.
- New independent clip editor presenters keep the incumbent `x:Name` values for their generated accessors. Their explicit AutomationIds use `<existingId>@pane.clipEditor:<clipId>`; new mapped command controls use the command form above. The legacy editor keeps its original IDs. A presenter's IDs stay the same when it moves between hosts.
- Every AutomationId is unique within its window, and so within its pane. A floating pane is its own window, and keeps the same IDs as when it's docked.
- Names a person hears (the `Name` property) come from resource files. They are not the AutomationId.
- Every new interactive control has an AutomationId and an accessible name. A control with no ID is a defect in review.

## 9. Who owns which MainWindow file

There are 122 `MainWindow*.cpp` partial files. Each has one owning session, listed in full in [partial-ownership.md](partial-ownership.md) (made from `ledger-map.psd1`). The coordinator accepted this split. To change an owner, change the map and run the generator again.

| Owner | Role | Files | Examples |
| --- | --- | ---: | --- |
| B | Shell and integration | 22 | `MainWindow.xaml(.cpp)`, `Dialogs`, `Plates`, `KeyRouting`, `ShellKeys`, `ShellClose`, `ShellCommands`, `ShellMenu`, `ShellSettings`, `ShellSettingsWindow`, `ShellDialogs`, `ShellPanes`, `ShellEditorClose`, `ShellShortcuts` |
| C | Application and commands | 40 | `Commands`, `Document`, `Recent`, `AutoSave`, `Import`, `Playback`, `Arrange`, `Track`, `Automation`, `Harmony`, `Chord*`, `LiveChords`, `Remote`, `Performance` |
| D | Settings and shortcuts | 6 | `Style`, `NoteNames`, `Studio`, `Clock`, `Ports`, `TransposeSource` |
| E | Clip editors | 39 | `ClipEditorTabs`, `RollView`, `NoteEdits`, `Pattern*`, `Strum*`, `Block*`, `Arpeggiator*`, `Generator*`, `Life`, `Lyrics` |
| F | Mixer, Event list and Stage view | 15 | `Mixer*`, `EventList`, `Stage`, `StagePane`, `Setlist`, `Intensity`, `MuteGroups`, `PerformanceStates`, `Effects`, `SceneThen`, `LiveControls` |

How ownership works:

- B is the only owner of how the window is put together from panes, of the project files and of the resource files. Others send B their additions.
- C first takes the application state and the header out of `MainWindow.xaml.h`. C owns that work until it's done, then hands the shell to B.
- C's corrected source handoff at `8150b457eb0e9a847c1b2dc663f9d23d4a39c350` is integrated. B now owns composition changes in `MainWindow.xaml.h`; C sends B the declarations its application bindings need. This accepts the source handoff, not runtime parity.
- C owns the one song-switch service. F owns how the setlist is shown and stepped through, and calls C's service to switch (section 5).
- Accepted assignments for files that span more than one area: `SceneThen` and `LiveControls` go to F, `Lyrics` to E, and `LiveChords` to C.
- C owns the song model, including the placement ID in section 4.2 and the edit journal in section 6.
- D, E and F add focused modules in new files and ask B to register them. A big existing file gets only a call site, not a rewrite.
- A partial that two sessions need is owned by one, and the other asks in writing.

### 9.1 Exceptions granted in step 1

The coordinator granted these so C can make placement IDs (section 4.2) and the song-switch service (section 5) work in step 1. Each one lets C change a few lines in a file that E or F owns. None of them changes who owns the file. E and F still own these files, and take them over with C's lines in place. When E or F starts work on one of them, it reads the lines below first.

| File | Owner | What C may change | Line numbers at the baseline |
| --- | --- | --- | --- |
| `MainWindowNoteClipboard.cpp` | E | Pasting notes as a new clip: give the new placement an ID before the tracks change is recorded, then record the change. | About 528 to 547 |
| `MainWindowNoteEdits.cpp` | E | Making a new clip from notes: the same as above. | About 535 to 550 |
| `MainWindowNoteTools.cpp` | E | Moving notes to a new track: clear the ID on the copied placement, give it a new one, then record the tracks change. | About 850 to 877 |
| `MainWindowSetlist.cpp` | F | Switching to a setlist song: replace the direct `OpenSequence` call with one call into C's song-switch service. Timing and order don't change. The save question, the check for playback and what happens after the switch stay where they are. | About 488 |

The coordinator also accepted the following bounded corrections in C's final step-1 handoff. These are exact ranges at `8150b457eb0e9a847c1b2dc663f9d23d4a39c350`, not at the baseline. E keeps permanent ownership; these exceptions grant no further editing scope.

| File | Exact lines | Accepted correction |
| --- | --- | --- |
| `MainWindowArpeggiator.cpp` | 112, 156-159 | Capture selection and editor context before the track snapshot; open the resulting clip only after Commit succeeds. |
| `MainWindowPattern.cpp` | 680-684, 999-1003, 1052, 1092-1095 | Stop after a refused edit; capture context before making notes and open the result only after Commit succeeds. |
| `MainWindowNoteClipboard.cpp` | 490-494, 533, 554-557 | Stop after a refused paste; capture context before creating a clip and update the inspector and editor only after Commit succeeds. |
| `MainWindowNoteEdits.cpp` | 535, 554-560 | Capture context before the track snapshot; restore the note selection and inspector when Commit refuses the move. |
| `MainWindowNoteTools.cpp` | 863, 882-885, 935-939 | Capture context before moving notes; stop after a refused move or pitch-bend edit. |

These corrections preserve the existing track-change builders and successful operation order, including clearing the selection before Commit where the old path did so.

For the command-binding follow-up, the coordinator also approved changes only inside `WriteSequenceForSwitchAsync(std::wstring path)` in `MainWindowSetlist.cpp`. This connects C's pending-save completion and drain helper. A queued plain Save completes as Done only when the matching document was saved without further edits. Still-dirty saves and pending Save As requests drain without switching. Failure, exception and close paths complete or hand off pending requests. No other setlist function, UI, preload, MIDI or switching-policy changes are included. F remains the owner.

For the menu-command adapters, C may also change `CopySelectedNotesAsync`, `PasteNotesAsync`, `PasteNotesIntoRoll` and `PasteNotesAsNewClip` in `MainWindowNoteClipboard.cpp`, reusing the clipboard-read helper; `CopyPatternLaneSteps` and `PastePatternLaneSteps` in `MainWindowPatternDynamics.cpp`; and the result-returning lyrics export behind `OnExportLyricsClick` in `MainWindowLyrics.cpp`. These exceptions cover captured context and command results only. They do not authorize pane migration, algorithm changes or identity redesign. E keeps permanent ownership.

The coordinator extended that exception to `MainWindowEditor.cpp::ApplyRollEdit` and `MainWindowPattern.cpp::ApplyPatternEdit/EditPattern`, returning `CommandResult` with optional captured document and clip targets. Existing callers keep working. `ApplyRollEdit` may add the missing `ShowRefusedEdit` check as a coupled correction. C owns edits to exactly those three `MainWindow.xaml.h` declarations for its coherent dependency patch; B owns the remaining integration declarations.

C's three-helper checkpoint `83ec90468b4a19a71e325dab0e4ed0835426a91e` is integrated. It checks captured document, version, clip, track and placement before committing, returns the actual commit result, and refreshes the editor only if it still shows that target. The larger menu adapters remain separate.

C's later menu source checkpoint `45d51013a05fcdc3432172f5473dcde66cf41533` is integrated with B's 12 new declarations, 19 replacement declarations, copied-clip revision field, project entries and 44 resource entries. The permanent owners and bounded exceptions above are unchanged. There are 43 mapped commands; native-text and other shell-only commands stay disabled until B supplies their callbacks. This source integration does not activate the new menu or docking shell.

Rules for these exceptions:

- Nothing else in those files changes under these exceptions. Any other edit to a file C doesn't own still needs the owner's OK in writing, through the coordinator.
- C's commits that use an exception name it.
- Section 4.2 holds in full while these edits are in progress. An edit with a missing or repeated placement ID is refused. A mode that only logs the problem and lets the edit through isn't allowed, not even for a while.

### 9.2 Command-binding integration

C's binding source handoff is `f78c28cc208c98431c332749397ee3136ff43632`. B owns one `CommandRegistry` in `MainWindow` and gives it to `AppCommandBindings` after the existing root loads. The same registry is reserved for the docking manager; the binding does not own another one. The registry outlives the binding and queued save completions. Shutdown closes the binding immediately after marking the window as closing, before tearing down the document or registry.

The twelve mapped document, history and transport commands now register their real handlers. Existing menus, buttons, window shortcuts for Undo, Redo, Play/Stop and Record, and discrete remote Play, Stop and Record use those operations. Async commands report their result when the operation finishes, not when it starts. Existing document history remains the only owner of song undo. Unmapped handlers, continuous controls and held controls stay on their existing paths.

B's current context adapter reads the existing main window's focus and supplies its logical pane ID. It clears editor context when focus is outside the clip editor. Floating-root selection belongs to the later shell composition. The nine existing shortcut defaults are registered as metadata, but the registry's global key handling is not active in this integration. The existing accelerator path remains the only shortcut dispatcher, so it cannot invoke a command twice. No runtime parity is claimed.

The context adapter also accepts an explicit `XamlRoot` for a host or a menu's pre-focus capture. It resolves focus only within that root; the current main-window Stage overlay does not turn a floating host's context into Stage. The no-argument entry still reads the main root. Host routing and pre-menu capture must select the originating root when they are connected.

`MainWindowShellKeys.cpp` holds the existing shortcut operations so host routing can call the same code. The accelerator handler still applies the existing focus and Stage filters before calling it. This extraction adds no shortcut or dispatcher.

Both the scrolling and pinned lane canvases report `FocusedPart::Timeline` through the originating-root focus adapter. A pinned row is not a generic control when the menu captures a chord or arrangement selection. This does not change which native keys either canvas owns.

C and B agreed on the next menu boundary; it is not connected yet. The shell captures context before menu focus replaces editor or text focus, then invokes the command with that explicit context. A native text target has a distinct nonzero ID and a shared lease. The shell keeps the weak control reference, selection and content checks while that lease is live; opening another menu does not replace the record. Command arguments contain no control or HWND. Missing native capabilities return `NotAvailable`, and changed or unloaded captured targets return `Stale`; neither falls back to a song edit. Shell callbacks also own UI-only actions. Close completion follows the actual save, discard, cancel or failure result, not merely the start of the close request.

`NativeTextCommands` is B's shell-side record keeper, not another command registry. It captures the actual focused TextBox in the supplied root. It does not choose a NumberBox or ComboBox's hidden text child when that child was not focused. Weak-control event subscriptions invalidate the capture on text changes, selection changes, rebinding or unload, even if the original text or selection is later restored. A later menu gets a separate immutable lease and record. The control must still be loaded, visible and in its original root when a command runs. Undo, Redo, Paste and Select all call the control's native methods; menu Delete replaces only the selected text and is disabled without a selection. Read-only boxes permit Copy and Select all, not writes or history changes.

Copy and Cut use `PublishAsync` and `FinishClipboardCommand`, not the control's unchecked clipboard methods. Only successful publication followed by revalidation can replace the selected text for Cut. Completion comes after that result. The main root observes TextBox `CopyingToClipboard` and `CuttingToClipboard`, including controls discovered in popup trees through `FocusManager.GotFocus`. Those native keyboard and context-menu events are handled and routed through the same publisher, with a new capture of the event's actual TextBox. Failures use the existing localized status message surface even when no command completion was supplied. No synthetic keys or song fallback are used. Shutdown invalidates pending operations and revokes observers; floating hosts still need their `ObserveRoot` and `ReleaseRoot` connections when composed. The shell command callbacks are registered; the new menu UI remains unconnected. Runtime checks remain pending: native keyboard/context-menu coverage, two overlapping leases, target teardown, change-and-restore, rebinding, read-only controls, native Undo after Cut/Delete, and clipboard changes during publication.

`RequestWindowClose` retains command completions while the existing close flow saves or asks the person. A canceled or stale dialog and a native-close failure complete those requests without closing. The actual Closed path completes success before shutting down the command bindings. Repeated close requests share one dialog. C's save path calls `CompleteWindowCloseRequest` for a failed or canceled close-driven save, including queued saves and a retry after further edits. The Close command now uses this shell callback.

`ShellInformationCommands` supplies the shell's Help and About actions without owning a window. Help opens the Sequencer guide at `https://microsoft.github.io/MIDI/tools/midisequencer/` and completes when the system's browser-launch request finishes. A refused launch is a failure, not success. About is application information, not Sequence Info, and completes after its localized dialog closes. There is one About dialog per shell; repeat requests return `NotAvailable`. The shell must call `DismissForRoot` before releasing a host root and `Close` before its own teardown. These paths cancel the pending dialog command and release its UI. Async work retains only the shared action state, not the shell object. `InitializeShellCommands` connects Close, native text operations, Help, About, Remote Control, Sequence Info and Clock through `ApplicationCommandShell`. It resolves only the captured host, checks it again after a dialog or information command reports Done, and closes the information helper during shutdown. Close completes through `RequestWindowClose`, not an immediate success. Explicit person cancellation stays quiet but is logged. A result marked `MessageShown` keeps its existing notification; other failures and stale results remain visible. No browser or dialog was launched for verification.

### 9.3 Appearance attachment

Studio setup also uses the captured-host shell callback. Clock and Studio setup check their host after display, not the current song, because they change PC settings.

The coordinator assigned D the app-specific appearance adapter and a narrow exception for `midi-app-shared\WindowChrome.h/.cpp`: add appearance-only initialization, report essential initialization failures, revoke appearance subscriptions and make queued inset work safe during teardown or reuse. Other tools keep their existing initialization behavior. B owns the optional `DockOptions::attachHostAppearance` hook in the shared windowing library, along with shell startup, XAML, headers, palette and plate integration, resources and project registration.

The attachment receives each host's identity, main flag, Window, root, title bar and background layer before the host is shown. It owns background rendering and native backdrop lifetime. Cleanup runs once before close or disconnect, including failed construction. Partial work before the attachment returns is D's responsibility to undo. Failure does not silently select the library backdrop.

AppSettings and the existing application apply path remain authoritative for overlapping appearance options. Keep the original root resources and fill, tint and material layers, Mica Base, tint and fallback colors, custom colors and high-contrast behavior. Keep the existing main controller for its original lifetime; floating hosts get their own attachments. Generic backdrop commands and backdrop resets cannot change those settings or controllers. Library-only docking appearance controls remain available. No appearance runtime checks have been run.

The appearance flyout applies settings through `RefreshStyle()`, which also notifies floating attachments. Future Settings commands must use that same apply path. Actual-theme changes refresh the main material without rerunning style-key replacement. Host attachment failure must leave the previous layout, pane content and layout history usable. Accepted main close uses one shutdown path even when posting the native close message fails; manager teardown closes owned floats but not the borrowed main window.

D's accepted Appearance settings source checkpoint `69c39458a39b17d3d7c1436e18c0b2125485e108` is integrated. Its catalog and `AppearanceSettingsAdapter` cover the five reversible Appearance rows, keep AppSettings authoritative and implement `SettingsJournalTarget`. The app and fake-test project registrations are present; the production AppSettings bridge is not linked into the fake-test DLL. B owns the shared `m_appearanceSettings`, declared after `m_document` so its journal outlives the adapter. B's consumer composition routes C's Undo and Redo through `ShellSettingsJournal` when prepared, falling back to `m_appearanceSettings.get()` while the shell is off. Both retain the color-gesture gate before entering the journal. `InitializeShellSettings` now creates the adapter and binds the catalog before command setup. The existing gear flyout still writes before calling `onChanged`; replacing that producer remains required before the Settings feature-preservation gate can pass. Continuous color changes must produce one journal entry per completed gesture, not one per preview event.

The windowing appearance uses one Settings journal key, `windowing.appearance`, with `AppearanceToJson` before/after values and the provider's localized step name. The non-recording applier snapshots the current manager appearance before applying; `recordUndo` only signals that this snapshot can be recorded. Its undo/redo closures are discarded, never stored or called. Replay parses both snapshots, returns Gone for a missing, closing or detached manager, Failed for bad JSON and Changed for a different current value. Other keys go to the existing appearance adapter. Callbacks retain the window but only borrow the manager, check its weak ownership identity without locking it and never run a nested message loop. AppSettings keeps the JSON under Sequencer's existing preference key using bounded, checked string reads and writes; load errors are logged, and a failed apply or write attempts to restore the prior live appearance before reporting failure. The composite and ordinary Settings adapter remain alive until after manager destruction. This is consumer-only composition; no public SDK or provider API changes.

The checked refresh from D's `5ea1826045a7c53a3f4de52ad7e8d90e27259d53` is integrated with B's three private declarations. The adapter callback must call `RefreshStyleChecked` and throw if its weak window is unavailable. The legacy `ApplyStyle` and `RefreshStyle` retain their catch-and-log boundaries, including rebuilding views after a logged apply failure. The checked path exposes direct theme-resolution, resource-replacement and theme-pulse errors. Native chrome, palette, strip, dialog, view-rebuild and floating-host helpers still catch their own errors; this is not a transaction covering all rendering.

D's token-scoped color editing from `fa23a625ba5da3a51c0626038ccff904bb19e194` shares the transient gate returned by `AppSettings::AppearanceEdits()` across every window. Begin writes nothing, Preview applies without history, Commit records one original-to-final edit without reapplying, and Cancel restores only a still-owned value. Tokens cannot affect a newer gesture or another adapter. Shared activity is included in `CaptureApplicationCommandContext`; Undo and Redo check it before flushing pending edits or entering the journal. B still owns pre-write flyout delegation, real gesture boundaries, command-state updates in every window after each operation or failure, and canceling before close while the window and journal remain usable. The custom Settings color controls are not yet connected to these gesture operations.

D's settings catalog extends the adapter to every gear setting and Always on top. `SequencerSettingsCatalog` describes the Settings pages and binds their rows to the same adapter; it does not store a second copy of preferences. Auto-save, the shared middle C default and Always on top make no journal entry. The shared middle C default cannot be reset. SettingsModel is linked into the app and fake-test DLL, and the localized catalog strings are registered. B binds the store through a weak provider; each synchronous get or set receives an aliasing shared pointer that keeps both the MainWindow journal owner and the adapter alive through reentrant refresh. Nothing holds that lease between calls. B's refresh map updates the existing views and notifies the Settings store; only the checked style refresh propagates all of its direct errors. The existing title-bar toggle uses the adapter and restores its checked state on refusal. C's `settings.set`, `settings.reset`, Always on top and Roman numerals consumers are connected. The Settings window, custom gear controls, floating-host pin synchronization and runtime verification remain pending.

### 9.4 Menu producer and next pane registrations

`CreateShellMenu` builds the six native menus from mapped command IDs. Names, enablement and shortcut labels come from the command bindings and registry. Menu activation retains the originating root, pane, selection and native text lease before focus moves; switching between menus keeps that capture. Each command control uses `<commandId>@menu.main`. This producer is compiled but not attached yet. The existing menu remains available until the docking shell and the remaining pane commands are ready. Keyboard, pointer, accessibility and overlapping-dialog behavior have not been checked at runtime.

The Event list, Mixer and Stage adapters and their private declarations are integrated as source. They do not activate the panes. B owns open, hide, float and host lookup; F owns retained content and held-input cleanup. Pending edits must finish before close or song-switch decisions. A Stage host being hidden, moved or removed must first leave full screen. Ordinary geometry snapshots instead keep its remembered normal placement while `StagePresentationOwnsBounds()` is true; merely saving a layout must not exit full screen. Shared transition hooks and the combined Release consumer build are now integrated; shell composition and runtime checks remain pending.

The menu hierarchy places Settings under Edit, Remote control under Sequence, and the transport actions under Sequence > Transport. Unavailable future features are not added as inactive entries. Always on top has one Boolean Settings row under Appearance > Window and uses the existing non-journaled adapter path.

### 9.5 Common modal services and final close

`MainWindowShellDialogs` owns the explicit-root text and native file services. `ShowTextPromptInRoot` retains the originating root and document, preserves Enter, Escape and trimming, and checks both before accepting text. `ShowFileDialogInRoot` uses the HWND belonging to that root, checks its lease after the native modal loop, and returns a command result plus an output path. Unknown or retired roots never fall back to the main window. Person cancellation is quiet; failures are logged and shown once. Legacy signatures delegate to these services with their existing main-window origin. The network-folder timeout is preserved. Floating callers must use the explicit-root methods and retain their own object or setlist guards.

The starting folder is optional. If resolving or selecting it fails after the availability check, the helper logs that failure and still shows the picker. Required dialog setup and result operations still fail on error. This preserves the old folder behavior without choosing a different owner window.

Close checks pending Event list and Mixer drafts before deciding whether the song is dirty, after a Save/Discard answer, and again at the actual close boundary. A completed background write does not bypass that last check. If finishing a draft makes the song dirty, normal close revisits saving; explicit Discard remains a separate choice. Stage normal presentation is restored before teardown, and physical Mixer holds are released only after close is accepted. These consumers and the common modal services have compile-only evidence; interactive checks remain pending.

C's source checkpoint `4883e17c379de4664291f62c00cdc391abebebdd` rechecks pending drafts after a background save returns and before recording saved state. Refusal leaves that bookkeeping unchanged and does not approve closing. The final shell close check remains independent of this save check. Undo and Redo pass `false` to Mixer cleanup so they reset touch displays without releasing physical holds. Boolean settings aliases use the catalog conversion/apply path, and the five native edit commands carry the registry's standard-command metadata. These sources are covered by the combined Release x64 and ARM64 app and test-DLL build. The shared-lease fake fixture remains unchanged. No executable ran.

Setlist writes use the same post-write draft boundary. A refusal is reported and completes pending Save and Close requests with that result, without recording a new path or saved state. The song switch stays blocked. Successful writes keep the existing retry limit and pending-save handling.

### 9.6 Reopening closed floating panes

The shared layout model retains a closed floating pane's monitor-aware normal placement, window name and pin. Reopening beside a still-open neighbor does not move that host. When the old host is gone, reopening creates a floating host from the retained values and lets other closed panes from that host join it. Optional `closed` entries in the existing layout format persist these hints; old layouts without them keep their existing fallback. The host still fits restored placement to the monitors currently available. This is layout state, not song state or a second app-specific placement file.

This prerequisite is isolated in `f35354e92fccb8c97f6a3a93ba87d4803e953b48`. The model, docking view and test DLL built for Release and Debug on x64 and ARM64. Six focused cases are compiled but unexecuted. Shell composition must still supply normal Stage bounds while full-screen presentation owns the native rectangle.

### 9.7 Shortcut and captured-dialog source intake

D's shortcut catalog, store, fixed-command policy and captured Studio/transpose dialog roundtrip are applied as source. `SequencerShortcuts` and its test fixture are registered without a precompiled header. The store uses CommandKit's shared file loader; a failed existence query is an unreadable-file failure, not a missing file. The temporary app-side status query and `Unchecked` state are removed. The 29 app resource entries come from the final source's resource manifest.

The Keyboard shortcuts page stays inactive until its `ShortcutsHost` supplies both policy callbacks and hosted keyboard routing uses the registry's effective shortcuts. F7/F8 remain reserved, and documented pane keys cannot be removed through conflict replacement. The captured Studio/transpose overload keeps the originating root and completion; the legacy Boolean wrapper remains for existing callers. CommandKit, ShortcutsView, their test DLLs, and the combined app and Sequencer test DLL have Release x64 and ARM64 compile/link evidence. Live keyboard checks and dialog checks remain pending.

F's `ae5f0f0ac9402b1c08e5ff214a173092670166f2` supplies the captured-origin setlist and state dialogs. A hosted F7/F8 command must call `StepSetlistInRoot` with the actual originating root. The pending switch keeps the same document, setlist, entry and request through playback waits, save prompts, file picking and reads. State Save and Rename keep their own control origin. B's integration also passes the explicit document scope to the live-tempo dialog check.

### 9.8 Pane helpers and host ownership

`MainWindowShellPanes` implements open, hide, float, open-state and host queries against the shared manager. The manager is not created or started yet, so the existing UI remains active. A host is registered through the public appearance callback and held weakly; host lookup does not substitute the main window. Appearance cleanup releases the host's command and native-text leases before teardown. Pane failures use the shared result reporter, which keeps person cancellation quiet and respects a message already shown.

Full-screen Stage needs a host containing no other panes, including collapsed panes. `FloatPaneSeparately` makes this a single candidate-layout change. It preserves the floating placement and pin, leaves peers in their original host, and keeps an already separate host unchanged. Three focused model cases compile into the rebuilt test DLL; execution is still paused.

The combined app, SettingsModel and Sequencer test DLL built in Release for x64 and ARM64 with warnings treated as errors. Source hashes, compiler flags, output hashes and executable architectures were checked. This proves compilation and linking, not startup, focus, layout transitions or feature parity.

### 9.9 Shared transition hooks

`a236e7ed93ecb28767be175615bce6e061ec4320` adds the shared transition and normal-placement hooks. DockingModel, DockingView and DockingTests built in Release and Debug for x64 and ARM64 on the combined integration tree, including the pending shortcut-policy tests. The hooks are not yet connected to Sequencer startup.

The shell must finish affected drafts before accepting a transition. A refusal keeps its exact command result. Same-host rebuilds are not Stage host changes; host removal, movement to another host and an existing host's changed placement require the appropriate Stage preparation. Work that changes layout after a finish must be queued, not run from inside a hook.

For layout load and reset, an empty `ApplyLayout` warning list does not mean success. The command adapter must record its own Apply operation and require the synchronous `transitionFinished(Completed)` result plus a normal return from `ApplyLayout`. A veto has no finish; rollback, incomplete work and exceptions fail. An exception after a Completed callback also wins over success. Unarmed Apply calls, such as the empty-window button, still use the same draft checks and explain refusals.

### 9.10 Retained editor close and Keyboard shortcuts producers

`RequestCloseClipEditorPane` delegates to the installed shell callback with the actual content. Without that callback it reports an unavailable host; it never closes the legacy editor instead. The activation callback must match the installed editor instance, finish its drafts and recheck the target before closing its pane. That callback is not installed yet.

The Keyboard shortcuts producer retains each shared view while its root can still receive callbacks. The registry outlives the views and store. The producer supplies the fixed-command policy, explanatory notes, file-error reporting and Run actions captured from the page's actual root. The Settings catalog includes its tab, but neither the view factory nor shortcut-store initialization is connected to startup. Loading overrides must wait for hosted Effective routing and retirement of the matching fixed-key paths.

These producers and the captured-host changes below compiled and linked in Release for x64 and ARM64 with `/W4 /WX` and no diagnostics. Source hashes, compiler records, output hashes and executable architectures were checked. No executable ran.

### 9.11 Captured modal host lifetime

The live-transpose menu captures `LiveTransposeMenuButton`'s root and command context before opening. Set transpose source uses that captured overload, keeps PC-scoped settings and reports its completion. A missing or retired host does not fall back to the main window.

The setlist dirty-save prompt and the common text prompt dismiss their dialog through a weak reference when the captured host unloads. Each subscription is revoked after `ShowAsync` returns, or by scope cleanup on failure. Existing host, document and version checks still decide whether an answer can apply. Save, Discard and Cancel keep their previous meanings. A refused setlist switch returns through its existing scope guard, releasing the pending switch. These are source-lifetime corrections; closing a host with a dialog open has not been tested at runtime.

The shared native single-file picker also closes when its captured root content unloads, even if the HWND remains. Its subscription ends after the modal call or by scope cleanup on failure. Host retirement returns a stale result with no selected path, and the target is checked again before publishing the result. User cancellation and application closing keep their existing results. The combined Release x64 and ARM64 app builds cover this change; live dismissal has not been tested.

Setlist management captures the requesting host, song and list before checking files or showing its dialog. Open, Recent, Save As and multiple-file selection keep that origin through modal calls and asynchronous reads. The management dialog and multiple-file picker close on host unload. Writing an already named list does not need a live dialog or open another picker, so accepted edits can still be saved after that host closes. Pending song-switch, dirty-save and post-write refusal behavior is unchanged. Hosted F7/F8 routing remains a separate shell task.

Go to position uses the button's actual root and captured command context. A missing root refuses the request rather than choosing another host. The shell dispatches the root-aware overload and waits for the dialog's real result. The legacy Ctrl+G route remains until hosted effective-key routing replaces it; dialog placement and hosted keys are not yet checked at runtime.

### 9.12 Retained clip editor content

The retained editor producer uses one `ClipEditorController` per content instance, with the existing MainWindow as its document and service owner. It does not create another MainWindow or playback engine. New roots keep all 95 incumbent editor x:Names and add pane-scoped AutomationIds. The Mixer and its splitter are separate from this editor content. Commands capture the physical editor with its document, placement and selection; retired or replaced content cannot redirect queued work to a reopened tab.

Song transitions, Undo, Redo and autosave finish retained drafts through the existing result paths. The shared gesture check includes retained panes. Snap, endpoint, Freeze, generator and Event list refreshes reach the matching open content without changing engine or mutation semantics. The close bridge and pane factories remain inactive until shell composition installs them. Simultaneous roots, rehosting, close/reopen, flyout resources and remapped keys still need runtime checks.

The combined app and test DLL built in Release for x64 and ARM64 with `/W4 /WX` and no diagnostics. Offline checks matched 213 editor elements, 95 names, 73 localization IDs and 49 event bindings. Both app resource indexes contain the same compiled editor template as their compiler outputs and the localized draft-refusal text. No application or test binary ran.

### 9.13 Settings page and window producers

The custom Style, Note names and Default output pages use the same scoped adapter provider as the Settings store. The provider keeps the adapter, journal and window alive through each operation. Style previews use the existing renderer, and output choices use the existing directory snapshot without creating another watcher or MIDI session. The three roots and 19 app-authored interactive controls have stable IDs and localized names.

The prepared Settings window factory registers the shared physical panes and supplies the custom pages and Keyboard shortcuts. Store notifications refresh its rows, and discovery refreshes the Default output page. Settings title-bar Undo and Redo use the shared journal, not the search box's text history. Menu, toolbar and Settings history controls refresh after an edit. Keyboard shortcuts refreshes through the shared view's command and override listeners, not by rebuilding its focused controls on song or color edits. Queued work checks the retained Settings window identity before running.

The existing song, manual-save and close preflight now finishes a Settings color edit before other pending edits. A refusal stops the operation through its existing result path. The window stays alive through refresh callbacks, and closing during the color commit stops the remaining preflight. Undo and Redo still refuse while a color gesture is active. Docking host transitions and shutdown ordering remain to be connected.

Release x64 and ARM64 compile/link checks passed for the app, the test DLL and the rebuilt SettingsView library, with no compiler diagnostics and `/W4 /WX` records checked. Both app PRIs contain the exact 126 checked Settings and Keyboard shortcuts strings, including all custom-control names and the four new Default output strings. Their retained-editor XBF remains byte-identical to the preceding checkpoint. These are build and offline resource checks, not executed tests.

The factory has no startup call yet. Activation must finish color edits before owner or host changes, preserve refusals, shut down custom pages while refresh callbacks still work, then release docking content before the Settings window and adapter dependencies. Standard shared Settings and Keyboard shortcuts control metadata is imported unchanged. Shared picker value identity, touch-only number-box spin buttons, and runtime checks of recycled tree containers and UI Automation peers remain separate activation gates. No UI, gesture, teardown or accessibility behavior has been checked at runtime.

### 9.14 Retained-editor correction intake

The correction producer retires a presenter's old target after reconciliation, saves the surviving tab's view, and reports the old child and original tab opening to the shell. A NumberBox finishes through its own formatter instead of refusing every focused inner TextBox. Generator Learn and Forget retain the originating presenter. Clip-wide Follow key, Song key and note-tool harmony use the earliest placement across tracks, not the editor's selected occurrence.

Direct tab Open and Close run the same physical reconciliation pass as document changes. They check the captured tab again after the synchronous callback, so an outer call does not redraw a superseding tab. Reset retires all presenters without this callback; song replacement must remove those physical roots and registrations separately.

The shell must install the reconciliation callback before creating an editor. It matches the actual child and the document, clip and tab-opening instance. Construct and install the replacement synchronously in the same container, before any synchronous navigation. Recheck both the slot identity and the captured replacement target after construction. Never retry with another target. If creation throws, including `RO_E_CLOSED`, catch and report it inside the callback, remove only the still-matching slot, and do not continue navigation as though creation succeeded. Do not call `CloseEditor` as cleanup: that would close the previously active legacy clip and cancel the outer Open. Retired children are not asked to finish again.

The navigation guard covers only Open, Close and Activate reentry. The callback must not edit the document, run Undo or Redo, or replace the song. If allocation of the temporary replacement guard fails, the producer logs the failure and still calls the shell. The factory must therefore register the exact replacement as a live presenter and install its root before any navigation. Do not defer that registration, leave a replacement unregistered after the callback, or put new live content under a docking registration that pending retirement can remove.

The combined corrections and shared metadata compiled and linked in Release for x64 and ARM64: SettingsView, ShortcutsView, the app and the test DLL all passed with no diagnostics. Actual `/W4 /WX` compiler records are preserved separately from final-link logs; those records can include reused objects. Both app PRIs match the 126 checked Settings and Keyboard shortcuts strings and the unchanged editor XBF. No application or test binary ran.

The correction intake is not an activation checkpoint. The physical retirement/replacement callback and safe removal of dynamic docking registrations are still pending. The accepted direct-Open sequencing correction is imported unchanged: legacy IDs stay with their widgets during reconciliation, and only a published target advances the navigation generation. The app rebuilt and linked for Release x64 and ARM64 with the captured setlist management and native picker corrections. Both test-DLL build targets passed using their unchanged binaries; their earlier compilation evidence remains separate from the new app compiler records. No executable ran. The shell's actual callback ordering and runtime lifetime checks remain open. Song cleanup must tolerate roots already retired by direct Close before the new document is installed.

### 9.15 Dynamic pane retirement intake

The shared windowing retirement provider is imported unchanged at `97243e887e1ef9f07a7838456184d361cad2b010`. `Registration` returns the pane's registration and opening; the opening is zero until its first placement. Keep that handle with the manager, actual child and editor tab opening. Do not look up a new handle by ID when retrying old work.

Call `RetirePane` only after the editor has retired its input. A matching call withdraws the pane immediately. While the result is `Busy`, detach only the exact dead child from its retained container; leave live neighbors alone. A withdrawn, already-placed container may still move or be shown, but its factory cannot recreate the child. Late-opening withdrawals withhold even cached content. Transition and close checks skip only the withdrawn entry, not its neighbors.

Retry `Busy` only from its one-shot `ready` callback, which may return `Busy` again. Report `Refused` or `Failed`; do not loop. `Stale` must not affect a newer registration. `Retired` and `Incomplete` both remove the old registration, content, layout entries and history references. Save the layout after either result: retirement calls neither `layoutChanged` nor an announcement. Re-register only after removal, with fresh content. Synchronous re-registration from the post-removal `PanesRegistered` notification is safe.

Every active reorder or tear-off requires a captured press and holds retirement busy through its completion and queued work. If capture fails, the press may activate a tab or slide out an edge pane, but cannot drag it. Presses and queued steps retain their original opening and registration lineage, so same-ID replacement cannot receive old work, including when both registrations have never been placed. Updating a live pane's spec preserves that identity. Tab-list checks stop stale reordering; they do not promise to cancel every pane or group tear-off.

The manager must outlive callbacks, including transition hooks and factories. Defer destruction until the callback has returned. This intake does not make destruction inside a transition gate safe. The editor's synchronous replacement rules in section 9.14 still apply while docking retirement is busy: register and install the exact live replacement before navigation, without placing it under an old registration that pending retirement can remove.

The 23 imported file identities match the reviewed provider. Its DockingModel, DockingView and DockingTests builds passed for x64 and ARM64, Debug and Release. All four changed C++ sources have fresh `/W4 /WX` compiler records in each architecture and configuration. This is provider source and compile evidence, not a combined Sequencer build or executed tests. The shell's retirement callback, replacement ordering, layout persistence and teardown composition remain pending. No shell activation or executable run is included.

### 9.16 Shared Settings control policies

The shared Settings picker and NumberBox policies are imported unchanged at `e0de9d1407f173e19537450af17a51d35816851e`. Picker entries are separate objects with a value and label, so duplicate labels do not merge. Numeric values match by value, and fonts match exactly before a case-insensitive match. The optional NumberBox hook runs before event wiring and initial refresh. The prepared Sequencer factory binds it to the existing touch-only spin-button helper. Per-entry AutomationIds and live accessibility checks remain deferred.

### 9.17 Editor consumer preparation

The earlier idle-only Chrome teardown described in this section is superseded by section 9.19.

Saved empty editor slots have document-independent factories with localized text and stable per-slot AutomationIds. Register them before Start or Apply so reconciliation keeps their groups. Their registrations remain for the manager's lifetime, including after a real editor replaces a slot, because layout history may still refer to the empty slot.

The prepared Apply adapter owns a receipt for its exact manager and synchronous transition. Nested adapter calls fail; a missing finish, the wrong transition, rollback, incomplete work, consumer reconciliation failure, or an exception after Completed cannot produce success. Only a normal return with Completed and the same manager/document allows the post-Apply save. Unarmed provider Apply calls retain the draft checks and reporting but cannot supply another operation's success receipt.

The `ReleaseWhenIdle` provider is imported separately at `bef2ce3a9bb90b1395f29ace9bc65e083c1c9047`. The main-close hook saves before setting the closing flag, starts Settings cancellation, and requests release only after its adapter leases end and synchronous engine shutdown finishes. The only refresh allowed while closing is the background-color restore, and that exception ends when Chrome detaches. Engine stop and note-offs remain synchronous. The idle callback clears the active Apply field, detaches the main Chrome once, then drops the owning manager reference. Detaching before manager destruction is allowed only because the window is closing. The deleter closes command facilities after actual manager destruction; it does not call Chrome. View owners, registry and stores remain window members while late callbacks unwind. Startup remains inactive.

`m_dockManager` is the sole strong manager owner. Synchronous consumer calls borrow its pointer and retain the window; they check closing and manager identity after reentrant work before using it again. Callbacks, Apply receipts and captured retirement records keep weak manager identities, never shared owners. `IsShellManager` compares ownership without locking the weak pointer. Queued work validates that identity before borrowing the current manager. This prevents a last consumer-held shared pointer from destroying the manager inside a provider-to-app callback. Manager construction checks for a reentrant close before publishing its owner.

If the dispatcher stops before idle release, `App::~App` calls the native `ReleaseShellAtTeardown` helper before releasing its window. This breaks the manager's borrowed-window ownership cycle outside provider callbacks. It does nothing when normal release already finished. It clears the Apply field and manager without posting, saving, canceling Settings or stopping playback. Those operations belong to normal shutdown. The terminal flag skips explicit consumer UI cleanup, including host appearance cleanup. Provider and existing consumer destructors may still touch XAML; their guarded or caught-and-logged cleanup remains in place. If idle release was dropped, the separate MainWindow-to-Chrome-to-Window cycle may remain until process exit. This is an accepted leak-avoidance gap, based on unverified source reasoning, with no runtime evidence. The fallback makes no explicit Chrome call to try to break that cycle.

The idle callback is the only shell path that detaches the main Chrome. `ContinueShellShutdown` can be called from closing and Settings frames, but it only requests the callback after both prerequisites finish. `AttachShellHostAppearance` does nothing while closing or after detach; the Settings refresh delegate refuses work after detach. Transition completion and queued Stage work already reject closing. Main title-content composition is still pending. No new post or Closed-event cleanup is used.

The lifetime draft passed 24 strict x64/ARM64 Release syntax checks across twelve consumer sources. The terminal fallback then passed four checks of App and shell shutdown, and its appearance-cleanup guard passed two checks. Placement implementation and test source passed four separate checks. These used `/Zs /Y- /W4 /WX`; no object or linked binary was produced, and no test or app was executed. Earlier checks preceded the final private teardown declarations and flags; they are not a full build of the final composition.

The final idle-only Chrome change passed ten more strict syntax checks: App, MainWindow, shell shutdown, Settings and panes, on x64 and ARM64 Release. Those checks use the final headers. All runs had zero warning or error diagnostics.

The prepared consumer keeps live editor slots separate from old registrations awaiting retirement. Each slot carries its exact document, tab opening, child, container, manager and registration handle. Replacement content is created and registered with the editor producer synchronously. A new presenter never goes under a docking registration that is being retired.

Docking attachment is queued with the exact new target, weak child and slot, and request number. A same-ID request waits for the captured old registration to be removed. Its continuation belongs to the new request; old readiness never looks up a newer target by ID. If the old retirement was refused or failed, a new opening request may queue one attempt against that same captured registration. It never retries an in-progress call, and only Busy readiness retries automatically. After a later navigation or a change of focused pane or window, the attachment does not request focus or replace an existing group's active tab.

New editor placement consumes an empty saved editor slot before joining an existing editor group. Consuming a slot preserves its group, floating or collapsed placement, pin and filled state, and remaps layout references to the new pane. With no saved slot or existing editor group, it joins the main Mixer group or opens below Arrangement, using the bottom of the main window when Arrangement is absent. Slot view registrations are prepared; startup composition remains pending.

Only a real editor consumes an empty slot. Reopening an empty slot that an editor already consumed must leave other saved slots and their references intact. Pane operations collect the first non-Done transition result until the whole operation returns, including any neighbor-focus transition. Nested operations keep separate results and contribute a failure without replacing an earlier caller failure. Open, hide, float and delayed non-focusing attachment check closing, manager identity and that collected result after the provider returns; a committed provider layout alone does not mean consumer reconciliation succeeded.

`PrepareShellDocking` prepares the borrowed main host, menu, Settings title content, appearance attachment and journal bridge, transition checks, one close decision and the typed last-layout read. It registers Toolbar, Arrangement, Mixer, Event list and Stage, then registers editor slots from both the default and initial layouts before preparing the retained-editor callbacks, shortcut store and Settings panes. Registering both sets before `Start` or any Apply also supports a later reset when the loaded layout has different slots; duplicate IDs reuse their existing registration. The default has a content-sized Toolbar above Arrangement and an empty bottom editor group. The existing Show Mixer preference adds the Mixer to that bottom group; Event list and Stage first open in separate floating hosts. The original toolbar and arrangement controls move out of their legacy parent only when their factories are called. No startup caller or `Start` is connected in this slice. Input routing and layout commands still precede activation.

Bulk song cleanup captures every old slot before callbacks and moves those slots out of the live map first. It detaches only matching dead children. A Retire preflight can encounter another captured old editor whose input was already retired by Reset. It submits that editor's saved handle while the real transition gate is busy, then skips it only after withdrawal succeeds. It does not create work merely to obtain Busy, skip live neighbors, or retry a refusal automatically.

The successful Open hook runs after the existing widget refresh. It passes the captured target only when the navigation generation, target and window are still current, and is the final action. The hook remains unset with the shell off. Song switching calls bulk retirement after Reset and before playback changes or document replacement. Closing, a changed document or version, a different manager, or newer navigation stops that outer switch explicitly.

Transition adapters finish affected editor, Event list, Mixer and Settings drafts and preserve refusal results. Stage leaves full screen before its host moves, is placed or is removed, not for an ordinary same-host rebuild. Stage restoration is queued with the exact registration and opening. Manager member destruction precedes its document and view dependencies. Normal shutdown and the terminal fallback are prepared; startup wiring remains unfinished. These adapters are not active.

The shared typed-load provider is imported separately from the consumer. `PrepareShellLayout` reads it once, converts the selected layout to empty editor slots, and enables automatic last-layout saves only after Missing or Loaded. Unreadable, Invalid and Unsupported results log the reason, select the default layout and prevent automatic last-layout writes for the rest of that run. `layoutChanged` and completed editor retirement use the same guarded save method, which converts a snapshot before calling `SaveLast`. The guard does not apply to named layout saves. The consumer does not infer a load result from an empty optional or duplicate the library's file name. The explicit FinalClose save reason permits the last snapshot after the closing flag is set, while keeping the manager/store identity checks and the load-status guard. It freezes ordinary saves before taking that snapshot, so later callbacks cannot save a partially torn-down layout. The provider's mainWindowClosing hook calls it before the MainClose transition detaches content and closes floating hosts. Load/reset commands now use the prepared Apply adapter, but startup activation remains disconnected.

### 9.18 Source activation candidate

This checkpoint connects the prepared shell. It supersedes the earlier preparation notes that say startup, Settings, input routing or the layout commands are inactive. It is an isolated source candidate for review, not evidence that the new UI behaves correctly.

`OnRootLoaded` prepares the existing views, commands and Settings before calling `StartShellDocking`, and opens the initial song only after that succeeds. A borrowed `ShellContentHost` sits inside the original root, above the status bar. The toolbar, Arrangement and Mixer move into their registered panes. A permanently collapsed parent keeps the old editor widgets alive for existing controllers without displaying a second editor. The original title bar remains an appearance source but is not shown. Chrome initializes only appearance; the provider owns the title bar and caption behavior. Queued legacy caption-color work does nothing while the provider exists or the window is closing. Song-title changes also update the provider's main title.

Startup registers the fixed panes and both sets of saved editor slots before Start. Start uses the same identity-bound receipt as Apply, with its own transition kind. A normal return, a Completed outcome and successful consumer reconciliation are all required. The root-aware router stays inactive until that check succeeds; only then does the rollback-safe accelerator retirement enable it. No initial, failed-startup or teardown callback may save a partial layout. An appearance or shell-startup failure is reported and closes the window before the initial song and MIDI startup. The typed last-layout read policy remains unchanged. Named load and reset do not enable automatic saves after a failed startup read.

The existing Always on top preference supplies the main pin at startup. Later Settings changes use the provider's `SetPinned`, rather than having Chrome compete with its layout. A main pin changed by a layout operation updates that same app preference and refreshes Settings. This does not add a Settings journal entry; the setting already represents window state, and the layout operation keeps its own history. Floating windows keep their independent layout pins. Window placement first comes from the existing app-settings restore; the selected layout can then apply its saved host placements.

The provider's `mainWindowMayClose` is the only active Closing policy. The legacy Closing subscription, token and handler are removed. A Save or explicit Discard approval posts an ordinary `WM_CLOSE` to the owned HWND, so the final may-close callback runs again. The provider's `CloseMain` bypass is reserved for failed startup, before any initial song is opened.

`CheckSongClose` finishes drafts before reading dirty state, document identity and version. An unresolved draft refuses close even when the song is clean or a prior prompt approved closing. A newly committed draft after Save returns to saving or prompting. Explicit Discard applies only to its captured document and version; a newer unsaved edit or another song refuses that stale approval. It does not introduce another way to discard drafts. The model tests cover clean and approved-close refusals, reading state after a draft commits, and stale Discard approvals. They are authored for compilation only; behavior remains not yet checked.

Normal shutdown keeps the final snapshot, Settings cancellation and synchronous engine shutdown before Chrome placement save and teardown. Section 9.19 moves that teardown before idle release and native close. Manager destruction remains deferred, followed by command-facility cleanup. `App::~App` retains the accepted terminal fallback. No provider or Windows MIDI Services API change is part of activation.

### 9.19 Startup appearance and close correction

Each main or floating appearance attachment follows the shared NavIcons notification pattern: retain a `UISettings` object, observe `ColorValuesChanged`, then use the dispatcher to refresh the host. Sequencer continues to read `AccessibilitySettings.HighContrast()` on the UI thread. The attachment retains `IUISettings3` so its explicit token can be removed with a checked ABI result without querying another interface during teardown. Detach first marks the attachment inactive and takes the token, removes the subscription, then releases the color settings object. The callback remains weak, and repeated detach does nothing. `AccessibilitySettings.HighContrastChanged` is not used because it requires a CoreWindow rather than a WinUI 3 desktop window.

`Shutdown` saves placement and releases the main Chrome in its completion guard, even when another cleanup operation fails. It sets the existing detached flag once before that work, marks shutdown finished afterward, and only then requests idle release. The failed-startup path returns from Shutdown before calling native Close. Normal provider-driven close keeps its final snapshot, Settings cancellation and engine-stop order. The idle callback clears the Apply field and releases the manager; it no longer detaches Chrome. This supersedes section 9.17's idle-only Chrome lifetime and its Chrome-cycle limitation. Manager and content lifetimes remain deferred until idle or the existing terminal fallback.

An in-progress background-color gesture may finish its deferred cancellation after Chrome is detached. The existing background-color-only shutdown exception still permits restoring its setting, but no longer refreshes the closed Chrome. Other settings remain refused. The existing Settings lease keeps the manager alive until cancellation finishes.

These are consumer-only changes. The provider's secondary title-height restoration error is outside this correction. Live startup, high-contrast changes and early/normal close remain unverified until separately approved checks.

### 9.20 Startup editor diagnostics and acceptance

Sequencer writes command details to the `Microsoft.Windows.Midi2.Sequencer` ETW provider, not an app-data log file. Capture that provider before launch when checking startup failures. Editor publication, template/controller creation and attachment report their operation and stage; caught failures include their HRESULT. Generic status reporting also records its caller and source line. These diagnostics do not include MIDI message contents.

A default new song creates a notes clip and opens its editor. Startup acceptance therefore requires a visible clip-editor pane and its canvas, not just an empty editor slot. Empty-slot AutomationIds include the actual layout node ID; `pane.clipEditorSlot:default` is only a temporary input to layout normalization and must not be a fixed probe expectation.

### 9.21 Resource dictionary ownership

A FrameworkElement's resource dictionary stays with that element. `CopySequencerResources` creates new dictionary containers for editor templates, editor content and floating hosts; it recursively copies theme, merged and dictionary-valued resources without moving the source containers. Merged dictionaries retain their order so key precedence is unchanged. Brushes, styles, templates and other non-dictionary values remain shared.

RootGrid currently declares direct resources and theme dictionaries, without merged dictionaries. Applying an app style changes the theme entries, not the merge list. The copier still preserves merged descendants so editor and floating-host lookups cannot lose keys when a source gains a merge.

Each editor retains separate template and content copies. Existing shared brushes update in place. `AppearanceApplied(keysChanged)` replaces both copies and refreshes theme lookup when keys are added, removed or replaced. The event captures a weak editor, checks that its target is still current, and is disconnected on retirement and destruction. Copy and refresh failures keep their operation/stage/HRESULT diagnostics and report a command failure; they are not treated as successful attachment.

The copier compares canonical COM identities only along the active recursion path. A back-edge fails with `resource.copy / cycle / E_INVALIDARG`; entering a 65th dictionary fails with `resource.copy / depthLimit / E_INVALIDARG`. Ordinary dictionary values, themes and merges use the same guard. Each call holds its identity and immutable path node until it returns or throws, so no mutable visited set survives unwinding. A shared dictionary reached from separate branches still gets separate copies.

Theme refresh changes the requested theme twice. Source inspection does not prove that the intermediate theme is invisible: theme callbacks can run during these assignments. Flicker-free rendering remains unverified.

### 9.22 Responsive controls and content sizing

The shared-library intake starts at MIDI commit `f9177756be5c2781fd00a9ef0c67267b3baf4335`, with app-components tree `fc8561dd457ec3b36a5e14bbcca9e454b97ff0db`. The accepted replacement tree is `9919ccad4f645eeff875d2241b7f2994f141bdc2`. Its four source changes publish the existing WrapRow as a supported API, add pane content minimum heights, bound those readings and sizes, and report content-minimum problems only when the manager is idle. No Windows MIDI Services API changes are included.

Hosts include `WrapRow.h` through `ShortcutsViewIncludeDir` and link ShortcutsView. `commandkit::ui::WrapRow` keeps the existing algorithm; `parts::WrapRow` remains an alias. The row owns its controls' placement. Arranging changed rows can reparent those controls, so the consumer must preserve their state and protect unfinished edits and gestures. Focus must not be taken from another host or a dialog.

A toolbar uses both `PaneSpec::headerless` and `bar`, with a compact grip in an Auto column and its existing content in a star column. The grip uses the public tab-pointer methods. The provider keeps the accessible pane title, Alt+Minus menu and natural-height refit. Related transport and editor controls wrap in their existing order instead of hiding features.

`PaneSpec::contentMinHeight` returns a cheap, cached desired height below the tab row. It excludes docking chrome and may return zero before content exists. It must not measure, create content, call the manager or run a nested message loop. `ContentMinimumChanged` is a UI-thread notification outside that callback. The manager coalesces notifications until idle, includes inactive tabs when reading a group's minimum, and refits only changed minimums. Values outside 0 through 100000 epx, nonfinite values and exceptions use the generic minimum. Diagnostics are traced immediately and sent to `reportError` only after busy work ends.

The editor's content requirement includes its measured wrapped header and tool rows, the horizontal scrollbar, and a canvas of at least 146 DIP: the existing 120-DIP roll floor plus the empty 26-DIP automation/add row. Whole-pixel sizing rounds the canvas allocation up, not the requirement down. At 125%, the existing four-DIP snap step therefore requires 148 DIP of allocation. This is a soft provider minimum: an actually undersized host can still shrink it proportionally.

Paint surfaces in Auto-height rows must not contribute their previous explicit size to row measurement. A non-measuring Canvas with a constrained inner Grid gives the existing whole-pixel helper the available slot. This does not establish the cause of the historical startup bitmap mismatch. The next acceptance check must use the recorded logical window size, check actual canvas and control bounds, and visually review painted alignment and complete text. Source and compile checks alone do not close that acceptance gap.

### 9.23 Command palette and requests

The command palette (`app.commandPalette`, View menu, Ctrl+Shift+P by default) lists registered commands through CommandKit's `FindCommands` and shows them with ShortcutsView's `ShowCommandPalette`. It keeps the context it was opened in. Each command is checked with `AppCommandBindings::Enablement` in that context and run with `InvokeApplicationCommandInContext`, so a command acts on the pane the palette came from, not its search box. It leaves out `settings.set`, `settings.reset` and `layout.load`, which need a value it can't ask for, and `harmony.askAssistant` while the AI assistant setting is off. It also lists one docking-library command that `AppCommand.cpp` doesn't map, `window.resetPlacements` (Reset window positions and sizes), which is checked with `CommandRegistry::WhyNot` and run with `CommandRegistry::Start`. No other unmapped registry command is listed, and requests can't run that one, because it isn't in the Sequencer's catalog. Text controls and Stage retain their existing key routing; the new default does not bypass either.

Requests are CommandKit's typed, noninteractive way to run commands for a script or another program (`CommandRequests.h`). A request is format 1 JSON with a target and up to 32 steps, each naming a command by id or English line name, with arguments by name. `ParseRequest` refuses anything past `RequestLimits` before reading further. `RequestRun` checks every step first: the command is known, the policy allows it, it has no dialog box, it takes the arguments given, each argument has the JSON type the catalog lists and is in range, and every argument the catalog lists as required is given. Then it runs the steps in order on the UI thread with `canAsk = false` and `noDialog = true`, and stops at the first one that doesn't finish. A step can wait while the app changes, so before each later step it checks the target and that step again with the same policy, and stops there with `wrongTarget` or `notAllowed` if either no longer passes. The steps that finished stay in the result, and `finished` is still called once. What an argument names in the app is checked only when its step runs, and a failure there is `failed`, not `badArgument`. Cancel starts no more steps; a busy step finishes first. Results and errors are JSON with untranslated codes. `CatalogToJson` lists what the policy allows, with each command's arguments as a JSON schema. A parameter of kind `Any` whose command checks the value itself can set `exactKind`: nothing converts the value, but the catalog lists that kind and a request must give it.

The Sequencer's policy is `MakeRequestPolicy(RequestLevel, currentTarget, text)`. `List` runs nothing, `Play` runs commands that don't edit the song, and `Edit` also runs song edits. No level runs a command with a dialog box, one that replaces the song, one that takes a path (files and settings), or one that reaches the clipboard, the web browser or a performance file. Commands outside the Sequencer's catalog are refused. A request must name the exact non-empty target that `currentTarget` gives when it's checked, so a request stops if the song changes while one of its steps waits. The Sequencer's arguments keep kind `Any`, so menus, keys and other callers get nothing converted and `AppCommandBindings` still refuses a wrong kind itself, and set `exactKind`: `on` is a boolean, and a path, `Tab` and `Name` are strings.

Phase 2 adds an optional MCP listener and a separate script host on this request boundary. Requests run on the UI thread, never a MIDI or playback thread. The MCP decision and implementation contract follow.

### 9.24 MCP permissions and lifetime

The MCP switch starts off. It controls one current-user-only named-pipe listener for this window. Before reading approvals, the instance must acquire the per-user/app control lease, which spans Windows logon sessions. It holds that lease even while MCP is off. Non-owners show a localized read-only reason and cannot load, enable, disable, approve, revoke or reset MCP state. They must reopen after the owner closes; every new owner reloads saved settings before serving. Persistence and late callbacks check ownership, not just the controls. This coordinates cooperating instances; it does not authenticate arbitrary programs running as the same user. `MidiAppMcpBridge.exe --app midi-sequencer` connects to the owning window and never starts or enables it. Shared protocol, framing, consent, ownership, pipe and bridge code stays in CommandKit; the native permission controls and dialog are shared by SettingsView. Neither library depends on Sequencer song or playback types. The adapter implements MCP 2026-07-28 and the 2025-11-25 initialization flow, as linked in the shared README.

Client approval is keyed by reported client name/version and bridge/host identity. It is not authentication. Approval must persist before access is granted. Disabling access, denial, timeout, revocation and host unload cannot grant a late prompt. Invalid saved settings keep access off until the person clears approvals. Failed disable or revocation saves keep this app session off and report that the saved choice may return at next launch. Permissions are app settings, never song values or journal entries.

The initial MCP policy is narrower than the script policy: `sequence.inspect`, `edit.undo`, `edit.redo`, `track.addTrack`, `edit.duplicate`, `edit.delete`, `arrange.deleteSelection` and `harmony.keyAndChords`. Each mutation uses the existing edit journal. Unknown entries, dialogs and operational commands fail closed. Inspection is a registry-backed read, also allowed by the existing Play/Edit request policies. The target is `std::to_wstring(context.Document)`; the recheck reads the current document ID, or an empty string while closing. It is not the document version. Selection-based edits capture the live app selection at execution, after consent, and reject text focus or active gestures.

`MainWindowMcp.cpp` is the window's MCP integration. Window-owned MCP state retains one `ExecutionBudget` across every peer and listener off/on cycle. A canceled busy command keeps its execution slot and request ID until completion. Shutdown disables consent, dismisses its dialog, stops the timer and pipe, and closes sessions before application bindings close and the registry is destroyed. Current eligible app mutations complete synchronously through their existing command handlers; binding shutdown also retires pending completions. Never add an asynchronous MCP command without preserving the registry and handler lifetime until it actually finishes. Settings tabs hold no window strongly and close with their pages; retained native handlers use weak references and generation checks.

### 9.25 Builds without scripts and MCP

`SequencerFeatures.props`, which the app and its unit test project both import, has one switch, `SequencerScriptsAndMcp`. It's off for the current preview. Off, the build doesn't define `MIDISEQUENCER_SCRIPTS_AND_MCP`, doesn't compile `MainWindowScript.cpp`, `MainWindowMcp.cpp` or `AppMcpSettings.cpp`, doesn't import `CommandScript.props` (so QuickJS-ng isn't linked), and doesn't build or copy `MidiAppMcpBridge.exe`. The app code checks the same define everywhere it reaches these features: the `script.run` and `script.stop` catalog entries and handlers, the Edit menu, `pane.script`, the **MCP clients** Settings tab, the `AppSettings` MCP values, and the listener's start and shutdown. So no menu item, palette entry, shortcut, Settings page or listener reaches either feature, and `sequence.inspect` isn't registered, because only the MCP setup registers it. Saved MCP settings stay in the registry, unread and unchanged. A saved layout that names `pane.script` loses that pane, because the layout model drops panes that aren't registered. Turning the switch on builds sections 9.23 and 9.24 as written. The resource strings stay in both builds.

For development, pass `/p:SequencerScriptsAndMcp=true` when building the app and its tests. Look under `src\in-box\vsfiles-sdk\out\midisequencer\scripts-and-mcp\<platform>\<configuration>` for `midisequencer.exe` and `MidiAppMcpBridge.exe`, and under `out\tests\scripts-and-mcp\<platform>\<configuration>` for the test DLL. These builds have separate intermediate files too. The default preview and its installer keep using the original folders.

## 10. Decisions still open

- **Which Settings are journaled.** Section 6.4 sets the rule. D marks each Settings row in the ledger at step 2.
- **Placement ID runtime verification (C, step 1).** The implementation and focused test sources are integrated from C's accepted foundation. Placement IDs stay out of serialization and value equality, and creation paths assign them before undo snapshots. The authored cases cover copying, cross-track movement, delete/undo/redo, and song switching. They now run in the full Sequencer unit-test pass, which passed 1000 of 1000 on x64 at `a26699e0f`. Nobody has checked the effect on screen separately.
- **Checking the connected focus adapter (B, pending).** The source activation candidate enables root-aware effective-key routing and retires the legacy accelerators only after Start succeeds. The key cases in section 7, including Stage, Learn-Escape and floating-root F7/F8, still need approved runtime checks. Pete has checked F11 in a floating Stage on a second monitor; the ledger row `key:F11` says what's left.
- Transport has no family of its own in the F01 to F27 list, so its rows are filed under F06 and F27.
- Docking default keys that collide with documented shortcuts are recorded at step 2.
- Per-feature command IDs stay candidates until their owners map them (section 3.1).
- **MCP operational commands.** Initial approval promises Undo support, so playback, file/device operations and other unverified mutations are not exposed. Broadening that promise needs a separate product decision.
- **MCP live acceptance.** Shared fake-only tests cover protocol, consent, tool mapping, dispatch limits and canceled/closed execution lifetime. App UI, real pipes, external clients, persistence failures and shutdown under live connections still need separately authorized checks.
