// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "UmpBatch.h"

#include <algorithm>

namespace midisequencer
{
    namespace
    {
        constexpr uint32_t SysEx7Type{ 0x3 };
        constexpr uint32_t SysEx8Type{ 0x5 };

        constexpr uint32_t CompleteStatus{ 0x0 };
        constexpr uint32_t StartStatus{ 0x1 };
        constexpr uint32_t ContinueStatus{ 0x2 };
        constexpr uint32_t EndStatus{ 0x3 };

        constexpr size_t NotSysEx{ static_cast<size_t>(-1) };

        // Where a SysEx packet's message is kept in the broken set, or NotSysEx. Type 5 with a
        // status over 3 is a mixed data set, which isn't followed.
        constexpr size_t SlotOf(_In_ uint32_t firstWord) noexcept
        {
            auto const type = firstWord >> 28;
            auto const status = (firstWord >> 20) & 0xF;
            auto const group = static_cast<size_t>((firstWord >> 24) & 0xF);

            if (status > EndStatus)
            {
                return NotSysEx;
            }

            if (type == SysEx7Type)
            {
                return group;
            }

            if (type == SysEx8Type)
            {
                auto const stream = static_cast<size_t>((firstWord >> 8) & 0xFF);
                return 16 + group * 256 + stream;
            }

            return NotSysEx;
        }

        constexpr uint32_t StatusOf(_In_ uint32_t firstWord) noexcept
        {
            return (firstWord >> 20) & 0xF;
        }
    }

    _Use_decl_annotations_
    bool SysExGaps::Admit(uint32_t firstWord) noexcept
    {
        auto const slot = SlotOf(firstWord);

        if (slot == NotSysEx)
        {
            return true;
        }

        switch (StatusOf(firstWord))
        {
        case CompleteStatus:
        case StartStatus:
            m_broken[slot] = false;
            return true;

        case ContinueStatus:
            return !m_broken[slot];

        default:
            // The end of a broken message is dropped, and the next message starts clean.
            if (m_broken[slot])
            {
                m_broken[slot] = false;
                return false;
            }
            return true;
        }
    }

    _Use_decl_annotations_
    void SysExGaps::Lost(uint32_t firstWord) noexcept
    {
        auto const slot = SlotOf(firstWord);

        if (slot == NotSysEx)
        {
            return;
        }

        auto const status = StatusOf(firstWord);
        m_broken[slot] = status == StartStatus || status == ContinueStatus;
    }

    _Use_decl_annotations_
    UmpBatcher::UmpBatcher(IUmpSink& sink, uint32_t maxWords) :
        m_sink(sink),
        m_capacity((std::max)(maxWords, LargestMessageWords)),
        m_words(std::make_unique<uint32_t[]>(m_capacity)),
        m_starts(std::make_unique<uint32_t[]>(m_capacity))
    {
    }

    _Use_decl_annotations_
    bool UmpBatcher::Add(uint64_t timestamp, uint32_t const* words, uint32_t wordCount) noexcept
    {
        if (words == nullptr || wordCount == 0)
        {
            ++m_dropped;
            return false;
        }

        if (wordCount > LargestMessageWords)
        {
            Drop(words[0]);
            return false;
        }

        if (m_failed && timestamp != m_failedTimestamp)
        {
            m_failed = false;
        }

        if (m_wordCount != 0 && (timestamp != m_timestamp || m_wordCount + wordCount > m_capacity))
        {
            SendPending();
        }

        // Once a call for this timestamp has failed, the rest of its messages would arrive out
        // of context.
        if (m_failed && timestamp == m_failedTimestamp)
        {
            Drop(words[0]);
            return false;
        }

        if (!m_gaps.Admit(words[0]))
        {
            ++m_dropped;
            return false;
        }

        m_starts[m_messageCount++] = m_wordCount;

        for (uint32_t i = 0; i < wordCount; ++i)
        {
            m_words[m_wordCount + i] = words[i];
        }

        m_wordCount += wordCount;
        m_timestamp = timestamp;
        return true;
    }

    void UmpBatcher::Flush() noexcept
    {
        SendPending();
        m_failed = false;
    }

    void UmpBatcher::SendPending() noexcept
    {
        if (m_wordCount == 0)
        {
            return;
        }

        ++m_calls;

        if (m_sink.SendWords(m_timestamp, m_wordCount, m_words.get()))
        {
            m_sent += m_messageCount;
        }
        else
        {
            for (uint32_t i = 0; i < m_messageCount; ++i)
            {
                Drop(m_words[m_starts[i]]);
            }

            m_failed = true;
            m_failedTimestamp = m_timestamp;
        }

        m_wordCount = 0;
        m_messageCount = 0;
    }

    _Use_decl_annotations_
    void UmpBatcher::Drop(uint32_t firstWord) noexcept
    {
        ++m_dropped;
        m_gaps.Lost(firstWord);
    }
}
