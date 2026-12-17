---
layout: sdk_reference_page
title: MidiSequenceBuilder
namespace: Windows.Devices.Midi2.Utilities.Sequencing
type: runtimeclass
description: Builds a sequence in memory, without a file
---

`MidiSequenceBuilder` makes a [`MidiSequence`]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/MidiSequence/) out of messages your app decides on, instead of out of a file on disk.

Use it when the music isn't in a file. A button that plays a short phrase, a pad that sends a patch change and then a few controllers, a System Exclusive dump with real gaps between its packets, or a test that needs sample data without writing a file: all of these need a sequence, and none of them start from a file.

What you get is the same `MidiSequence` a file reader makes. The player, the position maps, and a piano roll all work with it without knowing where it came from.

## Constructors

| Constructor | Description |
| ----------- | ----------- |
| `MidiSequenceBuilder()` | Creates an empty builder |

## Properties

| Property | Description |
| -------- | ----------- |
| `TicksPerQuarterNote` | How many ticks make a quarter note. The default is 480. Setting this to zero restores the default. Ignored when `TimingMode` is `Absolute` |
| `TimingMode` | [`MidiSequenceTimingMode`]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/MidiSequenceTimingModeEnum/). A tick is a musical tick by default, or one microsecond in `Absolute` mode |

## Methods

| Method | Description |
| -------- | ----------- |
| `AddTrack(name)` | Adds a track and returns its zero-based index. After 1,000 tracks, it returns the last index (999) without adding a track |
| `AddTempoChange(tick, beatsPerMinute)` | Sets the tempo from this tick on. Use a value greater than zero and no more than 10,000 |
| `AddTimeSignature(tick, numerator, denominator)` | Sets the time signature from this tick on. The numerator must be positive and the denominator must be a power of two |
| `AddNote(tick, durationTicks, trackIndex, channel, noteNumber, velocity)` | Adds a Note On and a Note Off. Use a `MidiChannel` and a note number and velocity from 0 to 127. Only the low 7 bits of `velocity` are used |
| `AddMessages(trackIndex, tick, words)` | Adds 1 to 1,024 Universal MIDI Packet words as one event. Supply complete packets. Use one packet per call if you plan to write a file |
| `AddSystemExclusive(trackIndex, tick, data)` | Adds a System Exclusive message. Supply 2 to 1,048,576 bytes, including `F0` at the start and `F7` at the end |
| `GetSequence()` | Returns everything added so far, as a sequence ready to play |
| `Clear()` | Removes all tracks, events, tempo changes, and time signatures. Keeps `TimingMode` and `TicksPerQuarterNote` |

## Remarks

**`AddNote` needs room for two events.** A zero duration becomes one tick. If the end would go past tick `0xFFFFFFFF`, the note ends at that tick. The builder holds up to 2,000,000 events. With only one space left, it adds the Note On but not the Note Off.

**`AddMessages` is how you send what MIDI 1.0 can't.** The player uses the playback group for packets that have a group field. The [Standard MIDI File writer]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiStandardFileWriter/) reads only the first packet in each event. To keep several packets at the same time, call `AddMessages` once per packet with the same `tick`.

**Add a track before adding events.** The builder skips events for a track that doesn't exist. It also skips notes with a null channel or a note number above 127, System Exclusive messages without both framing bytes, and inputs outside the length limits above. Check `EventCount` on the sequence you get back.

**`GetSequence` can be called more than once.** Each call gives you a new sequence and leaves the builder as it was, so you can add a few more messages and ask again.

## Example

A two note phrase on a synth:

```cpp
MidiSequenceBuilder builder{};

builder.TicksPerQuarterNote(480);
builder.AddTempoChange(0, 120.0);

auto const track = builder.AddTrack(L"Phrase");

builder.AddNote(0,   480, track, MidiChannel{ 0 }, 60, 100);
builder.AddNote(480, 480, track, MidiChannel{ 0 }, 64, 100);

MidiSequencePlayer player{ connection, MidiGroup{ 0 } };

co_await player.SetSequenceAsync(builder.GetSequence());

player.Play();
```

A pause that is a real pause, rather than a musical one:

```cpp
MidiSequenceBuilder builder{};

builder.TimingMode(MidiSequenceTimingMode::Absolute);

auto const track = builder.AddTrack(L"Dump");

// Ticks are microseconds here, so these packets are 20 milliseconds apart.
builder.AddSystemExclusive(track,     0, firstPacket);
builder.AddSystemExclusive(track, 20000, secondPacket);
builder.AddSystemExclusive(track, 40000, thirdPacket);
```

## Samples

These build two sequences and play them on the General MIDI synthesizer. The first counts in beats and slows down near the end. The second counts in microseconds, so its pauses last a set time whatever the tempo. Together they add notes, tempo changes, a time signature, a MIDI 2.0 controller, and System Exclusive.

* [C++/WinRT sequence-builder](https://github.com/microsoft/MIDI/tree/main/samples/cpp-winrt/sequence-builder)
* [C# sequence-builder](https://github.com/microsoft/MIDI/tree/main/samples/csharp-net/sequence-builder)

## See Also

- [`MidiSequence`]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/MidiSequence/)
- [`MidiSequencePlayer`]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/MidiSequencePlayer/)
- [`MidiSequenceTimingMode`]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/MidiSequenceTimingModeEnum/)
