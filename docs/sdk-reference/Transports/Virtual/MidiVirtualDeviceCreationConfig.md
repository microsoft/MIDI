---
layout: sdk_reference_page
title: MidiVirtualDeviceCreationConfig
namespace: Windows.Devices.Midi2.Transports.Virtual
type: runtimeclass
implements: Windows.Devices.Midi2.ServiceConfig.IMidiServiceTransportPluginConfig
description: Information supplied when creating a new virtual device
---

`MidiVirtualDeviceCreationConfig` holds the answers to endpoint discovery, and the properties to use when the device endpoint is created.

> **Important:** Give your virtual device the same `ProductInstanceId` every time your app creates it. Choose the id once, store it with your app's settings, and use it again each time your app opens the device. Windows keeps a registry entry for each id it sees, and the entry stays after your app closes. A new id on every run, such as a new GUID, an empty id, or an id with the process id in it, leaves another abandoned entry behind each time. Over time those entries pile up into the hundreds, and they make finding MIDI endpoints slower for every MIDI app on the PC, and slow down Windows in general. If you run more than one copy of your app at a time, give each copy an id from a short, fixed list, such as `my-app`, `my-app-001` and `my-app-002`, and have each copy take the first one no other copy is using.

## Properties

| Property | Description |
| --------------- | ----------- |
| `AssociationId` | The id that links the device endpoint and the client endpoint |
| `Name` | The name to use for this device. It becomes the transport-supplied name |
| `Description` | The description to use for this device. It becomes the transport-supplied description |
| `Manufacturer` | The manufacturer name to use for this device. It becomes the transport-supplied manufacturer name |
| `DeclaredDeviceIdentity` | The `MidiDeclaredDeviceIdentity` to use when answering MIDI 2.0 endpoint discovery |
| `DeclaredEndpointInfo` | The `MidiDeclaredEndpointInfo` to use when answering MIDI 2.0 endpoint discovery. The service also uses its `ProductInstanceId` to create both endpoints |
| `UserSuppliedInfo` | Any user-supplied information for this endpoint |
| `FunctionBlocks` | The function blocks to declare for this endpoint |
| `CreateOnlyUmpEndpoints` | True to create only UMP endpoints, with no WinMM or WinRT MIDI 1.0 ports |

## Constructors

| Constructor | Description |
| --------------- | ----------- |
| `MidiVirtualDeviceCreationConfig(name, description, manufacturer, declaredEndpointInfo)` | Creates a configuration with this information |
| `MidiVirtualDeviceCreationConfig(name, description, manufacturer, declaredEndpointInfo, declaredDeviceIdentity)` | Creates a configuration with this information and device identity |
| `MidiVirtualDeviceCreationConfig(name, description, manufacturer, declaredEndpointInfo, declaredDeviceIdentity, userSuppliedInfo)` | Creates a configuration with all of this information |

## Choosing a product instance id

Windows MIDI Services uses `DeclaredEndpointInfo.ProductInstanceId` to build the software device (SWD) instance ids for both the device endpoint and the endpoint other apps see. If you leave it empty, the service generates a new id each time, and every run leaves an abandoned entry behind, as the note at the top of this page explains. Always supply a stable id, so Windows recognizes the same device the next time your app runs.

For compatibility with older versions of Windows, use only `A` through `Z`, `a` through `z`, `0` through `9`, hyphens (`-`), and underscores (`_`). For these ids, the service uses the **first 32 characters** in lowercase for both SWD instance ids.

The service checks the whole id. On some versions of Windows, a dot or space even after character 32 can cause `CreateVirtualDevice` to return `null`. Versions that accept these characters use a number calculated from the whole lowercase id (a hash) in both SWD instance ids. This doesn't change the `ProductInstanceId` the device reports during MIDI 2.0 discovery.

Each virtual device on the PC needs a different id while it exists, even if your app hasn't opened it yet. A different name or `AssociationId` doesn't make the id unique. For example, `Synth-1` and `synth-1` count as the same id. If you add a suffix like `-2` for a second copy of your app, keep the base id to 30 characters or fewer so the suffix fits.

Don't rely on every version of Windows to reject a duplicate id. Call `MidiEndpointDeviceInformation.FindAll` with the `MidiEndpointDeviceInformationFilters.VirtualDeviceResponder` filter. That lists one endpoint for each virtual device, opened or not. `GetTransportSuppliedInfo().SerialNumber` gives you the id the service used, not necessarily the original `ProductInstanceId`. For ids made of the characters listed above, compare the first 32 characters of your id in lowercase with each serial number. If one matches, choose another id.

Another app can create a device between your check and your call. Always check the result of `CreateVirtualDevice` for `null`.

## Examples

* [C++ Sample](https://github.com/microsoft/MIDI/tree/main/samples/cpp-winrt/simple-app-to-app-midi)
* [C# Sample](https://github.com/microsoft/MIDI/tree/main/samples/csharp-net/virtual-device-app-winui)
