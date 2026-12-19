---
layout: sdk_reference_page
title: MidiProfileDetailsResponse
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: The details a device reported for one of its profiles
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

`GetProfileDetailsAsync` on [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession/) returns this. It asks a device for one piece of information about one profile, at one address.

Each profile specification says which inquiry targets it has and what their data means. The session doesn't read the data for you, with one exception you can read yourself: for a profile that can use more than one channel, target `0x00` is the number of MIDI channels. Its data is four bytes. The first two are the number of channels in use now, and the last two are the most it can use. Each number is two 7-bit bytes, with the low byte first. The number in use is 0 while the profile is turned off.

A device that doesn't have the profile sends a NAK. A device that has the profile but no answer for that target can send a NAK too.

## Properties

| Property | Description |
| -------- | ----------- |
| `Status` | How the request ended |
| `ResponderMuid` | The device you sent the request to. It's set even when nothing came back, so check `Status` first |
| `Nak` | The NAK the device sent. Null unless `Status` is `NegativeAcknowledgment` |
| `Address` | The address the details are for, as a [`MidiProfileAddress`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileAddress/) |
| `ProfileId` | The profile the details are for |
| `InquiryTarget` | Which piece of information this is. The profile specification defines the values |
| `TargetData` | The information, as the profile specification defines it |

## Examples

### Read the number of channels

```csharp
var details = await session.GetProfileDetailsAsync(device, address, profileId, 0x00);
if (details?.Status == MidiCapabilityInquiryStatus.Success && details.TargetData.Count == 4)
{
    var data = details.TargetData;
    int current = data[0] | (data[1] << 7);
    int maximum = data[2] | (data[3] << 7);
}
```
