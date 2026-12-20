---
layout: sdk_reference_page
title: MidiProcessInquiryCapabilitiesResponse
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: Which Process Inquiry features a device supports
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

`GetProcessInquiryCapabilitiesAsync` on [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession/) returns this.

Process Inquiry lets you ask a device about its current state. Right now, the only Process Inquiry feature is the MIDI Message Report. If `SupportsMidiMessageReport` is true, you can call `GetMidiMessageReportAsync`.

Check that Discovery showed the Process Inquiry category before you ask. A device that doesn't support Process Inquiry usually sends a NAK, or doesn't answer.

| Result | What it means |
| ------ | ------------- |
| `Success` | The device answered. Read `SupportsMidiMessageReport` |
| `NegativeAcknowledgment` | The device sent a NAK. See `Nak` |
| `NoResponse` | No answer |
| `InvalidResponse` | The device's reply was missing the byte that lists its features |
| `Failed` | The MUID was null or broadcast, the session was closed, or something else went wrong on this PC |

## Properties

| Property | Description |
| -------- | ----------- |
| `Status` | How the request ended |
| `ResponderMuid` | The device you sent the request to. It's set even when nothing came back, so check `Status` first |
| `Nak` | The NAK the device sent. Null unless `Status` is `NegativeAcknowledgment` |
| `SupportsMidiMessageReport` | True when the device said it can send MIDI Message Reports |
