# midi-app-shared

Source shared by the Windows MIDI Services user tools (`midi2monitor`, `midiexplorer`, and
future ones). It is **not** a library or a component, and **nothing is copied at build time**.

`BeatClockGenerator` is the exception to the "GUI tools" part: it is plain C++ with no XAML
dependency, and `midi-console` compiles it too so `midi endpoint send-beat-clock` and the
MIDI Clock app keep identical timing behavior. A console tool taking one file from here only
needs step 1, 2 and the `$(ProjectDir)` part of step 4 below.

`GeneralMidi` is the same kind of exception: plain C++, no pch, no WinRT. A project that takes it
must set `<PrecompiledHeader>NotUsing</PrecompiledHeader>` on its `ClCompile` entry. MIDI Player
and Windows MIDI Patchbay both use it, so the General MIDI names they show agree.

The generators are shared too. `BeatClockGenerator` and `TimeCodeGenerator` take either an endpoint connection, which is how MIDI Clock and the console use them, or a `GeneratorSink` from `GeneratorSink.h`: a function that gets each message with its timestamp. Windows MIDI Patchbay's clock and time code steps use the sink, so what they send goes through the patch's other steps on the way out. `LfoMessageGenerator` is Windows MIDI Patchbay's LFO step, and sends through a sink the same way. It can follow a clock instead of its own tempo: hand it timing clock, start and song position with `ReceiveClock`.

`LfoWave`, `LfoSweep` and `ChannelVoiceWords` are plain C++ like `GeneralMidi`, so a project marks them `NotUsing` and the unit tests compile them as they ship. `LfoWave` has the LFO shapes, the noise, and the names files use for them. `LfoSweep` says when each sample of a running LFO is due and where it falls in the cycle. `ChannelVoiceWords` builds MIDI 1.0 and MIDI 2.0 channel voice messages, including a single value as a control change, pitch bend, pressure, RPN or NRPN. Windows MIDI Glass and Windows MIDI Patchbay both use all three, so an LFO sweeps the same way in both apps. Windows MIDI Multitool uses `ChannelVoiceWords` for the note messages it shows.

`ClockFollower` is plain C++ too. It keeps track of where an incoming MIDI clock has got to between its pulses, including pulses that arrive before the time they play, which is how `LfoMessageGenerator` follows a clock. Only Windows MIDI Patchbay uses it so far.

`MonitorLauncher` finds and starts another tool, installed or in a development build. `LaunchMonitorForEndpoint` opens MIDI Monitor on one endpoint, and `LaunchExplorerWithMessages` opens a new MIDI Explorer with messages in its Messages page, through its `--messages` option. Windows MIDI Multitool uses it for **Open in MIDI Explorer**.

`UmpProtocolTranslation` is plain C++ too, but it uses vcpkg's `libmidi2`, so a project that takes it has a vcpkg manifest. It moves UMP between the MIDI 1.0 and MIDI 2.0 Protocols with the specification's default translation, and cuts words into whole messages. The Windows MIDI Sequencer upgrades clips with it for MIDI Clip Files, and Windows MIDI Multitool's Translation page goes both ways with it.

`TapTempo` is plain C++ as well. It turns taps into a tempo, starting over when a gap doesn't fit the tempo being tapped, and says how evenly the taps were spaced. Windows MIDI Clock and Windows MIDI Multitool both use it.

`ChordTheory` is plain C++ too. It names, reads and voices chords, gives Roman numerals and the chords in a key, and names the chords that fit a set of notes. The Windows MIDI Sequencer's Key and chords row and Windows MIDI Multitool both use it, so a chord is spelled and read the same way in both. Its scale and chord type numbers are saved in Sequencer files, so only add to them.

`FontCatalog` lists the font families a customer can pick: the ones every Windows PC has, or every family installed on this PC. It reads them from DirectWrite, so a project that takes it links `dwrite.lib`. `FontNames.h` is plain C++ and header only: the default family, and the check a family name read from a file has to pass. Windows MIDI Glass uses both for control labels and Windows MIDI Patchbay for annotations, so the two apps offer the same fonts.

`EndpointCatalog` watches the live endpoints and answers "which live endpoint does this saved one
mean". It owns `EndpointMatch`, `EndpointMatchMode` and `LiveEndpoint`, and it matches on criteria
alone, so it never sees an app's own document type. An app that stores endpoints keeps its own
wrapper that pulls the criteria, the mode and the last known display name out of whatever it saved.
Its `.cpp` spells out the WinRT namespace aliases it needs rather than relying on the consuming
app's `pch.h`, so a new project can pick the file up without matching another app's alias list.
Because shared code cannot reach any one app's telemetry, a swallowed exception goes to
`midiapp::SetEndpointErrorHandler`; set it before starting the catalog or the errors are dropped.

`DocumentHandoff` is for a tool that opens files by double-click. When a copy is already running, the new one sends its paths to the running window with `WM_COPYDATA` and exits. The receiving window has to subclass itself to see the message, because XAML does not pass it on.

`FrameTicker` paces a window's redraws while something plays. It waits on a high-resolution waitable timer on its own thread and asks the UI thread for a frame, at most one waiting at a time. A `DispatcherTimer` fires on the system timer's tick, so on a PC left at 15.6 ms a 30 ms timer fires unevenly and scrolling looks choppy. This doesn't change the system's timer period. Windows MIDI Sequencer and the MIDI File Player both use it.

`AssistantPrompt` is the **Ask an AI assistant** dialog in Windows MIDI Glass and Windows MIDI Patchbay. It shows a starting prompt the customer pastes into the AI assistant they use, and copies it to the clipboard. The app sends nothing anywhere. Each app builds its own prompt text from its own resources.

`MidiCiAppPresence` and `MidiCiProgramListQuery` ask a device for its program list over MIDI-CI Property Exchange, using the `Windows.Devices.Midi2.CapabilityInquiry` API. The presence holds the app's MIDI-CI identifier on one connection and answers Discovery; each app passes its own model number from `MidiDefs.h`. The query borrows the presence's session. MIDI Keyboard and MIDI Sequencer both use them, so they ask a device the same way. MIDI Keyboard keeps its old header names as thin wrappers. Errors go to `midiapp::SetMidiCiErrorHandler`. The file names differ from the API's own `MidiCiProgramList.h` in `src\in-box\Inc`, which a consuming project's include path would otherwise find first.

The MIDI-CI page of MIDI Explorer is built on a set of plain C++ files, written the way they would look in the Windows MIDI Services API so they can move there later. Each header names the API type it proposes. They use `Windows.Data.Json` and nothing else, with no pch and no WIL, so a project marks them `NotUsing` and the MIDI Explorer unit tests (`Midi2.MidiExplorer.unittests`) compile them as they ship. `MidiCiCatalog` reads the MIDI-CI catalog, the JSON description of every MIDI-CI message, value, resource and profile: the built-in `MidiCiCatalog.json` first, then any extra files, reporting problems with their line numbers instead of stopping. The format is in `docs\kb\midi-ci-catalog-format.md`. `MidiCiFieldCodec` reads a MIDI-CI message into its fields, with the byte offsets of each, and builds a message from field values. `MidiSysEx7Assembler` joins SysEx7 UMP packets into whole messages per group and says what was wrong with a broken one. `MidiCiConversation` pairs requests with their replies, joins Property Exchange chunks and notices replies that never came. `MidiCiPropertyBody` undoes Mcoded7 and formats JSON without reordering its keys. `MidiSysExIdList` reads `MidiSysExIds.json`, the manufacturer names for SysEx IDs. `build\update-midi-sysex-ids.ps1` makes that file from the MIDI Association's published list; run it before a release.

MIDI Monitor uses `MidiCiCatalog`, `MidiCiFieldCodec` and `MidiSysEx7Assembler` too. It joins the SysEx packets it captures, and when one is a MIDI-CI message, its Details column shows the message's name from the catalog. It embeds the same `MidiCiCatalog.json` as an `RCDATA` resource, and its `Resources.resw` holds the catalog's title strings, the same keys MIDI Explorer has. When you add a `titleResource` to the catalog, add the string to both apps.

`ZipArchive` is the one zip reader and writer for every tool, and `Deflate` is the compression underneath it, written from RFC 1951 so no tool needs a compression library or Windows' own `tar.exe`. Both are plain C++ with no pch, so a project marks them `NotUsing`. `ReadStoredZip` and `BuildStoredZip` are the strict, uncompressed form Windows MIDI Glass content packs need: the local headers and the directory have to describe exactly the same files. `ZipReader` opens zips other apps made, including ones that put each file's sizes after its data, and checks every file against its checksum. `ZipWriter` writes a zip file under a temporary name and renames it when it's done, so a failure never leaves half a zip behind. The MIDI Troubleshooting app uses them for its report viewer and its zips. The tests are in the Windows MIDI Glass unit tests (`ZipArchiveTests`), which also check the deflate code against Windows' own MSZIP codec in both directions.

`MidiServiceAvailability` is how a tool tells the customer, once, that it can't use MIDI. `midiapp::EnsureMidiServiceOrExplainAsync(root, strings)` checks on a background thread, comes back to the UI thread, and when the service can't be used shows a dialog saying why: one message for Legacy API mode, which it reads from the registry without asking the service, and another for a service that won't start. It shows the dialog at most once per process and returns whether the service is available. Every GUI tool except MIDI Troubleshooting and Repair calls it as its main window loads, with the four `MidiServiceUnavailable*` strings from its own resources. Put startup calls that ask the service on the UI thread after this check, not before: in Legacy API mode they held the UI thread for good in Bluetooth MIDI Setup and Network MIDI Setup.

`ThemeBrushes` gives the parts of a window built in code brushes that follow the tool's own theme. A brush read from `Application.Resources` follows the Windows theme instead, so once someone picks Light or Dark in Appearance, text, dividers and panels built in code keep the other theme's colors. Each window's XAML lists the keys the tool uses as zero sized `Border` elements named for the key, with `Background="{ThemeResource key}"`, inside a panel the window passes to `midiapp::ThemeBrushes::Current().AddSource` before `WindowChrome::Initialize`, and to `RemoveSource` when it closes. `Get(key)` returns one brush per key that every caller shares, and `Refresh()`, called from each window's `ActualThemeChanged`, recolors those brushes, so nothing has to be rebuilt. A key missing from the panel is logged and falls back to the Windows theme. Because the brushes are shared, a theme change has to reach every window that uses them; Windows MIDI Glass applies Appearance to the library and every editor for that reason. Used by Windows MIDI Multitool, MIDI Monitor, MIDI Settings, Windows MIDI Glass, MIDI Clock, MIDI Player, MIDI Keyboard, MIDI Sound Module, MIDI Explorer and the SysEx tool.

`EventListWindow` is the event list window in Windows MIDI Sequencer (File > Event list, Ctrl+E) and the MIDI Player (the list button beside the title, Ctrl+E): every event of a song in time order, in a window of its own that the app's window owns. It filters by track, channel, type and text, follows playback ten times a second (scrolling by hand pauses it, and jumping playback picks it up again), and Enter or a double-click jumps playback to a row. It knows nothing about either app: the app hands it an `EventListSnapshot` of `EventListRow`s (`EventListRows.h`, plain C++ with no pch, so a project marks it `NotUsing`) and callbacks for where playback is, jumping, and, in the Sequencer only, editing and deleting. The list makes a row's item only when the row is on screen, so a file with a million events stays quick. Its words come from the app's resources through `MakeEventListStrings`, by key names both apps' `Resources.resw` share. It keeps its size, place, Follow, time format and types under the app's settings key with names starting `EventList`, through `MidiAppSettings::ReadNamedPlacement` and `ReadNamedValue`. It needs `UmpDescriber.cpp` too.

`XamlErrors.h` is header only. `midiapp::IsUnrecoverableXamlError(hr)` says whether an error raised through `Application.UnhandledException` leaves the app unusable even when it's marked handled. Today that's only "Layout cycle detected" (0x802B0014): after it, XAML stops laying out every window the app has open, so windows ignore the mouse and new ones never draw. Every tool's handler is one call to `midiapp::HandleUnhandledXamlException(args, policy)`, which logs the error to the tool's provider and marks it handled. With `XamlErrorPolicy::CrashWhenUnrecoverable` it lets the unrecoverable ones crash, so the crash dump shows what went wrong, and the crash handler opens MIDI Troubleshooting and Repair on its Crash dumps page. MIDI Sound Module and Windows MIDI Patchbay pass `XamlErrorPolicy::KeepRunning`: they keep running for the audio and routes other apps depend on. It uses the trace macros, so include it after the tool's `pch.h`.

`MidiAppTelemetry.h` holds the trace macros every tool uses: `MIDIAPP_LOG_INFO`, `MIDIAPP_LOG_WARNING`, `MIDIAPP_LOG_HRESULT_EXCEPTION`, `MIDIAPP_CATCH_AND_LOG` and the rest. Each tool's `Telemetry.h` declares its own provider class, defines `MIDIAPP_TELEMETRY_PROVIDER` and `MIDIAPP_TELEMETRY_EVENT_PREFIX`, and includes it, so a tool's events go to its own provider. Shared code compiled with a tool's `pch.h` can use the macros too.

`MidiAppStrings` is `GetString`, `FormatString`, `FormatCount` and `DescribeFileSize`, in `midiapp::resources`, reading the tool's own `Resources.resw`. Each tool's `StringResources.h` includes it and makes its `resources` namespace an alias for `midiapp::resources`.

`MidiAppStartup.h` is how every WinUI tool starts. A tool's `wWinMain` is one call to `midiapp::RunXamlApp<App>(startup)`. It registers the crash handler first, starts the STA apartment, runs the single instance check when `SingleInstanceKey` is set, and starts XAML. `XamlAppStartup` holds the steps a tool needs around that: `BeforeSingleInstance` for a launch that does one job and ends without a window, such as an elevated firewall helper; `HandOffToRunningCopy` to pass what this launch was asked to open to the copy already running; `BeforeStart`; and `AfterExit`, for finishing work a window left on another thread. Every tool compiles `SingleInstance.cpp` for it, even one that allows many copies. MIDI Troubleshooting and Repair sets `RegisterCrashHandler` to false, because a crash opens it.

`MidiAppBackgroundWork` is `midiapp::RunOnBackgroundAsync(work)`: it runs the work on the thread pool and comes back to the UI thread. If the window's queue is shutting down, it finishes on the thread pool instead, so check the window is still open before touching it. Use it for anything that calls the service, and for reading files. An exception from the work is logged and doesn't reach the caller.

`SpinButtons.h` is header only. `midiapp::UseTouchSpinButtons(box)` makes a `NumberBox` show its Compact spin pop-up only when a finger or a pen uses it, and no spin buttons for a mouse or the keyboard, which still have the mouse wheel and the arrow keys. Customers found the pop-up confusing with a mouse, and it covered what was next to the box. Call it instead of setting `SpinButtonPlacementMode`. The boxes a window's XAML names can go in one call, `midiapp::UseTouchSpinButtons({ FirstBox(), SecondBox() })`, and their XAML says Hidden, so none of them shows the pop-up before that call.

`PopupBackdrop.h` is header only. WinUI gives context menus the acrylic system backdrop, which takes on the window's tint and the color picked in Appearance, but not a `Flyout`, a `ComboBox`'s list, an `AutoSuggestBox`'s suggestions, or a `NumberBox`'s pop-up spin buttons, which keep their own gray fill and look out of place beside a menu. `midiapp::UseMenuBackdrop(flyout)` gives a flyout the menus' backdrop and see-through background. That makes the flyout a window of its own, which isn't kept inside the tool's window, so `midiapp::OpenTowardWindowMiddle(flyout, anchor)` opens it toward the middle of the window rather than off an edge, and `midiapp::AlwaysOpenTowardWindowMiddle(flyout)` does the same each time a flyout on a button opens. The lists and the spin pop-up can't have the backdrop: each is a `Popup` inside its control's template, and WinUI draws such a pop-up's backdrop offset by where the control is in the window, outside the pop-up, which leaves it see-through ([microsoft-ui-xaml#10087](https://github.com/microsoft/microsoft-ui-xaml/issues/10087)). So `midiapp::UseMenuBackdropForLists()`, called as each window starts, fills them with the color the menus show over the window, worked out the way WinUI's acrylic works it out, through the app's dark and light theme dictionaries and by watching focus for controls made before that. `WindowChrome` passes in the window's color each time it applies it, so the fill follows the color picked in Appearance, and high contrast keeps WinUI's own colors. `UseMenuBackdropForLists` also gives the shared Appearance flyout the backdrop. `midiapp::TintToolTips(useCustom, argb)` gives tooltips the color picked in Appearance, lifted a little toward white the way the menus' acrylic lifts it, through the app's dark and light theme dictionaries so high contrast keeps its own; call it as the window starts and when the color changes.

`MidiAppFileIo.h` is header only and plain Win32, with no pch, no WinRT and no WIL, so document code and the unit tests can use it. `midiapp::ReadFileBytes(path, maximumBytes)` reads a whole file. It refuses a file over the limit with `ERROR_FILE_TOO_LARGE` before it reads any of it. Any file a tool reads could come from someone else, so pick a limit that fits what the tool expects. `midiapp::WriteFileBytes(path, bytes)` writes the new file beside the old one, with `.writing` added to its name, and then swaps it in. If anything fails part way, the old file is left as it was and the temporary file is deleted. Both return the Win32 error, so a caller can tell a missing file from one it couldn't read. `midiapp::OverwriteFileBytes` rewrites a file in place. Use it only for a folder that lets a tool write a file but not delete it.

`MidiAppUtf8.h` is header only and plain Win32 too. `midiapp::Utf8ToWide` and `midiapp::WideToUtf8` convert between UTF-8 and the UTF-16 that Windows uses, and never throw. Bytes that aren't UTF-8 become the replacement character (U+FFFD), so a damaged name still shows. Use `midiapp::TryUtf8ToWide` instead when bad bytes mean the whole file should be refused. `midiapp::WithoutUtf8ByteOrderMark` drops the mark some editors put at the start of a UTF-8 file. Never convert by copying one character at a time, the way `std::wstring(text.begin(), text.end())` does. That turns every character outside ASCII into garbage.

`MidiAppJson.h` is header only, with no pch. `Windows.Data.Json` reads arrays and objects nested up to 512 deep (`midiapp::PlatformJsonNestingLimit`). One level deeper and its `TryParse` throws instead of returning false, so parse anything a tool didn't write itself with `midiapp::TryParseJsonObject` or `midiapp::TryParseJsonValue`, which never throw. Code that walks a JSON value by calling itself stops at `midiapp::MaximumJsonNestingDepth` (64) and treats anything deeper as broken.

`ChoiceList.h` is header only. It's the one way a tool fills a list a person picks from: a `ComboBox`, a `ListView`, a `RadioButtons` group, or an `AutoSuggestBox`'s suggestions. Every item is a `NamedChoice` (a name, a number and an optional text key) or an `EndpointChoice` (a name, an endpoint device id and an optional image), made with `midiapp::AppendChoice`, `AppendKeyedChoice` or `AppendEndpointChoice`. **Never add a boxed string as an item.** WinUI finds an item by comparing values, and two boxed strings with the same text are equal, so a list with two devices or two tracks of the same name can't tell them apart. A screen reader, or any other UI Automation client, that walks such a list goes round it forever, and the app stops responding. That hung Windows MIDI Multitool. Objects compare by identity, so every entry stays distinct, and they carry the number or id the code needs next to the text a person sees. Read a choice back with `ChoiceDisplayName`, `ChoiceValue` and `ChoiceKey`, or `SelectedChoiceValue` and `SelectedChoiceKey` on the list, and select one with `SelectChoiceByValue` or `SelectChoiceByKey`. Both types implement `ICustomPropertyProvider` (`ChoiceProperty.h`), so with no item template WinUI shows a choice's name, a screen reader reads it, typing in a list finds it, and `{Binding}` in a template loaded at run time can reach its properties. `ShowEndpointImages` gives an endpoint list a template that shows each endpoint's image (a bitmap or an SVG file) beside its name, so use it only on a list where every item is an `EndpointChoice`. An editable `ComboBox` sets `SelectedItem` to a boxed string when the typed text matches no item, and `ChoiceDisplayName` handles that too.

**An `EndpointChoice` always carries the endpoint device id.** Code that acts on a picked endpoint uses the id, not the name, because two endpoints can have the same name and a name can change. An entry that isn't an endpoint, such as "None" or "Any device", is a `NamedChoice`. So is a saved device that isn't plugged in and was saved by name only, keyed by that name, because there's no id to give it. `AppendEndpointOrNamedChoice` picks the right one for you.

## What a consuming project has to do

There is no `.props` file and no MSBuild import. Each app's `.vcxproj` lists these files with
explicit relative paths, so any build system that reads the project can see them:

1. `<ClCompile Include="..\midi-app-shared\*.cpp" />` — compile the shared sources.
2. `<ClInclude Include="..\midi-app-shared\*.h" />`
3. `<Midl Include="..\midi-app-shared\MidiAppShared.idl" />` — the shared runtime classes have to
   land in **the app's own winmd**.
4. Add `$(ProjectDir)` and `$(ProjectDir)..\midi-app-shared` to `AdditionalIncludeDirectories`
   for both `ClCompile` and `Midl`. `$(ProjectDir)` is needed because the shared `.cpp` files
   include the *app's* `pch.h`.
5. The app's `pch.h` must include `<winrt/MidiAppShared.h>`, `<microsoft.ui.xaml.window.h>` and
   `<winrt/Microsoft.UI.Composition.SystemBackdrops.h>` before the shared headers.

## Why source rather than a .lib or a WinRT component

The XAML markup compiler resolves `x:Bind` types from the consuming app's winmd. A static library
cannot contribute types to a winmd, and a separate WinRT component would mean shipping an extra
binary next to every tool. Sharing the source keeps each tool a single self-contained executable.

## Two namespaces, on purpose

| Namespace | Contains | Declared in |
|---|---|---|
| `MidiAppShared` | WinRT runtime classes used from XAML (`EndpointChoice`, `NamedChoice`) | `MidiAppShared.idl` |
| `midiapp` | plain C++ helpers (`MidiAppSettings`, `WindowChrome`) | ordinary headers |

They are deliberately different. App code lives inside `namespace winrt::<app>::implementation`,
where an unqualified `MidiAppShared::` binds to the **projection** namespace `winrt::MidiAppShared`
rather than to a plain C++ namespace of the same name. Giving the plain C++ helpers their own
name (`midiapp`) removes that trap instead of relying on every use site writing `::MidiAppShared::`.

## The one non-obvious detail

These types are in the `MidiAppShared` namespace, which is **not** the apps' root namespace. When
a runtime class sits outside `$(RootNamespace)`, cppwinrt names the generated headers with the
full namespace:

```
MidiAppShared.EndpointChoice.g.h      not  EndpointChoice.g.h
MidiAppShared.EndpointChoice.g.cpp    not  EndpointChoice.g.cpp
```

The projection is `<winrt/MidiAppShared.h>`; include it in the app's `pch.h` before any namespace
alias for it. Types in the app's own root namespace keep the short generated names, so the two
conventions sit side by side in the same project.

`NoteNames.h` is header only and plain C++. `midiapp::ParseNoteNumber` reads a note typed as a number or a name, such as `52`, `E2`, `F#0`, `Bb1` or `E2 (52)`. Its second argument is the octave of note 0, which tools take from `midiapp::middlec::LowestOctave()`, so a name reads with the middle C the customer picked. MIDI Sequencer's note boxes and Windows MIDI Glass's note boxes both use it, so a note typed in one reads the same in the other.

`MiddleC` is plain C++/WinRT with no pch and no WIL, so a project marks it `NotUsing`, and pch-free code and the unit tests can use it. It holds which octave the tool names middle C (note 60) in: 3, 4 or 5. `DefaultMiddleCOctave` under `HKCU\Software\Microsoft\Windows MIDI Services\Tools` is the default for every tool, and `OverrideMiddleCOctave` under a tool's own key is that tool's choice. A missing value isn't an error; any other number is ignored. Each tool calls `midiapp::middlec::Initialize` with its key once as it starts, from its `AppSettings::Load`, and `midiapp::middlec::NoteOctave(note)` after that, which asks the API's `MidiMessageHelper::GetNoteOctaveFromNoteIndex` with that octave. `MiddleCPanel` is the matching **Middle C** settings, with its words from the app's `MiddleC*` resource strings. Used by Windows MIDI Glass, MIDI Keyboard, MIDI Monitor, Windows MIDI Multitool, Windows MIDI Patchbay, the MIDI Player, MIDI Explorer, the Windows MIDI Sequencer and, without the panel, the `midi` console. See [Where is Middle C?](https://microsoft.github.io/MIDI/kb/where-is-middle-c/).

`CrashHandlerRegistration.h` is header only and plain Win32. `midiapp::RegisterCrashHandler()` is the first call in every GUI tool's `wWinMain` except MIDI Troubleshooting and Repair. It registers `midicrashhandler.dll` with Windows Error Reporting, so when the tool crashes, Windows opens MIDI Troubleshooting and Repair on its Crash dumps page. It finds the DLL next to the tool when installed, or in the Troubleshooter's build output folder in a development build, and does nothing if neither is there. See `midi-crash-handler\README.md`.
