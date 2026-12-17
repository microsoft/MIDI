---
layout: sdk_reference_page
title: MidiBluetoothPeripheralConfig
namespace: Windows.Devices.Midi2.Transports.Bluetooth
type: runtimeclass
implements: Windows.Devices.Midi2.ServiceConfig.IMidiServiceTransportPluginConfig
description: Configures publishing this PC as a Bluetooth MIDI peripheral
---

## Constructors

| Constructor | Description |
| -------- | ----------- |
| `MidiBluetoothPeripheralConfig()` | Creates a configuration that publishes this PC |
| `MidiBluetoothPeripheralConfig(protocol)` | The same. The protocol is no longer used, because both are always published |

## Properties

| Property | Description |
| -------- | ----------- |
| `Protocol` | No longer used. This PC is published with both BLE MIDI 1.0 and BLE MIDI 2.0, and the device which connects picks one. Kept so existing code still compiles and runs |
| `IsEnabled` | Save with this set to false to stop publishing this PC when the service next starts. Otherwise, stopping the peripheral only lasts until the service restarts |
| `TransportId` | The Bluetooth transport's GUID |
| `ConfigJson` | This setting, as JSON |

You can't set the advertised name. Windows uses the computer name, and it gives apps no way to change it. So the name is reported in `MidiBluetoothPeripheralStatus.AdvertisedName` instead.
