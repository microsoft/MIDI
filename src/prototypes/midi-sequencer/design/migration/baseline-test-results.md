# Sequencer baseline: unit test results

These are the results of the Sequencer unit tests before the windowing migration starts. After each migration step, run the same tests and compare. A step is not done if a test that passed here fails there.

## The baseline

| Item | Value |
| --- | --- |
| Branch | `dec-2026-work` |
| Commit | `423fe43517b13bc607f2c03414c44f05bfe04e61` |
| Newer Sequencer changes on the branch | None. `git log 423fe4351..dec-2026-work` was empty when this was recorded. |
| Run date | December 8, 2026 |
| Test project | `src\in-box\Test\Apps\Midi2.MidiSequencer.unittests` |
| Platform and configuration | x64 Release |
| Test runner | TAEF 10.104k (`TE.exe`, x64) |
| Build warnings | 0 warning lines in the SDK build and the test build (warnings are errors) |

The newest live-performance commits already in the baseline are `423fe4351` (GUI check fixes and the shared popup backdrop), `717c8c8b4`, `b7f4ab659` (Space on the Mute and Solo buttons, and held Enter), `28b469acd` (per-track Effects switch) and `22dc51db3` (engine timing fix). The ledger covers all of them.

## Result

`Summary: Total=724, Passed=724, Failed=0, Blocked=0, Not Run=0, Skipped=0`

There are no failing tests and no known pre-existing failures.

## Why 724 and not 727

The source has 727 `TEST_METHOD` entries. Three of them are in `ServiceTimingTests`, a class marked `Ignore`. They measure timing against the running MIDI service, so they only run when asked with `/runIgnoredTests`:

- `HowLateScheduledMessagesArrive`
- `HowLateAnEngineThreadWakes`
- `TheEnginePlaysThroughTheService`

Every other method ran, and each one passed. No method in the log is missing from the source, and none appears twice.

## How to run it again

Build the SDK first, because the tests project needs the Windows.Devices.Midi2 SDK output. Build modestly: low priority, and no more than four compiler processes. If the worktree path is long, build through a short junction. A long path breaks the vcpkg step that builds the MIDI 2.0 library.

Then run the tests:

```
TE.exe Midi2.MidiSequencer.unittests.dll /logOutput:Low
```

To run the three ignored timing tests too, use a quiet PC with the MIDI service running:

```
TE.exe Midi2.MidiSequencer.unittests.dll /name:*Timing* /runIgnoredTests
```

These tests do not open any windows and do not use hardware. They are not run as part of the baseline.

## What these tests do not cover

The unit tests cover the model, the editing rules, the playback engine, the file readers and writers, and the logic behind the key routing tables. They do not click through the window. The feature ledger (`feature-ledger.csv`) lists every user-facing feature and its evidence status. Anything the tests do not prove is marked "not yet checked" there until someone checks it by hand.
