---
layout: sdk_namespace_page
title: MIDI CI Namespace Overview
namespace: Windows.Devices.Midi2.CapabilityInquiry
description: Namespace for MIDI-CI types
---

MIDI Capability Inquiry is how a device tells you what it is, what its channels are set to, and what patches it has, without your application needing to know anything about that make of device. A patch browser in a sequencer is built on it.

Most applications want [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession). It owns an identifier, numbers its own requests, puts replies that arrive in pieces back together, pages through long lists, and gives up on a device that isn't going to answer. That leaves your code with just the question you want to ask.

An application that wants to act as a device instead uses `MidiVirtualDevice.CapabilityInquiry`, a [`MidiCapabilityInquiryDeviceResponder`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryDeviceResponder). Give it the lists you want to publish, and it answers for you.

Underneath both of those are [`MidiCapabilityInquiryMessage`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryMessage) and [`MidiCapabilityInquiryMessageBuilder`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryMessageBuilder), which read and write single messages. Use them for anything the other two types don't cover.

Everything here is sent as UMP. There's no MIDI 1.0 byte stream version.

## Sessions and devices

| Type | Description |
| ---- | ----------- |
| [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession) | Asks capability inquiry questions over an endpoint connection and waits for the answers |
| [`MidiCapabilityInquiryDeviceResponder`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryDeviceResponder) | Answers capability inquiry for a virtual device |
| [`MidiCapabilityInquiryResponder`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryResponder) | A device that answered Discovery |
| [`MidiPropertyExchangeResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertyExchangeResponse) | The answer to a property exchange request |
| [`MidiProfileInquiryResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileInquiryResponse) | What a responder said about the profiles at one address |
| [`MidiCapabilityInquiryMessageReceivedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryMessageReceivedEventArgs) | A message that arrived without being asked for |

## Messages

| Type | Description |
| ---- | ----------- |
| [`MidiCapabilityInquiryMessage`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryMessage) | A message that arrived, decoded |
| [`MidiCapabilityInquiryMessageBuilder`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryMessageBuilder) | Builds messages as the UMP packets that carry them |
| [`MidiCapabilityInquiryMessageType`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryMessageType) | Which kind of message a message is |
| [`MidiCapabilityInquiryCategories`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryCategories) | What a device says it can do |
| [`MidiCapabilityInquiryStatus`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryStatus) | How a request ended |
| [`MidiUniqueId`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiUniqueId) | The identifier a device answers to, for as long as it's powered on |
| [`MidiProfileId`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileId) | The five-byte identifier of a profile |

## Property exchange resources

| Type | Description |
| ---- | ----------- |
| [`MidiDeviceInfo`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiDeviceInfo) | What a device says about itself |
| [`MidiResourceList`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiResourceList) | Everything a device offers, and what you can do with each one |
| [`MidiResourceListEntry`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiResourceListEntry) | One entry in that list |
| [`MidiChannelList`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiChannelList) | What a device says about each of its channels |
| [`MidiChannelListEntry`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiChannelListEntry) | One entry in that list |
| [`MidiProgramList`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProgramList) | The programs a device offers |
| [`MidiProgramListEntry`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProgramListEntry) | One entry in that list |
| [`MidiResourceLink`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiResourceLink) | A pointer from one resource to another |

## Added in version 2

These types were added in version 2 of `MidiCapabilityInquiryApiContract`. They need the Windows update that adds that version. First check for the contract with `ApiInformation.IsApiContractPresent`. Then check `SupportsExtendedTransactions` on the session, or `SupportsRequestHandling` on the responder. Several of the new events let your app take its time to decide how to answer. [How MIDI-CI events wait for your app's decision]({{ site.baseurl }}/kb/midi-ci-app-decisions/) explains how that works.

### Profiles

| Type | Description |
| ---- | ----------- |
| [`MidiProfileAddress`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileAddress) | Where a profile lives on a device: a channel, a group, or a function block |
| [`MidiProfileAddressKind`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileAddressKind) | Which of those an address is |
| [`MidiDeviceProfileState`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiDeviceProfileState) | A profile a virtual device offers, and whether it's on |
| [`MidiProfileChangeRequest`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileChangeRequest) | Another device's request to turn a profile on or off |
| [`MidiProfileChangeRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileChangeRequestedEventArgs) | Lets your app accept or refuse that request |
| [`MidiAllProfilesResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiAllProfilesResponse) | Every reply to a question about a whole function block's profiles |
| [`MidiProfileDetailsResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileDetailsResponse) | The answer to a Profile Details inquiry |
| [`MidiProfileChangeResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileChangeResponse) | What happened when you asked a device to turn a profile on or off |

### Property exchange requests

| Type | Description |
| ---- | ----------- |
| [`MidiPropertySetRequest`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertySetRequest) | Another device's request to change a resource on a virtual device |
| [`MidiPropertySetRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertySetRequestedEventArgs) | Lets your app accept or refuse that change |
| [`MidiPropertyExchangeCodec`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertyExchangeCodec) | Encodes and decodes property data |

### Process Inquiry

| Type | Description |
| ---- | ----------- |
| [`MidiProcessInquiryCapabilitiesResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProcessInquiryCapabilitiesResponse) | Which Process Inquiry features a device supports |
| [`MidiMessageReportResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportResponse) | The messages a device sent to report its current state |
| [`MidiMessageReportRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportRequestedEventArgs) | Lets a virtual device supply its current state when asked |
| [`MidiMessageReportGroup`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportGroup) | What a report must cover on one group |
| [`MidiMessageReportDataControl`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportDataControl) | What kind of report was asked for |
| [`MidiMessageReportSystemMessages`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportSystemMessages) | Which system messages a report covers |
| [`MidiMessageReportChannelControllerMessages`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportChannelControllerMessages) | Which channel controller messages a report covers |
| [`MidiMessageReportNoteDataMessages`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportNoteDataMessages) | Which note messages a report covers |

### Other

| Type | Description |
| ---- | ----------- |
| [`MidiEndpointProductInstanceIdResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiEndpointProductInstanceIdResponse) | A device's product instance ID |
| [`MidiUnansweredInquiryReceivedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiUnansweredInquiryReceivedEventArgs) | An inquiry nothing else answered, before the responder sends a NAK |
| [`MidiMuidInvalidatedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMuidInvalidatedEventArgs) | An identifier that was withdrawn |

## Examples

* [C++ Sample: browsing a device](https://github.com/microsoft/MIDI/blob/main/samples/cpp-winrt/capability-inquiry-browse/main_capability_inquiry_browse.cpp)
* [C++ Sample: reading channel and program lists](https://github.com/microsoft/MIDI/blob/main/samples/cpp-winrt/capability-inquiry-program-list/main_capability_inquiry_program_list.cpp)
* [C++ Sample: being a device](https://github.com/microsoft/MIDI/blob/main/samples/cpp-winrt/capability-inquiry-virtual-device/main_capability_inquiry_virtual_device.cpp)
* [C# Sample: browsing a device](https://github.com/microsoft/MIDI/blob/main/samples/csharp-net/capability-inquiry-browse/Program.cs)
* [C# Sample: reading channel and program lists](https://github.com/microsoft/MIDI/blob/main/samples/csharp-net/capability-inquiry-program-list/Program.cs)
* [C# Sample: being a device](https://github.com/microsoft/MIDI/blob/main/samples/csharp-net/capability-inquiry-virtual-device/Program.cs)
