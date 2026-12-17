---
layout: sdk_reference_page
title: MidiEndpointConnectionSettings
namespace: Windows.Devices.Midi2
type: runtimeclass
description: Settings used when creating a connection to a MIDI endpoint
---

Pass a `MidiEndpointConnectionSettings` to `MidiSession.CreateEndpointConnection` to choose how the connection behaves. Both properties are read-only. If you omit the settings, both are false.

## Constructors

| Constructor | Description |
| ----------- | ----------- |
| `MidiEndpointConnectionSettings()` | Sets both properties to false |
| `MidiEndpointConnectionSettings(waitForEndpointReceiptOnSend)` | Sets `WaitForEndpointReceiptOnSend` to the value you choose and leaves `AutoReconnect` false |
| `MidiEndpointConnectionSettings(waitForEndpointReceiptOnSend, autoReconnect)` | Creates settings with both values you choose |

## Properties

| Property | Description |
| -------- | ----------- |
| `WaitForEndpointReceiptOnSend` | When true, a send waits for the service to read the data. This can slow down the call. It doesn't confirm that a device received or played the message |
| `AutoReconnect` | When true, the session watches for the endpoint to go away and tries to reopen the connection if the same endpoint id returns. This also enables the `EndpointDeviceDisconnected` and `EndpointDeviceReconnected` events |
