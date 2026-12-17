---
layout: sdk_reference_page
title: MidiPropertySubscription
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: A standing request to be told when a resource on a device changes
---

With a subscription, the device tells you when a resource changes. It can send the new value, send only the changes, or tell you to ask for the value again. Check `Command` on the [`MidiPropertySubscriptionUpdatedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertySubscriptionUpdatedEventArgs/).

Not every resource can be subscribed to, and the device decides which ones can. Read its [`MidiResourceList`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiResourceList) first, and check `CanSubscribe` on the entry you care about. If you ask for one the device doesn't offer, the device says no instead of ignoring you, so it's safe to try. But reading the list first saves a round trip.

`ChannelList` is the resource most worth subscribing to. It says what's selected on each channel right now, which is exactly what changes while someone is playing.

A subscription belongs to the session that created it. Closing the session marks its subscriptions inactive and asks each device to end them without waiting for a reply.

## Properties

| Property | Description |
| -------- | ----------- |
| `Status` | How the request to subscribe ended. `Success` means the device agreed |
| `ResourceStatus` | The status the device put in its reply header. 200 means it agreed. 405 is the usual refusal, and means the device doesn't allow subscriptions to that resource |
| `ResponderMuid` | The device that holds the subscription |
| `Resource` | What was subscribed to |
| `ResourceId` | Which copy of the resource, or empty for a resource the device publishes only once |
| `SubscribeId` | The identifier the device gave the subscription. Every update the device sends includes it, and that's how an update is matched to its subscription |
| `IsActive` | True when the device accepted the request, supplied a subscription id, and the subscription is still active. False if the request failed or the subscription ended. Ask for a new subscription to start again |

## Examples

### Subscribe to a device's channel list

```cpp
auto const resources = session.GetResourceListAsync(muid).get();
auto const entry = resources.GetEntry(L"ChannelList");

if (entry != nullptr && entry.CanSubscribe())
{
    session.PropertySubscriptionUpdated([](auto&&, auto const& args)
        {
            // args.Update().BodyAsJson() is the new channel list
        });

    auto const subscription = session.SubscribeAsync(muid, L"ChannelList", L"").get();

    if (!subscription.IsActive())
    {
        // the device refused. ResourceStatus says why
    }
}
```
