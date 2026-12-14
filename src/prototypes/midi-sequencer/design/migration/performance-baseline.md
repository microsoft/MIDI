# Sequencer performance baseline

This page says how to measure three things before the windowing migration starts, and again after each big step, so the numbers can be compared: how fast the Sequencer starts, how much memory it uses with the sample song open, and how well the window keeps up while a song plays.

**Status: not run. There are no baseline numbers, and the baseline step is not complete.** The script is written, it parses, and its embedded C# compiles. Nobody has run `-CheckOnly`, `-SelfTest` or a measuring run. Each of those needs the person at the PC to say yes first.

Pete chose to put off these measurements while step 1 goes ahead with source-only changes. They're still owed: this gate hasn't passed and hasn't been waived. The untouched baseline build is preserved so it can be measured later. See [README.md](README.md#starting-step-1-before-the-live-baseline).

## What gets measured

- **Startup.** The time from starting the app to the window showing, and to the sample song's name showing in the title bar.
- **Memory after the sample song is open.** Working set, private working set, private bytes, peak working set, handle count and thread count, taken five seconds after the song appears. Memory is taken again after playback.
- **How busy the window's thread is.** A helper thread sends the window a do-nothing message (`WM_NULL`) about every 20 ms for the whole run and times each answer. The script reports the median, 95th percentile, 99th percentile and worst time, and how many answers took longer than 50 ms and 100 ms. It does this three ways: while the app sits idle, while the song plays, and while the song plays with the Mixer open and being changed.
- **CPU use** of the app in each of those three phases, as a percent of one core.
- **The PC itself.** Processor, power plan, OS version, how busy the PC was before the run, and the date, so a difference can be explained later.

The ping time is an **event-loop proxy**. A slow answer means the window's thread was busy and couldn't handle input then. It is not the time to draw a frame, and it says nothing about MIDI timing. A run that looks fine here can still draw slowly or play late.

Each invocation launches the app **once** and writes one result file. There is no `-Runs` option, launch loop or automatic retry. Collecting three measurements requires three separate invocations, each with a fresh just-in-time yes for its label. Keep the three files together to compare their spread; no script starts the next measurement.

## What is not measured

- Drawing notes, dragging clips, resizing panes and other mouse-only gestures. They would need the script to take over the mouse, and they would not be comparable after the layout changes. Those stay on the manual checklist for each migration step.
- Frame times and drawing cost.
- MIDI timing: when notes leave the app or reach the synth.

## What a run can reach

A run is not silent and not isolated from MIDI. The app opens a Windows MIDI Services session, connects to the General MIDI Synth and plays the sample song out loud. The Mixer sliders the script moves send controller messages to the same synth. The synth is shared, so anything else playing through it hears the run.

This is what the source says at the baseline commit (`423fe43517b13bc607f2c03414c44f05bfe04e61`). The script doesn't check it at run time.

- `--sample` opens the sample song and sets every track's output to the General MIDI Synth (`MainWindowDocument.cpp`, `SampleSequence.cpp`). If the synth isn't found, the tracks have no output until it appears. They never fall back to the default output.
- The sample has no controllers, no chords and no track inputs. Its controller lane is automation inside a clip, not an input.
- At startup and during playback preparation, the app connects to the outputs it needs: each track's output, the chord output (only when Play chords is on and the song has chords), the metronome, any clock outputs, and time code when it's on (`MainWindowPlayback.cpp:361-585`). It opens inputs for armed tracks or held-key arpeggiators, live controls, a transpose keyboard, and a clock to follow when that's on. Learn and listen inputs open only when someone uses those buttons, and the script doesn't.
- Input echo uses the opened track sources (`MainWindowPlayback.cpp`, `OnSourceMessage` and `UpdateEchoRoutes`). The sample has no track sources or learned controller mappings (`SampleSequence.cpp`, `MainWindowLiveControls.cpp:713`). With remote control, transpose input and follow-clock input refused by the settings check, this run has no declared MIDI input or echo route. The endpoint catalog still enumerates device information; this is not a promise of no interaction with MIDI Services.
- Remote control creates a per-process bidirectional virtual MIDI endpoint for commands and feedback when it's on (`MainWindowRemote.cpp:67`, `RemoteEndpoint.cpp:25-70`). The check refuses it entirely.
- Auto-save only runs for a song that has a file, so the sample writes no song file.

Some of those connections come from the app's settings. Before it launches anything, the script reads them and refuses to run if any could reach a device other than the synth:

| Setting | Refused when |
| --- | --- |
| Remote control | It's on. |
| Metronome | It's on and plays to a chosen device. On with no device chosen plays to the synth, which is allowed. |
| Clock outputs | Any output names a device, or the setting can't be read as a list. |
| Time code | It names a device and isn't turned off. The app treats it as on when the on/off flag is missing. |
| Follow clock | It names a device and is on. |
| Transpose keyboard | It names a device. |
| Play chords | It's on and a default output is chosen. The sample has no chords, but the check doesn't rely on that. |

The script also refuses when:

- A setting it reads is stored with the wrong type or can't be parsed.
- Unfinished performance recordings are waiting. The app offers to recover them when it starts, and that would get in the way.
- Any copy of the Sequencer is running. The script never closes an app it didn't start.
- The app isn't built, or the Discard button text can't be found in the app's resource file.
- The executable has been renamed. Use `midisequencer.exe`, so the running-app checks can identify it.

That is the scope supported by the source and settings check: **with the reviewed build and unchanged settings, the declared MIDI message destination is the General MIDI Synth.** The script checks only the actual Sequencer settings key; checking a different key would not constrain the app. It can't see which endpoint each message reaches, and it trusts the source at the commit it was written for. It does not force message-level isolation or prevent another process from changing settings after the check.

The synth ID comes from `MidiSynthManager::EndpointDeviceId()`. The directory resolves an endpoint ID first, then its saved name if the ID is unavailable (`EndpointDirectory.cpp:185-245`). This means the settings check alone is not proof of the connected endpoint: device changes or an ambiguous fallback name must be accounted for before consent. If that cannot be established, refuse the run rather than claim synth-only isolation. If a later build adds a connection path, update this review and the check before requesting consent. Refuse the run if the build's routing or concurrent settings changes cannot be accounted for.

## Consent

Each of these needs the person at the PC to say yes, just before, for that one named action. A yes for one doesn't cover the next.

| Action | What it does |
| --- | --- |
| `-CheckOnly -ConsentGiven` | Reads the app's settings, the unfinished recordings folder and the process list, and reports whether a run would be refused. It launches nothing and changes nothing. |
| `-SelfTest -ConsentGiven` | Tests the helpers. It creates a hidden message-only window inside the PowerShell process, writes and then deletes a test key next to the app's settings, and writes and deletes a test snapshot file. It starts no app and opens no MIDI session. |
| `-Label <name> -ConsentGiven` | One launch of the Sequencer, about 20 seconds of audible playback plus startup, settling and cleanup. Allow about one minute; a slow startup or close can take longer. The invocation exits without launching again. |
| `-RestoreSettingsFrom <file> -ConsentGiven` | Puts the app's settings back from a snapshot. Only when the person at the PC asks for it. |

When asking, name the label and say what will happen, using the table above. Don't run anything while MIDI Services is being restarted, while notes are stuck on a device, or while the person is recording. After a run finds a problem, stop and fix it before at most one confirming run. A confirmation and each additional baseline measurement need their own new yes. Never put these invocations in a loop or chain them behind one approval.

## Steps

Run these from `src\prototypes\midi-sequencer\design\migration`.

1. Use the build being measured. For the baseline, use the preserved copy of the untouched Release x64 build of `423fe43517b13bc607f2c03414c44f05bfe04e61`. Don't build it again. Check every file against its recorded SHA-256 hash first, pass its `midisequencer.exe` with `-Exe`, and write the exe's SHA-256 down with the result, because the script doesn't record it. For a later step, build Release x64 from the commit being measured, with low priority and at most four compile processes, since other builds may be running on the same PC.
2. Leave any running copy or unfinished performance recording to the person at the PC. Don't close their app or recover a recording on their behalf. Any setup launch or settings change needs separate approval.
3. With a yes for this check: `.\Measure-SequencerBaseline.ps1 -CheckOnly -ConsentGiven`. If it says a run would be refused, stop. Any necessary settings change must use the app's Settings, not a registry edit, and needs its own approval before proceeding.
4. With a yes: `.\Measure-SequencerBaseline.ps1 -SelfTest -ConsentGiven`.
5. With a yes for this one named launch: `.\Measure-SequencerBaseline.ps1 -Label baseline-423fe43-run-1 -ConsentGiven`.
6. Don't use the PC for heavy work during the run (a build, a video call, another playback). The script records how busy the PC was before it started and warns when it's over 40 percent.
7. Keep the two files the script writes in `G:\midi-scratch\sequencer-baseline` (or `-OutputFolder`): the result, `<label>-<time>.json`, and the settings snapshot, `<label>-<time>-settings.json`. Don't commit them, because they name the PC.
8. Inspect the result and cleanup before considering another measurement. Only after a fresh yes, repeat step 5 in a separate invocation with `baseline-423fe43-run-2`, then later with `baseline-423fe43-run-3` after another fresh yes. Approval for run 1 is not approval for either later launch.

The default app path is `src\in-box\vsfiles-sdk\out\midisequencer\x64\Release\midisequencer.exe` under the repository. Use `-Exe` to point at another build.

## Cleanup and stopping

After each run the script cleans up one step at a time. Each step is reported on its own in the result file (`Cleanup` and `CleanupNotes`), so one failure doesn't hide another.

1. **Playback.** It presses Stop, which sends the note-offs, then waits up to 5 seconds (`-StopTimeoutSeconds`) for Play to show off. The app shows Play on only while it's playing.
2. **Ping.** It stops the helper thread and checks that it finished.
3. **Mixer sliders.** It puts them back, but only when playback is confirmed stopped.
4. **Close.** Only when playback is confirmed stopped, it asks the app's window to close, chooses Discard when the app asks to save, and waits up to 30 seconds (`-CloseTimeoutSeconds`) for that process to exit.

The script never force-kills the app. Killing it would skip Stop, so notes could stay stuck. If playback isn't confirmed stopped, the app is left open so the person at the PC can stop it from the app.

The invocation fails, and no retry or further launch starts, if any of these happens:

- A run fails.
- A cleanup step isn't verified.
- The settings no longer match the snapshot before a run.
- The settings don't match the snapshot after restoring.
- The Mixer or its writable sliders cannot be found, a UI Automation edit fails, or the result cannot be written. The script never substitutes sliders from another pane.

When it stops with something left over, it prints `STOPPED`, what it knows, and what not to do. Then ask the person at the PC. Don't kill the app, send a panic or restart a service to recover.

Pressing Ctrl+C isn't a supported way to stop a run. If it happens, read what the script printed and ask the person at the PC before doing anything else.

Exit codes: 0 done, 2 no consent, 3 preflight refused, 4 a measurement or report failed without an unresolved cleanup failure, 5 cleanup wasn't verified or the settings weren't put back.

## What the script changes

- **The app's own settings**, in `HKCU\Software\Microsoft\Windows MIDI Services\Tools\midisequencer` (window position, recent files and so on). This is not the MIDI Services configuration. Before any launch, the script saves them to the snapshot file, flushes it, and reads it back to check it. After each run, once the app it started has exited and no copy of the Sequencer is running, it puts them back and reads them again to check. It never restores while the app is running, because the app writes its settings when it closes. If the settings can't be put back, the script prints the snapshot path and the `-RestoreSettingsFrom` command to use when asked.
- **Files** in the output folder: the result and the settings snapshot.
- **MIDI**: through the app, a Windows MIDI Services session, playback to the General MIDI Synth, and controller messages from the Mixer sliders. The script itself doesn't start, stop or restart any service.

## Comparing after a step

Use the same PC, the same power plan, a Release x64 build, and the same window size. Also use the same installed Windows MIDI Services SDK runtime and Windows App SDK runtime, and write down their versions with each result. The app doesn't say which `Windows.Devices.Midi2.dll` it loads. If the SDK's classes are registered on the PC, Windows can use that registered copy instead of the one next to the exe, so a different runtime can change the numbers. Each new launch still needs fresh approval. Run once with a new label, and either compare that measurement on the spot or compare two saved files:

- `.\Measure-SequencerBaseline.ps1 -Label after-step-4-run-1 -ConsentGiven -CompareWith G:\midi-scratch\sequencer-baseline\baseline-423fe43-run-1-<time>.json`
- `.\Measure-SequencerBaseline.ps1 -CompareFiles before.json, after.json` (no app is started)

The table compares the metrics in those two files, including the ping percentiles, and their percent change. It does not combine independently approved launches. Compare all three result files from each revision when judging run-to-run spread.

## Judging a difference

There are no approved number limits. A regression beyond run-to-run variation (compare the three separately approved result files) needs an explanation and a fix or Pete's approval. Variation within that spread does not establish a regression.

Any failed or timed-out ping answer is a defect to investigate. Remember that the ping is an event-loop proxy: a better ping time doesn't prove faster drawing or better MIDI timing.

## What is already prepared

- Build: Release x64 from the baseline commit. It finished with 2 compiler warnings that are in the baseline source (C4456 in `TimelineBar.cpp` and C4864 in `MainWindowGeneratorKit.cpp`). The app project doesn't treat warnings as errors.
- Preserved build: a copy of that untouched build, with every file it needs to run, is kept outside the repository. Every file is read-only and has a recorded SHA-256 hash. The copy has never been run.
- Script: `Measure-SequencerBaseline.ps1`. It parses, and its embedded C# compiles. The settings snapshot format was checked with made-up data, without touching the registry, to read back exactly in Windows PowerShell 5.1 and PowerShell 7.
- Not done: `-CheckOnly`, `-SelfTest`, and any run of the app. There are no baseline numbers yet.
