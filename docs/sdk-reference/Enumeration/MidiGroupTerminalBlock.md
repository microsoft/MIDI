---
layout: sdk_reference_page
title: MidiGroupTerminalBlock
namespace: Windows.Devices.Midi2.Enumeration
type: runtimeclass
implements: Windows.Foundation.IStringable
description: An optional and static definition of the use of groups for an endpoint
---

A group terminal block describes a range of groups on an endpoint. USB devices can supply these blocks in their descriptors. Windows MIDI Services also reports them for some other endpoints, including loopbacks and Network MIDI 2.0 endpoints. When a device has function blocks, use those instead to find its active groups and their names. See [MidiFunctionBlock]({{ site.baseurl }}/sdk-reference/Enumeration/MidiFunctionBlock/).

> **Note:** On a USB MIDI 1.0 device, virtual cables can appear as separate groups on one endpoint. Check each block's `Direction`, `FirstGroup`, and `GroupCount` rather than assuming there's one block per group.

## Properties

| Property | Description |
| --------------- | ----------- |
| `Number` | The block number |
| `Name` | The block name from the device or transport. For a USB MIDI 1.0 device, this can be the `iJack` string |
| `Direction` | Which way messages go, from the block's point of view |
| `Protocol` | Which protocol the block uses. Ignore the jitter reduction values here. Jitter reduction timestamps are agreed on during protocol negotiation, and the service handles them completely |
| `FirstGroup` | The first group this block covers |
| `GroupCount` | How many groups this block covers |
| `MaxDeviceInputBandwidthIn4KBitsPerSecondUnits` | The device's maximum input bandwidth from the USB descriptors, in units of 4 kilobits per second. See the USB MIDI 2.0 specification for details |
| `MaxDeviceOutputBandwidthIn4KBitsPerSecondUnits` | The device's maximum output bandwidth from the USB descriptors, in units of 4 kilobits per second. See the USB MIDI 2.0 specification for details |
| `CalculatedMaxDeviceInputBandwidthBitsPerSecond` | `MaxDeviceInputBandwidthIn4KBitsPerSecondUnits`, worked out in bits per second |
| `CalculatedMaxDeviceOutputBandwidthBitsPerSecond` | `MaxDeviceOutputBandwidthIn4KBitsPerSecondUnits`, worked out in bits per second |

## Functions

| Function | Description |
| --------------- | ----------- |
| `IncludesGroup(group)` | Returns true if this block covers the group |
| `AsEquivalentFunctionBlock()` | Returns a read-only `MidiFunctionBlock` with the same name, direction and group range. It estimates information the block doesn't provide, such as the number of SysEx 8 streams. Don't treat those estimates as capabilities the device reported |

## Static Properties

| Static Property | Description |
| --------------- | ----------- |
| `ShortLabel` | The short name for a group terminal block in the user's language |
| `ShortLabelPlural` | The plural of the short name |
| `LongLabel` | The full name in the user's language |
| `LongLabelPlural` | The plural of the full name |
