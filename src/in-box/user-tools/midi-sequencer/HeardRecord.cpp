// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "HeardRecord.h"

#include <algorithm>
#include <cstring>

namespace midisequencer
{
    _Use_decl_annotations_
    void HeardPins::Add(uint64_t clip, uint64_t pass) noexcept
    {
        for (size_t i = 0; i < Count; ++i)
        {
            if (Pins[i].Clip == clip)
            {
                Pins[i].Pass = pass;
                return;
            }
        }

        if (Count < Most)
        {
            Pins[Count] = HeardPin{ clip, pass };
            ++Count;
        }
        else
        {
            More = true;
        }
    }

    _Use_decl_annotations_
    std::optional<uint64_t> HeardPins::PassOf(uint64_t clip) const noexcept
    {
        for (size_t i = 0; i < Count && i < Most; ++i)
        {
            if (Pins[i].Clip == clip)
            {
                return Pins[i].Pass;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    bool SameHeardContext(HeardStretch const& a, HeardStretch const& b) noexcept
    {
        return a.Run == b.Run && a.Play == b.Play && a.Clip == b.Clip && a.ClipStartUnwrapped == b.ClipStartUnwrapped &&
            a.Harmony.Shift == b.Harmony.Shift && a.Harmony.ShiftInScaleSteps == b.Harmony.ShiftInScaleSteps &&
            a.Harmony.NoTransposeKey == b.Harmony.NoTransposeKey && a.Harmony.Chord == b.Harmony.Chord &&
            a.Harmony.ChordStart == b.Harmony.ChordStart && a.Harmony.ChordsEndBy == b.Harmony.ChordsEndBy &&
            a.Transposes == b.Transposes && a.Fill == b.Fill && a.Pins == b.Pins;
    }

    _Use_decl_annotations_
    void HeardRing::Store(size_t slot, HeardStretch const& stretch) noexcept
    {
        std::array<uint64_t, Words> words{};
        std::memcpy(words.data(), &stretch, sizeof(stretch));

        auto& target = m_slots[slot];
        auto const version = target.Version.load(std::memory_order_relaxed);

        target.Version.store(version + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);

        for (size_t i = 0; i < Words; ++i)
        {
            target.Data[i].store(words[i], std::memory_order_relaxed);
        }

        target.Version.store(version + 2, std::memory_order_release);
    }

    _Use_decl_annotations_
    bool HeardRing::Load(size_t slot, HeardStretch& stretch) const noexcept
    {
        stretch = HeardStretch{};

        auto const& source = m_slots[slot];
        auto const before = source.Version.load(std::memory_order_acquire);

        // Never written, or being written now.
        if (before == 0 || (before & 1) != 0)
        {
            return false;
        }

        std::array<uint64_t, Words> words{};

        for (size_t i = 0; i < Words; ++i)
        {
            words[i] = source.Data[i].load(std::memory_order_relaxed);
        }

        std::atomic_thread_fence(std::memory_order_acquire);

        if (source.Version.load(std::memory_order_relaxed) != before)
        {
            return false;
        }

        std::memcpy(&stretch, words.data(), sizeof(stretch));
        return true;
    }

    _Use_decl_annotations_
    void HeardRing::Write(HeardStretch const& piece) noexcept
    {
        // It carries on from the newest when it starts where that ended, in time, in the song and
        // unwrapped, so going round the loop always starts a new stretch.
        auto const carriesOn = m_written > 0 && m_newest.To == piece.From && m_newest.EndTick == piece.StartTick &&
            m_newest.StartUnwrapped + (m_newest.EndTick - m_newest.StartTick) == piece.StartUnwrapped && SameHeardContext(m_newest, piece);

        if (carriesOn)
        {
            m_newest.To = piece.To;
            m_newest.EndTick = piece.EndTick;
            Store(static_cast<size_t>((m_written - 1) % HeardStretchesPerTrack), m_newest);
            return;
        }

        auto stretch = piece;
        stretch.Sequence = m_written;
        stretch.RunIndex = m_written > 0 && m_newest.Run == piece.Run ? m_newest.RunIndex + 1 : 0;

        Store(static_cast<size_t>(m_written % HeardStretchesPerTrack), stretch);

        m_newest = stretch;
        ++m_written;
        m_count.store(m_written, std::memory_order_release);
    }

    _Use_decl_annotations_
    HeardLookup HeardRing::Find(uint64_t timestamp, uint32_t run) const noexcept
    {
        HeardLookup lookup{};
        lookup.Run = run;

        auto const count = m_count.load(std::memory_order_acquire);
        auto const reach = std::min<uint64_t>(count, HeardStretchesPerTrack);

        // The oldest stretch of the run still in the ring, while looking back from the newest.
        std::optional<uint32_t> oldest{};

        for (uint64_t back = 0; back < reach; ++back)
        {
            auto const ordinal = count - 1 - back;
            HeardStretch stretch{};

            // Being written, or written over since the count was read.
            if (!Load(static_cast<size_t>(ordinal % HeardStretchesPerTrack), stretch) || stretch.Sequence != ordinal)
            {
                lookup.Result = HeardResult::LostRace;
                return lookup;
            }

            // A run that started after the caller read the run playing.
            if (stretch.Run > run)
            {
                continue;
            }

            if (stretch.Run < run)
            {
                break;
            }

            oldest = stretch.RunIndex;

            // Past the newest, or in a gap between two.
            if (timestamp >= stretch.To)
            {
                lookup.Result = HeardResult::NotYet;
                return lookup;
            }

            if (timestamp >= stretch.From)
            {
                lookup.Result = HeardResult::Found;
                lookup.Stretch = stretch;
                return lookup;
            }
        }

        // Before every stretch of the run: not heard yet when the run's first is still here,
        // otherwise written over.
        lookup.Result = !oldest.has_value() || *oldest == 0 ? HeardResult::NotYet : HeardResult::Unavailable;
        return lookup;
    }

    _Use_decl_annotations_
    HeardStretch const* HeardWatch::Update(HeardLookup const& lookup) noexcept
    {
        switch (lookup.Result)
        {
        case HeardResult::Found:
            m_last = lookup.Stretch;
            m_has = true;
            break;
        case HeardResult::Unavailable:
            m_has = false;
            break;
        default:
            if (m_has && m_last.Run != lookup.Run)
            {
                m_has = false;
            }
            break;
        }

        return m_has ? &m_last : nullptr;
    }
}
