// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class CMidiClientManager
{
public:

    CMidiClientManager() {}
    ~CMidiClientManager() {}
    
    HRESULT Initialize(
        _In_ std::shared_ptr<CMidiPerformanceManager>& performanceManager,
        _In_ std::shared_ptr<CMidiProcessManager>& processManager,
        _In_ std::shared_ptr<CMidiDeviceManager>& deviceManager,
        _In_ std::shared_ptr<CMidiSessionTracker>& sessionTracker);

    HRESULT CreateMidiClient(
        _In_ LPCWSTR,
        _In_ GUID,
        _In_ DWORD,
        _In_ wil::unique_handle&,
        _In_ PMIDISRV_CLIENTCREATION_PARAMS,
        _In_ PMIDISRV_CLIENT,
        _In_ BOOL);

    HRESULT DestroyMidiClient(
        _In_ MidiClientHandle,
        _In_ DWORD callerPid);

    void OnDeviceRemoved(const std::vector<std::wstring>& interfaceIds);

    // Copies the transforms in every pipe, so the caller can call into them without holding the
    // lock.
    HRESULT GetDataTransforms(
        _Inout_ std::vector<wil::com_ptr_nothrow<IUnknown>>& dataTransforms);

    HRESULT Shutdown();

private:
    HRESULT DestroyMidiClientDeferredPipeShutdown(
        _In_ MidiClientHandle,
        _In_ DWORD callerPid);

    HRESULT GetMidiClient(
        _In_ LPCWSTR,
        _In_ LPCWSTR,
        _In_ GUID,
        _In_ DWORD,
        _In_ PMIDISRV_CLIENTCREATION_PARAMS,
        _In_ PMIDISRV_CLIENT,
        _In_ wil::unique_handle&,
        _In_ wil::com_ptr_nothrow<CMidiPipe>&,
        _In_ BOOL);

    HRESULT GetMidiDevice(
        _In_ LPCWSTR,
        _In_ PMIDISRV_CLIENTCREATION_PARAMS,
        _In_ wil::com_ptr_nothrow<CMidiPipe>&);

    // The following three support publishing endpoint in-use state. The first two require
    // m_ClientManagerLock to be held; the third writes to PnP and must be called without it.

    std::wstring GetEndpointInUseReportingTarget(
        _In_ std::wstring const&);

    bool EndpointHasApplicationClients(
        _In_ std::wstring const&);

    HRESULT UpdateEndpointInUseProperty(
        _In_ std::wstring const&,
        _In_ bool);

    // TODO: These should be made more generic and go by a configuration, rather than have
    // discrete methods for each type of transform. But right now, it's about making the
    // transform process work properly
    HRESULT
    GetMidiTransform(
        _In_ LPCWSTR,
        _In_ MidiFlow,
        _In_ MidiDataFormats,
        _In_ MidiDataFormats,
        _In_ wil::com_ptr_nothrow<CMidiPipe>&,
        _In_ wil::com_ptr_nothrow<CMidiPipe>&);

    HRESULT
    GetMidiProtocolDownscalerTransform(
        _In_ MidiFlow,
        _In_ wil::com_ptr_nothrow<CMidiPipe>&,
        _In_ wil::com_ptr_nothrow<CMidiPipe>&,
        _In_ wil::com_ptr_nothrow<CMidiPipe>&);

    HRESULT
    GetMidiScheduler(
        _In_ MidiFlow,
        _In_ wil::com_ptr_nothrow<CMidiPipe>&,
        _In_ wil::com_ptr_nothrow<CMidiPipe>&,
        _In_ wil::com_ptr_nothrow<CMidiPipe>&);

    //HRESULT
    //GetMidiEndpointMetadataHandler(
    //    _In_ MidiFlow,
    //    _In_ wil::com_ptr_nothrow<CMidiPipe>&,
    //    _In_ wil::com_ptr_nothrow<CMidiPipe>&,
    //    _In_ wil::com_ptr_nothrow<CMidiPipe>&);


    wil::srwlock m_ClientManagerLock;

    std::shared_ptr<CMidiPerformanceManager> m_PerformanceManager;
    std::shared_ptr<CMidiProcessManager> m_ProcessManager;
    std::shared_ptr<CMidiDeviceManager> m_DeviceManager;
    std::shared_ptr<CMidiSessionTracker> m_SessionTracker;

    std::map<MidiClientHandle, wil::com_ptr_nothrow<CMidiPipe>> m_ClientPipes;
    std::multimap<std::wstring, wil::com_ptr_nothrow<CMidiPipe>> m_DevicePipes;
    std::multimap<std::wstring, wil::com_ptr_nothrow<CMidiTransformPipe>> m_TransformPipes; // need this to be CMidiTransformPipe to make it reasonable to get properties

    // mmcss task id that is shared among all midi clients
    DWORD m_MmcssTaskId {0};

    // seed for RtlRandomEx-based opaque handle generation
    ULONG m_handleSeed{};
};

