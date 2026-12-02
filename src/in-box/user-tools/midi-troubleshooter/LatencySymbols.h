// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Function names for the code addresses in the DPC latency check's results, from Microsoft's
// public symbol files. Only when the customer asks for it, because it downloads those files
// from the Microsoft symbol server.
//
// Only Microsoft drivers get names: that server has nothing for other companies' drivers. And
// only drivers whose file on this PC is the one the trace saw, so a trace from another PC gets
// names only for the files the two PCs share.

#include "LatencyModel.h"

#include <atomic>
#include <string>

namespace miditroubleshooter::latency
{
    struct FunctionNameLookup
    {
        uint32_t ModulesWanted{ 0 };
        uint32_t ModulesLoaded{ 0 };
        uint32_t Downloads{ 0 };
        uint32_t DownloadFailures{ 0 };
        uint32_t Names{ 0 };
    };

    // Blocking, and slow the first time: the kernel's symbol file alone is tens of megabytes.
    // Symbol files are kept in cacheFolder, so later checks reuse them. Never throws.
    FunctionNameLookup AddFunctionNames(
        _Inout_ Results& results,
        _In_ std::wstring const& cacheFolder,
        _In_ std::atomic<bool> const& cancel) noexcept;

    // %LOCALAPPDATA%\Microsoft\MIDI\Symbols, or empty when that can't be found
    std::wstring DefaultSymbolCacheFolder() noexcept;
}
