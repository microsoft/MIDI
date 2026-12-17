---
layout: sdk_reference_page
title: MidiFileWriteResult
namespace: Windows.Devices.Midi2.Utilities.Files
type: runtimeclass
description: The outcome of writing a sequence out as a Standard MIDI File
---

Await a write operation on [`MidiStandardFileWriter`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiStandardFileWriter/) to get a `MidiFileWriteResult`. Check `Succeeded` before telling anyone the file was saved.

## Properties

| Property | Description |
| -------- | ----------- |
| `Succeeded` | True when the file was written |
| `Status` | The [`MidiFileWriteStatus`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiFileWriteStatusEnum/) describing what happened |
| `TrackCount` | How many tracks were written |
| `ByteCount` | How large the file is |
| `SkippedEventCount` | How many Universal MIDI Packet events the writer skipped because the packet was incomplete or couldn't be translated |

## Remarks

`SkippedEventCount` is zero for any sequence that came from a Standard MIDI File, because everything in it is already MIDI 1.0. It only matters when the sequence has Universal MIDI Packets. A per-note controller, a per-note pitch bend, and 8-bit System Exclusive have no MIDI 1.0 form, so there's nothing to write for them.

A count above zero doesn't tell you whether the write succeeded. Check `Succeeded` first. A count of zero doesn't guarantee that every packet was written, either. The writer reads only the first packet in each event, so pass one complete packet per `MidiSequenceBuilder.AddMessages` call.
