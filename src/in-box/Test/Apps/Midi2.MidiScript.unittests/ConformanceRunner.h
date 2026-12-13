// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Runs the MIDI Script conformance tests: JSON files that give a script, the messages that reach
// it and what it has to send (MIDI Script contract, section 16). They check the contract, not the
// engine, so they use a fake clock and run the same on every PC.

#include <sal.h>

#include <cstdint>
#include <string>
#include <vector>

namespace conformance
{
    struct FileResult
    {
        std::wstring File{};
        uint32_t Cases{ 0 };
        uint32_t Passed{ 0 };

        // One line for each case that failed, and one for a file that isn't valid.
        std::vector<std::wstring> Failures{};
    };

    // Runs one test file. Never throws: a file that can't be read, or that breaks the format's
    // rules, is a failure.
    FileResult RunFile(_In_ std::wstring const& path) noexcept;

    // Every .json file in folder, sorted by name. Can throw std::bad_alloc.
    std::vector<std::wstring> FindFiles(_In_ std::wstring const& folder);
}
