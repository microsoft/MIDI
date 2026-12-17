---
layout: sdk_reference_page
title: IMidiEndpointConnectionSource
namespace: Windows.Devices.Midi2
type: interface
description: The parts of an endpoint connection that a message processing plugin can use
---

This interface gives a message processing plugin the parts of its connection that it needs. The WinRT API uses it so that the connection class and the plugin interface don't have to refer to each other directly, which would be a circular reference. Only `MidiEndpointConnection` implements it.

## Properties

| Property | Description |
| -------- | ----------- |
| `ConnectionId` | A GUID that identifies this connection |
| `ConnectedEndpointDeviceId` | The id of the endpoint this connection is for |
| `Settings` | The connection's [`MidiEndpointConnectionSettings`]({{ site.baseurl }}/sdk-reference/MidiEndpointConnectionSettings/). This can be null even if you supplied settings. Keep the settings you passed in if you need them later |
| `IsOpen` | True if the connection is open |
| `Tag` | Any extra object your application wants to keep with the connection |

## Events

The session watches only connections created with `AutoReconnect` set to true. For both events, `source` is the connection and `args` is null.

| Event | Description |
| -------- | ----------- |
| `EndpointDeviceDisconnected(source, args)` | Raised when the endpoint goes away. `IsOpen` is now false |
| `EndpointDeviceReconnected(source, args)` | Raised after the endpoint returns and the connection reopens successfully |

