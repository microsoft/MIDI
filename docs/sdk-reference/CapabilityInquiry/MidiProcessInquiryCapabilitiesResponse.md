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

## Properties

| Property | Description |
| -------- | ----------- |
| `Status` | How the request ended |
| `ResponderMuid` | Which responder answered. Null when nothing came back |
| `Nak` | The NAK the device sent. Null unless `Status` is `NegativeAcknowledgment` |
| `SupportsMidiMessageReport` | True when the device said it can send MIDI Message Reports |
