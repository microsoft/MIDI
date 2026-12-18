---
layout: sdk_reference_page
title: MidiStandardFileWriter
namespace: Windows.Devices.Midi2.Utilities.Files
type: runtimeclass
description: Writes a sequence out as a Standard MIDI File
---

`MidiStandardFileWriter` writes a [`MidiSequence`]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/MidiSequence/) as a Standard MIDI File. The file format can't represent every message or timing choice in a sequence. Check `SkippedEventCount` even if the write succeeds.

The sequence can come from anywhere. A file you read, a sequence you built with [`MidiSequenceBuilder`]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/MidiSequenceBuilder/), or a recording from a device are all the same to the writer.

This is a static class. There's nothing to create.

Writing is asynchronous, and the whole file is built in memory before any of it is written. A Standard MIDI File puts each track's length in front of the track, so the length isn't known until the track has been laid out. And half a file is worse than no file at all.

## Static Methods

| Method | Description |
| ------ | ----------- |
| `WriteAsync(stream, sequence)` | Writes to an `IRandomAccessStream` with the default options |
| `WriteAsync(stream, sequence, options)` | Writes to an `IRandomAccessStream` with these [`MidiFileWriteOptions`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiFileWriteOptions/) |
| `WriteToFileAsync(file, sequence)` | Writes to a `StorageFile` with the default options |
| `WriteToFileAsync(file, sequence, options)` | Writes to a `StorageFile` with these [`MidiFileWriteOptions`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiFileWriteOptions/) |

All four return an `IAsyncOperation<MidiFileWriteResult>`. Await the operation and check `Succeeded` on the [`MidiFileWriteResult`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiFileWriteResult/) before telling anyone the file was saved.

The writer starts at byte zero and sets the stream length to the new file size. It doesn't append to the stream. Null options select the defaults.

## Reading and writing the same file

Reading a file with [`MidiStandardFileReader`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiStandardFileReader/) and writing it back doesn't guarantee identical bytes. For example, the reader supplies a tempo when a file has none and keeps only the last of two tempo changes at the same tick. The writer uses the resulting tempo map.

## What MIDI 1.0 cannot hold

A Standard MIDI File is a MIDI 1.0 format. A sequence built from Universal MIDI Packets is translated where MIDI 1.0 has an equivalent:

| Universal MIDI Packet | Written as |
| --------------------- | ---------- |
| MIDI 1.0 channel voice | The same message |
| MIDI 2.0 note on and note off | A MIDI 1.0 note, velocity scaled to 7 bits. A note on that would scale to zero is written at velocity 1, so it does not turn into a note off |
| MIDI 2.0 control change, poly pressure, channel pressure | The same message, value scaled to 7 bits |
| MIDI 2.0 pitch bend | A 14-bit pitch bend |
| MIDI 2.0 program change | A program change, with bank select in front of it when the message carries a bank |
| Registered and assignable controllers | The four control change messages MIDI 1.0 uses for RPN and NRPN |
| 7-bit system exclusive | Reassembled into one complete dump, however many packets it arrived in |
| System real time and system common | Stored in the track with the escape the file format provides |

The writer skips packets it can't translate, including per-note controllers, per-note pitch bend, per-note management, relative controllers, 8-bit System Exclusive, flex data, stream messages, and utility messages.

**You can pass several complete packets to `MidiSequenceBuilder.AddMessages` at once.** The writer reads them in order at the same tick. It counts each packet it can't translate in `SkippedEventCount` and continues with the next packet. An incomplete packet at the end of the event counts as one skip.

## Two more things to know

**The writer doesn't produce format 2.** The reader puts the tracks of a format 2 file one after another on a single timeline. The writer uses format 1 for multiple output tracks and format 0 for a single output track.

**A sequence with absolute timing is laid out on a musical timeline.** The writer uses 120 beats per minute and `AbsoluteTimingTicksPerQuarterNote` from the options. It rounds each time to the nearest tick, so two events close together can end up on the same tick.

## Example

```cpp
MidiFileWriteOptions options{};

options.UseRunningStatus(true);

auto result{ co_await MidiStandardFileWriter::WriteToFileAsync(file, sequence, options) };

if (result.Succeeded())
{
    if (result.SkippedEventCount() > 0)
    {
        // the sequence held messages MIDI 1.0 cannot express
    }
}
```

## Samples

These build a short sequence, save it in your temporary folder, and read it back to compare. The sequence includes a MIDI 2.0 controller, which is written with its value scaled to 7 bits, and two per-note pitch bends, which MIDI 1.0 can't hold and `SkippedEventCount` counts. They also write the same sequence as a single track, to memory instead of to a file.

* [C++/WinRT midi-file-writer](https://github.com/microsoft/MIDI/tree/main/samples/cpp-winrt/midi-file-writer)
* [C# midi-file-writer](https://github.com/microsoft/MIDI/tree/main/samples/csharp-net/midi-file-writer)
