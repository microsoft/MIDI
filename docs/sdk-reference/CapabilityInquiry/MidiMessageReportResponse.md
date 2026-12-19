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

The three message masks come from the device's Begin message, not from your request. They show what the device is actually reporting, which can be less than you asked for. They're never more.

| Result | What it means |
| ------ | ------------- |
| `Success` | The device sent Begin and End. `Messages` can be empty, which is a real answer |
| `NegativeAcknowledgment` | The device sent a NAK, before or after Begin. See `Nak` |
| `NoResponse` | No answer |
| `InvalidResponse` | Begin arrived but End didn't, or the report wasn't valid. You don't get part of the list |
| `Failed` | Something went wrong on this PC. If `WasLimitExceeded` is true, the report was bigger than this PC accepts. You can ask for one group, channel, or kind of message at a time instead |
| `Canceled` | The session closed, or the device's identifier was withdrawn |

`Messages` is empty unless `Status` is `Success`.

State messages don't say who sent them. If something else sends a Control Change on the same group and channel while the report is arriving, the session can't tell it apart from the report. For a reliable capture, use a connection that only this device uses. Don't let the report's messages pass through to a synth that's playing, because they'll change its sound.

## Properties

| Property | Description |
| -------- | ----------- |
| `Status` | How the request ended |
| `ResponderMuid` | Which responder answered. Null when nothing came back |
| `Nak` | The NAK the device sent. Null unless `Status` is `NegativeAcknowledgment` |
| `Group` | The group that carried the Begin message. A new copy each time you read it. Each message in `Messages` keeps its own group |
| `DeviceId` | The address the report is for: a channel from `0x00` to `0x0F`, a group with `0x7E`, or the whole function block with `0x7F` |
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
