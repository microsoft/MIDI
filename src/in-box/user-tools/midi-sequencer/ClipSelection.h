// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Several clips selected on the timeline at once (#1375): picking them by range or with a box,
// moving and copying them together, copying them to paste somewhere else, and finding the clip
// to go to from the keyboard. Free of pch.h and XAML like the rest of the model, so the unit tests
// use the same code.
//
// The tracks are taken in the order the timeline draws them (ClipRow). A folder's row is in the
// list so moving clips up or down counts it, but it can't hold a clip.

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    struct ClipPressSelection
    {
        bool Pick{};
        bool Range{};
        bool AddBox{};

        bool Keep() const noexcept { return Pick || Range || AddBox; }
    };

    inline ClipPressSelection SelectionForClipPress(_In_ bool control, _In_ bool shift, _In_ bool onTrack,
        _In_ size_t placement, _In_ size_t selectedPlacement) noexcept
    {
        auto const canExtend = onTrack && placement != SIZE_MAX && selectedPlacement != SIZE_MAX;
        return { control && canExtend, shift && !control && canExtend, control && placement == SIZE_MAX };
    }

    // One placement on a track's timeline, by its index there.
    struct ClipRef
    {
        std::wstring TrackId{};
        size_t Placement{ SIZE_MAX };

        bool operator==(ClipRef const&) const = default;
    };

    // A row on the timeline, top to bottom.
    struct ClipRow
    {
        std::wstring TrackId{};
        bool HoldsClips{ true };
    };

    // How far clips move: along the timeline, and up (negative) or down a number of rows.
    struct ClipShift
    {
        int64_t Ticks{ 0 };
        int64_t Rows{ 0 };

        bool operator==(ClipShift const&) const = default;
    };

    // A clip on the in-app clipboard: where it starts after the earliest one copied, and how many
    // rows under the top one it was.
    struct CopiedClip
    {
        Placement Placed{};
        int64_t RowOffset{ 0 };
    };

    // The row a track is on, if it's shown.
    std::optional<size_t> RowOfTrack(_In_ std::vector<ClipRow> const& rows, _In_ std::wstring_view trackId) noexcept;

    // Whether a reference still names a placement.
    bool IsValidClipRef(_In_ Sequence const& sequence, _In_ ClipRef const& ref) noexcept;

    // Shift+click: on one track, the clips that start from the first clip's start to the second
    // one's. Across tracks, the same on every track from one row to the other. Both clips are in
    // it. Top to bottom, then by start.
    std::vector<ClipRef> ClipsBetween(_In_ Sequence const& sequence, _In_ std::vector<ClipRow> const& rows, _In_ ClipRef const& anchor, _In_ ClipRef const& clicked);

    // The clips a box touches: on the rows from first to last, playing anywhere between the two
    // ticks.
    std::vector<ClipRef> ClipsInBox(
        _In_ Sequence const& sequence,
        _In_ std::vector<ClipRow> const& rows,
        _In_ size_t firstRow,
        _In_ size_t lastRow,
        _In_ int64_t fromTick,
        _In_ int64_t toTick);

    // Ctrl+A: every clip on every row.
    std::vector<ClipRef> AllClips(_In_ Sequence const& sequence, _In_ std::vector<ClipRow> const& rows);

    // The move that can be made: never before the start of the song and never past the first or
    // last row. Nothing when a clip would land on a row that can't hold it, such as a folder.
    std::optional<ClipShift> FitClipShift(
        _In_ Sequence const& sequence,
        _In_ std::vector<ClipRow> const& rows,
        _In_ std::vector<ClipRef> const& clips,
        _In_ ClipShift wanted);

    // Moves the clips, or places copies of them, by a shift FitClipShift allowed. Copies are
    // linked to the same clips, as Ctrl+drag makes them. Returns where each one is now, in the
    // order given.
    std::vector<ClipRef> ShiftClips(
        _Inout_ Sequence& sequence,
        _In_ std::vector<ClipRow> const& rows,
        _In_ std::vector<ClipRef> const& clips,
        _In_ ClipShift shift,
        _In_ bool copy);

    // Places them all again right after the last one ends, on the same tracks and as far apart.
    // Returns the copies, in the order given.
    std::vector<ClipRef> DuplicateClips(_Inout_ Sequence& sequence, _In_ std::vector<ClipRow> const& rows, _In_ std::vector<ClipRef> const& clips);

    // Takes the placements off their tracks. The clips themselves are the caller's to take out
    // (RemoveUnusedClips).
    void RemoveClips(_Inout_ Sequence& sequence, _In_ std::vector<ClipRef> const& clips);

    // What Copy keeps: each placement, its time after the earliest, and its row under the top one.
    std::vector<CopiedClip> CopyClips(_In_ Sequence const& sequence, _In_ std::vector<ClipRow> const& rows, _In_ std::vector<ClipRef> const& clips);

    // Pastes with the top row at a row and the earliest clip at a tick, moved up when they'd run
    // past the last row. Nothing when a clip would land on a row that can't hold it.
    std::optional<std::vector<ClipRef>> PasteClips(
        _Inout_ Sequence& sequence,
        _In_ std::vector<ClipRow> const& rows,
        _In_ size_t row,
        _In_ int64_t tick,
        _In_ std::vector<CopiedClip> const& copied);

    // Up and Down from the keyboard: the clip on a track playing at a tick, or else the one
    // starting or ending nearest to it. Nothing when the track has no clips.
    std::optional<size_t> NearestClip(_In_ Sequence const& sequence, _In_ Track const& track, _In_ int64_t tick) noexcept;
}
