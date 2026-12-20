---
layout: sdk_reference_page
title: MidiEndpointProductInstanceIdResponse
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: The product instance ID a device reported, which tells apart two of the same model
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

`GetEndpointProductInstanceIdAsync` on [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession/) returns this.

A product instance ID is like a serial number. Two keyboards of the same model report the same manufacturer, family, and model, but each should report its own product instance ID. Use it to remember settings for one particular device. Not every device has one.

This is the MIDI-CI way to ask for it, on the MIDI-CI path. Devices that support MIDI 2.0 endpoint discovery also report it in the endpoint's properties.

## Properties

| Property | Description |
| -------- | ----------- |
| `Status` | How the request ended |
| `ResponderMuid` | The device you sent the request to. It's set even when nothing came back, so check `Status` first |
| `Nak` | The NAK the device sent. Null unless `Status` is `NegativeAcknowledgment` |
| `ProductInstanceId` | The ID, in printable ASCII, up to 42 characters. Empty unless `Status` is `Success`. If the device sends an ID that breaks those rules, `Status` is `InvalidResponse` |
