---
layout: sdk_reference_page
title: MidiCapabilityInquiryDeviceResponder
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: Answers capability inquiry for a virtual device
---

A [`MidiVirtualDevice`]({{ site.baseurl }}/sdk-reference/Transports/Virtual/MidiVirtualDevice) already answers endpoint discovery for you. This class does the same for capability inquiry. Give it the resources you want to publish, and the device answers Discovery, property exchange capability questions, requests for resources, profile questions, and requests for its product instance ID on its own.

The product instance ID it gives is the one in the virtual device's declared endpoint information, so endpoint discovery and capability inquiry always report the same ID. The specification allows only printable ASCII characters, up to 42 of them. If your ID doesn't fit that, the request comes to you through `MessageReceived` instead.

You get it from `MidiVirtualDevice.CapabilityInquiry`. It does nothing until you set `IsEnabled`. Answering Discovery tells others that this device supports capability inquiry, so it should only answer when that's true.

What the device says it can do comes from what you've given it, not from a setting. It says it does property exchange once it has a resource, and profile configuration once it has a profile. Saying it can do something and then not answering is worse than not saying it at all.

Identifiers belong to function blocks, not to devices. So a device with several function blocks answers Discovery once for each block, each with its own identifier. A new identifier is picked at random each time the device starts, and it must not be kept after a restart.

## Using the version 2 members

Version 2 of `MidiCapabilityInquiryApiContract` adds members to this class. They let the responder accept requests to turn profiles on and off, accept changes to resources, and send MIDI Message Reports, with your app making the decisions. They need a Windows update to work. Check for them in two steps:

1. Call `ApiInformation.IsApiContractPresent("Windows.Devices.Midi2.CapabilityInquiry.MidiCapabilityInquiryApiContract", 2)`. If it returns false, don't use any member marked as added in version 2.
2. Read `SupportsRequestHandling` on the responder. If it's false, the PC has version 2 of the contract but not the update. The new methods return false, `GetProfiles` returns an empty list, `GetResourceCanSet` returns `CanSetNone`, `ReceivablePropertySetMaximumSize` reads 0, `NakUnansweredInquiries` stays false, and the new events don't fire.

A true value means this PC can do the work. Your app still has to register profiles, resources, and reports before the responder offers them.

The events that wait for your app's decision are `ProfileChangeRequested`, `PropertySetRequested`, and `MidiMessageReportRequested`. Each one can take a deferral when you need more time. See [How MIDI-CI events wait for your app's decision]({{ site.baseurl }}/kb/midi-ci-app-decisions/).

### Two ways to manage profiles

`SetProfiles` is the first way. It lists the profiles at each address, and the responder only answers questions about them. Requests to turn a profile on or off come to you through `MessageReceived`, and you send the reports yourself.

`AddProfile` is the second way, added in version 2. The responder keeps track of each profile's state, answers requests to turn it on or off, and sends the reports. Your app decides through `ProfileChangeRequested`. You can't mix the two on one responder. Clear the lists you set with `SetProfiles` before your first `AddProfile`, or it fails. To go back to `SetProfiles`, create a new virtual device.

### Changes with the Windows update

When `SupportsRequestHandling` is true, some existing behavior changes, too:

- The `ResourceList` the responder sends lists every resource once, and never lists `ResourceList` itself. Devices can still ask for it.
- The IDs in the `DeviceInfo` resource come from the identity the device announces in Discovery, so the two always agree.
- When another device asks about profiles on the whole function block, the responder answers in the order the MIDI-CI specification sets: first the channels that have profiles, then one reply for each group in the block that has group profiles, then exactly one reply for the whole block, even when it's empty.
- The responder answers only for function blocks that are active and say they support MIDI-CI. Other blocks don't answer Discovery, and messages sent to them are ignored. A device that declares no function blocks answers once for each group, and its Reply to Discovery uses function block `0x7F`.
- Every function block reports the same `SupportedCategories`, the ones for the whole device.
- If you haven't set `DeviceInfo` but the device does property exchange, the responder still answers a `DeviceInfo` request. When the model name is empty, it uses the endpoint name. It doesn't make up a manufacturer, family or version. Without property exchange and without `DeviceInfo`, a `DeviceInfo` request gets no data.
- Messages addressed to an identifier this device doesn't own are ignored, with no NAK.
- A message with reserved bits set in its version byte gets NAK 02. That goes for messages sent to this device and for Discovery. ACK and NAK messages never get a reply.
- A request for the product instance ID gets NAK 00 when it asks for a status other than the product instance ID, or when the device has no valid ID to send.
- A message bigger than `ReceivableMaximumSystemExclusiveSize` is dropped. The size counts the `F0` and `F7` bytes.
- System Exclusive messages are put back together for each group on its own, so inquiries that arrive on two groups at the same time don't spoil each other.
- When there's more than one program list, a `ProgramList` request has to name one with `resId`. Without it, the reply is status 404. With just one list, a request without `resId` gets that list.
- The reply to an Inquiry: Property Exchange Capabilities says the device can take 4 requests at once. Without the update, it says 1.
- The responder sends resource data as ASCII only. A Get that asks for `ASCII` by name gets `mutualEncoding` set to `ASCII` in the reply, and a Get that doesn't name an encoding gets a reply without it. A Get that asks for any other encoding, such as `Mcoded7`, gets status 415 with the message "Only ASCII encoding is supported", even when your `ResourceList` lists that encoding. A `mutualEncoding` that isn't text gets 400. A resource that isn't there gets 404 first.
- A Get or a Set with `flowControl` set to true gets status 406 with the message "Flow control not supported". A `flowControl` that isn't true or false gets 400.
- In a `ResourceList` you supply, a resource that says it can be read in pages gets `canPaginate` set to false, unless the responder can page it. The responder pages a `ProgramList`, and data you published with `SetResource` that's a JSON array.
- A reply or a subscription update that takes more than one System Exclusive message stops partway when the other device sends a NAK for it, or a PE Notify with status 144 (Terminate) or 408 (Timeout). The Notify still comes to you through `MessageReceived`.
- Subscriptions: a request that ends a subscription gets status 404 when the subscribe ID is unknown or belongs to another device. A request to start one gets 405 when the resource has no data or doesn't accept subscriptions, and 503 when the responder has no subscribe ID left to give. Any command other than `start` or `end` gets 400. When the responder ends a subscription itself, its `end` message says `endedBy` is `responder`.
- `NotifyResourceChanged` always sends the whole new value with the `full` command, in as many System Exclusive messages as it needs. It never sends `notify`. If the resource no longer has data, its subscribers get an `end` message instead. Updates go on the group the subscription came in on.
- A device that subscribes says, in its Inquiry: Property Exchange Capabilities, how many requests it can take at once. The responder never has more updates and `end` messages waiting for that device to answer than that number, and it uses 1 until the device says. When a device is at its number, `NotifyResourceChanged` holds the update back and sends it after the device answers an earlier one, or after an earlier one has gone 3.5 seconds without an answer. A subscription has at most one held update, and it carries the resource as it is when it goes out, so quick changes reach the device as one update with the newest data. An `end` takes the place of an update held for the same subscription. Nothing held goes out after the responder is turned off or its connection closes.
- Replies and NAKs that answer the responder's own subscription updates aren't passed to `MessageReceived`. A reply with an error status ends that subscription. A NAK refuses only that one update.
- Once you've called `SetMidiMessageReportSupport` for a function block, the responder answers Inquiry: Process Inquiry Capabilities and MIDI Message Report Inquiry for that block itself. They no longer come through `MessageReceived`. A Process Inquiry Capabilities inquiry with a Device ID other than `0x7F` gets NAK 41. The reply says the block supports MIDI Message Reports only while it has at least one kind of message registered and a `MidiMessageReportRequested` handler is subscribed. `SupportedCategories` includes Process Inquiry under the same conditions.
- Profiles added with `AddProfile` follow these rules:
  - Discovery reports support for Profile Configuration while at least one profile is registered. Turning a profile off leaves it available. Removing the last profile clears that support from the next Discovery reply.
  - A Profile Details inquiry about an address where you haven't added any profiles gets NAK 03, the same as a request to turn a profile on or off there. A profile that isn't at an address you do use gets NAK 04. A target you haven't set with `SetProfileDetails` gets NAK 00.
  - Target `0x00` data in `SetProfileDetails` is accepted only for channel addresses.
  - The channel count matters only for channel addresses. It's ignored for group and function block addresses, and their reports carry a count of 0.
  - Profile Inquiries from lists set with `SetProfiles` are answered on the group the inquiry came in on. When any group profile is registered with `AddProfile`, a Profile Inquiry for the whole block gets a group reply (`0x7E`) on each group in the block, and then the block reply on the group the inquiry came in on.
  - Once you've called `AddProfile`, later calls to `SetProfiles` are ignored.

## Properties

| Property | Description |
| -------- | ----------- |
| `IsEnabled` | Off until your application turns it on. While it's off, nothing is answered |
| `SupportedCategories` | What this responder will say it can do in its Discovery reply. It depends on what you've given it to answer with |
| `ReceivableMaximumSystemExclusiveSize` | The largest System Exclusive message, in bytes, this device says it can receive. It's never lower than the minimum the specification requires for profiles or property exchange, which is 512 bytes |
| `DeviceInfo` | The `DeviceInfo` resource this device publishes |
| `ChannelList` | The `ChannelList` resource this device publishes |
| `ResourceList` | The `ResourceList` resource. If you don't supply one, it's built from everything else you've set, so you don't have to describe the device twice |
| `SupportsRequestHandling` | True when this PC has the Windows update that makes the version 2 members work. See [Using the version 2 members](#using-the-version-2-members). Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `NakUnansweredInquiries` | Set to true to have the responder answer, with a NAK, any inquiry sent to it that nothing else answers. `UnansweredInquiryReceived` is raised first, so you can answer it yourself. Off by default. Read it back after you set it, because it stays false if the responder can't turn it on. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `ReceivablePropertySetMaximumSize` | The largest change to a resource, in bytes, the responder accepts. It counts the data as it was sent, across every piece, not the header. Larger changes are refused with status 413. The default is 256 KiB. Added in version 2 of `MidiCapabilityInquiryApiContract` |

## Methods

| Method | Description |
| ------ | ----------- |
| `GetMuid(functionBlockNumber)` | The identifier for a function block. It's picked the first time you ask for it |
| `RegenerateMuid(functionBlockNumber)` | Picks a new identifier and tries to withdraw the old one, if any. True means the new identifier was assigned. The specification requires this when a function block moves to different groups or changes how many groups it covers |
| `SetProgramList(resourceId, programList)` | Publishes a program list. A device can publish more than one, each with its own resource id. Pass an empty id if the device has only one. Pass null to remove the list |
| `GetProgramList(resourceId)` | The program list published with that resource id, or null |
| `SetResource(resource, resourceId, jsonData)` | Publishes a resource this API has no type for, as the resource's JSON text. Use it for resources from specifications the API doesn't cover |
| `RemoveResource(resource, resourceId)` | Returns true if it removed a resource published with `SetResource`, or false if no resource was removed |
| `SetResourceSubscribable(resource, canSubscribe)` | Lets others ask to be told when this resource changes, so they don't have to keep asking. It's off for every resource until you turn it on, because a device that accepts a subscription is promising to send updates, and it should only promise that if it will |
| `IsResourceSubscribable(resource)` | Whether this resource accepts subscriptions |
| `NotifyResourceChanged(resource, resourceId)` | Sends the resource to everyone subscribed to it. Call it after you change the resource, not before. Returns how many subscribers were told, including those whose update is held until their device can take it |
| `SetProfiles(deviceId, enabledProfiles, disabledProfiles)` | Sets the profiles at one address. `deviceId` is `0x00` to `0x0F` for a channel, `0x7E` for a group, or `0x7F` for the whole function block |
| `SendProfileEnabledReport(functionBlockNumber, deviceId, profileId, channelCount)` | Tells everyone that a profile was turned on |
| `SendProfileDisabledReport(functionBlockNumber, deviceId, profileId, channelCount)` | Tells everyone that a profile was turned off |
| `SendProfileAddedReport(functionBlockNumber, deviceId, profileId)` | Tells everyone that this device gained a profile |
| `SendProfileRemovedReport(functionBlockNumber, deviceId, profileId)` | Tells everyone that this device lost a profile |

The four `SendProfile` report methods return true if the send succeeded. They don't change the list of profiles you supply with `SetProfiles`.

These methods were added in version 2 of `MidiCapabilityInquiryApiContract`:

| Method | Description |
| ------ | ----------- |
| `AddProfile(address, profileId, enabled, channelCount)` | Registers a profile at a [`MidiProfileAddress`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileAddress/). The responder then answers questions about it, and requests to turn it on or off. `channelCount` is how many channels a channel profile uses, and 0 for a group or function block profile. Returns false if the address isn't one this device uses, the profile is already registered there, or the ID isn't valid. Fails while lists set with `SetProfiles` are in place. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `RemoveProfile(address, profileId)` | Removes a registered profile. If it's on, the responder turns it off first and tells everyone. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `SetProfileEnabled(address, profileId, enabled)` | Turns a registered profile on or off from your app, for example from your own user interface, and tells everyone. If the profile is already in that state, it returns true and sends no report. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `GetProfiles()` | A snapshot of every registered profile, as [`MidiDeviceProfileState`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiDeviceProfileState/). Changing what it returns doesn't change the device. Empty if the call fails. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `SetProfileDetails(address, profileId, inquiryTarget, targetData)` | Sets the answer to a Profile Details inquiry for one target. The profile specification defines the targets and their data. For a profile that can use more than one channel, target `0x00` is the number of channels. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `SetResourceCanSet(resource, canSet)` | Lets other devices change a resource. `canSet` is `MidiResourceListEntry.CanSetNone`, `CanSetFull`, or `CanSetPartial`. `CanSetFull` allows only a whole new value, and `CanSetPartial` allows both whole and partial changes. Every resource starts at `CanSetNone`. `ResourceList` shows the value. Once any resource is settable, changes come through `PropertySetRequested`, not `MessageReceived`. Setting `CanSetNone` again cancels changes still waiting for that resource. Don't make identity or catalog resources settable. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `GetResourceCanSet(resource)` | The value set with `SetResourceCanSet`. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `TrySetReceivablePropertySetMaximumSize(byteCount)` | Changes `ReceivablePropertySetMaximumSize`. Returns false, and keeps the old limit, for 0 or a size the responder can't support. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `SetMidiMessageReportSupport(functionBlockNumber, group, channelsInUse, systemMessages, channelControllerMessages, noteDataMessages)` | Says which kinds of message your app can report for one group of a function block. `channelsInUse` has one bit for each channel, with bit 0 for the first channel. The channel and note kinds apply to every channel you list, so only list kinds you can report on all of them. A new call replaces the old one for that block and group. No channels and every kind set to `None` removes it. Subscribe to `MidiMessageReportRequested` first. Returns false if no handler is subscribed, if a value is outside its flags, if you list controller or note kinds with no channels, or if the group isn't part of that function block. Changing or removing support stops any report for that block that's still in progress, and nothing more is sent for it. Added in version 2 of `MidiCapabilityInquiryApiContract` |

The methods that change a registered profile, such as `AddProfile`, `RemoveProfile` and `SetProfileEnabled`, return true once the change is made, even if the report to other devices couldn't be sent. While `IsEnabled` is false, the change is made but no report is sent, and none is saved for later.

## Events

| Event | Description |
| ----- | ----------- |
| `MessageReceived(source, args)` | Raised with `MidiCapabilityInquiryMessageReceivedEventArgs` for capability inquiry messages this responder didn't handle itself. Use this event to support requests the API doesn't handle. With `NakUnansweredInquiries` on, an inquiry nothing answered is raised here after `UnansweredInquiryReceived`, so you can watch it. Don't send a second reply from here. Once a resource is settable, or a profile is added with `AddProfile`, the requests the responder now handles no longer come through this event |
| `UnansweredInquiryReceived(source, args)` | Raised with [`MidiUnansweredInquiryReceivedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiUnansweredInquiryReceivedEventArgs/) when `NakUnansweredInquiries` is on and an inquiry sent to this device has no other answer. Set `Handled` to true to answer it yourself. Otherwise the responder sends a NAK. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `MuidInvalidated(source, args)` | Raised once with [`MidiMuidInvalidatedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMuidInvalidatedEventArgs/) when one of this device's identifiers, or the identifier of a device it's talking to, is withdrawn. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `ProfileChangeRequested(source, args)` | Raised with [`MidiProfileChangeRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileChangeRequestedEventArgs/) when another device asks to turn a profile added with `AddProfile` on or off. Without a handler, the change is made. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `PropertySetRequested(source, args)` | Raised with [`MidiPropertySetRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertySetRequestedEventArgs/) when another device sends a complete, valid change to a settable resource. Without an answer, a resource published with `SetResource` is saved, and any other resource is refused with 405. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `MidiMessageReportRequested(source, args)` | Raised with [`MidiMessageReportRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportRequestedEventArgs/) when another device asks for a MIDI Message Report your app registered with `SetMidiMessageReportSupport`. Up to 4 reports can wait for your app or be sent at once. More get NAK 40. Added in version 2 of `MidiCapabilityInquiryApiContract` |

`ProfileChangeRequested`, `PropertySetRequested` and `MidiMessageReportRequested` wait for your app's decision. If a handler for one of them throws an exception, that counts as a refusal, even if the handler already said yes. The handler stays subscribed. A handler whose app has closed or crashed is removed from the event, and it doesn't count as a refusal.

## Examples

* [C++ Sample](https://github.com/microsoft/MIDI/blob/main/samples/cpp-winrt/capability-inquiry-virtual-device/main_capability_inquiry_virtual_device.cpp)
* [C# Sample](https://github.com/microsoft/MIDI/blob/main/samples/csharp-net/capability-inquiry-virtual-device/Program.cs)
