// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// "major.minor.build.revision", or empty when the file has no version resource
std::wstring FileVersionString(_In_ std::wstring const& path);

// What Plug and Play knows about an endpoint's parent device. Empty fields were not available.
struct ParentDeviceDetails
{
    std::wstring LastArrival{};
    std::wstring LastRemoval{};
    std::wstring UsbLocationPath{};
    uint32_t UsbHubCount{ 0 };
    uint32_t ProblemCode{ 0 };
    std::wstring DriverDate{};
};

// mididiag_system.cpp. None of these call the MIDI service.
void CaptureServiceStateBeforeReport();
void OutputOperatingSystemFields();
bool DoSectionApiMode();
bool DoSectionComponentVersions();
bool DoSectionServiceStatus();
bool DoSectionServiceHistory();
bool DoSectionInstallHistory();
bool DoSectionDeviceNodes();
bool DoSectionNetwork();
bool DoSectionMdns();
bool DoSectionNetworkHistory();
bool IsMidiServiceRunning();

// mididiag_system_settings.cpp: the power plan, and Windows settings that tweak guides and tools
// change. Doesn't call the MIDI service either.
bool DoSectionSystemSettings();

// mididiag_system_settings.cpp too: third-party MIDI driver packages known to cause problems
bool DoSectionFlaggedDriverPackages();

// 0 when the service is not installed or cannot be queried
DWORD MidiServiceState();
uint32_t MidiServiceProcessId();

// The file the service was registered to run before the report started, with quotes, arguments
// and environment variables resolved. Empty when it is not installed or Windows did not say.
std::wstring MidiServiceExecutablePath();

ParentDeviceDetails GetParentDeviceDetails(_In_ std::wstring const& parentInstanceId, _In_ std::wstring const& driverInstanceId);

// mididiag_transports.cpp. These call the MIDI service.
bool DoSectionServiceResponse();
void OutputTransportCapabilities(_In_ winrt::guid const& transportId, _In_ winrt::hstring const& transportCode);
bool DoSectionBluetooth();
bool DoSectionNetworkMidi2();
bool DoSectionRtpMidi();
bool DoSectionLoopback();
bool DoSectionBasicLoopback();
bool DoSectionGeneralMidiSynth();
bool DoSectionEndpointCustomizations();
bool DoSectionConnectionTiming();
