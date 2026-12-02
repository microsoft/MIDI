// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// See EmergencyCapture.h. The files it writes aren't localized: developers and support
// engineers read them, and scripts may too.

#include "pch.h"
#include "EmergencyCapture.h"

#include "ClientProcesses.h"
#include "ProcessRunner.h"
#include "ServiceControl.h"
#include "ToolPaths.h"
#include "ZipArchive.h"

#include <dbghelp.h>
#include <winevt.h>

#include <filesystem>

#pragma comment(lib, "wevtapi.lib")

namespace miditroubleshooter::emergency
{
    namespace
    {
        // mididiag gives up on a service that doesn't answer well before this
        constexpr std::chrono::seconds MidiDiagTimeout{ 180 };
        constexpr std::chrono::seconds MidiKsInfoTimeout{ 120 };

        // the most events read from each log, newest first
        constexpr uint32_t MaximumEvents{ 500 };

        // the services MIDI depends on, and the ones whose state explains a freeze
        constexpr std::array<wchar_t const*, 9> ServiceNames{
            L"MidiSrv",
            L"RpcSs",
            L"RpcEptMapper",
            L"DcomLaunch",
            L"PlugPlay",
            L"AudioSrv",
            L"AudioEndpointBuilder",
            L"Dnscache",
            L"bthserv",
        };

        struct EventHandle
        {
            EVT_HANDLE Handle{ nullptr };

            EventHandle() = default;
            explicit EventHandle(_In_opt_ EVT_HANDLE const handle) noexcept : Handle{ handle } {}
            EventHandle(EventHandle const&) = delete;
            EventHandle& operator=(EventHandle const&) = delete;

            ~EventHandle()
            {
                if (Handle != nullptr)
                {
                    ::EvtClose(Handle);
                }
            }
        };

        std::wstring LocalTime(_In_ SYSTEMTIME const& time)
        {
            return std::format(L"{:04}-{:02}-{:02} {:02}:{:02}:{:02}",
                time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
        }

        std::wstring Now()
        {
            SYSTEMTIME now{};
            ::GetLocalTime(&now);

            return LocalTime(now);
        }

        std::wstring FileTimeText(_In_ uint64_t const fileTime)
        {
            FILETIME utc{};
            utc.dwLowDateTime = static_cast<DWORD>(fileTime);
            utc.dwHighDateTime = static_cast<DWORD>(fileTime >> 32);

            SYSTEMTIME utcTime{};
            SYSTEMTIME local{};

            if (!::FileTimeToSystemTime(&utc, &utcTime) || !::SystemTimeToTzSpecificLocalTime(nullptr, &utcTime, &local))
            {
                return {};
            }

            return LocalTime(local);
        }

        std::wstring ErrorText(_In_ DWORD const error)
        {
            wchar_t* buffer{ nullptr };

            auto const length = ::FormatMessageW(
                FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                nullptr, error, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);

            std::wstring text{};

            if (length > 0 && buffer != nullptr)
            {
                text.assign(buffer, length);
            }

            if (buffer != nullptr)
            {
                ::LocalFree(buffer);
            }

            while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' ' || text.back() == L'.'))
            {
                text.pop_back();
            }

            return std::format(L"0x{:08X} {}", error, text);
        }

        bool WriteTextFile(_In_ std::filesystem::path const& path, _In_ std::wstring const& text) noexcept
        {
            try
            {
                std::string utf8{};

                if (!text.empty())
                {
                    auto const required = ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);

                    if (required > 0)
                    {
                        utf8.resize(static_cast<size_t>(required));
                        ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), utf8.data(), required, nullptr, nullptr);
                    }
                }

                std::ofstream stream{ path, std::ios::binary | std::ios::trunc };

                if (!stream.is_open())
                {
                    return false;
                }

                constexpr char byteOrderMark[]{ '\xEF', '\xBB', '\xBF' };

                stream.write(byteOrderMark, sizeof(byteOrderMark));
                stream.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));

                return stream.good();
            }
            catch (...)
            {
                return false;
            }
        }

        std::wstring CreateWorkFolder()
        {
            wchar_t tempFolder[MAX_PATH + 1]{};

            if (::GetTempPathW(ARRAYSIZE(tempFolder), tempFolder) == 0)
            {
                return {};
            }

            SYSTEMTIME now{};
            ::GetLocalTime(&now);

            // the temp path already ends with a backslash
            auto const folder = std::format(L"{}midi-state-{:04}{:02}{:02}-{:02}{:02}{:02}-{}",
                tempFolder, now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, ::GetCurrentProcessId());

            return ::CreateDirectoryW(folder.c_str(), nullptr) ? folder : std::wstring{};
        }

        // An administrator holds it, but it starts switched off, and the processes being dumped
        // run as other accounts.
        void EnableDebugPrivilege() noexcept
        {
            wil::unique_handle token{};

            if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, token.put()))
            {
                return;
            }

            TOKEN_PRIVILEGES privileges{};
            privileges.PrivilegeCount = 1;
            privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

            if (::LookupPrivilegeValueW(nullptr, SE_DEBUG_NAME, &privileges.Privileges[0].Luid))
            {
                ::AdjustTokenPrivileges(token.get(), FALSE, &privileges, sizeof(privileges), nullptr, nullptr);
            }
        }

        // A visible window of the process that has stopped responding to Windows, which is what
        // a frozen app looks like to the person using it.
        bool HasHungWindow(_In_ DWORD const processId) noexcept
        {
            struct Search
            {
                DWORD ProcessId{ 0 };
                bool Hung{ false };
            };

            Search search{};
            search.ProcessId = processId;

            ::EnumWindows([](HWND window, LPARAM parameter) -> BOOL
                {
                    auto& state = *reinterpret_cast<Search*>(parameter);

                    DWORD owner{ 0 };
                    ::GetWindowThreadProcessId(window, &owner);

                    if (owner == state.ProcessId && ::IsWindowVisible(window) && ::IsHungAppWindow(window))
                    {
                        state.Hung = true;
                        return FALSE;
                    }

                    return TRUE;
                }, reinterpret_cast<LPARAM>(&search));

            return search.Hung;
        }

        // Every thread's stack and the handles, without the heap. That shows which call a frozen
        // app is waiting in, and stays small even for a DAW using gigabytes of memory.
        std::wstring WriteThreadDump(_In_ DWORD const processId, _In_ std::filesystem::path const& path)
        {
            wil::unique_handle process{ ::OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUP_HANDLE, FALSE, processId) };

            if (!process)
            {
                return ErrorText(::GetLastError());
            }

            wil::unique_hfile file{ ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr) };

            if (!file)
            {
                return ErrorText(::GetLastError());
            }

            auto const dumpType = static_cast<MINIDUMP_TYPE>(
                MiniDumpWithThreadInfo |
                MiniDumpWithHandleData |
                MiniDumpWithUnloadedModules |
                MiniDumpWithProcessThreadData);

            if (!::MiniDumpWriteDump(process.get(), processId, file.get(), dumpType, nullptr, nullptr, nullptr))
            {
                auto const error = ::GetLastError();

                file.reset();
                ::DeleteFileW(path.c_str());

                return ErrorText(error);
            }

            return {};
        }

        std::wstring_view StateName(_In_ DWORD const state) noexcept
        {
            switch (state)
            {
            case SERVICE_STOPPED:          return L"stopped";
            case SERVICE_START_PENDING:    return L"start_pending";
            case SERVICE_STOP_PENDING:     return L"stop_pending";
            case SERVICE_RUNNING:          return L"running";
            case SERVICE_CONTINUE_PENDING: return L"continue_pending";
            case SERVICE_PAUSE_PENDING:    return L"pause_pending";
            case SERVICE_PAUSED:           return L"paused";
            default:                       return L"unknown";
            }
        }

        std::wstring_view StartName(_In_ DWORD const start) noexcept
        {
            switch (start)
            {
            case SERVICE_BOOT_START:   return L"boot";
            case SERVICE_SYSTEM_START: return L"system";
            case SERVICE_AUTO_START:   return L"automatic";
            case SERVICE_DEMAND_START: return L"manual";
            case SERVICE_DISABLED:     return L"disabled";
            default:                   return L"unknown";
            }
        }

        std::wstring DescribeServices()
        {
            std::wstring report{ L"Services MIDI depends on, when the capture started\r\n==================================================\r\n\r\n" };

            wil::unique_schandle manager{ ::OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT) };

            if (!manager)
            {
                report += std::format(L"service control manager: {}\r\n", ErrorText(::GetLastError()));
                return report;
            }

            for (auto const name : ServiceNames)
            {
                wil::unique_schandle service{ ::OpenServiceW(manager.get(), name, SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG) };

                if (!service)
                {
                    report += std::format(L"{}: {}\r\n", name, ErrorText(::GetLastError()));
                    continue;
                }

                SERVICE_STATUS_PROCESS status{};
                DWORD needed{ 0 };

                if (!::QueryServiceStatusEx(service.get(), SC_STATUS_PROCESS_INFO, reinterpret_cast<BYTE*>(&status), sizeof(status), &needed))
                {
                    report += std::format(L"{}: {}\r\n", name, ErrorText(::GetLastError()));
                    continue;
                }

                std::wstring start{ L"unknown" };

                ::QueryServiceConfigW(service.get(), nullptr, 0, &needed);

                if (needed > 0)
                {
                    std::vector<uint8_t> buffer(needed);
                    auto const config = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buffer.data());

                    if (::QueryServiceConfigW(service.get(), config, needed, &needed))
                    {
                        start = StartName(config->dwStartType);
                    }
                }

                // a pending state whose checkpoint never moves is a service that stopped responding
                report += std::format(L"{}: state={} start={} pid={} exit_code={} service_exit_code={} checkpoint={} wait_hint_ms={}\r\n",
                    name, StateName(status.dwCurrentState), start, status.dwProcessId,
                    status.dwWin32ExitCode, status.dwServiceSpecificExitCode, status.dwCheckPoint, status.dwWaitHint);
            }

            return report;
        }

        std::wstring_view LevelName(_In_ uint8_t const level) noexcept
        {
            switch (level)
            {
            case 1:  return L"Critical";
            case 2:  return L"Error";
            case 3:  return L"Warning";
            default: return L"Other";
            }
        }

        // The message as Event Viewer shows it, or nothing when the provider has no message for it.
        std::wstring EventMessage(
            _In_ EVT_HANDLE const event,
            _In_ std::wstring const& provider,
            _Inout_ std::unordered_map<std::wstring, std::shared_ptr<EventHandle>>& publishers)
        {
            auto found = publishers.find(provider);

            if (found == publishers.end())
            {
                auto const metadata = std::make_shared<EventHandle>(::EvtOpenPublisherMetadata(nullptr, provider.c_str(), nullptr, 0, 0));
                found = publishers.emplace(provider, metadata).first;
            }

            if (found->second->Handle == nullptr)
            {
                return {};
            }

            DWORD used{ 0 };
            ::EvtFormatMessage(found->second->Handle, event, 0, 0, nullptr, EvtFormatMessageEvent, 0, nullptr, &used);

            if (used == 0)
            {
                return {};
            }

            std::wstring message(used, L'\0');

            // an insert it couldn't fill in still leaves the rest of the message
            if (!::EvtFormatMessage(found->second->Handle, event, 0, 0, nullptr, EvtFormatMessageEvent, used, message.data(), &used))
            {
                auto const error = ::GetLastError();

                if (error != ERROR_EVT_UNRESOLVED_VALUE_INSERT && error != ERROR_EVT_UNRESOLVED_PARAMETER_INSERT &&
                    error != ERROR_EVT_MAX_INSERTS_REACHED)
                {
                    return {};
                }
            }

            message.resize(wcsnlen(message.c_str(), message.size()));

            // one event per paragraph, so a message's own line breaks become spaces
            for (auto& character : message)
            {
                if (character == L'\r' || character == L'\n' || character == L'\t')
                {
                    character = L' ';
                }
            }

            return message;
        }

        std::wstring DescribeEvents(_In_ wchar_t const* const channel)
        {
            auto report = std::format(L"{} log: critical, error and warning events from the last hour, newest first\r\n\r\n", channel);

            EventHandle results{ ::EvtQuery(nullptr, channel,
                L"*[System[(Level=1 or Level=2 or Level=3) and TimeCreated[timediff(@SystemTime) <= 3600000]]]",
                EvtQueryChannelPath | EvtQueryReverseDirection) };

            if (results.Handle == nullptr)
            {
                report += std::format(L"could not read the log: {}\r\n", ErrorText(::GetLastError()));
                return report;
            }

            EventHandle context{ ::EvtCreateRenderContext(0, nullptr, EvtRenderContextSystem) };

            if (context.Handle == nullptr)
            {
                report += std::format(L"could not read the log: {}\r\n", ErrorText(::GetLastError()));
                return report;
            }

            std::unordered_map<std::wstring, std::shared_ptr<EventHandle>> publishers{};
            std::vector<uint8_t> buffer(4096);

            uint32_t count{ 0 };

            while (count < MaximumEvents)
            {
                std::array<EVT_HANDLE, 32> events{};
                DWORD returned{ 0 };

                if (!::EvtNext(results.Handle, static_cast<DWORD>(events.size()), events.data(), 5000, 0, &returned))
                {
                    break;
                }

                for (DWORD i = 0; i < returned; i++)
                {
                    EventHandle event{ events[i] };

                    if (count >= MaximumEvents)
                    {
                        continue;
                    }

                    DWORD used{ 0 };
                    DWORD properties{ 0 };

                    if (!::EvtRender(context.Handle, event.Handle, EvtRenderEventValues, static_cast<DWORD>(buffer.size()), buffer.data(), &used, &properties))
                    {
                        if (::GetLastError() != ERROR_INSUFFICIENT_BUFFER)
                        {
                            continue;
                        }

                        buffer.resize(used);

                        if (!::EvtRender(context.Handle, event.Handle, EvtRenderEventValues, static_cast<DWORD>(buffer.size()), buffer.data(), &used, &properties))
                        {
                            continue;
                        }
                    }

                    if (properties <= EvtSystemTimeCreated)
                    {
                        continue;
                    }

                    auto const values = reinterpret_cast<EVT_VARIANT const*>(buffer.data());

                    std::wstring const provider = values[EvtSystemProviderName].Type == EvtVarTypeString && values[EvtSystemProviderName].StringVal != nullptr ?
                        values[EvtSystemProviderName].StringVal : L"";
                    auto const id = values[EvtSystemEventID].Type == EvtVarTypeUInt16 ? values[EvtSystemEventID].UInt16Val : 0;
                    uint8_t const level = values[EvtSystemLevel].Type == EvtVarTypeByte ? values[EvtSystemLevel].ByteVal : uint8_t{ 0 };
                    auto const time = values[EvtSystemTimeCreated].Type == EvtVarTypeFileTime ? values[EvtSystemTimeCreated].FileTimeVal : 0;

                    auto const message = provider.empty() ? std::wstring{} : EventMessage(event.Handle, provider, publishers);

                    report += std::format(L"{}  {}  {}  id={}\r\n  {}\r\n\r\n",
                        FileTimeText(time), LevelName(level), provider, id, message.empty() ? std::wstring{ L"(no message)" } : message);

                    count++;
                }
            }

            if (count == 0)
            {
                report += L"none\r\n";
            }

            return report;
        }

        // the report itself, then how it ended, so a cut-off report says so
        std::wstring ToolOutput(_In_ std::wstring_view const toolName, _In_ std::wstring const& toolPath, _In_ ProcessResult const& result)
        {
            if (toolPath.empty())
            {
                return std::format(L"{} was not found on this PC.\r\n", toolName);
            }

            if (!result.Started)
            {
                return std::format(L"{} could not be started: {}\r\n", toolName, result.ErrorMessage);
            }

            auto text = result.Output;

            text += std::format(L"\r\n\r\n{}: {}\r\n", toolName, result.TimedOut ?
                std::wstring{ L"stopped by the capture after its time limit; the report above is incomplete" } :
                std::format(L"exited with code 0x{:08X}", result.ExitCode));

            return text;
        }
    }

    _Use_decl_annotations_
    CaptureResult Capture(CaptureContext const& context, ProgressHandler const& progress) noexcept
    {
        CaptureResult result{};

        try
        {
            auto const report = [&progress](Step const step) noexcept
                {
                    try
                    {
                        if (progress)
                        {
                            progress(step);
                        }
                    }
                    catch (...)
                    {
                    }
                };

            auto const started = Now();

            result.Folder = CreateWorkFolder();

            if (result.Folder.empty())
            {
                return result;
            }

            std::filesystem::path const folder{ result.Folder };
            std::wstring summary{};

            // ---- the MIDI service, before anything else talks to it
            report(Step::ServiceDump);

            auto const serviceDump = WriteMidiServiceDump((folder / L"midisrv.dmp").wstring());
            result.ServiceDumped = serviceDump.Succeeded;
            result.ServiceDumpError = serviceDump.ErrorMessage;

            auto const serviceDumped = Now();

            // ---- the apps using MIDI, which are usually the ones that froze
            report(Step::AppDumps);

            EnableDebugPrivilege();

            auto const apps = FindProcessesUsingMidi();
            result.AppsFound = static_cast<uint32_t>(apps.size());

            std::wstring appDumps{};

            for (auto const& app : apps)
            {
                // WinMM loads its MIDI driver for any program that plays sound, so a program with
                // only that is dumped when it looks frozen, which is when it matters
                if (!LoadsMidiLibrary(app) && !HasHungWindow(app.ProcessId))
                {
                    appDumps += std::format(L"  {} (process {}): not dumped, has only WinMM's drivers loaded and isn't frozen\r\n", app.ImageName, app.ProcessId);
                    continue;
                }

                result.AppsToDump++;

                auto const stem = std::filesystem::path{ app.ImageName }.stem().wstring();
                auto const name = std::format(L"app-{}-{}.dmp", stem, app.ProcessId);
                auto const error = WriteThreadDump(app.ProcessId, folder / name);

                if (error.empty())
                {
                    result.AppsDumped++;
                    appDumps += std::format(L"  {} (process {}): {}\r\n", app.ImageName, app.ProcessId, name);
                }
                else
                {
                    appDumps += std::format(L"  {} (process {}): not dumped, {}\r\n", app.ImageName, app.ProcessId, error);
                }
            }

            WriteTextFile(folder / L"midi-processes.txt", DescribeProcessesUsingMidi(apps));

            // ---- what Windows knows, which doesn't depend on the service answering
            report(Step::Services);
            WriteTextFile(folder / L"services.txt", DescribeServices());

            report(Step::EventLog);
            WriteTextFile(folder / L"eventlog.txt", DescribeEvents(L"System") + L"\r\n\r\n" + DescribeEvents(L"Application"));

            // ---- the reports, which talk to the service and drivers, and so can hang
            auto const tools = GetToolLocations();

            report(Step::MidiDiag);

            ProcessResult midiDiag{};

            if (!tools.MidiDiag.empty())
            {
                midiDiag = RunCapture(tools.MidiDiag, L"", MidiDiagTimeout);
            }

            WriteTextFile(folder / L"mididiag.txt", ToolOutput(L"mididiag", tools.MidiDiag, midiDiag));

            report(Step::MidiKsInfo);

            ProcessResult midiKsInfo{};

            if (!tools.MidiKsInfo.empty())
            {
                midiKsInfo = RunCapture(tools.MidiKsInfo, L"", MidiKsInfoTimeout);
            }

            WriteTextFile(folder / L"midiksinfo.txt", ToolOutput(L"midiksinfo", tools.MidiKsInfo, midiKsInfo));

            // ---- what's in the package, and anything that didn't work
            summary += L"Windows MIDI Services: MIDI state capture\r\n";
            summary += L"=========================================\r\n\r\n";
            summary += std::format(L"started             : {}\r\n", started);
            summary += std::format(L"service dumped at   : {}\r\n", serviceDumped);
            summary += std::format(L"finished            : {}\r\n", Now());
            summary += std::format(L"tool version        : {}\r\n", context.ToolVersion);
            summary += std::format(L"windows             : {}\r\n", context.WindowsVersion);
            summary += std::format(L"elevated            : {}\r\n\r\n", context.Elevated ? L"true" : L"false");

            summary += std::format(L"midisrv.dmp         : {}\r\n", serviceDump.Succeeded ?
                std::wstring{ L"full memory dump of the MIDI service" } :
                std::format(L"not written, {}", serviceDump.ErrorMessage));

            summary += std::format(L"app dumps           : {} of {} apps using MIDI, threads and handles only\r\n", result.AppsDumped, result.AppsToDump);
            summary += appDumps;

            summary += L"midi-processes.txt  : processes with MIDI APIs or drivers loaded, and those modules' versions\r\n";
            summary += L"services.txt        : state of the MIDI service and the services it needs\r\n";
            summary += L"eventlog.txt        : System and Application log errors and warnings from the last hour\r\n";
            summary += std::format(L"mididiag.txt        : {}\r\n", midiDiag.TimedOut ? L"mididiag report, stopped at its time limit" : L"mididiag report");
            summary += std::format(L"midiksinfo.txt      : {}\r\n", midiKsInfo.TimedOut ? L"midiksinfo report, stopped at its time limit" : L"midiksinfo report");

            WriteTextFile(folder / L"capture.txt", summary);

            report(Step::Done);
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to capture the MIDI state.")

        return result;
    }

    _Use_decl_annotations_
    bool ZipFolder(std::wstring const& folder, std::wstring const& zipPath) noexcept
    {
        try
        {
            midiapp::ZipWriter zip{};

            if (zip.Create(zipPath) != midiapp::ZipStatus::Written)
            {
                return false;
            }

            // the summary first, so it's the first thing anyone opening the zip sees
            std::vector<std::filesystem::path> files{};

            for (auto const& entry : std::filesystem::directory_iterator{ folder })
            {
                if (entry.is_regular_file())
                {
                    files.push_back(entry.path());
                }
            }

            std::stable_partition(files.begin(), files.end(), [](std::filesystem::path const& path)
                {
                    return _wcsicmp(path.filename().c_str(), L"capture.txt") == 0;
                });

            for (auto const& file : files)
            {
                if (zip.AddFile(file.filename().wstring(), file, midiapp::ZipCompression::Deflate) != midiapp::ZipStatus::Written)
                {
                    zip.Finish();
                    ::DeleteFileW(zipPath.c_str());
                    return false;
                }
            }

            if (zip.Finish() != midiapp::ZipStatus::Written)
            {
                ::DeleteFileW(zipPath.c_str());
                return false;
            }

            return true;
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to zip the MIDI state capture.")

        ::DeleteFileW(zipPath.c_str());

        return false;
    }

    _Use_decl_annotations_
    void DeleteFolder(std::wstring const& folder) noexcept
    {
        try
        {
            if (!folder.empty())
            {
                std::error_code error{};
                std::filesystem::remove_all(folder, error);
            }
        }
        catch (...)
        {
        }
    }

    std::wstring SuggestedFileName()
    {
        SYSTEMTIME now{};
        ::GetLocalTime(&now);

        return std::format(L"midi-state-{:04}{:02}{:02}-{:02}{:02}{:02}.zip",
            now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    }
}
