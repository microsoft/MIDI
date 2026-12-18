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
| `SkippedEventCount` | How many Universal MIDI Packets the writer skipped because they were incomplete or couldn't be translated. One event can contain several packets |

## Remarks

`SkippedEventCount` is zero for any sequence that came from a Standard MIDI File, because everything in it is already MIDI 1.0. It only matters when the sequence has Universal MIDI Packets. A per-note controller, a per-note pitch bend, and 8-bit System Exclusive have no MIDI 1.0 form, so there's nothing to write for them.

Check `Succeeded` first. A write can succeed even if the writer skipped some packets. A count of zero doesn't mean the file kept the full precision of MIDI 2.0 values. For example, the writer scales note velocities to 7 bits.
