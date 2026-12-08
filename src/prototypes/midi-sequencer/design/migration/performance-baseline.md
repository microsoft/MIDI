# Sequencer performance baseline

This page says how to measure three things before the windowing migration starts, and again after each big step, so the numbers can be compared: how fast the Sequencer starts, how much memory it uses with the sample song open, and how well the window keeps up while a song plays.

Nothing here has been run yet. The measuring script is written and syntax-checked. The baseline build is done. The person at the PC has to say yes before the first run.

## What gets measured

- **Startup.** The time from starting the app to the window showing, and to the sample song's name showing in the title bar.
- **Memory after the sample song is open.** Working set, private working set, private bytes, peak working set, handle count and thread count, taken five seconds after the song appears. Memory is taken again after playback.
- **How well the window keeps up.** A helper thread sends the window a do-nothing message about every 20 ms for the whole run and times each answer. That time is how long the screen would have been stuck. The script reports the median, 95th percentile, 99th percentile and worst time, and how many answers took longer than 50 ms and 100 ms. It does this three ways: while the app sits idle, while the song plays, and while the song plays with the Mixer open and being changed.
- **CPU use** of the app in each of those three phases, as a percent of one core.
- **The PC itself.** Processor, power plan, OS version, how busy the PC was before the run, and the date, so a difference can be explained later.

Each run is repeated three times, and the report shows the median of each number.

## What is not measured

Drawing notes, dragging clips, resizing panes and other mouse-only gestures. They would need the script to take over the mouse, and they would not be comparable after the layout changes. Those stay on the manual checklist for each migration step.

## How the script drives the app

It starts `midisequencer.exe --sample` and watches the window title. It moves the window to 1240 by 900 pixels at 100,100 (it never maximizes it) so every run and every PC uses the same size.

All input goes through UI Automation, which asks the controls to act: Play (`PlayButton`), the Mixer button (`MixerToggle`), up to four Mixer sliders, and the biggest scrollable area. It does not use the keyboard, the mouse, or the foreground window, so the person at the PC can keep working.

The sample song plays to the General MIDI Synth, so **it is audible, about 20 seconds per run**. Moving Mixer sliders sends controller messages to that same synth and makes the song count as changed, so the script puts the slider values back and chooses Discard when the app asks to save.

## Before a run: consent

Starting the app opens a MIDI Services session and plays notes, so it needs the person at the PC to say yes for this specific run. The same goes for the helper test (it makes a hidden window) and for any other live test that uses the screen or audio. The script refuses to start anything unless it is given `-ConsentGiven`, and that switch must only be added after that yes. A yes for one run does not cover the next one.

Ask just before running, in the same turn, and say what will happen: three launches of the Sequencer, about 20 seconds of audible playback each, about two to three minutes in total.

Do not run it while MIDI Services is being restarted, while notes are stuck on a device, or while the person is recording. Run it once, fix everything it shows, and then do at most one confirming run. A confirming run needs a new yes.

## Steps

Run these from `src\prototypes\midi-sequencer\design\migration`.

1. Build the app in Release, x64, from the commit being measured. For the baseline that is `423fe43517b13bc607f2c03414c44f05bfe04e61`. Build with low priority and at most four compile processes, since other builds may be running on the same PC.
2. Close any copy of the Sequencer that is running. The script stops if one is, and it never closes an app it did not start.
3. Run the helper test first, in the same yes as the main run. It starts no app and opens no MIDI session, but it creates a hidden message-only window inside the PowerShell process to test the timing code, so it needs the same consent. `.\Measure-SequencerBaseline.ps1 -SelfTest -ConsentGiven`
4. After the person says yes, run: `.\Measure-SequencerBaseline.ps1 -Label baseline-423fe43 -ConsentGiven`
5. Don't use the PC for heavy work during the run (a build, a video call, another playback). The script records how busy the PC was before it started and warns when it is over 40 percent.
6. Keep the JSON file the script writes (shown on the last line, in `%TEMP%\SequencerBaseline` unless `-OutputFolder` says otherwise). Copy it to a safe place. Do not commit it, because it names the PC.

The default app path is `src\in-box\vsfiles-sdk\out\midisequencer\x64\Release\midisequencer.exe` under the repository. Use `-Exe` to point at another build.

## What the script changes and cleans up

- It reads the app's own saved settings from `HKCU\Software\Microsoft\Windows MIDI Services\Tools\midisequencer` (window position, recent files and so on) and puts them back after every run. If that key did not exist before, it deletes it. This is the app's own settings, not the MIDI Services configuration.
- It writes one JSON result file.
- It closes only the app it started. If the app is still running 15 seconds after asking it to close, it stops that one process by its process ID.
- It does not touch MIDI Services, any device, or any other app.

## Comparing after a step

Use the same PC, the same power plan, a Release x64 build, and the same window size. Run the script again with a new label, and either compare on the spot or compare two saved files:

- `.\Measure-SequencerBaseline.ps1 -Label after-step-4 -ConsentGiven -CompareWith C:\path\baseline-423fe43-<time>.json`
- `.\Measure-SequencerBaseline.ps1 -CompareFiles before.json, after.json` (no app is started)

The table shows each median and the percent change.

## Proposed limits

These are suggestions for the person who owns the migration to confirm or change after seeing real baseline numbers:

- Startup (sample shown) no more than 20 percent slower than the baseline.
- Private working set after opening the sample no more than 15 percent higher.
- Window answer time while playing: the 99th percentile no worse than the baseline plus 10 ms, and no new answers over 100 ms.
- Any failed or timed-out answer is a defect to investigate, whatever the limit.

Differences smaller than the run-to-run spread (look at the three runs in the JSON file) are noise.

## What is already prepared

- Build: Release x64 from the baseline commit, finished with no warnings.
- Script: `Measure-SequencerBaseline.ps1`. It parses, its embedded C# compiles, and its helper test has not been run yet.
- Not done: any run of the app, so there are no baseline numbers yet.
