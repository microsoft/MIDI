// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#include "stdafx.h"

#ifdef _DEBUG
#include "Feature_Servicing_MIDI2ApiBugFixes.h"
#include <winrt/Windows.Devices.Midi2.ServiceConfig.h>
#include <winrt/Windows.Devices.Midi2.Transports.Virtual.h>

void MidiApiTests::TestVirtualDeviceCreationIsNotPersistable()
{
    if (!Feature_Servicing_MIDI2ApiBugFixes::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDI2ApiBugFixes is disabled. Skipping.");
        return;
    }

    using namespace winrt::Windows::Devices::Midi2::ServiceConfig;
    using namespace winrt::Windows::Devices::Midi2::Transports::Virtual;
    using Manager = MidiServiceTransportPluginConfigManager;

    // Never let a regression in either overload save a test device on the user's PC.
    auto const previous = Manager::ConfigFilePathOverride();
    auto const restore = wil::scope_exit([&] { Manager::ConfigFilePathOverride(previous); });
    Manager::ConfigFilePathOverride(L"?:\\InvalidPath");
    VERIFY_ARE_EQUAL(winrt::hstring{ L"?:\\InvalidPath" }, Manager::ConfigFilePath());

    MidiDeclaredEndpointInfo info{};
    info.ProductInstanceId(L"VirtualSaveTest");
    MidiVirtualDeviceCreationConfig const config{ L"Test", L"Test device", L"Test", info };
    auto const typed = Manager::SaveUpdate(config);
    auto const json = Manager::SaveUpdate(config.TransportId(), config.ConfigJson());
    for (auto const& result : { typed, json })
    {
        VERIFY_IS_NOT_NULL(result);
        VERIFY_ARE_EQUAL(MidiServiceConfigSaveResult::ErrorNotPersistable, result.Result());
        VERIFY_IS_TRUE(result.ConfigFilePath().empty());
        VERIFY_IS_TRUE(result.BackupFilePath().empty());
    }
}
#endif

void MidiApiTests::TestIsSystemProvidedMatchesServingCopy()
{
    // The factory's code lives in whichever copy of the DLL served the class.
    auto const factory = winrt::get_activation_factory<MidiApi>();

    HMODULE servingModule{};
    VERIFY_WIN32_BOOL_SUCCEEDED(::GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        *reinterpret_cast<LPCWSTR*>(winrt::get_abi(factory)),
        &servingModule));

    wchar_t modulePath[MAX_PATH * 4]{};
    VERIFY_IS_GREATER_THAN(::GetModuleFileNameW(servingModule, modulePath, ARRAYSIZE(modulePath)), static_cast<DWORD>(0));

    wchar_t systemFolder[MAX_PATH]{};
    VERIFY_IS_GREATER_THAN(::GetSystemDirectoryW(systemFolder, ARRAYSIZE(systemFolder)), static_cast<UINT>(0));

    std::wstring_view const path{ modulePath };
    auto const folder = path.substr(0, path.find_last_of(L'\\'));

    bool const servedFromSystemFolder =
        ::CompareStringOrdinal(folder.data(), static_cast<int>(folder.size()), systemFolder, -1, TRUE) == CSTR_EQUAL;

    LOG_OUTPUT(L"Serving copy: %s", modulePath);

    VERIFY_ARE_EQUAL(MidiApi::IsSystemProvided(), servedFromSystemFolder);
}
