// Copyright (c) Microsoft Corporation. All rights reserved.

#pragma once

#ifndef STRICT
#define STRICT
#endif

// before windows.h, which otherwise brings in the older winsock.h that winsock2.h cannot follow
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mmdeviceapi.h>        // mostly for E_NOTFOUND
#include <hstring.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Storage.Streams.h>

// the host and client sockets, and the network adapters they run on
#include <winrt/windows.networking.connectivity.h>
#include <winrt/windows.networking.sockets.h>
#include <winrt/windows.networking.h>

namespace json = ::winrt::Windows::Data::Json;
namespace enumeration = ::winrt::Windows::Devices::Enumeration;
namespace foundation = ::winrt::Windows::Foundation;


#include <assert.h>
#include <devioctl.h>
#include <wrl\implements.h>
#include <wrl\module.h>
#include <wrl\event.h>
//#include <ks.h>
//#include <ksmedia.h>
#include <avrt.h>
// Must precede the other wil headers. Without it WIL cannot identify a winrt::hresult_error,
// reports it as ERROR_UNHANDLED_EXCEPTION and FAIL FASTS, so every CATCH_LOG around a WinRT
// call becomes a service crash rather than a logged error.
#include <wil\cppwinrt.h>
#include <wil\com.h>
#include <wil\resource.h>
#include <wil\result_macros.h>
#include <wil\tracelogging.h>
#include <ppltasks.h>

#include <SDKDDKVer.h>

#include <atomic>
#include <thread>
#include <stop_token>
#include <mutex>
#include <condition_variable>

#define _ATL_APARTMENT_THREADED
#define _ATL_NO_AUTOMATIC_NAMESPACE
#define _ATL_CSTRING_EXPLICIT_CONSTRUCTORS // some CString constructors will be explicit
#define ATL_NO_ASSERT_ON_DESTROY_NONEXISTENT_WINDOW

#include <codecvt>


#include "resource.h"
#include <atlbase.h>
#include <atlcom.h>
#include <atlctl.h>
#include <atlcoll.h>
#include <atlsync.h>

#include <winmeta.h>
#include <TraceLoggingProvider.h>

#include "SWDevice.h"
#include <initguid.h>
#include "setupapi.h"
//#include "Devpkey.h"

#include "strsafe.h"
#include "wstring_util.h"
#include "hstring_util.h"
#include "ump_helpers.h"
#include "midi_ump_message_defs.h"
#include "midi_timestamp.h"
#include "midi_group_terminal_blocks.h"
#include "MidiEndpointNameTable.h"

#undef GetObject
#include <winrt/Windows.Data.Json.h>
namespace json = ::winrt::Windows::Data::Json;


// AbstractionUtilities
#include "wstring_util.h"
namespace internal = ::WindowsMidiServicesInternal;

#include "MidiDefs.h"
#include "WindowsMidiServices.h"
#include "WindowsMidiServices_i.c"

#include "json_defs.h"
#include "json_helpers.h"
#include "swd_helpers.h"
#include "resource_util.h"
#include "json_transport_command_helper.h"

#include "MidiXProc.h"

#include "Midi2NetworkMidiTransport_i.c"
#include "Midi2NetworkMidiTransport.h"

#include "dllmain.h"


// subset of boost is installed via vcpkg https://vcpkg.io/en/package/boost-circular-buffer.html
#include "boost/circular_buffer.hpp"

#include "net2udp_transport_defs.h"
#include "network_json_defs.h"
#include "network_notification_defs.h"
#include "network_transport_error_codes.h"
#include "MidiSequenceNumber.h"

// The adapters a host can be limited to, shared with the SDK and the setup app
#include "midi_network_adapters.h"

// Which of a remote's addresses a client tries, shared with the RTP-MIDI transport
#include "midi_network_addresses.h"

// The send speed limit, shared with the RTP-MIDI transport
#include "midi_send_pacer.h"
#include "midi_send_backlog_pruner.h"

#include <deque>

class CMidi2NetworkMidiEndpointManager;
class CMidi2NetworkMidiConfigurationManager;
class MidiNetworkAdvertiser;
class MidiNetworkHost;
class MidiNetworkClient;
class MidiNetworkConnection;
struct MidiNetworkClientDefinition;
struct MidiNetworkHostDefinition;


#include "MidiNetworkMessages.h"

#include "ThreadpoolWork.h"
#include "MidiNetworkNotificationSignal.h"

#include "MidiNetworkCredentials.h"
#include "MidiNetworkRateLimiter.h"
#include "MidiNetworkRecentRefusals.h"
#include "MidiNetworkDataWriter.h"
#include "MidiNetworkInvitationState.h"
#include "MidiNetworkConnection.h"
#include "MidiNetworkHostConnection.h"
#include "MidiNetworkClientConnection.h"

#include "TransportState.h"

#include "MidiNetworkClient.h"
#include "MidiNetworkHost.h"

// DNS-SD registration, shared with the RTP-MIDI transport. Why it is not the WinRT registration
// is at the top of MidiNetworkAdvertiser.cpp.
#include "midi_dnssd_advertiser.h"

#include "MidiNetworkAdvertiser.h"

// Shared with the SDK. Windows.Devices.Enumeration is not used for discovery because its
// DNS-SD watcher never reports a service going away. See the header for the measurements.
#include "midi_dnssd_browser.h"

// Repeats the DNS client's announcements of this PC's hosts, which it gets wrong. The reasons are
// in MidiNetworkAdvertiser.cpp.
#include "midi_dnssd_announcer.h"


#include "Midi2.NetworkMidiTransport.h"
#include "Midi2.NetworkMidiBidi.h"
#include "Midi2.NetworkMidiEndpointManager.h"
#include "Midi2.NetworkMidiConfigurationManager.h"
#include "Midi2.NetworkMidiPluginMetadataProvider.h"

