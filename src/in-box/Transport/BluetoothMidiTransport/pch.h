// Copyright (c) Microsoft Corporation. All rights reserved.

#pragma once

#ifndef STRICT
#define STRICT
#endif

#include <windows.h>

#include <mmdeviceapi.h>        // mostly for E_NOTFOUND
#include <hstring.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Enumeration.h>

// windows.h defines GetObject to GetObjectW, and the projection below picks that up and renames
// IJsonValue::GetObject, which hides it from every caller. It has to be off here rather than
// later, because include guards make a later undef a no-op. ATL still expects the macro, so it
// is put back straight after and removed for good once ATL has been included.
#undef GetObject
#include <winrt/Windows.Data.Json.h>
#define GetObject GetObjectW

#include <winrt/Windows.Storage.Streams.h>

#include <winrt/windows.devices.bluetooth.h>
#include <winrt/windows.devices.bluetooth.advertisement.h>
#include <winrt/windows.devices.bluetooth.genericattributeprofile.h>

namespace json = ::winrt::Windows::Data::Json;
namespace enumeration = ::winrt::Windows::Devices::Enumeration;
namespace foundation = ::winrt::Windows::Foundation;
namespace bt = ::winrt::Windows::Devices::Bluetooth;
namespace gatt = ::winrt::Windows::Devices::Bluetooth::GenericAttributeProfile;

#include <assert.h>
#include <devioctl.h>
#include <wrl\implements.h>
#include <wrl\module.h>
#include <wrl\event.h>
//#include <ks.h>
//#include <ksmedia.h>
#include <avrt.h>
// Must precede the other wil headers: without it WIL cannot identify winrt::hresult_error
// and fail fasts instead of logging, turning every catch site into a process crash.
#include <wil\cppwinrt.h>
#include <wil\com.h>
#include <wil\resource.h>
#include <wil\result_macros.h>
#include <wil\tracelogging.h>
#include <ppltasks.h>

#include <SDKDDKVer.h>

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
#include "midi_timestamp.h"

#include <winrt/Windows.Data.Json.h>
namespace json = ::winrt::Windows::Data::Json;

// ATL has been included by now, so the macro has done its last useful job
#undef GetObject


// AbstractionUtilities
#include "wstring_util.h"
namespace internal = ::WindowsMidiServicesInternal;

#include "MidiDefs.h"
#include "WindowsMidiServices.h"
#include "WindowsMidiServices_i.c"

#include "json_defs.h"
#include "json_helpers.h"
#include "json_transport_command_helper.h"
#include "swd_helpers.h"
#include "resource_util.h"

#include "MidiEndpointMatchCriteria.h"
#include "MidiEndpointCustomProperties.h"
#include "MidiEndpointCustomPropertiesCache.h"

// also brings in midi_group_terminal_blocks.h
#include "MidiEndpointNameTable.h"

#include "MidiXProc.h"

#include "Midi2BluetoothMidiTransport_i.c"
#include "Midi2BluetoothMidiTransport.h"

#include "dllmain.h"


// subset of boost is installed via vcpkg https://vcpkg.io/en/package/boost-circular-buffer.html
//#include "boost/circular_buffer.hpp"

#include "transport_defs.h"
#include "bluetooth_json_defs.h"
#include "bluetooth_transport_error_codes.h"

#include <algorithm>
#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

// libmidi2 calls sprintf in a display helper this transport never uses
#pragma warning(push)
#pragma warning(disable: 4996)
#include <libmidi2/bytestreamToUMP.h>
#include <libmidi2/umpToBytestream.h>
#pragma warning(pop)

#include "midi_ble_utilities.h"
#include "midi_ble_midi1_codec.h"
#include "midi_ble_incoming_smoothing.h"
#include "midi_ble_jr.h"
#include "midi_ble_stream_responder.h"
#include "midi_ble_worker_wakeup.h"
#include "midi_ble_power_events.h"

#include "Feature_Servicing_MIDI2SystemPowerEvents.h"
#include "Feature_Servicing_MIDI2BluetoothMidiConformance.h"

class CMidi2BluetoothMidiEndpointManager;
class CMidi2BluetoothMidiConfigurationManager;

#include "MidiBleConnection.h"
#include "MidiBlePeripheral.h"

#include "TransportState.h"

#include "Midi2.BluetoothMidiTransport.h"
#include "Midi2.BluetoothMidiBidi.h"
#include "Midi2.BluetoothMidiEndpointManager.h"
#include "Midi2.BluetoothMidiConfigurationManager.h"
#include "Midi2.BluetoothMidiPluginMetadataProvider.h"

