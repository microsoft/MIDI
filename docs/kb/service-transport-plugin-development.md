---
layout: kb
title: Developing MIDI Service Transport Plugins (COM)
audience: developers
description: Guidance for creating third-party COM Transport plugins for Windows MIDI Services.
categories:
  - Developer Guidance
  - Transport Details
---

Windows MIDI Services Transport plugins are COM components loaded by the MIDI service (`midisrv`). They can often replace custom kernel drivers or legacy WinMM `.drv` style integration for many scenarios, while still allowing a transport to discover, create, and manage endpoints.

This page is a practical starting point for third-party developers who want to build their own transport plugin.

> <h4>Important</h4>
> Transport plugins run in-process inside `midisrv`. Your code executes inside the Windows service process, so reliability, security, and performance requirements are much stricter than for a normal desktop app component. If you have been writing kernel drivers, then you are well-prepared for writing secure and stable user-mode code.

## Overview

At a high level, a transport plugin is:

- A COM in-proc server (DLL)
- Registered with a CLSID
- Listed in the Windows MIDI Services Transport Plugins registry area
- Activated by `midisrv` using COM
- Used to publish and manage MIDI endpoints and to service endpoint I/O

Windows MIDI Services also has a similar plugin mechanism for message transforms. However, discover and runtime activation of transform plugins are not yet enabled for external developers.

## Transport Id and COM identity

Use the same GUID for your transport Id and COM CLSID.

In the current codebase, transports follow this same pattern. For example, `TRANSPORT_LAYER_GUID` is set to the COM CLSID in transport definitions and metadata plumbing.

Examples:

- [Network MIDI 2.0 transport GUID mapping](https://github.com/microsoft/MIDI/blob/main/src/in-box/Transport/UdpNetworkMidi2Transport/net2udp_transport_defs.h)
- [Network MIDI 2.0 COM class implementation](https://github.com/microsoft/MIDI/blob/main/src/in-box/Transport/UdpNetworkMidi2Transport/Midi2.NetworkMidiTransport.h)
- [Basic Loopback transport GUID mapping](https://github.com/microsoft/MIDI/blob/main/src/in-box/Transport/BasicLoopbackMidiTransport/basic_loopback_transport_defs.h)

This one-GUID approach keeps activation, metadata reporting, and configuration routing consistent.

## Data formats

The Windows MIDI Service routes all messages as UMP. However, your transport can expose either UMP or byte format data as appropriate. If you expose MIDI 1.0 byte format data, we will insert a translator in between the rest of the service and your transport.

Transport-facing message format is represented by `MidiDataFormats` in the service interfaces:

- `MidiDataFormats_ByteStream` for MIDI 1.0 byte stream data
- `MidiDataFormats_UMP` for Universal MIDI Packet data (recommended)

Reference:

- [WindowsMidiServices.idl (MidiDataFormats and transport interfaces)](https://github.com/microsoft/MIDI/blob/main/src/in-box/idl/WindowsMidiServices.idl)

Recommendation:

- Prefer UMP as your primary internal and external representation whenever possible
- Only use byte stream where required for interoperability with legacy devices/protocol paths

## Timestamp format requirements (QPC ticks)

All service transport timestamps are 64-bit ticks based on `QueryPerformanceCounter` (QPC), relative to PC startup time.

The `position`/timestamp fields passed through service transport interfaces are not wall-clock time and not MIDI beat time. They are high-resolution performance counter ticks.

References:

- [WindowsMidiServices.idl (timestamp semantics in callback and transport comments)](https://github.com/microsoft/MIDI/blob/main/src/in-box/idl/WindowsMidiServices.idl)
- [midi_timestamp.h (QPC helper functions)](https://github.com/microsoft/MIDI/blob/main/src/in-box/Inc/midi_timestamp.h)

Guidance:

- Convert your source timestamps into QPC tick space before submitting to the service
- Prefer transport-supplied, closer-to-the-wire timestamps when possible
- A value of `0` is allowed and indicates "timestamp not supplied"; the service pipeline can stamp later, but this is less accurate than a transport-origin timestamp

## Sending and receiving messages with IMidiBidirectional

For UMP endpoints, `IMidiBidirectional` is the main data path for both directions. In this, you want to quickly process incoming messages from the service, and quickly send messages going into the service. Typically, this class is adding to or pulling from an internal queue of message data in the transport.

Relevant interfaces and methods:

- `IMidiBidirectional::SendMidiMessage(...)` for transport-to-service message flow
- `IMidiCallback::Callback(...)` for service-to-transport callback message flow

Reference:

- [WindowsMidiServices.idl (IMidiBidirectional and IMidiCallback)](https://github.com/microsoft/MIDI/blob/main/src/in-box/idl/WindowsMidiServices.idl)

### Multiple messages per call

Both directions can carry more than one UMP message in a single call.

Guidance for transport developers:

- You will receive messages in the format you declared up-front
- Do not assume one call equals one MIDI message
- Parse the entire message buffer and process each contained UMP message in order
- Preserve ordering for all messages in a call

You can use either approach:

- Use a copy of the in-repo UMP iterator helper: [ump_iterator.h](https://github.com/microsoft/MIDI/blob/main/src/in-box/Inc/ump_iterator.h)
- Implement your own parser/iterator if it is more appropriate for your codebase

### Message grouping intent

When multiple messages are sent from the transport to the service in a single call, the service attempts to preserve that grouping together to clients as much as possible.

Likewise, when multiple messages are delivered to the transport in one callback call, that call represents client intent that those messages be sent together.

This means your implementation should avoid splitting or re-chunking within a single call unless required by a strict transport/protocol constraint.

## Core service-facing components

Your transport exposes functionality through COM interfaces activated from the root transport object.

Primary interfaces include:

- `IMidiTransport` (root activation interface)
- `IMidiEndpointManager` (endpoint discovery/publication lifecycle)
- `IMidiTransportConfigurationManager` (service/app-driven transport config updates)
- `IMidiServiceTransportPluginMetadataProvider` (name, author, version, flags, etc.)
- `IMidiIn`, `IMidiOut`, `IMidiBidirectional` (data path instances)
- `IMidiSystemPowerEventSink` (optional: hear about sleep, hibernate and resume; see [Sleep, hibernate and resume](#sleep-hibernate-and-resume))

References:

- [WindowsMidiServices.idl (transport, endpoint manager, configuration, metadata)](https://github.com/microsoft/MIDI/blob/main/src/in-box/idl/WindowsMidiServices.idl)
- [Basic Loopback transport Activate pattern](https://github.com/microsoft/MIDI/blob/main/src/in-box/Transport/BasicLoopbackMidiTransport/Midi2.BasicLoopbackMidiTransport.cpp)
- [Network transport Activate pattern](https://github.com/microsoft/MIDI/blob/main/src/in-box/Transport/UdpNetworkMidi2Transport/Midi2.NetworkMidiTransport.cpp)

### About the “Transport Factory”

`IMidiTransport::Activate` is your transport's factory for all the additional types. Inside this, COM class factory activation is used (`CoCreateInstance` on your CLSID), then interface activation is handled through `IMidiTransport::Activate`.

## Creating UMP endpoints and MIDI 1.0 ports

By default, design for UMP endpoint creation first.

For endpoint publication, your `IMidiEndpointManager` implementation creates and manages Software Device endpoints and their associated metadata/properties.

References:

- [Network MIDI Endpoint Manager](https://github.com/microsoft/MIDI/blob/main/src/in-box/Transport/UdpNetworkMidi2Transport/Midi2.NetworkMidiEndpointManager.cpp)
- [Basic Loopback Endpoint Manager](https://github.com/microsoft/MIDI/blob/main/src/in-box/Transport/BasicLoopbackMidiTransport/Midi2.BasicLoopbackMidiEndpointManager.cpp)

If your transport needs to expose legacy MIDI 1.0 ports in addition to UMP endpoints, provide an explicit configuration switch and keep the behavior deterministic.

The Network MIDI 2.0 transport shows this pattern:

- `createMidi1Ports` controls whether MIDI 1.0 ports are also created
- Default behavior is UMP-focused

References:

- [Network config key `createMidi1Ports`](https://github.com/microsoft/MIDI/blob/main/src/in-box/Transport/UdpNetworkMidi2Transport/network_json_defs.h)
- [Network configuration processing (`UpdateConfiguration`)](https://github.com/microsoft/MIDI/blob/main/src/in-box/Transport/UdpNetworkMidi2Transport/Midi2.NetworkMidiConfigurationManager.cpp)
- [Network host/client endpoint mode selection](https://github.com/microsoft/MIDI/blob/main/src/in-box/Transport/UdpNetworkMidi2Transport/MidiNetworkHost.cpp)

### Naming the MIDI 1.0 ports you create

A MIDI 1.0 port name is limited to 31 characters plus a terminator, and Windows keeps more than one candidate name per port so that a customer can choose between compatibility with older Windows naming and names built from what the device reports. How those names are composed is described in [How Windows MIDI Services generates MIDI 1.0 port names]({{ site.baseurl }}/kb/how-midi1-port-names-are-generated/).

Your transport is responsible for three things.

**Write the port name table.** Writing group terminal blocks alone is not enough; port names come from `PKEY_MIDI_Midi1PortNameTable`. Populate it with `MidiEndpointNameTable` and write it into the same property set you pass to `ActivateEndpoint`. Note that the property holds a raw pointer, so the backing data must outlive the call.

**Declare whether your endpoints have a legacy equivalent.** This is the single fact that tells Windows whether it is allowed to improve the port names on its own. Set it to false when the ports your transport creates did not exist in Windows before Windows MIDI Services, so there is no older name to stay compatible with — that is the case for network, wireless and software-created endpoints. Set it to true only when a customer could have been using these same ports, under their old names, on an earlier version of Windows.

When it is absent, Windows assumes true and leaves the names alone, so an existing transport keeps behaving exactly as it does today until you set it.

**Regenerate, never read back.** If you synthesize group terminal blocks or port names rather than reading them from hardware, build them fresh on every enumeration from the values the device or remote endpoint reports. Do not read back the properties your transport wrote last time. Windows writes customer-supplied custom names into those same properties to keep them consistent with the port names, and a transport that treats its own previous output as input will make a custom name permanent and unclearable.

## Midisrv is the only client

For service transport plugin interfaces, `midisrv` is your only caller.

The service:

- Reads enabled transport CLSIDs from registry
- Activates transports by CLSID
- Activates endpoint/config/metadata interfaces
- Initializes managers and endpoint communication flows

References:

- [Transport registry enumeration and CLSID parsing](https://github.com/microsoft/MIDI/blob/main/src/in-box/Service/Exe/MidiConfigurationManager.cpp)
- [Transport activation and manager initialization](https://github.com/microsoft/MIDI/blob/main/src/in-box/Service/Exe/MidiDeviceManager.cpp)

## Versioning and compatibility contract

Plan for mixed-version environments where your transport, the service, and client-facing tooling may not all update at the same time.

Recommendations:

- Treat transport configuration JSON as versioned input and tolerate unknown properties
- Use capability checks instead of hard assumptions when enabling optional behaviors
- Return a clear error for unsupported verbs or commands instead of failing silently
- Keep transport IDs, command verbs, and stable response fields backward-compatible once published

References:

- [MidiServiceTransportPluginConfigManager.idl](https://github.com/microsoft/MIDI/blob/main/src/in-box/Client/WinRT/core/MidiServiceTransportPluginConfigManager.idl)
- [MidiServiceTransportCommonCommands.idl](https://github.com/microsoft/MIDI/blob/main/src/in-box/Client/WinRT/core/MidiServiceTransportCommonCommands.idl)

## Required registry entries

At minimum, you need:

1. COM registration for your CLSID (`InprocServer32`, threading model, etc.)
2. A Windows MIDI Services transport plugin entry that points to that CLSID

Windows MIDI Services constants define these values:

- Root key: `HKLM\Software\Microsoft\Windows MIDI Services\Transport Plugins`
- Per-plugin values:
- `CLSID` (string GUID, required)
- `Enabled` (DWORD, optional; missing means enabled, as does a value of `1`)

References:

- [Registry key/value constants](https://github.com/microsoft/MIDI/blob/main/src/in-box/Inc/MidiDefs.h)
- [How service reads Enabled and CLSID](https://github.com/microsoft/MIDI/blob/main/src/in-box/Service/Exe/MidiConfigurationManager.cpp)

Illustrative example:

```reg
[HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows MIDI Services\Transport Plugins\MyCompany.MyTransport]
"CLSID"="{12345678-1234-1234-1234-1234567890AB}"
"Enabled"=dword:00000001
```

## Code signing and Developer Mode

Service plugins are subject to a signing check before loading.

For development and local testing, enabling Developer Mode in Windows Settings bypasses the plugin signing requirement. This is useful for unsigned test builds, but it should not be used as a production deployment model.

Recommendations:

- Use trusted EV-based code signing for production plugin binaries
- Use Developer Mode bypass only on trusted development/test machines
- Re-test with production-style signing before release

Reference:

- [Why a Service Plugin may not load correctly]({{ site.baseurl }}/kb/service-plugin-not-loaded/)

## Recommended installation location

Install transport binaries in `Program Files` and register from that stable location. 32-bit transports are not supported.

Recommendations:

- Do not load plugin binaries from user-writable folders
- Support clean upgrade/uninstall behavior

## Deployment and servicing

Treat deployment and servicing as part of your transport design, not an afterthought.

Recommendations:

- Keep installer behavior idempotent so repair/reinstall does not create duplicate plugin entries
- On upgrade, preserve stable identifiers and migrate configuration data carefully
- On uninstall, remove plugin registration cleanly and avoid leaving orphaned service plugin entries
- Validate rollback behavior so the service starts cleanly with either old or new transport versions
- Test update paths with active endpoints, not just clean-boot scenarios

## Security guidance

Your plugin must be safe to run under the service account context (Local Service) and must treat all external data as untrusted.

Recommendations:

- Assume least privilege and restricted token behavior
- Do not require interactive desktop access
- Avoid direct arbitrary file read/write at runtime
- Avoid dynamic code execution patterns
- Validate and bounds-check all incoming data (network, device, JSON, registry)
- Fail safely with explicit error returns

For signing policy and development-mode bypass guidance, see the Code signing and Developer Mode section above.

Reference:

- [Why a Service Plugin may not load correctly]({{ site.baseurl }}/kb/service-plugin-not-loaded/)

## Threading model and reentrancy

Assume callbacks and control operations can occur on different threads, and design for reentrancy.

Recommendations:

- Keep callback paths short, non-blocking, and allocation-aware
- Avoid lock inversion between data-path callbacks and control/configuration paths
- Prefer single-responsibility worker queues for protocol/network/device work that may block
- Define lock ordering explicitly and enforce it consistently
- Make shutdown coordination explicit so worker threads drain and stop deterministically

Operational expectation:

- Your transport should continue to behave correctly if callbacks arrive while control operations are in progress

## Error contract and response patterns

Use a clear split between COM boundary failures and transport-domain failures.

Recommendations:

- Use `HRESULT` for interface activation and contract-level failures (invalid args, unavailable interfaces, initialization failure)
- Use structured service response payloads for transport-domain command/config failures where a detailed reason helps the caller recover
- Keep error codes stable and documented once you expose them to external developers
- Include actionable, non-sensitive text in error messages
- Do not leak internal-only state or secrets in failure paths

Reference examples:

- [MidiServiceConfigResponse.idl](https://github.com/microsoft/MIDI/blob/main/src/in-box/Client/WinRT/core/MidiServiceConfigResponse.idl)
- [basic_loopback_transport_error_codes.h](https://github.com/microsoft/MIDI/blob/main/src/in-box/Transport/BasicLoopbackMidiTransport/basic_loopback_transport_error_codes.h)

## Lifecycle state model

Define and test an explicit lifecycle model for each major transport component.

Typical service flow for transport components:

1. COM activation of transport root object
2. Interface activation through `IMidiTransport::Activate`
3. `Initialize` for endpoint/configuration managers and data-path objects
4. Runtime operation with config updates and command processing
5. `Shutdown` and resource teardown

Recommendations:

- Make repeated `Initialize`/`Shutdown` calls safe and predictable
- Reject out-of-order operations with clear errors
- Ensure partial initialization failures unwind cleanly
- Keep ownership/lifetime rules obvious between root transport, managers, and workers

Reference:

- [WindowsMidiServices.idl](https://github.com/microsoft/MIDI/blob/main/src/in-box/idl/WindowsMidiServices.idl)

## Sleep, hibernate and resume

When a PC sleeps or hibernates, devices can be unplugged, network links drop, and Bluetooth connections end. Apps often stay open the whole time. If your transport needs to know about this, implement the optional `IMidiSystemPowerEventSink` interface on the same object that implements `IMidiEndpointManager`. The service asks for it with `QueryInterface`. If you don't implement it, the service never calls you, and nothing else changes.

The service sends three events:

| Event | When | What to do |
|---|---|---|
| `MidiSystemPowerEvent_Suspending` | The PC is about to sleep or hibernate. | Quick work only, and finish before `deadlineMilliseconds` (about one second). Send goodbyes, stop advertising, empty queues. Don't wait for a reply from the network. The service won't hold up sleep for you. |
| `MidiSystemPowerEvent_Resumed` | The PC is running again. Devices may still be arriving. | Return right away and do the work on your own thread. Check which devices or sessions are still there, and reconnect. |
| `MidiSystemPowerEvent_ResumeSettled` | About 10 seconds after `Resumed`. | Retry anything that wasn't ready the first time. |

Things to know:

- **An event can be missed, or arrive twice.** The service also checks how long the PC was asleep, so it can send `Resumed` even when Windows didn't tell it about the sleep. That `Resumed` has `MidiSystemPowerEventFlags_Detected` set. If no `Suspending` came first, `MidiSystemPowerEventFlags_NoMatchingSuspend` is set, so expect connections that ended without a goodbye. Make each handler safe to run twice.
- **Match a resume to its suspend with the sequence number.** A `Suspending` and the `Resumed` and `ResumeSettled` after it share one number.
- **Leave working things alone.** Don't remove an endpoint whose device is still there, and don't close an app's connection unless the device or remote session behind it is really gone. Apps should see a resume only as the endpoints that actually came or went.
- **Don't leave an endpoint that can't carry data.** If a connection can't survive the sleep, as with a network session, remove its endpoint before sleep and create it again once the connection is back. An app that starts right after resume would otherwise find an endpoint that doesn't work.
- Calls come one at a time for your plugin, and never overlap `Initialize` or `Shutdown`. The return value is logged and otherwise ignored. Never let an exception leave the call.

Network transports should send their protocol's goodbye on `Suspending` (for Network MIDI 2.0, a Bye with reason Power Down), remove the session endpoints, and stop advertising. On `Resumed`, wait for a network address, advertise again and reconnect. Create the endpoints again once the sessions are up.

## Stability guidance

Transport plugins run in-proc with `midisrv`, so failures can impact the entire MIDI stack on the machine.

Minimum stability bar:

- No exception leakage across COM boundaries
- No deadlocks in callbacks, worker shutdown, or endpoint teardown
- No unbounded blocking on the service main/control paths
- No memory/resource leaks (handles, threads, COM refs, sockets, watchers)
- Predictable shutdown and restart behavior

Recommended patterns:

- Catch all exceptions at API boundaries and convert to `HRESULT` or structured response
- Use dedicated worker queues/threads for transport operations that can block
- Keep lock scopes short and avoid lock inversion between callback and control paths
- Support idempotent cleanup: calling `Initialize` and `Shutdown` more than once, or out of order, must be safe

## Framework and language choices

The in-box transports use ATL COM, which is consistent with other similar Windows components.

You are not required to use ATL specifically, but your implementation should produce high-quality native COM components with predictable lifetime and threading behavior.

Recommendations:

- Prefer native languages and deterministic resource management
- Avoid managed runtimes or garbage-collected environments in this in-proc service plugin path
- Avoid anything that significantly increases `midisrv` memory footprint or introduces non-deterministic pauses

## Pattern for user intervention and approval

For scenarios where user approval is required (for example, Network MIDI 2.0 remote client approval), use a split-control pattern:

1. Transport reports pending state and required context
2. A trusted app/tool surfaces the decision to the user
3. App/tool sends an explicit approve/deny command back through service config APIs
4. Transport updates policy/state and returns structured result

This keeps policy decisions outside the service UI surface while preserving a service-controlled source of truth.

References:

- [Network setup tool approval flow](https://github.com/microsoft/MIDI/blob/main/src/in-box/user-tools/network-midi-setup/MainWindowActions.cpp)
- [Network transport manager command/config flow](https://github.com/microsoft/MIDI/blob/main/src/in-box/Client/WinRT/core/MidiNetworkTransportManager.cpp)
- [Network approval config type](https://github.com/microsoft/MIDI/blob/main/src/in-box/Client/WinRT/core/MidiNetworkRemoteClientApprovalConfig.idl)

## Diagnostics and supportability

Plan diagnostics early so production issues can be triaged without code changes.

Recommendations:

- Use structured logging with stable event names and fields for lifecycle, connection, and configuration events
- Include identifiers useful for support, such as transport ID, endpoint ID, device/port names, and operation/result codes
- Include correlation IDs or operation IDs for multi-step workflows
- Log enough context to reproduce failures without logging sensitive or high-volume payloads

Important data-handling guidance:

- Microsoft does not log actual customer MIDI message payload data in production for privacy and performance reasons
- Device names, endpoint names, and port metadata are generally acceptable when needed for diagnostics
- Third-party plugin authors should follow the same principle and avoid payload logging by default

## WinRT Service Transport Config Manager example

The WinRT API provides a straightforward way to send custom transport JSON, invoke command verbs, and query capabilities.

Key API surface:

- [IMidiServiceTransportPluginConfig](https://github.com/microsoft/MIDI/blob/main/src/in-box/Client/WinRT/core/IMidiServiceTransportPluginConfig.idl)
- [MidiServiceTransportPluginConfigManager](https://github.com/microsoft/MIDI/blob/main/src/in-box/Client/WinRT/core/MidiServiceTransportPluginConfigManager.idl)
- [MidiServiceTransportCommand](https://github.com/microsoft/MIDI/blob/main/src/in-box/Client/WinRT/core/MidiServiceTransportCommand.idl)
- [MidiServiceTransportCommonCommands](https://github.com/microsoft/MIDI/blob/main/src/in-box/Client/WinRT/core/MidiServiceTransportCommonCommands.idl)
- [MidiServiceConfigResponse](https://github.com/microsoft/MIDI/blob/main/src/in-box/Client/WinRT/core/MidiServiceConfigResponse.idl)

Example (C++/WinRT):

```cpp
using namespace winrt;
using namespace Windows::Data::Json;
using namespace Windows::Devices::Midi2::ServiceConfig;

void ConfigureTransport(guid transportId)
{
    JsonObject update;
    update.Insert(L"action", JsonValue::CreateStringValue(L"refresh"));
    update.Insert(L"reason", JsonValue::CreateStringValue(L"user-request"));

    auto response = MidiServiceTransportPluginConfigManager::SendUpdate(transportId, update);

    if (response.Status() == MidiServiceConfigResponseStatus::Success)
    {
        // Transport-defined JSON payload
        auto result = response.ResponseJson();
    }
    else
    {
        auto serviceCode = response.ServiceErrorCode();
        auto serviceMessage = response.ServiceErrorMessage();
        // Log/report serviceCode + serviceMessage
    }

    // Query a single capability key
    bool supportsFeatureX = MidiServiceTransportPluginConfigManager::QueryCapability(
        transportId,
        L"supportsFeatureX");

    // Query all capability flags
    auto allCaps = MidiServiceTransportPluginConfigManager::QueryAllCapabilities(transportId);

    // Send a command verb
    MidiServiceTransportCommand cmd(transportId);
    cmd.Verb(MidiServiceTransportCommonCommands::QueryCapabilities());

    auto cmdResponse = MidiServiceTransportPluginConfigManager::SendCommand(cmd);
}
```

For real usage examples in this repo, see:

- [Transport config manager implementation](https://github.com/microsoft/MIDI/blob/main/src/in-box/Client/WinRT/core/MidiServiceTransportPluginConfigManager.cpp)
- [Basic Loopback runtime config/update usage](https://github.com/microsoft/MIDI/blob/main/src/in-box/Client/WinRT/core/MidiBasicLoopbackManager.cpp)
- [Network transport command usage](https://github.com/microsoft/MIDI/blob/main/src/in-box/Client/WinRT/core/MidiNetworkTransportManager.cpp)

## Existing transport examples in this repo

These built-in transports are good reference points when creating your own COM transport plugin:

- [UdpNetworkMidi2Transport](https://github.com/microsoft/MIDI/tree/main/src/in-box/Transport/UdpNetworkMidi2Transport)
- [KSTransport](https://github.com/microsoft/MIDI/tree/main/src/in-box/Transport/KSTransport)
- [BasicLoopbackMidiTransport](https://github.com/microsoft/MIDI/tree/main/src/in-box/Transport/BasicLoopbackMidiTransport)
- [LoopbackMidiTransport](https://github.com/microsoft/MIDI/tree/main/src/in-box/Transport/LoopbackMidiTransport)

These examples show how to structure COM activation, endpoint/config managers, metadata reporting, and transport lifecycle behavior.

The Network MIDI 2.0 transport shows how to interact with an external data source/destination and protocol from user mode. The KS Transport interacts with the kernel mode UMP driver. Basic Loopback and Loopback show implementing a transport which simply routes messages internally, without any external hooks or protocol involved.

> When you look at the example code, you may find `if` statements that include a flag check with a name like `FeatureServicing_XYZ`. Those are for internal Windows CFR rollouts. In the public repo, those all resolve to `true`. Internally, there are more checks for feature enablement. Over time, the `else` branch of those checks gets pruned from the source.

## Final checklist

Before shipping a third-party transport plugin, verify:

- CLSID equals transport Id in your plugin model
- COM registration is correct and points to your installed DLL
- Transport plugin registry entry exists with valid `CLSID`
- Plugin can initialize under service context without user profile assumptions
- Endpoint manager and config manager handle malformed input safely
- No unhandled exceptions cross COM boundaries
- Shutdown is clean and repeatable
- Sleep, hibernate and resume are handled, if your connections can't survive them (see [Sleep, hibernate and resume](#sleep-hibernate-and-resume))
- UMP path is validated and tested for high-throughput/low-latency use
