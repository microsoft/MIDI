---
layout: sdk_namespace_page
title: WinRT API Client Message processing Plugins Overview
namespace: Windows.Devices.Midi2.ClientPlugins
description: Namespace with built-in client-side message processing plugins
---

This namespace has three listeners that filter incoming messages by channel, group, or message type. They run in your application's process, so one connection can serve several parts of your application. Attach them with `MidiEndpointConnection.AddMessageProcessingPlugin` before you open the connection.

Each listener starts enabled, with an empty list of messages to include. By default, a match doesn't stop later listeners or the connection's own `MessageReceived` event. You can change that with `PreventCallingFurtherListeners` and `PreventFiringMainMessageReceivedEvent`. These settings apply to matching messages even if you haven't attached a handler to the listener.

Removing a listener clears its event handlers. If you use the listener again, subscribe to `MessageReceived` again.