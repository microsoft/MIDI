---
layout: sdk_reference_page
title: MidiSystemTimerSettings
namespace: Windows.Devices.Midi2
type: struct
description: Information about the current Windows system timer configuration
---

`MidiClock.GetCurrentSystemTimerInfo()` returns this struct. It tells you how often the Windows system timer fires right now, and the fastest and slowest it can go. All three fields use MIDI clock ticks. Use `MidiClock.ConvertTimestampTicksToMilliseconds` to get milliseconds. If the query fails, all three fields are zero.

## Struct Fields

| Field | Description |
| ----- | ----------- |
| `CurrentIntervalTicks` | The time between timer interrupts right now |
| `MinimumIntervalTicks` | The shortest time between timer interrupts this PC supports |
| `MaximumIntervalTicks` | The longest time between timer interrupts this PC supports |
