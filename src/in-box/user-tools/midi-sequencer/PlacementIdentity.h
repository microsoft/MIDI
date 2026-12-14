// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Which placement is which while a sequence is open. A placement's index on its track changes
// whenever a clip before it moves, so a selection, an open editor or a command that waited for
// something can't hold on to an index. Each placement gets a number instead (Placement::RuntimeId)
// that stays with it when it moves, even to another track, and through undo and redo. The number
// is never saved and isn't part of the placement's value.
//
// The rules:
// - Reading a sequence, or making a new one, gives every placement an id before anything selects
//   it or records it for undo.
// - Anything that makes a placement (adding, copying, pasting, importing, splitting, joining)
//   leaves the new one at NoPlacementId, and the edit gives it an id before the edit is recorded
//   for undo. Code that copies a placement sets the copy's id back to NoPlacementId.
// - A move keeps the id. A split keeps it on the left part; the right part is new. A join is new.
// - An edit that would leave a placement without an id, or two placements with the same id, is
//   refused. Ids are never renumbered to hide the problem.

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // Hands out placement ids for one window. It never goes back, not even on undo, so an id undo
    // took away is never given to a different placement later.
    class PlacementIdSource
    {
    public:
        PlacementId Next() noexcept;

        // The id Next would give, for tests and diagnostics.
        PlacementId Upcoming() const noexcept { return m_next; }

    private:
        PlacementId m_next{ 1 };
    };

    // Gives an id to each placement that has none, on every track and in every folder. Placements
    // with an id keep it. Returns how many got one.
    size_t AssignNewPlacementIds(_Inout_ std::vector<Track>& tracks, _Inout_ PlacementIdSource& source) noexcept;

    // Gives every placement a new id, for a sequence just read or made.
    void AssignAllPlacementIds(_Inout_ Sequence& sequence, _Inout_ PlacementIdSource& source) noexcept;

    // Takes the ids off a track's placements, and its folder's tracks', so a copy gets its own.
    void ForgetPlacementIds(_Inout_ Track& track) noexcept;

    enum class PlacementIdProblem : uint8_t
    {
        None,
        Missing,
        Duplicate,
    };

    struct PlacementIdCheck
    {
        PlacementIdProblem Problem{ PlacementIdProblem::None };

        // The track with the first placement found wrong, and that placement's id.
        std::wstring TrackId{};
        PlacementId Id{ NoPlacementId };

        bool Passed() const noexcept { return Problem == PlacementIdProblem::None; }
    };

    // Whether every placement has an id and no two share one.
    PlacementIdCheck CheckPlacementIds(_In_ std::vector<Track> const& tracks);

    struct PlacementLocation
    {
        std::wstring TrackId{};
        size_t Index{ SIZE_MAX };
    };

    // Where the placement with this id is now, on any track.
    std::optional<PlacementLocation> FindPlacementById(_In_ std::vector<Track> const& tracks, _In_ PlacementId id);

    // The placement at this index on this track, or NoPlacementId.
    PlacementId PlacementIdAt(_In_ Sequence const& sequence, _In_ std::wstring_view trackId, _In_ size_t index) noexcept;
}
