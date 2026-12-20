// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <Devpropdef.h>


#define MIDI_TRACE_EVENT_ERROR                      "Midi.Error"
#define MIDI_TRACE_EVENT_WARNING                    "Midi.Warning"
#define MIDI_TRACE_EVENT_INFO                       "Midi.Info"
#define MIDI_TRACE_EVENT_VERBOSE                    "Midi.Verbose"
#define MIDI_TRACE_EVENT_METRICS                    "Midi.Metrics"


#define MIDI_TRACE_EVENT_MESSAGE_FIELD              "Message"
#define MIDI_TRACE_EVENT_LOCATION_FIELD             "Location"
#define MIDI_TRACE_EVENT_HRESULT_FIELD              "HResult"
#define MIDI_TRACE_EVENT_INTERFACE_FIELD            "Interface"

#define MIDI_TRACE_EVENT_MESSAGE_TIMESTAMP_FIELD    "Midi Timestamp"
#define MIDI_TRACE_EVENT_MESSAGE_DATA_FIELD         "Midi Data"
#define MIDI_TRACE_EVENT_MIDI_WORD0_FIELD           "Midi Word 0"


#define MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD        "Endpoint Device Interface Id (SWD)"
#define MIDI_TRACE_EVENT_DEVICE_INSTANCE_ID_FIELD   "Device Instance Id"

#define MAXIMUM_SESSION_NAME_CHARACTER_COUNT        96
#define MAXIMUM_JSON_SIZE                            (64 * 1024)


#define INVALID_GROUP_INDEX 0xFF
#define IS_VALID_GROUP_INDEX(Context) ((INT)Context >= 0 && Context <= 15)

#ifndef PAGE_SIZE
#define PAGE_SIZE 0x1000
#endif

// smallest UMP is 4 bytes, smallest bytestream is 1 byte (clock, etc.)
#define MINIMUM_LOOPED_DATASIZE 1

// UMP 128 is 16 bytes, this holds 171 of them,
// and aligns to the largest supported 2048 bytestream sysex
// converted to ump.
#define MAXIMUM_LOOPED_UMP_DATASIZE 2736

// Libmidi2 chunks UMP to bytestream sysex messages with a max size of 20 bytes
// per message
#define MAXIMUM_LIBMIDI2_BYTESTREAM_DATASIZE 20

// maximum buffer size is 0x100 pages.
#define MAXIMUM_LOOPED_BUFFER_SIZE (PAGE_SIZE * 0x100)
static_assert(    MAXIMUM_LOOPED_BUFFER_SIZE < ULONG_MAX/2, "The maximum looped buffer size may not exceed 1/2 MAX_ULONG");

// speed of a standard MIDI 1.0 connection. Used in the SDK, and will be used in
// transforms or service in the future when we introduce optional throttling
#define MIDI_1_STANDARD_BITS_PER_SECOND 31250
// this is /10 and not /8 because MIDI 1 standard was 8-n-1, or 10 bits per byte
#define MIDI_1_STANDARD_BYTES_PER_SECOND (MIDI_1_STANDARD_BITS_PER_SECOND / 10)

// largest supported bytestream is 2048
// TODO: revisit this, possibly have wdmaud2 chunk down large sysex messages to
// something more manageable
#define MAXIMUM_LOOPED_BYTESTREAM_DATASIZE 2048

#define MIDI_TIMESTAMP_SEND_IMMEDIATELY 0

// we can't let the memory usage run away. This many messages is a 
// lot, and performance will suffer above 5000 or so. This number is
// used by the scheduler and then also by the client API
#define MIDI_OUTGOING_MESSAGE_QUEUE_MAX_MESSAGE_COUNT 10000

// Remove with KIR Feature_Servicing_MIDI2SchedulerMaxSecondsAlignment.
#define MIDI_OUTGOING_MESSAGE_QUEUE_MAX_FUTURE_SCHEDULING_SECONDS (60 * 5)

// The WinRT client and the scheduler use the same limit. Five minutes is far
// too generous. Twenty seconds is enough time to schedule messages ahead.
#define MIDI_CLIENT_OUTGOING_MESSAGE_QUEUE_MAX_FUTURE_SCHEDULING_SECONDS 20

#define MIDI_PROTOCOL_MANAGER_ENDPOINT_CREATION_CONTEXT (LONGLONG)3263827


#define MIDI_MAX_UMP_ENDPOINT_NAME_BYTE_COUNT                           98 // utf-8 byte count
#define MIDI_MAX_UMP_PRODUCT_INSTANCE_ID_BYTE_COUNT                     42
#define MIDI_MAX_UMP_FUNCTION_BLOCK_NAME_BYTE_COUNT                     91  // utf-8 byte count
#define MIDI_MAX_UMP_ENDPOINT_UNIQUE_ID_CHARACTER_COUNT                 MIDI_MAX_UMP_PRODUCT_INSTANCE_ID_BYTE_COUNT     // technically, anything under 126 characters is fine

//
// Registry keys for Drivers32 control and configuration
//
#define MIDI_DRIVERS32_REG_KEY                          L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Drivers32"
#define MIDI_DRIVERS32_WOW_REG_KEY                      L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows NT\\CurrentVersion\\Drivers32"
#define MIDI_USE_LEGACY_REG_KEY                         L"UseLegacyMidi"

#define MIDI_USE_MIDISRV 0
#define MIDI_USE_LEGACY 1
#define MIDI_USE_HYBRID_LEGACY 2

//
// Registry keys for global configuration. The settings app can write to some of these, so including in MidiDefs
// Everything is under HKLM
//
#define MIDI_ROOT_REG_KEY                               L"Software\\Microsoft\\Windows MIDI Services"

// DWORD value. 0 to not use MMCSS. > 0 to use it. This is used in the midixproc project
// HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows MIDI Services\UseMMCSS (DWORD)
#define MIDI_USE_MMCSS_REG_VALUE                        L"UseMMCSS"
#define MIDI_USE_MMCSS_REG_DEFAULT_VALUE                0x00000000


#define MIDI_CONFIG_FILE_REG_VALUE                      L"CurrentConfig"

// if value > 0, then endpoint discovery and protocol negotiation are enabled
// HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows MIDI Services\Midi2DiscoveryEnabled (DWORD)
#define MIDI_DISCOVERY_ENABLED_REG_VALUE                L"Midi2DiscoveryEnabled"
#define MIDI_DISCOVERY_ENABLED_REG_DEFAULT_VALUE        0x00000001

// this is the amount of time we allocate to discovery across all native UMP format MIDI 2 devices. Needs to fit within uint16_t
#define MIDI_DISCOVERY_TIMEOUT_REG_VALUE                L"Midi2DiscoveryTimeoutMS"

#define MIDI_DISCOVERY_TIMEOUT_DEFAULT_VALUE            5000
#define MIDI_DISCOVERY_TIMEOUT_MINIMUM_VALUE            500
#define MIDI_DISCOVERY_TIMEOUT_MAXIMUM_VALUE            50000

#define MIDI_ROOT_APP_SDK_REG_KEY                       MIDI_ROOT_REG_KEY L"\\Desktop App SDK Runtime"
#define MIDI_APP_SDK_INSTALLED_REG_VALUE                L"Installed"

#define MIDI_ROOT_TRANSPORT_PLUGINS_REG_KEY             MIDI_ROOT_REG_KEY L"\\Transport Plugins"
#define MIDI_ROOT_ENDPOINT_PROCESSING_PLUGINS_REG_KEY   MIDI_ROOT_REG_KEY L"\\Message Processing Plugins"
#define MIDI_PLUGIN_ENABLED_REG_VALUE                   L"Enabled"
#define MIDI_PLUGIN_CLSID_REG_VALUE                     L"CLSID"

// we force this root so the service can't be told to open some other random file on the system
// note that this is a restricted folder. The installer has to create this folder for us and
// give rights to the users in the system so the service *and* the non-admin setup applications
// can read/write there.
#define MIDI_CONFIG_FILE_FOLDER L"%ALLUSERSPROFILE%\\Microsoft\\MIDI\\"

// what a tool registers when this PC has no configuration file at all
#define MIDI_CONFIG_FILE_DEFAULT_NAME L"WindowsMidiServices.midiconfig.json"

//
// SendMidiMessage HRESULT codes (these are not exposed through the API, and are just internal)
//

#define HR_S_MIDI_SENDMSG_IMMEDIATE                 MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_WINDOWS, 0x601)
#define HR_S_MIDI_SENDMSG_SCHEDULED                 MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_WINDOWS, 0x602)
#define HR_S_MIDI_SENDMSG_SYSEX_PARKED              MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_WINDOWS, 0x603)

#define HR_E_MIDI_SENDMSG_BUFFER_FULL               MAKE_HRESULT(SEVERITY_ERROR,   FACILITY_WINDOWS, 0x620)
#define HR_E_MIDI_SENDMSG_SCHEDULER_QUEUE_FULL      MAKE_HRESULT(SEVERITY_ERROR,   FACILITY_WINDOWS, 0x621)
#define HR_E_MIDI_SENDMSG_INVALID_MESSAGE           MAKE_HRESULT(SEVERITY_ERROR,   FACILITY_WINDOWS, 0x622)
#define HR_E_MIDI_SENDMSG_TOO_FAR_INTO_FUTURE       MAKE_HRESULT(SEVERITY_ERROR,   FACILITY_WINDOWS, 0x623)
// the SendMidiMessage function can also return E_FAIL


//
// Defining new interface categories
//
#define STRING_DEVINTERFACE_UNIVERSALMIDIPACKET_INPUT L"{AE174174-6396-4DEE-AC9E-1E9C6F403230}"
DEFINE_GUID(DEVINTERFACE_UNIVERSALMIDIPACKET_INPUT, 0xae174174, 0x6396, 0x4dee, 0xac, 0x9e, 0x1e, 0x9c, 0x6f, 0x40, 0x32, 0x30);

#define STRING_DEVINTERFACE_UNIVERSALMIDIPACKET_OUTPUT L"{3705DC2B-17A7-4452-98CE-BF12C6F48A0B}"
DEFINE_GUID(DEVINTERFACE_UNIVERSALMIDIPACKET_OUTPUT, 0x3705dc2b, 0x17a7, 0x4452, 0x98, 0xce, 0xbf, 0x12, 0xc6, 0xf4, 0x8a, 0xb);

#define STRING_DEVINTERFACE_UNIVERSALMIDIPACKET_BIDI L"{E7CCE071-3C03-423f-88D3-F1045D02552B}"
DEFINE_GUID(DEVINTERFACE_UNIVERSALMIDIPACKET_BIDI, 0xe7cce071, 0x3c03, 0x423f, 0x88, 0xd3, 0xf1, 0x4, 0x5d, 0x2, 0x55, 0x2b);

//
// Defining common midi interface properties
//

// NOTE: Because these use GUID/PID format, they cannot be used in Windows.Devices.Enumeration AQS filter strings in WinRT
// We should probably create a .prodesc schema per these links, if they can even be applied to devices
//     https://learn.microsoft.com/en-us/windows/win32/properties/building-property-handlers-property-schemas
// and https://learn.microsoft.com/en-us/windows/win32/properties/propdesc-schema-entry

#define MIDI_STRING_PKEY_GUID L"{3F114A6A-11FA-4BD0-9D2C-6B7780CD80AD}"
#define MIDI_STRING_PKEY_PID_SEPARATOR L" "
#define DEFINE_MIDIDEVPROPKEY(k, i) DEFINE_DEVPROPKEY(k, 0x3f114a6a, 0x11fa, 0x4bd0, 0x9d, 0x2c, 0x6b, 0x77, 0x80, 0xcd, 0x80, 0xad, i)

// The single space before the index is important for these to 
// match the keys returned from Windows.Devices.Enumeration in the client API

// required so MidiSrv knows which transport layer to call into for any given endpoint
#define STRING_PKEY_MIDI_TransportLayer MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"1"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_TransportLayer, 1); // DEVPROP_TYPE_GUID

// Provided as a property for convenience. BLE, NET, USB, etc.
#define STRING_PKEY_MIDI_TransportCode MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"2"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_TransportCode, 2);     // DEVPROP_TYPE_STRING

// The data format that the connected device uses to talk to the transport layer
// For a MIDI 1 device, it is MIDI_NATIVEDATAFORMAT_BYTESTREAM
// For a MIDI 2 device, it is MIDI_NATIVEDATAFORMAT_UMP
#define STRING_PKEY_MIDI_NativeDataFormat MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"3"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_NativeDataFormat, 3);     // DEVPROP_TYPE_BYTE uint8_t


// True if the device supports multi-client. Especially in the case of app-to-app MIDI, there are times when an
// endpoint should be exclusive to the app that creates/opens it. There may be other cases where we know a
// transport shouldn't use multi-client for endpoints (this is up for discussion in the Network MIDI 2.0 Working Group, for example)
#define STRING_PKEY_MIDI_SupportsMulticlient MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"5"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_SupportsMulticlient, 5);     // DEVPROP_TYPE_BOOLEAN

// A bitmask of the data format(s) the transport layer can use to talk to the system
#define STRING_PKEY_MIDI_SupportedDataFormats MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"6"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_SupportedDataFormats, 6);     // DEVPROP_TYPE_UINT32

#define STRING_PKEY_MIDI_ManufacturerName MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"7"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_ManufacturerName, 7);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_GenerateIncomingTimestamp MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"10"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_GenerateIncomingTimestamp, 10);     // DEVPROP_TYPE_STRING


#define STRING_PKEY_MIDI_CustomPortAssignments MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"13"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_CustomPortAssignments, 16);     // DEVPROP_TYPE_BINARY containing an array of GroupCustomPortProperty

// this is the device-supplied name in the case of device-based transports
// we have a copy here because we may rewrite FriendlyName

// Transport-supplied Endpoint Name
#define STRING_PKEY_MIDI_EndpointName MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"14"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointName, 14);     // DEVPROP_TYPE_STRING

// Transport-supplied Endpoint Description
#define STRING_PKEY_MIDI_Description MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"15"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_Description, 15);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_CustomPortNumber MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"16"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_CustomPortNumber, 16);     // DEVPROP_TYPE_UINT32

#define STRING_PKEY_MIDI_ServiceAssignedPortNumber MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"17"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_ServiceAssignedPortNumber, 17);     // DEVPROP_TYPE_UINT32

#define STRING_PKEY_MIDI_PortAssignedGroupIndex MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"18"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_PortAssignedGroupIndex, 18);     // DEVPROP_TYPE_UINT32

// DRV_QUERYDEVICEINTERFACE compat for MIDI 1 ports. For KS and KSA, this will contain a string like
// \\?\usb#vid_0582&pid_02f6&mi_00#6&33c4bbd&0&0000#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\global
// \\?\bomebus#bomemidi#01#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\bomemidiout
// For other transports, the string is up to the transport itself.
#define STRING_PKEY_MIDI_DriverDeviceInterface MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"19"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_DriverDeviceInterface, 19);        // DEVPROP_TYPE_STRING

// USB / KS Properties ============================================================================
// Starts at 50

#define STRING_PKEY_MIDI_GroupTerminalBlocks MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"50"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_GroupTerminalBlocks, 50);     // DEVPROP_TYPE_BINARY

// 51 is currently unused

#define STRING_PKEY_MIDI_AssociatedUMP MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"52"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_AssociatedUMP, 52);     // DEVPROP_TYPE_STRING

// iSerialNumber for USB, but can be supplied by other endpoints as a config value or a value read from advertising
#define STRING_PKEY_MIDI_SerialNumber MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"53"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_SerialNumber, 53);     // DEVPROP_TYPE_STRING

// idVendor from the USB device. Used in some field-based lookups
#define STRING_PKEY_MIDI_UsbVID MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"54"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_UsbVID, 54);     // DEVPROP_TYPE_UINT16

// idProduct from the USB device. Used in some field-based lookups
#define STRING_PKEY_MIDI_UsbPID MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"55"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_UsbPID, 55);     // DEVPROP_TYPE_UINT16

#define STRING_PKEY_MIDI_KsComponentId MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"56"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_KsComponentId, 56);     // DEVPROP_TYPE_BINARY

// Major Known Endpoint Types =====================================================================
// Starts at 100

// Valid values are in MidiEndpointDevicePurposePropertyValue
#define STRING_PKEY_MIDI_EndpointDevicePurpose MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"100"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointDevicePurpose, 100);     // DEVPROP_TYPE_ uint32



// if this is true or missing, we add an endpoint metadata listener
//#define STRING_PKEY_MIDI_EndpointRequiresMetadataHandler MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"120"
//DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointRequiresMetadataHandler, 120);     // DEVPROP_TYPE_BOOLEAN

// In-protocol Endpoint Discovery status ===========================================================

// This is set to true when endpoint discovery has received all information, or has timed out.
#define STRING_PKEY_MIDI_EndpointDiscoveryProcessComplete MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"140"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointDiscoveryProcessComplete, 140);     // DEVPROP_TYPE_BOOLEAN



// In-protocol Endpoint information ================================================================
// Starts at 150

#define STRING_PKEY_MIDI_EndpointSupportsMidi2Protocol MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"150"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointSupportsMidi2Protocol, 150);     // DEVPROP_TYPE_BOOLEAN

#define STRING_PKEY_MIDI_EndpointSupportsMidi1Protocol MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"151"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointSupportsMidi1Protocol, 151);     // DEVPROP_TYPE_BOOLEAN

#define STRING_PKEY_MIDI_EndpointSupportsReceivingJRTimestamps MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"152"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointSupportsReceivingJRTimestamps, 152);     // DEVPROP_TYPE_BOOLEAN

#define STRING_PKEY_MIDI_EndpointSupportsSendingJRTimestamps MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"153"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointSupportsSendingJRTimestamps, 153);     // DEVPROP_TYPE_BOOLEAN

#define STRING_PKEY_MIDI_EndpointUmpVersionMajor MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"154"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointUmpVersionMajor, 154);     // DEVPROP_TYPE_BYTE

#define STRING_PKEY_MIDI_EndpointUmpVersionMinor MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"155"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointUmpVersionMinor, 155);     // DEVPROP_TYPE_BYTE

#define STRING_PKEY_MIDI_EndpointInformationLastUpdateTime MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"156"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointInformationLastUpdateTime, 156);     // DEVPROP_TYPE_FILETIME



// binary device information structure holding sysex id, device family id, sw revision, etc.
#define STRING_PKEY_MIDI_DeviceIdentity MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"160"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_DeviceIdentity, 160);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_DeviceIdentityLastUpdateTime MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"161"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_DeviceIdentityLastUpdateTime, 161);     // DEVPROP_TYPE_FILETIME


// In-protocol endpoint strings ================================================================
// Starts at 170

// name provided by the endpoint through endpoint discovery
// Note that it is supplied by protocol as utf8, and we need to convert to unicode
#define STRING_PKEY_MIDI_EndpointProvidedName MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"170"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointProvidedName, 170);     // DEVPROP_TYPE_STRING

// Product instance Id provided by the endpoint through endpoint discovery
// Note that it is supplied by protocol as utf8, and we need to convert to unicode
#define STRING_PKEY_MIDI_EndpointProvidedProductInstanceId MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"171"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointProvidedProductInstanceId, 171);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_EndpointProvidedNameLastUpdateTime MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"172"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointProvidedNameLastUpdateTime, 172);     // DEVPROP_TYPE_FILETIME

#define STRING_PKEY_MIDI_EndpointProvidedProductInstanceIdLastUpdateTime MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"173"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointProvidedProductInstanceIdLastUpdateTime, 173);     // DEVPROP_TYPE_FILETIME



// In-protocol Function Block information ================================================================
// starts at 180

// value provided during endpoint discovery. Need this to know when we receive all function block data
#define STRING_PKEY_MIDI_FunctionBlockDeclaredCount MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"180"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockDeclaredCount, 180);     // DEVPROP_TYPE_BYTE

// true if function blocks are static
#define STRING_PKEY_MIDI_FunctionBlocksAreStatic MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"182"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlocksAreStatic, 182);     // DEVPROP_TYPE_BOOLEAN

#define STRING_PKEY_MIDI_FunctionBlocksLastUpdateTime MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"183"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlocksLastUpdateTime, 183);     // DEVPROP_TYPE_FILETIME

// Actual Function Blocks ================================================================
// starts at 200
// 
// Went back and forth on storing these similar to how GTBs are stored vs discrete properties.
// in the end, the retrieval method of the two dictates the best way. It looks cumbersome here, but
// it works out in the end.
// 
// We store this way to make property change notifications make more sense, especially given that
// a consumer of the API can ask for an update of a single function block, or all function blocks. We
// have to take a runtime hit and retrieve the existing ones first, update, and then rewrite, or
// we queue updates for a few seconds until we're sure we have all of them (which complicates the
// process and introduces a delay), or we just treat each one as its own property.
// 
// There are a maximum of 32 function blocks, numbered 0-31
// For a looped example of how to ref these, see MidiEndpointDeviceInformation::GetAdditionalPropertiesList()

#define MIDI_MAX_FUNCTION_BLOCKS 32
#define MIDI_FUNCTION_BLOCK_PROPERTY_INDEX_START 200

#define STRING_PKEY_MIDI_FunctionBlock00 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"200"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock00, 200);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock01 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"201"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock01, 201);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock02 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"202"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock02, 202);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock03 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"203"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock03, 203);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock04 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"204"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock04, 204);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock05 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"205"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock05, 205);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock06 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"206"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock06, 206);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock07 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"207"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock07, 207);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock08 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"208"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock08, 208);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock09 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"209"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock09, 209);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock10 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"210"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock10, 210);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock11 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"211"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock11, 211);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock12 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"212"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock12, 212);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock13 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"213"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock13, 213);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock14 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"214"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock14, 214);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock15 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"215"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock15, 215);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock16 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"216"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock16, 216);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock17 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"217"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock17, 217);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock18 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"218"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock18, 218);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock19 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"219"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock19, 219);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock20 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"220"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock20, 220);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock21 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"221"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock21, 221);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock22 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"222"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock22, 222);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock23 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"223"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock23, 223);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock24 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"224"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock24, 224);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock25 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"225"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock25, 225);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock26 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"226"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock26, 226);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock27 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"227"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock27, 227);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock28 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"228"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock28, 228);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock29 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"229"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock29, 229);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock30 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"230"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock30, 230);     // DEVPROP_TYPE_BINARY

#define STRING_PKEY_MIDI_FunctionBlock31 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"231"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlock31, 231);     // DEVPROP_TYPE_BINARY


// Function Block Names start at 300
#define MIDI_FUNCTION_BLOCK_NAME_PROPERTY_INDEX_START 300

#define STRING_PKEY_MIDI_FunctionBlockName00 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"300"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName00, 300);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName01 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"301"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName01, 301);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName02 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"302"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName02, 302);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName03 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"303"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName03, 303);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName04 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"304"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName04, 304);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName05 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"305"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName05, 305);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName06 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"306"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName06, 306);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName07 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"307"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName07, 307);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName08 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"308"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName08, 308);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName09 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"309"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName09, 309);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName10 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"310"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName10, 310);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName11 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"311"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName11, 311);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName12 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"312"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName12, 312);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName13 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"313"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName13, 313);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName14 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"314"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName14, 314);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName15 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"315"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName15, 315);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName16 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"316"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName16, 316);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName17 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"317"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName17, 317);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName18 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"318"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName18, 318);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName19 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"319"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName19, 319);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName20 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"320"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName20, 320);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName21 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"321"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName21, 321);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName22 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"322"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName22, 322);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName23 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"323"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName23, 323);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName24 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"324"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName24, 324);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName25 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"325"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName25, 325);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName26 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"326"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName26, 326);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName27 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"327"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName27, 327);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName28 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"328"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName28, 328);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName29 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"329"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName29, 329);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName30 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"330"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName30, 330);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_FunctionBlockName31 MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"331"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_FunctionBlockName31, 331);     // DEVPROP_TYPE_STRING




// In-protocol Negotiated information ================================================================
// starts at 400

#define MIDI_PROP_CONFIGURED_PROTOCOL_MIDI1 (uint8_t)0x01
#define MIDI_PROP_CONFIGURED_PROTOCOL_MIDI2 (uint8_t)0x02

#define STRING_PKEY_MIDI_EndpointConfiguredProtocol MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"400"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointConfiguredProtocol, 400);     // DEVPROP_TYPE_BYTE


#define STRING_PKEY_MIDI_EndpointConfiguredToSendJRTimestamps MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"405"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointConfiguredToSendJRTimestamps, 405);     // DEVPROP_TYPE_BOOLEAN

#define STRING_PKEY_MIDI_EndpointConfiguredToReceiveJRTimestamps MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"406"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointConfiguredToReceiveJRTimestamps, 406);     // DEVPROP_TYPE_BOOLEAN

#define STRING_PKEY_MIDI_EndpointConfigurationLastUpdateTime MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"407"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_EndpointConfigurationLastUpdateTime, 407);     // DEVPROP_TYPE_FILETIME




// User-supplied metadata ==================================================================
// Starts at 500

#define STRING_PKEY_MIDI_CustomEndpointName MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"500"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_CustomEndpointName, 500);     // DEVPROP_TYPE_STRING

// large image of most any size. Mostly used just by the settings app
//#define STRING_PKEY_MIDI_CustomLargeImagePath MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"501"
//DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_CustomLargeImagePath, 501);     // DEVPROP_TYPE_STRING

// Image. Recommend SVG or PNG
#define STRING_PKEY_MIDI_CustomImagePath MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"502"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_CustomImagePath, 502);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_CustomDescription MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"503"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_CustomDescription, 503);     // DEVPROP_TYPE_STRING



// Capability properties which can impact which plugins we instantiate =======================
// This is only for things that endpoints or user may supply, not something with in-protocol discovery
// Starts at 600

// Requires note off translation (Mackie). Translate Note On with zero velocity (MIDI 1.0) to note off
#define STRING_PKEY_MIDI_RequiresNoteOffTranslation MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"610"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_RequiresNoteOffTranslation, 610);     // DEVPROP_TYPE_BOOLEAN

#define STRING_PKEY_MIDI_RecommendedCCAutomationIntervalMS MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"611"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_RecommendedCCAutomationIntervalMS, 611);     // DEVPROP_TYPE_INT

#define STRING_PKEY_MIDI_SupportsMidiPolyphonicExpression MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"612"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_SupportsMidiPolyphonicExpression, 612);     // DEVPROP_TYPE_BOOLEAN

// TODO: Add in the other properties like
// - Can receive MIDI clock
// - Can use MIDI clock start
// - Can use MIDI timecode
// - Default SysEx delay between messages
// These values would be set by the user in the settings app, and then used by DAWs instead of keeping their own metadata



// Additional metrics ========================================================================
// Starts at 800

// Calculated latency for sending a message to a device. 
// We may be able to calculate this using the jitter-reduction timestamps.
#define STRING_PKEY_MIDI_MidiOutCalculatedLatencyTicks MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"800"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_MidiOutCalculatedLatencyTicks, 800);     // DEVPROP_TYPE_UINT64

// user-supplied latency ticks for a device
#define STRING_PKEY_MIDI_MidiOutCustomLatencyTicks MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"801"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_MidiOutCustomLatencyTicks, 801);     // DEVPROP_TYPE_UINT64

// true if we should use the user-supplied latency instead of the calculated latency
#define STRING_PKEY_MIDI_MidiOutLatencyTicksUserOverride MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"802"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_MidiOutLatencyTicksUserOverride, 802);     // DEVPROP_TYPE_BOOL



#define STRING_PKEY_MIDI_IsMuted MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"825"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_IsMuted, 825);     // DEVPROP_TYPE_BOOL



// Additional Transport-specific properties ==================================================
// Starts at 900

#define STRING_PKEY_MIDI_TransportEndpointConfigId MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"900"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_TransportEndpointConfigId, 900);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_VirtualMidiEndpointAssociator MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"905"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_VirtualMidiEndpointAssociator, 905);     // DEVPROP_TYPE_STRING

// True while one or more applications are connected to the associated client-visible endpoint.
// Set on the device-side endpoint only, which is hidden from normal enumeration: putting it on
// the client endpoint would send a PnP change notification to every app watching public
// endpoints each time any app connected.
#define STRING_PKEY_MIDI_VirtualMidiClientEndpointInUse MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"906"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_VirtualMidiClientEndpointInUse, 906);     // DEVPROP_TYPE_BOOLEAN

// Set on a client-visible endpoint to name the endpoint that its in-use state is published to.
// Only the service can count connected applications, and only the transport knows which two
// endpoints are paired, so the transport records the destination here and the service writes it.
#define STRING_PKEY_MIDI_VirtualMidiInUseReportingTarget MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"907"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_VirtualMidiInUseReportingTarget, 907);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_NetworkMidiLastRemoteHostName MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"920"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_NetworkMidiLastRemoteHostName, 920);     // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_NetworkMidiLastRemotePort MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"921"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_NetworkMidiLastRemotePort, 921);        // DEVPROP_TYPE_STRING

#define STRING_PKEY_MIDI_DriverName MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"922"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_DriverName, 922);        // DEVPROP_TYPE_STRING

// Which side initiated the network session. The endpoint instance id no longer encodes this,
// because a device connecting in both roles is one device and must resolve to one endpoint.
#define STRING_PKEY_MIDI_NetworkMidiConnectionRole MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"923"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_NetworkMidiConnectionRole, 923);        // DEVPROP_TYPE_UINT32

#define MIDI_NETWORK_CONNECTION_ROLE_WINDOWS_IS_HOST                    ((uint32_t)0)
#define MIDI_NETWORK_CONNECTION_ROLE_WINDOWS_IS_CLIENT                  ((uint32_t)1)

// MIDI 1.0 Port Naming Properties  ==========================================================
// Starts at 950

// Removed because this was never actually written to, but was being read by clients getting incorrect data
//#define STRING_PKEY_MIDI_CreateMidi1PortsForEndpoint MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"950"
//DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_CreateMidi1PortsForEndpoint, 950);     // DEVPROP_TYPE_BOOLEAN

// Set by the transport. False when the MIDI 1.0 ports for this endpoint did not exist in Windows
// before Windows MIDI Services, so there is no older name to stay compatible with. Absent is
// treated as true, which keeps an un-updated transport behaving as it does today.
#define STRING_PKEY_MIDI_Midi1PortNamesHaveLegacyEquivalent MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"950"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_Midi1PortNamesHaveLegacyEquivalent, 950);   // DEVPROP_TYPE_BOOLEAN

// Set by the transport. What the device told us about its individual ports, which is what the
// Automatic naming style uses to decide whether renaming them earns its cost.
#define STRING_PKEY_MIDI_Midi1PortNameSourceFlags MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"951"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_Midi1PortNameSourceFlags, 951);            // DEVPROP_TYPE_UINT32

#define MIDI_MIDI1_PORT_NAME_SOURCE_NONE                    ((uint32_t)0x00000000)
#define MIDI_MIDI1_PORT_NAME_SOURCE_DEVICE_SUPPLIED         ((uint32_t)0x00000001)  // at least one port was named by the device
#define MIDI_MIDI1_PORT_NAME_SOURCE_ALL_PORTS_NAMED         ((uint32_t)0x00000002)
#define MIDI_MIDI1_PORT_NAME_SOURCE_NAMES_ARE_DISTINCT      ((uint32_t)0x00000004)
#define MIDI_MIDI1_PORT_NAME_SOURCE_NAMES_CONTAIN_DEVICE    ((uint32_t)0x00000008)

// Written by the service. Which unit of this model the endpoint is, zero-based, so zero is the one
// that keeps the plain name. The endpoint keeps this while it is unplugged, which is how a device
// gets its own number back instead of being given a new one every time it comes home.
#define STRING_PKEY_MIDI_NamingDuplicateDeviceIndex MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"952"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_NamingDuplicateDeviceIndex, 952);          // DEVPROP_TYPE_UINT32

// Bounds the search for a free number. Nobody has this many of one model, and an unbounded search
// over untrusted stored values is not something to leave lying around.
#define MIDI_MAX_DUPLICATE_DEVICE_INDEX                 ((uint32_t)255)

// Written by the service. The endpoint name before any duplicate marker was added. A claim on a
// number only counts for the name it was made against, so a device that renames itself gives it up.
#define STRING_PKEY_MIDI_NamingDuplicateDeviceBaseName MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"953"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_NamingDuplicateDeviceBaseName, 953);       // DEVPROP_TYPE_STRING

// Written by the service. Which physical device the claim belongs to, so several interfaces of one
// device share a number and a device that returns is recognized.
#define STRING_PKEY_MIDI_NamingDuplicateDeviceIdentity MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"954"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_NamingDuplicateDeviceIdentity, 954);       // DEVPROP_TYPE_STRING

// this is set at the parent endpoint level, and applies to all WinMM and WinRT MIDI 1.0 ports created from this endpoint
#define STRING_PKEY_MIDI_Midi1PortNamingSelection MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"955"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_Midi1PortNamingSelection, 955);        // DEVPROP_TYPE_UINT32 :  WindowsMidiServicesNamingLib::Midi1PortNameSelection enum

// this is the name table. We can have up to 32 created ports from a single endpoint
#define STRING_PKEY_MIDI_Midi1PortNameTable MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"960"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_Midi1PortNameTable, 960);              // DEVPROP_TYPE_BINARY : Midi1PortNameTable

// Written by a transport which wants the service to be able to rebuild its MIDI 1.0 port names.
// A duplicate marker has to be budgeted while a name is composed, because the composed name is
// capped, so the service cannot simply paste a marker onto a finished new style name. A transport
// which does not write this still gets its endpoint name and its WinMM-compatible port names
// marked, because those are not composed and not capped.
#define STRING_PKEY_MIDI_NamingPortNameInputs MIDI_STRING_PKEY_GUID MIDI_STRING_PKEY_PID_SEPARATOR L"961"
DEFINE_MIDIDEVPROPKEY(PKEY_MIDI_NamingPortNameInputs, 961);            // DEVPROP_TYPE_BINARY : Midi1PortNameInputTable



// Other Structures for properties =================================================================


// Identity of endpoints which Windows itself provides ============================================

// Microsoft's registered MMA manufacturer SysEx id. Three bytes, as the first one is zero.
#define MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE1          ((uint8_t)0x00)
#define MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE2          ((uint8_t)0x00)
#define MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE3          ((uint8_t)0x41)

// Device family. 14 bits, reported LSB first.
#define MIDI_DEVICE_FAMILY_WINDOWS_11                       ((uint16_t)11)

// Device family model numbers. 14 bits, reported LSB first, unique within the family above.
#define MIDI_DEVICE_FAMILY_MODEL_NUMBER_GM_SYNTH            ((uint16_t)1)
#define MIDI_DEVICE_FAMILY_MODEL_NUMBER_MIDI_KEYBOARD       ((uint16_t)2)

// The Windows MIDI Sound Module app. It reports this family, so its number is kept here where
// no other model can take it.
#define MIDI_DEVICE_FAMILY_MODEL_NUMBER_SOUND_MODULE        ((uint16_t)3)

// The Windows MIDI Sequencer app, when it asks a device for its program list over MIDI-CI.
#define MIDI_DEVICE_FAMILY_MODEL_NUMBER_MIDI_SEQUENCER      ((uint16_t)4)

// This PC acting as a Bluetooth LE MIDI 2.0 Peripheral, when a remote Central asks for its
// device identity during UMP Endpoint Discovery.
#define MIDI_DEVICE_FAMILY_MODEL_NUMBER_BLUETOOTH_MIDI_PERIPHERAL ((uint16_t)5)

// The Windows MIDI Explorer app, when it sends and answers MIDI-CI messages.
#define MIDI_DEVICE_FAMILY_MODEL_NUMBER_MIDI_EXPLORER       ((uint16_t)6)

// Windows MIDI Patchbay answering MIDI-CI for a MIDI 1.0 device, with a profile made in the
// Profile Builder.
#define MIDI_DEVICE_FAMILY_MODEL_NUMBER_PATCHBAY_MIDI_CI_PROXY ((uint16_t)7)


// for PKEY_MIDI_DeviceIdentification
struct MidiDeviceIdentityProperty
{
    uint16_t Reserved0{ 0 };
    uint8_t Reserved1{ 0 };

    uint8_t ManufacturerSysExIdByte1{ 0 };
    uint8_t ManufacturerSysExIdByte2{ 0 };
    uint8_t ManufacturerSysExIdByte3{ 0 };

    uint8_t DeviceFamilyLsb{ 0 };
    uint8_t DeviceFamilyMsb{ 0 };

    uint8_t DeviceFamilyModelNumberLsb{ 0 };
    uint8_t DeviceFamilyModelNumberMsb{ 0 };

    uint8_t SoftwareRevisionLevelByte1{ 0 };
    uint8_t SoftwareRevisionLevelByte2{ 0 };
    uint8_t SoftwareRevisionLevelByte3{ 0 };
    uint8_t SoftwareRevisionLevelByte4{ 0 };
};

// TODO: double check this number
#define MIDI_FUNCTION_BLOCK_NAME_MAX_LENGTH 96

// this should probably just be an enum
#define MIDI_FUNCTION_BLOCK_DIRECTION_BLOCK_UNKNOWN         0x0
#define MIDI_FUNCTION_BLOCK_DIRECTION_BLOCK_INPUT           0x1
#define MIDI_FUNCTION_BLOCK_DIRECTION_BLOCK_OUTPUT          0x2
#define MIDI_FUNCTION_BLOCK_DIRECTION_BLOCK_BIDIRECTIONAL   0x3


// for PKEY_MIDI_FunctionBlocks
// these properties are raw from the messages
struct MidiFunctionBlockProperty
{
    uint16_t Size{ 0 };             // total size for this function block
    bool IsActive{ false };
    uint8_t BlockNumber{ 0 };
    uint8_t Reserved0{ 0 };         // unused in UMP 1.1
    uint8_t Direction{ 0 };         // one of the MIDI_FUNCTION_BLOCK_DIRECTION_xxx values
    uint8_t Midi1{ 0 };
    uint8_t UIHint{ 0 };
    uint8_t FirstGroup{ 0 };
    uint8_t NumberOfGroupsSpanned{ 0 };
    uint8_t MidiCIMessageVersionFormat{ 0 };
    uint8_t MaxSysEx8Streams{ 0 };

    uint32_t Reserved1{ 0 };        // unused in UMP 1.1
    uint32_t Reserved2{ 0 };        // unused in UMP 1.1
};

// array of GroupCustomPortProperty is stored for custom port mappings.
struct GroupCustomPortProperty
{
    uint8_t GroupIndex { 0 };
    uint32_t CustomPortNumber { 0 };
};

#define HRESULT_FROM_RPCSTATUS(status) status == RPC_S_OK ? S_OK : MAKE_HRESULT(SEVERITY_ERROR, FACILITY_RPC, status)

#define SAFE_CLOSEHANDLE(h) if (h) { CloseHandle(h); h = NULL; }


