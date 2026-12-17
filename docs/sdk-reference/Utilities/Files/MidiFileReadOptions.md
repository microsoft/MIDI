---
layout: sdk_reference_page
title: MidiFileReadOptions
namespace: Windows.Devices.Midi2.Utilities.Files
type: runtimeclass
description: Limits applied while reading a MIDI file, so a hostile or broken file cannot ask for an unreasonable amount of memory
---

A MIDI file usually comes from somewhere your app doesn't control. So the reader never sets aside memory for a length the file claims, until it has checked that the bytes are really there. `MidiFileReadOptions` holds the limits that stop a harmful or broken file from asking for too much memory.

The defaults are big enough for real music, so you only need this type when you want to be stricter, or when you're reading something unusually large on purpose.

## Constructors

| Constructor | Description |
| ----------- | ----------- |
| `MidiFileReadOptions()` | Creates options with the default limits |

## Properties

| Property | Description |
| -------- | ----------- |
| `MaximumFileBytes` | The largest file the reader accepts. Defaults to 67,108,864 bytes (64 MiB). A larger file returns `TooLarge` before the reader loads it |
| `MaximumTrackCount` | The most tracks to read. Defaults to 4,096. Compare `ReadTrackCount` with `DeclaredTrackCount` to check for missing tracks |
| `MaximumEventCount` | The most playable events to keep. Defaults to 2,000,000. If another event would exceed the limit, the reader sets `Truncated` |
| `MaximumTextEventCount` | The most text events to keep, including lyrics. Defaults to 200,000. The reader skips further text events |
| `MaximumSingleMessageBytes` | The largest System Exclusive or escape event data length to read. Defaults to 1,048,576 bytes (1 MiB). The reader skips longer blocks |
| `FailOnUnreadableData` | When true, a read that would have succeeded with `Truncated` set returns `CorruptData` and no sequence instead. False by default |

## Remarks

`FailOnUnreadableData` doesn't turn every limit into an error. The reader can skip tracks, text, or long System Exclusive blocks without setting `Truncated` on the [`MidiFileReadResult`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiFileReadResult/).

The reader also limits the total data for playable events to 48 MiB. If the next event would exceed that limit, the reader sets `Truncated` even if the file is smaller than `MaximumFileBytes`.
