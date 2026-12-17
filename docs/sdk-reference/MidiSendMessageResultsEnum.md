---
layout: sdk_reference_page
title: MidiSendMessageResults
namespace: Windows.Devices.Midi2
type: enum
description: Return value when sending a MIDI message
---

The WinRT send methods on `MidiEndpointConnection` return a `MidiSendMessageResults` value. One flag says whether the send succeeded or failed. A failure can include other flags that tell you why.

`MidiEndpointConnection` has two static functions, `SendMessageSucceeded` and `SendMessageFailed`, that read the result for you. If the send failed, you can then check the other flags to learn the reason.

## Properties

These values are flags, and they can be combined.

| Property | Value | Description |
| -------- | ----- | ----------- |
| `Succeeded` | `0x80000000` | The send was accepted. This doesn't confirm delivery to the device. |
| `Failed` | `0x10000000` | The send failed. This flag can appear alone or with one or more of the flags below. |
| `BufferFull` | `0x00010000` | The outgoing buffer to the service was full, so the message couldn't be sent. |
| `EndpointConnectionClosedOrInvalid` | `0x00040000` | The connection was closed, or stopped being valid, before the message could be sent. |
| `InvalidMessageTypeForWordCount` | `0x00100000` | The number of words sent doesn't match the message type in the first word. |
| `InvalidMessageOther` | `0x00200000` | The message wasn't valid for some other reason. |
| `DataIndexOutOfRange` | `0x00400000` | Reading the whole message would go past the end of the array, collection, or buffer you passed. |
| `TimestampOutOfRange` | `0x00800000` | The timestamp is more than 20 seconds ahead of the current MIDI clock time. |
| `TransmissionWordCountExceeded` | `0x01000000` | The buffer, word array, or word list exceeds the [word limit for a single transmission]({{ site.baseurl }}/sdk-reference/MidiEndpointConnection/#sending-more-data-than-fits-in-one-call). |

## Example

```cpp
auto sendResult = myConnection.SendSingleMessageWords(MidiClock::TimestampConstantSendImmediately(), 0x28675309);

if (MidiEndpointConnection::SendMessageSucceeded(sendResult))
{
    // do something in the case of success
}
else
{
    // Use bitwise AND (&) to check for any additional failure flags.
}

```
