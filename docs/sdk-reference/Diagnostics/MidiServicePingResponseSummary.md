---
layout: sdk_reference_page
title: MidiServicePingResponseSummary
namespace: Windows.Devices.Midi2.Diagnostics
type: runtimeclass
description: Overall response from pinging the MIDI Service
---

A summary of all the pings sent to the MIDI service. Most applications don't need it.

## Properties

| Property | Description |
|---|---|
| `Success` | True if all the requested pings came back in time |
| `FailureReason` | If the ping failed, why |
| `TotalPingRoundTripMidiClock` | The sum of the round trips in MIDI clock ticks, not the time the whole call took. Several pings can be in progress at once |
| `AveragePingRoundTripMidiClock` | The average round trip in MIDI clock ticks, rounded down to a whole tick |
| `Responses` | A read-only list of [`MidiServicePingResponse`]({{ site.baseurl }}/sdk-reference/Diagnostics/MidiServicePingResponse/) objects in send order. If the wait times out, the list is empty even if some replies arrived |
