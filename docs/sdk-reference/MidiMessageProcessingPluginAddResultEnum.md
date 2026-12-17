---
layout: sdk_reference_page
title: MidiMessageProcessingPluginAddResult
namespace: Windows.Devices.Midi2
type: enum
description: Return value when adding a message processing plugin to a connection
---

`MidiEndpointConnection.AddMessageProcessingPlugin` returns this value. Always check it. Listeners and virtual devices get their messages through message processing plugins, so a plugin that was turned away looks exactly like an endpoint that isn't sending anything.

## Properties

These values aren't flags. Exactly one is returned.

| Property | Value | Description |
| -------- | ----- | ----------- |
| `Succeeded` | `0` | The plugin was added and initialized. |
| `FailedPluginIsNull` | `1` | The plugin you passed was null. |
| `FailedRawCallbackRegistered` | `2` | The connection has a COM extensions messages-received callback registered. That callback skips every message processing plugin, so this plugin would never be called. See below. |
| `FailedPluginAlreadyAdded` | `3` | A plugin with the same `PluginId` is already on this connection. Each plugin object needs its own id. |
| `FailedPluginInitializationError` | `4` | `Initialize` or `OnEndpointConnectionOpened` threw an exception. **The plugin is still in the connection's `MessageProcessingPlugins` collection** and can still receive messages. Remove it with `RemoveMessageProcessingPlugin` before trying to add it again. |

## Message processing plugins or a COM callback, not both

A connection can use message processing plugins or a COM extensions messages-received callback, but not both. A registered callback skips all other handling of incoming messages, including every listener and the connection's own `MessageReceived` event.

The API checks this both ways, so one can't quietly switch off the other:

- `AddMessageProcessingPlugin` returns `FailedRawCallbackRegistered` if a callback is already registered on the connection.
- [`SetMessagesReceivedCallback`]({{ site.baseurl }}/sdk-reference/MidiEndpointConnection_COM-Extensions/) returns `E_ILLEGAL_METHOD_CALL` if the connection is open, or `E_ILLEGAL_STATE_CHANGE` if the connection isn't open but has plugins attached.

To switch to plugins, call `RemoveMessagesReceivedCallback` first. To switch to a callback, remove all plugins and register the callback **before** calling `Open()`. If the connection is already open, use a new connection for the callback.

This matters most for virtual devices. `MidiVirtualDevice` is itself a message processing plugin. Without this check, a virtual device application that also registered a COM callback would send fine but never receive anything, and no error would say why.

## Example

```cpp
midi2::ClientPlugins::MidiGroupEndpointListener listener;
listener.IncludedGroups().Append(midi2::MidiGroup(5));
listener.MessageReceived(MyMessageReceivedHandler);

if (connection.AddMessageProcessingPlugin(listener) != midi2::MidiMessageProcessingPluginAddResult::Succeeded)
{
    // handle the failure before opening the connection
    return false;
}

// add plugins before opening, or messages that arrive early won't reach them
connection.Open();
```

More complete examples are [available on GitHub](https://aka.ms/midirepo)
