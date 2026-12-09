# Hosting an existing window

`DockOptions::mainWindow` optionally supplies the app's existing WinUI Window. The manager borrows it for the main host only. Floating windows still use the library's normal window creation path. Without this option, window creation is unchanged.

`mainContentHost` optionally supplies a Panel inside that window's existing content. The manager adds its root to that panel. It doesn't replace the window's root, resources, siblings or overlays. A panel without a supplied window, a panel outside that window's content, or a window already hosted by this library is an invalid argument. Without a panel, the manager temporarily replaces the supplied window's Content and restores the previous content at teardown.

Create, use and destroy the manager on the window's UI thread. The app keeps the window alive until teardown finishes. Destroying the manager detaches its content and native hooks, revokes its window subscriptions and disables its queued host callbacks. It doesn't close the borrowed window. A retained docking control must not be used after teardown. The app then restores its own custom title bar; WinUI has no getter for the previous title-bar element. The prior extended-content mode, native title-bar height and SystemBackdrop are restored.

The command registry must outlive the manager. Don't invoke its docking commands after the manager is gone; their handlers belong to that manager. Start a new manager with a fresh registry, and finish any pending commands before teardown.

Keep one close decision. Use `mainWindowMayClose` to return false while the app asks about unsaved work. When the answer allows closing, call `CloseMain()`. Save layout and finish shutdown in `mainWindowClosing`. Don't also ask or finalize shutdown from a separate AppWindow.Closing handler. Callbacks must not destroy the manager while it is handling an event. Destroy it after that event returns.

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
