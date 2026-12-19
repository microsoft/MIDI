---
layout: sdk_reference_page
title: MidiPropertyExchangeResponse
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: The answer to a property exchange request, with all its pieces already put back together
---

Check that the response isn't null and `Status` is `Success` before using the data. For example, the device can send a status of 200, but the SDK can run out of memory while copying the reply. In that case, `Status` is `Failed`.

A device can say no in two different ways. A negative acknowledgment (NAK) means the request itself failed. `Status` is `NegativeAcknowledgment`, and `NakStatusCode` says why. A reply header with a status other than 200 means the device answered but won't give you that resource. `Status` is also `NegativeAcknowledgment`, and `ResourceStatus` holds the number.

> **Note:** Built-in support for `zlib+Mcoded7` is not available until we assess security of specific zlib releases.

## Properties

| Property | Description |
| -------- | ----------- |
| `Status` | How the request ended |
| `ResponderMuid` | Which responder answered |
| `RequestId` | The request this answers |
| `Header` | The reply header. It holds the device's own status for the request, and anything the device wants to say about the data, such as the total count for a list sent in pages. Null when the device sent a header that couldn't be read as JSON |
| `HeaderText` | The header as it arrived. It holds what the device sent even when it couldn't be read as JSON |
| `ResourceStatus` | The status from the reply header. If the device refused the request, look for a `message` in the header that explains why. Use `Status`, not this number, to check whether the SDK got a usable reply |
| `ChunkCount` | How many pieces the reply arrived in. It's only useful for seeing how big a transfer was |
| `Body` | The bytes from all the pieces of the reply, still in the encoding the device used |
| `BodyAsText` | The data as text. Empty if the SDK doesn't support the encoding in the reply header |
| `BodyAsJson` | The same data, read as JSON. Null when the body isn't JSON, including when it arrived encoded. A list resource reads as an array and everything else as an object, so this returns the type they share |
| `NakStatusCode` | Set when the device answered with a negative acknowledgment instead of a reply |
| `NakStatusMessage` | The device's own explanation. The specification asks that you show it to the person using your application |
