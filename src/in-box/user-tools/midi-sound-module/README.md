# Windows MIDI Sound Module

Windows MIDI Sound Module turns SoundFont 2 banks (`.sf2` files) into synths that any MIDI app on the PC can play. Each synth you add gets its own MIDI endpoint, so a DAW, a notation app or the MIDI console sees it like any other device. You can run several synths at once, and they all play through one audio device.

It's one of the in-box MIDI tools, and it installs with the rest of them in the Tools installer. Each synth is a virtual device, so the app needs a Windows MIDI Services service that has the latest Virtual Device fixes.

## What it does

- **Loads a bank from anywhere on the PC.** Pick an `.sf2` file, or drag one or more onto the window, and the app makes a synth from each one. Every file is treated as hostile: the loader checks every size, count and index before it uses it, and a damaged file shows an error on its card instead of taking the app down.
- **Publishes one MIDI endpoint per synth.** Each synth is a virtual device created through the Windows MIDI Services SDK. It listens on group 1, all 16 channels. The endpoint keeps the same id across restarts, so apps find it again.
- **Plays MIDI 1.0 and MIDI 2.0 messages.** MIDI 2.0 adds 16-bit velocity, 32-bit controllers, bank and program in one message, registered controllers, per-note pitch bend, per-note controllers, per-note management and the pitch 7.9 note attribute.
- **Plays MIDI 2.0 notes at an exact pitch.** A note with a pitch 7.9 attribute plays at that pitch, even between keys. The note number then only names the note, so a sender can reuse note numbers freely. On a melodic channel the pitch picks the bank's samples, so the note sounds the same whatever its number. On a drum kit the note number still picks the drum, and the pitch tunes it.
- **Follows General MIDI 2 on drum channels.** A channel playing a drum kit ignores modulation, the pedals, the sound controllers at CC 71-78, pitch bend, channel pressure, pitch bend sensitivity, and fine and coarse tuning, and master tuning doesn't change the pitch of a drum either. Lifting the damper or sostenuto pedal still works, so a melodic note can't get stuck. That covers channel 10, a channel set to drums, and any channel where a bank select chose a kit.
- **Lets channel 10 play a melody.** Under General MIDI 2 bank addressing, bank select MSB 121 with a program change makes any channel melodic, channel 10 included, and MSB 120 makes it a drum channel again.
- **Answers the same MIDI-CI as the in-box General MIDI synth.** That means Discovery, the endpoint inquiry, Process Inquiry, and Property Exchange with `ResourceList`, `DeviceInfo`, `ChannelList` (with subscriptions), `ProgramList` and `ChCtrlList`. `ProgramList` lists the bank's own presets, split into melodic programs and drum kits. `ChCtrlList` lists the 17 controllers a melodic channel responds to and the value each one resets to. Drum channels link to a second list of the 9 that still apply to them.
- **Tells an app how each channel is set.** Process Inquiry's MIDI Message Report sends back a channel's pitch bend, controllers, bend range, tuning, program and bank, and channel pressure. An app can ask for everything or only what differs from the reset values. A value that arrived as a 32-bit MIDI 2.0 message comes back exactly as it was sent.
- **Plays through WASAPI, shared or exclusive.** Shared mode uses the smallest period the device allows. Exclusive mode lets you pick a 3, 5, 10, 20 or 40 ms buffer. The app lets go of the audio device 5 seconds after the last note stops, so other apps can use it, and opens it again when a note arrives.
- **Behaves like the other MIDI tools.** It has the same title bar, appearance settings and always-on-top button. It can start with Windows, start minimized, and keep running in the notification area when you close the window.

## What it doesn't do yet

- No ASIO output.
- No SoundFont 3 banks (compressed samples). The card says so when you pick one.
- No DLS banks.
- No translated strings yet. Every string is in `Strings/en-US/Resources.resw`, including the names the synths send over MIDI-CI, so adding a language is a matter of adding a folder.
- The icon is a placeholder.

## Folders

| Folder | What's in it |
| --- | --- |
| `src/in-box/user-tools/midi-sound-module` | The WinUI 3 app. It uses the shared files in `src/in-box/user-tools/app-components/midi-app-shared`. |
| `src/in-box/user-tools/midi-sound-module/engine` | The synth engine as a static library: the SoundFont parser, the voice engine, MIDI-CI and Property Exchange, and the WASAPI output. It has no UI code, so the tests can use it directly. It reuses the in-box synth's reverb and chorus from `src/in-box/Libs/MidiSynthLib`. |
| `src/in-box/Test/Apps/Midi2.MidiSoundModule.unittests` | TAEF tests for the parser (including a test that damages thousands of banks at random), the voice engine and MIDI-CI. They build their own small banks in memory, so no `.sf2` file is needed. |

Synths are saved to `%LOCALAPPDATA%\Microsoft\MIDI Sound Module\synths.json`. The app reads that file as untrusted input too. If the file is there but can't be read, or holds something the app can't use as it is, the app says why and doesn't start. That way it never saves an empty list over your synths. Fix the file, or move it somewhere else to start with no synths. App settings are under `HKEY_CURRENT_USER\Software\Microsoft\Windows MIDI Services\Tools\midisoundmodule`.

## Building

Open `src/in-box/Midi2-AppSDK.sln`, pick `x64` or `ARM64`, and build the `midisoundmodule` project. That also builds the engine and the Windows MIDI Services SDK. The app lands in `src/in-box/vsfiles-sdk/out/midisoundmodule/<platform>/<configuration>`. It runs unpackaged, so the Windows App SDK runtime and the Windows MIDI Services SDK runtime have to be installed.

`build\build-all.ps1` builds it along with everything else in that solution and adds it to the Tools installer, with a Start menu shortcut named MIDI Sound Module.

To run the tests, build `Midi2.MidiSoundModule.unittests` and run it with TAEF:

```powershell
te.exe src\in-box\vsfiles-sdk\out\tests\x64\Release\Midi2.MidiSoundModule.unittests.dll
```

## The name

A sound module is a MIDI instrument with no keys: MIDI goes in, and sound comes out. Each synth the app makes works like one. SoundFont is Creative's trademark, so the app doesn't use it as a product name. It still says "SoundFont 2" where it means the file format. Names inside the code that describe the format, like the engine's `SoundFontSynth` namespace and `SoundFontSynthEngine.vcxproj`, stay as they are.

## Replacing the icon

The window and taskbar icon is `Assets/AppIcon.ico`. To replace it, make a new one from a square PNG with `build\make_app_icon.ps1`.

## Trademarks

SoundFont is a registered trademark of Creative Technology Ltd.
