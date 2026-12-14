# MIDI Script engine

This folder is the shared engine that runs MIDI Scripts: small JavaScript programs that read, change and send UMP messages as they pass through an app. Windows MIDI Sequencer hosts it today, for input scripts and track scripts. Windows MIDI Patchbay and Windows MIDI Glass are planned hosts. Every host builds the same source, so a script behaves the same in each one.

The rules live in the contract, [MIDI-Script-contract.md](../../../../prototypes/midi-script/design/MIDI-Script-contract.md). This file says how the code is laid out and how to use it. When the code and the contract disagree, one of them is wrong: fix it, don't pick one.

The engine is QuickJS-ng 0.18.0, pinned by the overlay port in [`src/in-box/Libs/QuickJsNg/overlay-ports`](../../../Libs/QuickJsNg/overlay-ports) and built without its `libc` feature, so a script gets no files, timers or network.

## What's here

| File | What it does |
| --- | --- |
| `midi-script-api.json` | The API catalog (contract section 15.17): every global, constant, kind, field, raw name, reset word and `declare` setting. Everything else is made from it. |
| `generate-catalog.ps1` | Makes `MidiScriptCatalog.g.h` and `midi-script.d.ts` from the catalog. Never edit those two by hand. |
| `MidiScriptCatalog.g.h` | Generated. The kinds, fields and bit locations the engine reads. |
| `midi-script.d.ts` | Generated. TypeScript declarations, so VS Code completes and checks scripts. |
| `MidiScriptTypes.h` | Types the engine and its hosts share: values, names, limits, counters, the clock and text interfaces. No QuickJS, no WinRT. |
| `MidiScriptMessage.h/.cpp` | Reads and writes message fields, works out a message's kind, and builds messages for `reset`. |
| `MidiScriptScale.h/.cpp` | `scaleUp`, `scaleDown` and the other number helpers. |
| `MidiScriptVariables.h/.cpp` | How `run` and `shared` values read and write, scaled and plain. |
| `MidiScriptTokenScan.h/.cpp` | Runs after a script compiles. Refuses what QuickJS-ng still reads but a script can't use (BigInt literals, `async`, `await`, `yield`, `import` and generators), and finds the top-level function declarations. |
| `MidiScriptNoteTracker.h/.cpp` | Remembers the notes a script started, so the host can end them. |
| `MidiScriptConsole.h/.cpp` | The script's console: its last lines, and a limit on how many lines a second it can write. |
| `MidiScriptText.h/.cpp` | Turns a `TextId` into text from the host's resources, and fills in its arguments. |
| `MidiScriptJs.h` | Small helpers for QuickJS-ng values, used only inside the engine. |
| `MidiScriptInstance.h/.cpp` | One loaded copy of a script: its QuickJS runtime, limits, interrupt and calls. |
| `MidiScriptBindings.h/.cpp` | The objects a script sees: `m`, `forward`, `midi`, `run`, `shared`, `host`, `outputs` and `console`. |
| `MidiScriptStep.h/.cpp` | What a host uses. One script in one place in the host's routing. |
| `MidiScript.props` | Import it to build the engine into a project. |
| `conformance\` | The JSON conformance tests (contract section 16) and their scripts. |

## Using it in a host

1. Import `MidiScript.props` after the vcpkg settings. List `quickjs-ng` in the project's `vcpkg.json` with `"default-features": false`. The props file adds the overlay port, the sources and the include folders. The engine also uses `midi-app-shared\UmpMessageFacts.cpp`, which most hosts already build.
2. Make a `midiscript::Step` for each script in the routing. Give it `StepSettings` (the host kind, the names the host provides, limits, checking mode and what an error does with its message) and `StepServices` (a clock, an output, and the shared values, host values and text the host offers). Everything in `StepServices` has to outlive the step.
3. Call the step at these times. The ones that load a script compile it and run its top-level code on the calling thread, so keep them off the message path. The engine has no approval step of its own. Because loading runs the script's code, the host shows the script and gets the person's approval before it calls any of them.

| When | Call |
| --- | --- |
| The script is loaded or edited | `Load(text)` |
| Routing starts again, or the person turns a step back on after the breaker turned it off | `Restart()` |
| `IStepOutput::ReloadNeeded` was called (the script ran out of memory) | `Reload()`, scheduled off the message path. The breaker keeps its count, so a script that keeps running out of memory is turned off instead of reloading forever. |
| The person adds, renames or removes a name the host provides | `ChangeNames(names)` |
| Each message | `OnMessage(words, wordCount, timestamp, run, runCount)` |
| Routing stops | `Stop()` |

Every call in that table except `OnMessage` ends the notes the old copy started, by sending note offs through `IStepOutput::Deliver` with `ForwardFrom::Host`. So does the breaker, a script running out of memory, and destroying the step.

**Threads.** A step runs one call at a time. A message that arrives during a call waits for it to end. A call from inside a call (an output that feeds back into the same step) is refused with `MessageOutcome::NotRunning` instead of hanging. `IStepOutput::Deliver` is called with the step's lock held, so it must be quick, must not throw, and must never call back into the step.

**Timestamps.** Every forward and pass-through carries the timestamp the host passed to `OnMessage`. The note offs the host sends to end a script's notes carry 0, which Windows MIDI Services sends right away.

**Text.** Error text comes from the host's `ITextProvider`, so hosts can translate it from their resource files. The engine passes a `TextId` and arguments; `MidiScriptTypes.h` lists the ids. Errors from QuickJS itself, such as a syntax error, are in English.

## Changing the API

1. Change `midi-script-api.json`.
2. Run `pwsh -File generate-catalog.ps1`. It writes `MidiScriptCatalog.g.h`, `midi-script.d.ts`, and the conformance test for every message type and status, `conformance\catalog-kinds.js` and `.json`.
3. Update the contract in the same change.
4. Before you commit, `pwsh -File generate-catalog.ps1 -Check` has to pass.

Once a version is released, a name or number in the catalog never changes meaning.

## Tests

The tests are in [`src/in-box/Test/Apps/Midi2.MidiScript.unittests`](../../../Test/Apps/Midi2.MidiScript.unittests). They're TAEF tests, in three groups:

- **Core tests** check the pure code: fields, kinds, scales, variables, the token scan, the note tracker and the console.
- **Engine tests** check the real QuickJS engine with real time: the interrupt stopping `while (true) {}`, the memory limit and the reload after it, the stack limit, the globals a script gets, and the step's states.
- **Conformance tests** run every JSON file in `conformance\` with a fake clock. They check the contract, not the engine, so the same files will check any later engine and each host. `catalog-kinds.json` is generated from the catalog: for every message type and status (for type 1, whose status is a whole byte, every status the catalog knows and a sample of the rest), it checks the kind and every friendly and raw field a script reads, what writing every friendly field does to the words, and the words `reset` makes.

Build the test project, then run it from the output folder:

```powershell
msbuild src\in-box\Test\Apps\Midi2.MidiScript.unittests\Midi2.MidiScript.unittests.vcxproj /p:Configuration=Release /p:Platform=x64
cd src\in-box\vsfiles-sdk\out\tests\x64\Release
te.exe Midi2.MidiScript.unittests.dll
te.exe Midi2.MidiScript.unittests.dll /select:"@Name='*ConformanceTests*'"
```

The build copies `conformance\` to `MidiScriptConformance` next to the DLL. To run the files in another folder, add `/p:ConformancePath=<folder>`.

**Adding a conformance case.** Put the script and a JSON file in `conformance\`. The format is in contract section 16. The runner is strict: an unknown key, a word that isn't exactly 8 hex digits, or a message with the wrong number of words makes the file invalid, and the test fails. Error checks look for English words, because the runner uses English text.

## Not done yet

- **Parts of the per-kind test.** `catalog-kinds.json` checks `group` and `channel` only on types 2 and 4, because the engine asks the SDK which other types have them. It doesn't write raw fields or read with `fullScale`; the core tests cover those.
- **v2 and v3.** Tables, clocks, `onStart`, `onStop`, `onTick`, `onTransport`, Glass controls and SysEx aren't built. The runner rejects `tick`, `transport`, `control`, `tables` and `controls` as v2.
- **Hosts.** Only Windows MIDI Sequencer hosts the engine so far. Windows MIDI Patchbay and Windows MIDI Glass don't yet.
- **Speed.** Nothing has been measured through `Step`.
- **The stack limit.** In a Release build, the contract's 64 KB lets a script nest about 14 calls, because QuickJS-ng built with MSVC uses about 4.4 KB of stack for each one. 256 KB would allow about 58. The limit is waiting for a decision. Debug builds allow 8 times `Limits.StackBytes`, because a Debug build of QuickJS-ng uses about 7 times the stack for each call.
- **QuickJS versions.** The Sequencer app and its tests import `MidiScript.props`. Command scripts and real-time scripts in those projects both use QuickJS-ng 0.18.0. Other command-script hosts can still use the registry port.
