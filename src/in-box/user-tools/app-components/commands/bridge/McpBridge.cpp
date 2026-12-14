// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include <windows.h>
#include <tlhelp32.h>
#include <wil/cppwinrt.h>
#include <wil/resource.h>
#include <wil/result_macros.h>
#include <winrt/Windows.Foundation.h>
#include "McpPipe.h"
#include "McpProtocol.h"
#include "resource.h"
#include <array>
#include <atomic>
#include <cstdio>
#include <thread>

namespace
{
    using namespace commandkit::mcp;

    void Diagnostic(_In_ UINT id) noexcept
    {
        wchar_t const* value{};
        auto const length = LoadStringW(GetModuleHandleW(nullptr), id, reinterpret_cast<LPWSTR>(&value), 0);
        if (length)
        {
            try
            {
                auto text = winrt::to_string(std::wstring_view{ value, static_cast<size_t>(length) });
                fwrite(text.data(), 1, text.size(), stderr);
                fflush(stderr);
            }
            catch (...) { LOG_CAUGHT_EXCEPTION(); }
        }
        else { LOG_LAST_ERROR(); }
    }

    std::wstring ParentPath()
    {
        wil::unique_hfile snapshot{ CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0) };
        THROW_LAST_ERROR_IF(!snapshot);
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        THROW_IF_WIN32_BOOL_FALSE(Process32FirstW(snapshot.get(), &entry));
        do
        {
            if (entry.th32ProcessID != GetCurrentProcessId()) { continue; }
            wil::unique_handle parent{ OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ParentProcessID) };
            THROW_LAST_ERROR_IF(!parent);
            FILETIME parentCreated{}, childCreated{}, exit{}, kernel{}, user{};
            THROW_IF_WIN32_BOOL_FALSE(GetProcessTimes(parent.get(), &parentCreated, &exit, &kernel, &user));
            THROW_IF_WIN32_BOOL_FALSE(GetProcessTimes(GetCurrentProcess(), &childCreated, &exit, &kernel, &user));
            THROW_HR_IF(HRESULT_FROM_WIN32(ERROR_INVALID_DATA), CompareFileTime(&parentCreated, &childCreated) > 0);
            std::wstring path(32768, L'\0');
            auto length = static_cast<DWORD>(path.size());
            THROW_IF_WIN32_BOOL_FALSE(QueryFullProcessImageNameW(parent.get(), 0, path.data(), &length));
            path.resize(length);
            return path;
        } while (Process32NextW(snapshot.get(), &entry));
        THROW_HR(HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
    }

    bool PipeIo(_In_ HANDLE pipe, _In_ HANDLE stop, _In_ bool write,
        _Inout_updates_bytes_(length) char* bytes, _In_ DWORD length, _Out_ DWORD& count)
    {
        count = 0;
        if (WaitForSingleObject(stop, 0) == WAIT_OBJECT_0) { return false; }
        wil::unique_handle event{ CreateEventW(nullptr, TRUE, FALSE, nullptr) };
        THROW_LAST_ERROR_IF(!event);
        OVERLAPPED operation{};
        operation.hEvent = event.get();
        auto const done = write ? WriteFile(pipe, bytes, length, &count, &operation) : ReadFile(pipe, bytes, length, &count, &operation);
        if (done) { return count != 0; }
        if (GetLastError() != ERROR_IO_PENDING) { return false; }
        HANDLE waits[]{ stop, event.get() };
        auto const waited = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (waited != WAIT_OBJECT_0 + 1)
        {
            if (!CancelIoEx(pipe, &operation) && GetLastError() != ERROR_NOT_FOUND) { LOG_LAST_ERROR(); }
            DWORD ignored{};
            GetOverlappedResult(pipe, &operation, &ignored, TRUE);
            THROW_LAST_ERROR_IF(waited == WAIT_FAILED);
            return false;
        }
        return GetOverlappedResult(pipe, &operation, &count, FALSE) && count != 0;
    }

    bool WritePipe(_In_ HANDLE pipe, _In_ HANDLE stop, _In_ std::string message)
    {
        message += '\n';
        size_t offset{};
        while (offset < message.size())
        {
            DWORD count{};
            if (!PipeIo(pipe, stop, true, message.data() + offset, static_cast<DWORD>(message.size() - offset), count)) { return false; }
            offset += count;
        }
        return true;
    }

    bool WriteStdout(_In_ std::string message)
    {
        message += '\n';
        size_t offset{};
        while (offset < message.size())
        {
            DWORD count{};
            if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), message.data() + offset,
                static_cast<DWORD>(message.size() - offset), &count, nullptr) || count == 0) { return false; }
            offset += count;
        }
        return true;
    }

    int Relay(_In_ HANDLE pipe)
    {
        wil::unique_handle stop{ CreateEventW(nullptr, TRUE, FALSE, nullptr) };
        THROW_LAST_ERROR_IF(!stop);
        if (!WritePipe(pipe, stop.get(), winrt::to_string(BridgeGreeting(ParentPath())))) { Diagnostic(IDS_CLOSED); return 1; }
        std::atomic<bool> inputEnded{};
        std::atomic<bool> failed{};
        std::thread input([&]
        {
            try
            {
                LineBuffer buffer;
                std::array<char, 4096> bytes{};
                while (WaitForSingleObject(stop.get(), 0) != WAIT_OBJECT_0)
                {
                    DWORD count{};
                    if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr))
                    {
                        auto const error = GetLastError();
                        if (error == ERROR_BROKEN_PIPE) { inputEnded = true; if (!buffer.Finish()) { failed = true; } }
                        else if (error != ERROR_OPERATION_ABORTED) { failed = true; }
                        break;
                    }
                    if (count == 0) { inputEnded = true; if (!buffer.Finish()) { failed = true; } break; }
                    std::vector<std::string> lines;
                    if (!buffer.Feed(std::string_view{ bytes.data(), count }, lines)) { failed = true; break; }
                    for (auto& line : lines)
                    {
                        if (!WritePipe(pipe, stop.get(), std::move(line))) { failed = true; break; }
                    }
                    if (failed) { break; }
                }
            }
            catch (...) { LOG_CAUGHT_EXCEPTION(); failed = true; }
            SetEvent(stop.get());
        });
        std::thread output;
        auto join = wil::scope_exit([&]
        {
            SetEvent(stop.get());
            // Repeat cancellation across the check/read boundary. Anonymous stdio pipes use
            // synchronous handles, while the app pipe uses cancellable overlapped I/O.
            if (output.joinable())
            {
                HANDLE workers[]{ input.native_handle(), output.native_handle() };
                while (WaitForMultipleObjects(2, workers, TRUE, 50) == WAIT_TIMEOUT)
                {
                    CancelSynchronousIo(input.native_handle());
                    CancelSynchronousIo(output.native_handle());
                }
                output.join();
            }
            else
            {
                while (WaitForSingleObject(input.native_handle(), 50) == WAIT_TIMEOUT) { CancelSynchronousIo(input.native_handle()); }
            }
            input.join();
        });
        output = std::thread([&]
        {
            try
            {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
                auto uninitialize = wil::scope_exit([] { winrt::uninit_apartment(); });
                LineBuffer buffer;
                std::array<char, 4096> bytes{};
                while (WaitForSingleObject(stop.get(), 0) != WAIT_OBJECT_0)
                {
                    DWORD count{};
                    if (!PipeIo(pipe, stop.get(), false, bytes.data(), static_cast<DWORD>(bytes.size()), count))
                    {
                        if (WaitForSingleObject(stop.get(), 0) != WAIT_OBJECT_0) { failed = true; }
                        break;
                    }
                    std::vector<std::string> lines;
                    if (!buffer.Feed(std::string_view{ bytes.data(), count }, lines)) { failed = true; break; }
                    for (auto& line : lines)
                    {
                        if (!BridgeOutputValid(std::wstring_view{ winrt::to_hstring(line) })) { failed = true; break; }
                        if (!WriteStdout(std::move(line))) { failed = true; break; }
                    }
                    if (failed) { break; }
                }
            }
            catch (...) { LOG_CAUGHT_EXCEPTION(); failed = true; }
            SetEvent(stop.get());
        });
        THROW_HR_IF(E_UNEXPECTED, WaitForSingleObject(stop.get(), INFINITE) != WAIT_OBJECT_0);
        join.reset();
        if (failed || !inputEnded) { Diagnostic(IDS_CLOSED); return 1; }
        return 0;
    }
}

int wmain(_In_ int argc, _In_reads_(argc) wchar_t** argv)
{
    if (argc != 3 || std::wstring_view{ argv[1] } != L"--app")
    {
        Diagnostic(IDS_USAGE);
        return argc == 2 && std::wstring_view{ argv[1] } == L"--help" ? 0 : 2;
    }
    try
    {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        auto uninitialize = wil::scope_exit([] { winrt::uninit_apartment(); });
        auto const name = commandkit::mcp::PipeName(argv[2], commandkit::mcp::CurrentUserSid());
        wil::unique_hfile pipe{ CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
            FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr) };
        if (!pipe) { Diagnostic(IDS_UNAVAILABLE); return 1; }
        ULONG process{};
        THROW_IF_WIN32_BOOL_FALSE(GetNamedPipeServerProcessId(pipe.get(), &process));
        THROW_HR_IF(E_ACCESSDENIED, !commandkit::mcp::IsCurrentUserProcess(process));
        THROW_HR_IF(E_INVALIDARG, GetFileType(GetStdHandle(STD_INPUT_HANDLE)) != FILE_TYPE_PIPE ||
            GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) != FILE_TYPE_PIPE);
        return Relay(pipe.get());
    }
    catch (...)
    {
        LOG_CAUGHT_EXCEPTION();
        Diagnostic(IDS_FAILED);
        return 1;
    }
}
