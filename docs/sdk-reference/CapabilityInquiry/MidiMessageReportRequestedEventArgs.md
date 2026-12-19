---
layout: sdk_reference_page
title: MidiMessageReportRequestedEventArgs
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: Asks your app for the current values to put in a MIDI Message Report
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

A MIDI Message Report lets another device ask "what are your current settings?" The answer is a list of ordinary MIDI messages, such as Control Change and Program Change, that would put a device in the same state as yours. MIDI-CI wraps them in a Begin message and an End message.

[`MidiCapabilityInquiryDeviceResponder`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryDeviceResponder/) raises `MidiMessageReportRequested` with these arguments when another device asks for a report your app registered with `SetMidiMessageReportSupport`. It's raised once for each request, before anything has been sent.

Your app supplies only the values. The responder sends the Begin message, your values, and the End message, all in order, to the right device. Don't build the Begin or End messages yourself, and don't send anything on the endpoint from this event.

## What the responder does before it asks you

- It checks the request. A request for a channel or group your app didn't list in `SetMidiMessageReportSupport` gets NAK 03, even when it asks for no data. A request that isn't valid gets NAK 41. That includes a reserved value and system messages asked for with a Device ID other than `0x7F`.
- It works out which groups and channels the request covers, and which kinds of message your app registered for each. Those are in `ReportGroups`. Only report what's there, even if the request asked for more.
- If the request asks for no data, or nothing it asks for is registered, the responder sends an empty report on its own. Your handler isn't called.
- If your handler is needed but none is subscribed, or 4 reports are already waiting or being sent, the request gets NAK 40.

## How a report can fail

The responder sends a NAK instead of the report when something goes wrong. The NAK tells the other device whether it's worth asking again.

| NAK | When |
| --- | ---- |
| NAK 20 | You called `Abort()`, or your list had more messages than `MaximumMessageCount`, or more data than the responder accepts. It tells the other device not to ask again |
| NAK 40 | Time ran out, a handler threw an exception, your list broke the rules, no handler called `TrySetMessages`, or the report couldn't be sent. It tells the other device it can try again |

A handler that throws an exception counts as a failure, even if it already called `TrySetMessages`. It stays subscribed. A handler whose app has closed or crashed is different. It's removed from the event, and it doesn't count as a failure by itself. If no other handler supplies the messages, the report still fails with NAK 40.

If you change or remove the support for a block with `SetMidiMessageReportSupport` while a report for it is in progress, that report stops. Nothing more is sent for it, not even a NAK. The same happens if the responder is turned off or its MUID changes.

## Supplying the values

Take one snapshot of your state, as close to the request as you can. Then pass every message to `TrySetMessages` in a single call. The responder accepts one list for each request. A second call returns false and doesn't change the first list.

- Only these message types are allowed: System (`MT 1`), MIDI 1.0 Channel Voice (`MT 2`), and MIDI 2.0 Channel Voice (`MT 4`). No System Exclusive, MIDI-CI, utility, or stream messages.
- Keep each group to one protocol. Don't mix MIDI 1.0 and MIDI 2.0 Channel Voice messages in one group.
- Use [`MidiClock.TimestampConstantSendImmediately`]({{ site.baseurl }}/sdk-reference/MidiClock/) for every timestamp. The report is sent as soon as it's ready.
- Put the messages in the order the MIDI-CI specification recommends: one group after another, from the lowest group number up; system state first; then each channel in order, with controller messages before note data.
- With `MidiMessageReportDataControl.Full`, send every value you report. With `NonDefaultValuesOnly`, send only the values that aren't at their defaults. If nothing differs from the defaults, pass an empty list. An empty list is refused for `Full`, and the report fails with NAK 40.
- Don't send more than `MaximumMessageCount` messages. Never cut a report short to make it fit. If you can't report a kind of message completely, don't register it.

Returning without calling `TrySetMessages` isn't the same as passing an empty list. The responder treats it as a failure.

If you can't know the state, call `Abort()` instead of making up values. The responder sends NAK 20.

If you need more time, take a deferral. You have about 2 seconds in all, counted from when the request arrived. If you don't finish in time, the report fails with NAK 40. See [How MIDI-CI events wait for your app's decision]({{ site.baseurl }}/kb/midi-ci-app-decisions/).

## Properties

| Property | Description |
| -------- | ----------- |
| `Request` | The inquiry, as a [`MidiCapabilityInquiryMessage`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryMessage/). `MessageReportDataControl` says whether to send everything or only values that aren't at their defaults |
| `InquiryGroup` | The group the inquiry arrived on |
| `FunctionBlockNumber` | The function block the request is for |
| `ReportGroups` | What to report, as a list of [`MidiMessageReportGroup`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportGroup/), from the lowest group number up. It lists only groups with something to report |
| `MaximumMessageCount` | The most messages the responder accepts for one report |

## Methods

| Method | Description |
| ------ | ----------- |
| `TrySetMessages(messages)` | Hands over every message for the report, in order. Returns true when the responder has made its own copy. That doesn't mean the report has been sent. Returns false for a second call, a late call, a list that breaks the rules, or one that's too long. A false on the first call fails the report |
| `Abort()` | Stops the report. The responder sends NAK 20 instead. It works even after `TrySetMessages` returned true, as long as sending hasn't started. Returns false when it's too late, or on a second call |
| `GetDeferral()` | Keeps the request open after your handler returns. Call it before your handler's first `await`. Call `Complete()` on it exactly once when you're done. Returns null if it's too late, or if a deferral can't be created |

## Examples

### Report a volume, a pan, and a program

This device has one channel on function block 0, group 1. It reports Control Change 7 (volume), Control Change 10 (pan), and Program Change, in MIDI 2.0. Call `RegisterReports` once, before you turn the responder on. `TryReadSnapshot` and `RecordSubmissionFailure` are your own code. The snapshot holds the current values and the defaults.

```csharp
bool RegisterReports(MidiCapabilityInquiryDeviceResponder responder)
{
    if (!responder.SupportsRequestHandling) return false;
    responder.MidiMessageReportRequested += OnMidiMessageReportRequested;
    var families = MidiMessageReportChannelControllerMessages.ControlChange
                 | MidiMessageReportChannelControllerMessages.ProgramChange;
    if (responder.SetMidiMessageReportSupport(
            0, new MidiGroup(0), 0x0001, MidiMessageReportSystemMessages.None,
            families, MidiMessageReportNoteDataMessages.None))
        return true;

    responder.MidiMessageReportRequested -= OnMidiMessageReportRequested;
    return false;
}

void OnMidiMessageReportRequested(MidiCapabilityInquiryDeviceResponder sender,
                                  MidiMessageReportRequestedEventArgs args)
{
    var groups = args.ReportGroups;
    if (groups.Count != 1 || groups[0].Group.Index != 0 ||
        groups[0].ChannelMask != 1 || !TryReadSnapshot(out var state))
    {
        if (!args.Abort()) RecordSubmissionFailure();
        return;
    }

    var selected = groups[0].ChannelControllerMessages;
    bool full = args.Request.MessageReportDataControl == MidiMessageReportDataControl.Full;
    var now = MidiClock.TimestampConstantSendImmediately;
    var messages = new List<IMidiUniversalPacket>(3);
    if ((selected & MidiMessageReportChannelControllerMessages.ControlChange) != 0)
    {
        if (full || state.Volume != state.DefaultVolume)
            messages.Add(new MidiMessage64(now, 0x40B00700u, state.Volume));
        if (full || state.Pan != state.DefaultPan)
            messages.Add(new MidiMessage64(now, 0x40B00A00u, state.Pan));
    }
    if ((selected & MidiMessageReportChannelControllerMessages.ProgramChange) != 0 &&
        (full || state.Program != state.DefaultProgram))
        messages.Add(new MidiMessage64(now, 0x40C00000u, (uint)state.Program << 24));

    if (!args.TrySetMessages(messages))
        RecordSubmissionFailure(); // Don't send a second reply.
}
```

`Volume` and `Pan` are 32-bit controller values. `Program` is the program number, starting at 0. The handler uses the kinds of message in `ReportGroups`, not the ones in the request. When you're done with the responder, call `SetMidiMessageReportSupport` with no channels and every mask set to `None` before you remove the handler.

A device with more channels goes through each group and channel in `ReportGroups`, then calls `TrySetMessages` once for the whole report.
