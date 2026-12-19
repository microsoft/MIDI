---
layout: sdk_reference_page
title: MidiApiContracts
namespace: Windows.Devices.Midi2
type: apicontract
idl: MidiApiContracts.idl
description: API contracts used by the Windows MIDI Services WinRT API namespaces
---

Each Windows MIDI Services WinRT API namespace has its own API contract, and the contract's version goes up when the namespace changes. Your application can check for a contract version with `Windows.Foundation.Metadata.ApiInformation.IsApiContractPresent` before it uses a namespace, so it keeps working on a PC that has an older version of the API.

## Contracts

| Contract | Namespace |
| -------- | --------- |
| `MidiCoreApiContract` | `Windows.Devices.Midi2` |
| `MidiCapabilityInquiryApiContract` | `Windows.Devices.Midi2.CapabilityInquiry` |
| `MidiClientPluginsApiContract` | `Windows.Devices.Midi2.ClientPlugins` |
| `MidiDiagnosticsApiContract` | `Windows.Devices.Midi2.Diagnostics` |
| `MidiEnumerationApiContract` | `Windows.Devices.Midi2.Enumeration` |
| `MidiEnumerationLegacyApiContract` | `Windows.Devices.Midi2.Enumeration.Legacy` |
| `MidiReportingApiContract` | `Windows.Devices.Midi2.Reporting` |
| `MidiServiceConfigApiContract` | `Windows.Devices.Midi2.ServiceConfig` |
| `MidiTransportsLoopbackApiContract` | `Windows.Devices.Midi2.Transports.Loopback` |
| `MidiTransportsBasicLoopbackApiContract` | `Windows.Devices.Midi2.Transports.BasicLoopback` |
| `MidiTransportsVirtualApiContract` | `Windows.Devices.Midi2.Transports.Virtual` |
| `MidiTransportsNetworkApiContract` | `Windows.Devices.Midi2.Transports.Network` |
| `MidiTransportsBluetoothApiContract` | `Windows.Devices.Midi2.Transports.Bluetooth` |
| `MidiTransportsSynthApiContract` | `Windows.Devices.Midi2.Transports.Synth` |
| `MidiTransportsRtpApiContract` | `Windows.Devices.Midi2.Transports.Rtp` |
| `MidiMessageUtilityApiContract` | `Windows.Devices.Midi2.Utilities.Messages` |
| `MidiSysExTransferUtilityApiContract` | `Windows.Devices.Midi2.Utilities.SysExTransfer` |
| `MidiSequencingUtilityApiContract` | `Windows.Devices.Midi2.Utilities.Sequencing` |
| `MidiFilesUtilityApiContract` | `Windows.Devices.Midi2.Utilities.Files` |

## Remarks

All contracts above are at version `1`, except `MidiCapabilityInquiryApiContract`, `MidiTransportsRtpApiContract`, `MidiTransportsNetworkApiContract`, `MidiTransportsBluetoothApiContract` and `MidiSequencingUtilityApiContract`, which are at version `2`.

- Version 2 of `MidiCapabilityInquiryApiContract` lets a virtual device manage its own profiles, accept or refuse changes to its resources, and report its current state. See [`MidiProfileChangeRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiProfileChangeRequestedEventArgs/), [`MidiPropertySetRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertySetRequestedEventArgs/) and [`MidiMessageReportRequestedEventArgs`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiMessageReportRequestedEventArgs/). It also adds session methods for whole-block profile inquiry, Profile Details, turning profiles on and off, the product instance ID, and Process Inquiry, and the [`MidiPropertyExchangeCodec`]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/MidiPropertyExchangeCodec/) helper. The full list is in the [MIDI CI namespace overview]({{ site.baseurl }}/sdk-reference/CapabilityInquiry/). These members need the Windows update that adds this version. After checking the contract, check `MidiCapabilityInquirySession.SupportsExtendedTransactions` or `MidiCapabilityInquiryDeviceResponder.SupportsRequestHandling` before relying on them.
- Version 2 of `MidiTransportsRtpApiContract` adds [MidiRtpOfflineRetention]({{ site.baseurl }}/sdk-reference/Transports/Rtp/MidiRtpOfflineRetentionEnum/), the `OfflineRetentionSeconds` properties that use it, `MidiRtpConfiguredClient.EndpointDeviceId`, `MidiRtpRemoteClientSettings.EndpointDeviceId`, and the `SkipInBetweenValuesToCatchUp` properties.
- Version 2 of `MidiTransportsNetworkApiContract` adds `SkipInBetweenValuesToCatchUp` and `MidiNetworkRemoteClientSettings.UseHostSendSpeed`. It also adds [MidiNetworkMidi1PortGroup]({{ site.baseurl }}/sdk-reference/Transports/Network/MidiNetworkMidi1PortGroup/) and the `FallbackMidi1PortGroups` lists for naming MIDI 1.0 ports when the device doesn't describe them.
- The same Network MIDI 2.0 contract version adds `WaitingForHostId` and `WaitingForClientId` to [MidiNetworkConfiguredClient]({{ site.baseurl }}/sdk-reference/Transports/Network/MidiNetworkConfiguredClient/). They tell you which session the client is waiting for. `MidiNetworkConfiguredHost.RecentlyRefusedRemoteClients` lists [MidiNetworkRefusedRemoteClient]({{ site.baseurl }}/sdk-reference/Transports/Network/MidiNetworkRefusedRemoteClient/) entries, each with a [MidiNetworkRemoteClientRefusalReason]({{ site.baseurl }}/sdk-reference/Transports/Network/MidiNetworkRemoteClientRefusalReasonEnum/).
- Version 2 of `MidiTransportsBluetoothApiContract` adds [MidiBluetoothIncomingTiming]({{ site.baseurl }}/sdk-reference/Transports/Bluetooth/MidiBluetoothIncomingTimingEnum/) and [MidiBluetoothIncomingTimingConfig]({{ site.baseurl }}/sdk-reference/Transports/Bluetooth/MidiBluetoothIncomingTimingConfig/), which smooth out the timing of incoming messages. It also adds the `IncomingTiming`, `EffectiveIncomingTiming` and `IncomingSmoothingDelayMilliseconds` properties to `MidiBluetoothDeviceInformation`, `IncomingTiming` to `MidiBluetoothSavedDevice`, and `GetDefaultIncomingTiming` to `MidiBluetoothTransportManager`.
- Version 2 of `MidiSequencingUtilityApiContract` adds the `PlaybackRate`, `MinimumPlaybackRate` and `MaximumPlaybackRate` properties to [MidiSequencePlayer]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/MidiSequencePlayer/), which play a sequence faster or slower without changing its pitch. It also adds the `ChaseOptions` property and [MidiSequenceChaseOptions]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/MidiSequenceChaseOptionsEnum/), which say what the player restores when playback starts partway into a sequence. And it adds the `TransposeSemitones`, `MinimumTransposeSemitones` and `MaximumTransposeSemitones` properties, which play a sequence in another key without moving its drums.

`SkipInBetweenValuesToCatchUp` is true by default. It lets Network MIDI 2.0 and RTP-MIDI skip intermediate controller values when messages pile up behind a speed limit. Set it to false if the device needs every value. See [Sending speed]({{ site.baseurl }}/kb/network-midi2-transport/#sending-speed).

To check for them, pass the contract's full name and version to `IsApiContractPresent`, for example `ApiInformation.IsApiContractPresent("Windows.Devices.Midi2.Transports.Rtp.MidiTransportsRtpApiContract", 2)` or `ApiInformation.IsApiContractPresent("Windows.Devices.Midi2.CapabilityInquiry.MidiCapabilityInquiryApiContract", 2)`.
