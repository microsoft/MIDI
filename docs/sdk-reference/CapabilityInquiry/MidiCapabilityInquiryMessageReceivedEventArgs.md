---
layout: sdk_reference_page
title: MidiCapabilityInquiryMessageReceivedEventArgs
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: A capability inquiry message, its group, and its timestamp
---

The `MessageReceived` events on `MidiCapabilityInquirySession` and `MidiCapabilityInquiryDeviceResponder` use these arguments. The session also uses them for `ProfileStateChanged`. Subscription updates come through `PropertySubscriptionUpdated` instead, with [`MidiPropertySubscriptionUpdatedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertySubscriptionUpdatedEventArgs/).

## Properties

| Property | Description |
| -------- | ----------- |
| `Message` | The message, decoded |
| `Group` | The group it arrived on |
| `Timestamp` | When it arrived |
