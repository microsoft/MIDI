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
| `IsActive` | True while the session is tracking a subscription the device accepted. False if the request failed, the SDK couldn't save the subscription, or the subscription ended |

## Examples

### Subscribe to a device's channel list

Run this example on a background thread. In C++/WinRT, `.get()` blocks until the request finishes. Check for null before you wait and again before you use the result.

This example uses a session with just one subscription. Keep two members in your class: a `MidiPropertySubscription` named `m_subscription` and a `MidiCapabilityInquirySession::PropertySubscriptionUpdated_revoker` named `m_updates`. The revoker removes the event handler if you leave the function without saving it.

```cpp
auto const read = session.GetResourceListAsync(muid);
auto const resources = read == nullptr ? nullptr : read.get();
if (resources == nullptr)
{
    return;
}

auto const entry = resources.GetEntry(L"ChannelList");
if (entry == nullptr || !entry.CanSubscribe())
{
    return;
}

auto updates = session.PropertySubscriptionUpdated(winrt::auto_revoke,
    [](auto&&, auto const& args)
    {
        auto const update = args.Update();
        if (update != nullptr && args.Command() == L"full")
        {
            // Read the new channel list from update.BodyAsJson().
        }
    });

auto const request = session.SubscribeAsync(muid, L"ChannelList", L"");
auto const subscription = request == nullptr ? nullptr : request.get();
if (subscription == nullptr || !subscription.IsActive())
{
    return;
}

m_subscription = subscription;
m_updates = std::move(updates);
```

If the request fails, check `Status` on the subscription if you got one. `NegativeAcknowledgment` means the device said no. `Failed` can mean the device agreed but didn't give the subscription an ID, or the SDK couldn't save the subscription. A `ResourceStatus` of 200 alone doesn't tell you you're subscribed.

Only a reply with status 200 starts a subscription. A device that answers 201 gives you `Status` of `Success` and `ResourceStatus` of 201, but `IsActive` stays false.

On a PC with the Windows update that adds version 2 of `MidiCapabilityInquiryApiContract`, the session also checks the ID the device gives the subscription. The ID has to be 1 to 64 printable ASCII characters with no spaces, and it can't be the same as an ID that device already uses for another of your subscriptions. If it fails either check, `Status` is `InvalidResponse` and `IsActive` is false. In every one of these failure cases, the session doesn't send the device an `end` message, so the device may still think the subscription exists.

When you're done, call `m_updates.revoke()` to stop listening and `session.UnsubscribeAsync(m_subscription)` to ask the device to stop sending updates. Removing the handler alone doesn't end the subscription.
