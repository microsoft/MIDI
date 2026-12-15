---
layout: sdk_reference_page
title: MidiVirtualDeviceCreationConfig
namespace: Windows.Devices.Midi2.Transports.Virtual
type: runtimeclass
description: Information supplied when creating a new virtual device
---

`MidiVirtualDeviceCreationConfig` holds the answers to endpoint discovery, and the properties to use when the device endpoint is created.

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

Windows MIDI Services uses `DeclaredEndpointInfo.ProductInstanceId` to build the software device (SWD) instance ids for both the device endpoint and the endpoint other apps see. If you leave it empty, the service generates a new id for that device. Supply a stable id if you want Windows to recognize the same device the next time your app runs.

For compatibility with older versions of Windows, use only `A` through `Z`, `a` through `z`, `0` through `9`, hyphens (`-`), and underscores (`_`). For these ids, the service uses the **first 32 characters** in lowercase for both SWD instance ids.

The service checks the whole id. Today, a dot or space even after character 32 can cause `CreateVirtualDevice` to return `null`. A future Windows update lets the service use these ids. Only when an id contains a character outside the list above, the service converts the whole id to lowercase and calculates a number from it (a hash). It uses that number in both SWD instance ids. This doesn't change the `ProductInstanceId` the device reports during MIDI 2.0 discovery.

Each virtual device on the PC needs a different id while it exists, even if your app hasn't opened it yet. A different name or `AssociationId` doesn't make the id unique. For example, `Synth-1` and `synth-1` count as the same id. If you add a suffix like `-2` for a second copy of your app, keep the base id to 30 characters or fewer so the suffix fits.

A Windows update planned for Q1 2027 makes the service refuse a duplicate id safely. On older systems, check first. Call `MidiEndpointDeviceInformation.FindAll` with the `MidiEndpointDeviceInformationFilters.VirtualDeviceResponder` filter. That lists one endpoint for each virtual device, opened or not. `GetTransportSuppliedInfo().SerialNumber` gives you the id the service used, not necessarily the original `ProductInstanceId`. For ids made of the characters listed above, compare the first 32 characters of your id in lowercase with each serial number. If one matches, choose another id.

Another app can create a device between your check and your call. Always check the result of `CreateVirtualDevice` for `null`.

## Examples

* [C++ Sample](https://github.com/microsoft/MIDI/tree/main/samples/cpp-winrt/simple-app-to-app-midi)
* [C# Sample](https://github.com/microsoft/MIDI/tree/main/samples/csharp-net/virtual-device-app-winui)
