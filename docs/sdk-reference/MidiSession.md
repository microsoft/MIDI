---
layout: sdk_reference_page
title: MidiSession
namespace: Windows.Devices.Midi2
type: runtimeclass
implements: Windows.Foundation.IClosable, Windows.Foundation.IStringable
description: The first class you will create when connecting to an endpoint
---

You need a session before you can connect to an endpoint.

An application can have as many sessions open as it needs. For example, it might open one session for each open project, or a browser might open one for each tab. The connections you open through a session last only as long as the session does.

## Properties

| Property | Description |
| -------- | ----------- |
| `SessionId`  | A GUID that identifies the session. The API creates it for you |
| `Name` | The session's name. The API shortens names longer than 96 UTF-16 code units. Read this property to see the name in use |
| `IsOpen` | True if this session is open and ready to use |
| `Connections` | A map of every connection created through this session. The key is each connection's `ConnectionId`. Calling `DisconnectEndpointConnection` removes the connection from the map |

## Static Methods

| Static Method | Description |
| ------------- | ----------- |
| `Create(sessionName)` | Returns a new session, or null if the session couldn't start. Tools that list sessions show the name, so pick one that tells people which application it belongs to |

## Methods

| Method | Description |
| ------ | ----------- |
| `CreateEndpointConnection(endpointDeviceId)` | Creates a connection with the default settings. The connection isn't open yet. Attach your event handlers, then call `Open()` and check its result |
| `CreateEndpointConnection(endpointDeviceId, settings)` | The same, using the [`MidiEndpointConnectionSettings`]({{ site.baseurl }}/sdk-reference/MidiEndpointConnectionSettings/) you pass in. Null selects the defaults |
| `DisconnectEndpointConnection(endpointConnectionId)` | Closes the connection, removes it from `Connections`, and stops watching it for automatic reconnection. Does nothing if the id isn't in the map |
| `UpdateName(newName)` | Removes leading and trailing spaces and asks the MIDI service to change the session's name. Returns true if the name changed successfully, or false if the update failed |
| `Close()` | (From `IClosable`) Closes the session and every connection opened through it |

Both `CreateEndpointConnection` overloads return null if the connection can't be created, for example if the endpoint id is invalid or the endpoint is no longer present.

To close one connection, pass its `ConnectionId` to `DisconnectEndpointConnection`, not its `ConnectedEndpointDeviceId`. The session implements `IClosable` (`IDisposable` in C#), but `MidiEndpointConnection` doesn't. In C#, use a `using` statement for the session.

### Samples

C#
```cs
using (var session = MidiSession.Create("API Sample Session"))
{
    ...
}
```

C++/WinRT

Pass the session name as a wide string, such as `L"API Sample Session"`. Check the result for null before using the session.

```cpp
// Initialize the WinRT apartment and the WinRT API runtime first.
// The samples show how.

auto session = winrt::Windows::Devices::Midi2::MidiSession::Create(L"API Sample Session");
if (session)
{
    // Create and use endpoint connections here.
    session.Close();
}
```