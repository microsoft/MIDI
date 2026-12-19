---
layout: sdk_reference_page
title: MidiAllProfilesResponse
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: Every profile a function block reported, from one whole-block profile inquiry
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

`GetAllProfilesAsync` on [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession/) returns this. It asks a whole function block about its profiles, and collects every reply.

A device answers that question with a series of replies. First come the channels that have profiles. Then comes one reply for each group in the block that has group profiles. Last comes exactly one reply for the whole block, even when it's empty. That last reply is how the session knows the list is complete. `Status` is `Success` only when it arrives.

Check that the response isn't null and `Status` is `Success` before you read `Replies`. A device that sent some replies but never sent the last one gives `InvalidResponse`. A device that didn't answer at all gives `NoResponse`. Neither is the same as a device with no profiles.

To ask about just one channel, group, or block, use `GetProfilesAsync` instead.

## Properties

| Property | Description |
| -------- | ----------- |
| `Status` | How the request ended |
| `ResponderMuid` | The device you sent the request to. It's set even when nothing came back, so check `Status` first |
| `Nak` | The NAK the device sent. Null unless `Status` is `NegativeAcknowledgment` |
| `Replies` | Every reply, as a [`MidiProfileInquiryResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileInquiryResponse/), in the order they arrived, including the last one for the whole block. Use `DeviceId` and `Group` on each reply to see which address it describes. Empty unless `Status` is `Success` |
