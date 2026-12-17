---
layout: sdk_reference_page
title: IMidiUniversalPacket
namespace: Windows.Devices.Midi2
type: interface
description: Common interface implemented by the MidiMessageXX runtime classes.
---

The `MidiMessage32`, `MidiMessage64`, `MidiMessage96`, and `MidiMessage128` classes all implement this interface. Use these classes with `MidiEndpointConnection.SendSingleMessagePacket` and `SendMultipleMessagesPacketList`. Those methods need the built-in packet classes, not just an object that implements the interface. If your app stores packets in its own format, you can send their words instead.

## Properties

| Property | Description |
| -------- | ----------- |
| `Timestamp` | The 64-bit timestamp. For an incoming message, the service sets it when the message arrives. For an outgoing message, you set it to say when the message should be sent |
| `MessageType` | A [MidiMessageType]({{ site.baseurl }}/sdk-reference/MidiMessageTypeEnum/) value. Setting it changes the top 4 bits of the first word, not the size of the packet. Choose a message type that fits the packet |
| `PacketType` | Read-only. A [MidiPacketType]({{ site.baseurl }}/sdk-reference/MidiPacketTypeEnum/) value. Its number value is the count of 32-bit words in the packet |

## Functions

| Function | Description |
| -------- | ----------- |
| `PeekFirstWord()` | Returns the first word of the message. You can call it before you know the message's type or size |
| `GetAllWords()` | Returns a new list of the message's 32-bit words. Changing the list doesn't change the packet |
| `AppendAllMessageWordsToList(targetList)` | Adds all the message's words to the end of the list, and returns how many were added |
| `FillBuffer(byteOffset, buffer)` | Copies the words into an `IMemoryBuffer` starting at `byteOffset`, least significant byte first within each word. Returns the number of bytes written, or zero if there isn't enough room. For a 32-bit packet, see the note below |

> **Note:** For a [`MidiMessage32`]({{ site.baseurl }}/sdk-reference/MidiMessage32/), use `PeekFirstWord()` to get the single word. The current `FillBuffer` implementation expects room for two words even though only one belongs to the packet.
