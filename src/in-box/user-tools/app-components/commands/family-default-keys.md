# Family default keys

This page sets the default keys for the in-box Windows MIDI apps. Windows MIDI Sequencer has the most commands, so its default keys are the family's reference. Every other app is checked against it here.

Use this page when an app moves to the shared windowing library (`app-components\windowing`) and the shared command library, CommandKit (`app-components\commands`). The move gives the app the family keys on this page. It never changes a key that a person picked for themselves.

Paths are under `src\in-box\user-tools`. Line numbers were right when this page was written. If they've moved, search for the key.

## How to read the tables

- **Family key** is Sequencer's default key for the same action, or the shared window key.
- **Matches** means the app already uses the family key for that action.
- **Outlier: change** means the app uses another key for a family action, or has the action with no key. The move gives it the family key. The row says when the old key should stay as a second key.
- **Keep, app-specific** means the action is the app's own and its key doesn't clash with a family key.
- **Conflict** means the app's key does something else in the family. The row gives a recommendation, and [Open decisions](#open-decisions) lists the ones that need a call.

## Part 1: The reference keys

These are Sequencer's default keys, plus the keys the shared windowing library adds to every app that uses it. People can change all of them in Sequencer's Keyboard shortcuts, except F7 and F8.

Sequencer's files are in `midi-sequencer`. The command defaults are in `AppCommand.cpp`. The documented key list is `Documented[]` in `SequencerShortcuts.cpp` (lines 26-303). The public list is the "Key commands" table in `docs\tools\midisequencer\index.md`.

### File

| Action | Key | Source |
| --- | --- | --- |
| New | Ctrl+N | AppCommand.cpp:247 |
| Open | Ctrl+O | AppCommand.cpp:250 |
| Open recent | Ctrl+Shift+O | AppCommand.cpp:253 |
| Save | Ctrl+S | AppCommand.cpp:258 |
| Save as | Ctrl+Shift+S | AppCommand.cpp:261 |

### Edit

| Action | Key | Source |
| --- | --- | --- |
| Undo | Ctrl+Z | AppCommand.cpp:240 |
| Redo | Ctrl+Y. Second key: Ctrl+Shift+Z | AppCommand.cpp:243-244 |
| Cut | Ctrl+X | AppCommand.cpp:299 |
| Copy | Ctrl+C | AppCommand.cpp:302 |
| Paste | Ctrl+V | AppCommand.cpp:305 |
| Paste as a new pattern lane | Ctrl+Shift+V, in the pattern editor | AppCommand.cpp:320 |
| Duplicate | Ctrl+D | AppCommand.cpp:323 |
| Select all | Ctrl+A | AppCommand.cpp:328 |
| Delete what's selected | Delete | AppCommand.cpp:394 |

### Transport

| Action | Key | Source |
| --- | --- | --- |
| Play or stop | Space | AppCommand.cpp:264 |
| Stop | Num 0 | AppCommand.cpp:267 |
| Record | Num * | AppCommand.cpp:270 |
| Go to the start | Home. Second key: Ctrl+Home | AppCommand.cpp:363 |
| Go to the end | End. Second key: Ctrl+End | AppCommand.cpp:366 |
| Back one bar | Num - | AppCommand.cpp:369 |
| Forward one bar | Num + | AppCommand.cpp:372 |
| Slower, faster, normal speed | None yet. See [Speed keys](#speed-keys) | AppCommand.cpp:373-379 |
| Loop | Num / | AppCommand.cpp:382 |
| Tap tempo | T | AppCommand.cpp:385 |
| Go to a position | Ctrl+G | AppCommand.cpp:388 |

- In a box, Space types a space.
- In a list, a slider or the bar under the timeline, Home, End, Ctrl+Home and Ctrl+End stay with that control (KeyRouting.h:83-94).
- Sequencer has no default key for Panic, Transpose, Song info, or moving by a number of seconds.

### Speed keys

Sequencer has Slower, Faster and Normal speed commands, but no default keys for them yet (AppCommand.cpp:373-379). Its docs say the same (`docs\tools\midisequencer\index.md`, line 835). MIDI Player has keys for all three, taken from Windows Media Player: Ctrl+Shift+S, Ctrl+Shift+G and Ctrl+Shift+N. Ctrl+Shift+S is Save as in Sequencer, and it stays Save as.

The proposal for the family:

| Action | Family key | Why |
| --- | --- | --- |
| Faster | Ctrl+Shift+G | Player already uses it. It's free in Sequencer and in the shared libraries. |
| Normal speed | Ctrl+Shift+N | Player already uses it. It's free in Sequencer and in the shared libraries. |
| Slower | Ctrl+Shift+L ("lower") | It's free in every in-box app and in the shared libraries. Player keeps Ctrl+Shift+S as a second key, because Player has no Save as. |

Another choice is Ctrl+Shift+Comma for slower and Ctrl+Shift+Period for faster, the keys marked < and > on a US keyboard. Both are free everywhere, but they don't match Windows Media Player, and other keyboard layouts mark those keys differently.

### Song, view and app

| Action | Key | Source |
| --- | --- | --- |
| Add a track | Ctrl+T | AppCommand.cpp:391 |
| Event list | Ctrl+E | AppCommand.cpp:397 |
| Full-screen performance view | F11 | AppCommand.cpp:400 |
| Command palette | Ctrl+Shift+P | AppCommand.cpp:421 |
| Settings | Ctrl+Comma | AppCommand.cpp:360 |
| Help | F1 | AppCommand.cpp:345 |
| Previous song in the setlist | F7. It can't be changed, and it works while typing in a box | FocusRouting.h:190-195 |
| Next song in the setlist | F8. It can't be changed, and it works while typing in a box | FocusRouting.h:190-195 |

CommandKit has no keys of its own. Each app picks the keys for its command palette and its Settings. The family keys are Ctrl+Shift+P and Ctrl+Comma.

### Window and panes

The shared windowing library adds these commands to every app that uses it (`app-components\windowing\src\view\DockCommands.cpp`). An app doesn't define them. When an app's own default key is the same as one of these, the app's key wins and the window command ships with no key (FocusRouting.h:223-235).

| Action | Key | Source |
| --- | --- | --- |
| Next pane group | F6 | DockCommands.cpp:774 |
| Previous pane group | Shift+F6 | DockCommands.cpp:775 |
| Switch to a window or pane | Ctrl+Tab | DockCommands.cpp:776 |
| Switch, going back | Ctrl+Shift+Tab | DockCommands.cpp:777 |
| Next tab | Ctrl+Page Down | DockCommands.cpp:778 |
| Previous tab | Ctrl+Page Up | DockCommands.cpp:779 |
| Move the tab right | Ctrl+Shift+Page Down | DockCommands.cpp:780 |
| Move the tab left | Ctrl+Shift+Page Up | DockCommands.cpp:781 |
| Pane menu | Alt+Minus | DockCommands.cpp:782 |
| Group menu | Shift+Alt+Minus | DockCommands.cpp:783 |
| Close the pane | Ctrl+F4 | DockCommands.cpp:980 |
| Fill the window with the pane | Shift+Alt+Enter | DockCommands.cpp:1038 |
| Leave fill mode | Esc | DockManagerEscape.cpp:124 |
| Move a pane with the keyboard, undo or redo a layout change | No key | DockCommands.cpp:784-786 |

- While the switcher is open, or a pane is moving by keyboard, Tab, the arrow keys, Enter, Esc and Space work the switcher or the move (DockManagerKeys.cpp:114-193).
- In the command palette, Up, Down, Page Up, Page Down and Enter move through the list and run the command (`windowing\src\shortcuts\CommandPaletteView.cpp:247-251`).
- In Sequencer, a box takes every key except Alt+Minus and Shift+Alt+Minus, so a pane whose only control is a box can still open its menu (SequencerShortcuts.h:311-337).

### Keys that depend on the focus

The same key can do different things in different parts of Sequencer. When another app has the same kind of part, it should use the key the same way.

| Key | Where | What it does | Source |
| --- | --- | --- | --- |
| Ctrl+Left, Ctrl+Right | Track view | Move the playhead one Snap grid step | MainWindowKeyboard.cpp:250-257 |
| Ctrl+Left, Ctrl+Right | Bar under the timeline | Zoom out, zoom in | TimelineBar.cpp:1394-1426 |
| Ctrl+Left, Ctrl+Right | Pattern editor | Nudge the step early or late | SequencerShortcuts.cpp:197-198 |
| Ctrl+Left, Ctrl+Right | A box | Move one word | The box |
| Ctrl+Up, Ctrl+Down | Bar under the timeline | Zoom in, zoom out | TimelineBar.cpp:1394-1426 |
| Ctrl+Up, Ctrl+Down | Pattern editor | Change the step's velocity | SequencerShortcuts.cpp:195-196 |
| Alt+Left, Alt+Right | Track view | Nudge the selected clips | MainWindowKeyboard.cpp:280 |
| Alt+Left, Alt+Right | Clip editor | Pick the next or previous lane point | SequencerShortcuts.cpp:172-173 |
| Alt+Left, Alt+Right | Pattern editor | Shift the whole lane one step | SequencerShortcuts.cpp:199-200 |
| Left, Right | Track view | Go to the clip before or after | MainWindowKeyboard.cpp:310 |
| Left, Right | Bar under the timeline | Scroll a little | TimelineBar.cpp:1394-1426 |
| Left, Right, Up, Down | Clip editor | Move the selected notes | SequencerShortcuts.cpp:160-163 |
| Ctrl+Plus, Ctrl+Minus | Track view, bar under the timeline, clip editor | Zoom in, zoom out | MainWindowKeyboard.cpp:223 |
| Ctrl+0 | Track view, bar under the timeline | Fit the song. Ctrl+Shift+0 fits the selected clip | MainWindowKeyboard.cpp:233 |
| Ctrl+0 | Clip editor | Show the whole clip | SequencerShortcuts.cpp:171 |
| Home, End | Anywhere but a list, a slider or the bar under the timeline | Go to the start or end of the song | AppCommand.cpp:363-366 |
| Page Up, Page Down | Bar under the timeline, lists, sliders | Scroll or move a page | TimelineBar.cpp:1394-1426 |
| Page Up, Page Down | Strum lane | Raise or lower the Strokes level | MainWindowStrokeLane.cpp:885-888 |
| Enter | Track view | Open the clip | MainWindowKeyboard.cpp:367 |
| Enter, F2 | Event list | Start typing the row's value | EventListWindow.cpp:1939-1978 |
| Ctrl+Enter | Event list | Move the playhead to the event | SequencerShortcuts.cpp:222 |
| Ctrl+F | Event list | Go to the Find box | EventListWindow.cpp:1006 |
| Delete | Track view, clip editor, pattern editor, event list | Delete the clip, the notes, the step or the events | SequencerShortcuts.cpp:81, 158, 192, 223 |
| Esc | Track view | Put the razor away, or clear the selection | MainWindowKeyboard.cpp:400-408 |
| Esc | Clip editor, pattern editor | Clear the selection | SequencerShortcuts.cpp:157, 194 |
| Esc | A box | Put the old value back | The box |
| Space | Pattern editor | Next note, once the arrow keys picked a step. After a click, Space still plays and stops | KeyRouting.h:96-97 |
| V, B, E | Clip editor, pattern editor | Pick a tool | SequencerShortcuts.cpp:151-153, 179-181 |
| Shift+F10, Menu key | Track view, clip launcher, clip editor, pattern editor | Open the menu for what has focus | SequencerShortcuts.cpp:96, 124, 176, 205 |

## Part 2: The other apps

These are the in-box WinUI apps, found by their `MainWindow.xaml`:

- With keys: MIDI Player (`midi-player`), Windows MIDI Glass (`midi-glass`), Windows MIDI Patchbay (`midi-patchbay`), MIDI Monitor (`midi2monitor`), MIDI Explorer (`midi-explorer`), MIDI Multitool (`midi-multitool`), MIDI Keyboard (`midi-keyboard`), Loopback Setup (`loopback-setup`).
- With no keys of their own: MIDI Settings (`midi-settings`), MIDI Clock (`midi-clock`), MIDI Sound Module (`midi-sound-module`), MIDI Troubleshooter (`midi-troubleshooter`), SysEx Tool (`sysex-tool`), Bluetooth MIDI Setup (`bluetooth-midi-setup`), Network MIDI Setup (`network-midi-setup`).

There's no separate Scratchpad app. The scratchpad is the Messages page in MIDI Explorer. Windows MIDI Calculator is now MIDI Multitool.

### Outliers at a glance

| App | Outlier: change | Conflict |
| --- | --- | --- |
| MIDI Player | 5 | 5 |
| Windows MIDI Glass | 2 | 3 |
| Windows MIDI Patchbay | 1 | 0 |
| MIDI Monitor | 1 | 0 |
| MIDI Explorer | 0 | 0 |
| MIDI Multitool | 0 | 1 |
| MIDI Keyboard | 0 | 0. Check the shared window keys when it moves |
| Loopback Setup | 0 | 0 |
| Apps with no keys | 0 | 0 |

### MIDI Player

Player's transport keys are the ones Windows Media Player has always used, which many screen reader users already know (MainWindow.xaml:511). The recommendation is to add the family keys and keep those keys as second keys wherever they don't take a key from a box. Player's key table is in `docs\tools\midiplayer\index.md`, lines 139-170.

| Action | Player key | Family key | Verdict | Source |
| --- | --- | --- | --- | --- |
| Play or pause | Ctrl+P | Space | Outlier: change. Make Space the first key and keep Ctrl+P second. Check that a focused button or box still gets Space. | MainWindow.xaml:563 |
| Stop | Ctrl+S | Num 0 | Conflict: Ctrl+S is Save in the family. Add Num 0. Keep Ctrl+S as a Player-only second key, since Player saves nothing, and say why in Player's docs. | MainWindow.xaml:574 |
| Go to the start | Ctrl+Home | Home, then Ctrl+Home | Outlier: change. Add Home. | MainWindow.xaml:534 |
| Go to the end | Ctrl+End | End, then Ctrl+End | Outlier: change. Add End. | MainWindow.xaml:598 |
| Back one bar, forward one bar | Ctrl+Left, Ctrl+Right, anywhere in the window | Num -, Num + | Conflict: in the family, Ctrl+Left and Ctrl+Right move one grid step, nudge, or move one word in a box. Add Num - and Num +. Keep Ctrl+Left and Ctrl+Right as Player-only second keys, as long as a box still gets them. | MainWindow.xaml:550, 586 |
| Move a focused slider | Page Up, Page Down. Ctrl+Left and Ctrl+Right still step a bar | The control's own keys | Matches. | MainWindowPlayback.cpp:1330-1365 |
| Go to a time | Ctrl+J | Ctrl+G | Outlier: change. Make Ctrl+G first and keep Ctrl+J second. | MainWindow.xaml:490 |
| Back 5 seconds | Ctrl+Shift+B | None | Keep, app-specific. | MainWindow.xaml:488 |
| Forward 5 seconds | Ctrl+Shift+F | None | Keep, app-specific. | MainWindow.xaml:489 |
| Previous file | Ctrl+B | None | Keep, app-specific. | MainWindow.xaml:520 |
| Next file | Ctrl+F | None. Ctrl+F is Find in an event list | Conflict, small. Keep it, as the Windows Media Player key. Once the event list is a pane, Ctrl+F there must still go to Find. | MainWindow.xaml:613 |
| Repeat | Ctrl+T | None. Ctrl+T is Add a track; Loop is Num / | Conflict. Keep it, as the Windows Media Player key, since Player has no tracks. Say why in Player's docs. | MainWindow.xaml:635 |
| Slower | Ctrl+Shift+S | Ctrl+Shift+L, proposed | Conflict: Ctrl+Shift+S is Save as in the family. Add Ctrl+Shift+L and keep Ctrl+Shift+S as a Player-only second key. | MainWindow.xaml:684 |
| Faster | Ctrl+Shift+G | Ctrl+Shift+G, proposed | Matches the proposal. | MainWindow.xaml:685 |
| Normal speed | Ctrl+Shift+N | Ctrl+Shift+N, proposed | Matches the proposal. This is the speed reset key. | MainWindow.xaml:686 |
| Transpose up, down, back to the original key | Ctrl+Shift+U, Ctrl+Shift+D, Ctrl+Shift+K | None | Keep, app-specific. If Sequencer adds transpose, it should use these. | MainWindow.xaml:736-738 |
| Zoom the note views | Page Up, Page Down | Ctrl+Plus, Ctrl+Minus | Outlier: change. In the family, Page Up and Page Down belong to the focused list, slider or bar. | MainWindowBarsAndZoom.cpp:352-372 |
| Song info | Ctrl+I | None | Keep, app-specific. Sequencer's song info has no key, and Ctrl+I is free there. | MainWindow.xaml:343 |
| Event list | Ctrl+E | Ctrl+E | Matches. | MainWindow.xaml:384 |
| Event list keys | Ctrl+F, Enter, F2, Delete | The same | Matches. Player and Sequencer share this window. | EventListWindow.cpp:1006, 1939-1978 |
| Add files | Ctrl+O | Ctrl+O (Open) | Matches. | MainWindow.xaml:859 |
| GM Reset (sends General MIDI System On) | Ctrl+R | None | Keep, app-specific. | MainWindow.xaml:961 |
| Shared window keys | None | F6, Ctrl+Tab, Ctrl+Page Up and Down, Alt+Minus, Ctrl+F4 and the rest | Gained when Player moves. No clash: Player uses none of them. | DockCommands.cpp:774-1038 |

### Windows MIDI Glass

The layout editor's keys are XAML accelerators on the editor window. Glass's key table is in `docs\tools\midiglass\index.md`, lines 139-150.

| Action | Glass key | Family key | Verdict | Source |
| --- | --- | --- | --- | --- |
| Undo | Ctrl+Z | Ctrl+Z | Matches. | EditorWindow.xaml:123 |
| Redo | Ctrl+Y | Ctrl+Y, then Ctrl+Shift+Z | Outlier: change. Add Ctrl+Shift+Z as a second key. | EditorWindow.xaml:124 |
| Save | Ctrl+S | Ctrl+S | Matches. | EditorWindow.xaml:125 |
| Duplicate | Ctrl+D | Ctrl+D | Matches. | EditorWindow.xaml:126 |
| Cut, copy, paste | Ctrl+X, Ctrl+C, Ctrl+V | The same | Matches. | EditorWindow.xaml:127-129 |
| Group | Ctrl+G | None. Ctrl+G is Go to a position | Conflict. Keep it: Ctrl+G is the usual Group key in drawing apps, and Glass has no position. Say why in Glass's docs. | EditorWindow.xaml:130 |
| Ungroup | Ctrl+Shift+G | None. Ctrl+Shift+G is the proposed Faster key | Conflict, only if the speed proposal is taken. Keep it: Glass has no speed. Say why in Glass's docs. | EditorWindow.xaml:131 |
| Rename | F2 | F2 starts typing a value | Matches. | EditorWindow.xaml:132 |
| Select all | Ctrl+A | Ctrl+A | Matches. | EditorWindow.xaml:133 |
| Delete | Delete | Delete | Matches. | EditorWindow.xaml:134 |
| Put the Add tool away | Esc | Esc puts a tool away or clears the selection | Matches. | EditorWindow.xaml:137 |
| Switch between Edit and Try | Ctrl+Enter | None. Ctrl+Enter is a context key in the event list | Keep, app-specific. | EditorWindow.xaml:140 |
| Move the selection | Arrow keys, 1 pixel. Shift+arrow keys, 1 grid square | Arrow keys move what's selected, as in the clip editor | Matches. | EditorCanvas.cpp:1711-1755 |
| Zoom in, zoom out, fit | None (buttons only) | Ctrl+Plus, Ctrl+Minus, Ctrl+0 | Outlier: change. Add the family keys. | EditorWindow.xaml:891-907 |
| Type a zoom percent | Enter, Space or F2 to start. Enter keeps it, Esc puts it back | The same pattern | Matches. | EditorCanvas.cpp:492-520 |
| Resize the message list | Up, Down | None | Keep, app-specific, until the shared library's splitters replace it. | EditorPanes.cpp:96 |
| Full screen, in a running layout | F11 | F11 | Matches. | RuntimeWindow.xaml:16 |
| Leave full screen | Esc | Esc | Matches. | RuntimeWindow.xaml:17 |
| Panic, in a running layout | Ctrl+Shift+P | Ctrl+Shift+P is the command palette | Conflict. Running layouts are their own windows and don't show the palette, so they don't clash today. See [Open decisions](#open-decisions). | RuntimeWindow.xaml:18 |
| Toolbar handle | Enter, Space, Menu key | The Menu key opens a menu | Matches. | RuntimeWindowToolbar.cpp:592 |

The Glass main window has no keys.

### Windows MIDI Patchbay

The main window handles keys in one place, and skips boxes so they keep their keys. Patchbay's keys are in `docs\tools\midipatchbay\index.md`, lines 104, 110, 112 and 607.

| Action | Patchbay key | Family key | Verdict | Source |
| --- | --- | --- | --- | --- |
| Delete | Delete | Delete | Matches. | MainWindow.xaml.cpp:362 |
| Undo | Ctrl+Z | Ctrl+Z | Matches. | MainWindow.xaml.cpp:366 |
| Redo | Ctrl+Shift+Z, Ctrl+Y | Ctrl+Y, Ctrl+Shift+Z | Matches. | MainWindow.xaml.cpp:366, 381 |
| Copy | Ctrl+C | Ctrl+C | Matches. | MainWindow.xaml.cpp:389 |
| Cut | Ctrl+X | Ctrl+X | Matches. | MainWindow.xaml.cpp:397 |
| Paste | Ctrl+V | Ctrl+V | Matches. | MainWindow.xaml.cpp:405 |
| Duplicate | Ctrl+D | Ctrl+D | Matches. | MainWindow.xaml.cpp:413 |
| Watch messages | Ctrl+M | None | Keep, app-specific. | MainWindow.xaml.cpp:421 |
| Select all | Ctrl+A | Ctrl+A | Matches. | MainWindow.xaml.cpp:429 |
| Save the patch | None (button only) | Ctrl+S | Outlier: change. Add Ctrl+S. | MainWindow.xaml:228 |
| Clear the watch list | Ctrl+L, in the watch window | None. Ctrl+L clears the list in MIDI Monitor too | Keep, app-specific. | WatchWindow.cpp:1309-1326 |
| Pause the watch list | Space, unless a button has focus | None | Keep, app-specific. | WatchWindow.cpp:1309-1326 |
| Keep what was typed | Enter, in many boxes | Enter | Matches. | Several files |

No clash with the shared window keys.

### MIDI Monitor

Monitor's keys are XAML accelerators on the main window. Its key table is in `docs\tools\midi2monitor\index.md`, lines 161-166.

| Action | Monitor key | Family key | Verdict | Source |
| --- | --- | --- | --- | --- |
| Clear the list | Ctrl+L | None. Patchbay's watch window uses Ctrl+L too | Keep, app-specific. | MainWindow.xaml:16 |
| Copy | Ctrl+C | Ctrl+C | Matches. | MainWindow.xaml:17 |
| Switch between simple and advanced mode | Ctrl+Shift+A | None | Keep, app-specific. | MainWindow.xaml:18 |
| Select all | Ctrl+A, from the list | Ctrl+A | Matches. | The list control |
| Save to a file | None (button only) | Ctrl+S | Outlier: change. Add Ctrl+S. | MainWindow.xaml:999 |

No clash with the shared window keys.

### MIDI Explorer

The scratchpad is Explorer's Messages page. Explorer's docs list no keys; list them when it moves.

| Action | Explorer key | Family key | Verdict | Source |
| --- | --- | --- | --- | --- |
| Send the MIDI-CI form | Ctrl+Enter | None. Ctrl+Enter is a context key in the event list | Keep, app-specific. | CiPageForm.cpp:1090-1093 |
| Resize the panes | Left, Right on the splitter, 10 pixels. Add Shift for 1 pixel | Sequencer's edges work the same way | Matches. The shared library's splitters replace this when Explorer moves. | CiPage.cpp:1002-1014 |
| Send, on the Messages page | None | None | Keep. Ctrl+Enter would match the MIDI-CI form if a key is wanted. | — |

No clash with the shared window keys.

### MIDI Multitool

Multitool's keys are in `docs\tools\midimultitool\index.md`, lines 23 and 42.

| Action | Multitool key | Family key | Verdict | Source |
| --- | --- | --- | --- | --- |
| Tap the tempo | T, or Space, on the Tempo page | T | T matches. Space is Play or stop in the family, but Multitool has no transport: keep, app-specific. | MainWindow.xaml.cpp:121-142 |
| Switch to the compact view | Ctrl+Shift+O | None. Ctrl+Shift+O is Open recent | Conflict. Multitool opens no files, so keep it and say why in its docs. Sequencer's Always on top has no key to match. | MainWindow.xaml.cpp:146-160 |
| Move around the circle of fifths | Arrow keys | The control's own keys | Matches. | midi-app-shared\ChordWheel.cpp:518-521 |
| Apply the meter, check the timecode answer | Enter | Enter | Matches. | MainWindowSession.cpp:181-188, MainWindowTimecode.cpp:348 |

No clash with the shared window keys.

### MIDI Keyboard

Keyboard turns the letter and number keys into notes. Its keys are in `docs\tools\midikeyboard\index.md`, lines 23, 45, 56 and 58.

| Action | Keyboard key | Family key | Verdict | Source |
| --- | --- | --- | --- | --- |
| Play notes | Letter and number keys, by their place on the keyboard. Alt combinations and extended keys pass through | None | Keep, app-specific. Don't give Keyboard any single-letter family key, such as T. | MainWindow.xaml.cpp:2211-2300 |
| Octave up, octave down | Page Up, Page Down | None | Keep, app-specific. Ctrl+Page Up and Ctrl+Page Down must still reach the shared window keys. | MainWindow.xaml.cpp:2243 |
| Put the focus back on the keys | Esc | None | Keep, app-specific. Esc must still leave fill mode first. | MainWindow.xaml.cpp:2226 |

When Keyboard moves, check that the note handler lets F6, Ctrl+Tab, Ctrl+Page Up and Down, Ctrl+F4 and Shift+Alt+Enter through. Ctrl combinations reach that handler today.

### Loopback Setup

| Action | Loopback Setup key | Family key | Verdict | Source |
| --- | --- | --- | --- | --- |
| Move a loopback up or down the list | Ctrl+Shift+Up, Ctrl+Shift+Down | None | Keep, app-specific. | MainWindow.xaml:272-273, 529-530 |

The key is in `docs\tools\midiloopbacksetup\index.md`, line 131. No clash with the shared window keys.

### Apps with no keys

MIDI Settings, MIDI Clock, MIDI Sound Module, MIDI Troubleshooter, SysEx Tool, Bluetooth MIDI Setup and Network MIDI Setup have no accelerators or key handlers of their own. When they move, they get the shared window keys. If they gain a command palette, Settings or Help, those use Ctrl+Shift+P, Ctrl+Comma and F1.

## Part 3: Rules for the move

1. **A moved app takes the shared defaults.** The window and pane keys come with the windowing library. The app's own commands get the family keys from Part 1, as the verdicts in Part 2 say.
2. **Saved key changes are never changed.** A person's saved shortcuts aren't edited, moved, renamed or dropped by a move or by a new default. When a new default key is the same as a key the person saved, the person's key wins and the default is taken away for them. Sequencer already works this way (`NormalizeShortcutOverrides`, SequencerShortcuts.cpp:797).
3. **Keep old keys as second keys where people rely on them.** A command can have more than one default key, as Redo does. Player's Windows Media Player keys are the main case.
4. **Write down why an app keeps a different key.** When an app keeps a key that differs from the family on purpose, its own docs page says so, next to its key table.
5. **Change every place in the same change.** A default key change updates the command's default, the app's documented key list and its tests (in Sequencer, `Documented[]`), XAML accelerators and their tooltips, any resource string that names the key, the app's docs page, and this page.
6. **Check a new key first.** Before you pick a key, check it against Part 1, the shared window keys, the keys Windows reserves, and the keys that boxes, lists and sliders use. CommandKit's conflict check finds clashes between commands and with keys Windows reserves.
7. **Let boxes keep their keys.** A family key that a box uses (Ctrl+Left, Ctrl+Right, Home, End, Space, Ctrl+A, Ctrl+C, Ctrl+V, Ctrl+X, Ctrl+Z) runs as a command only when no box has focus.

## Open decisions

1. **Player's transport keys.** Add the family keys (Space, Num 0, Num -, Num +, Home, End, Ctrl+G) and keep Player's Windows Media Player keys as second keys, or replace them.
2. **Speed keys.** Give Sequencer Ctrl+Shift+G for Faster and Ctrl+Shift+N for Normal speed, and pick a Slower key for the family: Ctrl+Shift+L, or Ctrl+Shift+Comma and Ctrl+Shift+Period for the pair.
3. **The same key doing another thing.** Player's Ctrl+S (Stop), Ctrl+T (Repeat), Ctrl+F (Next file) and Ctrl+Left and Ctrl+Right (a bar) do other things in the family. The recommendation is to keep them in Player only, and say why in its docs.
4. **Glass.** A running layout uses Ctrl+Shift+P for Panic, which is the family's command palette key. Keep it while running layouts are their own windows, or move Panic now so the family has one meaning for the key. The editor's Ctrl+G and Ctrl+Shift+G (Group, Ungroup) can stay.
5. **Multitool and Keyboard.** Multitool's Ctrl+Shift+O (compact view) is Open recent in the family; keep it, or move it. Keyboard's letter keys play notes, so it must never get a single-letter family key.
