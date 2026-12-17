---
layout: sdk_reference_page
title: MidiBluetoothDeviceConnectResponse
namespace: Windows.Devices.Midi2.Transports.Bluetooth
type: runtimeclass
description: The result of asking the service to connect to a Bluetooth MIDI device
---

Returned by `MidiBluetoothTransportManager.ConnectDeviceAsync`.

## Properties

| Property | Description |
| -------- | ----------- |
| `Success` | True when the running service accepted the request. It doesn't mean the endpoint is ready or the request was saved for the next service start |
| `ErrorCode` | A `MidiBluetoothDeviceConnectErrorCode` |
| `ErrorMessage` | The transport's own wording, which is more specific than the error code. Some causes share a code, and this tells them apart |
| `ErrorHResult` | The original HRESULT error number, kept so you can still figure out a cause the error code can't tell apart |
| `IsKnown` | On success, true if the device was in the service's device list when it accepted the request. A known device can be offline |
| `Device` | A `MidiBluetoothDeviceInformation` for the device, or null if the request failed or the device couldn't be found |

Call `MidiBluetoothTransportManager.GetDevice` with the same Bluetooth device id to check progress. Check `IsConnected` on the result before using the endpoint. If the device isn't known yet, `GetDevice` can return null.
