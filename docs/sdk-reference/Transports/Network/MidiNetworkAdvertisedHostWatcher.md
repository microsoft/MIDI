---
layout: sdk_reference_page
title: MidiNetworkAdvertisedHostWatcher
namespace: Windows.Devices.Midi2.Transports.Network
type: runtimeclass
description: Watches the network for Network MIDI 2.0 hosts appearing and disappearing
---

A device watcher made just for Network MIDI 2.0 hosts advertised over mDNS.

## Static Methods

| Static Method | Description |
| -------- | ----------- |
| `Create()` | Creates a watcher, or returns null on failure. Add your event handlers before you call `Start()` |

## Properties

| Property | Description |
| -------- | ----------- |
| `EnumeratedHosts` | A map of device id to `MidiNetworkAdvertisedHost` for everything found so far |
| `IsStarted` | True while the watcher is running |

## Methods

| Method | Description |
| -------- | ----------- |
| `Start()` | Clears `EnumeratedHosts` and starts looking for hosts. Check `IsStarted` to see whether the watcher started |
| `Stop()` | Stops watching without clearing `EnumeratedHosts`. Does nothing if the watcher isn't running |

## Events

| Event | Description |
| -------- | ----------- |
| `Added(source, args)` | A host was found. The args are `MidiNetworkAdvertisedHostAddedEventArgs` |
| `Removed(source, args)` | A host went away. The args are `MidiNetworkAdvertisedHostRemovedEventArgs` |
| `Updated(source, args)` | An advertised host's properties changed. The args are `MidiNetworkAdvertisedHostUpdatedEventArgs` |
| `EnumerationCompleted(source, args)` | The initial wait for replies ended. `args` is null |
| `Stopped(source, args)` | The watcher stopped. `args` is null |

## Remarks

`EnumerationCompleted` is raised after about two seconds, not when every host has replied. Hosts can appear later. If you stop the watcher during that wait, the event can still arrive after `Stopped`.