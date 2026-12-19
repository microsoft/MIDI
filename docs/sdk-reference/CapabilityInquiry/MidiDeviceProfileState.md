---
layout: sdk_reference_page
title: MidiDeviceProfileState
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: One profile a responder manages, where it is, and whether it's turned on
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

You get these from `GetProfiles()` on [`MidiCapabilityInquiryDeviceResponder`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryDeviceResponder/), and from `Profile` on a [`MidiProfileChangeRequest`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileChangeRequest/).

Each one is a snapshot. It doesn't change when the profile does, and changing the objects it returns doesn't change the responder. Call `GetProfiles()` again to see the current state.

## Properties

| Property | Description |
| -------- | ----------- |
| `Address` | Where the profile is, as a [`MidiProfileAddress`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileAddress/) |
| `ProfileId` | The profile's full five-byte [`MidiProfileId`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileId/), including its level |
| `IsEnabled` | True when the profile is turned on |
| `ChannelCount` | How many channels a channel profile covers. 0 for a group or function block profile |
