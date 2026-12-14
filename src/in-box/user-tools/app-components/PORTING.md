# Moving an app onto the shared components

The WinUI tools under `src\in-box\user-tools` share code in this folder. Windows MIDI Sequencer uses all of it: panes in windows people can dock and float, commands with keys people can change, a Settings window with a Keyboard shortcuts page, a command palette, status bar hints, command scripts, MIDI Scripts and an optional MCP connection. This page says how to move another tool onto the same parts, in what order, and what to watch for. Each component's README has the details. This page links to them instead of repeating them.

Use Sequencer as the worked example. Its files are named in each step below. Today Sequencer and its unit test project (`src\in-box\Test\Apps\Midi2.MidiSequencer.unittests`) are the only app projects that use the shared commands, windowing and scripting props. The engine's own tests (`Midi2.MidiScript.unittests`) import only `MidiScript.props`. Every other tool still has its own windows, menus and keys.

## Before you start

- Read [AGENTS.md](../../../../AGENTS.md) and [the contributing skill](../../../../.github/skills/midi-contributing/SKILL.md). Code under `src\in-box\user-tools` doesn't need a servicing gate, but every other rule there applies: SAL annotations, text in resource files, en-US spelling, and a check of your own diff for use after free, races and exceptions that escape.
- Move one tool at a time, and one step at a time inside a tool. Each step below leaves the tool working, so it can be built, tested and committed on its own.
- Keep every behavior the tool has today. List what it does (menus, keys, dialogs, saved settings, AutomationIds) before you start, and check each item off as it moves. A behavior that goes away is a decision for the tool's owner, not a side effect of the move.
- Behavior moves once. When code moves to a shared component, delete the old copy in the same change.
- Don't change the public `Windows.Devices.Midi2` API for this work.

## What each component gives an app

| Component | Folder | What the app gets | README |
| --- | --- | --- | --- |
| midi-app-shared | `midi-app-shared` | Startup (`RunXamlApp`), single instance, window chrome, the XAML error policy, trace macros, strings, `ChoiceList`, `DialogColors`, `PopupBackdrop`, `ThemeBrushes`, `SpinButtons`, `UmpMessageFacts`, `ContentPack` and `ZipArchive`, plus many MIDI helpers. It's source the tool compiles, not a library. Every WinUI tool already uses it. | [midi-app-shared](midi-app-shared/README.md) |
| Crash handler | `midi-crash-handler` | When a tool crashes, MIDI Troubleshooting and Repair opens on its Crash dumps page. `RunXamlApp` registers it. | [midi-crash-handler](midi-crash-handler/README.md) |
| Theme engine | `theme-engine` | Themes written in CSS terms, applied to the app's XAML brushes and to parts it draws with Win2D. Optional. | [theme-engine](theme-engine/README.md) |
| CommandKit | `commands` | The command registry: IDs, names, groups, default keys, user overrides, conflicts, key dispatch, commands with arguments, undo groups, history, the palette's list, status bar hints, requests from scripts and other programs, the MCP adapter, the per-user pipe, consent, the control lease, and the `MidiAppMcpBridge.exe` bridge. Plain C++, so unit tests can use it. | [commands](commands/README.md) |
| Windowing | `windowing` | `DockingModel` and `DockingView`: panes, tabs, floating windows, layouts, appearance and the window commands. `ShortcutsView`: the Keyboard shortcuts page, the command palette view and `WrapRow`. `SettingsModel` and `SettingsView`: the Settings window, its catalog and store, and the MCP clients page (`McpSettingsTab`). | [windowing](windowing/README.md) and [hosting.md](windowing/hosting.md) |
| Command scripts | `scripting` | `CommandScript`: JavaScript that runs the app's commands, with limits on time, memory and the number of commands. | [scripting](scripting/README.md) |
| MIDI Script engine | `midi-script` | The engine for MIDI Scripts: small JavaScript programs that read, change and send UMP messages as they pass through an app. | [midi-script](midi-script/README.md) |

`screen-color` holds the eyedropper the color editors use. The Settings window and `AppearanceFlyout` take it in for you.

## The order to adopt them

1. **The shared basics.** Start through `midiapp::RunXamlApp`, handle `Application.UnhandledException` with `midiapp::HandleUnhandledXamlException`, color dialogs with `midiapp::ColorDialogs`, fill every picker with `ChoiceList`, and take code-built brushes from `ThemeBrushes`. Most tools have most of this already. Finish it first, because the later steps assume it.
2. **Commands and default keys.** Give every action the tool has a command ID, a name, a group and its default keys, and register them in a CommandKit registry. Keep the tool's current windows and menus, but have menus, buttons and keys run the commands. This is the biggest step and the one the others build on.
3. **The windowing host and panes.** Hand the main window to a `DockManager`, register each part of the window as a pane, and ship a default layout.
4. **Settings and Keyboard shortcuts.** Describe the tool's settings as a catalog, open them in the shared Settings window, and add the Keyboard shortcuts page.
5. **The palette and status bar hints.** Add `app.commandPalette` and the action hints.
6. **Scripts and MCP, last.** Add command scripts, MIDI Scripts and MCP only after commands, panes and Settings are working. They depend on all three.

## Build wiring

Copy Sequencer's wiring from `midi-sequencer\midisequencer.vcxproj`. The order of the imports matters.

### Props imports, in this order

1. In the `PropertySheets` import group: `<Import Project="..\app-components\SharedComponents.props" Condition="'$(SharedComponentsImported)' != 'true'" />`. It tells the projects where to find each other and puts their output under `vsfiles-sdk`.
2. A property group with `<SharedComponentsCopyLooseStrings>false</SharedComponentsCopyLooseStrings>`, because the app calls `commandkit::strings::UseAppResources()` (see step 2 below). Leave it out of a test project that has no resource index.
3. `<Import Project="$(CommandKitProps)" />`, then `<Import Project="$(WindowingProps)" />`.
4. `<Import Project="..\app-components\scripting\CommandScript.props" />`, only if the app runs command scripts.
5. The vcpkg property groups: `VcpkgEnableManifest` set to true, and `VcpkgTriplet` set to `x64-windows` for x64 and `arm64-windows` for ARM64.
6. `<Import Project="..\app-components\midi-script\MidiScript.props" />`, only if the app hosts MIDI Scripts. It **must come after the vcpkg property groups**, because it adds the QuickJS-NG overlay to the vcpkg install options those groups set up.

### Include folders, libraries and project references

- Include folders: `..\app-components\midi-app-shared`, `..\app-components\theme-engine` (if used), `$(CommandKitIncludeDir)`, `$(DockingModelIncludeDir)`, `$(DockingViewIncludeDir)`, `$(SettingsModelIncludeDir)`, `$(SettingsViewIncludeDir)` and `$(ShortcutsViewIncludeDir)`.
- Libraries: `CommandKit.lib`, `DockingModel.lib`, `DockingView.lib`, `SettingsModel.lib`, `SettingsView.lib` and `ShortcutsView.lib`, plus `d2d1.lib`, `comctl32.lib`, `shcore.lib` and `dwmapi.lib`. Library folders: `$(CommandKitLibDir)` and `$(WindowingLibDir)<project name>\` for each windowing library.
- The app manifest needs the Common Controls 6 dependency.
- Project references: `$(CommandKitProject)` and the five windowing projects. The projects are already in `src\in-box\Midi2-AppSDK.sln`.
- If the app offers MCP, reference `$(CommandKitRoot)bridge\MidiAppMcpBridge.vcxproj` with `ReferenceOutputAssembly` and `LinkLibraryDependencies` set to false, and copy `$(CommandKitOutRoot)$(Platform)\$(Configuration)\MidiAppMcpBridge\MidiAppMcpBridge.exe` next to the app with a `CopyFileToFolders` item.
- Compile the midi-app-shared files the app uses as source items. The MIDI Script engine needs `UmpMessageFacts.cpp`, and `MidiScript.props` doesn't add it. `ContentPack.cpp` and `ZipArchive.cpp` are compiled without the precompiled header.
- The theme engine is built where it is, not copied. Its six plain C++ files are compiled without the precompiled header and the other four with the app's. See the [theme-engine README](theme-engine/README.md).
- Keep the package versions the same as Sequencer's (Win2D, C++/WinRT, WIL, the SDK build tools and the Windows App SDK), so every tool in the installer loads the same runtime.

### vcpkg and QuickJS-NG

- An app that runs scripts needs a `vcpkg.json` beside its project and a `vcpkg-configuration.json` with the same baseline as Sequencer's. Sequencer's manifest lists `libmidi2` and `{ "name": "quickjs-ng", "version>=": "0.18.0", "default-features": false }`.
- `MidiScript.props` points vcpkg at the overlay in `src\in-box\Libs\QuickJsNg\overlay-ports`, which pins QuickJS-NG 0.18.0. One vcpkg manifest holds one version of QuickJS-NG, so command scripts and MIDI Scripts in the same app both use 0.18.0.
- A project that imports only `CommandScript.props` builds QuickJS-NG at its vcpkg baseline instead. Don't mix the two in one app.
- **Moving a project to QuickJS-NG 0.18 means rebuilding everything compiled against QuickJS from scratch.** Delete the project's `vcpkg_installed` folder and its intermediate and output folders, and do the same for its unit test project. Object files built against the older headers link without an error and then fail at run time. In 0.18 the interrupt callback takes a `JSContext*`.
- The unit test project that compiles the app's script code needs the same manifest, the same props and the same overlay.

### The installer

- `build\build-all.ps1` lists every WinUI tool in `$GuiTools` and the extra files each one needs in `$AppRequiredFiles`. Sequencer's entry is `'midisequencer' = @('Microsoft.Graphics.Canvas.dll', 'MidiAppMcpBridge.exe')`. A tool that starts shipping Win2D or the bridge adds the same files to its own entry, or the installer leaves them out.
- Crash dumps are set up for every tool in `$GuiTools`, so the crash handler needs nothing more there.

## What the app writes for each step

### 1. The shared basics

- `wWinMain` is one call to `midiapp::RunXamlApp<App>(startup)`. It registers the crash handler first, unless `XamlAppStartup::RegisterCrashHandler` is false. See the [midi-app-shared README](midi-app-shared/README.md).
- `App::OnUnhandledException` is one call to `midiapp::HandleUnhandledXamlException(args, policy)`. A tool that other apps depend on while it runs, such as a sound module or a router, passes `XamlErrorPolicy::KeepRunning`. Other tools pass `CrashWhenUnrecoverable`.
- Call `commandkit::strings::UseAppResources()` once in `OnLaunched`, before any window is built, so the shared libraries read their text from the app's resource index.
- **Dialogs:** call `midiapp::ColorDialogs(root)` after `WindowChrome::Initialize`, from the window's `ActualThemeChanged`, and after the tool applies its appearance again. It reads the color from the chrome's last apply, so the chrome has to go first.
- **Restyling:** a change that flips `RequestedTheme` or swaps resource dictionaries runs on its own `DispatcherQueue` turn. Never run it inside a control's own event handler or inside `ActualThemeChanged`. Queue it, check the window is still open when it runs, and then apply it.
- **Pickers:** every `ComboBox`, `ListView`, `RadioButtons` group and suggestion list is filled through `ChoiceList.h` with `NamedChoice` or `EndpointChoice` items. Never add a boxed string. Every `EndpointChoice` carries its endpoint device ID, and code that acts on a picked endpoint uses that ID, not the name. Keep each item on one line.
- **Brushes built in code** come from `midiapp::ThemeBrushes`, not `Application.Resources`, so they follow the tool's own Light or Dark choice.
- An element's resource dictionary stays with that element. When a pane moves to another window, the new host copies the dictionaries it needs. It doesn't move them.

### 2. Commands and default keys

- Make one table of the tool's commands. Sequencer's is `MappedCommandList` in `midi-sequencer\AppCommand.cpp`: each entry has an ID, a scope, the operation it runs, resource keys for its name, full name and group, its default keys and its alternates.
- **Command IDs** are `<domain>.<verb>[Object]` in lower camel case, such as `transport.playStop`. An ID is permanent. A renamed command keeps its old ID as an alias, and an ID is never reused. Reuse Sequencer's IDs for the same actions (`edit.undo`, `file.save`, `app.commandPalette`, `transport.goToStart` and so on), so scripts, MCP clients and people see the same names in every tool.
- **Every way of starting an action runs its command:** the menu, the toolbar, the key, the context menu and any remote control. Two ways of doing the same thing get one ID. A command gets its context as an argument, never reads the selection on its own, and returns `Done`, `Canceled`, `Stale`, `NotAvailable` or `Failed`. A command that changes the document makes exactly one undo step.
- **Live MIDI doesn't go through commands.** Notes, controllers and the clock are handled directly. A command can start or stop that handling.
- Register the commands with an enablement callback, so menus, the palette and MCP clients can say why a command can't run now. Sequencer's `AppCommandBindings` (`AppCommandBindings.h`) does this and must be closed before the registry is destroyed.
- **Default keys:** adopt the family default keys in [family-default-keys.md](commands/family-default-keys.md) as part of the move. Follow that page's verdict for the tool and its rules for the move. Where people rely on the tool's old key, it can stay as a second key. Settle any open decision on that page that names the tool before its keys change. **Never change a person's saved key overrides.** An override replaces both the default and its alternates for that command, and it stays as it was. When a new default is the same as a key the person saved, the person's key wins and the default is taken away for them.
- **Keep one source for each default key.** A default key change updates every place that names the key in one commit. In Sequencer that's the command's `DefaultKey` in `AppCommand.cpp`, the documented-key table in `SequencerShortcuts.cpp`, the tool's page under `docs\tools`, and the key table in `AppCommandTests`. A port also checks XAML accelerators and their tooltips, resource strings that name the key, and the family page. Keep a test that checks the command table, the documented keys and the docs against each other.
- A pane or editor can keep a key for its own use. Sequencer keeps Ctrl+Left and Ctrl+Right for its grid and text boxes (step moves, nudges and word jumps), so it doesn't take MIDI Player's window-wide Ctrl+Left and Ctrl+Right. It added Ctrl+Home and Ctrl+End as alternates for go to start and go to end instead. Write down any key a tool keeps this way.
- **Key order.** The first rule that takes a key wins:
  1. Keys the tool must have everywhere, even in a text box (Sequencer's F7 and F8 setlist steps).
  2. A mode that keeps only its own keys, such as a full-screen performance view.
  3. The focused part (`FocusedPartTakesKey` in Sequencer's `FocusRouting.h`). Text, number and combo boxes take every key without Ctrl. With Ctrl, the window's shortcuts win, so Undo works from a text box.
  4. Keys the person assigned.
  5. The tool's default keys.
  6. The docking library's default keys.
- The registry doesn't put assigned keys ahead of defaults by itself. The app does that in its key route (`DockOptions::routeShortcut`). Sequencer's is `seq::RouteShellKey`. Don't start a second key dispatcher.
- When a person assigns a key, the Keyboard shortcuts page calls `ConflictsFor`, says which command loses the key, and removes that exact key from it with `SetOverride`. After loading saved overrides, the app removes each person-assigned key from any default that has the same key, and logs each removal. Two overrides that conflict stay as they are, are logged, and show as conflicts.
- Retire the tool's old fixed accelerators in the same change that turns on routed keys, and only after the route is installed and the overrides are loaded (Sequencer's `RetireLegacyAccelerators`). A key that someone moved or removed must never reach an old fixed-key fallback.

### 3. The windowing host and panes

Sequencer does this in `MainWindowShellStartup.cpp` (`PrepareShellDocking`, then `StartShellDocking`). [hosting.md](windowing/hosting.md) explains each option.

- Make a `LayoutStore` with the stock layouts shipped next to the exe (Sequencer uses `Assets\Layouts`) and the person's own layouts under `%LOCALAPPDATA%\Microsoft\<tool name>\Layouts`.
- Fill `DockOptions`: `appName` from resources, `mainWindow` (the tool's existing window), `mainContentHost` (a panel inside it), `commands`, `defaultLayout`, the float sizes, `routeShortcut`, `mainWindowMayClose`, `mainWindowClosing` and `reportError`. Optional: `attachHostAppearance` when the tool paints its own backgrounds, `mainTitleContent` for its menus, `mainTitleTrailingContent` and `floatingTitleContent` for a Settings button, `mainTitleNamePlate`, `fillSingleFloatingTab` and `offerAcrylic`.
- Register each pane with a `PaneSpec`: a permanent `id`, a title from resources, whether it can close, `bar` and `headerless` for a toolbar, `defaultPlace`, a float size (`floatContentSize`, `floatWidth` and `floatHeight`, or `floatAtDockedSize`) and `create`. Pane IDs are permanent, because saved layouts name them. Use `pane.<name>` for panes, `bar.<name>` for bars and `settings:<tabId>` for Settings pages.
- Wrap each pane's content in a host the app owns (Sequencer's `PaneContentHost.cpp`). The library takes content out of its parent and puts it back on every layout change, and the host lets the app detach and reattach it safely. See "What the library still doesn't do" below.
- Take fixed panes out of the window's root grid before docking starts. A `CanvasControl` or other Win2D surface that is moved to a new parent stops drawing, so replace it instead of moving it.
- Keep one close decision: return false from `mainWindowMayClose` while the tool asks about unsaved work, call `CloseMain()` when the answer allows it, and save the layout and finish shutdown in `mainWindowClosing`. Destroy the manager from `ReleaseWhenIdle`, never from inside one of its callbacks.
- If the tool has a status bar outside the panes, forward its key presses to `DockManager::OnPreviewKey` (Sequencer's `MainWindowShellKeys.cpp`), so F6 and the window keys still work from there.

### 4. Settings and Keyboard shortcuts

- **The catalog.** Describe the tool's settings in areas, tabs and rows, with text from resources and `keywords` for search. Sequencer's are in `SequencerSettingsCatalog.h` and `.cpp`: `AddSequencerSettings(catalog, localize)` adds everything or nothing, `BindSequencerSettings(store, adapter)` connects the rows to the tool's saved settings, and `ApplySequencerSetting` applies one change. Tab IDs are like `appearance.style`, and each tab's pane is `settings:<tabId>`.
- **The window.** Fill a `settingskit::ui::SettingsHost` (Sequencer's `MainWindowShellSettingsWindow.cpp`) with the dock manager, catalog, store, commands, `configureNumberBox` (call `midiapp::UseTouchSpinButtons`), the first area to show, `makeCustomTab` and `makePane` for pages the tool draws itself, `later` (a low-priority `DispatcherQueue` turn that checks the window is still there) and `run`. Sequencer's `run` accepts only the four commands `SettingsHost` names (`settings.set`, `settings.reset`, `edit.undo` and `edit.redo`), refuses any other ID, and runs them through the tool's own command path, so a Settings change is one undo step like any other.
- **The Keyboard shortcuts page** is a `commandkit::ui::ShortcutsView` in the Settings window (Sequencer's `MainWindowShellShortcuts.cpp`). The overrides are saved in `%LOCALAPPDATA%\Microsoft\<tool name>\Keyboard shortcuts.json` (Sequencer's `ShortcutsFileIn`).
  - Load the file after every command is registered.
  - Save when the page says the shortcuts changed, not from the registry's overrides listener.
  - A file that can't be read is copied aside before the next save, so the person's keys aren't lost.
  - Log every finding the load reports.
- The **Settings button** goes in the main title bar (`mainTitleTrailingContent`) and in each floating window's title bar (`floatingTitleContent`). `settings.open` opens Settings or brings it forward. It never closes it. `SettingsWindow::Open` with no arguments closes a floating Settings window that has the keys, so `settings.open` checks `IsOpen()` first and, when Settings is already open, only focuses the `settings:tree` pane. Ctrl+Comma is its family key.

### 5. The palette and status bar hints

- `app.commandPalette`, Ctrl+Shift+P by default, calls `commandkit::ui::ShowCommandPalette` with `find` built on `commandkit::FindCommands` and the tool's own `include` and `whyNot` (Sequencer's `MainWindowShellPalette.cpp`).
- Check and run each command in the context the palette was opened from. While the palette is open, the focus is in its search box.
- Leave out commands that need a value the palette can't ask for (such as `settings.set`, `settings.reset` and `layout.load`) and the palette's own command. List `window.resetPlacements`, using the registry's `WhyNot` and `Start`.
- Make one `commandkit::ActionHints` with the registry and a sink that writes the status bar, and attach a `docking::ui::ActionHintAttachment` to each element (Sequencer's `MainWindowShellStatusHints.cpp`). Call `Refresh` after something changes which commands can run. Close it when the window closes. Don't put the status line in a live region.

### 6. Scripts and MCP

- **Command scripts:** see the [scripting README](scripting/README.md). Create the session on the UI thread with a `RequestPolicy` that checks the current target and the allowed commands, and call `Advance()` on separate UI turns. The limits are 32 commands, 10 seconds in total, 200 ms for each JavaScript turn and a 16 MiB heap.
- **MIDI Scripts:** see the [midi-script README](midi-script/README.md) and Sequencer's `SequencerMidiScript.h` and `MidiScriptReview.h`.
  - **The engine has no approval step. The host owns approval.** Loading a script runs its top-level code, so the host shows the person the script and what it asks for, and gets their approval before it calls any load call. No code in a script may run before that approval.
  - Keep a record of what the person approved, and give them a way to forget every approval.
  - Loading compiles the script and runs its top-level code on the calling thread, so keep it off the message path. In Sequencer's wrapper the per-message call (`Receive`) is `noexcept`, and every other call runs on the thread that owns the script, never the thread that receives messages.
  - Declare the `midiscript::Step` member last, so it's destroyed first. Destroying it sends note offs through the output and uses the other services it was given.
  - Checking a script loads it too, so the check runs the script's code. Sequencer asks the person before it checks a script, and that answer covers that one check. It never reads or changes the list of approved scripts.
- **MCP** is off until the person turns it on, in the tool's Settings (`settingskit::ui::McpSettingsTab`). See "MCP adapter and stdio bridge" in the [CommandKit README](commands/README.md).
  - An MCP client starts `MidiAppMcpBridge.exe --app <app-id>`. Sequencer's ID is `midi-sequencer`; pick a new, permanent ID for each tool. The bridge connects to a tool that is already running. It never starts the tool and never turns access on.
  - If more than one copy of the tool can run, take the per-user control lease (`TryAcquireControlLease`, or `ControlOwner`) before loading saved approvals, so only one copy reads and changes them. Call `Load` before turning access on.
  - Save approvals in the tool's own user settings. Never put them in a song or other document, and never in the MIDI Services configuration. An approval isn't authentication: the pipe's Windows permissions are the boundary.
  - Start with a short list of commands MCP clients may run, and only commands that can be undone and that don't type into a text box. Leave out dialogs.
  - At shutdown, turn access off, dismiss any open approval dialog, stop the timer and the pipe, and close the sessions before the command bindings and the registry go.
- `McpConsent` is consent for MCP clients. It isn't script approval. Keep the two separate.

## AutomationIds

- Existing AutomationIds never change, even when a control moves into a pane or starts running a command. Tests and screen reader users depend on them.
- New parts are `<PaneName><Part><Role>` in Pascal case. A pane's root is `<PaneName>Pane`.
- A new control that runs a command is `<commandId>@<paneId>`, such as `file.save@menu.main`. Repeated items add `:<objectId>`.
- Settings rows are `settings.set@settings:<tabId>:<key>`. The library's own AutomationIds are listed in the [windowing README](windowing/README.md#automationids).
- Every AutomationId is unique in its window, and a floating pane keeps the same IDs as when it's docked. Every new control that a person can use has an AutomationId and an accessible name.

## Tests to add

Add these to the tool's existing unit test project under `src\in-box\Test\Apps`. Sequencer's versions are in `Midi2.MidiSequencer.unittests`.

| Check | Sequencer's test |
| --- | --- |
| Every command ID is unique and can be found. | `AppCommandTests::MappedIdsAreUniqueAndFound` |
| Registered keys use enablement and overrides. | `AppCommandTests::RegisteredKeysUseEnablementAndOverrides` |
| The documented keys match the effective keys, the command table and the docs. | `AppCommandTests::DocumentedKeysUseOnlyEffectiveBindings`, `SequencerShortcutsTests::DocumentedKeysParseAndAreUnique`, `ParityMatchesTheMappedDefaults` |
| The tool's defaults don't conflict with the docking defaults. Keep the snapshot of the keyed docking commands aligned with `windowing\src\view\DockCommands.cpp`. | `SequencerShortcutsTests::StockSequencerAndDockingDefaultsDoNotConflict` |
| Loaded overrides take their keys away from matching defaults. | `SequencerShortcutsTests::LoadedOverridesTakeExactDefaults` |
| The shortcuts file saves, loads and resets, and an unreadable file is kept. | `StoreRoundTripsAndResets`, `StoreKeepsAnUnreadableFile` |
| The Settings catalog adds every row, adds nothing when text is missing or an ID repeats, and round-trips values. | `SequencerSettingsCatalogTests` |
| The default layout loads, and a broken layout is refused. | `SequencerLayoutTests` |
| Keys go to the right place in the key order. | `KeyRoutingTests`, `FocusRoutingTests` |
| The palette runs commands where it was opened. | `AppCommandTests::CommandPaletteRunsWhereItWasOpened` |
| Requests stay in their window, and MCP needs undo and leaves typing alone. | `RequestsStayInsideTheWindow`, `McpRequiresVerifiedUndoAndLeavesTypingAlone` |
| Scripts | `CommandScriptTests`, `SequencerMidiScriptTests` and the engine's conformance tests in `Midi2.MidiScript.unittests` |

## Traps found while moving Sequencer

- **Every layout change rebuilds the panes.** The library detaches all pane content and attaches it again whenever the layout changes, including when Settings opens. Opening Settings can do this several times. Pane content has to survive being taken out and put back, and a drag in progress ends.
- **Win2D surfaces stop drawing when moved.** Replace a `CanvasControl` when its pane changes window, and take fixed panes out of the window's root grid before docking.
- **The status bar is outside the key route.** Forward its keys to `OnPreviewKey`.
- **Old accelerators keep firing.** A tool's old fixed accelerators run before routed keys and ignore overrides. Retire them in the same change that turns on routing.
- **Loading overrides too early** loses them for commands that aren't registered yet. Load after every command is registered.
- **An unreadable shortcuts file** is overwritten by the next save unless it's copied aside first.
- **Prefix collisions.** A one-chord key and the first chord of a two-chord key collide, and the Keyboard shortcuts page marks the other command as changed even though no key was removed. These collisions are reported, not fixed for you.
- **Floating windows and focus.** Focus isn't put back after a layout change or after a window closes. Move it yourself when it matters.
- **Restyling from inside an event.** Applying a new theme or style from inside the control's own `SelectionChanged` or `Checked` event, or redrawing previews from inside `ActualThemeChanged` while XAML is still passing the theme down the tree, re-enters XAML. Queue the change on its own `DispatcherQueue` turn, and redraw once for each burst of theme changes, at low priority.

## What the library still doesn't do

- No event when a pane moves to another window. The app wraps each pane's content in its own host to detach and reattach it.
- Every layout change reloads every pane, and opening Settings does this several times.
- The close button on a tab group shows even when no pane in the group can close.
- The Settings window takes its breadcrumb, search, error and changed-row brushes from `Application.Resources`, not from the window's own theme.
- No public call gives the first and last F6 stops. Sequencer reaches into the library's internal header for them. `ShowSwitcher` has no window argument, and there's no public way to read a two-chord key that's half typed (use the registry's `PendingText()`).
- Opening and closing Settings leaks a few GDI objects each time.
- Acrylic is offered only when the app sets `offerAcrylic`.
- There's no way to set the corner radius of menus.

## More to read

- [windowing\README.md](windowing/README.md) and [windowing\hosting.md](windowing/hosting.md)
- [commands\README.md](commands/README.md) and [commands\family-default-keys.md](commands/family-default-keys.md)
- [scripting\README.md](scripting/README.md) and [midi-script\README.md](midi-script/README.md)
- [theme-engine\README.md](theme-engine/README.md)
- [midi-app-shared\README.md](midi-app-shared/README.md)
- [midi-crash-handler\README.md](midi-crash-handler/README.md)
- Sequencer's migration contracts, which go into more detail on pane IDs, commands, selection, object lifetimes, the key order and AutomationIds: [contracts.md](../../../prototypes/midi-sequencer/design/migration/contracts.md)
