# Hosting an existing window

`DockOptions::mainWindow` optionally supplies the app's existing WinUI Window. The manager borrows it for the main host only. Floating windows still use the library's normal window creation path. Without this option, window creation is unchanged.

`mainContentHost` optionally supplies a Panel inside that window's existing content. The manager adds its root to that panel. It doesn't replace the window's root, resources, siblings or overlays. A panel without a supplied window, a panel outside that window's content, or a window already hosted by this library is an invalid argument. Without a panel, the manager temporarily replaces the supplied window's Content and restores the previous content at teardown.

Create, use and destroy the manager on the window's UI thread. The app keeps the window alive until teardown finishes. Destroying the manager detaches its content and native hooks, revokes its window subscriptions and disables its queued host callbacks. It doesn't close the borrowed window. A retained docking control must not be used after teardown. The app then restores its own custom title bar; WinUI has no getter for the previous title-bar element. The prior extended-content mode and native title-bar height are restored. SystemBackdrop is restored only when the library owns it.

The command registry must outlive the manager. Don't invoke its docking commands after the manager is gone; their handlers belong to that manager. Start a new manager with a fresh registry, and finish any pending commands before teardown.

Destroying the manager closes its own windows, including floats whose WinUI Window objects are still held by the app. It never closes the borrowed main window. Each host disconnects its hooks and releases its appearance before closing an owned window.

Keep one close decision. Use `mainWindowMayClose` to return false while the app asks about unsaved work. When the answer allows closing, call `CloseMain()`. Save layout and finish shutdown in `mainWindowClosing`. Don't also ask or finalize shutdown from a separate AppWindow.Closing handler. Callbacks must not destroy the manager while it is handling an event. Destroy it after that event returns, or from a `ReleaseWhenIdle` callback (see "Destroying the manager").

# Application-owned appearance

`DockOptions::attachHostAppearance` optionally gives the app ownership of each host's backgrounds and native backdrop. It is called once before the first appearance pass and before the library shows the host. `HostAppearanceTarget` supplies the window ID, main-window flag, WinUI Window, root Grid, title-bar Grid and backdrop-layer Grid. Copy any handles the attachment needs; don't keep a reference to the target argument.

The backdrop layer covers both rows behind the title bar and pane content. It is not the overlay layer. In this mode the root, title bar and pane bodies start clear. The app must provide the appropriate fills, including high contrast, and update them when its settings or the system theme change. The library still handles fonts, density, pane headers, caption geometry and hit testing. Later appearance passes do not clear or restyle the app's layers, install a native backdrop or restore a previous SystemBackdrop.

Return a cleanup function for the attachment. The host takes it without a throwing copy, then calls it once before an accepted main close, a floating close or disconnect, including construction rollback. Ownership is cleared before the call, so reentrant cleanup does not run twice. A cleanup exception is logged and teardown continues. An attachment that throws before returning must unwind its own partial work. Attachment failure aborts host construction; it does not switch to the library's appearance. A newly created window is closed on that failure, and a borrowed window is restored without closing it.

New hosts are prepared before any old pane content is detached or any old host is removed. If an attachment fails, staged windows close, the previous layout and undo/redo history stay in place, and the next layout change can try again. This applies to startup, layout loading, commands, undo/redo and pointer tear-off. Layout changes cannot reenter an active rebuild.

After preparation succeeds, the new layout and history are committed before hosts or pane content change. A later error while building or showing a pane is reported without restoring the old layout alone. Detaching content and removing old hosts log their errors and continue teardown. They cannot leave the remaining hosts paired with a rolled-back layout.

The generic `appearance.backdrop` command is not registered in this mode. `appearance.useDefaults` does not offer or accept Backdrop, including its translated aliases. All resets only the library-owned appearance values. `SetAppearance` and appearance undo retain the existing library backdrop value without applying it to the window. Apps should use their own settings path for the delegated appearance, not an independent `AppearanceFile` or backdrop menu.

# Main title bar name plate

`DockOptions::mainTitleTrailingContent` optionally creates app controls at the right of the main title bar, before the library's pane menu, lock and pin controls. It is empty by default and does not change existing consumers. The main window keeps its drag region and native caption controls. As with `mainTitleContent`, the app must keep control callbacks safe after its own teardown.

`DockOptions::mainTitleNamePlate`, off by default, puts the main window's icon and name on a plate filled like a selected tab, with a divider on its right where the title content (`mainTitleContent`, such as the app's menus) starts. The rest of the title bar keeps its own background, including one the app supplies through `attachHostAppearance`. Floating windows don't get a plate.

- The plate uses the selected tab's resources, `SolidBackgroundFillColorBaseBrush` and `DividerStrokeColorDefaultBrush`, so it follows the app's resource overrides and high contrast.
- It's inside the title bar, so it takes the title bar's `RequestedTheme`. A title bar the app makes dark in light mode gets a dark plate, and the name stays readable.
- It stays opaque with Mica or Acrylic, like the tabs.
- The menu side of the divider curves like a window's top-left corner, with the same 8 epx radius. The plate fills that corner above the menu without moving the divider, name, or menu. The fill follows the plate's background and sits behind the menu's hover, pressed, and focus visuals. When the window's own corners are square (maximized, full screen, or before Windows 11), so is the divider.
- It can't be clicked and screen readers skip it, so dragging the window, double-clicking to maximize it, the menus and the caption buttons work as before. A long name is still cut off with an ellipsis, inside the plate.

# Routing application keys

`DockOptions::routeShortcut` receives a `ShortcutKeyEvent`: the originating `WindowId`, virtual key, all CommandKit modifier flags, down/up direction and, for Escape, its current owner. It runs on the UI thread in both main and floating hosts. It returns one of three values:

| Result | Effect |
| --- | --- |
| `ShortcutRoute::Registry` | Continue normal CommandKit handling. Only key-down dispatches commands. |
| `ShortcutRoute::Handled` | Mark the event handled; don't dispatch it again. |
| `ShortcutRoute::FocusedControl` | Leave the event unhandled for the control; don't run a registry command. |

With no callback, routing is unchanged. Active switcher and keyboard-move modes keep priority. Escape still follows `EscapeRule`: drag, popup, slide-out, editor, pane content and filled-window restoration retain their order. The callback cannot take Escape from those owners. With no Escape owner it can handle the key normally. A non-modifier key-down left to a control keeps its key-up even if a docking mode starts or focus moves to another host before release. Modifier releases retain the docking mode's behavior, so releasing Ctrl still commits the window switcher. Without an active mode, modifier releases still reach the control.

Application focus policy belongs in this callback, not in the library. Don't start a second key dispatcher after returning Handled. Use the same registry for menus, toolbars and shortcuts. The callback must not destroy the manager. A callback exception is logged and leaves the key unhandled without dispatching a registry command.

`DockManager::KeyWindow()` returns the window whose key press the command registry is handling. The manager sets it only around the registry's `HandleKey` call, so both a command's availability check and its body can read it. If key handling nests, it returns the innermost call's window and restores the outer one when that call returns, including by an exception. Once every such call has returned it is `NoWindow`. The accessor doesn't know how a command was started. A command run by name, from a menu or from a script sees `NoWindow` only while no registry `HandleKey` call is active. If it runs synchronously inside one, for example because a key's command runs another command by name, it sees that call's window. `routeShortcut` should use its event's window, not this accessor: outside a registry call the accessor returns `NoWindow`, and a route callback nested inside an outer registry call sees the outer window. Read it synchronously; don't keep it for queued work.

# Transition hooks

`DockOptions::mayTransition` is an optional synchronous check before any change that takes pane content out of its host or moves it to another host. It runs on the UI thread before the layout, undo history, native hosts or pane content change, so the app can still read and validate the attached controls. Return false to refuse; nothing changes and the operation returns false. `transitionFinished` runs once after each approved transition. With both unset, no transition is described and every path behaves as before.

`DockTransition` (`DockTransition.h`) describes the change:

| Field | Meaning |
| --- | --- |
| `kind` | `Start`, `Change` (operations and commands), `Drag`, `SlideOut`, `Activate` (another tab shown in a docked group), `Apply` (`ApplyLayout`), `Undo`, `Redo`, `Rebuild` (an appearance change), `MainClose` or `Retire` (`RetirePane` on an open pane). |
| `canRefuse` | False only for the first `Start` and for `MainClose`; the answer is ignored. |
| `rebuild` | True when every shown pane's content is removed and attached again, also in the same host. False only for `Activate`, which swaps one group's content. |
| `before`, `after` | Copies of the layout before and after. |
| `slidOutBefore`, `slidOutAfter` | The slid-out pane before and after; the layout doesn't record it. |
| `panes` | Each affected pane with its `from` and `to` windows, `shownBefore` (its content is attached now) and `shownAfter`. `HostChanges()` and `Leaves()` summarize them. When `rebuild` is false, only panes whose content goes in or out are listed. |
| `retired` | For `Retire`, the pane being taken out for good. It isn't in `panes`; every other pane is. Empty for every other kind. |
| `hostsAdded`, `hostsRemoved`, `hostsPlaced` | Windows whose native host is created, destroyed, or moved to its saved placement. |

Hosts are identified by `WindowId`. A host lives as long as its window stays in the layout, so a pane whose `from` and `to` match stays in the same native window, even when `rebuild` is true. Use `HostChanges()` or `hostsRemoved` to detect a real host change; a same-host rebuild isn't one. `Leaves()` is true when content shown now stops showing or moves to another host. `PaneSpec::mayClose` is still asked first for a user close and isn't a substitute for this check; the transition is checked when the close is carried out.

A refusal leaves the following:

| Path | Result of a refusal |
| --- | --- |
| Operations and commands (`ClosePane`, `FloatPane`, `CollapseGroup`, layout changes, and others) | Return false. Commands report their ordinary failure text; the app explains its own refusal. |
| `ActivatePane`, `FocusPane`, pressing a tab | The previous tab stays. A refused tab press doesn't start a drag. |
| `ShowSlideOut`, `HideSlideOut` | The slide-out stays as it was. |
| `ApplyLayout` | Returns an empty list. |
| `Undo`, `Redo` | Return false without an announcement; history is unchanged. |
| Pointer tear-off | No tear-off. |
| Docking a dragged window at a guide, canceling a tear-off | The window stays floating where it was released, and its placement is recorded. A torn-off pane is reported as a float gesture. |
| Appearance rebuild | The current visual tree stays. The new values are stored and the next rebuild uses them; `SetAppearance(GetAppearance())` retries. |
| `Start` on a running manager | Nothing changes. |
| `RetirePane` | Returns `Refused`. The layout, history, focus and every other pane stay as they were; the pane stays withdrawn (see "Retiring a dynamic pane"). |

The first `Start` has no content to keep. `MainClose` follows `mainWindowMayClose`, which is where the app finishes pending edits before it approves the close.

`transitionFinished` runs after the new hosts and content are in place and before the operation focuses a pane, announces the change or reports a gesture. Its outcome is `Completed`; `RolledBack` when preparing a new host failed and the layout, history and content are as before; or `Incomplete` when installing hosts or content failed after the layout was committed. Drops, slide-outs and rebuilds commit their layout before preparing hosts, as they did before, so a host failure there is `Incomplete`. An exception from a `Completed` finish propagates. During a failure, a finish exception is logged and the original error propagates.

Both callbacks run while the transition is in progress. They must not change the layout, call operations or destroy the manager. Operations, `ApplyLayout`, `Undo` and `Redo` called from either one throw `E_ILLEGAL_METHOD_CALL`, as they already did during a rebuild. Tab, slide-out, drop and appearance-rebuild transitions started from either one are refused. Queue follow-up work, such as focus or restoring a presentation, on the dispatcher.

The destructor isn't a transition; it detaches content as described under hosting. Splitter moves don't detach content and aren't transitions.

`DockOptions::normalPlacement(window, measured)` is optional. The manager calls it wherever it records a host's on-screen placement in the layout: `Snapshot` (and so saved layouts and the undo point that `ApplyLayout` adds), the end of a native move or resize, and a dragged window that stays floating. Return the app's remembered normal placement while a full-screen or other presenter owns the window's rectangle, or nullopt to keep the measured placement. The library doesn't record placement on presenter changes; `AppWindow.Changed` updates only the caption glyph and the minimized state. The callback must not change the layout or destroy the manager.

# Retiring a dynamic pane

An app that makes panes while it runs, such as one editor for each open document, can take one out for good when the thing it shows is deleted. Closing it isn't enough: `RegisterPane` with the same id keeps the cached content, and a closed pane stays in the closed panes' places and in undo and redo, so the pane menu, `OpenPane` or an undo could show the old content again. `RetirePane` removes it. It's opt-in; panes that are never retired behave as before.

`DockManager::Registration(pane)` returns a `docking::PaneRegistration` (`model\PaneRegistrations.h`): the pane's id, its registration number and its opening number. Each `RegisterPane` call makes a new registration number. A layout change that opens the pane when it wasn't open makes a new opening number, which becomes current only when that change can no longer roll back; moving the pane doesn't change it. A pane that hasn't been opened since it was registered has opening 0. The numbers are never 0 otherwise and never reused in the process. A handle means something only to the manager that returned it: keep the manager with it, take it after the opening the app means, and don't build one from an id.

`RetirePane(registration, ready)` takes that registration out once the app has finished with the pane's content: it has saved or dropped the pane's input and retired anything bound to it. It returns a `PaneRetirement`:

| Result | Meaning | What the app does |
| --- | --- | --- |
| `Retired` | The registration, its spec and its cached content are gone. The pane is out of the layout, the closed panes' places, the slide-out, focus and recent-pane records, and every undo and redo layout; the steps themselves stay, in order. `PanesRegistered` handlers have run. | Save the layout if it keeps one. The id can be registered again as a new pane. |
| `Stale` | The handle isn't the pane's registration and opening now: the id was registered again, closed and opened again, already retired, or the handle came from another manager. Nothing changed. | Don't retry with that handle. |
| `Busy` | Work that can't be interrupted is running: a layout change or transition, a tab or window drag that holds the pointer or moves a window, a keyboard move, the window switcher, a close question that hasn't finished, a native move or resize, a call into the app, or a queued step of one of them. | Retry from `ready`. |
| `Refused` | `mayTransition` refused the `Retire` transition. Nothing else changed. | Report it; don't retry in a loop. |
| `Failed` | Preparing the change failed and rolled back. The error went to `reportError`. | Report it. |
| `Incomplete` | The pane is retired, as for `Retired`, but building the windows again failed. The error went to `reportError`, and `PanesRegistered` handlers have run. | Treat the pane as retired. |

`RetirePane` doesn't throw. Its errors, and those of `ready` callbacks and of `PanesRegistered` handlers it runs, are logged and passed to `DockOptions::reportError`. `Failed` comes only before the pane is gone; once it's gone, an error doesn't change that, and the result is `Retired`, or `Incomplete` when the windows weren't built again.

## Withdrawn panes

A matching handle withdraws the registration as soon as `RetirePane` is called, whatever it returns. A withdrawn pane stays withdrawn until a later `RetirePane` with the same handle returns `Retired` or `Incomplete`:

- It can't open. `OpenPane` and `OpenPaneBeside` return false for it, and so do the menus and commands that use them; a menu built before the withdrawal can still list it, but choosing it opens nothing. A layout from `Start`, `ApplyLayout`, undo or redo loses it when it isn't open now; every other pane in that layout is unchanged.
- `RegisterPane` with its id throws `winrt::hresult_illegal_state_change` and changes nothing, so its spec and content can't be replaced.
- Its content isn't made again, and its cached content is given only to a host it's already in. When a layout change that opens the pane is running as it's withdrawn, including one whose preparation calls the app that retires it, the change goes ahead, but the pane's body stays empty and its cached content isn't handed to any host, before or after the change is published.
- While it's open it can still move with other changes, and their transitions list it as usual. The app should leave nothing usable in it: remove the retired content from the container it gave the pane, and skip only that pane's entry in its transition checks while it waits. Every other pane's checks stay.
- The handle keeps matching, also after a running change gives the pane a new opening, so the retry can finish it. A newer registration of the id can't exist until then.

## Busy and ready

`ready` is optional. When the result is `Busy`, the manager keeps it and calls it once, from the UI thread's dispatcher, after the last work that made the call `Busy` has finished, including steps that work queued. A close question finishes when its done or close action has run, not when the app answers it. Each check calls at most one `ready` callback, so each one sees the manager as the one before it left it. Call `RetirePane` with the same handle from it. Another change can start before then, so the retry can be `Busy` again; pass `ready` again. `ready` isn't called for any other result, or once the manager is destroyed. Don't poll.

A tab or group drag is `Busy` from a press that captures the pointer until its release or lost capture, and a torn-off or moving window until it's dropped. Only a press that captures the pointer reorders tabs or tears a tab or group off. When WinUI doesn't let a tab or group header capture the pointer, the press still activates the tab (and a click on an edge tab still slides its pane out), but it holds nothing and dragging it does nothing; press again to drag. A drag, and each step it queues, acts only on the opening of the pane it pressed. Closing and reopening that pane invalidates the press. Tab reordering also stops without moving a tab if the group's tabs change. This tab-list check covers reordering, not tearing off a pane or group.

## The Retire transition

Retiring a closed pane changes no host and needs no transition. Retiring an open pane is a transition of kind `Retire` (see "Transition hooks"). The pane's `mayClose` isn't asked, and the transition's `retired` field names it but `panes` doesn't list it: the app has finished with it. Every other shown or attached pane is listed as for any rebuild, because all content is detached and the hosts are built again. A floating window left with no panes closes. `canRefuse` is true. As for every transition, `mayTransition` and `transitionFinished` must not destroy the manager.

The handle is checked again after each call into the app and just before the change is final; if it no longer matches, the change rolls back and the result is `Stale`. The pane is gone before `transitionFinished` runs, so a pane the app registers with the same id from then on, including from a `PanesRegistered` handler, is a new registration that nothing in this retirement touches. An exception from `transitionFinished` after a completed change is reported, and the result is still `Retired`. There's no `layoutChanged` callback and no announcement.

If the retired pane had focus, focus goes where `ClosePane` would put it: the tab before it in its group, or else the first group of its window, or of the main window when its window closes. That happens only when nothing in `transitionFinished` moved focus, focused a pane or registered the id again.

## Queued steps

Steps the manager queues for later, such as focusing a pane, showing or hiding a slide-out, reordering a tab, leaving a filled window or running a pane menu item, check that the pane's opening is the one they were queued for. They do nothing once the pane is retired (even if its id is registered again, before or after it's opened), or closed and opened again, or the manager is gone. Registering a live pane's spec again doesn't stop them. A step that focuses a pane's content also checks that the same host still shows it. A tab or edge tab press keeps the opening it pressed, and its release, its tear-off and its slide-out use that one, never the pane the id names by then.

# Destroying the manager

`ReleaseWhenIdle(done)` finishes an explicit shutdown that starts inside the manager's own work, such as `mainWindowClosing`. Call it on the manager's UI thread. The manager keeps `done` and calls it once, later, from the dispatcher, never from inside `ReleaseWhenIdle`. It runs when the manager is in no call into the app and nothing that makes `RetirePane` `Busy` is left: no drag, keyboard move, switcher, close question, transition, rebuild, window move or queued step of one. `done` may destroy the manager. Apart from after an event returns, it is the one place the app may do that.

`ReleaseWhenIdle` changes nothing: no registration, layout, history, host or content, and it starts no retirement and no transition. `RetirePane`'s results and its `ready` callbacks don't change. When both are waiting, the `ready` callbacks run first, one per check, in their order; then the `done` callbacks, oldest first, one per check. So a retirement that was `Busy` gets its retry before shutdown. Work a `ready` callback starts delays `done` until that work ends too.

`done` isn't called once the manager is destroyed. If the dispatcher stops (the thread's message loop ends) before `done` runs, it's dropped. Then destroy the manager from the app's own teardown, outside any call from the manager: with no message loop there are no events, so no manager call is in progress. `ReleaseWhenIdle` never throws. Called off the UI thread, or when it can't keep `done`, it reports the error to the log and `DockOptions::reportError` and drops `done`. An exception from `done` is logged, and reported when the manager is still there.

The manager counts its calls into the app separately from the work that makes `RetirePane` `Busy`, so a `RetirePane` called from one of them answers as before. A call into the app that runs a nested message loop, such as a modal dialog, delays `done` until it returns. These calls are counted: `PanesRegistered`, `AppearanceChanged` and `PaneTitleChanged` handlers, `ready` and `done`, a pane's `create` (counted until `ContentFor` returns), `usesEscape` and `defaultPlace`, `layoutChanged`, `windowPlacesReset`, `lockChanged`, `defaultLayout`, `mainWindowMayClose`, `mainTitleContent`, `mainTitleTrailingContent`, `floatingTitleContent` and `attachHostAppearance` (counted while the manager makes a host), `recordUndo`, the appearance applier, `TrackSplitter` callbacks, `contentMinHeight`, `reportError`, `routeShortcut`, and the command registry's key handling, command starts and reports. These are covered by the work that makes `RetirePane` `Busy` instead: `mayTransition` and `transitionFinished`, `mainWindowClosing` (to the end of the main window's close), `normalPlacement`, `mayClose` questions and `AskPanesMayClose`'s `done`, and the `ChangeLayout` operation. The cleanup returned by `attachHostAppearance` runs while a host is taken down, which happens in a rebuild or in the manager's destructor. It is not counted, and it must not run a nested message loop.

# Headerless pane menus

A `headerless` pane without a tab row still has a pane menu. A context request on its group opens that menu unless a child already handled the request. This includes right-click, press-and-hold and Shift+F10. Alt+Minus also opens it. A right-click or press-and-hold opens the menu where the pointer is, as it does on a tab; Shift+F10, the Menu key and Alt+Minus open it at the top of the pane. An app control that opens a pane's menu itself, such as a grip, can pass `ShowPaneMenu` the control and the point from `ContextRequestedEventArgs::TryGetPosition` to do the same. The menu uses the normal Float command and respects `canClose`. Ordinary panes move alone. An owner with explicit move-unit attachments moves those attachments too.

# Where floating windows open

A pane remembers where its floating window was when it leaves one: when it docks, closes, or moves into another window. `Layout::lastFloating` keeps that placement by pane id. **Float**, **Float group**, **New window** and a tear-off use it for the new window:

- **A remembered window still on its monitor** comes back where it was, at the same size, fitted on the screen. It isn't maximized, even if it was.
- **A remembered window whose monitor is gone** comes back at the same size to the eye, near the pane. A tear-off always works this way, because its window follows the pointer. It only gets smaller to fit the screen, and it's never so small that the pointer, which holds it 90 effective pixels along its title bar, is off it: at least 180 effective pixels wide and twice the title bar's height.
- **A pane that hasn't floated** starts at the size it asks for, in effective pixels, best first:
  - `PaneSpec::floatContentSize`: the size of its content alone in the window, such as a toolbar's controls on one row. The manager adds the gap around the dock area on each side (`paneSpacing`), the title bar, and the frame Windows draws around the client area, measured on the window the pane is in now. The Sequencer's toolbar uses it for a long, narrow window that fits it.
  - `PaneSpec::floatWidth` and `floatHeight`, when the pane sets both. For a pane with `moveUnitMembers`, that's the size of the window that holds its whole unit. Settings sets it to `SettingsHost::width` and `height`.
  - `PaneSpec::floatAtDockedSize`: the size of its docked group with the frame around it (the title bar takes the tab row's place), never smaller than `DockOptions::floatWidth` and `floatHeight`. A collapsed pane has no docked size, so it uses those. The Sequencer's Arrangement uses it.
- **Otherwise** nothing changes: `DockOptions::floatWidth` and `floatHeight` for a single pane or group from the menu, and the docked shape for a move unit or a tear-off.

A group uses its showing pane's memory and sizes. Choosing **Float** for a pane that's already alone in its floating window, or for a group that's a floating window's whole tree, moves that window as before. `window.float` and `window.floatGroup` with `At` and `Size` go exactly where they're told. `RecommendedFloatSize` (Geometry.h) works out the size from what the pane asks for, so it can be tested without windows.

Undo, redo, `ApplyLayout` and resetting the layout don't bring back an older memory: a commit keeps every memory the manager has and only adds to it, so a pane's memory changes only when it leaves a floating window again, or when **Reset window positions and sizes** empties it. Dragging a floating window onto a guide remembers where the window rested before the drag, not where it was dropped. A torn-off window that's docked or put back with Esc never rested, so it isn't remembered. `LayoutStore::SaveLast` saves the memory in the optional JSON `lastFloating` array; `Save` leaves it out of named layouts. `Forget` and `Reconcile` remove retired and unknown ids.

### Resetting window positions and sizes

`DockManager::ResetWindowPlacements()` gets back a window that's off the screen, minimized where it can't be reached, or too big to use. The `window.resetPlacements` command (**Reset window positions and sizes**, line name `ResetWindowPositionsAndSizes`) runs it. It doesn't change where any pane is: docked panes stay docked, floating panes stay in their windows, and closed panes stay closed.

- **It forgets where windows were.** `Layout::ResetWindowPlaces` empties `lastFloating` and gives every window a new place: the main window, each open floating window, and the window each closed pane opens in again (`ClosedHint::floating`), once for all the panes closed from one window. A pane closed from a window that's still open gets that window's new place. Every undo and redo step gets the same (`LayoutHistory::ResetWindowPlaces`), so neither puts a window back where it was lost. Window names and pins stay, and named layouts aren't touched.
- **It brings every window back now.** Each window is restored, not minimized or maximized, without taking the focus. The main window is 1440 by 900 effective pixels in the middle of the primary monitor's work area, as on its first run. Each floating window gets the size its pane recommends, leaving out its docked size: `PaneSpec::floatContentSize`, else `floatWidth` and `floatHeight`. A window holding a move unit gets its owner's size. A window holding several other panes, or a pane that recommends nothing, gets `DockOptions::floatWidth` and `floatHeight`. It's centered on the primary monitor too, each one a title bar's height lower and further right than the one before, and the floating windows go above the main window, the biggest lowest, so every one shows. A floating window the main window hid when it was minimized shows again. `ResetPlacement` (Geometry.h) works out each place, wholly inside the work area, so it can be tested without windows.
- **It leaves some windows alone.** A window that another presenter owns, such as one in full screen, stays as it is, and goes where that presenter puts it when it leaves full screen. Outside windows (`IOutsideWindows`) don't move.
- **It isn't a layout change.** There's nothing to undo, and the command history records one command. It announces "Window positions and sizes reset", then calls `layoutChanged`, so the app saves the last arrangement, and then `DockOptions::windowPlacesReset`, where the app can forget places it keeps itself, such as the main window's place from its last run. Neither callback may change the layout or destroy the manager. It returns false, and the command fails with nothing changed, before `Start`, while a layout change, a drag, a keyboard move or a native move or resize is running, or while a window is closing.

It has no default key, like resetting the layout. List it in a menu and in the command palette; users can give it a key in Keyboard shortcuts.

### Moving associated panes

Set `PaneSpec::moveUnitMembers` on an owner pane to the exact IDs eligible to attach to it. The default is empty. The model stores actual attachments separately in `Layout::moveUnits`; sharing a window, a tab group or an ID prefix is not an attachment. `AttachToMoveUnit` attaches a registered eligible pane in the owner's host. Moving the owner includes its open attachments, including collapsed pages. Moving a member or page group without its owner detaches that selection, even within the same window. A center drop back into a group with one unambiguous owner reattaches eligible members only. Unrelated tabs stay unrelated.

A Center drop is refused when every moving pane is already in the target group; it does not reorder tabs or change attachments. Dragging an ordinary floating root group moves its existing window, including collapsed groups, without a layout change. A move-unit drag reuses its window only when all panes in that window move with the selection. When a drag moves an existing window like this, Esc before the button comes up puts the window back where it was, at the same size. Once it's back, the manager announces that the move was canceled. Nothing else changes: there's no undo step, the float memory stays as it was, and `layoutChanged` isn't called. If the manager can't read where the window is when the drag starts, it doesn't move the window, so Esc always has a place to put it back.

Attachments are part of layout copies, layout history and the optional JSON `moveUnits` array: `[{"owner":"settings:tree","members":["settings:appearance.style"]}]`. Keep an empty entry after detaching all members; otherwise a later load could mistake the layout for an older file. Definitions come from registrations, not the file. Wrong types, duplicate ownership, cycles and open members in different hosts are refused. Forget and Reconcile remove retired or unknown IDs.

Older layouts without an entry are adopted only when the owner is alone in its group in a dedicated floating host, with at most one other group, and every other open pane is an explicitly eligible member. This also covers a collapsed page group. An undecided closed owner stays undecided until it opens; a saved empty entry remains a decision. Main-window layouts, mixed tabs and separate page groups remain independent; loading never resets or rearranges them. Closed pages are not adopted by loading.

Closing a Settings page ends its separation. When explicitly opened again, it joins an attached page group (a visible one first, otherwise a collapsed one, which expands) or gets a group to the right of navigation, never a tab in navigation's own group. Navigation reopens in its saved place if needed, or expands if collapsed. Still-open independent pages and foreign panes stay where they are. Area switches, direct Settings requests and generic pane opening use this policy. A Dock command with a chosen, open destination overrides it: the closed page goes where it was told, follows the usual move rules (it detaches, and a center drop into an attached page group joins that group), and is not silently redirected. Undo and saved layouts still restore their recorded placements and attachments.

A separate Settings page doesn't wait to be opened again. When the user closes it while navigation is open, not collapsed, and showing the page's area, it goes back by the same policy in the same change as the close, and the page group keeps showing the tab it showed. Otherwise it stays closed until its area is picked or it's opened again. A page closed while attached stays closed, and closing Settings closes everything in it. The window the page left is remembered (`Layout::lastFloating`), so floating the page again puts it back there.

Settings pages opt into `PaneSpec::preferDefaultPlace`. For closed panes only, `OpenPane`, and `OpenPaneBeside` when its target is missing or is the pane itself, use the default-placement callback instead of a hint. A valid explicit target still decides where the pane goes. A false callback result refuses the candidate change. The callback may already have changed the candidate layout when it returns false or throws, and `Layout::Open` doesn't undo that, so a caller must discard the candidate, as `DockManager` does by editing a copy. This lets Settings reopen navigation and place its requested page in one layout-history change. The callback runs under the existing app-call guard. The default is false: other panes retain their saved-place and explicit-target behavior, and open panes still move normally.

Settings pages also set `PaneSpec::returnOnClose`. `ClosePane`, `CloseOtherTabs`, `CloseGroup` and `CloseFloatingWindow`, which every close button, menu item and close command uses, call it for each pane that closed, in the same layout-history change, on a copy of the layout without the pane (`ReturnClosedPanes`). The copy replaces the layout only when the callback returns true and the pane is open in it, so a false result or an exception leaves just the close; an exception is logged. The callback runs under the existing app-call guard. The announcement then says where the pane went, such as "Clock and sync went back to the Settings window". The app's own `Layout::Close` calls, such as an area switch closing pages, and `RetirePane` don't call it. Unset, the default, closing closes.

# Content minimum heights

`PaneSpec::contentMinHeight` gives the least height a pane's content needs, in effective pixels, so a split doesn't make its group shorter while there's room. It's the content's own height, such as its wrapped tool rows plus the smallest useful editing area and a scrollbar. It never includes the docking library's chrome: the manager adds the tab row the group shows, once.

- Unset, a group needs what it does today: its tab row plus room for its content at its density, and at least 60 epx. With it set, a docked group in a split needs the larger of that and its tab row plus the largest content minimum among all its tabs, shown or not. A headerless pane alone in its group has no tab row to add.
- Splits add their children's minimums along the split, with the gap between each two, and take the largest across it. Bars (`PaneSpec::bar`) keep their Auto size and follow their content. Height only: widths, floating windows and the main window's size don't change.
- It's a minimum the splits keep while there's room, not a floor. When a window is too small for every group's minimum, they shrink together in proportion to their minimums, and the content is cut off as it is today. There's no scrolling and no smallest window size.
- The manager calls it on the UI thread, through its counted app calls, for each tab of each docked group in a split. It does so when it builds a window, and when it refits after `ContentMinimumChanged`. It never calls it from a resize. The pane may not have its content yet, or may not be shown, so return a value the pane keeps, such as a measured desired height, not the current `ActualHeight`. Keep it cheap. Don't create content, change the layout, run a nested message loop or call the manager. A `ContentMinimumChanged` call from inside it is ignored, because the value being read is current, and is reported once for that pane.
- A value outside 0 to `MaxContentMinimumHeight` (100,000 epx, in `Splitters.h`) or that isn't a number, or an exception, goes to the log and to `DockOptions::reportError`, once until that pane gives a usable value again. Until then the pane counts as unset, so its group uses the generic minimum.
- These problems are traced when found, but go to `reportError` later, from the manager's idle check, once no rebuild, transition, held work or reading is running. While the minimums are read, the manager is in the middle of its layout, and `reportError` may change the layout or run a nested message loop. They're reported before any `ready` or `done` callback that's waiting, and dropped if the manager is destroyed first.

Call `DockManager::ContentMinimumChanged(pane)` when the value changes, for example after a toolbar wraps onto another row or the pane's density changes. It marks one reading as waiting, however many calls come, and notes the manager's idle check, the same dispatcher check that runs `RetirePane`'s `ready` and `ReleaseWhenIdle`'s `done` callbacks. The check takes the reading once no rebuild or transition is running. While one runs, the reading stays waiting and nothing is posted again; the end of the rebuild or transition checks it. The reading has a check of its own, before any `ready` or `done` callback, which keep their order and their one-per-check rule. It reads every docked group's minimums again, with the same calculation a build uses, and refits only the splits whose minimums changed. It doesn't rebuild or create content, or change weights, the layout, undo history or `layoutChanged`, and `RetirePane`'s answers don't change. It's safe to call from `SizeChanged`, including a bar's. A value that hasn't changed lays nothing out again, so a pane that reports a measured desired height can't start a resize loop; a value that follows the pane's current size can. An id that isn't registered, or was retired, is ignored. A registered pane that isn't shown is read when it's shown. The waiting reading is dropped if the manager is destroyed first. It never throws. On the UI thread, an error goes to the log and to `DockOptions::reportError`, including a dispatcher that won't take the check, such as one shutting down; then the splits keep the minimums they have until the next rebuild. Called off the UI thread, it does nothing and is only logged: it doesn't call `reportError`, which belongs to the UI thread.

Group and split minimums are never more than `MaxNodeMinimum` (10,000,000 epx), so the sizes the splits give their children are always finite numbers.

# Saving the last layout

`LayoutStore::SaveLast` replaces the last-arrangement file in the user folder. `LoadLast` returns nothing whenever it can't use that file, whatever the reason. To tell the reasons apart, call `LayoutStore::ReadLast` at startup. It returns a `LastLayout` whose `status` is one of these:

| Status | Meaning |
|---|---|
| `Missing` | Windows reported that the file or its folder isn't there. |
| `Loaded` | `layout` holds the arrangement. |
| `Unreadable` | The file couldn't be opened or read: access denied, a sharing violation, a folder with the file's name, an I/O error, a file too large to read, or any other open failure. |
| `Invalid` | The file was read but isn't a layout: it's empty, isn't UTF-8 or JSON, has no numeric `format` or one less than 1, or its layout is rejected. |
| `Unsupported` | Its `format` is newer than `LayoutFormat`, for example a file a later version wrote. |

Turn on automatic last-layout saves only after `Missing` or `Loaded`. After `Unreadable`, `Invalid` or `Unsupported`, start from the default layout and don't call `SaveLast` for the rest of that run, so the file stays as it is. `ReadLast` never changes or deletes the file. Its status is a snapshot from when it ran; it doesn't follow later changes to the file. `error` says why the file wasn't used, for logs.

A damaged layout file is never used and never stops the others. `FromJson` returns nothing, with a reason, for a value of the wrong JSON type anywhere in the file, rather than throwing. `List` leaves such a file out, and `Load` and `Rename` return nothing with that reason. A number too large or too small for the whole number it's read as, such as a tab index or `order`, takes that type's nearest limit.

# Deferred window checks

The routing unit tests cover unset and custom policy, key direction and modifiers, floating-window identity, held-key release and Escape precedence. The transition unit tests cover the gate's order, refusal, failure outcomes and reentrancy, and the description of hosts and shown panes. The model tests cover registration and opening numbers, stale handles, withdrawal, withheld content, and removing a pane from layouts and history. The file tests cover each last-layout load status, and wrong-typed and out-of-range values in layout files. Window behavior needs a live WinUI check. These checks are not claimed as passed by a compile:

- Compare the supplied window and main host HWNDs; starting docking must not create another main window. Float a pane and confirm only that floating window is new.
- Accept a valid `mainContentHost` at the app's actual construction point. Check before load and template application when a ContentControl or another templated parent is involved; its visual parent chain may not exist yet.
- Keep a resource, sibling and full-client overlay outside `mainContentHost`; confirm all survive layout changes, floating and teardown.
- Cancel close, then allow it; confirm one save question, no floating-window close on Cancel, and one shutdown callback after approval.
- Give a pane a `contentMinHeight` larger than the generic minimum. Drag the splitter beside it, resize the window, and wrap its tool rows then call `ContentMinimumChanged`. Check that its group keeps that height while there's room, that the other panes give way, and that in a window too small for every minimum all groups shrink together.
- Destroy the manager while keeping the supplied window alive. Resize, activate and close that window, drain queued callbacks, and reuse the app's menu in a new host. Check that no old host handler or native child subclass runs.
- Destroy a host before its first activation callback or delayed picture resize completes. Also reject an invalid content host and verify the original window content remains intact.
- In main and floating panes, check control-local hold/release, popup and editor Escape, pane-content Escape, filled-window restoration, keyboard move and the window switcher.
- Press a registry shortcut in the main window and in two floating windows. Check that `KeyWindow()` names the window that received the key in both the command's availability check and its body. Check that it is `NoWindow` when the same command runs from a menu or by name while no key press is being handled, and that it names the key's window when a key's command runs it by name synchronously. Handle another key from inside a command and check that the outer window comes back afterward, also when the inner command throws.
- With no appearance attachment, compare native backdrops, pane fills and reset commands with the previous behavior.
- Attach app appearance to main and floating hosts. Check the first visible frame, theme and high-contrast changes, density changes and pane rebuilding; none may cover or replace the app's fills or native backdrop.
- Cancel closing and confirm the attachment remains live. Then close or detach and confirm cleanup runs once before native teardown. Also throw during attachment and after it returns, and confirm partial work is undone, a new window does not remain open, and a borrowed window remains usable.
- Fail the second floating attachment in a multi-window layout. Check that the first staged window closes, old pane bodies and focus remain usable, history is unchanged, and retry succeeds. Repeat for a Float command, pointer tear-off, Undo and Redo.
- Fail a pane factory or window show after attachment succeeds. Check that the error is reported, the new layout and history remain in place, and the synchronization flag clears. Then undo or retry. Separately fail a floating close during main shutdown and confirm teardown continues; a failure before shutdown must clear the accepted-close flag.
- Exercise `CloseApprovedMain()` directly, as the failed `PostMessageW` fallback does. Check one shutdown callback, one cleanup per host, no second approval question and no live floating windows afterward.
- Retain a floating WinUI Window object, destroy the manager and check that its native window is closed. Keep the borrowed main alive and create a fresh manager there.
- Invoke appearance commands by ID and line-name alias. Backdrop changes must be unavailable; All must still reset library-only controls without changing the app's background.
- Inspect the Settings and Shortcuts views with a UI Automation tool, docked and floating. Check that every id listed under "AutomationIds" in the README is present with a name. Scroll, search and filter the trees until their items are reused, and rebuild both views; each area and command item must keep its own id, and a shortcuts group row must have none.
- With no transition hooks, repeat layout commands, drags, tab changes, slide-outs, appearance rebuilds, undo/redo and closing, and compare them with the previous behavior.
- With transition hooks, refuse each path in the refusal table while a pane holds unsaved input. Check that the input control stays attached with its value and focus, nothing is announced, and history is unchanged. Approve each one and check that the finish arrives once, after the new hosts show and before focus moves.
- Check the description against what changes on screen: a same-host appearance rebuild, a tab change, a slide-out, floating and docking a pane, closing a floating window's last pane, and `ApplyLayout` with moved windows.
- Fail a floating host during a transition and check the `RolledBack` or `Incomplete` outcome.
- Put a floating window in full screen with `normalPlacement` returning its remembered bounds. Save a layout, move and resize it, then check that the saved and restored placement is the normal one.
- Right-click a tab, an edge tab and a headerless pane, docked and floating, near each corner of a large pane. Check that the menu opens at the pointer. Press Shift+F10 and Alt+Minus with focus in the same places and check that the menu opens at the tab or the top of the pane.
- Float a pane docked along the side of the main window, then move and resize its window, dock it with the menu, and float it again. Check that it comes back where it was, at the same size. Repeat by dragging the window onto a guide; it must come back where it rested, not where it was dropped. Tear its tab off and check the window has the remembered size under the pointer. Restart the app and check the memory is kept. Disconnect that window's monitor and check only the size comes back. Float docked Settings that has never floated and check it opens at its own size, not the docked shape.
- Drag one floating window mostly off the screen, minimize another, and maximize the main window. Run **Reset window positions and sizes** from a menu, then again from the command palette. Check that every window is restored and wholly on the primary monitor at its usual size, every title bar shows, no pane moved, and focus stayed where it was. Check that Undo layout change doesn't bring an old place back, that floating a pane that floated before opens at its usual size, and that a restart keeps the new places. Repeat with a window in full screen and check it stays in full screen.
- With Settings floating, a page beside navigation and another page floating on its own, drag the navigation grip until Settings jumps under the pointer. Keep holding the button, press Esc, then let go. Check that Settings stops following the pointer and goes straight back where it was, at the same size and with the same pages; that the separate page's window doesn't move; and that undo, the float memory and the saved layout don't change. Repeat with the group header of an ordinary floating window, and after dragging onto a monitor with a different scale.
- Retire a docked, a floating, a slid-out and a closed pane, each with focus and without. Check that the pane can't come back from the pane menu, the window switcher, `OpenPane`, undo, redo or a loaded layout; that undo and redo still step through the other panes' changes; that focus lands as described; and that the `Retire` transition lists every other shown pane once.
- Call `RetirePane` during a drag, a keyboard move, the window switcher, a pending `mayClose` answer, a native move and a `transitionFinished` callback. Check `Busy`, that the pane can't open or be registered again while it waits, and that `ready` runs once, after that work and its queued steps finish. Refuse the transition and fail a host, and check `Refused`, `Failed` and `Incomplete` with unrelated placement, history, focus and input unchanged.
- Retire a pane of a group while another of its tabs is dragged along the tab row. Check `Busy` until the release or lost capture, then `ready`. With a press the tab didn't capture, check that dragging does nothing and the tab is still activated, and that retiring the pressed pane and registering and opening its id again before the release doesn't let the release, a move or an edge tab click act on the new pane.
- Retire a pane while a change that opens it is being prepared, and register a new pane with the same id from `transitionFinished` and from a `PanesRegistered` handler. Check that the old content is never shown again and that queued focus, slide-out and menu steps from the old pane don't act on the new one.
