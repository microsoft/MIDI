// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The rows of the event list window (EventListWindow.h), and how they're filtered. Windows MIDI
// Sequencer and Windows MIDI Player both fill a list of these from their own data, so the window
// knows nothing about either app's model.
//
// No WinRT and no XAML here, so the Sequencer's unit tests can check the filters.

#include <sal.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace midiapp
{
    // What a row is, for the Types filter. One per family of messages a person looks for.
    enum class EventListKind : uint8_t
    {
        Note = 0,
        Controller = 1,
        Program = 2,
        PitchBend = 3,
        Pressure = 4,
        SystemExclusive = 5,

        // Tempo, meter, key, chords, lyrics and other text: things a file or a song carries
        // that aren't sent as channel messages.
        Meta = 6,

        Other = 7,
    };

    inline constexpr size_t EventListKindCount = 8;
    inline constexpr uint32_t AllEventListKinds = (1u << EventListKindCount) - 1;

    inline constexpr uint32_t EventListKindBit(_In_ EventListKind kind) noexcept
    {
        return 1u << static_cast<uint32_t>(kind);
    }

    inline constexpr uint8_t EventListNoChannel = 0xFF;
    inline constexpr uint8_t EventListNoGroup = 0xFF;
    inline constexpr uint32_t EventListNoText = 0xFFFFFFFF;
    inline constexpr int64_t EventListNoLength = -1;

    // A list longer than this stops there and says so. Each row costs about 64 bytes.
    inline constexpr size_t MaximumEventListRows = 1000000;

    // Row flags.
    inline constexpr uint8_t EventListRowEditable = 0x01;

    // Worked out by a generator or pattern rather than written down, so it can't be edited here.
    inline constexpr uint8_t EventListRowGenerated = 0x02;

    struct EventListRow
    {
        int64_t Tick{ 0 };
        uint64_t Microseconds{ 0 };

        // How long a note lasts, in ticks. EventListNoLength for anything else.
        int64_t Length{ EventListNoLength };

        // The message as a Universal MIDI Packet, which the window describes in words. Rows
        // with no message (tempo, text and the like) have no words and use the texts instead.
        std::array<uint32_t, 4> Words{};

        // Indexes into EventListSnapshot::Texts. TypeText names the row when it has no words;
        // Text is shown in the Details column, after any description of the words.
        uint32_t TypeText{ EventListNoText };
        uint32_t Text{ EventListNoText };

        // The app's own: whatever it needs to find what the row came from.
        uint32_t Source{ 0 };

        // Index into EventListSnapshot::TrackNames.
        uint16_t Track{ 0 };

        uint8_t WordCount{ 0 };
        uint8_t Group{ EventListNoGroup };          // 0 to 15
        uint8_t Channel{ EventListNoChannel };      // 0 to 15
        EventListKind Kind{ EventListKind::Other };
        uint8_t Flags{ 0 };
    };

    struct EventListSnapshot
    {
        // Sorted by tick. Rows at one tick keep the order the app added them in.
        std::vector<EventListRow> Rows{};
        std::vector<std::wstring> Texts{};
        std::vector<std::wstring> TrackNames{};

        uint32_t TicksPerQuarterNote{ 480 };

        // A line shown above the list, such as "Events as stored in the file". Empty for none.
        std::wstring Note{};

        // The app had more rows than MaximumEventListRows and stopped.
        bool Truncated{ false };

        // "12:3:240". Called only for the rows on screen. Without it, the time shows in ticks.
        std::function<std::wstring(int64_t tick)> BarsText{};

        // A note's length as the app shows it. Without it, the length shows in ticks.
        std::function<std::wstring(int64_t ticks)> LengthText{};

        // Adds a text and returns its index, for filling TypeText and Text.
        uint32_t AddText(_In_ std::wstring text);
    };

    // What the list shows. -1 is everything.
    struct EventListFilter
    {
        uint32_t Kinds{ AllEventListKinds };
        int32_t Track{ -1 };
        int32_t Channel{ -1 };

        bool IsEverything() const noexcept
        {
            return Kinds == AllEventListKinds && Track < 0 && Channel < 0;
        }
    };

    // Which family a Universal MIDI Packet belongs to, and its channel (EventListNoChannel when
    // it has none). Pure bit reading, so it works without the SDK.
    EventListKind ClassifyUmp(_In_ uint32_t word0) noexcept;
    uint8_t UmpChannel(_In_ uint32_t word0) noexcept;
    uint8_t UmpGroup(_In_ uint32_t word0) noexcept;

    bool RowPasses(_In_ EventListRow const& row, _In_ EventListFilter const& filter) noexcept;

    // The indexes of the rows that pass, in order.
    std::vector<uint32_t> FilterEventRows(_In_ std::vector<EventListRow> const& rows, _In_ EventListFilter const& filter);

    // Where in a filtered list playback is: the last row at or before the tick. SIZE_MAX when the
    // tick is before the first row or the list is empty.
    size_t FilteredRowAtTick(
        _In_ std::vector<EventListRow> const& rows,
        _In_ std::vector<uint32_t> const& filtered,
        _In_ int64_t tick) noexcept;

    // Sorts by tick and keeps rows at one tick in the order they were added.
    void SortEventRows(_Inout_ std::vector<EventListRow>& rows);

    // "1:23.456", or "1:02:03.456" past an hour.
    std::wstring FormatEventClock(_In_ uint64_t microseconds);

    // The column of a row that a value is typed into, when the app edits in the rows. None keeps
    // the value in the boxes under the list only.
    enum class EventListColumn : uint8_t
    {
        None = 0,
        Time = 1,
        Group = 2,
        Channel = 3,
        Details = 4,
        Length = 5,
    };

    // One value of a row that can be typed in its row, in the order Tab goes through them.
    struct EventListCell
    {
        uint32_t Id{ 0 };
        EventListColumn Column{ EventListColumn::None };
    };

    // Which cell to type in: the one with this id, or else the first in this column. With anyCell,
    // the first cell when the row has neither. SIZE_MAX for none.
    size_t PickEventListCell(
        _In_ std::vector<EventListCell> const& cells,
        _In_ uint32_t id,
        _In_ EventListColumn column,
        _In_ bool anyCell) noexcept;

    // The cell after (or before) the one with this id. SIZE_MAX past either end of the row, or
    // when the row has no cell with this id.
    size_t StepEventListCell(_In_ std::vector<EventListCell> const& cells, _In_ uint32_t id, _In_ bool forward) noexcept;
}
