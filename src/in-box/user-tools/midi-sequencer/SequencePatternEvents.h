// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// A pattern's event lanes: rows of steps that send a controller, pitch bend, pressure, program or
// parameter message once, instead of playing a note. They are separate from the note lanes, so a
// pattern without them plays exactly as it did, and a pattern with only them is a pattern too.
// What a step sends depends only on the clip's seed, the lane and the pass, like a note's does, so
// playing from the start, jumping, slicing a render and exporting all send the same messages.
// Free of pch.h and XAML like the rest of the model, so the unit tests use the same code.

#include <sal.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    struct HumanizeContext;

    inline constexpr size_t MaximumPatternEventLanes = 64;

    // What a step starts with: the middle of the range, which is a pitch bend's center, half of a
    // controller's or parameter's range, and the first program for a program.
    uint32_t DefaultEventValue(_In_ LaneTarget target) noexcept;

    // The number a target keeps, in range: a controller's 0 to 127, a registered or assignable
    // parameter's bank * 128 + index, and 0 for the targets that have none.
    uint16_t EventLaneNumber(_In_ LaneTarget target, _In_ uint16_t number) noexcept;

    // A lane's value as people see and type it: percent, plus or minus from the center for pitch
    // bend, and the program counted from 1. The automation lanes and the event lanes share these,
    // so a program is always the scaled-up 32-bit value of its 7-bit number.
    double LaneValueToUnits(_In_ LaneTarget target, _In_ uint32_t value) noexcept;

    // The value for units someone typed, or nothing when they're out of range.
    std::optional<uint32_t> UnitsToLaneValue(_In_ LaneTarget target, _In_ double units) noexcept;

    // An empty lane for a target, with a new id.
    PatternEventLane MakePatternEventLane(_In_ LaneTarget target, _In_ uint16_t number, _In_ uint8_t channel, _In_ uint16_t stepCount);

    PatternEventStep const* FindEventStep(_In_ PatternEventLane const& lane, _In_ uint16_t index) noexcept;
    PatternEventStep* FindEventStep(_Inout_ PatternEventLane& lane, _In_ uint16_t index) noexcept;

    // Turns a step on with the value, or off. Returns the step when it's on.
    PatternEventStep* SetEventStepOn(_Inout_ PatternEventLane& lane, _In_ uint16_t index, _In_ bool on, _In_ uint32_t value);

    // ---- timing, the way a note lane's is (SequencePatternTiming.h) ----

    int64_t LaneStepTicks(_In_ PatternSettings const& pattern, _In_ PatternEventLane const& lane) noexcept;
    bool LaneHasOwnStepSize(_In_ PatternSettings const& pattern, _In_ PatternEventLane const& lane) noexcept;
    uint16_t LaneStepCount(_In_ PatternSettings const& pattern, _In_ PatternEventLane const& lane) noexcept;
    uint64_t LaneStepsPerPass(_In_ PatternSettings const& pattern, _In_ PatternEventLane const& lane) noexcept;
    uint8_t LaneSwing(_In_ PatternSettings const& pattern, _In_ PatternEventLane const& lane) noexcept;

    // Gives an event lane a step size of its own, or the pattern's with 0, as SetLaneStepTicks
    // does for a drum lane. A lane whose steps filled the pass before still does after.
    void SetEventLaneStepTicks(_Inout_ PatternSettings& pattern, _In_ size_t lane, _In_ int64_t stepTicks) noexcept;

    // A new number of steps or step size for the pattern, for its event lanes: they follow the
    // way a drum lane does. Called by SetPatternStepCount and SetPatternStepTicks with the lanes'
    // state from before the change.
    std::vector<bool> EventLanesFillingPass(_In_ PatternSettings const& pattern);
    void FollowPatternStepCount(_Inout_ PatternSettings& pattern, _In_ uint16_t before, _In_ std::vector<bool> const& filled);
    void FollowPatternStepTicks(_Inout_ PatternSettings& pattern, _In_ int64_t stepTicks, _In_ std::vector<bool> const& filled);

    // Counts, values, steps and timing in range, steps in order and one per index, an id for each
    // lane. NormalizePattern calls it.
    void NormalizePatternEvents(_Inout_ PatternSettings& pattern);

    // Whether the event lanes of two patterns, and everything about them, are the same.
    bool SamePatternEvents(_In_ PatternSettings const& a, _In_ PatternSettings const& b) noexcept;

    // Copies the event lanes, so picking a starter pattern keeps them.
    void KeepPatternEvents(_In_ PatternSettings const& from, _Inout_ PatternSettings& to);

    // Whether any event step is on, and whether any of them has a Fill or a Not fill condition.
    bool PatternHasEventSteps(_In_ PatternSettings const& pattern) noexcept;
    bool PatternEventsHaveFills(_In_ PatternSettings const& pattern) noexcept;

    // A number that changes whenever anything about the pattern's event lanes does, for the
    // caches of what a pattern plays.
    uint64_t PatternEventsPrint(_In_ PatternSettings const& pattern) noexcept;

    // ---- what a step sends ----

    // The message a lane sends for a value, as the MIDI 2.0 message it's stored and rendered as,
    // on group 0 and the lane's channel. A program's value is the 32-bit scaled one.
    void BuildEventMessage(_In_ PatternEventLane const& lane, _In_ uint32_t value, _Out_ ClipEvent& event) noexcept;

    // Each message one pass of a pattern's event lanes sends that starts inside [fromTick, toTick),
    // in lane order and then step order. The pass starts at passStart and is cut off at passEnd.
    // A step plays by its condition and its chance, worked out from the clip's seed, the lane and
    // the pass. It lands where the lane's push, the pattern's swing and groove and the step's
    // nudge put it, and a step pushed past the pass's end plays at its last tick. There's no
    // Humanize, ratchet, grace, accent, slide or length. With fill, Fill and Not fill read every
    // pass as a fill pass. humanize only says where the song's tempo is.
    void ForEachPatternEvent(
        _In_ Clip const& clip,
        _In_ int64_t passStart,
        _In_ int64_t passEnd,
        _In_ uint64_t pass,
        _In_ int64_t fromTick,
        _In_ int64_t toTick,
        _In_ std::function<void(ClipEvent const&)> const& add,
        _In_opt_ HumanizeContext const* humanize = nullptr,
        _In_ bool fill = false);

    // ---- tools for an event lane. Each returns false when nothing changed. ----

    bool ShiftEventLaneSteps(_Inout_ PatternSettings& pattern, _In_ size_t lane, _In_ int32_t steps);
    bool ReverseEventLaneSteps(_Inout_ PatternSettings& pattern, _In_ size_t lane);
    bool ClearEventLaneSteps(_Inout_ PatternSettings& pattern, _In_ size_t lane);

    // Moves a lane to just before the lane now at `before`, or to the end when `before` is the
    // number of lanes. False when that's where it already is.
    bool MovePatternEventLane(_Inout_ PatternSettings& pattern, _In_ size_t lane, _In_ size_t before) noexcept;

    // An event lane as copied inside the app: the lane itself, and how many steps the pattern it
    // came from ran. A copy of an event lane never pastes into a note lane, or the other way.
    struct PatternEventLaneCopy
    {
        PatternEventLane Lane{};
        uint16_t StepCount{ 16 };
    };

    std::optional<PatternEventLaneCopy> CopyPatternEventLane(_In_ PatternSettings const& pattern, _In_ size_t lane);

    // The copied steps in place of the lane's own. The lane keeps its target and its timing.
    bool PasteEventLaneSteps(_Inout_ PatternSettings& pattern, _In_ size_t lane, _In_ PatternEventLaneCopy const& copy);

    // The copied lane added after the others, with a new id, while there's room for another lane.
    bool PasteAsNewEventLane(_Inout_ PatternSettings& pattern, _In_ PatternEventLaneCopy const& copy);

    // ---- what two event lanes become once a destination has had its say ----

    // Two event lanes of one pattern that send the very same message from one track: the same
    // target and number, and the same channel once the track's destination has set it. Pattern
    // edits that would add one are refused. A destination change or a file that makes one only
    // gets a warning: both lanes still play, in their stored order.
    struct PatternEventCollision
    {
        // The track that places the clip, whose destination makes the lanes one. Empty when the
        // clip isn't placed on a track yet and the lanes are compared as stored.
        std::wstring TrackId{};
        std::wstring TrackName{};

        std::wstring ClipId{};
        std::wstring FirstLaneId{};
        std::wstring SecondLaneId{};

        // What both send, after the destination: the target, number and channel.
        LaneTarget Target{ LaneTarget::Controller };
        uint16_t Number{ 0 };
        uint8_t Channel{ 0 };

        // Set when SecondLaneId is an automation lane of the track or the clip that sends the same
        // thing as the event lane FirstLaneId, rather than another event lane. Both play, and the
        // event's value holds until that automation next changes it or sends it again. This is
        // only ever reported by FindEventCollisions: no edit is refused for it.
        bool WithAutomation{ false };

        bool operator==(PatternEventCollision const&) const = default;
    };

    // The collisions among a pattern's lanes, at each track that places the clip, or as stored
    // when none does. Uses the pattern given, not the clip's own, so a change can be checked
    // before it's made.
    std::vector<PatternEventCollision> FindPatternEventCollisions(
        _In_ Sequence const& sequence,
        _In_ std::wstring_view clipId,
        _In_ PatternSettings const& pattern);

    // Every collision in the sequence, and every event lane that sends what automation of its track
    // or clip also sends (WithAutomation): what a loaded file or a route change is warned about.
    std::vector<PatternEventCollision> FindEventCollisions(_In_ Sequence const& sequence);

    // The first collision in `after` between two lanes that didn't both send that message from
    // that track in `before`, so only an edit that brings a lane into a collision is refused.
    // Lanes are matched by id, so moving or removing lanes that already collided, or an edit
    // about something else, is never refused. Nothing when the edit adds none.
    std::optional<PatternEventCollision> FindNewEventCollision(
        _In_ Sequence const& sequence,
        _In_ std::wstring_view clipId,
        _In_ PatternSettings const& before,
        _In_ PatternSettings const& after);
}
