---
layout: sdk_reference_page
title: MidiUnansweredInquiryReceivedEventArgs
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: An inquiry nothing else answered, raised before the SDK sends a NAK for it
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

The MIDI-CI specification says a device should answer an inquiry sent to it, even if the answer is just "I don't support that". When you turn on `NakUnansweredInquiries` on a [`MidiCapabilityInquirySession`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquirySession/) or a [`MidiCapabilityInquiryDeviceResponder`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryDeviceResponder/), the SDK sends that answer for you. It sends a NAK with status `0x01`, which means the message isn't supported.

Before it sends the NAK, it raises `UnansweredInquiryReceived` with these arguments. That's your chance to answer it yourself. Set `Handled` to true, and the SDK doesn't send the NAK. Then send your own reply. If `Handled` is still false when every handler has returned, the SDK sends the NAK once.

Set `Handled` before your handler returns. There's no deferral for this event. If you'll send your reply later, claim the inquiry now and reply later. Once `Handled` is true, it stays true, even if another handler sets it to false.

The event is only for inquiries sent directly to this session or device. That includes messages of a type the MIDI-CI specification doesn't define. It isn't raised for broadcasts, replies, ACKs, NAKs, reports, notifications, Profile Specific Data, or Invalidate MUID, because those never get a NAK. On a session with `HandleUnclaimedSubscriptionsManually` on, it isn't raised for subscription messages either, because your app answers those.

`MessageReceived` still raises the same message afterward, so you can watch it. Don't send a second reply from there.

## Properties

| Property | Description |
| -------- | ----------- |
| `Message` | The inquiry, as a [`MidiCapabilityInquiryMessage`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryMessage/) |
| `Group` | The group it arrived on. Send your reply on this group |
| `Timestamp` | When it arrived |
| `Handled` | Starts false. Set it to true to stop the SDK's NAK and send your own reply. Once true, it stays true |
