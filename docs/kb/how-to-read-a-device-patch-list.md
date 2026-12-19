---
layout: kb
title: How to read a device's patch list
audience: developers
description: Using MIDI Capability Inquiry to show a person the names of the sounds on their instrument, instead of a list of numbers
categories:
  - Developer Guidance
---

A program change is a number. Nobody thinks in numbers. If your application shows `Program 42` where the instrument's own screen says `Warm Pad`, the person using it has to keep a chart, and every instrument needs a different chart.

MIDI Capability Inquiry is how the instrument tells you the names itself. It is part of MIDI 2.0, it works over any transport Windows MIDI Services supports, and Windows ships a General MIDI synthesizer that answers it, so you can build against something real before you have hardware on the desk.

This article covers reading a device's lists. The [`Windows.Devices.Midi2.CapabilityInquiry`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/) reference has the full surface.

## What a device publishes

A device that implements Property Exchange publishes named **resources**, each of which is a piece of JSON. The ones worth knowing about are:

| Resource | What it holds |
| -------- | ------------- |
| `ResourceList` | Which other resources this device has, and what may be done with each |
| `DeviceInfo` | Manufacturer, family, model and version, as names rather than as numbers |
| `ChannelList` | What each channel is set to, and which program list that channel selects from |
| `ProgramList` | The programs themselves: a title, the bank and program change numbers that select it, and usually some tags |

A device may publish more than one program list, and point different channels at different ones. A workstation typically has a factory list, a user list and one per expansion, so you cannot assume there is only one.

## Asking

Create a session over an open connection. The session picks an identifier, numbers its requests, and puts replies back together. These C++/WinRT examples use `.get()` to wait, so run them on a background thread.

Check each operation before you wait for it. A null operation means the SDK couldn't start the request. Check the result too. A request can finish without giving you a usable reply.

```cpp
auto session = MidiSession::Create(L"Patch Browser");
if (session == nullptr)
{
    return;
}

auto connection = session.CreateEndpointConnection(endpointId);
if (connection == nullptr || !connection.Open())
{
    return;
}

auto capabilityInquiry = MidiCapabilityInquirySession::Create(connection);
if (capabilityInquiry == nullptr)
{
    return;
}

auto const discovery = capabilityInquiry.DiscoverAsync();
auto const responders = discovery == nullptr ? nullptr : discovery.get();
if (responders == nullptr || responders.Size() == 0)
{
    // Use your usual way to select a sound.
    return;
}
```

`DiscoverAsync` normally waits for the full timeout. One endpoint can have several responders, and the first reply doesn't tell you how many more to expect.

An empty list doesn't prove that the device lacks MIDI-CI. It may be busy, or the SDK may not have been able to copy the list.

## Reading the lists

This example uses the first responder. If you have several, let the user choose. Check what the responder said it can do before asking it anything:

```cpp
auto const responder = responders.GetAt(0);
if (!responder.SupportsPropertyExchange())
{
    return;
}
```

Then ask. Each of these is the general request with the header already written and the reply already parsed:

```cpp
auto const infoRequest = capabilityInquiry.GetDeviceInfoAsync(responder.Muid());
auto const deviceInfo = infoRequest == nullptr ? nullptr : infoRequest.get();

auto const channelRequest = capabilityInquiry.GetChannelListAsync(responder.Muid());
auto const channels = channelRequest == nullptr ? nullptr : channelRequest.get();
```

If you got a channel list, follow its links to the programs. `GetProgramListLinks` returns each distinct link once, so you don't ask for the same list once per channel.

```cpp
if (channels != nullptr)
{
    for (auto const& link : channels.GetProgramListLinks())
    {
        auto const request = capabilityInquiry.GetProgramListAsync(responder.Muid(), link.ResourceId());
        auto const programs = request == nullptr ? nullptr : request.get();
        if (programs == nullptr)
        {
            continue;
        }

        for (auto const& program : programs.Entries())
        {
            // Show program.Title().
            // Send program.BankMsb(), BankLsb() and ProgramChange().
        }
    }
}
```

If you only want the programs one channel can select, use `channels.GetEntryForChannel(...)` and read the links off that entry instead. Note that the channel numbers in a `ChannelList` are **one based and run from 1 to 256**, because the specification counts across all sixteen groups rather than restarting at each one.

A device with a single program list may not publish a channel list at all. That is not an error; ask for `ProgramList` with an empty resource id.

## Sending what you found

The three values in a program list entry go on the wire exactly as they appear. They are zero based, and they are Bank Select MSB, Bank Select LSB and Program Change in that order. Do not add one to them for display and then forget to take it off again before transmitting.

## Paging, and why you get it for free

A workstation's program list can run to several thousand entries, far more than fits in one System Exclusive message. The device splits it and expects the initiator to ask for the rest.

`GetProgramListAsync` asks for the pages for you. If a later page doesn't arrive, you can get a partial list. Check `HasMoreEntries` before treating it as complete. To show the first page while the rest arrives, use `GetProgramListPageAsync` and follow `HasMoreEntries` and `NextOffset`.

## When a device says no

The list methods can return null for several reasons. For details, use `GetPropertyDataAsync` and check the [`MidiPropertyExchangeResponse`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertyExchangeResponse/) if you got one. A `Status` of `Failed` means the SDK couldn't complete the request. It doesn't mean the device said no.

A **negative acknowledgment** means the transaction failed. `Status` is `NegativeAcknowledgment` and `NakStatusMessage` holds the device's own explanation. The specification asks that you show that text to the person using your application, so show it.

A **reply header status other than 200** means the device answered but would not give you that resource. `ResourceStatus` holds the number; 404 means it does not have it.

**No answer at all** is `NoResponse`. A device is allowed to ignore a request it does not implement, so this is common and is not a fault in the cable or in the service.

## Keeping up with changes

A device can change its mind while you are connected. Profile reports are broadcast, so they arrive whether or not you asked for anything:

```cpp
capabilityInquiry.ProfileStateChanged([](auto&&, auto const& args)
    {
        // args.Message().ProfileId() and ProfileChannelCount()
    });
```

Anything else that arrives unasked, including messages this API has no type for, is raised on `MessageReceived` with its payload intact.

## Things worth knowing

The identifier a device answers to is drawn fresh every time it powers up, and the specification requires that it not be derived from anything stable. **Do not store one and expect to recognize the device by it later.** Use the endpoint device id for that.

A session does not own the connection and does not close it. Several sessions can share one connection, each with its own identifier, which is how you talk to more than one function block on the same endpoint. Closing a session withdraws its identifier, which tells the device to stop tracking it.

Capability Inquiry travels as System Exclusive inside UMP. There is no bytestream path, so an application on WinMM cannot do any of this.

## Related

* [`Windows.Devices.Midi2.CapabilityInquiry` reference]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/)
* [Browsing a device: C++ sample](https://github.com/microsoft/MIDI/tree/main/samples/cpp-winrt/capability-inquiry-browse)
* [Browsing a device: C# sample](https://github.com/microsoft/MIDI/tree/main/samples/csharp-net/capability-inquiry-browse)
* [Reading channel and program lists: C++ sample](https://github.com/microsoft/MIDI/tree/main/samples/cpp-winrt/capability-inquiry-program-list)
* [Reading channel and program lists: C# sample](https://github.com/microsoft/MIDI/tree/main/samples/csharp-net/capability-inquiry-program-list)
* [Answering Capability Inquiry from your own application]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiCapabilityInquiryDeviceResponder)
