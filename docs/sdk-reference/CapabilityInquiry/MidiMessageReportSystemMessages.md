---
layout: sdk_reference_page
title: MidiMessageReportSystemMessages
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: enum
description: Kinds of system message a MIDI Message Report can include
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

These are flags. Combine them to ask for, register, or report more than one kind. The numbers match the system message bitmap in the MIDI-CI specification.

System messages aren't tied to a channel. A request can ask for them only when it's sent to the whole function block (device ID `0x7F`).

## Values

| Value | Number | Description |
| ----- | ------ | ----------- |
| `None` | `0x00` | No system messages |
| `MtcQuarterFrame` | `0x01` | The current MIDI Time Code position. Report all eight quarter-frame messages |
| `SongPosition` | `0x02` | The current Song Position Pointer |
| `SongSelect` | `0x04` | The current Song Select |
