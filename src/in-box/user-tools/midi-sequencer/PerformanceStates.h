// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Performance states (design section 80, idea 13 of section 66.3): a named snapshot of the mixer,
// the T switches, the live transpose button and amount, and Intensity and Variation, recalled by
// hand, by a remote control note or when a scene launches. This is the part with no XAML, so the
// tests use it unchanged: what a state keeps, putting it back on the tracks, the file, which state
// a scene launch recalls and when a recall waiting for its bar is due. The window does the rest
// (MainWindowPerformanceStates.cpp).

#include <sal.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "SequenceModel.h"
#include "SceneThen.h"
#include "Intensity.h"

namespace midisequencer
{
    // The structs a state is made of are in SequenceModel.h, since the sequence keeps them.

    // The start-up controller value a track sets, MIDI 1.0 or MIDI 2.0, as 32 bits. The mixer
    // uses these too.
    std::optional<uint32_t> StartupControllerValue(_In_ Track const& track, _In_ uint8_t controller) noexcept;
    void SetStartupControllerValue(_Inout_ Track& track, _In_ uint8_t controller, _In_ uint32_t value);

    // The sequence as it is now, with the live transpose amount the engine has, as a state.
    PerformanceState CapturePerformanceState(
        _In_ Sequence const& sequence,
        _In_ int32_t transposeAmount,
        _In_ std::wstring const& id,
        _In_ std::wstring const& name);

    // A controller a recall changed, to send to the track's destination straight away: only for a
    // track that doesn't play an automation lane for it, since a lane plays over its start-up value.
    struct StateSend
    {
        std::wstring TrackId{};
        uint8_t Controller{ 0 };
        uint32_t Value{ 0 };

        bool operator==(StateSend const&) const = default;
    };

    // Puts a state's tracks back on a sequence's tracks: mute, solo, T, I and the controllers it
    // kept. Tracks it doesn't know are left alone, and so are tracks it kept that are gone. True
    // when anything changed. Never touches the live values; the window sets those.
    bool ApplyPerformanceStateTracks(
        _Inout_ std::vector<Track>& tracks,
        _In_ PerformanceState const& state,
        _Inout_ std::vector<StateSend>& sends);

    PerformanceState const* FindPerformanceState(_In_ Sequence const& sequence, _In_ std::wstring_view id) noexcept;

    // The state a scene recalls when it launches, or none (no state set, or it's gone).
    PerformanceState const* SceneRecallsState(_In_ Sequence const& sequence, _In_ int32_t scene) noexcept;

    // Keeps states within their caps: names trimmed, duplicate and empty ids dropped, at most
    // MaximumPerformanceStates, and scenes that name a state that's gone name none.
    void NormalizePerformanceStates(_Inout_ Sequence& sequence);

    // The file: the root's "performanceStates" array. ReadPerformanceStatesJson counts what it
    // couldn't use in skipped.
    std::wstring PerformanceStatesToJsonText(_In_ std::vector<PerformanceState> const& states);
    std::vector<PerformanceState> ReadPerformanceStatesJson(
        _In_ winrt::Windows::Data::Json::JsonArray const& array,
        _Inout_ size_t& skipped);

    // A recall waiting for its place: the next bar, or where a scene takes over. Places are
    // unwrapped ticks, which keep counting when the timeline loop goes round, so a bar after the
    // loop's end is still ahead of the playhead.
    struct PendingStateRecall
    {
        std::wstring StateId{};
        int64_t AtUnwrapped{ 0 };

        // Planned for a Then that hasn't launched its scene yet, so it's dropped if the Then
        // doesn't happen.
        bool ForThen{ false };
    };

    // Whether a waiting recall is due, with the playhead at an unwrapped place and lead ticks of
    // music already handed over, or about to be before the window looks again. A recall put in
    // then is heard from its place.
    bool StateRecallDue(_In_ PendingStateRecall const& pending, _In_ int64_t unwrappedPosition, _In_ int64_t lead) noexcept;

    // A recall a scene launch asks for: now (while stopped), or at the tick the scene takes over.
    struct SceneStateRecall
    {
        std::wstring StateId{};
        std::optional<int64_t> AtUnwrapped{};
        bool ForThen{ false };

        bool operator==(SceneStateRecall const&) const = default;
    };

    // Watches the engine's scene launches (SceneThenView) for the window. A scene launched by
    // hand, by a remote control or by a Then recalls its state where it takes over. A Then
    // counting toward a scene with a state is planned as soon as it's known, so the recall is in
    // before the music at its bar is handed over; when the Then launches that scene, it isn't
    // recalled again. Not thread safe: the window keeps one on the UI thread.
    class SceneStateWatcher
    {
    public:
        struct Step
        {
            std::vector<SceneStateRecall> Recalls{};

            // A recall planned for a Then that won't happen now: drop it if it's still waiting.
            bool CancelThen{ false };
        };

        Step Watch(_In_ Sequence const& sequence, _In_ SceneThenView const& view);

        // A new sequence: the next view is the starting point, and nothing is planned.
        void Reset() noexcept;

    private:
        bool m_seen{ false };
        uint64_t m_launches{ 0 };

        bool m_planned{ false };
        int32_t m_plannedScene{ -1 };
        int64_t m_plannedAt{ 0 };
        std::wstring m_plannedState{};
    };
}
