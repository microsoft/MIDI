---
layout: kb
title: How MIDI-CI events wait for your app's decision
audience: developers
description: How deferrals work on the MIDI-CI responder events, what happens when more than one handler answers, and how long your app has
categories:
  - Developer Guidance
---

When another device asks yours to do something, the MIDI-CI responder in Windows MIDI Services raises an event and waits for your app to decide. It sends exactly one answer when your app is done. This article explains how to take more time, what happens when more than one handler answers, and what happens when time runs out.

It applies to these events, added in version 2 of `MidiCapabilityInquiryApiContract`:

| Event | Arguments | What your app decides |
| ----- | --------- | --------------------- |
| `ProfileChangeRequested` | [`MidiProfileChangeRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileChangeRequestedEventArgs/) | Whether to turn a profile on or off |
| `PropertySetRequested` | [`MidiPropertySetRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertySetRequestedEventArgs/) | Whether to accept a change to a resource |
| `MidiMessageReportRequested` | [`MidiMessageReportRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportRequestedEventArgs/) | Which values to report |
| `UnansweredInquiryReceived` | [`MidiUnansweredInquiryReceivedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiUnansweredInquiryReceivedEventArgs/) | Whether to answer an inquiry yourself |

## Before you start

These events need the Windows update that adds the new MIDI-CI behavior. First check that the contract is there with `ApiInformation.IsApiContractPresent("Windows.Devices.Midi2.CapabilityInquiry.MidiCapabilityInquiryApiContract", 2)`. Then check `SupportsRequestHandling` on the responder. If it's false, the events never fire. `UnansweredInquiryReceived` is on [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession/) too. There, check `SupportsExtendedTransactions` instead.

## Nothing is sent until every handler is done

Your handler doesn't send the answer. It records a decision. The responder sends one answer after every handler has returned and every deferral is complete, or when time runs out.

That means a handler can't see whether its answer "worked" by watching the endpoint. It also means you shouldn't send your own reply from these handlers, except for `UnansweredInquiryReceived`, where that's the point.

## Taking more time with a deferral

If your handler needs to wait for something, such as a file, a dialog, or another thread, take a deferral:

1. Call `GetDeferral()` before your handler's first `await`. After that, it's too late.
2. Check the result for null. You get null when it's too late, or when a deferral can't be created. Decide right away in that case.
3. Call `Complete()` on the deferral exactly once, in a `finally` block, so it runs even if something throws.

```csharp
var pending = args.GetDeferral();
if (pending is null)
{
    args.Accept = false;
    return;
}

try
{
    // await your work, then record the decision
}
finally
{
    pending.Complete();
}
```

`UnansweredInquiryReceived` has no deferral. Decide before your handler returns.

Keeping the request object after the event doesn't keep the decision open. Only a deferral does that.

## When more than one handler answers

It's best to have one part of your app make each decision. If more than one handler answers, the responder combines the answers so that a "no" can't turn back into a "yes".

| Decision | How answers combine |
| -------- | ------------------- |
| `Accept` | Starts true. Once any handler sets it to false, it stays false, even if a later handler sets it back to true |
| `Handled` | Starts false. Once any handler sets it to true, it stays true |
| `TrySetResponse` | The first refusal wins, with its own message. Two 200 answers that disagree about who saves the value turn into a 500, in either order. Otherwise 201 beats 200 |
| `TrySetMessages` | The first list wins. A second call returns false. The responder never joins two lists together |
| `Abort` | Wins over `TrySetMessages`, as long as the report hasn't started sending |

"First" means first to be recorded, not first to finish its deferral.

`TrySetResponse` and `TrySetMessages` return true when your answer is the one in place at that moment. A later refusal or `Abort` from another handler can still replace it. A true doesn't mean anything has been sent or saved.

## When time runs out

The responder can't wait forever, because the other device is waiting too.

| Event | Time your app has | What the responder sends when time runs out |
| ----- | ----------------- | ------------------------------------------- |
| `ProfileChangeRequested` | About 2 seconds | A report of the profile's state as it is. Nothing changes |
| `MidiMessageReportRequested` | About 2 seconds | A NAK. No report is sent |
| `PropertySetRequested`, when both devices use MIDI-CI version 1.2 or later | Up to 30 seconds. The responder asks the other device to wait, 10 seconds at a time | Status 341. The resource doesn't change |
| `PropertySetRequested`, otherwise | About 2 seconds | Status 341. The resource doesn't change |

If a handler already refused a property change, the responder sends that refusal when time runs out, not 341.

The clock starts when the request arrives, not when your handler starts running. Don't do slow work on the thread that raised the event. Hand it to another thread and take a deferral.

## Related

- [`MidiCapabilityInquiryDeviceResponder`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryDeviceResponder/)
- [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession/)
- [MIDI API contracts]({{ site.baseurl }}/sdk-reference/MidiApiContracts/)
