// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// A small trace for finding problems in drag and drop and other input handling. Lines go to
// the debugger (OutputDebugString) and, when the DOCKING_TRACE environment variable names a
// file, are added to that file too.

#pragma once

#include <string>

namespace docking::ui
{
    void Trace(_In_ std::wstring const& text);

    // Runs `work`, and traces (rather than lets escape) any error it throws, naming `where`.
    template <typename F>
    void Guarded(_In_ wchar_t const* where, _In_ F&& work)
    {
        try
        {
            work();
        }
        catch (winrt::hresult_error const& e)
        {
            Trace(std::wstring(where) + L" failed: 0x" + std::format(L"{:08X}", static_cast<uint32_t>(e.code())) + L" " + std::wstring(e.message()));
        }
        catch (std::exception const& e)
        {
            Trace(std::wstring(where) + L" failed: " + std::wstring(winrt::to_hstring(e.what())));
        }
    }
}
