---
layout: sdk_reference_page
title: MidiEndpointDeviceWatcher
namespace: Windows.Devices.Midi2.Enumeration
type: runtimeclass
description: Recommended class to use when enumerating endpoints
---

WinRT has a `DeviceWatcher` class in the `Windows.Devices.Enumeration` namespace. It works with every kind of device, so it takes extra work to use with MIDI devices. That's why we wrapped it in `MidiEndpointDeviceWatcher` and the related `MidiEndpointDeviceInformation` class.

Use this class to find devices, and to hear about it when devices are added or removed, or when properties such as function blocks or device names change.

Create a `MidiEndpointDeviceWatcher` on a background thread, and treat its list of endpoints as the true source of device properties.

## Properties

| Property | Description |
| --------------- | ----------- |
| `Status` | The watcher's own status. See the `Windows.Devices.Enumeration.DeviceWatcherStatus` enumeration |
| `EnumeratedEndpointDevices` | The endpoints the watcher has found. It's here so your application doesn't have to keep its own list of MIDI devices. The map key is the endpoint's full device id |

## Functions

| Function | Description |
| --------------- | ----------- |
| `Start()` | Clears the previous list and starts finding devices. Attach your event handlers before you call this. With the watcher fix enabled, calling `Start()` again while the watcher is running or stopping leaves the list alone |
| `Stop()` | Asks a running watcher to stop. In SDK builds with the watcher stop fix, this does nothing if the watcher isn't running or is already stopping. After stopping a running watcher, wait for `Stopped` before starting it again |

## Static Functions

| Static Function | Description |
| --------------- | ----------- |
| `Create(endpointFilters)` | Creates a watcher that finds the kinds of endpoints in the filter |
| `Create()` | Creates a watcher with the `AllStandardEndpoints` filter. This excludes diagnostic endpoints and the responder side of virtual devices |

Both overloads return null if the watcher can't be created.

## Events

The underlying `DeviceWatcher` raises these events and waits for your handlers, so the same rules and advice apply as for the WinRT `Windows.Devices.Enumeration.DeviceWatcher` type. We also recommend:

- Don't do slow work in an event handler.
- Don't create or remove virtual devices, loopbacks, or network connections in a handler, and don't change properties in a way that would cause more Plug and Play events.
- If you're not sure, pass the data to a worker thread and return from the handler quickly.

| Event | Description |
| --------------- | ----------- |
| `Added(source, deviceInformationAddedEventArgs)` | Raised when an endpoint is added |
| `Removed(source, deviceInformationRemovedEventArgs)` | Raised when an endpoint is removed |
| `Updated(source, deviceInformationUpdatedEventArgs)` | Raised when an endpoint's properties change. This happens much more often than with the older MIDI 1.0 APIs, because devices describe themselves in the protocol, and users can change settings |
| `EnumerationCompleted(source, args)` | Raised when the first pass of finding devices is done. Devices can still be added or removed after this, but use it to decide when you have enough to show a first list |
| `Stopped(source, args)` | Raised when the watcher stops |

## Detecting connects and disconnects

Whether and when an event fires depends on the transport. For USB, the service watches for USB devices being connected and disconnected. When that happens, it adds, removes, or updates the endpoint's software device, and that raises these events in the API.

**Every Windows MIDI Services endpoint lasts only as long as the MIDI service.** Stopping the service disconnects every endpoint and raises the watcher's `Removed` events.

### USB

When Windows disconnects a USB device, its endpoint is removed. That happens when the device is unplugged or switched off, or when the PC goes to sleep and disconnects all its USB devices. When the PC wakes up and Windows reports that the device is back, the endpoint comes back and you can connect to it again.

### Bluetooth MIDI

By default, a Bluetooth MIDI endpoint stays when its device sleeps, goes out of range, or is switched off, so no `Removed` event fires. When the device comes back, the endpoint starts working again. The customer can change this for one device or for all Bluetooth devices, so the endpoint is removed right away or after a delay. See [`MidiBluetoothOfflineRetention`]({{ site.baseurl }}/sdk-reference/Transports/Bluetooth/MidiBluetoothOfflineRetentionEnum/). When a Bluetooth device is disconnected on purpose, its endpoint is removed and `Removed` fires.

### Virtual device (app to app) MIDI

When the application that hosts a virtual device closes its device-side connection, the device is removed and `Removed` fires.

### Loopback (app to app) MIDI

Creating or removing a running loopback raises `Added` or `Removed` for its endpoints. Saving the loopback tells the service to create it again when it starts. It doesn't keep the endpoints alive while the service is stopped.

### Network MIDI 2.0

When the connection is lost or closed, the endpoint is removed and `Removed` fires.

Unlike Bluetooth MIDI and RTP-MIDI, there's no setting to keep the endpoint while the device is away. Windows runs endpoint discovery and protocol negotiation only when an endpoint is new, and a device that comes back may answer differently, so the endpoint is created again each time the device connects.

### RTP-MIDI

By default, when the connection is lost or closed, the endpoint is removed and `Removed` fires. A connection this PC makes can be set to keep its endpoint while the remote device is away. Then no `Removed` event fires, and the endpoint starts working again when the device comes back. When it's set to keep the endpoint always, the endpoint is also there from the moment the MIDI service starts. See [`MidiRtpOfflineRetention`]({{ site.baseurl }}/sdk-reference/Transports/Rtp/MidiRtpOfflineRetentionEnum/). When the customer disconnects or removes the connection, its endpoint is removed and `Removed` fires.

A host on this PC can keep the endpoint of a device that connects to it, when the host has settings for that device that say so. It works the same way: no `Removed` event while the device is away, and the same endpoint when it connects again. A device kept always has its endpoint from the moment the host starts. See [`MidiRtpRemoteClientSettings`]({{ site.baseurl }}/sdk-reference/Transports/Rtp/MidiRtpRemoteClientSettings/).

## What happens when an endpoint is disconnected

When an endpoint disconnects because its device went away, every application's connection to it is closed, and so is the service's connection to the device. The message queues between processes are shut down. Any messages still waiting in them, in the scheduler, or anywhere else in the service are lost.

If you turned on `AutoReconnect` when you created the connection, the API watches for the endpoint in the background and tries to reopen the connection when the same endpoint id returns. `AutoReconnect` is off by default. The watcher's `Added` and `Removed` events work either way.

## Samples

Use the watcher instead of checking the device count over and over, which is what WinMM made everyone do. Handle `Updated` for as long as the watcher runs, not just for a while after it starts. A MIDI 2.0 endpoint answers discovery after it first appears, and its information is never guaranteed to be final.

* [C++/WinRT watch-endpoints](https://github.com/microsoft/MIDI/tree/main/samples/cpp-winrt/watch-endpoints)
* [C# watch-endpoints](https://github.com/microsoft/MIDI/tree/main/samples/csharp-net/watch-endpoints)
