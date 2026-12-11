# CommandKit

CommandKit keeps an app's commands and keyboard shortcuts in one place: the docking library's window commands, the app's own commands, and anything else that runs a command (menus, toolbars, a command line, scripts). It's plain C++ with no WinUI dependency, so unit tests can use it directly. Namespace: `commandkit`.

## What it does

- A registry of commands. Each one has an ID, a name, a group path ("Window > Panes"), a description, default shortcuts, a scope (everywhere, or one pane), and a flag for commands that do a standard Windows key's usual job.
- Shortcuts of one key chord ("Ctrl+Shift+M") or two in a row ("Ctrl+K, Ctrl+M"), converted to text and back.
- User shortcuts, saved as overrides in a JSON file on top of the defaults.
- Conflict detection: two commands with the same keys in the same scope, keys Windows reserves, and keys every Windows app is expected to keep.
- Key dispatch with scopes and two-key shortcuts. A scope alias (`AddScopeAlias`) lets one scope reach another, so commands scoped to one name can work in several panes.
- Commands with arguments that ask for what they weren't given (`CommandRun.h`). Each command lists its parameters (`Params.h`: name, type, prompt, default, range, choices, options), and is written as a C++ coroutine that asks with `co_await c.Ask(L"Count")`. An answer comes from the named arguments, then from plain answers in order, then from a prompt that the app's prompt host shows. Extra plain answers stop the run before it starts and say which ones are extra (`TooManyAnswers`). A script can't be asked: it gets the default, or the command stops and says what's missing.
- Values (`Value.h`): yes/no, whole numbers, numbers, text, references to things in the app, lists, and records. Answers are checked and converted to the parameter's type, with reasons in plain words ("Count is from 1 to 16.").
- Runs: `Start` runs a command with a source (key, menu, mouse, line, macro, script), and the run can be answered, given an option, taken back one question (`Back`), or canceled. A command that changes the document is one undo group in the app's undo stack (`IUndo`), discarded if the command is canceled or fails. `whyNot` says why a command can't run now.
- `Context::Withdraw(reason)` ends a command as Canceled without recording it, for a command that changed nothing because the user said no.
- History: every run reaches the run listeners when it ends, with its source, the answers it used, its result, and its messages. `Report` records something the app already did (a pane dragged with the mouse) as the command that does the same thing.
- Line names: every command has a one-word name for a command line (`NextPaneGroup`). `FindByName` accepts an ID, a line name, or a name.
- Listeners for shortcut changes (so menus can update their key text) and for commands being registered or unregistered (`Unregister`).
- Key capture (`SetKeyCapture`): while it's set, key presses go to the capture instead of running commands, so a shortcuts editor can record any key, including ones that are already assigned.
- Requests (`CommandRequests.h`): run commands for a script or another program, with no one there to answer questions. A request is bounded JSON: a format number, a target the app checks, and steps that name a command and its arguments. Every step is checked before any runs, including that each argument has the JSON type the catalog lists and that every required one is given. The target and each later step are checked again just before that step runs, since an earlier step can wait while the app changes. Nothing asks or opens a dialog box, the first step that doesn't finish stops the rest, and the results and errors come back as JSON with codes that aren't translated. `CatalogToJson` lists what the app's `RequestPolicy` allows, with each command's arguments as a JSON schema. This is the format and the runner only: nothing here listens for requests.
- A command palette's list (`CommandPalette.h`): `FindCommands` takes what was typed and gives the matching commands, best first, with their full names, groups, current keys and why each can't run. Every word typed must be in the name, group, id, line name, keys or description; names that start with it come first, then names where every word starts a word, then names that contain every word, then the rest, each in registration order. The app chooses which commands are listed and passes its own `whyNot`, because the palette has the focus while it's open and the registry's `WhyNot` reads the focus. The ShortcutsView library's `CommandPaletteView.h` shows it.
- Action hints for a status bar (`ActionHints.h`): what the thing under the pointer does, such as "Click or Space: Play or stop". Each element registers a provider that lists its commands and pointer gestures. The deepest element the pointer is over wins, and leaving it shows the one around it again. A command's keys are read when the pointer arrives, so they follow the user's shortcuts, and a command that can't run now is left out. The line is at most six hints and 300 characters. `Unregister` and `Close` clear the line at once, and a provider or sink that throws is logged and shows nothing. An element that never says the pointer left (it collapsed under it) is dropped the next time the pointer enters something at its depth or above it. `Refresh` asks the element under the pointer again, after something changes which commands can run. The docking library's `ActionHintAttach.h` connects it to WinUI elements. The line changes every time the pointer moves, so don't put it in a live region: tooltips and accessible names still tell screen readers what a control does.

Registry, palette, action-hint, request and consent operations run on the app's UI thread. The optional MCP pipe has its own I/O workers, which queue work to that thread.

## MCP adapter and stdio bridge

`McpProtocol.h` adapts the registry and format-1 runner to MCP. It supports the [2026-07-28 specification](https://modelcontextprotocol.io/specification/2026-07-28), with per-request metadata and `server/discover`, and the [2025-11-25 lifecycle](https://modelcontextprotocol.io/specification/2025-11-25/basic/lifecycle), with `initialize` and the initialized notification. It implements `ping`, `tools/list`, `tools/call`, JSON-RPC errors and request cancellation. It doesn't advertise resources, prompts, subscriptions or server-initiated requests.

Tool names are exact command IDs. Names, descriptions and argument schemas come from `CatalogToJson`. Each call runs one command through `RequestRun`, keeping its preflight, target checks, typed arguments, cancellation, results and existing undo behavior. The app must supply both policy callbacks. Missing policy callbacks fail closed. The app must verify which mutations support undo; `changesProject=false` is not proof that an operation is read-only. Dialog commands are refused. A host should list its supported commands and explain which operational commands remain unavailable.

The app supplies its current target. A client can echo the `com.microsoft.commandkit/target` metadata from `tools/list` when calling a tool. Without that metadata, the target is captured when the request arrives. It is checked again after consent, before execution. Successful calls return the format-1 result as both `structuredContent` and text. Canceling stops later work and suppresses the response; a command already running can finish, as documented by `RequestRun`. That command keeps its request ID and capacity until it finishes. Copy the same `ServerOptions`, or reuse its `executions` budget, across all connections and listener restarts. Busy commands keep their shared execution slots even after their connection closes.

`ConsentStore` starts disabled. The host supplies a prompt callback, checked persistence and a timer that calls `Expire`. It saves approvals only after the person allows them and the save succeeds. Pending requests expire after 60 seconds. Turning access off dismisses pending approvals; saved approvals remain until revoked. Call `Load` before enabling access. Store this data in the app's own user settings, never the MIDI Services configuration.

Consent identifies a client by its reported name and version plus the bridge identity. **These names aren't authentication.** The pipe's Windows ACL is the access boundary. Current-version discovery doesn't require consent; tool requests require client information and consent. The legacy initialization handshake waits for consent.

`McpPipe.h` supplies an optional current-user-only named pipe. It rejects remote clients, reserves the first pipe instance, limits input and output queues, and uses four cancellable I/O workers. `PipeCallbacks::dispatch` must queue callbacks in order onto the thread that called `Start`, normally the UI thread. A refused dispatch must not queue its callback. No worker runs a command. Stop accepting requests, close protocol sessions and stop the pipe before destroying the registry. Keep the registry and command handlers alive until their busy commands finish. The host clears its sessions during shutdown; stopped pipe generations cannot call a later host. No pipe exists before `Start`.

`bridge\MidiAppMcpBridge.vcxproj` builds a small console executable. An MCP client launches it with `--app <app-id>`. It connects to the already-running app; it doesn't launch the app or enable access. The bridge checks that the pipe server belongs to the current Windows user, sends a private greeting, then relays UTF-8 newline-delimited MCP. The server obtains the bridge executable path from Windows; the bridge reports its parent executable path. The bridge writes protocol messages only to stdout and diagnostics only to stderr. Closing stdin stops it. No new third-party dependency is needed.

Messages are limited to 256 KiB and 32 JSON levels. A connection has at most 16 pending requests, including canceled commands still running. The shared execution budget allows at most 64 commands across connections. The pipe admits at most four peers awaiting UI cleanup and at most 64 queued or running UI callbacks, with four slots reserved for cleanup. Invalid greetings don't queue cleanup; a disconnected peer releases its admission slot only after its UI cleanup runs. Consent allows at most eight pending identities, eight waiters per identity and 64 saved approvals. The host should show clear permission and connection errors, keep access off by default, let the person revoke approvals, and close active connections when approvals change.

## Text and resources

All user-facing text is in `src\Strings\en-US\CommandKit.resw`. The libraries read text through `commandkit::strings` (`Strings.h`): `Get(map, key)`, `Format`, and `FormatCount`. A missing string returns its key, never an empty string. A WinUI app that imports `CommandKit.props` gets the `.resw` in its resource index as the `CommandKit` map, and calls `commandkit::strings::UseAppResources()` (`AppResources.h`) once at startup, before it builds any window. Without that call (unit tests, tools without a resource index), text comes from the copy of the `.resw` that the build puts in `Strings\<language>\` next to the binary. An app that always calls `UseAppResources()` can turn those loose copies off with `SharedComponentsCopyLooseStrings=false`; they're on by default.

Commands keep one language for what they store and another for what they show. A choice parameter's `choices` are English values, used in saved text, scripts, and history, and its `choiceNames` are the same choices in the app's language, in the same order. `ChoiceName` gives the name to show for a choice. An answer always becomes the English value, and an English value after an underscore (`_Compact`) means English values only. Command IDs and line names stay English.

Without English names, an answer can be:

- the English value, whole; or a start only one value has, unless the translated names also give a match for it;
- a translated name, whole, or a start only one translated name has. Translated names are taken only when there's one for each choice.

Each list is checked in order: a whole entry is a match, but a second start found before it means no match.

When a choice's English name differs from its value ("Window title bars" for `TitleBars`), a parameter can set `choiceEnglishNames` to the English names in the same order. They're taken in every language but never shown, and the parameter then uses these rules instead:

- the English value, whole, or a start only one value has (if the same start also picks a choice by name, the name's choice wins);
- a translated or English name, whole (the app's language first), or a start only one choice's names have. A name that's in both lists counts once.

Parameters that don't set `choiceEnglishNames` keep the first set of rules.

## Building and using it

A project that uses CommandKit imports `CommandKit.props`, adds `$(CommandKitIncludeDir)` to its include path and `$(CommandKitLibDir)` to its library path, links `CommandKit.lib`, and references `$(CommandKitProject)`. The projects find each other through a `SharedComponents.props` file in a folder above them, which sets `CommandKitProps` and `WindowingProps` to the paths of the two props files.

The tests (`tests\CommandKitTests.vcxproj`) use TAEF from the Windows SDK (`$(WindowsSdkDir)Testing\`); set `TaefRoot` to use another copy.
