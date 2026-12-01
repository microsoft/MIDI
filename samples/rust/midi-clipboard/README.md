# MIDI clipboard formats sample (Rust)

Copies and pastes MIDI notes on the Windows clipboard in the formats Windows MIDI Sequencer writes and reads: `MIDI 2.0 Clip File`, `Standard MIDI File` and UMP word text. The formats are described in [MIDI clipboard formats for copy and paste](https://microsoft.github.io/MIDI/kb/midi-clipboard-formats/).

It uses the [`windows-sys`](https://crates.io/crates/windows-sys) crate for the Win32 clipboard calls. It doesn't use the Windows MIDI Services SDK, it never connects to the MIDI service, and it makes no sound.

## Build and run

Install Rust from [rustup.rs](https://rustup.rs/), then:

| Command | What it does |
| --- | --- |
| `cargo run -- copy` | Puts two notes on the clipboard in all three forms. Paste them into Windows MIDI Sequencer. |
| `cargo run -- paste` | Reads the `MIDI 2.0 Clip File` on the clipboard and lists its notes. Copy notes in Windows MIDI Sequencer first. |
| `cargo run -- show` | Prints the bytes `copy` would write and checks the reader against them, without touching the clipboard. |
| `cargo run` | `copy`, then `paste`. |

The [C++ sample](../../cpp-win32/midi-clipboard/) does the same thing and writes exactly the same bytes.
