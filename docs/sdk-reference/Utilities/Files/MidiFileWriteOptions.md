---
layout: sdk_reference_page
title: MidiFileWriteOptions
namespace: Windows.Devices.Midi2.Utilities.Files
type: runtimeclass
description: Choices about how a sequence is written out as a Standard MIDI File
---

`MidiFileWriteOptions` holds the few choices [`MidiStandardFileWriter`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiStandardFileWriter/) offers. The defaults make the file most apps want, so you only need this type when one of them isn't what you want.

## Constructors

| Constructor | Description |
| ----------- | ----------- |
| `MidiFileWriteOptions()` | Creates options with the defaults |

## Properties

| Property | Description |
| -------- | ----------- |
| `WriteSingleTrack` | When true, merges every track into one and writes a format 0 file. False by default. A sequence with one track is written as format 0 either way |
| `UseRunningStatus` | Leaves the status byte off a message that has the same status as the one before it |
| `AbsoluteTimingTicksPerQuarterNote` | The ticks per quarter note to use when the sequence has absolute timing. Ignored for a sequence with musical timing, which keeps its own ticks per quarter note |
| `MaximumFileBytes` | The largest file the writer can make. Defaults to 268,435,456 bytes (256 MiB) |

## Remarks

**`UseRunningStatus` is false by default.** Every reader understands running status, and it makes a file with lots of notes noticeably smaller. But a file written without it handles a damaged byte better, because each message says what it is.

**`WriteSingleTrack` is what you want for a recording.** A recording of what one device sent has no useful tracks, and a single track is easier to drop into a sequencer.

**`AbsoluteTimingTicksPerQuarterNote` applies only to sequences with absolute timing.** The writer uses 120 beats per minute and rounds each time to the nearest tick. At the default of 960 ticks per quarter note, one tick is a little over half a millisecond. Use a value from 1 through 32,767. If you supply zero or a larger value than the format allows, the writer uses 480.

**Going over `MaximumFileBytes` doesn't crash and doesn't throw an exception.** Nothing is written, and [`MidiFileWriteResult`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiFileWriteResult/) reports `TooLarge`.
