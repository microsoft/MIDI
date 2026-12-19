---
layout: sdk_reference_page
title: MidiMessageReportNoteDataMessages
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: enum
description: Kinds of note message a MIDI Message Report can include
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

These are flags. Combine them to ask for, register, or report more than one kind. The numbers match the note data bitmap in the MIDI-CI specification.

When your app registers one of these with `SetMidiMessageReportSupport`, it promises to report it on every channel it registered.

## Values

| Value | Number | Description |
| ----- | ------ | ----------- |
| `None` | `0x00` | No note messages |
| `Notes` | `0x01` | Notes that are playing. Use each note's original velocity. Every Note On needs a matching Note Off before the report ends |
| `PolyPressure` | `0x02` | Pressure for each note |
| `PerNotePitchBend` | `0x04` | Pitch bend for each note |
| `RegisteredPerNoteController` | `0x08` | Registered controllers for each note |
| `AssignablePerNoteController` | `0x10` | Assignable controllers for each note |
