// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// What each track played, for the clip editor's previews while playing (BL05 and BL06, design
// live-preview-context-proposal.md). The engine renders ahead of what's heard. For each stretch
// it renders with one context (the clip, the live transpose, the chord from the keyboard, Fill
// and the passes frozen generators play), it writes a HeardStretch into the track's HeardRing.
// The window finds the stretch under the playhead without waiting on playback.
//
// Free of pch.h and WinRT, so the unit tests use it unchanged.

#include <sal.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <type_traits>

#include "LiveChords.h"

namespace midisequencer
{
    // A clip ID as a number (64-bit FNV-1a), so a stretch holds no string and writing one never
    // allocates. 0 is kept for the timeline. Two IDs that give the same number only make a
    // preview wrong for a moment.
    constexpr uint64_t HeardClipHash(_In_ std::wstring_view clipId) noexcept
    {
        uint64_t hash{ 0xCBF29CE484222325ull };

        for (auto const c : clipId)
        {
            hash = (hash ^ static_cast<uint64_t>(static_cast<uint16_t>(c))) * 0x100000001B3ull;
        }

        return hash == 0 ? 1 : hash;
    }

    // A frozen clip, by its HeardClipHash, and the pass it played.
    struct HeardPin
    {
        uint64_t Clip{ 0 };
        uint64_t Pass{ 0 };

        bool operator==(HeardPin const&) const = default;
    };

    // The frozen clips a render played, at most four. More says there were others.
    struct HeardPins
    {
        static constexpr size_t Most = 4;

        std::array<HeardPin, Most> Pins{};
        uint8_t Count{ 0 };
        bool More{ false };

        void Add(_In_ uint64_t clip, _In_ uint64_t pass) noexcept;

        // The pass a frozen clip played, when it's one of the four.
        std::optional<uint64_t> PassOf(_In_ uint64_t clip) const noexcept;

        bool operator==(HeardPins const&) const = default;
    };

    enum class HeardPlay : uint8_t
    {
        Timeline,
        LaunchedClip,
        Stopped,
    };

    // One stretch of a track's rendering with one context. Plain numbers only, so it's copied as
    // words.
    struct HeardStretch
    {
        // When it's heard, as clock timestamps: From up to, not including, To.
        uint64_t From{ 0 };
        uint64_t To{ 0 };

        // Which stretch of the ring this is, counted from the first. Only goes up.
        uint64_t Sequence{ 0 };

        // The song ticks it covers (wrapped round the loop), and the unwrapped tick at StartTick.
        // Inside one stretch, the two differ by the same amount.
        int64_t StartTick{ 0 };
        int64_t EndTick{ 0 };
        int64_t StartUnwrapped{ 0 };

        // The run it belongs to (a number that goes up at each start, jump and stop) and which
        // stretch of that run it is, from 0.
        uint32_t Run{ 0 };
        uint32_t RunIndex{ 0 };

        // What the track played: its timeline, or a launched clip (by HeardClipHash) from the
        // unwrapped tick it was launched at.
        HeardPlay Play{ HeardPlay::Timeline };
        uint64_t Clip{ 0 };
        int64_t ClipStartUnwrapped{ 0 };

        // The live transpose (Harmony.Shift, in semitones or scale steps) and the chord from the
        // keyboard it was rendered with, and whether the track moves with live transpose.
        LiveHarmony Harmony{};
        bool Transposes{ false };

        bool Fill{ false };

        HeardPins Pins{};
    };

    static_assert(std::is_trivially_copyable_v<KeyboardChord>);
    static_assert(std::is_trivially_copyable_v<LiveHarmony>);
    static_assert(std::is_trivially_copyable_v<HeardStretch>);

    // Whether two stretches were rendered with the same context: everything except when they're
    // heard, which ticks they cover and where they are in the ring.
    bool SameHeardContext(_In_ HeardStretch const& a, _In_ HeardStretch const& b) noexcept;

    enum class HeardResult : uint8_t
    {
        Found,          // the stretch heard at that time
        NotYet,         // nothing of this run is heard yet, or there's a gap there
        Unavailable,    // it was written over: the ring is too small for how far ahead playback renders
        LostRace,       // the engine was writing it: keep the last copy and try at the next frame
    };

    struct HeardLookup
    {
        HeardResult Result{ HeardResult::NotYet };
        HeardStretch Stretch{};

        // The run it looked in, so a caller keeping its last copy can tell it's from an older one.
        uint32_t Run{ 0 };
    };

    inline constexpr size_t HeardStretchesPerTrack = 32;

    // What a preview keeps from frame to frame. The last stretch found is kept through a lost race
    // or a gap in the same run, and dropped when it was written over or the run changed.
    class HeardWatch
    {
    public:
        // The stretch to show with, or null to show what's shown while stopped.
        HeardStretch const* Update(_In_ HeardLookup const& lookup) noexcept;

        void Forget() noexcept { m_has = false; }

    private:
        HeardStretch m_last{};
        bool m_has{ false };
    };

    // A fixed ring of stretches for one track. One thread writes, under playback's lock, without
    // allocating; any thread reads, without a lock. Each slot is a sequence lock: the writer makes
    // its version odd, writes the words and makes it even again, and a reader that sees the
    // version odd or changed throws its copy away. A reader tries once and never spins.
    class HeardRing
    {
    public:
        static constexpr size_t Words = (sizeof(HeardStretch) + sizeof(uint64_t) - 1) / sizeof(uint64_t);

        // Adds what one piece of rendering played. A piece that carries on from the newest stretch,
        // in the same run with the same context, makes it longer instead. Sequence and RunIndex
        // are filled in here. Writer only.
        void Write(_In_ HeardStretch const& piece) noexcept;

        // The stretch of the run heard at a clock timestamp. Any thread.
        HeardLookup Find(_In_ uint64_t timestamp, _In_ uint32_t run) const noexcept;

    private:
        struct Slot
        {
            std::atomic<uint64_t> Version{ 0 };
            std::array<std::atomic<uint64_t>, Words> Data{};
        };

        void Store(_In_ size_t slot, _In_ HeardStretch const& stretch) noexcept;
        bool Load(_In_ size_t slot, _Out_ HeardStretch& stretch) const noexcept;

        std::array<Slot, HeardStretchesPerTrack> m_slots{};

        // How many stretches were ever written, for readers.
        std::atomic<uint64_t> m_count{ 0 };

        // The writer's own: how many it wrote, and its copy of the newest.
        uint64_t m_written{ 0 };
        HeardStretch m_newest{};
    };
}
