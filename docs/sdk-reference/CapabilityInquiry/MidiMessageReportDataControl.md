---
layout: sdk_reference_page
title: MidiMessageReportDataControl
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: enum
description: How much data a MIDI Message Report request asks for
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

You pass one of these to `GetMidiMessageReportAsync` on [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession/). On a responder, read it from `Request.MessageReportDataControl` on [`MidiMessageReportRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportRequestedEventArgs/).

## Values

| Value | Number | Description |
| ----- | ------ | ----------- |
| `NoData` | `0x00` | Send no values. Use it to find out which kinds of message a device can report, without asking for them. The reply's Begin message lists them |
| `NonDefaultValuesOnly` | `0x01` | Send only values that aren't at their defaults, and only the notes that are playing |
| `Full` | `0x7F` | Send every value the device can report |
