// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencePatternSlide.h"
#include "NoteExpression.h"
#include "SequenceHumanize.h"

#include <algorithm>
#include <cmath>

namespace midisequencer
{
    _Use_decl_annotations_
    void NormalizePatternSlide(PatternSettings& pattern) noexcept
    {
        if (pattern.SlideStyle > PatternSlide::PerNoteBend)
        {
            pattern.SlideStyle = PatternSlide::Overlap;
        }

        pattern.SlideMs = std::clamp(pattern.SlideMs, MinimumSlideMs, MaximumSlideMs);
        pattern.SlideBendRange = std::clamp(pattern.SlideBendRange, MinimumSlideBendRange, MaximumSlideBendRange);
    }

    _Use_decl_annotations_
    bool SamePatternSlide(PatternSettings const& a, PatternSettings const& b) noexcept
    {
        return a.SlideStyle == b.SlideStyle && a.SlideMs == b.SlideMs && a.SlideBendRange == b.SlideBendRange;
    }

    _Use_decl_annotations_
    void KeepPatternSlide(PatternSettings const& from, PatternSettings& to) noexcept
    {
        to.SlideStyle = from.SlideStyle;
        to.SlideMs = from.SlideMs;
        to.SlideBendRange = from.SlideBendRange;
    }

    _Use_decl_annotations_
    int64_t SlidingNoteLength(PatternSettings const& pattern, int64_t stepTicks) noexcept
    {
        stepTicks = std::max<int64_t>(1, stepTicks);
        return pattern.SlideStyle == PatternSlide::PerNoteBend ? stepTicks : stepTicks + stepTicks / 4;
    }

    _Use_decl_annotations_
    uint8_t PortamentoTimeValue(uint16_t slideMs) noexcept
    {
        auto const ms = std::min<uint32_t>(slideMs, MaximumSlideMs);
        return static_cast<uint8_t>((ms * 127u + MaximumSlideMs / 2) / MaximumSlideMs);
    }

    _Use_decl_annotations_
    ClipEvent ControlChange(int64_t tick, uint8_t channel, uint8_t controller, uint8_t value) noexcept
    {
        ClipEvent event{};
        event.Tick = std::max<int64_t>(0, tick);
        event.Words[0] = 0x40B00000u | (static_cast<uint32_t>(channel & 0x0F) << 16) | (static_cast<uint32_t>(controller & 0x7F) << 8);
        event.Words[1] = ScaleUp(static_cast<uint32_t>(value & 0x7F), 7, 32);
        event.WordCount = 2;
        return event;
    }

    _Use_decl_annotations_
    SlideClock::SlideClock(HumanizeContext const* context)
    {
        if (context == nullptr)
        {
            return;
        }

        m_songTick = context->SongTick;

        if (context->Song != nullptr && !context->Song->Tempo.empty())
        {
            m_tempo.emplace(context->Song->Tempo);
        }
    }

    _Use_decl_annotations_
    int64_t SlideClock::ToSong(int64_t tick) const noexcept
    {
        if (m_songTick == nullptr || !*m_songTick)
        {
            return tick;
        }

        try
        {
            return (*m_songTick)(tick);
        }
        catch (...)
        {
            return tick;
        }
    }

    _Use_decl_annotations_
    int64_t SlideClock::After(int64_t tick, double ms) const noexcept
    {
        if (!m_tempo.has_value())
        {
            // 120 BPM.
            return tick + static_cast<int64_t>(std::llround(ms / 1000.0 * 2.0 * static_cast<double>(TicksPerQuarterNote)));
        }

        auto const song = ToSong(tick);
        return tick + m_tempo->TickAtSeconds(std::max(0.0, m_tempo->SecondsAtTick(song) + ms / 1000.0)) - song;
    }

    _Use_decl_annotations_
    void AddSlideEvents(
        PatternSettings const& pattern,
        Note const& note,
        std::optional<uint8_t> slidFrom,
        int64_t slideEnd,
        int64_t lastTick,
        std::vector<ClipEvent>& events)
    {
        if (pattern.Mode != PatternMode::Melodic)
        {
            return;
        }

        if (pattern.SlideStyle == PatternSlide::Portamento)
        {
            // Time first, then on or off, both before the note on.
            if (slidFrom.has_value())
            {
                events.push_back(ControlChange(note.Tick, note.Channel, PortamentoTimeController, PortamentoTimeValue(pattern.SlideMs)));
            }

            events.push_back(ControlChange(note.Tick, note.Channel, PortamentoController, slidFrom.has_value() ? uint8_t{ 127 } : uint8_t{ 0 }));
            return;
        }

        if (pattern.SlideStyle != PatternSlide::PerNoteBend || !slidFrom.has_value())
        {
            return;
        }

        // The same shape as Glide: a bend to the note before's pitch, then back to the middle
        // in steps about 8 ms apart, eased. A step the range can't reach isn't slid.
        auto const range = static_cast<double>(std::clamp(pattern.SlideBendRange, MinimumSlideBendRange, MaximumSlideBendRange));
        auto const interval = static_cast<double>(*slidFrom) - static_cast<double>(note.Number);

        if (interval == 0.0 || std::abs(interval) > range)
        {
            return;
        }

        auto const ms = static_cast<double>(std::clamp(pattern.SlideMs, MinimumSlideMs, MaximumSlideMs));
        auto const steps = std::clamp<int64_t>(std::llround(ms / 8.0), 4, 64);
        auto end = std::min({ slideEnd, note.Tick + std::max<int64_t>(1, note.Length) - 1, lastTick });
        end = std::max(end, note.Tick);

        // At the note's own tick, ahead of its note on, so it starts at the note before's pitch.
        events.push_back(PerNotePitchBend(note.Tick, note.Channel, note.Number, BendValue(interval, range)));

        for (int64_t k = 1; k <= steps; ++k)
        {
            auto const x = static_cast<double>(k) / static_cast<double>(steps);
            auto const eased = x * x * (3.0 - 2.0 * x);
            auto const tick = note.Tick + (end - note.Tick) * k / steps;
            auto const value = k == steps ? PitchBendCenter : BendValue(interval * (1.0 - eased), range);
            events.push_back(PerNotePitchBend(tick, note.Channel, note.Number, value));
        }
    }
}
