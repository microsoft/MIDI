// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#define AUDIO_DEVICE_ENUMERATOR L"MMDEVAPI"
#define MIDI_DEVICE_ENUMERATOR L"MIDISRV"
#define MIDI_SWD_VIRTUAL_PARENT_ROOT L"HTREE\\ROOT\\0"

#define MAX_UINT32     ((UINT32) 0xFFFFFFFF)
#define IS_VALID_PORT_NUMBER(Context) (Context != MAX_UINT32)

namespace WindowsMidiServicesNamingLib
{
    class MidiEndpointNameTable;
    struct Midi1DuplicateDeviceClaim;
}

// ----------------------------------------------------------------------
//
//  MIDIPORT
//
//      Describes a MIDI port SWD that is created or being created
//
// ----------------------------------------------------------------------
typedef enum _SWDEVICESTATE
{
    NotCreated = 0, // SwDeviceCreate not yet called
    CreatePending,  // SwDeviceCreate called successfully, but creation callback not yet invoked
    Created,        // SwDeviceCreate creation callback has been invoked and device interface has been created
    Failed
} SWDEVICESTATE;

struct GUIDCompare
{
    bool operator()(const GUID& Guid1, const GUID& Guid2) const
    {
        return ::memcmp(&Guid1, &Guid2, sizeof(GUID)) < 0;
    }
};

using unique_hswdevice = wil::unique_any<HSWDEVICE, decltype(&::SwDeviceClose), ::SwDeviceClose>;
using shared_hswdevice = wil::shared_any<unique_hswdevice>;
using unique_swd_string = wil::unique_any<PWSTR, decltype(&::SwMemFree), ::SwMemFree>;

typedef struct _MIDIPORT
{
    MidiFlow Flow{ MidiFlowIn };
    const GUID* InterfaceCategory{ nullptr };
    SWDEVICESTATE SwDeviceState{ CreatePending };         // SWD creation state
    shared_hswdevice SwDevice;                            // Handle to the SWD created for the MIDI port
    unique_swd_string DeviceInterfaceId;                  // SWD interface ID for the MIDI port
    std::wstring InstanceId{};
    std::wstring Enumerator{};
    std::wstring ParentInstanceId{};
    std::wstring DeviceDescription{};
    GUID ContainerId{};
    HRESULT hr{ S_OK };
    bool MidiOne {false};
    UINT32 GroupIndex{0};
    UINT32 CustomPortNumber{MAX_UINT32};
    std::wstring AssociatedInterfaceId{};
    bool UmpOnly {false};
} MIDIPORT, *PMIDIPORT;

typedef struct _MIDIPARENTDEVICE
{
    SWDEVICESTATE SwDeviceState{ SWDEVICESTATE::NotCreated };   // SWD creation state
    shared_hswdevice SwDevice;                                  // Handle to the SWD created for the MIDI parent device
    unique_swd_string DeviceId{};                               // SWD device ID for this MIDI parent device
    std::wstring InstanceId{};                                  // created instance id
    //std::wstring Name{};                                      // friendly name for this device
    HRESULT hr{ S_OK };

} MIDIPARENTDEVICE, * PMIDIPARENTDEVICE;

typedef struct _PORT_INFO
{
    bool InUse {false};
    bool IsEnabled {false};
//    bool HasCustomPortNumber{false};
//    UINT32 CustomPortNumber {0};
    std::wstring InterfaceId;
    MidiFlow Flow {MidiFlowIn};
    std::wstring Name;
} PORT_INFO;

// Forward declarations
class CMidiClientManager;

class CMidiDeviceManager  : 
    public Microsoft::WRL::RuntimeClass<
        Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
        IMidiDeviceManager>
{
public:

    CMidiDeviceManager() {}
    ~CMidiDeviceManager() {}

    STDMETHOD(Initialize)(
        _In_ std::shared_ptr<CMidiPerformanceManager>&,
        _In_ std::shared_ptr<CMidiEndpointProtocolManager>&,
        _In_ std::shared_ptr<CMidiConfigurationManager>&,
        _In_ std::shared_ptr<CMidiClientManager>&);

    STDMETHOD(ActivateVirtualParentDevice)(
        _In_ ULONG,
        _In_opt_ const DEVPROPERTY*,
        _In_ const SW_DEVICE_CREATE_INFO*,
        _Out_opt_ LPWSTR*
    );

    STDMETHOD(DeactivateVirtualParentDevice)(_In_ LPCWSTR);   

    STDMETHOD(ActivateEndpoint)(
        _In_ PCWSTR,
        _In_ BOOL,
        _In_ MidiFlow,
        _In_ const PMIDIENDPOINTCOMMONPROPERTIES,
        _In_ ULONG,
        _In_ ULONG,
        _In_ const DEVPROPERTY* ,
        _In_ const DEVPROPERTY* ,
        _In_ const SW_DEVICE_CREATE_INFO*,
        _Out_opt_ LPWSTR*
    );

    STDMETHOD(DeactivateEndpoint)(_In_ PCWSTR);

    STDMETHOD(RemoveEndpoint)(_In_ PCWSTR);

    STDMETHOD(UpdateEndpointProperties)(
        _In_ PCWSTR,
        _In_ ULONG,
        _In_ const DEVPROPERTY*
        );

    STDMETHOD(DeleteEndpointProperties)(
        _In_ PCWSTR,
        _In_ ULONG,
        _In_ const DEVPROPERTY*
        );


    // this is for runtime updates only, not for config file updates
    STDMETHOD(UpdateTransportConfiguration)(
        _In_ GUID,
        _In_ LPCWSTR,
        _Out_ LPWSTR*
        );

    // called by a transport when the MIDI 1 port names have changed
    // to change the friendlyname of the ports, they have to be removed
    // and re-added, which is best done here.
    STDMETHOD(RebuildMidi1PortsForEndpoint)(
        _In_ LPCWSTR endpointDeviceInterfaceId
        );

    STDMETHOD(Shutdown)();

    // Copies the endpoint managers, so the caller can call into them without holding the lock.
    HRESULT GetEndpointManagers(
        _Inout_ std::vector<wil::com_ptr_nothrow<IUnknown>>& endpointManagers);

private:


    HRESULT ActivateEndpointInternal(
        _In_ PCWSTR,
        _In_opt_ PCWSTR,
        _In_ BOOL,
        _In_ UINT32,
        _In_ MidiFlow,
        _In_ ULONG,
        _In_ ULONG,
        _In_ const DEVPROPERTY*,
        _In_ const DEVPROPERTY*,
        _In_ const SW_DEVICE_CREATE_INFO*,
        _In_opt_ std::wstring*,
        _Out_ PMIDIPORT* createdPort
    );

    HRESULT CompactPortNumbers();

    HRESULT AssignPortNumber(
        _In_ HSWDEVICE,
        _In_ PWSTR,
        _In_ MidiFlow
    );

    HRESULT AssignPortNumberUsingCache(
        _In_ HSWDEVICE,
        _In_ PWSTR,
        _In_ MidiFlow
    );

    HRESULT RefreshPortNumberCache(_In_ MidiFlow flow);
    void InvalidatePortNumberCache();

    HRESULT GetFunctionBlockPortInfo(
        _In_ LPCWSTR umpDeviceInterfaceId,
        _In_ winrt::Windows::Devices::Enumeration::DeviceInformation deviceInfo,
        _In_ std::map<UINT32, PORT_INFO> portInfo[2]
    );

    HRESULT GetGroupTerminalBlockPortInfo(
        _In_ LPCWSTR umpDeviceInterfaceId,
        _In_ winrt::Windows::Devices::Enumeration::DeviceInformation deviceInfo,
        _In_ std::map<UINT32, PORT_INFO> portInfo[2]
    );

    HRESULT UseFallbackMidi1PortDefinition(
        _In_ LPCWSTR umpDeviceInterfaceId,
        _In_ winrt::Windows::Devices::Enumeration::DeviceInformation deviceInfo,
        _In_ std::map<UINT32, PORT_INFO> portInfo[2]
    );

    HRESULT RebuildAndUpdateNameTableForMidi2EndpointWithFunctionBlocks(
        _In_ LPCWSTR umpDeviceInterfaceId,
        _In_ winrt::Windows::Devices::Enumeration::DeviceInformation deviceInfo,
        _In_ PMIDIPORT umpMidiPort,
        _Inout_ std::shared_ptr<WindowsMidiServicesNamingLib::MidiEndpointNameTable>& rebuiltNameTable
    );

    HRESULT RebuildAndUpdateNameTableForMidi2EndpointWithGroupTerminalBlocks(
        _In_ LPCWSTR umpDeviceInterfaceId,
        _In_ winrt::Windows::Devices::Enumeration::DeviceInformation deviceInfo,
        _In_ PMIDIPORT umpMidiPort,
        _Inout_ std::shared_ptr<WindowsMidiServicesNamingLib::MidiEndpointNameTable>& rebuiltNameTable
    );

    HRESULT SyncGroupTerminalBlockNamesToMidi1PortNames(
        _In_ LPCWSTR umpDeviceInterfaceId,
        _In_ winrt::Windows::Devices::Enumeration::DeviceInformation deviceInfo,
        _In_ PMIDIPORT umpMidiPort,
        _In_ std::map<UINT32, PORT_INFO> portInfo[2]
    );

    HRESULT GetMidi1PortNames(
        _In_ winrt::Windows::Devices::Enumeration::DeviceInformation deviceInfo,
        _In_opt_ std::shared_ptr<WindowsMidiServicesNamingLib::MidiEndpointNameTable> const& rebuiltNameTable,
        _Inout_ std::map<UINT32, PORT_INFO> portInfo[2]
    );

    std::wstring GetWinMMDeviceInterfaceIdForGroupFromParentEndpoint(
        _In_ winrt::Windows::Devices::Enumeration::DeviceInformation const& umpEndpointDeviceInfo,
        _In_ uint8_t const groupIndex,
        _In_ MidiFlow const flowFromBlockPerspective
        );

    HRESULT SyncMidi1Ports(
        _In_ PMIDIPORT umpMidiPort
    );

    // Everything the rewritten duplicate naming properties point at has to outlive the DEVPROPERTY
    // array they are pushed into, so the caller owns one of these for the length of the activation.
    struct DuplicateDeviceNamingStorage
    {
        std::wstring MarkedEndpointName{ };
        std::wstring BaseDeviceName{ };
        std::wstring DeviceIdentity{ };
        uint32_t DuplicateIndex{ 0 };
        std::vector<std::byte> NameTablePropertyData{ };
    };

    HRESULT ReadDuplicateDeviceNameClaims(
        _In_ std::wstring const& baseDeviceName,
        _Inout_ std::vector<WindowsMidiServicesNamingLib::Midi1DuplicateDeviceClaim>& claims
    ) noexcept;

    // Assigns the number for this endpoint and rewrites the names which carry it. Called while
    // m_midiPortsLock is held and before the software device exists, so no published name moves.
    HRESULT ApplyDuplicateDeviceNaming(
        _In_ PCWSTR endpointInstanceId,
        _Inout_ std::vector<DEVPROPERTY>& interfaceProperties,
        _Inout_ DuplicateDeviceNamingStorage& storage
    ) noexcept;

    std::shared_ptr<CMidiClientManager> m_clientManager;

    std::shared_ptr<CMidiPerformanceManager> m_performanceManager;
    std::shared_ptr<CMidiConfigurationManager> m_configurationManager;

    std::map<GUID, wil::com_ptr_nothrow<IMidiEndpointManager>, GUIDCompare> m_midiEndpointManagers;
    std::map<GUID, wil::com_ptr_nothrow<IMidiTransportConfigurationManager>, GUIDCompare> m_midiTransportConfigurationManagers;

    // Guards m_midiEndpointManagers and m_midiTransportConfigurationManagers. With the synchronized
    // start feature, Initialize() runs on a worker thread while the demand-start RPC interface is
    // already registered, so RPC handlers (e.g. UpdateTransportConfiguration) can read these maps
    // concurrently with Initialize() populating them. This lock serializes that access.
    wil::critical_section m_midiManagerMapsLock;

    wil::critical_section m_midiPortsLock;
    std::vector<std::unique_ptr<MIDIPORT>> m_midiPorts;
    bool m_CreateMidi1Ports {true};

    // Port numbers in use, indexed by MidiFlow. midisrv is the only assigner of
    // PKEY_MIDI_ServiceAssignedPortNumber, so this can stand in for re-enumerating
    // every MIDI 1 device on every assignment.
    wil::critical_section m_portNumberCacheLock;
    std::map<UINT32, std::wstring> m_assignedPortNumbers[2];
    bool m_portNumberCacheValid[2] { false, false };

    std::vector<std::unique_ptr<MIDIPARENTDEVICE>> m_midiParents;

};

