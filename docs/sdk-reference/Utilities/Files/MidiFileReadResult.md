---
layout: sdk_reference_page
title: MidiFileReadResult
namespace: Windows.Devices.Midi2.Utilities.Files
type: runtimeclass
description: The outcome of reading a MIDI file, and the sequence it produced
---

Await a read operation on [`MidiStandardFileReader`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiStandardFileReader/) to get a `MidiFileReadResult`. Check `Succeeded` before reading `Sequence`.

## Properties

| Property | Description |
| -------- | ----------- |
| `Succeeded` | True when the file produced a usable sequence |
| `Status` | The [`MidiFileReadStatus`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiFileReadStatusEnum/) describing what happened |
| `Truncated` | True when the reader found an incomplete or unreadable track or had to stop adding playable events because of a limit. Check `Succeeded` to see whether you got a sequence |
| `Sequence` | The [`MidiSequence`]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/MidiSequence/) that was read. Null unless `Succeeded` is true |
| `DeclaredTrackCount` | How many tracks the file header said it had |
| `ReadTrackCount` | How many tracks were really read |

## Remarks

`Succeeded` and `Truncated` can both be true. By default the reader keeps playable events it recovered. If you set `FailOnUnreadableData` to true, a truncated read that would have succeeded returns `CorruptData` and a null `Sequence` instead.

Compare `DeclaredTrackCount` and `ReadTrackCount` even when `Truncated` is false. A difference can mean the file ended between tracks or that the reader reached `MaximumTrackCount`.
