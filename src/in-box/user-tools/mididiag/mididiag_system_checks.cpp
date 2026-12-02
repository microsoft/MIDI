// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// See mididiag_system_checks.h. Deliberately free of the precompiled header, WIL and WinRT, so
// mididiag and the MIDI Troubleshooting and Repair app can both build it as it is.

#include "mididiag_system_checks.h"

#include <avrt.h>
#include <cfgmgr32.h>
#include <devpkey.h>
#include <evntrace.h>
#include <lm.h>
#include <powerbase.h>
#include <powersetting.h>
#include <powrprof.h>
#include <setupapi.h>

#include <algorithm>
#include <array>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <thread>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "avrt.lib")
#pragma comment(lib, "cfgmgr32.lib")
#pragma comment(lib, "netapi32.lib")
#pragma comment(lib, "powrprof.lib")
#pragma comment(lib, "setupapi.lib")

namespace mididiag::checks
{
    namespace
    {
        constexpr wchar_t ServicesKey[] = LR"(SYSTEM\CurrentControlSet\Services\)";
        constexpr wchar_t SystemProfileKey[] = LR"(SOFTWARE\Microsoft\Windows NT\CurrentVersion\Multimedia\SystemProfile)";
        constexpr wchar_t IfeoKey[] = LR"(SOFTWARE\Microsoft\Windows NT\CurrentVersion\Image File Execution Options)";
        constexpr wchar_t CurrentVersionKey[] = LR"(SOFTWARE\Microsoft\Windows NT\CurrentVersion)";
        constexpr wchar_t WindowsUpdatePolicyKey[] = LR"(SOFTWARE\Policies\Microsoft\Windows\WindowsUpdate)";
        constexpr wchar_t WindowsUpdateMdmKey[] = LR"(SOFTWARE\Microsoft\PolicyManager\current\device\Update)";
        constexpr wchar_t DeviceInstallRestrictionsKey[] = LR"(SOFTWARE\Policies\Microsoft\Windows\DeviceInstall\Restrictions)";

        // MMCSS (DWORD) defaults on Windows client editions
        constexpr DWORD DefaultSystemResponsiveness{ 20 };
        constexpr DWORD DefaultNetworkThrottlingIndex{ 10 };
        constexpr DWORD DefaultWin32PrioritySeparation{ 2 };

        // Windows has reported QueryPerformanceFrequency as 10 MHz since Windows 10 1809, unless
        // the boot configuration forces the platform clock
        constexpr LONGLONG UsualPerformanceFrequency{ 10'000'000 };

        // A pause this far ahead didn't come from the Settings app, which allows five weeks.
        constexpr uint64_t LongPauseDays{ 40 };

        // Defined here rather than through INITGUID, so this file links the same way wherever
        // it's built.
        constexpr GUID MediaClassGuid{ 0x4d36e96c, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

        constexpr DEVPROPKEY DeviceDescriptionKey{ { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 2 };
        constexpr DEVPROPKEY FriendlyNameKey{ { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };
        constexpr DEVPROPKEY ClassGuidKey{ { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 10 };

        // ------------------------------------------------------------------------------------
        // registry

        std::optional<DWORD> ReadDword(_In_ HKEY const root, _In_ std::wstring const& path, _In_opt_z_ wchar_t const* const name) noexcept
        {
            DWORD value{ 0 };
            DWORD size{ sizeof(value) };

            if (::RegGetValueW(root, path.c_str(), name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
            {
                return std::nullopt;
            }

            return value;
        }

        std::optional<std::wstring> ReadString(_In_ HKEY const root, _In_ std::wstring const& path, _In_opt_z_ wchar_t const* const name) noexcept
        {
            try
            {
                DWORD size{ 0 };

                if (::RegGetValueW(root, path.c_str(), name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, nullptr, &size) != ERROR_SUCCESS ||
                    size == 0 || size > 64 * 1024)
                {
                    return std::nullopt;
                }

                std::wstring value(size / sizeof(wchar_t) + 1, L'\0');

                if (::RegGetValueW(root, path.c_str(), name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, value.data(), &size) != ERROR_SUCCESS)
                {
                    return std::nullopt;
                }

                value.resize(wcsnlen(value.c_str(), value.size()));

                return value;
            }
            catch (...)
            {
                return std::nullopt;
            }
        }

        bool KeyExists(_In_ HKEY const root, _In_ std::wstring const& path) noexcept
        {
            HKEY key{ nullptr };

            if (::RegOpenKeyExW(root, path.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
            {
                return false;
            }

            ::RegCloseKey(key);

            return true;
        }

        // the names of a key's values (or of its subkeys), up to a sensible limit
        std::vector<std::wstring> EnumerateNames(_In_ HKEY const root, _In_ std::wstring const& path, _In_ bool const subkeys) noexcept
        {
            std::vector<std::wstring> names{};

            try
            {
                HKEY key{ nullptr };

                if (::RegOpenKeyExW(root, path.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
                {
                    return names;
                }

                std::unique_ptr<std::remove_pointer_t<HKEY>, decltype(&::RegCloseKey)> closer{ key, &::RegCloseKey };

                for (DWORD index = 0; index < 4096; index++)
                {
                    std::array<wchar_t, 512> name{};
                    DWORD length{ static_cast<DWORD>(name.size()) };

                    auto const status = subkeys ?
                        ::RegEnumKeyExW(key, index, name.data(), &length, nullptr, nullptr, nullptr, nullptr) :
                        ::RegEnumValueW(key, index, name.data(), &length, nullptr, nullptr, nullptr, nullptr);

                    if (status == ERROR_NO_MORE_ITEMS)
                    {
                        break;
                    }

                    if (status == ERROR_SUCCESS)
                    {
                        names.emplace_back(name.data(), length);
                    }
                }
            }
            catch (...)
            {
            }

            return names;
        }

        // ------------------------------------------------------------------------------------
        // text

        bool EqualsNoCase(_In_ std::wstring_view const left, _In_ std::wstring_view const right) noexcept
        {
            return left.size() == right.size() &&
                std::equal(left.begin(), left.end(), right.begin(), [](wchar_t const a, wchar_t const b)
                    {
                        return std::towlower(a) == std::towlower(b);
                    });
        }

        bool StartsWithNoCase(_In_ std::wstring_view const text, _In_ std::wstring_view const prefix) noexcept
        {
            return text.size() >= prefix.size() && EqualsNoCase(text.substr(0, prefix.size()), prefix);
        }

        bool EndsWithNoCase(_In_ std::wstring_view const text, _In_ std::wstring_view const suffix) noexcept
        {
            return text.size() >= suffix.size() && EqualsNoCase(text.substr(text.size() - suffix.size()), suffix);
        }

        bool ContainsNoCase(_In_ std::wstring_view const text, _In_ std::wstring_view const part) noexcept
        {
            if (part.empty() || part.size() > text.size())
            {
                return part.empty();
            }

            for (size_t offset = 0; offset + part.size() <= text.size(); offset++)
            {
                if (EqualsNoCase(text.substr(offset, part.size()), part))
                {
                    return true;
                }
            }

            return false;
        }

        std::wstring Hex(_In_ DWORD const value)
        {
            std::array<wchar_t, 16> text{};
            swprintf_s(text.data(), text.size(), L"0x%08X", value);

            return text.data();
        }

        std::wstring GuidText(_In_ GUID const& guid)
        {
            std::array<wchar_t, 40> text{};

            swprintf_s(text.data(), text.size(), L"%08lx-%04hx-%04hx-%02hhx%02hhx-%02hhx%02hhx%02hhx%02hhx%02hhx%02hhx",
                guid.Data1, guid.Data2, guid.Data3,
                guid.Data4[0], guid.Data4[1], guid.Data4[2], guid.Data4[3],
                guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]);

            return text.data();
        }

        void Add(
            _Inout_ std::vector<Finding>& findings,
            _In_z_ wchar_t const* const id,
            _In_ Severity const level,
            _In_ std::wstring subject = {},
            _In_ std::wstring value = {})
        {
            findings.push_back(Finding{ id, level, std::move(subject), std::move(value) });
        }

        // ------------------------------------------------------------------------------------
        // services

        bool ServiceDisabled(_In_ wchar_t const* const name) noexcept
        {
            try
            {
                // a service that isn't on this edition of Windows isn't disabled
                return ReadDword(HKEY_LOCAL_MACHINE, std::wstring{ ServicesKey } + name, L"Start") == static_cast<DWORD>(SERVICE_DISABLED);
            }
            catch (...)
            {
                return false;
            }
        }

        void CheckServices(_Inout_ std::vector<Finding>& findings)
        {
            struct ServiceGroup
            {
                wchar_t const* Id;
                Severity Level;
                std::initializer_list<wchar_t const*> Names;
            };

            // MMCSS is a driver service. The rest are Windows services.
            ServiceGroup const groups[] =
            {
                // the MIDI service can't start, can't be reached, or has no audio stack under it
                { L"required_service_disabled", Severity::Problem,
                    { L"RpcSs", L"RpcEptMapper", L"DcomLaunch", L"AudioEndpointBuilder", L"Audiosrv", L"MMCSS", L"PlugPlay" } },

                { L"bluetooth_service_disabled", Severity::Review, { L"bthserv", L"BthLEEnum", L"DeviceAssociationService" } },
                { L"app_service_disabled", Severity::Review, { L"StateRepository", L"AppXSvc", L"ClipSVC" } },
                { L"device_service_disabled", Severity::Review, { L"DeviceInstall", L"DevQueryBroker", L"DsmSvc" } },
                { L"update_service_disabled", Severity::Review, { L"wuauserv", L"UsoSvc", L"WaaSMedicSvc", L"BITS", L"DoSvc" } },
                { L"eventlog_disabled", Severity::Review, { L"EventLog" } },
                { L"dns_client_disabled", Severity::Review, { L"Dnscache" } },

                // no effect on MIDI that anyone has found, but turned off together they show a
                // tweak tool was used
                { L"optional_service_disabled", Severity::Info, { L"SysMain", L"WSearch", L"DiagTrack", L"WerSvc", L"Spooler", L"Themes" } },
            };

            for (auto const& group : groups)
            {
                for (auto const* const name : group.Names)
                {
                    if (ServiceDisabled(name))
                    {
                        Add(findings, group.Id, group.Level, name);
                    }
                }
            }
        }

        // ------------------------------------------------------------------------------------
        // devices

        std::wstring DeviceName(_In_ DEVINST const device)
        {
            for (auto const* const key : { &FriendlyNameKey, &DeviceDescriptionKey })
            {
                std::array<wchar_t, 512> name{};
                ULONG size{ static_cast<ULONG>(name.size() * sizeof(wchar_t)) };
                DEVPROPTYPE type{ DEVPROP_TYPE_EMPTY };

                if (::CM_Get_DevNode_PropertyW(device, key, &type, reinterpret_cast<PBYTE>(name.data()), &size, 0) == CR_SUCCESS &&
                    type == DEVPROP_TYPE_STRING && name[0] != L'\0')
                {
                    name.back() = L'\0';
                    return name.data();
                }
            }

            return {};
        }

        bool DeviceIsMediaClass(_In_ DEVINST const device) noexcept
        {
            GUID classGuid{};
            ULONG size{ sizeof(classGuid) };
            DEVPROPTYPE type{ DEVPROP_TYPE_EMPTY };

            return ::CM_Get_DevNode_PropertyW(device, &ClassGuidKey, &type, reinterpret_cast<PBYTE>(&classGuid), &size, 0) == CR_SUCCESS &&
                type == DEVPROP_TYPE_GUID && IsEqualGUID(classGuid, MediaClassGuid);
        }

        // Devices someone turned off in Device Manager. Only the ones that matter here.
        void CheckDisabledDevices(_Inout_ std::vector<Finding>& findings)
        {
            ULONG length{ 0 };

            if (::CM_Get_Device_ID_List_SizeW(&length, nullptr, CM_GETIDLIST_FILTER_PRESENT) != CR_SUCCESS || length == 0)
            {
                return;
            }

            std::vector<wchar_t> list(length);

            if (::CM_Get_Device_ID_ListW(nullptr, list.data(), length, CM_GETIDLIST_FILTER_PRESENT) != CR_SUCCESS)
            {
                return;
            }

            for (auto const* id = list.data(); *id != L'\0'; id += wcslen(id) + 1)
            {
                DEVINST device{ 0 };
                ULONG status{ 0 };
                ULONG problem{ 0 };

                if (::CM_Locate_DevNodeW(&device, const_cast<DEVINSTID_W>(id), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS ||
                    ::CM_Get_DevNode_Status(&status, &problem, device, 0) != CR_SUCCESS ||
                    (status & DN_HAS_PROBLEM) == 0 || problem != CM_PROB_DISABLED)
                {
                    continue;
                }

                std::wstring_view const instanceId{ id };

                auto name = DeviceName(device);

                if (name.empty())
                {
                    name = instanceId;
                }

                // the service's endpoints, and the MIDI 1.0 ports Windows makes for them
                if (StartsWithNoCase(instanceId, L"SWD\\MIDISRV\\") ||
                    (StartsWithNoCase(instanceId, L"SWD\\MMDEVAPI\\") &&
                        (ContainsNoCase(instanceId, L"MIDII_") || ContainsNoCase(instanceId, L"MIDIU_"))))
                {
                    Add(findings, L"midi_device_disabled", Severity::Problem, std::move(name), std::wstring{ instanceId });
                }
                else if (StartsWithNoCase(instanceId, L"ROOT\\COMPOSITEBUS\\"))
                {
                    Add(findings, L"composite_bus_disabled", Severity::Review, std::move(name), std::wstring{ instanceId });
                }
                else if (StartsWithNoCase(instanceId, L"ACPI\\PNP0103\\") ||
                    StartsWithNoCase(instanceId, L"ACPI\\PNP0100\\") ||
                    StartsWithNoCase(instanceId, L"ACPI\\PNP0B00\\"))
                {
                    Add(findings, L"timer_device_disabled", Severity::Info, std::move(name), std::wstring{ instanceId });
                }
                else if (DeviceIsMediaClass(device))
                {
                    // a MIDI or audio device, or the parent of one
                    Add(findings, L"media_device_disabled", Severity::Review, std::move(name), std::wstring{ instanceId });
                }
            }
        }

        // A USB device with a MIDI interface: its compatible ids name the MIDI streaming
        // subclass, or it's on the in-box MIDI class driver.
        bool UsbMidiDevicePresent() noexcept
        {
            auto const devices = ::SetupDiGetClassDevsW(&MediaClassGuid, L"USB", nullptr, DIGCF_PRESENT);

            if (devices == INVALID_HANDLE_VALUE)
            {
                return false;
            }

            std::unique_ptr<void, decltype(&::SetupDiDestroyDeviceInfoList)> closer{ devices, &::SetupDiDestroyDeviceInfoList };

            for (DWORD index = 0; index < 1024; index++)
            {
                SP_DEVINFO_DATA data{};
                data.cbSize = sizeof(data);

                if (!::SetupDiEnumDeviceInfo(devices, index, &data))
                {
                    break;
                }

                std::array<wchar_t, 2048> ids{};

                if (::SetupDiGetDeviceRegistryPropertyW(devices, &data, SPDRP_COMPATIBLEIDS, nullptr,
                    reinterpret_cast<PBYTE>(ids.data()), static_cast<DWORD>((ids.size() - 2) * sizeof(wchar_t)), nullptr))
                {
                    for (auto const* id = ids.data(); *id != L'\0'; id += wcslen(id) + 1)
                    {
                        if (ContainsNoCase(id, L"Class_01&SubClass_03"))
                        {
                            return true;
                        }
                    }
                }

                std::array<wchar_t, 64> service{};

                if (::SetupDiGetDeviceRegistryPropertyW(devices, &data, SPDRP_SERVICE, nullptr,
                    reinterpret_cast<PBYTE>(service.data()), static_cast<DWORD>((service.size() - 1) * sizeof(wchar_t)), nullptr) &&
                    EqualsNoCase(service.data(), L"usbmidi2"))
                {
                    return true;
                }
            }

            return false;
        }

        // ------------------------------------------------------------------------------------
        // programs: Image File Execution Options

        // Audio and MIDI processes, and the music apps whose customers follow tweak guides most.
        bool IsAudioProgram(_In_ std::wstring_view const exe) noexcept
        {
            if (EqualsNoCase(exe, L"audiodg.exe") || StartsWithNoCase(exe, L"midi"))
            {
                return true;
            }

            for (auto const* const prefix : { L"cubase", L"nuendo", L"dorico", L"ableton", L"reaper", L"fl64", L"fl.exe",
                L"studio one", L"bitwig", L"cakewalk", L"sonar", L"protools", L"mixbus", L"ardour", L"waveform", L"renoise",
                L"maschine", L"komplete", L"kontakt" })
            {
                if (StartsWithNoCase(exe, prefix))
                {
                    return true;
                }
            }

            return false;
        }

        void CheckImageFileExecutionOptions(_Inout_ std::vector<Finding>& findings)
        {
            for (auto const& exe : EnumerateNames(HKEY_LOCAL_MACHINE, IfeoKey, true))
            {
                auto const path = std::wstring{ IfeoKey } + L"\\" + exe;
                auto const audio = IsAudioProgram(exe);

                // Windows starts the "debugger" instead of the program. Some tools use this to
                // stop programs from running at all.
                if (audio)
                {
                    if (auto const debugger = ReadString(HKEY_LOCAL_MACHINE, path, L"Debugger"); debugger.has_value() && !debugger->empty())
                    {
                        Add(findings, L"ifeo_debugger_on_audio_program", Severity::Problem, exe, *debugger);
                    }
                }

                auto const priorityClass = ReadDword(HKEY_LOCAL_MACHINE, path + L"\\PerfOptions", L"CpuPriorityClass");
                auto const ioPriority = ReadDword(HKEY_LOCAL_MACHINE, path + L"\\PerfOptions", L"IoPriority");

                if (priorityClass.has_value() || ioPriority.has_value())
                {
                    std::wstring value{};

                    if (priorityClass.has_value())
                    {
                        value = L"CpuPriorityClass=" + std::to_wstring(*priorityClass);
                    }

                    if (ioPriority.has_value())
                    {
                        value += (value.empty() ? L"" : L" ") + std::wstring{ L"IoPriority=" } + std::to_wstring(*ioPriority);
                    }

                    Add(findings, audio ? L"ifeo_priority_on_audio_program" : L"ifeo_priority",
                        audio ? Severity::Review : Severity::Info, exe, std::move(value));
                }

                // the segment heap for one program, from a forum post about one DAW
                if (auto const heap = ReadDword(HKEY_LOCAL_MACHINE, path, L"FrontEndHeapDebugOptions"))
                {
                    Add(findings, L"ifeo_segment_heap", Severity::Info, exe, Hex(*heap));
                }
            }
        }

        // ------------------------------------------------------------------------------------
        // scheduling, MMCSS, timers and heap

        // Whether an app can still get MMCSS priority for this task. A changed task value can
        // make every request fail (#1281: "Priority" set to 17).
        std::optional<DWORD> MmcssTaskError(_In_z_ wchar_t const* const task) noexcept
        {
            std::optional<DWORD> error{};

            try
            {
                // its own thread, so the caller's priority never changes
                std::thread probe([&error, task]() noexcept
                    {
                        DWORD taskIndex{ 0 };
                        auto const handle = ::AvSetMmThreadCharacteristicsW(task, &taskIndex);

                        if (handle == nullptr)
                        {
                            error = ::GetLastError();
                            return;
                        }

                        ::AvRevertMmThreadCharacteristics(handle);
                    });

                probe.join();
            }
            catch (...)
            {
                return std::nullopt;
            }

            return error;
        }

        void CheckScheduling(_Inout_ std::vector<Finding>& findings)
        {
            for (auto const* const task : { L"Audio", L"Pro Audio" })
            {
                if (auto const error = MmcssTaskError(task))
                {
                    Add(findings, L"mmcss_task_fails", Severity::Problem, task, std::to_wstring(*error));
                }

                // pins every audio thread that asks for this task to some processors
                auto const affinity = ReadDword(HKEY_LOCAL_MACHINE, std::wstring{ SystemProfileKey } + L"\\Tasks\\" + task, L"Affinity");

                if (affinity.has_value() && *affinity != 0)
                {
                    Add(findings, L"mmcss_affinity_set", Severity::Review, task, Hex(*affinity));
                }
            }

            if (auto const value = ReadDword(HKEY_LOCAL_MACHINE, SystemProfileKey, L"SystemResponsiveness");
                value.has_value() && *value != DefaultSystemResponsiveness)
            {
                Add(findings, L"system_responsiveness_changed", Severity::Info, {}, std::to_wstring(*value));
            }

            if (auto const value = ReadDword(HKEY_LOCAL_MACHINE, SystemProfileKey, L"NetworkThrottlingIndex");
                value.has_value() && *value != DefaultNetworkThrottlingIndex)
            {
                Add(findings, L"network_throttling_changed", Severity::Info, {}, Hex(*value));
            }

            if (auto const value = ReadDword(HKEY_LOCAL_MACHINE, LR"(SYSTEM\CurrentControlSet\Control\PriorityControl)", L"Win32PrioritySeparation");
                value.has_value() && *value != DefaultWin32PrioritySeparation)
            {
                Add(findings, L"priority_separation_changed", Severity::Info, {}, Hex(*value));
            }

            if (ReadDword(HKEY_LOCAL_MACHINE, LR"(SYSTEM\CurrentControlSet\Control\Session Manager\kernel)", L"GlobalTimerResolutionRequests") == 1u)
            {
                Add(findings, L"global_timer_resolution", Severity::Info);
            }

            if (ReadDword(HKEY_LOCAL_MACHINE, LR"(SYSTEM\CurrentControlSet\Control\Power\PowerThrottling)", L"PowerThrottlingOff") == 1u)
            {
                Add(findings, L"power_throttling_off", Severity::Info);
            }

            // "bcdedit /set useplatformclock yes" changes this, and slows every timestamp read
            LARGE_INTEGER frequency{};

            if (::QueryPerformanceFrequency(&frequency) && frequency.QuadPart != UsualPerformanceFrequency)
            {
                Add(findings, L"qpc_frequency_unusual", Severity::Review, {}, std::to_wstring(frequency.QuadPart));
            }

            if (ReadDword(HKEY_LOCAL_MACHINE, LR"(SYSTEM\CurrentControlSet\Control\Session Manager\Segment Heap)", L"Enabled") == 1u)
            {
                Add(findings, L"segment_heap_system_wide", Severity::Review);
            }

            if (ReadDword(HKEY_LOCAL_MACHINE, LR"(SOFTWARE\Microsoft\FTH)", L"Enabled") == 0u)
            {
                Add(findings, L"fault_tolerant_heap_off", Severity::Info);
            }
        }

        // ------------------------------------------------------------------------------------
        // Event tracing

        // The MIDI Troubleshooting and Repair app's DPC latency check session. It has to match
        // KernelSession::SessionName in the app's LatencyTraceSession.h.
        constexpr wchar_t LatencyCheckSessionName[] = L"Windows MIDI Services DPC Latency Check";

        // Windows takes a profile sample every 1 ms unless a tool asks for another rate, in 100 ns units
        constexpr ULONG DefaultProfileInterval{ 10'000 };

        void CheckTracing(_Inout_ std::vector<Finding>& findings)
        {
            // Tools such as WPR and xperf can change this for the whole PC, and it stays changed
            // until Windows restarts. It costs nothing until a trace takes samples, but it changes
            // how much detail, and how much overhead, the next one has.
            TRACE_PROFILE_INTERVAL interval{};
            ULONG returned{ 0 };

            if (::TraceQueryInformation(0, TraceSampledProfileIntervalInfo, &interval, sizeof(interval), &returned) == ERROR_SUCCESS &&
                interval.Interval != 0 && interval.Interval != DefaultProfileInterval)
            {
                wchar_t milliseconds[32]{};
                std::swprintf(milliseconds, std::size(milliseconds), L"%.4f", interval.Interval / 10'000.0);

                Add(findings, L"profile_interval_changed", Severity::Info, {}, milliseconds);
            }

            // A latency check whose app was ended in the middle of it keeps recording, and costs
            // processor time, until something stops it or Windows restarts. Without administrator
            // rights, Windows refuses to say anything about a running kernel session except that
            // it exists.
            std::vector<uint8_t> buffer(sizeof(EVENT_TRACE_PROPERTIES) + 2 * 1024 * sizeof(wchar_t));
            auto const properties = reinterpret_cast<EVENT_TRACE_PROPERTIES*>(buffer.data());
            properties->Wnode.BufferSize = static_cast<ULONG>(buffer.size());
            properties->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
            properties->LogFileNameOffset = sizeof(EVENT_TRACE_PROPERTIES) + 1024 * sizeof(wchar_t);

            auto const status = ::ControlTraceW(0, LatencyCheckSessionName, properties, EVENT_TRACE_CONTROL_QUERY);

            if (status == ERROR_SUCCESS || status == ERROR_ACCESS_DENIED || status == ERROR_MORE_DATA)
            {
                Add(findings, L"latency_check_left_running", Severity::Review);
            }
        }

        // ------------------------------------------------------------------------------------
        // Windows Update, edition and policy

        // "2038-01-19T03:14:07Z" to days since 1601, or nothing
        std::optional<uint64_t> DaysFromIsoDate(_In_ std::wstring const& text) noexcept
        {
            SYSTEMTIME time{};
            unsigned int year{ 0 };
            unsigned int month{ 0 };
            unsigned int day{ 0 };

            if (swscanf_s(text.c_str(), L"%4u-%2u-%2u", &year, &month, &day) != 3 ||
                year < 1601 || year > 30827 || month < 1 || month > 12 || day < 1 || day > 31)
            {
                return std::nullopt;
            }

            time.wYear = static_cast<WORD>(year);
            time.wMonth = static_cast<WORD>(month);
            time.wDay = static_cast<WORD>(day);

            FILETIME fileTime{};

            if (!::SystemTimeToFileTime(&time, &fileTime))
            {
                return std::nullopt;
            }

            auto const ticks = (static_cast<uint64_t>(fileTime.dwHighDateTime) << 32) | fileTime.dwLowDateTime;

            return ticks / (10'000'000ull * 60 * 60 * 24);
        }

        uint64_t Today() noexcept
        {
            FILETIME now{};
            ::GetSystemTimeAsFileTime(&now);

            return ((static_cast<uint64_t>(now.dwHighDateTime) << 32) | now.dwLowDateTime) / (10'000'000ull * 60 * 60 * 24);
        }

        void CheckUpdates(_Inout_ std::vector<Finding>& findings)
        {
            // Long-Term Servicing Channel editions: EnterpriseS, EnterpriseSN, IoTEnterpriseS ...
            if (auto const edition = ReadString(HKEY_LOCAL_MACHINE, CurrentVersionKey, L"EditionID"))
            {
                if ((StartsWithNoCase(*edition, L"Enterprise") || StartsWithNoCase(*edition, L"IoTEnterprise")) &&
                    (EndsWithNoCase(*edition, L"S") || EndsWithNoCase(*edition, L"SN") || EndsWithNoCase(*edition, L"SK")))
                {
                    Add(findings, L"ltsc_edition", Severity::Review, {}, *edition);
                }
            }

            std::wstring const auPolicyKey{ std::wstring{ WindowsUpdatePolicyKey } + L"\\AU" };

            // Updates managed by WSUS or Windows Update for Business, through group policy or MDM.
            // Those PCs don't get features that monthly updates bring turned off, MIDI included,
            // unless the admin allows it.
            auto const wsus = ReadString(HKEY_LOCAL_MACHINE, WindowsUpdatePolicyKey, L"WUServer");

            auto managed = (wsus.has_value() && !wsus->empty()) || ReadDword(HKEY_LOCAL_MACHINE, auPolicyKey, L"UseWUServer") == 1u;

            for (auto const* const name : { L"DeferFeatureUpdates", L"DeferQualityUpdates", L"DeferFeatureUpdatesPeriodInDays",
                L"DeferQualityUpdatesPeriodInDays", L"TargetReleaseVersion", L"BranchReadinessLevel" })
            {
                managed = managed ||
                    ReadDword(HKEY_LOCAL_MACHINE, WindowsUpdatePolicyKey, name).has_value() ||
                    ReadDword(HKEY_LOCAL_MACHINE, WindowsUpdateMdmKey, name).has_value() ||
                    ReadString(HKEY_LOCAL_MACHINE, WindowsUpdateMdmKey, name).has_value();
            }

            auto const featuresAllowed =
                ReadDword(HKEY_LOCAL_MACHINE, WindowsUpdatePolicyKey, L"AllowTemporaryEnterpriseFeatureControl") == 1u ||
                ReadDword(HKEY_LOCAL_MACHINE, WindowsUpdateMdmKey, L"AllowTemporaryEnterpriseFeatureControl") == 1u;

            if (managed && !featuresAllowed)
            {
                Add(findings, L"updates_managed_features_off", Severity::Review);
            }

            if (ReadDword(HKEY_LOCAL_MACHINE, auPolicyKey, L"NoAutoUpdate") == 1u)
            {
                Add(findings, L"automatic_updates_off", Severity::Review);
            }

            if (auto const pausedUntil = ReadString(HKEY_LOCAL_MACHINE, LR"(SOFTWARE\Microsoft\WindowsUpdate\UX\Settings)", L"PauseUpdatesExpiryTime"))
            {
                if (auto const days = DaysFromIsoDate(*pausedUntil); days.has_value() && *days > Today())
                {
                    Add(findings, *days > Today() + LongPauseDays ? L"updates_paused_long" : L"updates_paused",
                        *days > Today() + LongPauseDays ? Severity::Review : Severity::Info, {}, pausedUntil->substr(0, 10));
                }
            }

            if (ReadDword(HKEY_LOCAL_MACHINE, WindowsUpdatePolicyKey, L"ExcludeWUDriversInQualityUpdate") == 1u ||
                ReadDword(HKEY_LOCAL_MACHINE, WindowsUpdateMdmKey, L"ExcludeWUDriversInQualityUpdate") == 1u ||
                ReadDword(HKEY_LOCAL_MACHINE, LR"(SOFTWARE\Microsoft\Windows\CurrentVersion\DriverSearching)", L"SearchOrderConfig") == 0u)
            {
                Add(findings, L"driver_updates_blocked", Severity::Review);
            }

            PWSTR domain{ nullptr };
            NETSETUP_JOIN_STATUS joinStatus{ NetSetupUnknownStatus };

            if (::NetGetJoinInformation(nullptr, &domain, &joinStatus) == NERR_Success)
            {
                if (joinStatus == NetSetupDomainName)
                {
                    Add(findings, L"domain_joined", Severity::Info);
                }

                ::NetApiBufferFree(domain);
            }
        }

        // Device installation policy that stops Windows from making the MIDI service's
        // software devices, or from installing MIDI hardware.
        void CheckDeviceInstallRestrictions(_Inout_ std::vector<Finding>& findings)
        {
            std::wstring const key{ DeviceInstallRestrictionsKey };

            auto blocksMidi = ReadDword(HKEY_LOCAL_MACHINE, key, L"DenyUnspecified") == 1u;
            auto restricted = blocksMidi;

            if (ReadDword(HKEY_LOCAL_MACHINE, key, L"DenyDeviceClasses") == 1u)
            {
                restricted = true;

                for (auto const& name : EnumerateNames(HKEY_LOCAL_MACHINE, key + L"\\DenyDeviceClasses", false))
                {
                    auto const value = ReadString(HKEY_LOCAL_MACHINE, key + L"\\DenyDeviceClasses", name.c_str()).value_or(L"");

                    // MEDIA, and SoftwareDevice, which the MIDI service's endpoints are
                    if (ContainsNoCase(value, L"4d36e96c-e325-11ce-bfc1-08002be10318") ||
                        ContainsNoCase(value, L"62f9c741-b25a-46ce-b54c-9bccce08b6f2"))
                    {
                        blocksMidi = true;
                    }
                }
            }

            for (auto const* const listName : { L"DenyDeviceIDs", L"DenyInstanceIDs" })
            {
                if (ReadDword(HKEY_LOCAL_MACHINE, key, listName) != 1u)
                {
                    continue;
                }

                restricted = true;

                for (auto const& name : EnumerateNames(HKEY_LOCAL_MACHINE, key + L"\\" + listName, false))
                {
                    auto const value = ReadString(HKEY_LOCAL_MACHINE, key + L"\\" + listName, name.c_str()).value_or(L"");

                    if (ContainsNoCase(value, L"MIDI") || StartsWithNoCase(value, L"SWD\\"))
                    {
                        blocksMidi = true;
                    }
                }
            }

            if (blocksMidi)
            {
                Add(findings, L"device_install_blocks_midi", Severity::Problem);
            }
            else if (restricted)
            {
                Add(findings, L"device_install_restricted", Severity::Info);
            }
        }

        // ------------------------------------------------------------------------------------
        // network and security

        void CheckNetworkAndSecurity(_Inout_ std::vector<Finding>& findings)
        {
            if (auto const value = ReadDword(HKEY_LOCAL_MACHINE, LR"(SYSTEM\CurrentControlSet\Services\Tcpip6\Parameters)", L"DisabledComponents");
                value.has_value() && *value != 0)
            {
                Add(findings, L"ipv6_disabled", Severity::Info, {}, Hex(*value));
            }

            // LLMNR. It isn't mDNS, which network MIDI uses, but the two are easy to mix up.
            if (ReadDword(HKEY_LOCAL_MACHINE, LR"(SOFTWARE\Policies\Microsoft\Windows NT\DNSClient)", L"EnableMulticast") == 0u)
            {
                Add(findings, L"llmnr_off", Severity::Info);
            }

            // Music apps can't save into Documents unless they're allowed through.
            if (ReadDword(HKEY_LOCAL_MACHINE, LR"(SOFTWARE\Microsoft\Windows Defender\Windows Defender Exploit Guard\Controlled Folder Access)", L"EnableControlledFolderAccess") == 1u ||
                ReadDword(HKEY_LOCAL_MACHINE, LR"(SOFTWARE\Policies\Microsoft\Windows Defender\Windows Defender Exploit Guard\Controlled Folder Access)", L"EnableControlledFolderAccess") == 1u)
            {
                Add(findings, L"controlled_folder_access_on", Severity::Review);
            }
        }

        // ------------------------------------------------------------------------------------
        // signs that a tweak tool or custom Windows build was used

        bool ProgramInstalled(_In_ std::wstring_view const displayNamePrefix) noexcept
        {
            try
            {
                constexpr wchar_t UninstallKey[] = LR"(SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall)";

                for (auto const root : { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER })
                {
                    for (auto const view : { KEY_WOW64_64KEY, KEY_WOW64_32KEY })
                    {
                        HKEY key{ nullptr };

                        if (::RegOpenKeyExW(root, UninstallKey, 0, KEY_READ | view, &key) != ERROR_SUCCESS)
                        {
                            continue;
                        }

                        std::unique_ptr<std::remove_pointer_t<HKEY>, decltype(&::RegCloseKey)> closer{ key, &::RegCloseKey };

                        for (DWORD index = 0; index < 8192; index++)
                        {
                            std::array<wchar_t, 256> subkey{};
                            DWORD length{ static_cast<DWORD>(subkey.size()) };

                            auto const status = ::RegEnumKeyExW(key, index, subkey.data(), &length, nullptr, nullptr, nullptr, nullptr);

                            if (status == ERROR_NO_MORE_ITEMS)
                            {
                                break;
                            }

                            if (status != ERROR_SUCCESS)
                            {
                                continue;
                            }

                            if (auto const name = ReadString(key, subkey.data(), L"DisplayName");
                                name.has_value() && StartsWithNoCase(*name, displayNamePrefix))
                            {
                                return true;
                            }
                        }
                    }
                }
            }
            catch (...)
            {
            }

            return false;
        }

        void CheckTweakTools(_Inout_ std::vector<Finding>& findings, _In_ PowerSettings const& power)
        {
            auto const manufacturer = ReadString(HKEY_LOCAL_MACHINE, LR"(SOFTWARE\Microsoft\Windows\CurrentVersion\OEMInformation)", L"Manufacturer").value_or(L"");

            if (KeyExists(HKEY_LOCAL_MACHINE, LR"(SOFTWARE\AtlasOS)") || KeyExists(HKEY_LOCAL_MACHINE, LR"(SOFTWARE\Atlas)") ||
                EqualsNoCase(manufacturer, L"Atlas Team") || power.PlanKind == power::PlanAtlas)
            {
                Add(findings, L"tweak_tool_found", Severity::Info, L"Atlas OS");
            }

            if (EqualsNoCase(ReadString(HKEY_LOCAL_MACHINE, CurrentVersionKey, L"EditionSubManufacturer").value_or(L""), L"MeetRevision") ||
                EqualsNoCase(manufacturer, L"Revision") || power.PlanKind == power::PlanReviOs)
            {
                Add(findings, L"tweak_tool_found", Severity::Info, L"ReviOS");
            }

            std::array<wchar_t, MAX_PATH> programData{};

            if (::GetEnvironmentVariableW(L"ProgramData", programData.data(), static_cast<DWORD>(programData.size())) != 0)
            {
                std::error_code error{};

                if (std::filesystem::exists(std::filesystem::path{ programData.data() } / L"Optimizer" / L"Optimizer.json", error))
                {
                    Add(findings, L"tweak_tool_found", Severity::Info, L"Optimizer");
                }
            }

            for (auto const* const program : { L"Process Lasso", L"ParkControl" })
            {
                if (ProgramInstalled(program))
                {
                    Add(findings, L"tweak_tool_found", Severity::Info, program);
                }
            }
        }

        // ------------------------------------------------------------------------------------
        // power

        // {54533251-82be-4824-96c1-47b60b740d00} and the settings in it
        constexpr GUID ProcessorSubgroup{ 0x54533251, 0x82be, 0x4824, { 0x96, 0xc1, 0x47, 0xb6, 0x0b, 0x74, 0x0d, 0x00 } };
        constexpr GUID ProcessorMinimum{ 0x893dee8e, 0x2bef, 0x41e0, { 0x89, 0xc6, 0xb5, 0x5d, 0x09, 0x29, 0x96, 0x4c } };
        constexpr GUID ProcessorMaximum{ 0xbc5038f7, 0x23e0, 0x4960, { 0x96, 0xda, 0x33, 0xab, 0xaf, 0x59, 0x35, 0xec } };
        constexpr GUID CoreParkingMinimumCores{ 0x0cc5b647, 0xc1df, 0x4637, { 0x89, 0x1a, 0xde, 0xc3, 0x5c, 0x31, 0x85, 0x83 } };

        constexpr GUID UsbSubgroup{ 0x2a737441, 0x1930, 0x4402, { 0x8d, 0x77, 0xb2, 0xbe, 0xbb, 0xa3, 0x08, 0xa3 } };
        constexpr GUID UsbSelectiveSuspend{ 0x48e6b7a6, 0x50f5, 0x4782, { 0xa5, 0xd4, 0x53, 0xbb, 0x8f, 0x07, 0xe2, 0x26 } };

        constexpr GUID PcieSubgroup{ 0x501a4d13, 0x42af, 0x4429, { 0x9f, 0xd1, 0xa8, 0x21, 0x8c, 0x26, 0x8e, 0x20 } };
        constexpr GUID PcieLinkPowerManagement{ 0xee12f906, 0xd277, 0x404b, { 0xb6, 0xda, 0xe5, 0xfa, 0x1a, 0x57, 0x6d, 0xf5 } };

        std::optional<uint32_t> ReadPowerValue(_In_ GUID const& plan, _In_ GUID const& subgroup, _In_ GUID const& setting, _In_ bool const pluggedIn) noexcept
        {
            DWORD value{ 0 };

            auto const status = pluggedIn ?
                ::PowerReadACValueIndex(nullptr, &plan, &subgroup, &setting, &value) :
                ::PowerReadDCValueIndex(nullptr, &plan, &subgroup, &setting, &value);

            if (status != ERROR_SUCCESS)
            {
                return std::nullopt;
            }

            return value;
        }

        std::wstring PlanKind(_In_ std::wstring const& id, _In_ std::wstring const& name)
        {
            struct KnownPlan
            {
                wchar_t const* Id;
                wchar_t const* Kind;
            };

            KnownPlan const plans[] =
            {
                { L"381b4222-f694-41f0-9685-ff5bb260df2e", power::PlanBalanced },
                { L"8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c", power::PlanHighPerformance },
                { L"a1841308-3541-4fab-bc81-f71556f20b4a", power::PlanPowerSaver },
                { L"e9a42b02-d5df-448d-aa00-03f14749eb61", power::PlanUltimatePerformance },
                { L"11111111-1111-1111-1111-111111111111", power::PlanAtlas },
                { L"6a93ec26-284d-4943-9fc4-c9616def55c6", power::PlanReviOs },
            };

            for (auto const& plan : plans)
            {
                if (EqualsNoCase(id, plan.Id))
                {
                    return plan.Kind;
                }
            }

            return ContainsNoCase(name, L"Bitsum") ? power::PlanBitsum : power::PlanCustom;
        }

        // the Settings power mode, which Windows keeps as an "overlay" on the Balanced plan
        std::wstring PowerMode(_In_ std::wstring const& planKind, _In_z_ wchar_t const* const valueName)
        {
            if (planKind != power::PlanBalanced)
            {
                return power::ModeNotUsed;
            }

            auto const overlay = ReadString(HKEY_LOCAL_MACHINE, LR"(SYSTEM\CurrentControlSet\Control\Power\User\PowerSchemes)", valueName).value_or(L"");

            if (overlay.empty() || EqualsNoCase(overlay, L"00000000-0000-0000-0000-000000000000"))
            {
                return power::ModeBalanced;
            }

            if (EqualsNoCase(overlay, L"961cc777-2547-4f9d-8174-7d86181b8a7a"))
            {
                return power::ModeBestEfficiency;
            }

            if (EqualsNoCase(overlay, L"ded574b5-45a0-4f42-8737-46345c09c238"))
            {
                return power::ModeBestPerformance;
            }

            return power::ModeUnknown;
        }

        bool IsArm64() noexcept
        {
            USHORT processMachine{ 0 };
            USHORT nativeMachine{ 0 };

            if (::IsWow64Process2(::GetCurrentProcess(), &processMachine, &nativeMachine))
            {
                return nativeMachine == IMAGE_FILE_MACHINE_ARM64;
            }

            SYSTEM_INFO info{};
            ::GetNativeSystemInfo(&info);

            return info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64;
        }

        PowerSettings ReadPowerSettings() noexcept
        {
            PowerSettings settings{};

            try
            {
                settings.Arm64 = IsArm64();
                settings.UsbMidiDevicePresent = UsbMidiDevicePresent();

                SYSTEM_POWER_STATUS status{};

                if (::GetSystemPowerStatus(&status) && status.ACLineStatus != 255)
                {
                    settings.OnBatteryKnown = true;
                    settings.OnBattery = status.ACLineStatus == 0;
                }

                SYSTEM_POWER_CAPABILITIES capabilities{};

                if (::CallNtPowerInformation(SystemPowerCapabilities, nullptr, 0, &capabilities, sizeof(capabilities)) == 0)
                {
                    settings.ModernStandby = capabilities.AoAc != FALSE;
                    settings.HasBattery = capabilities.SystemBatteriesPresent != FALSE;
                }

                GUID* active{ nullptr };

                if (::PowerGetActiveScheme(nullptr, &active) != ERROR_SUCCESS || active == nullptr)
                {
                    return settings;
                }

                GUID const plan{ *active };
                ::LocalFree(active);

                settings.Known = true;
                settings.PlanId = GuidText(plan);

                std::array<wchar_t, 256> name{};
                DWORD size{ static_cast<DWORD>((name.size() - 1) * sizeof(wchar_t)) };

                if (::PowerReadFriendlyName(nullptr, &plan, nullptr, nullptr, reinterpret_cast<UCHAR*>(name.data()), &size) == ERROR_SUCCESS)
                {
                    settings.PlanName = name.data();
                }

                settings.PlanKind = PlanKind(settings.PlanId, settings.PlanName);
                settings.PowerModePluggedIn = PowerMode(settings.PlanKind, L"ActiveOverlayAcPowerScheme");
                settings.PowerModeOnBattery = PowerMode(settings.PlanKind, L"ActiveOverlayDcPowerScheme");

                settings.ProcessorMinimumPluggedIn = ReadPowerValue(plan, ProcessorSubgroup, ProcessorMinimum, true);
                settings.ProcessorMaximumPluggedIn = ReadPowerValue(plan, ProcessorSubgroup, ProcessorMaximum, true);
                settings.ProcessorMaximumOnBattery = ReadPowerValue(plan, ProcessorSubgroup, ProcessorMaximum, false);
                settings.CoreParkingMinimumCoresPluggedIn = ReadPowerValue(plan, ProcessorSubgroup, CoreParkingMinimumCores, true);
                settings.UsbSelectiveSuspendPluggedIn = ReadPowerValue(plan, UsbSubgroup, UsbSelectiveSuspend, true);
                settings.UsbSelectiveSuspendOnBattery = ReadPowerValue(plan, UsbSubgroup, UsbSelectiveSuspend, false);
                settings.PcieLinkPowerManagementPluggedIn = ReadPowerValue(plan, PcieSubgroup, PcieLinkPowerManagement, true);
            }
            catch (...)
            {
            }

            return settings;
        }

        void CheckPower(_Inout_ std::vector<Finding>& findings, _In_ PowerSettings const& power)
        {
            if (!power.Known)
            {
                return;
            }

            auto const powerSaverPlan = power.PlanKind == power::PlanPowerSaver;
            auto const modeNow = power.OnBattery ? power.PowerModeOnBattery : power.PowerModePluggedIn;

            // Snapdragon PCs keep their cores at a fraction of their speed in this mode, which
            // causes dropouts and late MIDI
            if (power.Arm64 && (powerSaverPlan || modeNow == power::ModeBestEfficiency))
            {
                Add(findings, L"arm_power_saving", Severity::Review, power.PlanName, modeNow);
            }
            else if (!power.OnBattery && (powerSaverPlan || power.PowerModePluggedIn == power::ModeBestEfficiency))
            {
                Add(findings, L"power_saving_plugged_in", Severity::Info, power.PlanName, power.PowerModePluggedIn);
            }

            if (power.PlanKind != power::PlanBalanced && power.PlanKind != power::PlanHighPerformance &&
                power.PlanKind != power::PlanPowerSaver && power.PlanKind != power::PlanUltimatePerformance)
            {
                Add(findings, L"custom_power_plan", Severity::Info, power.PlanName, power.PlanId);
            }

            if (power.ProcessorMaximumPluggedIn.has_value() && *power.ProcessorMaximumPluggedIn < 100)
            {
                Add(findings, L"processor_maximum_below_100", Severity::Info, power.PlanName, std::to_wstring(*power.ProcessorMaximumPluggedIn));
            }

            // Lots of USB devices don't come back cleanly from selective suspend, and then drop
            // off or stop sending MIDI.
            if (power.UsbMidiDevicePresent && power.UsbSelectiveSuspendPluggedIn == 1u)
            {
                Add(findings, L"usb_selective_suspend_on", Severity::Review, power.PlanName);
            }
        }
    }

    Results RunSystemChecks() noexcept
    {
        Results results{};

        // Each part is on its own, so one that fails leaves the rest of the report.
        auto const run = [&results](auto&& check) noexcept
            {
                try
                {
                    check(results.Findings);
                }
                catch (...)
                {
                }
            };

        results.Power = ReadPowerSettings();

        run(CheckServices);
        run(CheckDisabledDevices);
        run(CheckImageFileExecutionOptions);
        run(CheckScheduling);
        run(CheckUpdates);
        run(CheckDeviceInstallRestrictions);
        run(CheckNetworkAndSecurity);
        run(CheckTracing);
        run([&results](std::vector<Finding>& findings) { CheckPower(findings, results.Power); });
        run([&results](std::vector<Finding>& findings) { CheckTweakTools(findings, results.Power); });

        try
        {
            // the worst first, and otherwise in the order they were found
            std::stable_sort(results.Findings.begin(), results.Findings.end(), [](Finding const& left, Finding const& right)
                {
                    return static_cast<int>(left.Level) > static_cast<int>(right.Level);
                });
        }
        catch (...)
        {
        }

        return results;
    }

    _Use_decl_annotations_
    std::wstring_view SeverityName(Severity const severity) noexcept
    {
        switch (severity)
        {
        case Severity::Problem: return L"problem";
        case Severity::Review:  return L"review";
        case Severity::Info:
        default:                return L"info";
        }
    }
}
