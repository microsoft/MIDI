---
layout: sdk_reference_page
title: MidiSystemExclusiveReceivedEventArgs
namespace: Windows.Devices.Midi2.Utilities.SysExTransfer
type: runtimeclass
description: Event data produced when SysEx data is received by MidiSystemExclusiveReceiver
---

Comes with the `MidiSystemExclusiveReceiver.BytesReceived` event.

## Properties

| Property | Description |
| -------- | ----------- |
| `Group` | The `MidiGroup` the data came from |
| `Bytes` | A read-only list of bytes. The receiver adds `0xF0` at the start of a message and `0xF7` at the end |
| `IsPartial` | True if this block is missing the start, the end, or both |

## Remarks

The receiver raises an event at each message end. A long message can span several events. In that case, even the last block has `IsPartial` set, because the start was in an earlier block. To put the message back together, collect the bytes in order from `0xF0` through `0xF7`. If you stop the receiver partway through a message, the last block may have no `0xF7`.
