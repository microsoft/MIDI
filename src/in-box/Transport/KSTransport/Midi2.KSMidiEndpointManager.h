// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MidiEndpointCustomProperties.h"
#include "MidiEndpointMatchCriteria.h"
#include "..\KSAggregateTransport\KsInterfaceReconcile.h"

#include <deque>
#include <thread>
#include <stop_token>

using namespace winrt::Windows::Devices::Enumeration;

typedef class _MIDI_PIN_INFO
{
public:
    std::wstring Id;                // the filter InterfaceId
    std::wstring InstanceId;        // the MIDI instance id
    std::wstring ParentInstanceId;  // The instance id of the parent device
    std::wstring Name;              // friendly name for this device
    INT32 PinId{ 0 };               // contains the pin id, for bidi it is the MidiflowOut pin id
    INT32 PinIdIn{ 0 };             // only used for bidi, contains the MidiFlowIn pin id
    MidiTransport TransportCapability {MidiTransport_Invalid};
    MidiDataFormats DataFormatCapability {MidiDataFormats_Invalid};
    MidiFlow Flow{ MidiFlowOut };
    BOOL CreateUMPOnly{ FALSE };
    HRESULT SwdCreation{ S_OK };

    // kept for the property
    std::vector<std::byte> GroupTerminalBlockPropertyData{ };

    //ULONG GroupTerminalBlockPropertyDataSize {0};

    std::vector<internal::GroupTerminalBlockInternal> Blocks{ }; // we need this for naming

    GUID NativeDataFormat{0};


    // the following fields are used for matching when customizing
    std::wstring SerialNumber;          // USB serial number, if provided       
    std::wstring ManufacturerName;      
    UINT16 VID{ 0 };                    // Vendor ID
    UINT16 PID{ 0 };                    // Product Id
    std::wstring EndpointDeviceId{};    // the swd id that is created when the endpoint is activated

} MIDI_PIN_INFO, *PMIDI_PIN_INFO;

class CMidi2KSMidiEndpointManager : 
    public Microsoft::WRL::RuntimeClass<
        Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
        IMidiEndpointManager,
        IMidiSystemPowerEventSink>
{
public:

    STDMETHOD(Initialize(_In_ IMidiDeviceManager*, _In_ IMidiEndpointProtocolManager*));
    STDMETHOD(Shutdown)();

    // IMidiSystemPowerEventSink
    STDMETHOD(OnSystemPowerEvent)(
        _In_ MidiSystemPowerEvent powerEvent,
        _In_ MidiSystemPowerEventFlags flags,
        _In_ UINT64 sequence,
        _In_ UINT64 sleepDurationTicks,
        _In_ UINT32 deadlineMilliseconds);

    // returns the endpointDeviceInterfaceId for a matching endpoint found in m_AvailableMidiPins
    winrt::hstring FindMatchingInstantiatedEndpoint(_In_ WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria& criteria);

private:

    
    HRESULT OnDeviceAdded(_In_ DeviceWatcher, _In_ DeviceInformation);
    // BEGIN removal of Feature_Servicing_MIDI2SystemPowerEvents
    HRESULT OnDeviceRemoved(_In_ DeviceWatcher, _In_ DeviceInformationUpdate);
    // END removal of Feature_Servicing_MIDI2SystemPowerEvents
    HRESULT OnDeviceUpdated(_In_ DeviceWatcher, _In_ DeviceInformationUpdate);
    HRESULT OnDeviceStopped(_In_ DeviceWatcher, _In_ winrt::Windows::Foundation::IInspectable);
    HRESULT OnEnumerationCompleted(_In_ DeviceWatcher, _In_ winrt::Windows::Foundation::IInspectable);

    // The watcher callbacks only queue what changed and wake the worker. The worker applies the
    // changes in order, and the reconcile after a resume, on its own thread, so nothing waits in
    // a watcher callback and only one thread ever changes the endpoints.
    HRESULT OnTrackedDeviceAdded(_In_ DeviceWatcher watcher, _In_ DeviceInformation device);
    HRESULT OnTrackedDeviceRemoved(_In_ DeviceWatcher watcher, _In_ DeviceInformationUpdate update);
    HRESULT OnTrackedEnumerationCompleted(_In_ DeviceWatcher watcher, _In_ winrt::Windows::Foundation::IInspectable);

    // the caller holds m_interfaceProcessingLock
    HRESULT ProcessTrackedDeviceAdded(_In_ DeviceInformation device);
    HRESULT RemoveDeviceInterface(_In_ std::wstring const& filterDeviceId);

    // A quick restart of an interface can arrive from the watcher only as Updated, with
    // InterfaceEnabled set to true. The callback queues it, and the worker removes the tracked
    // interface and adds it again.
    HRESULT QueueReenabledInterface(_In_ DeviceInformationUpdate const& update);
    HRESULT ProcessReenabledInterface(_In_ std::wstring const& filterDeviceId);

    enum class KsInterfaceChangeType
    {
        Added,
        Removed,
        Reenabled,
        EnumerationCompleted,
    };

    struct KsInterfaceChange
    {
        KsInterfaceChangeType Type{ KsInterfaceChangeType::Added };
        DeviceInformation Device{ nullptr };    // only for Added
        std::wstring FilterDeviceId{ };
    };

    void QueueInterfaceChange(_In_ KsInterfaceChange&& change);
    void DrainInterfaceChanges(_In_ std::stop_token const& token) noexcept;

    HRESULT RegisterWatcherHandlers();
    HRESULT RestartStoppedWatcher();

    void ReconcileWorker(_In_ std::stop_token token) noexcept;
    void ReconcileDeviceInterfaces(_In_ std::stop_token const& token) noexcept;
    void StopReconcileWorker() noexcept;

    wil::critical_section m_interfaceProcessingLock;

    // interface ids the worker has processed. Guarded by m_interfaceProcessingLock.
    KsInterfaceReconcile::InterfaceIdSet m_knownInterfaceIds{ };

    // Changes from the watcher, waiting for the worker, and when each interface was last queued as
    // enabled again, so the second Updated event the watcher sends for one restart is ignored.
    // Guarded by m_interfaceChangeQueueLock, which the watcher callbacks hold only briefly and
    // never while calling out.
    wil::critical_section m_interfaceChangeQueueLock;
    std::deque<KsInterfaceChange> m_interfaceChangeQueue{ };
    std::map<std::wstring, ULONGLONG> m_reenabledInterfaceQueueTicks{ };

    // set when a resume asks for a reconcile, so waking the worker for a watcher change doesn't run one
    std::atomic<bool> m_reconcileAfterResume{ false };

    // auto reset, so several wakes while the worker is busy cause only one more pass
    wil::unique_event_nothrow m_reconcileRequested;
    std::atomic<bool> m_shuttingDown{ false };

    std::wstring ResolveUniqueHardwareParentDeviceName(
        _In_ std::wstring const& hardwareParentName,
        _In_ std::wstring const& hardwareParentInstanceId,
        _Out_ uint32_t& indexOfDevicesWithThisSameName
    ) noexcept;

    wil::com_ptr_nothrow<IMidiDeviceManager> m_midiDeviceManager;
    wil::com_ptr_nothrow<IMidiEndpointProtocolManager> m_midiProtocolManager;

    std::vector<std::unique_ptr<MIDI_PIN_INFO>> m_AvailableMidiPins;

    struct KsHardwareParentDeviceName
    {
        std::wstring BaseName;              // the name before any duplicate marker
        std::wstring ResolvedName;          // what this device is actually called
        uint32_t IndexOfDevicesWithThisSameName{ 0 };
    };

    // keyed on the hardware parent instance id, so a device with several filters is named once
    std::map<std::wstring, KsHardwareParentDeviceName> m_hardwareParentDeviceNames;
    wil::critical_section m_hardwareParentDeviceNamesLock;
    
    DeviceWatcher m_Watcher{0};
    winrt::impl::consume_Windows_Devices_Enumeration_IDeviceWatcher<IDeviceWatcher>::Added_revoker m_DeviceAdded;
    winrt::impl::consume_Windows_Devices_Enumeration_IDeviceWatcher<IDeviceWatcher>::Removed_revoker m_DeviceRemoved;
    winrt::impl::consume_Windows_Devices_Enumeration_IDeviceWatcher<IDeviceWatcher>::Updated_revoker m_DeviceUpdated;
    winrt::impl::consume_Windows_Devices_Enumeration_IDeviceWatcher<IDeviceWatcher>::Stopped_revoker m_DeviceStopped;
    winrt::impl::consume_Windows_Devices_Enumeration_IDeviceWatcher<IDeviceWatcher>::EnumerationCompleted_revoker m_DeviceEnumerationCompleted;
    wil::unique_event m_EnumerationCompleted{wil::EventOptions::None};

    // declared last so it is joined before any member the worker uses is destroyed
    std::jthread m_reconcileThread;
};
