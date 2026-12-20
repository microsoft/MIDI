---
layout: sdk_reference_page
title: MidiPropertySetRequestedEventArgs
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: Lets your app accept or refuse a request to change one of your resources
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

[`MidiCapabilityInquiryDeviceResponder`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryDeviceResponder/) raises `PropertySetRequested` with these arguments when another device sends a complete, valid Set Property Data request for a resource you allowed with `SetResourceCanSet`. It's raised once for the whole request, after every piece has arrived.

The responder checks the request before it raises the event. It refuses these on its own, so your handler never sees them:

| Problem | Status the responder sends |
| ------- | -------------------------- |
| The data is bigger than `ReceivablePropertySetMaximumSize` | 413 |
| A required header field is missing or wrong, or the resource name is empty | 400 |
| The resource or resource id doesn't exist | 404 |
| The resource can't be set, or it allows only full Sets and this one is partial | 405 |
| The media type isn't `application/json`, or the encoding isn't exactly `ASCII`. Upper and lower case don't matter in the media type, but they do in the encoding. The responder stores JSON text only | 415 |
| A partial Set points to a value that doesn't exist, or its changes conflict | 400 |
| The data ended without all its pieces | 342 |
| The responder is already collecting 16 Sets | 500 |

Some requests get no reply at all, and your handler doesn't see them either:

- The Set uses message format 00, or its format changes from one piece to the next.
- The other device sends a NAK for the Set while it's still arriving or while your app is deciding.
- No piece arrives for 5 seconds before the request is complete.

A Set with reserved bits in its message format gets NAK 02, like any other message.

## Answering

Call `TrySetResponse(status, statusMessage, applyToResource)` with your answer. It doesn't send anything yet. The responder sends one reply after every handler has returned and every deferral is complete.

- `status` is the property exchange status to send. Use 200 when the change is done, and 201 when you've accepted it but haven't applied it yet. To refuse, use 400 for bad data, 403 only when the initiator isn't allowed to change it (for example, protected data), 404 for an unknown resource, and 405 when the change isn't allowed right now, for example because of the device's current mode. You can also use 413, 415 or 500. Any other status isn't allowed, and turns the reply into 500.
- `statusMessage` is text that explains a refusal. It goes to the other device, not to your own user interface, so don't localize it. Pass an empty string with 200. Keep it short. The message is sent as an escaped JSON string, and it must fit in 512 bytes after escaping. A plain ASCII character takes 1 byte. A quote, a backslash, and the control characters with short escapes (`\b`, `\f`, `\n`, `\r` and `\t`) take 2 bytes. Any other character below a space (codes 0 to 31), and each UTF-16 unit outside ASCII, takes 6 bytes, so a character such as an emoji takes 12. The whole reply header, with `status` and the message, must also fit in one System Exclusive message of the size the other device says it can receive. When it hasn't said, that's 512 bytes. A message that's too long isn't cut short. `TrySetResponse` returns false, the whole answer is invalid, and the reply becomes 500. If a reply still doesn't fit when it's sent, the device answers 500.
- `applyToResource` says who changes the resource. Pass true with 200 to have the responder save the new value in a resource you published with `SetResource`, and tell subscribers. Pass false when your app has **already** made the change itself, or with any status other than 200. With false, telling subscribers is up to you.

`TrySetResponse` returns true when your answer is the one that will be sent, at that moment. A later refusal from another handler can still replace it. It returns false when your answer won't be sent, for example because another handler already refused, the request is closed, or your answer conflicts with another one.

If no handler answers, the responder saves the value and replies 200 for a resource published with `SetResource`. For any other resource, it replies 405. That includes a resource you made writable with `SetResourceCanSet` but haven't given any data yet. The responder still lists that resource in its ResourceList, so other devices can see it's writable.

The responder saves the value only after the decision is over. If things change while your app decides, it doesn't save the value:

- If `SetResourceCanSet` took away write permission for the resource, or allowed only full Sets when this one is partial, the reply is 405.
- If the resource's data changed or was removed, the value the other device sent is based on old data, so the reply is 500.

An answer that doesn't make sense becomes a 500 refusal. That includes `applyToResource` set to true with a status other than 200, or for a resource the responder doesn't hold. A handler that throws an exception also causes a 500, unless a refusal was already recorded. A handler whose app has closed or crashed is different. It's removed from the event, and it doesn't count as a refusal.

When more than one handler answers, the first refusal wins and keeps its message. Two 200 answers that disagree about `applyToResource` turn into 500, in either order, even if a 201 came between them. Otherwise 201 beats 200. See [How MIDI-CI events wait for your app's decision]({{ site.baseurl }}/kb/midi-ci-app-decisions/).

## Time limits

If you need more time, take a deferral. A Set has about 2 seconds for the decision. The responder can ask the other device to wait longer, 10 seconds at a time, up to 30 seconds in all. It does that only when the Set uses message format 02 (MIDI-CI version 1.2) or later. If that device sent a Discovery message, the Set's format also has to match the format of that Discovery. Otherwise the 2-second limit stays. If there's still no answer when time runs out, it replies 341 and doesn't change the resource. A refusal you already made is sent as it is.

## Properties

| Property | Description |
| -------- | ----------- |
| `Request` | The request, as a [`MidiPropertySetRequest`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertySetRequest/). You can keep it after the event returns |

## Methods

| Method | Description |
| ------ | ----------- |
| `TrySetResponse(status, statusMessage, applyToResource)` | Records your answer. Returns true when it's the answer that will be sent, at that moment. It doesn't send, save, or complete a deferral |
| `GetDeferral()` | Keeps the decision open after your handler returns. Call it before your handler's first `await`. Call `Complete()` on it exactly once when you're done. Returns null if it's too late, or if a deferral can't be created |

## Examples

### Check a change and let the responder save it

This resource was published with `SetResource`, so the responder can save it. `Validate` and `Remember` are your own code.

```csharp
void OnPropertySetRequested(MidiCapabilityInquiryDeviceResponder sender,
                            MidiPropertySetRequestedEventArgs args)
{
    MidiPropertySetRequest request = args.Request;
    bool valid = Validate(request);
    bool recorded = valid
        ? args.TrySetResponse(200, "", true)
        : args.TrySetResponse(400, "Value out of range", false);
    Remember(request, recorded); // Records a proposed decision, not proof of a write.
}
```

```cpp
void OnPropertySetRequested(
    MidiCapabilityInquiryDeviceResponder const&,
    MidiPropertySetRequestedEventArgs const& args)
{
    auto const request = args.Request();
    if (request == nullptr)
    {
        return;
    }

    bool const valid = Validate(request);
    bool const recorded = valid
        ? args.TrySetResponse(200, L"", true)
        : args.TrySetResponse(400, L"Value out of range", false);
    Remember(request, recorded); // Records a proposed decision, not proof of a write.
}
```

A `true` from `TrySetResponse` doesn't mean the value was saved. The value is saved only if the answer is still 200 when every handler is done.
