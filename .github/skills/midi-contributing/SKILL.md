---
name: midi-contributing
description: >
  Write, review or submit a code change to Windows MIDI Services (microsoft/MIDI).

  USE FOR: implementing a fix or feature in this repository; deciding whether a change needs a
  servicing gate (KIR); reviewing a diff or a pull request; adding or changing user-visible
  strings; adding a transport, tool, test or sample; preparing a change for submission.

  DO NOT USE FOR: scoping or filing a defect before it is understood (use midi-bug-reports);
  documentation-only edits under docs/ that touch no code; using the shipped SDK in your own app.
---

# Contributing code to Windows MIDI Services

This code runs inside a Windows service, inside a kernel-mode-adjacent driver stack, and inside every music app on the machine. A crash here takes out MIDI for the whole PC, and much of it ships in Windows, where a bad change has to be serviced rather than simply patched.

Read [CONTRIBUTING.md](../../../CONTRIBUTING.md) for process, licensing and the CLA. This skill is about the change itself.

For client apps, libraries, plug-ins, or device firmware, see the [official MIDI 2.0 skill for agents](https://github.com/midi2-dev/MIDI2.0-Skill/blob/main/SKILL.md). Use this repository's skill for changes to Windows MIDI Services itself.

## Before you write anything

1. **Find out whether the code you are about to touch ships in Windows.** That single fact determines whether you need a servicing gate, and it is the most commonly missed requirement in this repository. See [references/kir-servicing.md](references/kir-servicing.md).
2. **Do not change public API surface without asking first.** The `Windows.Devices.Midi2` WinRT API ships in box and shipping applications have taken a dependency on it. Adding a method, changing a signature, renaming a parameter or renumbering an enum can break an already-shipped application. Propose it in the issue or PR and let the maintainers decide.
3. **New external dependencies must be declared explicitly** and must be available as a vcpkg port, because the internal build system that signs and ships this code requires it. For JSON, the only supported library is `Windows.Data.Json`.
4. **The configuration file is written through the API, never by hand.** See [the configuration file is off limits](#the-configuration-file-is-off-limits) below before you write anything that persists a setting.
5. **Match the surrounding code.** This repository has strong local conventions per project (naming, tracing, error codes, resource ids). Copy the neighboring file rather than importing a style from elsewhere.

## The six rules that get broken most often

### 1. Changes to shipping code must be wrapped in a servicing gate (KIR)

Any change to code that has already shipped in Windows must be selectable at run time, so it can be rolled back in servicing without rebuilding. The trigger is the **location of the file**, not the size of the diff: a one-line fix in `midisrv` still needs a gate.

**Read [references/kir-servicing.md](references/kir-servicing.md) before you write the change.** It is the only list of gate rules, and it changes. In short: gate in place as `if (gate) { new } else { original }`, always with the `else`, so the change can be rolled back and is cleaned up automatically when the gate is retired.

### 2. SAL-annotate every function parameter

Every named parameter on every function declaration gets a SAL annotation: `_In_`, `_In_opt_`, `_Out_`, `_Out_opt_`, `_Inout_`, `_In_reads_(n)`, `_Out_writes_(n)` and so on. This is what lets static analysis find the buffer and null-pointer defects that reviewers will not.

When a function is declared in a header and defined in a `.cpp`, the **definition uses `_Use_decl_annotations_` and bare parameters** — do not repeat the annotations:

```cpp
// MidiEndpointTable.h
HRESULT OnDeviceDisconnectedAlwaysTeardown(_In_ std::wstring const deviceEndpointInterfaceId) noexcept;

// MidiEndpointTable.cpp
_Use_decl_annotations_
HRESULT MidiEndpointTable::OnDeviceDisconnectedAlwaysTeardown(std::wstring const deviceEndpointInterfaceId) noexcept
{
```

For a function defined inline in the header, annotate the parameters there directly. Annotate COM method declarations too, including inside `STDMETHOD(...)`. Lambda parameters are not annotated.

### 3. en-US spelling everywhere, including identifiers

en-GB spellings are defects, not style preferences — in UI strings, `.resw` and `.rc` values, `#define` and variable names, comments, documentation and commit messages alike. The forms that actually get through are the `-our`, `-ise`/`-isation`, `-re`, `-ce` and doubled-`l` groups; the full do-not-write table is in the instruction file linked below.

```powershell
pwsh -File build\check_en_us_spelling.ps1 -Path <file or folder>
```

Run it before handing work back; it exits non-zero on a hit and understands `SNAKE_CASE` and `camelCase`, so it catches API-shaped identifiers that a plain word search misses. Rules and the word list: [.github/instructions/en-us-spelling.instructions.md](../../instructions/en-us-spelling.instructions.md).

### 4. User-facing strings live in resource files

Never hardcode a string a human will read. The project is localized, and a literal in code cannot be translated.

| Project type | Where the strings go | How to read them |
|---|---|---|
| WinUI 3 tools | `Strings\en-US\Resources.resw`, keyed by `x:Uid` | `x:Uid` in XAML, `StringResources::GetString` / `FormatString` in code |
| Console tools, service, transports | `resource.h` (`IDS_*`) + `Resources.rc` `STRINGTABLE` | `internal::ResourceGetWString(IDS_X)` / `ResourceGetHString` |

- Format with `std::format`-style `{0}` `{1}` placeholders, not `%1`. Keep any trailing space inside the resource string.
- A `.resw` key prefix matching an `x:Uid` is not enough: every localizable property needs its own key (`MyBox.Header`, `MyBox.PlaceholderText`, ...), or the literal in the XAML ships untranslatable.
- Renaming a resource key means changing it on **both** sides. A one-sided rename compiles and then fails at run time with a missing (empty) string. If a string renders blank, the id is missing from the `.rc`/`.resw`, not from your logic.
- Do **not** localize machine-parseable output: `mididiag` field and section labels, field values, device ids, and anything an app or script parses stay as constants.
- Adding entries to a `.rc` or `.resw` needs no servicing gate — resources are inert data. The code that *reads* them is the change, and in shipping code that does need one.
- Do **not** localize messages in a Trace Logging statement

### 5. Review your own change for the failure classes that hurt here

Before submitting, walk your diff against this list. Every one of these has caused a real, customer-visible defect in this project.

- **Use after free** — a `[this]` capture in an event handler, a coroutine parameter taken by reference, or a callback invoked after the owner was torn down.
- **Time of check to time of use** — a lock released between validating state and acting on it; a path validated and then re-opened; a "still pending?" check that is not part of the same atomic transition.
- **Escaping exceptions** — an exception leaving an `HRESULT`-returning function, a thread body, a `noexcept` function or a `fire_and_forget` coroutine terminates the process. In `midisrv` that is every MIDI app on the machine.
- **A module missing `<wil\cppwinrt.h>`** — WIL does not recognize `winrt::hresult_error`, treats it as unrecoverable and **fail-fasts**, so every `CATCH_LOG()` and `CATCH_RETURN()` in the binary becomes a crash site instead of a handler. Any module using both WIL and C++/WinRT needs the include in its precompiled header, first among the WIL includes.
- **Locks** — SRW locks are not recursive in any combination, including taking shared after exclusive on the same thread. Never call out (callback, COM, network, WinRT async) while holding a lock. Keep one global lock order.
- **Blocking inside an event handler or callback** — calling `.get()` on a WinRT async operation from a device watcher, DevQuery or socket callback holds a system callback thread. The watcher can be aborted for exceeding its notification budget and then goes permanently and silently blind; on an STA the same call trips a blocking-wait check or deadlocks outright. Queue the work to your own worker and return in microseconds.
- **Untrusted input** — the configuration file is writable by a standard user and the service runs as `LOCAL SERVICE`. Treat config JSON, device-supplied names and network packets as hostile.
- **Narrow/wide string conversion by iterator range** — `std::wstring(s.begin(), s.end())` on a UTF-8 string makes one `wchar_t` per *byte*, so every character outside ASCII becomes several garbage ones; `std::string(ws.begin(), ws.end())` truncates each `wchar_t` to a byte and loses data silently. Names reach us from devices, from the network and from users, so ASCII is not a safe assumption. Use `winrt::to_hstring` / `winrt::to_string`, `MultiByteToWideChar(CP_UTF8, …)` or the helpers in `Inc/wstring_util.h`. This shipped in the WinMM port names and reached customers. Beware that it hides in test helpers too: a helper that mangles the string on the way in makes the assertion compare mangled to mangled and pass.
- **Silent failure** — a `catch` that returns a default, a fallback that logs nothing, a wrong-type JSON value that quietly disappears. A defect you cannot see in a trace is worse than a crash.

The concrete patterns, the idioms that look correct and are not, and what to grep for: [references/code-safety-review.md](references/code-safety-review.md).

### 6. Never add to an interface that shipped in the baseline SDK

The SDK API is compared against a **baseline**: the `Windows.Devices.Midi2.winmd` in the last public SDK NuGet package. Apps are built against that winmd, so every interface in it is frozen. Adding a member to one, even at the end, changes its IID and breaks every app built against the baseline.

**The baseline today is Preview 11** (NuGet `0.99.92-preview.11`, tag `inbox-preview-11`). It will change when the next public SDK package is released, so **confirm the current baseline winmd with the maintainers before you change any `.idl` file.** Don't work it out from a version number or a tag name. For example, the older `preview-11` tag isn't the same as `inbox-preview-11`, and it doesn't contain the in-box transport APIs.

Before you edit an `.idl` file:

1. **Check whether the type is in the baseline winmd.**
2. **If it is, don't touch its existing interface.** Add a nested block with its own `[interface_name(...)]` (or `[static_name(...)]` for statics) and a new UUID in `Inc/midi_sdk_idl_defs.h`. Put it on the next version of that namespace's contract, and raise `[contractversion(n)]` in `MidiApiContracts.idl` if it hasn't been raised since the baseline. Mark it with a comment such as `// Added after Preview 11, so a new interface rather than a change to the one above`. `MidiNetworkConfiguredClient.idl` and `MidiApi.idl` show the shape.
3. **If the class already has an interface added after the baseline, add to that one.** Don't make an `IFoo3` or bump the contract again until a new baseline is released. Group additions so a class doesn't collect a pile of small interfaces.
4. **New types go on the new contract version too.**
5. **In the reference docs, mark each addition** "Added in version n of `<Contract>`", and update `docs/sdk-reference/MidiApiContracts.md`.
6. **Build the SDK and compare its winmd to the baseline winmd.** No interface, enum value or method that is in the baseline may be changed or missing. New interfaces and types are the only differences you should see.

Anything added after the baseline isn't frozen yet and can still change, but rule 2 in [Before you write anything](#before-you-write-anything) still applies: ask before you change public API surface at all.

## The configuration file is off limits

The `.midiconfig.json` file in `%ALLUSERSPROFILE%\Microsoft\MIDI`, and the registry value that names it, are implementation details. The schema, the file name, the folder and the registry value can change in any release, without notice.

Only two things may change that configuration:

- **The Windows MIDI Services API** — `Windows.Devices.Midi2.ServiceConfig` and the per-transport config types. It serializes access with the service, merges entries rather than rewriting the file, makes its own backups, validates the result, and updates the running service as well as disk. `SendUpdate` applies a section live; `SaveUpdate` persists it.
- **The in-box tools in this repository** — the MIDI Settings app, the `midi` console and the PowerShell module — all of which call that API.

So, when you add a setting: put it in the service and in the API, and let the tools drive it. Do not add a code path anywhere else that reads or writes the file.

And when you write, review or recommend a tool:

- **Never ship, publish or suggest a script or tool that opens, parses, edits, merges, backs up or restores the configuration file directly.** Hash checks, exclusive handles, before-images and temp-file swaps do not make it safe — they still race the service and the Settings app, still leave debris in `ProgramData`, and still break when the format changes.
- **Nothing outside Microsoft may ship a product that manipulates the file directly.** If the API cannot express what is needed, that is an API gap: file an issue. Do not fall back to the file.
- A developer-only tool in this repository that must touch the file directly has to carry the **UNSUPPORTED — DO NOT COPY THIS APPROACH** disclaimer, in the source and in its documentation, so that no one — and no agent reading the repository later — learns the pattern from it. Exact wording: [AGENTS.md](../../../AGENTS.md#the-configuration-file-is-off-limits).
- **One shipping exception:** the MIDI Settings configuration engine (`midi-settings/config-engine` and `MidiConfig.cpp`) works on the file directly. It applies to that code only, and comes with conditions. Read [the exception in AGENTS.md](../../../AGENTS.md#the-one-shipping-exception-the-midi-settings-configuration-engine) before you change it, and never use it as precedent for anything else.

## Verify before you hand it back

A change is not done because it compiles. In order:

1. It builds for **every** platform and configuration the project supports, not just x64 Release.
2. The relevant test suites pass, **and you rebuilt the tests**, not only the code under test.
3. The binary you tested is the binary you built — check timestamps or hashes, do not assume.
4. If you gated the change, you proved the gate by turning it off, rebuilding and re-running.
5. `build\check_en_us_spelling.ps1` is clean over what you touched.
6. `git status` is clean of incidental files, and `git diff` shows only what you meant to change.

Build commands, test runners, the stale-binary traps and how to prove a deployment is live: [references/build-and-verify.md](references/build-and-verify.md).

## What to say in the pull request

- Which files ship in Windows, and the servicing gate name covering them — or why none is needed.
- What you built and what you ran, including platforms and configurations, and the pass counts.
- **What you did not verify.** Missing hardware, an elevated step you could not perform, a platform you could not build. An honest gap is more useful than a confident summary.
- Any new external dependency, any change to public API surface, and any new file that has to be installed or registered.
- Tag AI-generated analysis as **"AI Generated Content"**, as the issue forms require.

## Things not to do

- Do not add features, refactors or "improvements" beyond the change being asked for. Churn in shipping code costs a servicing gate for no benefit.
- Do not fix a defect you have not reproduced. Scope it first with the **midi-bug-reports** skill.
- Do not delete or rename shipped API members to fix them. Public surface is additive only.
- Do not read or write the configuration file outside the service and the API, and do not produce a script or tool that does it — not for setup, not for backup, not for restore.
- Do not put message payload data in retail tracing. Pointers, byte counts, device ids and names are fine; the contents of a MIDI message are a privacy violation outside `_DEBUG`.
- Do not add tracing to the per-message hot path.
