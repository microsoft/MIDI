---
layout: sdk_reference_page
title: MidiSystemExclusiveSender
namespace: Windows.Devices.Midi2.Utilities.SysExTransfer
type: runtimeclass
description: Static class for sending System Exclusive data to an endpoint
---

This static class sends MIDI 1.0 System Exclusive (SysEx 7) data to an open endpoint connection. It reads the source data from a stream, turns it into SysEx 7 UMP messages, sends those messages to the destination endpoint and group, and reports progress along the way.

Sending a large SysEx dump as fast as possible can overwhelm the receiving device. The sender sends one SysEx 7 packet at a time and can pause after a set number of packets. A single SysEx message can span many packets.

The method returns an `IAsyncOperationWithProgress` that reports progress with `MidiSystemExclusiveSendProgress`, and finishes with `true` when the whole transfer works. You can cancel the operation.

## Static Methods

| Static Method | Description |
| ------------- | ----------- |
| `SendBinarySysEx7ByteDataAsync(destinationConnection, destinationGroup, dataSource, preferredSingleTransferMessageCount, transferSpacingMilliseconds, converterState)` | Reads MIDI 1.0 bytestream SysEx data from `dataSource`, turns it into SysEx 7 UMP messages, and sends them to the destination endpoint and group |

### SendBinarySysEx7ByteDataAsync parameters

| Parameter | Description |
| --------------- | ----------- |
| `destinationConnection` | The `MidiEndpointConnection` to send the data to. It must already be open |
| `destinationGroup` | The `MidiGroup` to send the messages to |
| `dataSource` | An `IInputStream` with the raw MIDI 1.0 bytestream SysEx data, including the `0xF0` start and `0xF7` end bytes. This is usually a stream opened on a `.syx` file |
| `preferredSingleTransferMessageCount` | How many 64-bit UMPs to send before pausing. Set this or `transferSpacingMilliseconds` to zero to send without pausing |
| `transferSpacingMilliseconds` | How long to pause after each set of packets. Use it to give the receiving device time to handle the data |
| `converterState` | A `MidiBytestreamToUmpMessageConverterState` that holds the conversion state for this transfer |

## Notes

The data in `dataSource` must be MIDI 1.0 bytestream System Exclusive data, not UMP data. The operation returns `false` if the converter produces a packet other than a 64-bit data message, the stream can't be read, or a packet can't be sent. Packets already sent aren't recalled.

The operation also returns `false` if the connection, group, stream, or converter state is null, or if `destinationConnection` isn't open. Check the Boolean result after awaiting the operation. Canceling the operation is separate: it reports the standard WinRT canceled status. Older versions of the sender may report an async error instead of returning `false`.

When the outgoing buffer to the service is full, the transfer waits and tries again instead of failing. That happens when the destination takes data more slowly than the file is read, like a network connection with a sending speed limit. A message that can't be sent for 30 seconds fails the transfer.

## Example

```cs
var file = await StorageFile.GetFileFromPathAsync(sysExFilePath);

using (var stream = await file.OpenReadAsync())
{
    var converterState = new MidiBytestreamToUmpMessageConverterState();

    var operation = MidiSystemExclusiveSender.SendBinarySysEx7ByteDataAsync(
        connection,
        new MidiGroup(0),
        stream,
        100,        // send 100 messages at a time
        20,         // then wait 20ms before continuing
        converterState);

    operation.Progress = (op, progress) =>
    {
        Console.WriteLine($"Read {progress.CountBytesRead} bytes, sent {progress.CountMessagesSent} messages");
    };

    bool success = await operation;
}
```

## Samples

These samples send a `.syx` file to a device. They replace the WinMM steps of `midiOutPrepareHeader`, `midiOutLongMsg`, and `midiOutUnprepareHeader`, and the rules about how long each buffer has to stay around.

* [C++/WinRT sysex-file-sender](https://github.com/microsoft/MIDI/tree/main/samples/cpp-winrt/sysex-file-sender)
* [C# sysex-file-sender](https://github.com/microsoft/MIDI/tree/main/samples/csharp-net/sysex-file-sender)
