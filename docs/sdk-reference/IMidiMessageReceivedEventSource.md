---
layout: sdk_reference_page
title: IMidiMessageReceivedEventSource
namespace: Windows.Devices.Midi2
type: interface
description: Common interface for receiving MIDI packets from an endpoint connection or listener
---

`MidiEndpointConnection` and the channel, group, and message type listeners in [`ClientPlugins`]({{ site.baseurl }}/sdk-reference/ClientPlugins/) share this interface. You can use the same event handler with any of them. The `MessageReceived` events in `CapabilityInquiry` use different event args.

## Events

The source waits for your `MessageReceived` handler to finish before it moves on, so keep your handler fast.

Applications are usually much faster than devices. But if your handler can't keep up, the incoming message queue can fill up and cause errors. MIDI 2.0 has no speed limit for devices, and USB 3 and network devices, among others, can send a lot of messages in a very short time.

If you need to do slow work with incoming messages, copy them to your own queue and process them on another thread.

| Event | Description |
| -------- | ----------- |
| `MessageReceived(source, args)` | Raised for each message the source passes on. `source` is the connection or listener that raised the event. `args` is a `MidiMessageReceivedEventArgs` |

## Methods

| Method | Description |
| -------- | ----------- |
| `GetEndpointConnectionSource()` | Returns the connection as an [`IMidiEndpointConnectionSource`]({{ site.baseurl }}/sdk-reference/IMidiEndpointConnectionSource/). A listener returns null until a connection initializes it |

