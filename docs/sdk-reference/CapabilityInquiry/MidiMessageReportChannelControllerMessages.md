---
layout: sdk_reference_page
title: MidiMessageReportChannelControllerMessages
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: enum
description: Kinds of channel controller message a MIDI Message Report can include
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

These are flags. Combine them to ask for, register, or report more than one kind. The numbers match the channel controller bitmap in the MIDI-CI specification.

When your app registers one of these with `SetMidiMessageReportSupport`, it promises to report it on every channel it registered.

## Values

| Value | Number | Description |
| ----- | ------ | ----------- |
| `None` | `0x00` | No channel controller messages |
| `PitchBend` | `0x01` | The channel's pitch bend |
| `ControlChange` | `0x02` | Control Change values, in controller number order. Keep the two halves of a 14-bit pair together |
| `RegisteredController` | `0x04` | Registered controllers (RPN). In MIDI 1.0, send the selection, the data, and then the null selection |
| `AssignableController` | `0x08` | Assignable controllers (NRPN). In MIDI 1.0, send the selection, the data, and then the null selection |
| `ProgramChange` | `0x10` | The current program. In MIDI 1.0 with a bank, send Bank Select MSB and LSB before Program Change |
| `ChannelPressure` | `0x20` | The channel's pressure |
