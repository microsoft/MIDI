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

## Using the version 2 members

Version 2 of `MidiCapabilityInquiryApiContract` adds members to this class. They need a Windows update to work. Check for them in two steps:

1. Call `ApiInformation.IsApiContractPresent("Windows.Devices.Midi2.CapabilityInquiry.MidiCapabilityInquiryApiContract", 2)`. If it returns false, don't use any member marked as added in version 2.
2. Read `SupportsExtendedTransactions` on the session. If it's false, the PC has version 2 of the contract but not the update. The new `Async` methods finish with `Status` set to `Failed`, `SendProfileSpecificData` returns false, the new options stay false, and the new events don't fire.

A true value means this PC can do the work. It doesn't mean the device you're talking to supports it.

Each new option is off by default. After you set one, read it back. It stays false if the session can't turn it on.

## Changes with the Windows update

When `SupportsExtendedTransactions` is true, some existing behavior changes, too:

- The default for `ResponseTimeoutMilliseconds` is 3,500 milliseconds instead of 2,000. A value you set yourself is kept.
- Property exchange replies report their status more exactly. See [`MidiPropertyExchangeResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertyExchangeResponse/).
- The session answers each subscription update from a device once. See [`MidiPropertySubscriptionUpdatedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertySubscriptionUpdatedEventArgs/).
- When an identifier is withdrawn, requests waiting on it finish with `Status` set to `Canceled`, and `MuidInvalidated` is raised.
- With `RespondToDiscovery` on, the session's Reply to Discovery uses function block `0x7F`, because a session isn't a function block.
- The session ignores its own Discovery when it comes back to it. It knows its own by comparing with the last 32 Discovery messages it sent.
- Messages addressed to an identifier other than the session's own are ignored, with no NAK.
- When two different Discovery Replies with the same identifier arrive during one `DiscoverAsync`, the session sends Invalidate MUID for that identifier, forgets that device, and raises `MuidInvalidated`. Later replies from that identifier during the same Discovery are ignored.
- The session runs one profile request at a time with each device. That includes `GetProfilesAsync`, `GetAllProfilesAsync`, `GetProfileDetailsAsync`, `SetProfileOnAsync` and `SetProfileOffAsync`. A second request to the same device waits for the first to finish.
- Before `GetAllProfilesAsync`, and before `GetProfileDetailsAsync`, `SetProfileOnAsync` and `SetProfileOffAsync` for a group other than the session's own, the session reads the endpoint's function blocks again. That way it accepts replies from the device's other groups, even when the device declared its function blocks after Discovery. `SendProfileSpecificData` doesn't do this.
- Subscription messages from a device that aren't addressed to this session, such as broadcasts, aren't treated as updates. They come through `MessageReceived`.
- A subscription update that's too large gets status 413, and one that ends without all its pieces gets status 342.
- The session collects up to 32 subscription updates at once. When that many are already arriving, a new update gets status 343, which tells the device to try again later, and the rest of that update is ignored.
- An update whose next piece doesn't arrive within `ResponseTimeoutMilliseconds` is dropped, so a device that stops partway through doesn't use up one of those 32 places.
- With `HandleUnclaimedSubscriptionsManually` on, a subscription message nothing answered doesn't get a NAK from `NakUnansweredInquiries`, because your app may still answer it.

## Properties

| Property | Description |
| -------- | ----------- |
| `SourceMuid` | This session's own identifier, picked when the session was created |
| `Group` | Which group capability inquiry messages are sent on. Group 1 unless you change it |
| `ResponseTimeoutMilliseconds` | How long to wait for an answer before giving up. The default is 3,500 milliseconds with the Windows update that adds version 2 of `MidiCapabilityInquiryApiContract`, and 2,000 milliseconds without it. That's long enough for a busy device, and short enough that a device that won't answer doesn't hold up your user interface. A value you set is kept |
| `Identity` | What this session says about itself when it announces itself with Discovery |
| `SupportedCategories` | Which capability inquiry categories this session says it supports, also sent with Discovery. The default is property exchange and profile configuration, which is right for an application that only asks questions. If your application answers questions too, list only what it really answers |
| `ReceivableMaximumSystemExclusiveSize` | The largest System Exclusive message, in bytes, this session says it can receive, also sent with Discovery. The default is `MidiCapabilityInquiryMessageBuilder.MinimumReceivableSystemExclusiveSize` (512), the smallest the specification allows. A smaller value is raised to that minimum |
| `IsOpen` | True while this inquiry session is open. This doesn't tell you whether the underlying endpoint connection is open |
| `SupportsExtendedTransactions` | True when this PC has the Windows update that makes the version 2 members work. See [Using the version 2 members](#using-the-version-2-members). Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `RespondToDiscovery` | Set to true to have the session answer Discovery from other devices, using its `Identity`, `SupportedCategories`, and `ReceivableMaximumSystemExclusiveSize`. Off by default, because opening a session isn't the same as becoming a device. Only turn it on if your app really answers the categories it lists. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `NakUnansweredInquiries` | Set to true to have the session answer, with a NAK, any inquiry sent to it that nothing else answers. `UnansweredInquiryReceived` is raised first, so you can answer it yourself. Off by default. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `HandleUnclaimedSubscriptionsManually` | Set to true when your app answers subscription messages for subscriptions it started itself, by building the messages. Those messages then arrive through `MessageReceived`, and the session doesn't answer them. Your app sends one reply, or none. Subscriptions started with `SubscribeAsync` are still answered by the session. Off by default. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `AutoRefreshSubscriptions` | Set to true to have the session get the new data for you when a device says a subscribed resource changed without sending the data. `PropertySubscriptionUpdated` is then raised once, with the new data. Off by default. Added in version 2 of `MidiCapabilityInquiryApiContract` |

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
| `GetResourceListAsync(destinationMuid)` | Returns a [`MidiResourceList`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiResourceList/), or null if the request fails or the reply can't be read. Any successful reply that holds a list is read, including one with status 201 |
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
| `GetAllProfilesAsync(destinationMuid)` | Asks the whole function block about its profiles and collects every reply. Returns a [`MidiAllProfilesResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiAllProfilesResponse/). Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `GetProfileDetailsAsync(destinationMuid, address, profileId, inquiryTarget)` | Asks for one piece of information about a profile at a [`MidiProfileAddress`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileAddress/). Returns a [`MidiProfileDetailsResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileDetailsResponse/). Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `GetEndpointProductInstanceIdAsync(destinationMuid)` | Asks for the device's product instance ID. Returns a [`MidiEndpointProductInstanceIdResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiEndpointProductInstanceIdResponse/). Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `SetProfileOnAsync(destinationMuid, address, profileId, channelCount)` | Asks a device to turn on a profile, and waits for it to report the profile's state. Returns a [`MidiProfileChangeResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileChangeResponse/). Check `RequestedStateReached`, because a device can answer by saying the profile is still off. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `SetProfileOffAsync(destinationMuid, address, profileId)` | Asks a device to turn off a profile, and waits for it to report the profile's state. Returns a [`MidiProfileChangeResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileChangeResponse/). Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `SendProfileSpecificData(destinationMuid, address, profileId, data)` | Sends data that a profile specification defines. Returns true if the send succeeded. It doesn't wait for a reply, because the profile defines whether there is one. Keep within the size the device can receive. If the device hasn't said how much it can receive, the limit is 512 bytes. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `GetProcessInquiryCapabilitiesAsync(destinationMuid)` | Asks which Process Inquiry features the device supports. Returns a [`MidiProcessInquiryCapabilitiesResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProcessInquiryCapabilitiesResponse/). Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `GetMidiMessageReportAsync(destinationMuid, deviceId, dataControl, systemMessages, channelControllerMessages, noteDataMessages)` | Asks the device for the messages that describe its current state, and waits for the whole report. `deviceId` is `0x00` to `0x0F` for a channel on the session's group, `0x7E` for the session's group, or `0x7F` for the whole function block. System messages can be asked for only with `0x7F`. Only one report can be collected on a connection at a time, across every session in your app. A second request on the same connection while the first is still running returns `Failed` without sending anything. Returns a [`MidiMessageReportResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportResponse/). Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `Close()` | (From `IClosable`) Marks subscriptions inactive and asks the devices to end them without waiting for replies. Withdraws the identifier, stops listening, and ends any requests that are still waiting |

## Events

| Event | Description |
| ----- | ----------- |
| `ProfileStateChanged(source, args)` | Raised when a device reports that a profile was added, removed, turned on, or turned off. `MessageReceived` follows with the same `MidiCapabilityInquiryMessageReceivedEventArgs`. A report that answers your `SetProfileOnAsync` or `SetProfileOffAsync` is raised here too |
| `ResponderFound(source, responder)` | Raised when Discovery or a Discovery Reply adds a new `MidiCapabilityInquiryResponder`. Another announcement with the same identifier updates the list without raising this event again |
| `PropertySubscriptionUpdated(source, args)` | Raised with `MidiPropertySubscriptionUpdatedEventArgs` when a device updates or ends a subscription, or withdraws its identifier while you have a subscription |
| `MessageReceived(source, args)` | Raised with `MidiCapabilityInquiryMessageReceivedEventArgs` for messages such as a device's own Discovery. Replies matched to waiting requests and subscription updates don't come through this event. With `HandleUnclaimedSubscriptionsManually` on, subscription messages for subscriptions the session didn't start do come through it. With `NakUnansweredInquiries` on, an inquiry nothing answered is raised here after `UnansweredInquiryReceived`, so you can watch it. Don't send a second reply from here |
| `UnansweredInquiryReceived(source, args)` | Raised with [`MidiUnansweredInquiryReceivedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiUnansweredInquiryReceivedEventArgs/) when `NakUnansweredInquiries` is on and an inquiry sent to this session has no other answer. Set `Handled` to true to answer it yourself. Otherwise the session sends a NAK. Added in version 2 of `MidiCapabilityInquiryApiContract` |
| `MuidInvalidated(source, args)` | Raised once with [`MidiMuidInvalidatedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMuidInvalidatedEventArgs/) when a device's identifier, or this session's own, is withdrawn. Requests waiting on that identifier have already finished with `Status` set to `Canceled`. Added in version 2 of `MidiCapabilityInquiryApiContract` |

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
