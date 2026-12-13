// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MidiScriptConsole.h"

namespace midiscript
{
    namespace
    {
        constexpr uint64_t MicrosecondsPerSecond{ 1'000'000 };
    }

    _Use_decl_annotations_
    void Console::SetLimits(uint32_t keptLines, uint32_t linesPerSecond) noexcept
    {
        m_keptLines = keptLines;
        m_linesPerSecond = linesPerSecond;
    }

    _Use_decl_annotations_
    bool Console::Add(ConsoleLevel level, std::wstring text, uint64_t nowMicroseconds)
    {
        if (!m_windowStarted || nowMicroseconds - m_windowStart >= MicrosecondsPerSecond)
        {
            m_windowStarted = true;
            m_windowStart = nowMicroseconds;
            m_inWindow = 0;
        }

        if (m_inWindow >= m_linesPerSecond)
        {
            m_dropped++;
            return false;
        }

        m_inWindow++;

        if (m_keptLines == 0)
        {
            return true;
        }

        while (m_lines.size() >= m_keptLines)
        {
            m_lines.pop_front();
        }

        m_lines.push_back(ConsoleLine{ nowMicroseconds, level, std::move(text) });
        return true;
    }

    std::vector<ConsoleLine> Console::Take()
    {
        std::vector<ConsoleLine> lines{ std::make_move_iterator(m_lines.begin()), std::make_move_iterator(m_lines.end()) };
        m_lines.clear();

        return lines;
    }
}
