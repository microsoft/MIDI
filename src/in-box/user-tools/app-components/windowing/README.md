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
- A `headerless` pane alone in its group has no tab row. Right-click, press-and-hold, Shift+F10 or Alt+Minus opens its pane menu, including **Float**. A child control that handles the context request keeps its own menu.
- A right-click or press-and-hold on a tab or a headerless pane opens the pane menu where the pointer is. Shift+F10, the Menu key and Alt+Minus open it at the tab, or at a headerless pane's top.
- A pane remembers where its floating window was when it leaves one (`Layout::lastFloating`). **Float**, **Float group**, **New window** and tearing it off with a drag put it back there, at the same size. When that monitor is gone, or the window follows the pointer, only the size comes back. A pane that hasn't floated yet starts at a window that fits `PaneSpec::floatContentSize` (a toolbar on one row, say), else at `PaneSpec::floatWidth` and `floatHeight` when it sets them, else, with `PaneSpec::floatAtDockedSize`, at the size it has docked but never smaller than the usual floating size, and otherwise as before. The memory is kept through undo, redo and switching layouts, and is saved with the last arrangement but not with named layouts.
- **Reset window positions and sizes** (`window.resetPlacements`, or `ResetWindowPlacements()`) gets back a window that's off the screen or out of reach. It forgets where every window was, including `lastFloating`, the places closed panes open in again, and every undo and redo step's, and brings every window back now: restored, the main window at its first-run size in the middle of the primary monitor, and each floating window at the size its pane recommends, a title bar's height apart. Panes stay docked, floating or closed, and named layouts and key changes are kept. It has no default key. `DockOptions::windowPlacesReset` lets the app forget places it keeps itself. See "Resetting window positions and sizes" in `hosting.md`.
- `PaneSpec::returnOnClose` puts a pane back somewhere when the user closes it, in the same undo step, instead of leaving it closed. Settings uses it to put a torn-off page back beside navigation.
- `DockOptions::mainTitleTrailingContent` adds controls at the right of the main title bar, before the lock and pin buttons. The existing title content stays next to the window name.
- Set `DockOptions::fillSingleFloatingTab` to `true` to hide the tab when a pane is alone in a floating window. The window stays the same size, and the pane's menu moves to its title bar. Adding another pane shows the tabs again. **Restore layout** keeps that pane's tab visible the next time it floats alone. **Fill window** turns the automatic behavior back on. The choice is saved with the layout by pane ID, including when the pane is closed. The option defaults to `false` and doesn't change main windows or panes marked `headerless`.
- `DockOptions::floatingWindowNames` names a floating window by the panes in it. A window that holds exactly one of the listed sets of panes, and that nobody has named, shows that name as its title. The MIDI Sequencer uses it to call the window with its Chords and Key tabs "Key and Chords". The name isn't saved. When a pane leaves the window or another joins it, the window goes back to the usual name.
- `PaneSpec::mayClose` is asked before the user closes a pane in any way (its tab, the keyboard, a menu, its group or window). Call `answer(true)` to let it close, or `answer(false)` to keep it open, now or later, on the UI thread. `DockOptions::mainWindowMayClose`, `AskPanesMayClose`, and `CloseMain` do the same for the main window.
- `SetPaneTitle` and `SetPaneTooltip` change a pane's title and tooltip everywhere they're shown, including what screen readers say.
- `RetirePane` takes a pane the app made while it ran out for good once the app has finished with its content: its registration, its content, and every layout and undo or redo reference to it. It takes the handle from `Registration(pane)`, so a later pane with the same id is never touched, and returns `Retired`, `Stale`, `Busy` (with a `ready` callback for the retry), `Refused`, `Failed` or `Incomplete`. See "Retiring a dynamic pane" in `hosting.md`.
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

## Settings controls

Color rows include an eyedropper next to the swatch. Picking a pixel sets an opaque `#AARRGGBB` value through the same command as typing it. Esc leaves the setting unchanged. The eyedropper's automation ID ends with `:pick`.

A settings page's lists (a setting's choices, a number's sizes, and the fonts) hold an object for each entry, never a boxed string, and are read and set by the entry's value, never by its text or position. Two entries that read the same stay two entries, and a value that matches no entry shows nothing picked (a font that isn't installed shows Default). With no item template, WinUI gets an entry's text from `ICustomPropertyProvider`, so the list shows the label, typing finds it, and a screen reader reads it. `FindChoice` and `FindFont` (`model\SettingsCatalog.h`) give the entry for a value: a choice matches the way `Describe` reads the value, and a font's exact name wins over one that differs only in case.

`SettingsHost::configureNumberBox` lets an app apply its own control conventions, such as where spin buttons show, to the number box a row makes for a number with a wide range. It's called once for each box the page makes, after the page sets the range, steps, spin buttons (`Compact`) and validation, and before the row gives the box a value, a name or its change handler. It mustn't change the box's value or range, or replace the box. Without it, the page's own setup stands.

## WrapRow

`commandkit::ui::WrapRow` (`src\shortcuts\WrapRow.h`, in `ShortcutsView.lib`) is a row of controls that wraps onto more rows when it's too narrow, such as a pane's toolbar or a search box with its filter chips. Add `$(ShortcutsViewIncludeDir)` and link `ShortcutsView.lib` to use it. WinUI has no wrapping panel, so the row moves its controls between plain Grids, one for each row, inside `Root()`.

- Put `Root()` in the pane, then `Add` each control once: `minWidth` is the least width it gets; `stretch` makes it take the rest of its row; `end` puts it at the right end of its row.
- The row owns where its controls sit. Don't put them in another parent. When a control moves to another row, every control is taken out and put into new rows, so focus inside the row can be lost.
- Use it on the UI thread only. Call `Arrange(width)` from the pane's `SizeChanged`, deferred to the dispatcher and skipped if the pane is gone by then, with the width the row has. Call `Arrange(width, true)` once the pane is `Loaded`. Call `Rearrange()` when a control's width may have changed (its text, a chip shown or hidden), and arrange again after a theme, density or text size change. `Arrange` changes the rows only when a control moves to another row, or with `force`.
- The row is as tall as its rows. In a docked bar (`PaneSpec::bar`) the manager follows that height by itself. A pane that needs room for its content below the row reports it through `PaneSpec::contentMinHeight` (see "Content minimum heights" in `hosting.md`).

## Action hints

`docking::ui::ActionHintAttachment` (`src\view\ActionHintAttach.h`, in `DockingView.lib`) shows what an element does in the app's status bar while a mouse or pen is over it, such as "Click or Space: Play or stop". The text comes from CommandKit's `ActionHints` (see its README), which the app makes once, on the UI thread, with its command registry and a sink that writes the status bar line.

- Make one attachment for each element, with a provider that lists the element's commands and pointer gestures. Keep it for as long as the element is in use, and destroy it (or call `Detach`) when the element goes. It holds the element and the hints weakly.
- The deepest element under the pointer wins, so a button's hints show over its toolbar's, and the toolbar's come back when the pointer leaves the button. The attachment sees pointer events that controls already handled.
- For a canvas or changing control, use the provider overload that takes `ActionHintContext`. It supplies the pointer position relative to `Element`, its current `Source`, modifiers, pressed buttons, and focus. Reuse the control's hit tests to choose its hints. Read the current model in the provider; don't save a pointer to a song, row, or clip that can be replaced.
- Pointer movement asks for new hints. While hovered, the attachment also observes the root's key and focus events and refreshes after the event finishes. These observers never handle input, capture a pointer, or move focus. Deferred refreshes hold weak state and are ignored after leave or detach.
- Touch doesn't show hints. Unloading or collapsing the element clears its hints.
- Call `ActionHints::Refresh` after something changes which commands can run, such as an edit that makes Undo available. Shortcut changes need nothing.
- Close the `ActionHints` when the window closes. Don't put the line in a live region: it changes with every pointer movement. Tooltips and accessible names still describe each control for screen readers.

## Command palette

`commandkit::ui::ShowCommandPalette` (`src\shortcuts\CommandPaletteView.h`, in `ShortcutsView.lib`) shows a search box over a list of commands in a flyout near the top of a window. The app passes `find`, normally CommandKit's `FindCommands` with its own `include` and `whyNot`, and `run`, which runs the chosen command after the flyout closes.

- Check and run each command in the context the palette was opened from. While it's open, the focus is in its search box, so the registry's own `WhyNot` and a fresh context would both see a text box.
- A command that can't run now is dimmed but stays in the list, with why in its accessible help text. Choosing it shows and announces why instead of running it.
- Leave out commands that need a value the palette can't ask for, and the palette's own command.
- The view keeps no registry pointer. Its handlers hold only the app's callbacks, and it lets go of those when it closes.
- AutomationIds: `CommandPalette`, `CommandPaletteSearch`, `CommandPaletteList`, `CommandPaletteStatus`, and `CommandPaletteItem:<command id>` on each item.

## Settings title bar

The navigation pane has a **Move Settings together** grip and a **Float Settings and its attached pages** button. They move navigation with its attached pages, not every Settings pane in the same window. Drag a page tab or page-group header to move just that selection. A center drop back onto an attached page group joins it again. Layout files and layout history keep these attachments. An ambiguous older layout stays as it was rather than claiming its separate pages.

If you close a separate Settings page while navigation shows that page's area, it goes straight back beside navigation, joining its page group when there is one, behind the page that's showing. If navigation shows another area, or is collapsed, the page comes back the same way when you pick its area. Closing a page that's attached to navigation closes it, and closing Settings closes its pages. Pages that are still open separately stay separate. Opening a page from the generic pane menu follows the same rule and reopens navigation if needed. A Dock command that names a place puts the page there instead.

The grip's AutomationId is `SettingsMoveTogetherGrip`; the Float button's is `SettingsFloatTogether`. Both have localized names. The headerless pane menu remains available, and child controls keep their own context menus.

The Settings title bar fits the current host window. It reduces its leading space before narrowing the search box, then uses the existing search button when space is tight. This does not change the app's saved search-box preference. Entered text and active editing keep the field visible. The Settings host's minimum width leaves room for its measured title, lock, pin and caption controls and a small editable search field; the previous limit is restored when the title content detaches. Search results stay within the host's width.

Search lists the settings that match first, in the order `Catalog::Search` gives, then each page whose name matches (`Catalog::SearchAll`). A page the app draws itself has no settings for search to find, so its name is how people get to it. A page's result shows "Page" where a setting shows its value. Picking it, by click or Enter, goes to the page the same way `Open` does: its area is selected, and a closed page comes back beside navigation.

The layout observer writes search-popup bounds only when they change. Repeating those writes during `LayoutUpdated` can keep requesting another layout pass. Popup offsets are compared at float precision to match how XAML stores them.

## AutomationIds

The Settings and Shortcuts views give the controls they make stable UI Automation ids, for UI tests and tools. Their names are the same `.resw` text people see. An id never contains translated text, a list position, or the window the view is in, so it stays the same when the view is rebuilt, filtered, or moved to another window.

- A control that runs one of the host's commands is `<command>@<pane>`, then the setting it changes. The pane is `SettingsWindow::PaneFor(tab)`, which follows `SettingsHost::paneFor` and is otherwise `settings:<tab id>`. With the default commands, the Grid tab's editor for `grid.size` is `settings.set@settings:grid:grid.size`, its reset button is `settings.reset@settings:grid:grid.size`, and Reset tab is `settings.reset@settings:grid`. The editor is the row's focus target, in full and compact rows. Two controls that run the same command for the same setting end with a word for the control: `:browse` for a file or folder's Browse button and `:menu` for the row's Reset to default menu item. The title bar's Undo and Redo are `edit.undo@settings:tree` and `edit.redo@settings:tree`, and its search box menu's show or hide item is `settings.set@settings:tree:<searchBoxSetting>`.
- Other parts have a Pascal-case name, then their item's id after a colon. Settings: `SettingsTreePane`, `SettingsAreaTree`, `SettingsAreaTreeHeading`, `SettingsAreaTreeItem:<area>`, `SettingsTitleBar`, `SettingsSearchBox`, `SettingsSearchButton`, `SettingsSearchOptionsButton`, `SettingsSearchWindowOptionsItem`, `SettingsSearchResults`, `SettingsSearchResultCount`, `SettingsSearchResult:<setting>`, `SettingsSearchPageResult:<tab>`, `SettingsTabPane:<tab>`, `SettingsChangedPill:<setting>`, `SettingsRowError:<setting>`, and `SettingsCopyPathItem:<setting>`. Shortcuts: `ShortcutsPane`, `ShortcutsSearchBox`, `ShortcutsFilterChip:all`, `:changed`, `:conflicts` and `:unassigned`, `ShortcutsConflictCount`, `ShortcutsCommandTree`, `ShortcutsCommandTreeItem:<command>`, `ShortcutsDetailPanel`, `ShortcutsNoCommandText`, `ShortcutsShortcutLine:<keys>`, `ShortcutsRemoveShortcutButton:<keys>`, `ShortcutsAddShortcutButton`, `ShortcutsResetShortcutsButton`, `ShortcutsRunCommandButton`, `ShortcutsCaptureText`, `ShortcutsConflictText`, and `ShortcutsNoteText`. `<keys>` is the shortcut's saved text (`commandkit::ToText`), not the text shown.
- A tree row's id is on its `TreeViewItem`, set each time the tree prepares the item for a row. A group row in the shortcuts tree has no id, because its group path is shown text.
- An app can set its own id on what it makes, and on a view's root after the view makes it. The views don't set ids on a settings list's entries, a custom tab's controls, an app's shortcuts pages or their chips, or `addDetails` content. Each view's ids are unique within it, so one window shouldn't show two shortcuts views.

## Building

The projects target x64 and ARM64 with warning level 4, warnings as errors, and C++20. The tests use TAEF from the Windows SDK (`$(WindowsSdkDir)Testing\`); set `TaefRoot` to use another copy.
