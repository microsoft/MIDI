---
layout: sdk_reference_page
title: MidiPropertySubscriptionUpdatedEventArgs
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: A device telling a subscriber that a resource it asked about has changed
---

[`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession/) passes these arguments to `PropertySubscriptionUpdated`. The session handles the reply to a device's update, so you don't need to answer.

If the SDK runs out of memory while creating the `Update` object, it tries to reply with status 500 instead of raising the event with incomplete data.

`Command` says what the device did:

- `full` carries the whole resource. Most devices send this.
- `partial` carries only what changed, in the form the specification defines for a partial update.
- `notify` only says that something changed. Ask for the resource yourself if you need the new value.
- `end` means the device dropped the subscription or withdrew its identifier. `IsSubscriptionEnded` is true, and the subscription is no longer active.

A device can end a subscription at any time, so handle `end` instead of assuming a subscription lasts as long as the session. Subscribe again if you still need the resource.

## Properties

| Property | Description |
| -------- | ----------- |
| `Subscription` | The subscription this update belongs to |
| `Command` | What the device did: `full`, `partial`, `notify`, or `end` |
| `IsSubscriptionEnded` | True when the device ended the subscription |
| `Update` | The device's update as a [`MidiPropertyExchangeResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertyExchangeResponse/). Null when the device withdrew its identifier |
