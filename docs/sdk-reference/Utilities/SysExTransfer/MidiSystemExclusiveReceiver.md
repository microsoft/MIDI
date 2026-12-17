---
layout: sdk_reference_page
title: MidiSystemExclusiveReceiver
namespace: Windows.Devices.Midi2.Utilities.SysExTransfer
type: runtimeclass
implements: Windows.Foundation.IClosable
description: Receives SysEx 7 data from an endpoint connection and raises byte events
---

Use this type to collect incoming SysEx 7 messages from a `MidiEndpointConnection`, and get them as blocks of bytes.

## Constructors

| Constructor | Description |
| ----------- | ----------- |
| `MidiSystemExclusiveReceiver(sourceConnection, sourceGroup, maximumBytesPerEvent)` | Creates a receiver for one connection and group. A null connection or group causes `E_INVALIDARG`. `maximumBytesPerEvent` sets the threshold for handing off a block of bytes |

## Events

| Event | Description |
| ----- | ----------- |
| `BytesReceived(source, args)` | Raised at the end of a SysEx message, when the block reaches the threshold, or when `Stop()` flushes the remaining bytes. Check `IsPartial` on the [`MidiSystemExclusiveReceivedEventArgs`]({{ site.baseurl }}/sdk-reference/Utilities/SysExTransfer/MidiSystemExclusiveReceivedEventArgs/) |

## Methods

| Method | Description |
| ------ | ----------- |
| `Start()` | Subscribes to the connection's `MessageReceived` event. Returns false if the receiver is already running, has been closed, or can't subscribe. It doesn't open the connection |
| `Stop()` | Stops receiving, and passes on any bytes it's holding. That may raise more `BytesReceived` events before it returns |
| `Close()` | From `IClosable`. Calls `Stop()` and releases the receiver's references to the connection and group. It doesn't close the connection. You can't restart a closed receiver |

## Properties

| Property | Description |
| -------- | ----------- |
| `IsReceiving` | True while it's receiving |
| `CountBytesReceived` | The total number of bytes collected, including the `0xF0` and `0xF7` bytes the receiver adds back |
| `CountMessagesReceived` | The number of SysEx message ends received, not the number of events or packets |

## Remarks

The receiver uses a minimum threshold of 8 bytes. It checks the threshold after each packet, so a block can be larger than `maximumBytesPerEvent`. Use the actual size of `Bytes` when you copy the data. Stopping and starting the same receiver doesn't reset its counters.

## Samples

These samples receive a System Exclusive message and write it to a `.syx` file. They replace the WinMM work of handling `MIM_LONGDATA`, preparing and queuing `MIDIHDR` buffers again and again, and putting back together a message that arrived across several of them.

* [C++/WinRT sysex-file-receiver](https://github.com/microsoft/MIDI/tree/main/samples/cpp-winrt/sysex-file-receiver)
* [C# sysex-file-receiver](https://github.com/microsoft/MIDI/tree/main/samples/csharp-net/sysex-file-receiver)
