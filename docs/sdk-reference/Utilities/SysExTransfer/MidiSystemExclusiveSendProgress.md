---
layout: sdk_reference_page
title: MidiSystemExclusiveSendProgress
namespace: Windows.Devices.Midi2.Utilities.SysExTransfer
type: runtimeclass
description: Progress information reported during a System Exclusive data transfer
---

The progress reported while `MidiSystemExclusiveSender` sends data. You get one in the progress callback of the `IAsyncOperationWithProgress` that the send method returns.

The sender updates the same progress object throughout the transfer. If you need a record of each update, copy the two counts in your progress handler.

## Properties

| Property | Description |
| --------------- | ----------- |
| `CountBytesRead` | How many bytes have been read from the source data so far |
| `CountMessagesSent` | How many 64-bit SysEx 7 packets the connection has accepted so far, not the number of complete SysEx messages |

## Notes

The source data is MIDI 1.0 bytestream SysEx, and each SysEx 7 UMP message carries up to six data bytes. So `CountBytesRead` usually goes up much faster than `CountMessagesSent`. To show a percent-complete bar, compare `CountBytesRead` to the size of your source data, instead of using the message count.
