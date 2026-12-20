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

## Changes with the Windows update

On a PC with the Windows update that adds version 2 of `MidiCapabilityInquiryApiContract`, `SupportsExtendedTransactions` on the session is true, and these things change:

- The session replies once to each update from the device, before it raises this event.
- An update can arrive in more than one piece. The session puts it back together before it raises the event.
- An update whose last piece is numbered 0 may be incomplete. The session doesn't raise this event for it.
- When 32 updates are already arriving at once, a new one gets status 343, which tells the device to try again later. The session doesn't raise this event for it.
- An update whose next piece doesn't arrive within the session's `ResponseTimeoutMilliseconds` is dropped. The session doesn't raise this event for it.
- For `notify`, your app still asks for the new value by default. If you set `AutoRefreshSubscriptions` on the session to true, the session asks for you. It then raises one event with `Command` set to `notify`, and `Update` holds the result of that request, even if it failed. Don't ask for the resource a second time.

## Properties

| Property | Description |
| -------- | ----------- |
| `Subscription` | The subscription this update belongs to |
| `Command` | What the device did: `full`, `partial`, `notify`, or `end` |
| `IsSubscriptionEnded` | True when the device ended the subscription |
| `Update` | The device's update as a [`MidiPropertyExchangeResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertyExchangeResponse/). Null when the device withdrew its identifier |
