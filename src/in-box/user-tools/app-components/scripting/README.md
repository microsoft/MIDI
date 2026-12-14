# Command scripts for MIDI apps

`CommandScript` runs JavaScript against a CommandKit registry. It knows nothing about songs, devices, or playback. It uses QuickJS-NG because the same public vcpkg baseline the apps already use has a static Windows port for x64 and ARM64. There is no private engine or new overlay. The app links the engine, not its command-line tools or optional `libc` feature. See the [third-party notices](ThirdPartyNotices.txt).

Import `CommandScript.props` in a project that already consumes CommandKit. Add `quickjs-ng` with `default-features: false` to its vcpkg manifest. Create the session on the registry's UI thread. Supply the original target ID and a `RequestPolicy` that can check the current target and allowed commands. Call `Advance()` on separate UI turns until the state is no longer `Running`. `Cancel()` also belongs on that thread. The registry must stay alive until any command already in progress finishes.

The script is a JavaScript generator body. `midi.list()` returns the allowed catalog entries. `yield midi.run(id, args)` sends one typed step through `ParseRequest` and `RequestRun`, then returns its format-1 result. Check `status` and `error`; a refused command does not throw. `midi.print(string)` adds a line to the output, as does a final return value. The app displays `Output()` and `Error()` as plain text. No modules, file handles, network APIs, timers, or process APIs are installed. This host does not run promise jobs.

Each run gets a fresh runtime. The source limit is 64 Ki UTF-16 code units, the output limit is 16 Ki code units, the JavaScript heap limit is 16 MiB, and the stack limit is 256 KiB. An interrupt limits a JavaScript turn to 200 ms. The host checks a 10-second wall-clock deadline on each advance, including while a command is busy. A run can submit up to 32 commands; CommandKit also checks its normal request and argument limits. These limits do not interrupt a native command midway through its work.

There is no script-wide undo transaction. Each command keeps its normal undo behavior, including commands that cannot be undone. Cancel prevents new commands, not effects already applied.
