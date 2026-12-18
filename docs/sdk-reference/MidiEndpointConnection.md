---
layout: sdk_reference_page
title: MidiEndpointConnection
namespace: Windows.Devices.Midi2
type: runtimeclass
implements: Windows.Foundation.IStringable, Windows.Devices.Midi2.IMidiMessageReceivedEventSource, Windows.Devices.Midi2.IMidiEndpointConnectionSource
description: The primary way to send and receive messages with an endpoint.
tags: session, connection, endpoint
---

A `MidiEndpointConnection` is your application's connection to one endpoint. You get one from `MidiSession.CreateEndpointConnection`, and it lasts only as long as that session.

Each connection uses memory for its send and receive buffers, plus a thread to process messages. So a session should usually open only one connection to each endpoint. If you want to split up incoming messages, for example by group or channel, add message processing plugins to that one connection instead of opening more.

The session gives you the connection before it's open. That way you can attach your event handlers and any message processing plugins before the first message arrives. When you're ready, call `Open()`. That connects to the service, sets up the message queues, and starts sending and receiving.

## Properties

| Property | Description |
| -------- | ----------- |
| `ConnectionId` | A GUID that identifies this connection. Pass it to `MidiSession.DisconnectEndpointConnection` to close the connection |
| `ConnectedEndpointDeviceId` | The id of the endpoint this connection is for. It's the same id that enumeration returns |
| `LogMessageDataValidationErrorDetails` | When true, details about messages that fail validation are also written to Event Tracing for Windows (ETW), along with other errors. False by default |
| `Tag` | Holds any extra information you want to keep with the connection |
| `IsOpen` | True when the connection is open. A new connection stays closed until you call `Open()` |
| `Settings` | Read-only. The [`MidiEndpointConnectionSettings`]({{ site.baseurl }}/sdk-reference/MidiEndpointConnectionSettings/) you passed to `CreateEndpointConnection`, or the default settings if you didn't supply any |
| `MessageProcessingPlugins` | The plugins attached to this connection. Enabled plugins handle incoming messages in order unless an earlier plugin asks to skip the rest |

## Static Member Functions

| Static Function | Description |
| -------- | ----------- |
| `GetDeviceSelector()` | Returns the selector string for finding endpoints that work with this API, for when you enumerate devices with `Windows.Devices.Enumeration` yourself |
| `SendMessageSucceeded(sendResult)` | Returns true if the result includes the `Succeeded` flag |
| `SendMessageFailed(sendResult)` | Returns true if the result includes the `Failed` flag |

## Other Functions

| Function | Description |
| -------- | ----------- |
| `Open()` | Opens the connection and starts receiving messages. Returns true if the connection opened or was already open. Attach your `MessageReceived` handler before you call this |
| `GetEndpointConnectionSource()` | From `IMidiMessageReceivedEventSource`. Returns this connection as an [`IMidiEndpointConnectionSource`]({{ site.baseurl }}/sdk-reference/IMidiEndpointConnectionSource/) |
| `AddMessageProcessingPlugin(plugin)` | Initializes a plugin and attaches it only if setup succeeds. Check the [`MidiMessageProcessingPluginAddResult`]({{ site.baseurl }}/sdk-reference/MidiMessageProcessingPluginAddResultEnum/) before using the plugin |
| `RemoveMessageProcessingPlugin(id)` | Calls `Cleanup()` and removes the plugin with this `PluginId`. Does nothing if there's no match |
| `GetSupportedMaxMidiWordsPerTransmission()` | Returns the most MIDI words you can send in one call. See [Sending more data than fits in one call](#sending-more-data-than-fits-in-one-call) |

## Sending and receiving messages

Each WinRT send method returns [`MidiSendMessageResults`]({{ site.baseurl }}/sdk-reference/MidiSendMessageResultsEnum/). Check it with `SendMessageSucceeded` or `SendMessageFailed`. Success means the send was accepted, not that the device has received the message.

C++ developers, and developers using other languages that can work with COM and pointers, can also use the [COM extensions]({{ site.baseurl }}/sdk-reference/MidiEndpointConnection_COM-Extensions) to send and receive messages on an open connection.

### Sending one message

Each of these functions sends one message. The message must be one complete, valid Universal MIDI Packet (UMP).

| Function | Description |
| -------- | ----------- |
| `SendSingleMessagePacket(message)` | Sends a `MidiMessage32`, `MidiMessage64`, `MidiMessage96`, or `MidiMessage128` through `IMidiUniversalPacket`, using the packet's timestamp |
| `SendSingleMessageStruct(timestamp, wordCount, message)` | Sends a fixed-size `MidiMessageStruct` that holds `wordCount` valid words. Any other words are ignored |
| `SendSingleMessageWordArray(timestamp, startIndex, wordCount, words)` | Sends one message from an array of words. Some languages copy the whole array when they call this, so it may not be the fastest choice for yours |
| `SendSingleMessageWords(timestamp, word0)` | Sends one 32-bit UMP, given as one 32-bit word. This is often the fastest way to send a message of this size |
| `SendSingleMessageWords(timestamp, word0, word1)` | Sends one 64-bit UMP, given as two 32-bit words. This is often the fastest way to send a message of this size |
| `SendSingleMessageWords(timestamp, word0, word1, word2)` | Sends one 96-bit UMP, given as three 32-bit words. This is often the fastest way to send a message of this size |
| `SendSingleMessageWords(timestamp, word0, word1, word2, word3)` | Sends one 128-bit UMP, given as four 32-bit words. This is often the fastest way to send a message of this size |
| `SendSingleMessageBuffer(timestamp, byteOffset, byteCount, buffer)` | Sends one UMP from an `IMemoryBuffer`, starting at `byteOffset`. Pass the size of the whole packet in bytes: 4, 8, 12, or 16 |

Both buffer methods expect 32-bit words in packet order. Within each word, put the least significant byte first. For example, the word `0x20903C7F` occupies the four bytes `7F 3C 90 20` in memory.

> **Tip:** Pass `MidiClock.TimestampConstantSendImmediately` to skip the scheduler and send right away. To schedule a message, use a timestamp based on `MidiClock.Now`. [`MidiClock.TimestampConstantMessageQueueMaximumFutureTicks`]({{ site.baseurl }}/sdk-reference/MidiClock/) tells you how far ahead you can schedule, currently 20 seconds. These methods return `Failed` with `TimestampOutOfRange` if you go beyond that limit.

### Sending several messages in one call

When you send several messages in one call, every message must be complete. Never split one UMP across two calls. The API doesn't check every field, so make sure each message is valid before you send it.

Before you build the buffer or list, call `GetSupportedMaxMidiWordsPerTransmission` to find the most 32-bit MIDI words one call can carry. The number can change, so don't hard-code it.

These functions send everything at once, without making an extra copy. Every message gets the same timestamp.

| Function | Description |
| -------- | ----------- |
| `SendMultipleMessagesBuffer(timestamp, byteOffset, byteCount, buffer)` | Sends the messages in an `IMemoryBuffer`, starting at `byteOffset` and continuing for `byteCount` bytes. The count must be a positive multiple of 4 |
| `SendMultipleMessagesWordArray(timestamp, startIndex, wordCount, words)` | Sends the messages in an array, starting at the zero-based `startIndex` and continuing for `wordCount` words. Every message in that range must be whole and valid |

These functions copy the data into a new buffer first, and then send it in one call. Every message gets the same timestamp.

| Function | Description |
| -------- | ----------- |
| `SendMultipleMessagesWordList(timestamp, words)` | Sends the messages in an `IIterable` of 32-bit unsigned integers. Put each message's words in order, one message after another, and make sure each message has the right number of words for its message type |
| `SendMultipleMessagesStructList(timestamp, messages)` | Sends an `IIterable` of `MidiMessageStruct` messages |
| `SendMultipleMessagesStructArray(timestamp, startIndex, messageCount, messages)` | Sends an array of `MidiMessageStruct` messages, starting at `startIndex` and continuing for `messageCount` messages |

Unlike the functions above, `SendMultipleMessagesPacketList` sends each packet separately because each has its own timestamp. Don't use it for a SysEx7 or Flex Data message that spans several UMPs. Another app could send a message between your packets and interrupt the transfer.

| Function | Description |
| -------- | ----------- |
| `SendMultipleMessagesPacketList(messages)` | Sends an `IIterable` of the same packet classes as `SendSingleMessagePacket`. Stops at the first failure and returns that result. Earlier packets may already be on their way, so don't retry the whole list |

> **Tip:** To learn how WinRT collections work, and how they convert to types like `std::vector`, see [Collections with C++/WinRT](https://learn.microsoft.com/windows/uwp/cpp-and-winrt-apis/collections).

### Keeping SysEx7 and Flex Data packets together

To keep a message intact, use one of the functions above that sends all the UMPs at once with the same timestamp. For SysEx7, send the whole message in one call whenever it fits.

A **Flex Data message** can span up to **32 UMPs** (128 MIDI words). Send them all in one call. The UMP specification says you shouldn't send other messages on the same group between the Start and End packets. It makes exceptions for System Real Time and JR Clock messages to keep devices in sync.

For example, if a Flex Data lyric spans three UMPs (Start, Continue, and End), put all 12 words in `words` in that order and call `SendMultipleMessagesWordArray(timestamp, 0, 12, words)` once.

### Sending more data than fits in one call

`SendMultipleMessagesBuffer`, `SendMultipleMessagesWordArray`, and `SendMultipleMessagesWordList` check the word count before sending. If it exceeds `GetSupportedMaxMidiWordsPerTransmission()`, they return `Failed` with `TransmissionWordCountExceeded` and **nothing is sent**. It's safe to try again with a smaller batch.

For `SendMultipleMessagesStructArray` and `SendMultipleMessagesStructList`, count the words used by each message, not the number of structs. Keep the total within the same limit. These methods don't report `TransmissionWordCountExceeded` for you. For `SendMultipleMessagesPacketList`, the limit applies to each packet, not the whole list.

Some data is always too big for one call. A System Exclusive 7 packet carries six data bytes in each 64-bit UMP, so a 64 KB bulk dump becomes about 10,900 UMPs, or about 21,800 MIDI words. That will never fit in one call, so your code has to split it up.

When you split a large buffer:

1. Call `GetSupportedMaxMidiWordsPerTransmission` on the same connection you're sending to. Don't hard-code the value, and don't assume it's the same for every endpoint or every release.
2. Split only between whole UMPs. If the next Flex Data message won't fit in the rest of the current chunk, start a new chunk with the entire message.
3. Stop as soon as a call fails. Sending the rest after a failure only makes it harder for the device to recover.
4. Decide ahead of time what to do if only part of the data gets through. A later failure doesn't cancel earlier sends. For System Exclusive in particular, a message that was only partly delivered usually means you have to give up and start the whole transfer again.

```cpp
// Send a large SysEx7 dump without splitting any UMP.
const uint32_t maxWords = connection.GetSupportedMaxMidiWordsPerTransmission();

uint32_t offset{ 0 };

while (offset < totalWords)
{
    // Gather whole messages until the next one would not fit
    uint32_t chunkWords{ 0 };

    while (offset + chunkWords < totalWords)
    {
        auto packetType = MidiMessageHelper::GetPacketTypeFromMessageFirstWord(words[offset + chunkWords]);

        if (packetType == MidiPacketType::UnknownOrInvalid) return;

        // the MidiPacketType value is also the message length in MIDI words
        const uint32_t messageWords = static_cast<uint32_t>(packetType);

        if (chunkWords + messageWords > maxWords) break;

        chunkWords += messageWords;
    }

    if (chunkWords == 0) return;

    auto sendResult = connection.SendMultipleMessagesWordArray(
        MidiClock::TimestampConstantSendImmediately(), offset, chunkWords, words);

    if (MidiEndpointConnection::SendMessageFailed(sendResult))
    {
        // Earlier chunks may still be on their way. Do not send the rest.
        break;
    }

    offset += chunkWords;
}
```

> **Note for framework and language projection authors:** If you wrap this API for another language or app framework, do this splitting inside your wrapper. Don't make the applications built on your wrapper do it. They usually can't reach `GetSupportedMaxMidiWordsPerTransmission` through your wrapper, so they would have to hard-code a limit, and a hard-coded limit isn't guaranteed to stay correct.


## Events

The connection waits for your `MessageReceived` handler to finish before it hands over the next message, so keep your handler fast.

Applications are usually much faster than devices. But if your handler can't keep up, the incoming message queue can fill up and cause errors. MIDI 2.0 has no speed limit for devices, and USB 3 and network devices, among others, can send a lot of messages in a very short time.

If you need to do slow work with incoming messages, copy them to your own queue and process them on another thread.

| Event | Description |
| -------- | ----------- |
| `MessageReceived(source, args)` | From `IMidiMessageReceivedEventSource`. This is how you receive MIDI messages, one at a time |
| `EndpointDeviceDisconnected(source, args)` | From `IMidiEndpointConnectionSource`. Raised when the endpoint goes away if `AutoReconnect` is on |
| `EndpointDeviceReconnected(source, args)` | From `IMidiEndpointConnectionSource`. Raised when automatic reconnection succeeds |

`AutoReconnect` is off by default. To get both connection events, turn it on when you create the [settings]({{ site.baseurl }}/sdk-reference/MidiEndpointConnectionSettings/). To watch for endpoints independently of an open connection, use [`MidiEndpointDeviceWatcher`]({{ site.baseurl }}/sdk-reference/Enumeration/MidiEndpointDeviceWatcher/).

> **Note:** Attach your event handlers and add any message processing plugins before you call `Open()`.

## Samples

The "API client basics" samples send and receive messages using the two built-in diagnostic loopback endpoints. To learn more about those endpoints, see [Diagnostic endpoints]({{ site.baseurl }}/kb/diagnostic-endpoints/).

* [C++ Sample](https://github.com/microsoft/MIDI/blob/main/samples/cpp-winrt/basics/main_client_basics.cpp)
* [C# Sample](https://github.com/microsoft/MIDI/blob/main/samples/csharp-net/basics/Program.cs)
