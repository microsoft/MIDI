---
layout: sdk_reference_page
title: MidiProfileChangeRequestedEventArgs
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: Lets your app accept or refuse a request to turn a profile on or off
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

[`MidiCapabilityInquiryDeviceResponder`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryDeviceResponder/) raises `ProfileChangeRequested` with these arguments when another device asks to turn on or turn off a profile you registered with `AddProfile`.

The responder checks the request before it raises the event. A request for an address the device doesn't use gets NAK 03, and a profile it doesn't have at that address gets NAK 04. If the profile is already in the state that was asked for, the responder sends the state report and doesn't raise the event.

`Accept` starts true. If you don't handle the event, or your handler returns without changing it, the responder makes the change. Set `Accept` to false to refuse. Once it's false, it stays false for this request, even if another handler sets it back to true. A handler that throws an exception counts as a refusal.

Either way, the responder then tells everyone the profile's real state. If you refused to turn it on, it sends a Profile Disabled report. If you refused to turn it off, it sends a Profile Enabled report.

Your app can change the profile itself while a request waits for your decision, for example with `SetProfileEnabled` or `RemoveProfile`. If it does, your app's change wins and the request isn't applied, even if you accepted it. The responder still sends a report for the request, so the other device can see the same state reported twice.

The responder only sends reports while it's enabled. A report it would have sent while disabled isn't saved for later. Another device sees the current state the next time it sends a Profile Inquiry.

If you need more time to decide, take a deferral. See [How MIDI-CI events wait for your app's decision]({{ site.baseurl }}/kb/midi-ci-app-decisions/). You have about 2 seconds in all. If you don't finish in time, the responder reports the profile's state as it is and doesn't change it.

## Properties

| Property | Description |
| -------- | ----------- |
| `Request` | What was asked for, as a [`MidiProfileChangeRequest`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileChangeRequest/). You can keep it after the event returns |
| `Accept` | Starts true. Set it to false to refuse the change. Once false, it stays false |

## Methods

| Method | Description |
| ------ | ----------- |
| `GetDeferral()` | Keeps the decision open after your handler returns. Call it before your handler's first `await`. Call `Complete()` on it exactly once when you're done. Returns null if it's too late, or if a deferral can't be created |

## Examples

### Decide whether to turn a profile on, without blocking

`CanEnableAsync` and `ReportFailure` are your own code.

```csharp
async void OnProfileChangeRequested(MidiCapabilityInquiryDeviceResponder sender,
                                    MidiProfileChangeRequestedEventArgs args)
{
    MidiProfileChangeRequest request = args.Request;
    if (!request.TurnOnRequested) return;

    var pending = args.GetDeferral();
    if (pending is null)
    {
        args.Accept = false;
        return;
    }

    try
    {
        if (!await CanEnableAsync(request))
            args.Accept = false;
    }
    catch (Exception error)
    {
        args.Accept = false;
        ReportFailure(error);
    }
    finally
    {
        pending.Complete();
    }
}
```

The same handler in C++/WinRT:

```cpp
winrt::fire_and_forget OnProfileChangeRequested(
    MidiCapabilityInquiryDeviceResponder const&,
    MidiProfileChangeRequestedEventArgs args)
{
    auto const request = args.Request();
    if (request == nullptr || !request.TurnOnRequested())
    {
        co_return;
    }

    auto const pending = args.GetDeferral();
    if (pending == nullptr)
    {
        args.Accept(false);
        co_return;
    }

    try
    {
        if (!co_await CanEnableAsync(request))
        {
            args.Accept(false);
        }
    }
    catch (...)
    {
        args.Accept(false);
    }

    pending.Complete();
}
```
