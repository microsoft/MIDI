---
layout: sdk_reference_page
title: MidiFileReadStatus
namespace: Windows.Devices.Midi2.Utilities.Files
type: enum
description: Describes the outcome of reading a MIDI file
---

`MidiFileReadStatus` is reported by [`MidiFileReadResult`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiFileReadResult/) and tells you why a read did or did not produce a sequence.

## Values

| Value | Numeric Value | Description |
| ----- | ------------- | ----------- |
| `Success` | `0` | The file produced a usable sequence. Check `Truncated` and the track counts on the result |
| `NotAMidiFile` | `1` | The header isn't one this reader recognizes |
| `UnsupportedFormat` | `2` | The format isn't supported. The current reader doesn't return this value. It treats format numbers above 2 as format 1 |
| `CorruptData` | `3` | The header was damaged, or the reader found playable data but the read was truncated and `FailOnUnreadableData` was true |
| `NoPlayableData` | `4` | The reader found no playable events |
| `TooLarge` | `5` | The file exceeds `MaximumFileBytes` in [`MidiFileReadOptions`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiFileReadOptions/), or the reader couldn't allocate enough memory |
| `ReadError` | `6` | The stream or file couldn't be read |

## Remarks

`Success` doesn't mean the whole file was read. With the default options, the reader can return playable events from a damaged file with `Truncated` set to true.
