// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// A small trace for input handling. See DockTrace.h.

#include "pch.h"
#include "DockTrace.h"

namespace docking::ui
{
    _Use_decl_annotations_
    void Trace(std::wstring const& text)
    {
        static std::wstring path = []
        {
            wchar_t buffer[MAX_PATH]{};
            DWORD length = GetEnvironmentVariableW(L"DOCKING_TRACE", buffer, MAX_PATH);
            return length > 0 && length < MAX_PATH ? std::wstring(buffer, length) : std::wstring{};
        }();

        SYSTEMTIME now{};
        GetLocalTime(&now);
        std::wstring line = std::format(L"{:02}:{:02}:{:02}.{:03} {}\r\n", now.wHour, now.wMinute, now.wSecond, now.wMilliseconds, text);
        OutputDebugStringW(line.c_str());

        if (path.empty())
        {
            return;
        }

        int size = WideCharToMultiByte(CP_UTF8, 0, line.data(), static_cast<int>(line.size()), nullptr, 0, nullptr, nullptr);
        std::string bytes(static_cast<size_t>(std::max(size, 0)), '\0');
        WideCharToMultiByte(CP_UTF8, 0, line.data(), static_cast<int>(line.size()), bytes.data(), size, nullptr, nullptr);
        wil::unique_hfile file(CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));

        if (file)
        {
            DWORD written = 0;
            WriteFile(file.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
        }
    }
}
