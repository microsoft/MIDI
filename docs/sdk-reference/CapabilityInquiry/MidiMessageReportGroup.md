---
layout: sdk_reference_page
title: MidiMessageReportGroup
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: The channels and kinds of message to report for one group
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

[`MidiMessageReportRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportRequestedEventArgs/) has one of these for each group your app should report on. Each one is the overlap between what the other device asked for and what your app registered with `SetMidiMessageReportSupport`. Report only what's listed here.

## Properties

| Property | Description |
| -------- | ----------- |
| `Group` | The group to report on. A new copy each time you read it |
| `ChannelMask` | The channels to report on in this group. Bit 0 is the first channel, and bit 15 is the sixteenth. Only channels your app registered are set. It can be 0 when only system state is asked for |
| `SystemMessages` | The kinds of system message to report, as [`MidiMessageReportSystemMessages`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportSystemMessages/) flags |
| `ChannelControllerMessages` | The kinds of controller message to report on each channel in `ChannelMask`, as [`MidiMessageReportChannelControllerMessages`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportChannelControllerMessages/) flags |
| `NoteDataMessages` | The kinds of note message to report on each channel in `ChannelMask`, as [`MidiMessageReportNoteDataMessages`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportNoteDataMessages/) flags |
