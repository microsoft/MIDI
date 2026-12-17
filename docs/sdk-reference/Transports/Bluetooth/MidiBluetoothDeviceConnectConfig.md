---
layout: sdk_reference_page
title: MidiBluetoothDeviceConnectConfig
namespace: Windows.Devices.Midi2.Transports.Bluetooth
type: runtimeclass
implements: Windows.Devices.Midi2.ServiceConfig.IMidiServiceTransportPluginConfig
description: Identifies a Bluetooth MIDI device to connect to, and can be saved to make the connection persist
---

## Constructors

| Constructor | Description |
| -------- | ----------- |
| `MidiBluetoothDeviceConnectConfig(bluetoothDeviceId)` | Creates a configuration for the device with this Bluetooth address, as twelve hex digits |

## Properties

| Property | Description |
| -------- | ----------- |
| `BluetoothDeviceId` | The device's Bluetooth address, as twelve hex digits |
| `Comment` | An optional comment saved with the entry in the configuration. It doesn't change the connection. It's there to make the entry easier for a person to recognize |
| `TransportId` | The Bluetooth transport's GUID |
| `ConfigJson` | This connection, as JSON |

Pass this to `MidiBluetoothTransportManager.ConnectDeviceAsync` to request a connection now. Check the response before calling `MidiServiceTransportPluginConfigManager.SaveUpdate` to keep the request after the service restarts. Saving is a separate step and doesn't check whether the connection succeeded.
