# Docking

A docking and window library for WinUI 3 apps, written in C++/WinRT. It gives an app panes in the style of Visual Studio: any pane can be pulled into its own window, docked anywhere, stacked into tabs, resized, collapsed to a window's edge, pinned on top, and moved to another monitor. All of this works from the keyboard as well as the mouse, and screen readers can read all of it.

## What's here

| Folder | Library | Namespace | What it is |
|---|---|---|---|
| `src\model` | DockingModel | `docking` | The dock model, layout files, the layout store, and appearance settings. Plain C++, no WinUI, so unit tests can use it. |
| `src\view` | DockingView | `docking::ui` | The WinUI 3 windows, groups, tabs, splitters, drag and drop, dock guides, keyboard, and screen reader support. |
| `src\shortcuts` | ShortcutsView | `commandkit::ui` | A view of an app's commands and their keyboard shortcuts, with search, conflicts, and key capture for new shortcuts. An optional policy (`ShortcutsPolicy.h`) keeps some commands' shortcuts as they are and refuses keys a command can't have. |
| `src\settings` | SettingsModel, SettingsView | `settingskit`, `settingskit::ui` | A searchable settings window (a tree of areas and tabs) on top of an app's settings catalog and store. |
| `src\tests` | DockingTests | (test classes) | Unit tests (TAEF) for the model, appearance, and the libraries' XAML styles. |

Commands and keyboard shortcuts come from CommandKit, which these libraries depend on.

## Using it

An app imports `CommandKit.props` and `Windowing.props`, adds the include folders it needs (`$(CommandKitIncludeDir)`, `$(DockingModelIncludeDir)`, `$(DockingViewIncludeDir)`, and so on), and links `DockingView.lib`, `DockingModel.lib`, and `CommandKit.lib`, plus `d2d1.lib`, `comctl32.lib`, `shcore.lib`, and `dwmapi.lib`. The app's manifest needs the Common Controls 6 dependency. The projects find each other through a `SharedComponents.props` file in a folder above them, which sets `CommandKitProps` and `WindowingProps` to the paths of the two props files.

Before it builds any window, the app calls `commandkit::strings::UseAppResources()` once, so the libraries read their text from the app's resources (see "Text" below).

The app describes each pane with a `docking::ui::PaneSpec` (an ID, a title, a glyph, a function that makes its content, and optional hooks), registers them with a `DockManager`, and starts it with a layout:

```cpp
docking::ui::DockOptions options;
options.appName = L"Contoso Editor";
options.commands = &commands;                      // a commandkit::CommandRegistry
options.defaultLayout = [] { return MakeDefaultLayout(); };

docking::ui::DockManager dock(std::move(options));

docking::ui::PaneSpec explorer;
explorer.id = L"explorer";
explorer.title = L"Explorer";
explorer.create = [] { return MakeExplorerContent(); };
dock.RegisterPane(std::move(explorer));

dock.Start(MakeDefaultLayout());
```

- `OpenPaneBeside(pane, target, side, share)` opens a pane beside another one instead of as a tab with it. It runs the same command a drag does, so it can be undone and is recorded in the command history.
- `PaneSpec::mayClose` is asked before the user closes a pane in any way (its tab, the keyboard, a menu, its group or window). Call `answer(true)` to let it close, or `answer(false)` to keep it open, now or later, on the UI thread. `DockOptions::mainWindowMayClose`, `AskPanesMayClose`, and `CloseMain` do the same for the main window.
- `SetPaneTitle` and `SetPaneTooltip` change a pane's title and tooltip everywhere they're shown, including what screen readers say.
- Outside windows: windows the library doesn't draw, such as windows that belong to other processes, can be listed through `DockOptions::outside` (`IOutsideWindows`). They show in the window switcher, can be pinned on top, and are placed by layouts, but never dock.

## Appearance

`docking::Appearance` (`model\Appearance.h`) holds fonts for each place, one corner radius, the gap between panes and what shows through it, density, and per-pane overrides. `DockManager::SetAppearance` applies them live, and `AppearanceFile` (`view\AppearanceFile.h`) reads and saves them as JSON, keeping fields it doesn't know.

- Density: Max, Compact (the default), Standard, or Touch. With `touchInTabletPosture`, Touch is shown while the PC is in tablet posture.
- Backdrop: Theme, Color, Picture (blurred and dimmed; fill, fit, tile, or center), Mica, or Acrylic. Acrylic is offered in the backdrop command and the appearance menu only when the app sets `DockOptions::offerAcrylic`; a saved appearance that names it shows it either way. High contrast always shows the theme.
- Every appearance setting is also a command (`appearance.density`, `appearance.backdrop`, `appearance.font`, and so on), so it can be run from a command line or a script, is recorded in the history, and can be undone through `DockOptions::recordUndo`.
- Other libraries read the resolved values by resource key with a fallback (`model\AppearanceKeys.h`), so they don't need to link this library.

## Text

All user-facing text is in `.resw` files, one per library: `src\view\Strings\en-US\DockingView.resw`, `src\shortcuts\Strings\en-US\ShortcutsView.resw`, and the settings libraries' files. `Windowing.props` adds them to a WinUI app's resource index, where each file is a resource map named after it, and copies them next to every app and test binary for builds without a resource index. An app that calls `UseAppResources()` can turn those loose copies off with `SharedComponentsCopyLooseStrings=false`. Log and trace text isn't localized.

The appearance commands show their choices, labels, and results in the app's language ("Density is now Compact."), but the values they save and take from scripts stay English: the English value (`Compact`) works in every language, as does the translated name. The font places and appearance areas also take their English names ("Window title bars", "Pane spacing") in every language. The model's English words (`DensityWord`, `FontPlaceWord`, and the rest) are the stored values; the names shown for them come from `view\AppearanceNames.h`.

## Building

The projects target x64 and ARM64 with warning level 4, warnings as errors, and C++20. The tests use TAEF from the Windows SDK (`$(WindowsSdkDir)Testing\`); set `TaefRoot` to use another copy.
