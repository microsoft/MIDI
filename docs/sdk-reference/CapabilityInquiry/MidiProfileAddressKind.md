---
layout: sdk_reference_page
title: MidiProfileAddressKind
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: enum
description: Whether a profile address is a channel, a group, or a whole function block
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

Read it from `Kind` on a [`MidiProfileAddress`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileAddress/).

| Value | Number | Description |
| ----- | ------ | ----------- |
| `Channel` | 0 | One channel in one group. Device ID `0x00` to `0x0F` |
| `Group` | 1 | A whole group. Device ID `0x7E` |
| `FunctionBlock` | 2 | A whole function block, declared or implicit. Device ID `0x7F` |
