---
layout: sdk_reference_page
title: MidiProfileChangeResponse
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: The state a device reported after you asked it to turn a profile on or off
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

`SetProfileOnAsync` and `SetProfileOffAsync` on [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession/) return this. They send the request, then wait for the device to report the profile's state, send a NAK, or time out.

A device can say no. It does that by reporting the state the profile is still in. That's `Status` set to `Success`, because the device did answer, with `RequestedStateReached` set to false. So check both:

| Result | What it means |
| ------ | ------------- |
| `Success` and `RequestedStateReached` true | The device reported the state you asked for |
| `Success` and `RequestedStateReached` false | The device answered, and the profile is in the other state. It refused, or couldn't do it |
| `NegativeAcknowledgment` | The device sent a NAK. For example, it doesn't use that address, or doesn't have that profile. See `Nak` |
| `NoResponse` | No answer. Don't assume the profile is off |

Profile reports go to everyone and have no request number. The session matches the report to your request by device, address, profile, and timing. Another app, or someone at the device, could have changed the profile at the same moment. So this result tells you the state the device reported, not who caused it.

The older `SendSetProfileOn` and `SendSetProfileOff` methods only send the request. They don't wait for an answer.

## Properties

| Property | Description |
| -------- | ----------- |
| `Status` | How the request ended |
| `ResponderMuid` | The device you sent the request to. It's set even when nothing came back, so check `Status` first |
| `Nak` | The NAK the device sent. Null unless `Status` is `NegativeAcknowledgment` |
| `Address` | The address you asked about, as a [`MidiProfileAddress`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileAddress/) |
| `RequestedStateReached` | True when the device reported the state you asked for |
| `Report` | The Profile Enabled or Profile Disabled report the device sent, as a [`MidiCapabilityInquiryMessage`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryMessage/). Read its `ProfileId` and `ProfileChannelCount` to see exactly what the device turned on or off. Null when nothing came back, or when the device sent a NAK |

## Examples

### Turn a profile on

```csharp
var result = await session.SetProfileOnAsync(device, address, profileId, 1);
if (result?.Status == MidiCapabilityInquiryStatus.Success)
{
    if (result.RequestedStateReached)
    {
        // The profile is on. result.Report.ProfileId is the level the device chose.
    }
    else
    {
        // The device answered, and the profile is still off.
    }
}
```
