// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PerformanceEffects.h"

#include <algorithm>
#include <deque>
#include <optional>
#include <unordered_map>

namespace midisequencer
{
    namespace
    {
        size_t IndexOf(PerformanceEffect effect) noexcept
        {
            return std::min(static_cast<size_t>(effect), PerformanceEffectCount - 1);
        }

        uint8_t BitOf(EffectSource source) noexcept
        {
            return static_cast<uint8_t>(1u << (static_cast<uint8_t>(source) & 0x07));
        }

        // Group, channel and note number, as the engine pairs a note's start and end.
        uint32_t NoteKey(RenderedMessage const& message) noexcept
        {
            return message.Words[0] & 0x0F0FFF00u;
        }

        constexpr size_t MaximumSliceMessages = 4096;
    }

    _Use_decl_annotations_
    bool EffectsHeld::Press(PerformanceEffect effect, EffectSource source) noexcept
    {
        auto const before = Now();
        auto const index = IndexOf(effect);

        if (m_sources[index] == 0)
        {
            m_pressedAt[index] = ++m_presses;
        }

        m_sources[index] |= BitOf(source);
        return Now() != before;
    }

    _Use_decl_annotations_
    bool EffectsHeld::Release(PerformanceEffect effect, EffectSource source) noexcept
    {
        auto const before = Now();
        m_sources[IndexOf(effect)] &= static_cast<uint8_t>(~BitOf(source));
        return Now() != before;
    }

    bool EffectsHeld::ReleaseAll() noexcept
    {
        auto const before = Now();
        m_sources.fill(0);
        return Now() != before;
    }

    _Use_decl_annotations_
    bool EffectsHeld::IsHeld(PerformanceEffect effect) const noexcept
    {
        return m_sources[IndexOf(effect)] != 0;
    }

    _Use_decl_annotations_
    bool EffectsHeld::IsHeldBy(PerformanceEffect effect, EffectSource source) const noexcept
    {
        return (m_sources[IndexOf(effect)] & BitOf(source)) != 0;
    }

    EffectsNow EffectsHeld::Now() const noexcept
    {
        EffectsNow now{};
        now.Fill = IsHeld(PerformanceEffect::Fill);

        uint64_t latest{ 0 };

        for (auto const effect : { PerformanceEffect::Repeat4, PerformanceEffect::Repeat8, PerformanceEffect::Repeat16, PerformanceEffect::HalfTime })
        {
            auto const index = IndexOf(effect);

            if (m_sources[index] != 0 && m_pressedAt[index] >= latest)
            {
                latest = m_pressedAt[index];
                now.Time = TimeEffectOf(effect);
            }
        }

        return now;
    }

    _Use_decl_annotations_
    TimeEffect TimeEffectOf(PerformanceEffect effect) noexcept
    {
        switch (effect)
        {
        case PerformanceEffect::Repeat4: return TimeEffect::Repeat4;
        case PerformanceEffect::Repeat8: return TimeEffect::Repeat8;
        case PerformanceEffect::Repeat16: return TimeEffect::Repeat16;
        case PerformanceEffect::HalfTime: return TimeEffect::HalfTime;
        default: return TimeEffect::None;
        }
    }

    _Use_decl_annotations_
    int64_t RepeatSliceTicks(TimeEffect effect) noexcept
    {
        switch (effect)
        {
        case TimeEffect::Repeat4: return TicksPerQuarterNote;
        case TimeEffect::Repeat8: return TicksPerQuarterNote / 2;
        case TimeEffect::Repeat16: return TicksPerQuarterNote / 4;
        default: return 0;
        }
    }

    _Use_decl_annotations_
    int64_t EffectStartGrid(TimeEffect effect) noexcept
    {
        auto const slice = RepeatSliceTicks(effect);
        return slice > 0 ? slice : TicksPerQuarterNote;
    }

    _Use_decl_annotations_
    std::vector<RenderedMessage> CaptureRepeatSlice(std::vector<RenderedMessage> const& played, int64_t start, int64_t end)
    {
        std::vector<RenderedMessage> slice{};

        if (end <= start)
        {
            return slice;
        }

        // Pair each end with the oldest start still open on its note, in the order they were
        // played: a note's end always comes after its start.
        constexpr size_t NoEnd = static_cast<size_t>(-1);
        std::vector<size_t> endOf(played.size(), NoEnd);
        std::unordered_map<uint32_t, std::deque<size_t>> open{};

        for (size_t i = 0; i < played.size(); ++i)
        {
            auto const& message = played[i];

            if (message.Kind == RenderedKind::NoteOn)
            {
                open[NoteKey(message)].push_back(i);
            }
            else if (message.Kind == RenderedKind::NoteOff)
            {
                auto const found = open.find(NoteKey(message));

                if (found != open.end() && !found->second.empty())
                {
                    endOf[found->second.front()] = i;
                    found->second.pop_front();
                }
            }
        }

        for (size_t i = 0; i < played.size() && slice.size() + 2 <= MaximumSliceMessages; ++i)
        {
            auto const& message = played[i];

            if (message.Kind == RenderedKind::NoteOff || message.Tick < start || message.Tick >= end)
            {
                continue;
            }

            auto copy = message;
            copy.Tick = message.Tick - start;
            slice.push_back(copy);

            if (message.Kind == RenderedKind::NoteOn)
            {
                // Its end, cut at the slice's end and at least a tick after the start. A start whose
                // end hasn't been played yet ends with the slice, as a note off on the same note.
                RenderedMessage off{};

                if (endOf[i] != NoEnd)
                {
                    off = played[endOf[i]];
                }
                else
                {
                    off = message;
                    off.Kind = RenderedKind::NoteOff;
                    off.Words[0] = (message.Words[0] & 0xFF0FFFFFu) | 0x00800000u;
                    off.Words[1] = 0;
                    off.Tick = end;
                }

                off.Tick = std::max(std::min(off.Tick, end), message.Tick + 1) - start;
                slice.push_back(off);
            }
        }

        // Notes, their ends and the rest in time order, ends first at a tick, as a render gives them.
        std::stable_sort(slice.begin(), slice.end(), [](RenderedMessage const& a, RenderedMessage const& b)
        {
            return a.Tick != b.Tick ? a.Tick < b.Tick : a.Kind < b.Kind;
        });

        return slice;
    }

    _Use_decl_annotations_
    void ReplayRepeatSlice(std::vector<RenderedMessage> const& slice, int64_t length, int64_t anchor, int64_t from, int64_t to, std::vector<RenderedMessage>& out)
    {
        if (length <= 0 || to <= from || slice.empty())
        {
            return;
        }

        auto const first = std::max<int64_t>(0, (from - anchor) / length);
        auto const firstOut = out.size();

        for (auto pass = first; anchor + pass * length < to; ++pass)
        {
            auto const passStart = anchor + pass * length;

            // A start and its end come out together, as a render gives them, so the engine pairs them.
            std::unordered_map<uint32_t, std::deque<size_t>> ends{};

            for (size_t i = 0; i < slice.size(); ++i)
            {
                if (slice[i].Kind == RenderedKind::NoteOff)
                {
                    ends[NoteKey(slice[i])].push_back(i);
                }
            }

            for (auto const& message : slice)
            {
                auto const at = passStart + message.Tick;

                if (message.Kind == RenderedKind::NoteOff)
                {
                    continue;
                }

                auto end = ends.end();

                if (message.Kind == RenderedKind::NoteOn)
                {
                    end = ends.find(NoteKey(message));
                }

                // An end is used up by its start whether that start plays here or not.
                std::optional<size_t> endIndex{};

                if (end != ends.end() && !end->second.empty())
                {
                    endIndex = end->second.front();
                    end->second.pop_front();
                }

                if (at < from || at >= to)
                {
                    continue;
                }

                auto copy = message;
                copy.Tick = at;
                out.push_back(copy);

                if (endIndex.has_value())
                {
                    auto off = slice[*endIndex];
                    off.Tick = passStart + std::min(off.Tick, length);
                    out.push_back(off);
                }
            }
        }

        std::stable_sort(out.begin() + static_cast<std::ptrdiff_t>(firstOut), out.end(), [](RenderedMessage const& a, RenderedMessage const& b)
        {
            return a.Tick != b.Tick ? a.Tick < b.Tick : a.Kind < b.Kind;
        });
    }

    _Use_decl_annotations_
    std::pair<int64_t, int64_t> HalfTimeSource(int64_t anchor, int64_t from, int64_t to) noexcept
    {
        // A source tick t plays at anchor + 2 (t - anchor), so the range takes each t whose tick
        // lands in [from, to): rounded up at both ends.
        auto const up = [anchor](int64_t tick) noexcept
        {
            auto const into = tick - anchor;
            return anchor + (into >= 0 ? (into + 1) / 2 : -((-into) / 2));
        };

        return { up(from), up(to) };
    }

    _Use_decl_annotations_
    int64_t HalfTimeTick(int64_t anchor, int64_t sourceTick) noexcept
    {
        return anchor + (sourceTick - anchor) * 2;
    }
}
