---
layout: sdk_reference_page
title: MidiProfileInquiryResponse
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: What a responder said about the profiles at one address
---

Check that the response isn't null and `Status` is `Success` before reading the lists. If both lists are empty after a successful request, the responder has no profiles at the address you asked about. Empty lists after a failed request tell you nothing about which profiles the device supports.

## Properties

| Property | Description |
| -------- | ----------- |
| `Status` | How the request ended |
| `ResponderMuid` | The device you sent the request to. It's set even when nothing came back, so check `Status` first |
| `DeviceId` | The address the question was asked about: a channel from `0x00` to `0x0F`, a group with `0x7E`, or the whole function block with `0x7F` |
| `EnabledProfiles` | Profiles the responder supports that are turned on now |
| `DisabledProfiles` | Profiles the responder supports that are turned off. These are the ones worth offering to turn on |
| `Group` | The group the reply arrived on. Use it to tell apart replies from different groups of one device. Null when it isn't known. Changing the object you get back doesn't change the response. Added in version 2 of `MidiCapabilityInquiryApiContract` |

## Asking about a whole function block

`GetAllProfilesAsync` on the session asks about a whole function block at once. It returns one of these responses for each reply, in a [`MidiAllProfilesResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiAllProfilesResponse/). The device's last reply is always the one for the whole function block, with `DeviceId` `0x7F`.
