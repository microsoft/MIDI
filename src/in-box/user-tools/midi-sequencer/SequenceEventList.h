// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The event list (design section 45): every event of the song, or of the selected tracks, as the
// rows of the shared event list window (midi-app-shared\EventListWindow.h), and the edits made
// from it. No XAML, so the unit tests check it.
//
// Notes clips are listed as written, one row per note or message for each time a placement plays
// the clip, and can be edited. Pattern and generator clips are listed the way playback and export
// play them, from RenderTrack, and are read only.

#include <sal.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "EventListRows.h"
#include "SequenceEdits.h"
#include "SequenceModel.h"

namespace midisequencer
{
    enum class EventSourceKind : uint8_t
    {
        Note = 0,
        ClipEvent = 1,
        Startup = 2,
        LanePoint = 3,
        Generated = 4,
        Tempo = 5,
        Meter = 6,
        Key = 7,
        Chord = 8,
        Lyric = 9,
    };

    // Where a row came from. Indexes are into the sequence the list was built from, so an edit
    // checks the list is still current before it uses them.
    struct EventSource
    {
        EventSourceKind Kind{ EventSourceKind::Note };

        // Index into Sequence::Clips, or UINT32_MAX for something that isn't in a clip.
        uint32_t Clip{ UINT32_MAX };

        // The note, message, point, tempo change and so on, in its own list.
        uint32_t Item{ 0 };

        // The timeline tick of the clip's tick 0 for this row: where the placement starts, plus
        // the passes of a looping clip before this one.
        int64_t Offset{ 0 };
    };

    // The words the rows need, from the app's resources.
    struct EventListWords
    {
        std::wstring TempoRow{};            // the Track column for tempo and meter
        std::wstring HarmonyRow{};          // for keys and chords
        std::wstring LyricsRow{};           // for lyrics with no track to sing them

        std::wstring TypeTempo{};
        std::wstring TypeMeter{};
        std::wstring TypeKey{};
        std::wstring TypeChord{};
        std::wstring TypeLyric{};
        std::wstring TypeAutomation{};

        std::wstring TempoFormat{};         // "{0} BPM"
        std::wstring TempoRampFormat{};     // "{0} BPM, ramp to the next"
        std::wstring Startup{};             // after a start-up message's details
        std::wstring AutomationFormat{};    // "{0}: {1}", the lane and its value

        // The line shown above the list.
        std::wstring Note{};

        std::function<std::wstring(KeyChange const&)> KeyName{};
        std::function<std::wstring(AutomationLane const&, Track const&)> LaneName{};
        std::function<std::wstring(int64_t)> LengthText{};
    };

    struct SequenceEventList
    {
        midiapp::EventListSnapshot Snapshot{};

        // One per row, found by EventListRow::Source.
        std::vector<EventSource> Sources{};
    };

    // trackIds empty is the whole song, with tempo, meter, keys, chords and lyrics. Otherwise the
    // listed tracks; a folder brings the tracks in it.
    SequenceEventList BuildEventList(
        _In_ Sequence const& sequence,
        _In_ std::vector<std::wstring> const& trackIds,
        _In_ EventListWords const& words,
        _In_ size_t maximumRows = midiapp::MaximumEventListRows);

    // What can be changed from the list. The numbers are the window's field ids.
    enum class EventField : uint32_t
    {
        Time = 1,           // bar:beat:tick
        Channel = 2,        // 1 to 16
        Note = 3,           // 0 to 127
        Controller = 4,     // 0 to 127
        Program = 5,        // 0 to 127
        Velocity = 6,       // 1 to 127
        Value = 7,          // 0 to 127, or 0 to 16383 for pitch bend
        Length = 8,         // ticks
        Tempo = 9,          // beats per minute
    };

    struct EventFieldText
    {
        EventField Field{ EventField::Time };
        std::wstring Text{};
    };

    // The fields a row can change, with what's in them now, as a person would type them. Empty
    // when the row can't be edited here.
    std::vector<EventFieldText> EditableEventFields(_In_ Sequence const& sequence, _In_ EventSource const& source);

    enum class EventEditProblem : uint8_t
    {
        None = 0,
        ReadOnly = 1,
        Gone = 2,           // the list is older than the sequence
        NotANumber = 3,
        OutOfRange = 4,
        OutsideClip = 5,    // a time before the clip starts or after it ends
        NothingChanged = 6,
    };

    struct EventEditResult
    {
        EventEditProblem Problem{ EventEditProblem::None };

        // The field with the problem.
        EventField Field{ EventField::Time };

        // Not applied yet. Apply them, then commit them as one undo step.
        ChangeList Changes{};

        // Where the edited event is now, on the timeline.
        int64_t Tick{ 0 };

        // The note or message as it is after the edit, to find its row again.
        Note EditedNote{};
        ClipEvent EditedEvent{};
    };

    EventEditResult EditEvent(
        _In_ Sequence const& sequence,
        _In_ EventSource const& source,
        _In_ std::vector<EventFieldText> const& values);

    // The row of an edited event in a list built after the edit was made: the same note, message
    // or tempo, from the same clip and pass. Two notes alike in every way are the same row.
    // Nothing when the list doesn't have it.
    std::optional<size_t> FindEditedEventRow(
        _In_ Sequence const& sequence,
        _In_ SequenceEventList const& list,
        _In_ EventSource const& source,
        _In_ EventEditResult const& result) noexcept;

    struct EventDeleteResult
    {
        // Not applied yet, like an edit's.
        ChangeList Changes{};

        size_t Deleted{ 0 };

        // Rows that can't be deleted from the list: generated, start-up, automation and so on.
        size_t Skipped{ 0 };
    };

    // A note or message a looping clip plays many times is one thing, deleted once.
    EventDeleteResult DeleteEvents(_In_ Sequence const& sequence, _In_ std::vector<EventSource> const& sources);

    // "3:2:120": bar and beat counted from 1, ticks into the beat from 0.
    std::wstring FormatBarsBeatsTicks(_In_ std::vector<MeterChange> const& meter, _In_ int64_t tick);

    // "3:2:120", "3:2" or "3", with ':' or '.' between. Nothing for text that isn't a time.
    std::optional<int64_t> ParseBarsBeatsTicks(_In_ std::vector<MeterChange> const& meter, _In_ std::wstring_view text);
}
