---
layout: sdk_reference_page
title: MidiPropertySetRequest
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: A complete request from another device to change one of your resources
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

You get this from `Request` on [`MidiPropertySetRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertySetRequestedEventArgs/). It holds the whole request, with every piece already put back together and checked. You answer through the event args, not through this object.

You can keep the request after the event returns, for example to check it on another thread or show it in a history list. Keeping it doesn't keep the decision open, and it doesn't let you answer later. Only a deferral from the event args does that.

The values are copied when the request arrives. Each read of `Header`, `BodyAsJson`, `InitiatorMuid`, `DestinationMuid`, or `Group` gives you your own copy, so changing one doesn't change what another handler sees, or what gets saved.

## The body in three forms

`Body` is the data exactly as it was sent, after the pieces are joined, and still in the encoding the device used. `BodyAsText` and `BodyAsJson` are the same data, decoded.

For example, a device sends the JSON value `42` in Mcoded7. `Body` holds the bytes `00 34 32`. `BodyAsText` is the text `42`, and `BodyAsJson` is the number 42.

For binary data, such as a resource whose `MediaType` is `application/octet-stream`, `BodyAsText` is empty and `BodyAsJson` is null. Decode `Body` yourself with [`MidiPropertyExchangeCodec`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertyExchangeCodec/).

For a partial Set, the body holds only the changes, not the whole resource. It's a JSON object. Each key is a JSON Pointer to one value in the resource, and each value is the new string, number, or Boolean to put there. The responder has already checked that every path exists, and that the changes don't conflict.

> **Note:** Built-in support for `zlib+Mcoded7` is not available until we assess security of specific zlib releases.

## Properties

| Property | Description |
| -------- | ----------- |
| `Resource` | The name of the resource to change |
| `ResourceId` | Which copy of the resource. Empty when the request doesn't name one |
| `IsPartial` | True when the request changes only some values. See [The body in three forms](#the-body-in-three-forms) |
| `HeaderText` | The request header, as it arrived |
| `Header` | The request header, read as JSON. A new copy each time you read it |
| `MediaType` | The media type of the body. When the request doesn't say, this is the type that applies by default |
| `MutualEncoding` | The encoding of the body, such as `ASCII` or `Mcoded7`. When the request doesn't say, this is the encoding that applies by default |
| `Body` | The data as it was sent, still encoded |
| `BodyAsText` | The data, decoded, as text. Empty for binary data |
| `BodyAsJson` | The data, decoded, as JSON. It can be an object, an array, or a single value. Null for binary data. A new copy each time you read it |
| `InitiatorMuid` | The device that sent the request |
| `DestinationMuid` | The identifier the request was sent to. This is one of yours |
| `Group` | The group the request arrived on |
| `RequestId` | The request number the other device chose. It's only unique between the two devices, and only while the request is open |
