---
layout: sdk_reference_page
title: MidiMuidInvalidatedEventArgs
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: An identifier that was withdrawn, and the one that replaced it, if any
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

A MIDI-CI identifier (MUID) can be withdrawn at any time. A device withdraws its own when it restarts or moves a function block. Your own session or responder can lose its identifier too, for example when another device turns out to be using the same one. [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession/) and [`MidiCapabilityInquiryDeviceResponder`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryDeviceResponder/) raise `MuidInvalidated` once each time this happens.

By the time the event is raised, the SDK has already cleaned up. Requests waiting on that identifier finish with `Status` set to `Canceled`. Subscriptions with it end. Anything the session remembered about it, such as its capabilities, is gone. Other devices aren't affected.

If it was a device you were talking to, run Discovery again to find it under its new identifier. If it was your own, `SourceMuid` or `GetMuid` already returns the new one. Keep any history you saved under the old identifier, but don't send anything to it.

Withdrawing an identifier doesn't turn off a device's profiles.

## Properties

| Property | Description |
| -------- | ----------- |
| `InvalidatedMuid` | The identifier that was withdrawn |
| `ReplacementMuid` | The new identifier, when this session or responder picked one to replace its own. Null when a device went away, or when the identifier wasn't replaced |
| `IsLocal` | True when the withdrawn identifier was this session's or this responder's own |
| `Group` | The group affected, when it's known. Null otherwise |
| `FunctionBlockNumber` | The function block affected: `0x00` to `0x1F` for a declared block, or `0x7F` for an implicit block. Null when it isn't known, for example with a device that uses the first MIDI-CI message version |
