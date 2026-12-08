// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Performance effects (design section 74, idea 6 of section 66.3): hold a button and the music
// changes until it's let go.
//
//   Repeat 1/4, 1/8, 1/16   each track with Effects on plays the last slice of what it played
//                           again and again, from the next slice on the grid
//   Half time               each track with Effects on plays at half speed from the next beat
//   Fill                    patterns on those tracks play their Fill steps instead of their Not
//                           fill steps (section 40)
//
// Effects is a track's own switch (Track::Effects), on by default. Live transpose's T has nothing
// to do with it.
//
// Repeat and Half time change time, so only one plays at once: the one pressed last that's still
// held. Fill goes with either. The same button can be held from several places (the stage view,
// the transport's Effects flyout, a remote control note, or turned on by a screen reader); it's let
// go when every one of them has let go.
//
// Free of pch.h and XAML, so the unit tests use it unchanged. The engine's part is
// PlaybackEngineEffects.cpp.

#include <sal.h>

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include "SequenceModel.h"
#include "SequenceRender.h"

namespace midisequencer
{
    // The buttons, in the order they're shown. Remote control notes 103 to 107 are these in order.
    enum class PerformanceEffect : uint8_t
    {
        Repeat4 = 0,
        Repeat8 = 1,
        Repeat16 = 2,
        HalfTime = 3,
        Fill = 4,
    };

    inline constexpr size_t PerformanceEffectCount = 5;

    // What changes time. At most one at once.
    enum class TimeEffect : uint8_t
    {
        None = 0,
        Repeat4 = 1,
        Repeat8 = 2,
        Repeat16 = 3,
        HalfTime = 4,
    };

    // Where a button is held from. Each is let go on its own.
    enum class EffectSource : uint8_t
    {
        Stage = 0,
        Transport = 1,
        Remote = 2,

        // Turned on and stays on, for a screen reader's Invoke, which can't hold.
        Latch = 3,
    };

    struct EffectsNow
    {
        TimeEffect Time{ TimeEffect::None };
        bool Fill{ false };

        bool operator==(EffectsNow const&) const = default;
    };

    class EffectsHeld
    {
    public:
        // Each says whether what plays (Now) changed.
        bool Press(_In_ PerformanceEffect effect, _In_ EffectSource source) noexcept;
        bool Release(_In_ PerformanceEffect effect, _In_ EffectSource source) noexcept;
        bool ReleaseAll() noexcept;

        bool IsHeld(_In_ PerformanceEffect effect) const noexcept;
        bool IsHeldBy(_In_ PerformanceEffect effect, _In_ EffectSource source) const noexcept;

        // The time effect pressed last that's still held, and Fill.
        EffectsNow Now() const noexcept;

    private:
        std::array<uint8_t, PerformanceEffectCount> m_sources{};
        std::array<uint64_t, PerformanceEffectCount> m_pressedAt{};
        uint64_t m_presses{ 0 };
    };

    TimeEffect TimeEffectOf(_In_ PerformanceEffect effect) noexcept;

    // How long a repeated slice is, in ticks. 0 for anything but a repeat.
    int64_t RepeatSliceTicks(_In_ TimeEffect effect) noexcept;

    // The grid a time effect starts on: its slice, or the beat for Half time. Letting go, and Fill,
    // take effect at the next sixteenth note.
    int64_t EffectStartGrid(_In_ TimeEffect effect) noexcept;
    inline constexpr int64_t EffectChangeGrid = TicksPerQuarterNote / 4;

    // A repeat's slice: the messages played in [start, end), at ticks counted from start. A note
    // keeps its end, cut at the slice's end; an end whose start came before the slice is left out.
    // Ends are paired with starts on the same group, channel and number, oldest first. At most
    // 4096 messages are kept.
    std::vector<RenderedMessage> CaptureRepeatSlice(_In_ std::vector<RenderedMessage> const& played, _In_ int64_t start, _In_ int64_t end);

    // The slice played again every length ticks from anchor: each message whose start lands in
    // [from, to), with its note's end, in time order. Ticks are absolute.
    void ReplayRepeatSlice(
        _In_ std::vector<RenderedMessage> const& slice,
        _In_ int64_t length,
        _In_ int64_t anchor,
        _In_ int64_t from,
        _In_ int64_t to,
        _Inout_ std::vector<RenderedMessage>& out);

    // Half time from anchor: the music rendered for [from, to) comes from [first, second) at half
    // speed, and a tick from there plays at HalfTimeTick. Back to back ranges never miss or repeat a
    // tick.
    std::pair<int64_t, int64_t> HalfTimeSource(_In_ int64_t anchor, _In_ int64_t from, _In_ int64_t to) noexcept;
    int64_t HalfTimeTick(_In_ int64_t anchor, _In_ int64_t sourceTick) noexcept;
}
