# Hosting an existing window

`DockOptions::mainWindow` optionally supplies the app's existing WinUI Window. The manager borrows it for the main host only. Floating windows still use the library's normal window creation path. Without this option, window creation is unchanged.

`mainContentHost` optionally supplies a Panel inside that window's existing content. The manager adds its root to that panel. It doesn't replace the window's root, resources, siblings or overlays. A panel without a supplied window, a panel outside that window's content, or a window already hosted by this library is an invalid argument. Without a panel, the manager temporarily replaces the supplied window's Content and restores the previous content at teardown.

Create, use and destroy the manager on the window's UI thread. The app keeps the window alive until teardown finishes. Destroying the manager detaches its content and native hooks, revokes its window subscriptions and disables its queued host callbacks. It doesn't close the borrowed window. A retained docking control must not be used after teardown. The app then restores its own custom title bar; WinUI has no getter for the previous title-bar element. The prior extended-content mode and native title-bar height are restored. SystemBackdrop is restored only when the library owns it.

The command registry must outlive the manager. Don't invoke its docking commands after the manager is gone; their handlers belong to that manager. Start a new manager with a fresh registry, and finish any pending commands before teardown.

Destroying the manager closes its own windows, including floats whose WinUI Window objects are still held by the app. It never closes the borrowed main window. Each host disconnects its hooks and releases its appearance before closing an owned window.

Keep one close decision. Use `mainWindowMayClose` to return false while the app asks about unsaved work. When the answer allows closing, call `CloseMain()`. Save layout and finish shutdown in `mainWindowClosing`. Don't also ask or finalize shutdown from a separate AppWindow.Closing handler. Callbacks must not destroy the manager while it is handling an event. Destroy it after that event returns.

# Application-owned appearance

`DockOptions::attachHostAppearance` optionally gives the app ownership of each host's backgrounds and native backdrop. It is called once before the first appearance pass and before the library shows the host. `HostAppearanceTarget` supplies the window ID, main-window flag, WinUI Window, root Grid, title-bar Grid and backdrop-layer Grid. Copy any handles the attachment needs; don't keep a reference to the target argument.

The backdrop layer covers both rows behind the title bar and pane content. It is not the overlay layer. In this mode the root, title bar and pane bodies start clear. The app must provide the appropriate fills, including high contrast, and update them when its settings or the system theme change. The library still handles fonts, density, pane headers, caption geometry and hit testing. Later appearance passes do not clear or restyle the app's layers, install a native backdrop or restore a previous SystemBackdrop.

Return a cleanup function for the attachment. The host takes it without a throwing copy, then calls it once before an accepted main close, a floating close or disconnect, including construction rollback. Ownership is cleared before the call, so reentrant cleanup does not run twice. A cleanup exception is logged and teardown continues. An attachment that throws before returning must unwind its own partial work. Attachment failure aborts host construction; it does not switch to the library's appearance. A newly created window is closed on that failure, and a borrowed window is restored without closing it.

New hosts are prepared before any old pane content is detached or any old host is removed. If an attachment fails, staged windows close, the previous layout and undo/redo history stay in place, and the next layout change can try again. This applies to startup, layout loading, commands, undo/redo and pointer tear-off. Layout changes cannot reenter an active rebuild.

After preparation succeeds, the new layout and history are committed before hosts or pane content change. A later error while building or showing a pane is reported without restoring the old layout alone. Detaching content and removing old hosts log their errors and continue teardown. They cannot leave the remaining hosts paired with a rolled-back layout.

The generic `appearance.backdrop` command is not registered in this mode. `appearance.useDefaults` does not offer or accept Backdrop, including its translated aliases. All resets only the library-owned appearance values. `SetAppearance` and appearance undo retain the existing library backdrop value without applying it to the window. Apps should use their own settings path for the delegated appearance, not an independent `AppearanceFile` or backdrop menu.

# Routing application keys

`DockOptions::routeShortcut` receives a `ShortcutKeyEvent`: the originating `WindowId`, virtual key, all CommandKit modifier flags, down/up direction and, for Escape, its current owner. It runs on the UI thread in both main and floating hosts. It returns one of three values:

| Result | Effect |
| --- | --- |
| `ShortcutRoute::Registry` | Continue normal CommandKit handling. Only key-down dispatches commands. |
| `ShortcutRoute::Handled` | Mark the event handled; don't dispatch it again. |
| `ShortcutRoute::FocusedControl` | Leave the event unhandled for the control; don't run a registry command. |

With no callback, routing is unchanged. Active switcher and keyboard-move modes keep priority. Escape still follows `EscapeRule`: drag, popup, slide-out, editor, pane content and filled-window restoration retain their order. The callback cannot take Escape from those owners. With no Escape owner it can handle the key normally. A non-modifier key-down left to a control keeps its key-up even if a docking mode starts or focus moves to another host before release. Modifier releases retain the docking mode's behavior, so releasing Ctrl still commits the window switcher. Without an active mode, modifier releases still reach the control.

Application focus policy belongs in this callback, not in the library. Don't start a second key dispatcher after returning Handled. Use the same registry for menus, toolbars and shortcuts. The callback must not destroy the manager. A callback exception is logged and leaves the key unhandled without dispatching a registry command.

# Deferred window checks

The routing unit tests cover unset and custom policy, key direction and modifiers, floating-window identity, held-key release and Escape precedence. Window behavior needs a live WinUI check. These checks are not claimed as passed by a compile:

- Compare the supplied window and main host HWNDs; starting docking must not create another main window. Float a pane and confirm only that floating window is new.
- Accept a valid `mainContentHost` at the app's actual construction point. Check before load and template application when a ContentControl or another templated parent is involved; its visual parent chain may not exist yet.
- Keep a resource, sibling and full-client overlay outside `mainContentHost`; confirm all survive layout changes, floating and teardown.
- Cancel close, then allow it; confirm one save question, no floating-window close on Cancel, and one shutdown callback after approval.
- Destroy the manager while keeping the supplied window alive. Resize, activate and close that window, drain queued callbacks, and reuse the app's menu in a new host. Check that no old host handler or native child subclass runs.
- Destroy a host before its first activation callback or delayed picture resize completes. Also reject an invalid content host and verify the original window content remains intact.
- In main and floating panes, check control-local hold/release, popup and editor Escape, pane-content Escape, filled-window restoration, keyboard move and the window switcher.
- With no appearance attachment, compare native backdrops, pane fills and reset commands with the previous behavior.
- Attach app appearance to main and floating hosts. Check the first visible frame, theme and high-contrast changes, density changes and pane rebuilding; none may cover or replace the app's fills or native backdrop.
- Cancel closing and confirm the attachment remains live. Then close or detach and confirm cleanup runs once before native teardown. Also throw during attachment and after it returns, and confirm partial work is undone, a new window does not remain open, and a borrowed window remains usable.
- Fail the second floating attachment in a multi-window layout. Check that the first staged window closes, old pane bodies and focus remain usable, history is unchanged, and retry succeeds. Repeat for a Float command, pointer tear-off, Undo and Redo.
- Fail a pane factory or window show after attachment succeeds. Check that the error is reported, the new layout and history remain in place, and the synchronization flag clears. Then undo or retry. Separately fail a floating close during main shutdown and confirm teardown continues; a failure before shutdown must clear the accepted-close flag.
- Exercise `CloseApprovedMain()` directly, as the failed `PostMessageW` fallback does. Check one shutdown callback, one cleanup per host, no second approval question and no live floating windows afterward.
- Retain a floating WinUI Window object, destroy the manager and check that its native window is closed. Keep the borrowed main alive and create a fresh manager there.
- Invoke appearance commands by ID and line-name alias. Backdrop changes must be unavailable; All must still reset library-only controls without changing the app's background.
