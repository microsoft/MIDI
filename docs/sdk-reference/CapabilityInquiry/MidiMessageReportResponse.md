---
layout: sdk_reference_page
title: MidiMessageReportResponse
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: The messages a device sent to describe its current state
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

`GetMidiMessageReportAsync` on [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession/) returns this. It asks a device for the ordinary MIDI messages, such as Control Change and Program Change, that describe its current state.

The device answers with a Begin message, the state messages, and an End message. The session collects the state messages between Begin and End, in the order they arrived. `Messages` holds only those. It doesn't include Begin or End.

The three message masks come from the device's Begin message, not from your request. They show what the device is actually reporting, which can be less than you asked for. They're never more. A Begin message that claims more than you asked for makes the result `InvalidResponse`.

With `MidiMessageReportDataControl.NoData`, the session collects no messages at all, even if the device sends some. Use it to find out what a device can report. The masks tell you.

The session waits `ResponseTimeoutMilliseconds` for the Begin message. After that, each report message that arrives starts the wait again, so a long report doesn't time out while it's still coming in. A report can hold up to 65,536 messages. A bigger one is thrown away, and `WasLimitExceeded` is true.

Only one report can be collected on a connection at a time, across every session in your app. That's because the report's messages don't say who they're for, so two reports at once would get mixed up. If another report is already being collected on the same connection, the request returns `Failed` and nothing is sent. Wait for the first one to finish, then ask again.

A request that isn't valid also returns `Failed` without sending anything. That includes a Device ID that isn't a channel, `0x7E` or `0x7F`, a value outside a mask's flags, system messages asked for with a Device ID other than `0x7F`, a null or broadcast MUID, and a session that's closed.

Any NAK from that device that names a MIDI Message Report Inquiry ends the request. The session doesn't check the NAK's Device ID.

| Result | What it means |
| ------ | ------------- |
| `Success` | The device sent Begin and End. `Messages` can be empty, which is a real answer |
| `NegativeAcknowledgment` | The device sent a NAK, before or after Begin. See `Nak` |
| `NoResponse` | No answer |
| `InvalidResponse` | Begin arrived but End didn't, or the report wasn't valid. You don't get part of the list |
| `Failed` | Something went wrong on this PC, the request wasn't valid, or another report was already being collected on the same connection. If `WasLimitExceeded` is true, the report was bigger than this PC accepts. You can ask for one group, channel, or kind of message at a time instead |
| `Canceled` | The session closed, or the device's identifier was withdrawn |

`Messages` is empty unless `Status` is `Success`.

State messages don't say who sent them. If something else sends a Control Change on the same group and channel while the report is arriving, the session can't tell it apart from the report. For a reliable capture, use a connection that only this device uses. Don't let the report's messages pass through to a synth that's playing, because they'll change its sound.

## Properties

| Property | Description |
| -------- | ----------- |
| `Status` | How the request ended |
| `ResponderMuid` | The device you sent the request to. It's set even when nothing came back, so check `Status` first |
| `Nak` | The NAK the device sent. Null unless `Status` is `NegativeAcknowledgment` |
| `Group` | The group that carried the Begin message, which is the session's group. A new copy each time you read it. Each message in `Messages` keeps its own group. If the request was sent but didn't succeed, it's the group the request went out on. If the request failed before anything was sent, it's null |
| `DeviceId` | The address the report is for: a channel from `0x00` to `0x0F`, a group with `0x7E`, or the whole function block with `0x7F`. If the request was sent but didn't succeed, it's the Device ID you asked for. If the request failed before anything was sent, it's `0` |
| `SystemMessages` | The kinds of system message the device said it's reporting, as [`MidiMessageReportSystemMessages`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportSystemMessages/) flags |
| `ChannelControllerMessages` | The kinds of controller message the device said it's reporting, as [`MidiMessageReportChannelControllerMessages`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportChannelControllerMessages/) flags |
| `NoteDataMessages` | The kinds of note message the device said it's reporting, as [`MidiMessageReportNoteDataMessages`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportNoteDataMessages/) flags |
| `Messages` | The state messages, in the order they arrived. Empty unless `Status` is `Success` |
| `WasLimitExceeded` | True when the report was bigger than this PC accepts. `Status` is then `Failed` |

## Examples

### Ask for the current controller values on one channel

```csharp
var report = await session.GetMidiMessageReportAsync(
    device,
    0x00, // the first channel on the session's group
    MidiMessageReportDataControl.Full,
    MidiMessageReportSystemMessages.None,
    MidiMessageReportChannelControllerMessages.ControlChange | MidiMessageReportChannelControllerMessages.ProgramChange,
    MidiMessageReportNoteDataMessages.None);

if (report?.Status == MidiCapabilityInquiryStatus.Success)
{
    foreach (var message in report.Messages)
    {
        // Each message is an ordinary MIDI 1.0 or MIDI 2.0 channel voice message.
    }
}
```
