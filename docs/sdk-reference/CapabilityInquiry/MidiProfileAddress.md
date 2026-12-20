---
layout: sdk_reference_page
title: MidiProfileAddress
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
implements: Windows.Foundation.IStringable
description: Where a profile lives on a device - one channel, one group, or a whole function block
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

A profile can be turned on for one channel, for one group, or for a whole function block. This class says which. You create one with a static method, and then pass it to the profile methods on [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession/) and [`MidiCapabilityInquiryDeviceResponder`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryDeviceResponder/).

An address keeps copies of the group and channel you give it. Changing your `MidiGroup` or `MidiChannel` afterward doesn't change the address. Groups and channels count from zero here, the same as everywhere else in the API.

A device that doesn't declare any function blocks treats each group as its own block. That's called an implicit function block, and its block number is `0x7F`. Use `CreateImplicitFunctionBlock(group)` for it. `CreateFunctionBlock(0x7F)` returns null, because it has no group to tell you which implicit block you mean. Channel and group addresses on an implicit block also use `0x7F` as the block number.

The factories check that the values make sense. They return null for a value that can't be an address, such as a block number above `0x1F`. They don't check that the device really has that block, group, or channel. That's checked when you use the address.

This class works on version 2 of the contract even on a PC that doesn't have the Windows update with the new behavior. It doesn't talk to a device.

## Properties

| Property | Description |
| -------- | ----------- |
| `Kind` | Whether this is a channel, a group, or a whole function block, as a [`MidiProfileAddressKind`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileAddressKind/) |
| `FunctionBlockNumber` | The function block, from `0x00` to `0x1F`, or `0x7F` for an implicit block |
| `Group` | The group. Null for a numbered whole function block. Each read gives you a new copy, so changing it doesn't change the address |
| `Channel` | The channel. Null unless `Kind` is `Channel` |
| `DeviceId` | The Device ID byte that goes in the message: `0x00` to `0x0F` for a channel, `0x7E` for a group, and `0x7F` for a function block |

## Methods

| Method | Description |
| ------ | ----------- |
| `IsSameAddressAs(other)` | True when both addresses point to the same place. False when `other` is null |
| `ToString()` | (From `IStringable`) The address as text, for logs and debugging |

## Static Methods

| Static Method | Description |
| ------------- | ----------- |
| `CreateChannel(functionBlockNumber, group, channel)` | An address for one channel in a group. Returns null if a value is out of range |
| `CreateGroup(functionBlockNumber, group)` | An address for a whole group. Returns null if a value is out of range |
| `CreateFunctionBlock(functionBlockNumber)` | An address for a whole declared function block, from `0x00` to `0x1F`. Returns null for any other number, including `0x7F` |
| `CreateImplicitFunctionBlock(group)` | An address for the implicit function block that a group forms when the device declares no blocks. Returns null if `group` is null |

## Examples

### Create an address for channel 1 on group 1 of block 0

```csharp
var address = MidiProfileAddress.CreateChannel(0, new MidiGroup(0), new MidiChannel(0));
if (address is null)
{
    return; // A value was out of range.
}
```

```cpp
auto const address = MidiProfileAddress::CreateChannel(0, MidiGroup{ 0 }, MidiChannel{ 0 });
if (address == nullptr)
{
    return; // A value was out of range.
}
```
