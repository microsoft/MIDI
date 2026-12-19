---
layout: sdk_reference_page
title: MidiPropertyExchangeResponse
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: The answer to a property exchange request, with all its pieces already put back together
---

Check that the response isn't null and `Status` is `Success` before using the data. For example, the device can send a status of 200, but the SDK can run out of memory while copying the reply. In that case, `Status` is `Failed`.

A device can say no in two different ways. A negative acknowledgment (NAK) means the request itself failed. `Status` is `NegativeAcknowledgment`, and `NakStatusCode` says why. A reply header with an error status means the device answered but won't do what you asked. `Status` is also `NegativeAcknowledgment`, and `ResourceStatus` holds the number.

## Changes with the Windows update

On a PC with the Windows update that adds version 2 of `MidiCapabilityInquiryApiContract`, `SupportsExtendedTransactions` on the session is true. The session then reads the reply's status more exactly:

| Reply | `Status` |
| ----- | -------- |
| Any status from 200 to 299 | `Success`. A 201 means the device accepted a change but hasn't applied it yet. Don't show the new value as saved |
| 341, 342, or 343 | `NegativeAcknowledgment`, with the exact number in `ResourceStatus`. A device sends these when the request might work if you try again. The session doesn't try again for you. Your app decides when to try again |
| Any other error status | `NegativeAcknowledgment`, with the exact number in `ResourceStatus` |
| A header with no status, or a status that isn't a number | `InvalidResponse` |
| A reply whose last piece is numbered 0 | `InvalidResponse`, even if the header says 200. The device is saying the data may be incomplete. `Body` keeps what arrived, but don't use it as a value |

Without the update, a reply with any status other than 200 is `NegativeAcknowledgment`.

> **Note:** Built-in support for `zlib+Mcoded7` is not available until we assess security of specific zlib releases.

## Properties

| Property | Description |
| -------- | ----------- |
| `Status` | How the request ended |
| `ResponderMuid` | Which responder answered. On a PC with the Windows update, it's the device you sent the request to, and it's set even when nothing came back, so check `Status` first |
| `RequestId` | The request this answers |
| `Header` | The reply header. It holds the device's own status for the request, and anything the device wants to say about the data, such as the total count for a list sent in pages. Null when the device sent a header that couldn't be read as JSON |
| `HeaderText` | The header as it arrived. It holds what the device sent even when it couldn't be read as JSON |
| `ResourceStatus` | The status from the reply header. If the device refused the request, look for a `message` in the header that explains why. Use `Status`, not this number, to check whether the SDK got a usable reply |
| `ChunkCount` | How many pieces the reply arrived in. It's only useful for seeing how big a transfer was |
| `Body` | The bytes from all the pieces of the reply, still in the encoding the device used |
| `BodyAsText` | The data as text. Empty if the SDK doesn't support the encoding in the reply header. On a PC with the Windows update, upper and lower case don't matter in the media type, so a reply labeled `Application/JSON` is read as JSON |
| `BodyAsJson` | The same data, read as JSON. Null when the body isn't JSON, including when it arrived encoded. A list resource reads as an array and everything else as an object, so this returns the type they share |
| `NakStatusCode` | Set when the device answered with a negative acknowledgment instead of a reply |
| `NakStatusMessage` | The device's own explanation. The specification asks that you show it to the person using your application |
| `MediaType` | The media type the reply header declared, or the default type when the header didn't name one. Empty when there's no reply. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `CacheTime` | How many seconds the device says you can reuse this data before asking again. Null when the header didn't say. Zero means don't reuse it. The SDK doesn't keep a copy for you. Added in version 2 of `MidiCapabilityInquiryApiContract` |
