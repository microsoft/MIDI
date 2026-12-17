---
layout: sdk_reference_page
title: MidiBluetoothDeviceDisconnectConfig
namespace: Windows.Devices.Midi2.Transports.Bluetooth
type: runtimeclass
implements: Windows.Devices.Midi2.ServiceConfig.IMidiServiceTransportPluginConfig
description: Identifies a Bluetooth MIDI device to disconnect, and can be saved to stop it reconnecting
---

## Constructors

| Constructor | Description |
| -------- | ----------- |
| `MidiBluetoothDeviceDisconnectConfig(bluetoothDeviceId)` | Creates a request to disconnect the device. If you save it, the device stays listed but stops connecting on its own |
| `MidiBluetoothDeviceDisconnectConfig(bluetoothDeviceId, removeFromConfiguration)` | The same, except that if `removeFromConfiguration` is true, saving removes the entry from the configuration completely |

## Properties

| Property | Description |
| -------- | ----------- |
| `BluetoothDeviceId` | The device's Bluetooth address, as twelve hex digits |
| `RemoveFromConfiguration` | When false, saving keeps the device listed but turned off. When true, saving removes the entry |
| `TransportId` | The Bluetooth transport's GUID |
| `ConfigJson` | This change, as JSON |

Pass the request to `MidiBluetoothTransportManager.DisconnectDeviceAsync` to disconnect now. Call `MidiServiceTransportPluginConfigManager.SaveUpdate` separately to turn off or remove the saved entry. If you leave a saved entry enabled, the service tries to connect again the next time it starts.
