# Sequencer windowing migration: baseline, ledger and contracts

This folder holds the step 0 work for moving the MIDI Sequencer into a window with panes, a command list and saved layouts. Nothing here ships. It is design and tooling only, and no Sequencer source was changed to make it.

The base was the `dec-2026-work` branch at commit `423fe43517b13bc607f2c03414c44f05bfe04e61`.

## What is here

| File | What it is | Made by |
| --- | --- | --- |
| [contracts.md](contracts.md) | The infrastructure rules accepted and frozen for step 1: pane IDs, command shape and results, selection, object lifetimes, song switching, the edit history, keyboard order, AutomationId rules and file ownership. Per-feature command IDs stay candidates until mapped to canonical operations. The Stage view F11 and Esc behavior is accepted, and section 7.1 records it. | By hand |
| [feature-ledger.csv](feature-ledger.csv) | One row for each thing the Sequencer can do today, with the old entry point, the song operation, the proposed command ID, the pane or menu, undo and saving behavior, owner and evidence status. | The script, plus the curated rows |
| [feature-ledger-summary.md](feature-ledger-summary.md) | Row counts by family, kind, owner and command domain, plus anything the script could not place. | The script |
| [partial-ownership.md](partial-ownership.md) | Which session owns each `MainWindow*.cpp` file. Exceptions that let one session change a few lines in another's file are in section 9.1 of [contracts.md](contracts.md). | The script, from `ledger-map.psd1` |
| [code-event-inventory.csv](code-event-inventory.csv) | Every event handler the script found in code that XAML cannot see (menus and gestures built in code). It is the list the hand rows were checked against. | The script |
| [ledger-map.psd1](ledger-map.psd1) | The rules the script uses: which family, owner and pane each source file belongs to, and which key tables to read. | By hand |
| [ledger-curated.csv](ledger-curated.csv) | Rows the script cannot see (drag gestures, startup and shutdown, the remote-control map, key rules), and corrections to generated rows. | By hand |
| [ledger-evidence.csv](ledger-evidence.csv) | Where a row's behavior was checked after the move. Empty at step 0. Every row says "not yet checked" until a line is added here. A line says "checked in new UI" only when accepted checks on a named build saw the row's whole operation work through the entry points it names. Touch or pen input and Narrator announcements are the only parts that can be left out, and the reference says so when they are. Otherwise the line keeps "not yet checked", and its reference starts with "Partly checked" and says what was and wasn't seen. Builds and unit tests don't count. | By hand, steps 1 to 4 |
| [New-FeatureLedger.ps1](New-FeatureLedger.ps1) | The script that makes the ledger. | By hand |
| [baseline-test-results.md](baseline-test-results.md) | The Sequencer unit tests before any change: 724 passed, 0 failed, and the 3 tests that were skipped on purpose. | By hand |
| [performance-baseline.md](performance-baseline.md) | How startup time, memory and responsiveness are measured, with the consent steps. | By hand |
| [Measure-SequencerBaseline.ps1](Measure-SequencerBaseline.ps1) | The measuring script. It hasn't been run. A run starts the app and plays to the General MIDI Synth, so every run, and its check and self-test modes, needs a yes from the product owner just before. | By hand |

## Running the ledger script again

The script only reads source files. It does not start the app, open a MIDI device or touch the service.

From this folder:

```powershell
.\New-FeatureLedger.ps1
```

It writes `feature-ledger.csv`, `feature-ledger-summary.md`, `partial-ownership.md` and `code-event-inventory.csv` next to itself, and prints the row count, how many rows came from `ledger-curated.csv`, and the number of problems. It takes about 7 seconds, and the same source gives the same files.

Useful options:

- `-OutputFolder <folder>` writes the files somewhere else, so you can compare before you replace anything.
- `-SourceRoot <folder>` reads the Sequencer from another checkout.
- `-Check` writes nothing. It fails if a problem is found or a file in the output folder is out of date, so it can run in a build check.
- `-CompareWith <csv file or git revision>` also writes `feature-ledger-changes.md`, which lists rows that were added, removed or changed since the earlier ledger. Use it at step 4, with the commit that holds the step 0 ledger, to find behavior that exists in the new code and not the old, or the other way round.

The script reports a problem when a source file has no owner, a handler has no source, a curated row points at nothing, a generator or remote action is missing from the map, or gesture code has no hand-written row. It also reports one when the mapped command IDs in `MappedCommandList` in `AppCommand.cpp` don't match `MappedOperations` in the map, or a mapped ID has no row. Fix the map or the curated rows. Do not edit the generated files by hand.

A row whose command ID is mapped gets the source `mapped`. That means the ID was checked against the source and every way of starting it calls one operation. It doesn't mean the behavior was checked, so the row's evidence status doesn't change.

When a handler, menu item, setting, key or resource string is added to the Sequencer, run the script and commit the changed files with the code.

## Combined-source build, December 13, 2026

Source `c174a8c2eed33a40efbaea9f1b6a04f4d3636faf`, tree `4f6e67b75ca2ff9f46ebd3fb36ca192e044a8968`, passed both Release builds through the Sequencer target in `Midi2-AppSDK.sln`, with project references enabled.

| Platform | Exit code | Warnings | Errors | Sequencer EXE SHA256 |
| --- | ---: | ---: | ---: | --- |
| x64 | 0 | 0 | 0 | `559958FF2DC7CAAD52E83E66262C73ECC8352BE60E4D35EA0922A9A4238522A7` |
| ARM64 | 0 | 0 | 0 | `3319E844D8D339E36920D63A34CBDF0F36D2CF2BB289F6166E33C0D6C128CA49` |

All three compiler commands per platform used `/W4 /WX`. The MCP bridge references received `Release|x64` and `Release|ARM64`; each app copy matched its project output. Both PRI files have SHA256 `01EB82113250D35EC873A477DECC8A2EB4E3192BA7EFAEC0962F2CE87AD67CA0`. Their six resource maps matched the committed resources, including both newer-file warning strings and all six page-search strings.

This is build evidence only. No tests or app runs were part of these builds, and this combined candidate has no runtime acceptance. Earlier source-specific checks, including the partial C11 result and the independent warning startup check in the ledger, are separate. This is not a release and does not satisfy the requirement to ship the compatibility warning before scripting.

### Folder-help increment

Source `92c23c8753c96cf9b2194fb920b886fa05368953` passed a later Release x64 solution build with zero warnings or errors. Its single `SequencerSettingsPages.cpp` compile used `/W4 /WX /MP4`. The bridge received `Release|x64`, and its app copy matched the project output. All six resource maps matched; the only added resource was the exact `PerformanceFolderFallbackHelp` sentence.

The EXE SHA256 is `42B9F4E374C22D2C922B722253A362307316BFF65231A77C2D0D2A3ED6CA7F40`; the PRI SHA256 is `2B173D2FA146C2D89A396FDC0E54F36D58039F75EF218C53EAD455C7F07A0BA4`.

This text describes a missing chosen folder, not an unwritable existing folder. No tests or app runs were part of this build.

A separate x64 UI check on this same payload passed for the exact sentence, its placement below the folder buttons and before Kind of file, and readable two-line wrapping at the default Settings size (930-pixel pane width). Nothing was clipped or overlapping. Both existing Kind of file controls and their descriptions were present, with Standard MIDI File selected. No setting changed, no file dialog opened, and no playback or recording started.

Narrow-window wrapping was not established: one resize attempt reported completion but left the window size unchanged, and it was not retried. Actual recording or folder fallback behavior and ARM64 remain unverified. This partial visual result does not mark the whole Settings operation as checked.

## Measuring speed and memory

Read [performance-baseline.md](performance-baseline.md) first. No baseline numbers exist yet. Each invocation starts the Sequencer once and plays the sample sequence out loud through the General MIDI Synth for about 20 seconds. There is no batch, retry or `-Runs` option. Three measurements require three separate invocations with distinct labels and fresh just-in-time approval before each launch. It refuses settings that could add another MIDI message destination or input; the procedure explains the limits of that source-based check.

Use `-ConsentGiven` only after approval for that one named action. This also applies to `-SelfTest` (a hidden window and a temporary test settings key), `-CheckOnly` (a read-only settings check), and `-RestoreSettingsFrom` (only when requested). No live run is approved yet. Freezing the infrastructure contracts does not complete the baseline.

`-CompareFiles <a.json>, <b.json>` compares two earlier results and starts nothing.

## Starting step 1 before the live baseline

Pete chose to let step 1 start before the live speed and memory baseline is measured. This is an exception to the usual order. It's allowed only because two things are already in place:

- **The untouched baseline build is preserved.** A copy of the Release x64 build of `423fe43517b13bc607f2c03414c44f05bfe04e61`, with the files it needs to run, is kept outside the repository. Every file is read-only and has a recorded SHA-256 hash. The copy has never been run. Check every hash before using it, so the numbers come from the build that was preserved.
- **The infrastructure contracts are frozen.** See [contracts.md](contracts.md).

What the exception allows: source-only work in step 1. Code can be changed and compiled. It doesn't allow running the app, the unit tests or any tool. Every run still needs a yes from Pete just before, for that one run.

What it doesn't change: the live baseline is still owed. It hasn't passed, and it hasn't been waived. It stays an open gate for feature parity, so the new layout can't be called as fast as the old one until the preserved build and the migrated build have both been measured on the same PC. Per-feature command IDs that aren't mapped yet are still candidates too, as [contracts.md](contracts.md) says.

## Where this lives

These files are in `src\prototypes\midi-sequencer\design\migration`, next to the Sequencer design notes. Nothing in the build or the installer refers to the folder.

## Rules for this folder

- Plain, short sentences. en-US spelling. One line for each paragraph, bullet and table row.
- Nothing about other products. Describe what the Sequencer does and what a person can see.
- Nothing here reads or writes the MIDI Services configuration file. The measuring script only saves and restores the Sequencer's own settings key, and its self-test only writes and deletes a test key next to it.
