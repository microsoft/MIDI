// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SysExFileFacts.h"

#include <algorithm>

namespace midisysextool
{
    namespace
    {
        constexpr uint8_t SysExStart = 0xF0;
        constexpr uint8_t SysExEnd = 0xF7;
        constexpr uint8_t FirstRealTimeStatus = 0xF8;

        constexpr uint8_t UniversalNonRealTimeId = 0x7E;
        constexpr uint8_t UniversalRealTimeId = 0x7F;
        constexpr uint8_t NonCommercialId = 0x7D;
    }

    _Use_decl_annotations_
    void SysExFileScanner::NoteProblem(SysExFileProblem problem, uint8_t value) noexcept
    {
        if (m_facts.Problem == SysExFileProblem::None)
        {
            m_facts.Problem = problem;
            m_facts.ProblemOffset = m_offset;
            m_facts.ProblemByte = value;
        }
    }

    _Use_decl_annotations_
    void SysExFileScanner::Append(std::span<uint8_t const> bytes) noexcept
    {
        for (auto const value : bytes)
        {
            if (value >= FirstRealTimeStatus)
            {
                // real time may sit anywhere, even in the middle of a message
                ++m_facts.RealTimeBytes;
            }
            else if (value == SysExStart)
            {
                if (m_inside)
                {
                    // the open message is abandoned, and this F0 starts the next one
                    NoteProblem(SysExFileProblem::StartInsideMessage, value);
                }

                m_inside = true;
                m_messageBytes = 1;
                m_leadCount = 0;
            }
            else if (value == SysExEnd)
            {
                if (m_inside)
                {
                    ++m_messageBytes;
                    CompleteMessage();
                }
                else
                {
                    NoteProblem(SysExFileProblem::EndOutsideMessage, value);
                }
            }
            else if (value >= 0x80)
            {
                if (m_inside)
                {
                    NoteProblem(SysExFileProblem::StatusInsideMessage, value);
                    m_inside = false;
                }
                else
                {
                    NoteProblem(SysExFileProblem::OutsideMessage, value);
                }
            }
            else if (m_inside)
            {
                ++m_messageBytes;

                if (m_leadCount < LeadBytes)
                {
                    m_lead[m_leadCount++] = value;
                }
            }
            else
            {
                NoteProblem(SysExFileProblem::OutsideMessage, value);
            }

            ++m_offset;
        }
    }

    void SysExFileScanner::CompleteMessage() noexcept
    {
        m_inside = false;

        ++m_facts.Messages;
        m_facts.DataBytes += m_messageBytes - 2;
        m_facts.LargestMessageBytes = (std::max)(m_facts.LargestMessageBytes, m_messageBytes);

        if (m_leadCount == 0)
        {
            return;
        }

        // a leading 00 means the ID is three bytes long
        size_t const idLength = m_lead[0] == 0 ? 3 : 1;

        if (m_leadCount < idLength)
        {
            return;
        }

        uint32_t key{ static_cast<uint32_t>(idLength) << 24 };

        for (size_t i = 0; i < idLength; ++i)
        {
            key |= static_cast<uint32_t>(m_lead[i]) << (8 * (idLength - 1 - i));
        }

        try
        {
            m_ids.insert(key);
        }
        catch (...)
        {
            // only the count of different IDs is lost
        }

        auto kind = SysExIdKind::Manufacturer;

        switch (m_lead[0])
        {
        case UniversalNonRealTimeId: kind = SysExIdKind::UniversalNonRealTime; break;
        case UniversalRealTimeId: kind = SysExIdKind::UniversalRealTime; break;
        case NonCommercialId: kind = SysExIdKind::NonCommercial; break;
        default: break;
        }

        auto const first = m_facts.IdKind == SysExIdKind::None;

        if (first)
        {
            m_facts.IdKind = kind;

            try
            {
                m_facts.Id.assign(m_lead, m_lead + idLength);
            }
            catch (...)
            {
                m_facts.Id.clear();
            }
        }

        auto const rest = std::span<uint8_t const>{ m_lead, m_leadCount }.subspan(idLength);

        if (kind == SysExIdKind::UniversalNonRealTime || kind == SysExIdKind::UniversalRealTime)
        {
            auto const hasDevice = rest.size() > 0;
            auto const hasSub1 = rest.size() > 1;
            auto const hasSub2 = rest.size() > 2;

            if (first)
            {
                m_facts.HasDeviceId = hasDevice;
                m_facts.DeviceId = hasDevice ? rest[0] : 0;
                m_facts.HasSubId1 = hasSub1;
                m_facts.SubId1 = hasSub1 ? rest[1] : 0;
                m_facts.HasSubId2 = hasSub2;
                m_facts.SubId2 = hasSub2 ? rest[2] : 0;
            }
            else
            {
                if (hasDevice != m_facts.HasDeviceId || (hasDevice && rest[0] != m_facts.DeviceId))
                {
                    m_facts.DeviceIdsDiffer = true;
                }

                if (hasSub1 != m_facts.HasSubId1 || (hasSub1 && rest[1] != m_facts.SubId1) ||
                    hasSub2 != m_facts.HasSubId2 || (hasSub2 && rest[2] != m_facts.SubId2))
                {
                    m_facts.SubIdsDiffer = true;
                }
            }
        }
        else if (kind == SysExIdKind::Manufacturer)
        {
            auto const header = rest.first((std::min)(rest.size(), MaximumHeaderBytes));

            if (!m_headerStarted)
            {
                m_headerStarted = true;

                try
                {
                    m_facts.CommonHeader.assign(header.begin(), header.end());
                }
                catch (...)
                {
                    m_facts.CommonHeader.clear();
                }
            }
            else
            {
                size_t common{ 0 };

                while (common < m_facts.CommonHeader.size() && common < header.size() &&
                    m_facts.CommonHeader[common] == header[common])
                {
                    ++common;
                }

                m_facts.CommonHeader.resize(common);
            }
        }
    }

    SysExFileFacts SysExFileScanner::Finish() noexcept
    {
        m_facts.FileBytes = m_offset;
        m_facts.DistinctIds = static_cast<uint32_t>(m_ids.size());

        if (m_inside)
        {
            if (m_facts.Problem == SysExFileProblem::None)
            {
                m_facts.Problem = SysExFileProblem::Unterminated;
                m_facts.ProblemOffset = m_offset;
                m_facts.ProblemByte = 0;
            }

            m_inside = false;
        }

        if (m_facts.Problem == SysExFileProblem::None)
        {
            if (m_offset == 0)
            {
                m_facts.Problem = SysExFileProblem::Empty;
            }
            else if (m_facts.Messages == 0)
            {
                m_facts.Problem = SysExFileProblem::NoMessages;
            }
        }

        return std::move(m_facts);
    }
}
