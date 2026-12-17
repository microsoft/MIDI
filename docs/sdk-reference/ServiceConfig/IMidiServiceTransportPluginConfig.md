---
layout: sdk_reference_page
title: IMidiServiceTransportPluginConfig
namespace: Windows.Devices.Midi2.ServiceConfig
type: interface
description: Information for a transport plugin in the MIDI Service
---

Transport configuration classes use this interface to tell the service which transport to update and what to change. Use the transport's manager when it has a method for the change you need.

[`MidiServiceTransportPluginConfigManager`]({{ site.baseurl }}/sdk-reference/ServiceConfig/MidiServiceTransportPluginConfigManager/) has separate methods for sending an update to the running service (`SendUpdate`) and saving it for the next start (`SaveUpdate`). Not everything that implements this interface can be saved. Use `SendCommand` for commands. Create virtual devices each time your app runs instead of saving them.

> **Important:** The JSON that goes to and from the service is an implementation detail, not a contract, and it can change. Don't build or edit this JSON by hand, and don't parse what comes back, unless you're writing a transport yourself.

## Properties

| Property | Description |
| --- | --- |
| `TransportId` | The GUID of the transport this configuration is for. The service uses it to pass the configuration to the right transport |
| `ConfigJson` | The `Windows.Data.Json.JsonObject` to send to the service |
