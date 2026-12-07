// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "EventListRows.h"

#include <algorithm>
#include <format>

namespace midiapp
{
    namespace
    {
        constexpr uint8_t MessageType(_In_ uint32_t word0) noexcept
        {
            return static_cast<uint8_t>(word0 >> 28);
        }

        constexpr uint8_t Status(_In_ uint32_t word0) noexcept
        {
            return static_cast<uint8_t>((word0 >> 20) & 0x0F);
        }

        EventListKind ChannelVoiceKind(_In_ uint8_t status, _In_ bool midi2) noexcept
        {
            switch (status)
            {
            case 0x8:
            case 0x9:
                return EventListKind::Note;

            case 0xA:
            case 0xD:
                return EventListKind::Pressure;

            case 0xB:
                return EventListKind::Controller;

            case 0xC:
                return EventListKind::Program;

            case 0xE:
                return EventListKind::PitchBend;

            default:
                break;
            }

            if (!midi2)
            {
                return EventListKind::Other;
            }

            // MIDI 2.0's per-note, registered, assignable and relative controllers, and per-note
            // pitch bend.
            switch (status)
            {
            case 0x0:
            case 0x1:
            case 0x2:
            case 0x3:
            case 0x4:
            case 0x5:
                return EventListKind::Controller;

            case 0x6:
                return EventListKind::PitchBend;

            default:
                return EventListKind::Other;
            }
        }
    }

    _Use_decl_annotations_
    uint32_t EventListSnapshot::AddText(std::wstring text)
    {
        Texts.push_back(std::move(text));
        return static_cast<uint32_t>(Texts.size() - 1);
    }

    _Use_decl_annotations_
    EventListKind ClassifyUmp(uint32_t word0) noexcept
    {
        switch (MessageType(word0))
        {
        case 0x2:
            return ChannelVoiceKind(Status(word0), false);

        case 0x4:
            return ChannelVoiceKind(Status(word0), true);

        case 0x3:
        case 0x5:
            return EventListKind::SystemExclusive;

        case 0xD:
            return EventListKind::Meta;

        default:
            return EventListKind::Other;
        }
    }

    _Use_decl_annotations_
    uint8_t UmpChannel(uint32_t word0) noexcept
    {
        auto const type = MessageType(word0);

        return type == 0x2 || type == 0x4 ? static_cast<uint8_t>((word0 >> 16) & 0x0F) : EventListNoChannel;
    }

    _Use_decl_annotations_
    uint8_t UmpGroup(uint32_t word0) noexcept
    {
        // Utility and stream messages have no group.
        auto const type = MessageType(word0);

        return type == 0x0 || type == 0xF ? EventListNoGroup : static_cast<uint8_t>((word0 >> 24) & 0x0F);
    }

    _Use_decl_annotations_
    bool RowPasses(EventListRow const& row, EventListFilter const& filter) noexcept
    {
        if ((filter.Kinds & EventListKindBit(row.Kind)) == 0)
        {
            return false;
        }

        if (filter.Track >= 0 && row.Track != filter.Track)
        {
            return false;
        }

        // A row with no channel (tempo, text, system messages) isn't on any channel.
        if (filter.Channel >= 0 && row.Channel != filter.Channel)
        {
            return false;
        }

        return true;
    }

    _Use_decl_annotations_
    std::vector<uint32_t> FilterEventRows(std::vector<EventListRow> const& rows, EventListFilter const& filter)
    {
        std::vector<uint32_t> indexes{};
        indexes.reserve(filter.IsEverything() ? rows.size() : rows.size() / 4);

        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (RowPasses(rows[i], filter))
            {
                indexes.push_back(static_cast<uint32_t>(i));
            }
        }

        return indexes;
    }

    _Use_decl_annotations_
    size_t FilteredRowAtTick(std::vector<EventListRow> const& rows, std::vector<uint32_t> const& filtered, int64_t tick) noexcept
    {
        // The first row after the tick, then one back.
        auto const after = std::upper_bound(filtered.begin(), filtered.end(), tick, [&rows](int64_t value, uint32_t index)
        {
            return index < rows.size() && value < rows[index].Tick;
        });

        if (after == filtered.begin())
        {
            return SIZE_MAX;
        }

        return static_cast<size_t>(std::distance(filtered.begin(), after) - 1);
    }

    _Use_decl_annotations_
    void SortEventRows(std::vector<EventListRow>& rows)
    {
        std::stable_sort(rows.begin(), rows.end(), [](EventListRow const& a, EventListRow const& b)
        {
            return a.Tick < b.Tick;
        });
    }

    _Use_decl_annotations_
    std::wstring FormatEventClock(uint64_t microseconds)
    {
        auto const milliseconds = microseconds / 1000;
        auto const seconds = milliseconds / 1000;
        auto const minutes = seconds / 60;
        auto const hours = minutes / 60;

        if (hours > 0)
        {
            return std::format(L"{}:{:02}:{:02}.{:03}", hours, minutes % 60, seconds % 60, milliseconds % 1000);
        }

        return std::format(L"{}:{:02}.{:03}", minutes, seconds % 60, milliseconds % 1000);
    }

    _Use_decl_annotations_
    size_t PickEventListCell(std::vector<EventListCell> const& cells, uint32_t id, EventListColumn column, bool anyCell) noexcept
    {
        for (size_t i = 0; i < cells.size(); ++i)
        {
            if (cells[i].Id == id && id != 0)
            {
                return i;
            }
        }

        for (size_t i = 0; i < cells.size(); ++i)
        {
            if (cells[i].Column == column && column != EventListColumn::None)
            {
                return i;
            }
        }

        return anyCell && !cells.empty() ? 0 : SIZE_MAX;
    }

    _Use_decl_annotations_
    size_t StepEventListCell(std::vector<EventListCell> const& cells, uint32_t id, bool forward) noexcept
    {
        for (size_t i = 0; i < cells.size(); ++i)
        {
            if (cells[i].Id != id)
            {
                continue;
            }

            if (forward)
            {
                return i + 1 < cells.size() ? i + 1 : SIZE_MAX;
            }

            return i > 0 ? i - 1 : SIZE_MAX;
        }

        return SIZE_MAX;
    }
}
