---
layout: sdk_reference_page
title: MidiProfileChangeRequest
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: A request from another device to turn one of your profiles on or off
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

You get this from `Request` on [`MidiProfileChangeRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileChangeRequestedEventArgs/). It holds what was asked for. You answer through the event args, not through this object.

You can keep the request after the event returns, for example to show it in a history list. Keeping it doesn't keep the decision open, and it doesn't let you answer later. Only a deferral from the event args does that.

The values are copied when the request arrives. Each read of `Profile` or `RequestedProfileId` gives you your own copy, so changing one doesn't change what another handler sees.

`RequestedProfileId` and `Profile.ProfileId` can be different. For a standard profile, a Set Profile On with level `0x7F` asks for the highest level the device supports. So a request for `7E 21 00 01 7F` can match a registered profile of `7E 21 00 01 01`. `RequestedProfileId` is what the other device sent, and `Profile.ProfileId` is the profile that will change. Keep both if you log requests.

## Properties

| Property | Description |
| -------- | ----------- |
| `Profile` | The registered profile this request matched, as a [`MidiDeviceProfileState`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiDeviceProfileState/). It shows the state **before** your decision |
| `RequestedProfileId` | The five bytes the other device sent |
| `TurnOnRequested` | True for Set Profile On, false for Set Profile Off |
| `RequestedChannelCount` | How many channels a Set Profile On asks for. 0 when the message doesn't carry a count, which includes every Set Profile Off |
| `InitiatorMuid` | The identifier of the device that asked |
