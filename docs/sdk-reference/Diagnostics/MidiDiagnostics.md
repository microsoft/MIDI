---
layout: sdk_reference_page
title: MidiDiagnostics
namespace: Windows.Devices.Midi2.Diagnostics
type: runtimeclass
description: Utility class for testing Windows MIDI Services
---

`MidiDiagnostics` has static functions for checking on the service. `PingService` opens its own session, so you don't need to create one.

## Static Properties

| Static Property | Description |
| --------------- | ----------- |
| `DiagnosticsLoopbackAEndpointDeviceId` | The endpoint device id of diagnostic loopback A, for development and support. Messages sent to A come in on B |
| `DiagnosticsLoopbackBEndpointDeviceId` | The endpoint device id of diagnostic loopback B, for development and support. Messages sent to B come in on A |

For more about these loopbacks, see [About the Diagnostics Endpoints Transport]({{ site.baseurl }}/kb/diagnostic-endpoints/).

## Static Methods

| Static Method | Description |
| --------------- | ----------- |
| `PingService(pingCount)` | Sends `pingCount` messages and waits for all the replies. The default timeout is 1,000 milliseconds plus 20 milliseconds per ping |
| `PingService(pingCount, timeoutMilliseconds)` | The same, but waits up to `timeoutMilliseconds` for the replies after sending the last ping |

Both calls wait before returning a [`MidiServicePingResponseSummary`]({{ site.baseurl }}/sdk-reference/Diagnostics/MidiServicePingResponseSummary/). A zero count or zero timeout gives a failed result, not an unlimited wait. If the API can't create a summary, it returns null.

A ping is sent the same way as any other UMP message. The message itself is one Microsoft defined, because when this was built, MIDI 2.0 had no standard ping message. It goes to the diagnostics endpoint in the service, which works like any other transport. So how fast the pings come back, and whether they succeed, is a good sign of whether the service, the message queues between processes, and the client API are working.

The diagnostic ping endpoint doesn't understand any other kind of message. Applications should only use it through the ping functions here.

A ping doesn't tell you whether a particular transport or device has a problem. For example, if a USB MIDI device has stopped working, the ping still works, because it isn't sent over USB.

Here's what ping responses look like in the MIDI Console:

![MIDI Console Ping]({{ site.baseurl }}/assets/images/console-midi-service-ping-verbose.png)
