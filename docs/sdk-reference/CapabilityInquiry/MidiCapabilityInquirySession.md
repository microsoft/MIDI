---
layout: sdk_reference_page
title: MidiCapabilityInquirySession
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
implements: Windows.Foundation.IClosable
description: Asks capability inquiry questions over an endpoint connection and waits for the answers
---

A session is the side that asks the questions. The MIDI-CI specification calls it an initiator. It keeps one identifier for as long as it's open, numbers its own requests, puts replies that arrive in pieces back together, and matches each reply to the request that caused it. Anything that arrives without being asked for is raised as an event instead. That way your application can act when a device announces a change, without having to keep asking.

The session doesn't take over the connection, and it doesn't close it. Several sessions can share one connection, each with its own identifier. That's how an application talks to more than one function block on the same endpoint.

The identifier is picked at random when the session is created. The specification says an identifier must not be kept after a restart, or be based on anything fixed about the PC. So don't store it or expect to see it again later. Closing the session withdraws it.

Methods ending in `Async` return an `IAsyncOperation` so your app can keep working while the session waits for replies. When a reply comes in pieces, each piece gives the transfer more time. The `Send` methods return a Boolean without waiting for a reply.

## Checking the result

Check the `IAsyncOperation` for null before you use `await`, `co_await`, or `.get()`. Null means the SDK couldn't create the operation. If the result is an object, check it for null too. The operation can finish even if the SDK couldn't create the result.

The SDK reports a failed request in the result instead of throwing an exception. If the result has a [`Status`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryStatus/), check it before using the data. `NoResponse` means the session stopped waiting without an answer. `Failed` means the SDK couldn't complete the request. Neither means the device refused it.

`GetResponders()` and `GetSubscriptions()` take a snapshot. If the SDK can't copy the whole list, it returns an empty list, not the first few entries. This doesn't change the session's list. If the SDK can't create even an empty list, it returns null. `DiscoverAsync()` uses the same kind of snapshot.

## Properties

| Property | Description |
| -------- | ----------- |
| `SourceMuid` | This session's own identifier, picked when the session was created |
| `Group` | Which group capability inquiry messages are sent on. Group 1 unless you change it |
| `ResponseTimeoutMilliseconds` | How long to wait for an answer before giving up. The default is two seconds, which is long enough for a busy device, and short enough that a device that won't answer doesn't hold up your user interface |
| `Identity` | What this session says about itself when it announces itself with Discovery |
| `SupportedCategories` | Which capability inquiry categories this session says it supports, also sent with Discovery. The default is property exchange and profile configuration, which is right for an application that only asks questions. If your application answers questions too, list only what it really answers |
| `ReceivableMaximumSystemExclusiveSize` | The largest System Exclusive message, in bytes, this session says it can receive, also sent with Discovery. The default is `MidiCapabilityInquiryMessageBuilder.MinimumReceivableSystemExclusiveSize` (512), the smallest the specification allows. A smaller value is raised to that minimum |
| `IsOpen` | True while this inquiry session is open. This doesn't tell you whether the underlying endpoint connection is open |

## Methods

| Method | Description |
| ------ | ----------- |
| `GetResponders()` | Every responder found so far, including any that announced themselves without being asked |
| `GetResponder(muid)` | One responder by identifier, or null |
| `DiscoverAsync()` | Sends Discovery and waits for the timeout or for the session to close. Returns the list of known responders, including any found before this call |
| `SendInvalidateMuid()` | Sends a message to withdraw this session's identifier. Returns true if the send succeeded. This doesn't close the session or pick a new identifier. Closing the session sends the message for you |
| `RequestPropertyExchangeCapabilitiesAsync(destinationMuid)` | Asks the responder how many requests it will take at once and saves the answer on the responder. Returns a `MidiCapabilityInquiryStatus`. The session does this on its own before its first property request to a responder |
| `GetPropertyDataAsync(destinationMuid, header)` | The header names the resource and holds any options. Returns a [`MidiPropertyExchangeResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertyExchangeResponse/) with the pieces of the reply put together |
| `SetPropertyDataAsync(destinationMuid, header, body)` | Sends a resource in pieces that fit what the device said it can receive. If the SDK can't read all of `body`, it sends no part of the Set request. Returns a [`MidiPropertyExchangeResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertyExchangeResponse/) |
| `GetResourceListAsync(destinationMuid)` | Returns a [`MidiResourceList`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiResourceList/), or null if the request fails or the reply can't be read |
| `GetDeviceInfoAsync(destinationMuid)` | Returns a [`MidiDeviceInfo`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiDeviceInfo/), or null if the request fails or the reply can't be read |
| `GetChannelListAsync(destinationMuid)` | Returns a [`MidiChannelList`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiChannelList/), or null if the request fails or the reply can't be read |
| `GetProgramListAsync(destinationMuid, resourceId)` | Combines pages into a [`MidiProgramList`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProgramList/). The result can be null or incomplete. Pass an empty resource id for a device with only one list |
| `GetProgramListPageAsync(destinationMuid, resourceId, offset, limit)` | Returns one page as a `MidiProgramList`, or null if the request fails. Use this to control paging yourself |
| `SubscribeAsync(destinationMuid, resource, resourceId)` | Asks to be told when a resource changes. Check `CanSubscribe` on the resource first. If the device refuses, you still get a [`MidiPropertySubscription`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertySubscription/) with `IsActive` set to false. Check `Status` to find out why a subscription isn't active |
| `UnsubscribeAsync(subscription)` | Removes the subscription and marks it inactive locally before asking the device to end it. Returns true if the request succeeds. A failed request doesn't reactivate the subscription |
| `GetSubscriptions()` | A read-only snapshot of the subscriptions this session holds |
| `GetProfilesAsync(destinationMuid, deviceId)` | Returns a `MidiProfileInquiryResponse` for an address. `deviceId` is `0x00` to `0x0F` for a channel, `0x7E` for a group, or `0x7F` for the whole function block |
| `SendSetProfileOn(destinationMuid, deviceId, profileId, channelCount)` | Asks a device to turn on a profile. True means the send succeeded, not that the device agreed. Watch `ProfileStateChanged` to see what the device did |
| `SendSetProfileOff(destinationMuid, deviceId, profileId)` | Asks a device to turn off a profile. Returns true if the send succeeded |
| `Close()` | (From `IClosable`) Marks subscriptions inactive and asks the devices to end them without waiting for replies. Withdraws the identifier, stops listening, and ends any requests that are still waiting |

## Events

| Event | Description |
| ----- | ----------- |
| `ProfileStateChanged(source, args)` | Raised when a device reports that a profile was added, removed, turned on, or turned off. `MessageReceived` follows with the same `MidiCapabilityInquiryMessageReceivedEventArgs` |
| `ResponderFound(source, responder)` | Raised when Discovery or a Discovery Reply adds a new `MidiCapabilityInquiryResponder`. Another announcement with the same identifier updates the list without raising this event again |
| `PropertySubscriptionUpdated(source, args)` | Raised with `MidiPropertySubscriptionUpdatedEventArgs` when a device updates or ends a subscription, or withdraws its identifier while you have a subscription |
| `MessageReceived(source, args)` | Raised with `MidiCapabilityInquiryMessageReceivedEventArgs` for messages such as a device's own Discovery. Replies matched to waiting requests and subscription updates don't come through this event |

## Static Methods

| Static Method | Description |
| ------------- | ----------- |
| `Create(connection)` | Creates a session with a new random identifier and listens for `MessageReceived` on the connection |
| `Create(connection, identity)` | The same, for an application that is also a device and already has an identity to announce |

Open the connection before calling `Create`. Both overloads return null if the connection is null or setup fails. The session needs the connection's `MessageReceived` event to receive replies, so don't use a raw COM receive callback or a plugin that hides those replies.

## Examples

* [C++ Sample: browsing a device](https://github.com/microsoft/MIDI/blob/main/samples/cpp-winrt/capability-inquiry-browse/main_capability_inquiry_browse.cpp)
* [C++ Sample: reading channel and program lists](https://github.com/microsoft/MIDI/blob/main/samples/cpp-winrt/capability-inquiry-program-list/main_capability_inquiry_program_list.cpp)
* [C# Sample: browsing a device](https://github.com/microsoft/MIDI/blob/main/samples/csharp-net/capability-inquiry-browse/Program.cs)
* [C# Sample: reading channel and program lists](https://github.com/microsoft/MIDI/blob/main/samples/csharp-net/capability-inquiry-program-list/Program.cs)
