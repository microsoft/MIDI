// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The edits the window makes to a sequence, each as reversible changes for the undo history.
// Free of pch.h and XAML like the rest of the model, so the unit tests use the same code.

#include <sal.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "SequenceModel.h"
#include "SequenceUndo.h"

namespace midisequencer
{
    using ChangeList = std::vector<std::unique_ptr<SequenceChange>>;

    // A clip added to or removed from the sequence's clip list, kept whole so undo can put it back.
    std::unique_ptr<SequenceChange> MakeClipPresenceChange(_In_ Clip clip, _In_ bool added);

    // The track tree before and after an edit. The tree holds no notes (clips do), so a copy of
    // it is small even for a big sequence.
    std::unique_ptr<SequenceChange> MakeTracksChange(_In_ std::vector<Track> before, _In_ std::vector<Track> after);

    // One clip's settings (name, color, length, loop, seed), leaving its notes and events alone.
    std::unique_ptr<SequenceChange> MakeClipSettingsChange(_In_ Clip const& before, _In_ Clip const& after);

    std::unique_ptr<SequenceChange> MakeTempoChange(_In_ std::vector<TempoPoint> before, _In_ std::vector<TempoPoint> after);
    std::unique_ptr<SequenceChange> MakeMeterChange(_In_ std::vector<MeterChange> before, _In_ std::vector<MeterChange> after);
    std::unique_ptr<SequenceChange> MakeSequenceTagsChange(_In_ std::vector<Tag> before, _In_ std::vector<Tag> after);
    std::unique_ptr<SequenceChange> MakeScenesChange(_In_ std::vector<Scene> before, _In_ std::vector<Scene> after);

    // Where a track sits: the list that holds it (the top level or a folder's children) and its
    // index in that list. Nothing when the id isn't in the sequence.
    struct TrackLocation
    {
        std::vector<Track>* Container{ nullptr };
        size_t Index{ 0 };
        Track* Parent{ nullptr };   // the folder, or null at the top level
    };

    TrackLocation LocateTrack(_In_ Sequence& sequence, _In_ std::wstring_view id) noexcept;

    // The folder a track sits in, or null at the top level.
    Track const* ParentFolder(_In_ Sequence const& sequence, _In_ std::wstring_view id) noexcept;

    // True when candidate is the folder itself or anywhere inside it.
    bool IsInside(_In_ Sequence const& sequence, _In_ std::wstring_view candidateId, _In_ std::wstring_view folderId) noexcept;

    // A new track or folder, with a fresh id and the next color in the swatch order.
    Track MakeTrack(_In_ Sequence const& sequence, _In_ std::wstring name, _In_ bool folder);

    // Inserts after the given track, in the same list, or at the end of the top level when the id
    // is empty or unknown. After an open folder it goes inside it, at the end, unless that would
    // nest it deeper than a sequence file keeps.
    void InsertTrackAfter(_Inout_ Sequence& sequence, _In_ std::wstring_view afterId, _In_ Track track);

    // Duplicate track (Pete, December 3 2026): a copy of a track right after it, with everything
    // the track has: its device, group, channel, start-up sound and mixer values, automation, tags,
    // playback offset and timeline. Every clip on its timeline and in its launcher slots is copied
    // too, so editing the copy doesn't change the original. A clip used more than once on the
    // track is copied once, and the copies stay shared the same way. Folders aren't duplicated.
    struct TrackDuplicate
    {
        std::wstring TrackId{};             // empty when nothing was duplicated
        std::vector<Clip> Added{};          // the copied clips, already in the sequence
    };

    TrackDuplicate DuplicateTrack(
        _Inout_ Sequence& sequence,
        _In_ std::wstring_view trackId,
        _In_ std::wstring name,
        _In_ std::function<std::wstring(wchar_t const*)> const& newId);

    // Moves a track into a folder (at its end), or to the top level when folderId is empty.
    // Refuses to move a folder into itself.
    bool MoveTrackToFolder(_Inout_ Sequence& sequence, _In_ std::wstring_view trackId, _In_ std::wstring_view folderId);

    // Up or down within its list. False at either end.
    bool MoveTrackBy(_Inout_ Sequence& sequence, _In_ std::wstring_view trackId, _In_ int32_t delta);

    // Moves tracks and folders, kept in the order given, so they sit together in folderId (the top
    // level when it's empty), just before beforeId (at the end when it's empty). Anything inside a
    // folder that's also moving goes with its folder. Changes nothing, and returns false, when a
    // folder would go inside itself, the place doesn't exist, folders would nest deeper than
    // SequenceLimits allows, or everything is already there.
    bool MoveTracks(
        _Inout_ Sequence& sequence,
        _In_ std::vector<std::wstring> const& trackIds,
        _In_ std::wstring_view folderId,
        _In_ std::wstring_view beforeId);

    std::optional<Track> RemoveTrack(_Inout_ Sequence& sequence, _In_ std::wstring_view trackId);

    // Clips no placement or slot uses any more, taken out of the sequence and returned so the
    // caller can record them for undo.
    std::vector<Clip> RemoveUnusedClips(_Inout_ Sequence& sequence);

    // An empty notes clip, with a fresh id and seed.
    Clip MakeNotesClip(_In_ std::wstring name, _In_ int64_t length);

    // A new pattern clip: drum lanes with nothing on, or one melodic lane.
    Clip MakePatternClip(_In_ std::wstring name, _In_ PatternMode mode);

    // A new seed for a clip, which is what Vary does to a pattern.
    uint32_t MakeSeed();

    // A pattern's steps and settings before and after. Its length and drawn notes follow.
    std::unique_ptr<SequenceChange> MakeClipPatternChange(_In_ std::wstring clipId, _In_ PatternSettings before, _In_ PatternSettings after);

    // A new generator clip of a type, with the settings comp 4 shows for it.
    Clip MakeGeneratorClip(_In_ std::wstring name, _In_ GeneratorType type, _In_ int64_t length);

    // A generator's settings before and after. Its drawn notes follow.
    std::unique_ptr<SequenceChange> MakeClipGeneratorChange(_In_ std::wstring clipId, _In_ GeneratorSettings before, _In_ GeneratorSettings after);

    // The ten colors offered for tracks (0xRRGGBB), in the order the comps show them.
    std::array<uint32_t, 10> const& TrackColorSwatches() noexcept;

    // The channel a new track should play on: the first one no track already uses on that
    // destination, so two tracks don't land on top of each other.
    int8_t NextFreeChannel(_In_ Sequence const& sequence, _In_ EndpointRef const& endpoint, _In_ uint8_t group) noexcept;

    // "Track 3", "Folder 2": the first number not already used by a name of that form.
    std::wstring NextName(_In_ Sequence const& sequence, _In_ std::wstring_view stem);

    // Snaps a tick to a grid. A grid of 0 leaves it alone.
    int64_t SnapTick(_In_ int64_t tick, _In_ int64_t grid) noexcept;

    // A length snapped to a grid and never shorter than one grid step. With a grid of 0 it's left
    // alone, but never shorter than a 1/64 note.
    int64_t SnapLength(_In_ int64_t length, _In_ int64_t grid) noexcept;

    // The Snap choices, shortest first, and the name of each one's string. 0 is Off. "1 bar" is
    // a 4/4 bar whatever the meter.
    struct SnapChoice
    {
        int64_t Ticks;
        wchar_t const* Name;
    };

    inline constexpr SnapChoice SnapChoices[]{
        { 0, L"GridOff" },
        { TicksPerQuarterNote / 16, L"GridSixtyFourth" },
        { TicksPerQuarterNote / 12, L"GridThirtySecondTriplet" },
        { TicksPerQuarterNote / 8, L"GridThirtySecond" },
        { TicksPerQuarterNote / 6, L"GridSixteenthTriplet" },
        { TicksPerQuarterNote / 4, L"GridSixteenth" },
        { TicksPerQuarterNote / 3, L"GridEighthTriplet" },
        { TicksPerQuarterNote / 2, L"GridEighth" },
        { TicksPerQuarterNote * 2 / 3, L"GridQuarterTriplet" },
        { TicksPerQuarterNote, L"GridQuarter" },
        { TicksPerQuarterNote * 4 / 3, L"GridHalfTriplet" },
        { TicksPerQuarterNote * 2, L"GridHalf" },
        { TicksPerQuarterNote * 4, L"GridOneBar" } };

    // ---- automation ----

    // A lane with no points yet. It sends nothing until something is drawn on it.
    AutomationLane MakeLane(_In_ LaneTarget target, _In_ uint16_t number, _In_ uint8_t channel);

    AutomationLane* FindLane(_In_ std::vector<AutomationLane>& lanes, _In_ std::wstring_view id) noexcept;

    // Adds a point after any already at its tick, so a second point at one tick makes a jump.
    // Returns where it went.
    size_t AddLanePoint(_Inout_ AutomationLane& lane, _In_ LanePoint point);

    // Moves a point, but never past its neighbors, so the point being dragged stays the same one.
    void MoveLanePoint(_Inout_ AutomationLane& lane, _In_ size_t index, _In_ int64_t tick, _In_ uint32_t value) noexcept;

    // What was drawn between two ticks replaces the points that were there.
    void ReplaceLanePoints(_Inout_ AutomationLane& lane, _In_ int64_t fromTick, _In_ int64_t toTick, _In_ std::vector<LanePoint> const& drawn);

    std::unique_ptr<SequenceChange> MakeTrackLanesChange(_In_ std::wstring trackId, _In_ std::vector<AutomationLane> before, _In_ std::vector<AutomationLane> after);
    std::unique_ptr<SequenceChange> MakeClipLanesChange(_In_ std::wstring clipId, _In_ std::vector<AutomationLane> before, _In_ std::vector<AutomationLane> after);

    // A clip's other messages, such as the Per-Note Pitch Bend of glide and vibrato (NoteExpression.h).
    std::unique_ptr<SequenceChange> MakeClipEventsChange(_In_ std::wstring clipId, _In_ std::vector<ClipEvent> before, _In_ std::vector<ClipEvent> after);

    // ---- tempo and meter ----

    // The tempo from a tick on: changes the tempo change at that tick, or adds one. A ramp from
    // the change before now ends here.
    void SetTempoAt(_Inout_ std::vector<TempoPoint>& tempo, _In_ int64_t tick, _In_ double beatsPerMinute);

    // Moves a tempo change, but never past its neighbors. The first stays at the start.
    void MoveTempoPoint(_Inout_ std::vector<TempoPoint>& tempo, _In_ size_t index, _In_ int64_t tick, _In_ double beatsPerMinute) noexcept;

    // The first tempo change can't be removed.
    bool RemoveTempoPoint(_Inout_ std::vector<TempoPoint>& tempo, _In_ size_t index) noexcept;

    // The meter from a bar on. Later meter changes stay at the bars they were at, and nothing
    // already recorded or drawn moves.
    void SetMeterAt(_Inout_ std::vector<MeterChange>& meter, _In_ int64_t bar, _In_ uint8_t numerator, _In_ uint8_t denominator);

    // Later meter changes stay at their bars. The first meter can't be removed.
    bool RemoveMeterChange(_Inout_ std::vector<MeterChange>& meter, _In_ size_t index);

    // Moves a meter change, not the first, to the start of another bar. The other changes keep
    // their bar numbers, as SetMeterAt and RemoveMeterChange leave them. Notes stay where they are
    // in time. False when nothing moves.
    bool MoveMeterChange(_Inout_ std::vector<MeterChange>& meter, _In_ size_t index, _In_ int64_t toBar);

    // Showing or hiding the Meter row.
    std::unique_ptr<SequenceChange> MakeMeterRowChange(_In_ bool before, _In_ bool after);

    // Learning or forgetting a controller for Intensity or Variation (design section 75).
    std::unique_ptr<SequenceChange> MakeSequenceControllersChange(_In_ std::vector<ControllerMapping> before, _In_ std::vector<ControllerMapping> after);

    // Saving, renaming, updating or deleting a performance state (design section 80).
    std::unique_ptr<SequenceChange> MakePerformanceStatesChange(_In_ std::vector<PerformanceState> before, _In_ std::vector<PerformanceState> after);
}
