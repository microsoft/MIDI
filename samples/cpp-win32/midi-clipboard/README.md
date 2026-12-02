# MIDI clipboard formats sample (C++, Win32)

Copies and pastes MIDI notes on the Windows clipboard in the formats Windows MIDI Sequencer writes and reads: `MIDI 2.0 Clip File`, `Standard MIDI File` and UMP word text. The formats are described in [MIDI clipboard formats for copy and paste](https://microsoft.github.io/MIDI/kb/midi-clipboard-formats/).

This is plain Win32 and the C++ standard library. It doesn't use WinRT or the Windows MIDI Services SDK, it never connects to the MIDI service, and it makes no sound.

## Build

Open `midi-clipboard-cpp.vcxproj` in Visual Studio 2022 or later and build it, or from a Developer Command Prompt:

```
msbuild midi-clipboard-cpp.vcxproj /p:Configuration=Release /p:Platform=x64
```

It's one file, so this works too:

```
cl /nologo /EHsc /std:c++20 /W4 main_midi_clipboard.cpp user32.lib
```

## Run

| Command | What it does |
| --- | --- |
| `midi-clipboard-cpp copy` | Puts two notes on the clipboard in all three forms. Paste them into Windows MIDI Sequencer. |
| `midi-clipboard-cpp paste` | Reads the `MIDI 2.0 Clip File` on the clipboard and lists its notes. Copy notes in Windows MIDI Sequencer first. |
| `midi-clipboard-cpp show` | Prints the bytes `copy` would write and checks the reader against them, without touching the clipboard. |
| `midi-clipboard-cpp` | `copy`, then `paste`. |

The [Rust sample](../../rust/midi-clipboard/) does the same thing and writes exactly the same bytes.
