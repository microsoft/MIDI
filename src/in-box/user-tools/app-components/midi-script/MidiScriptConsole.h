// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// A script's console (MIDI Script contract, section 14): the last lines it wrote, and a limit on
// how many lines a second it can write. Not thread safe: the step's lock covers it.

#include <sal.h>

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "MidiScriptTypes.h"

namespace midiscript
{
    class Console
    {
    public:
        void SetLimits(_In_ uint32_t keptLines, _In_ uint32_t linesPerSecond) noexcept;

        // False when the line went over the limit a second, and was dropped and counted. Can
        // throw std::bad_alloc.
        bool Add(_In_ ConsoleLevel level, _In_ std::wstring text, _In_ uint64_t nowMicroseconds);

        // Every kept line, oldest first, and forgets them. Can throw std::bad_alloc.
        std::vector<ConsoleLine> Take();

        uint64_t Dropped() const noexcept { return m_dropped; }

    private:
        std::deque<ConsoleLine> m_lines{};
        uint32_t m_keptLines{ 1000 };
        uint32_t m_linesPerSecond{ 100 };
        uint64_t m_windowStart{ 0 };
        uint32_t m_inWindow{ 0 };
        bool m_windowStarted{ false };
        uint64_t m_dropped{ 0 };
    };
}
