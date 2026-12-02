// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequenceHumanize.h"
#include "GeneratorKinds.h"

#include <algorithm>
#include <cmath>

namespace midisequencer
{
    namespace
    {
        // The quietest a note can be and still be a note: 1 in MIDI 1.0's 7 bits.
        constexpr double QuietestVelocity = 512.0;

        // A note this close to a beat, in parts of the beat, is on it, as the Humanize tool counts.
        constexpr int64_t OnBeatParts = 12;

        // What each roll of the dice is for, apart from the generators' own.
        constexpr uint64_t TimingPurpose = 0x48554D00;
        constexpr uint64_t VelocityPurpose = 0x48554D02;

        double Unit(_In_ uint64_t roll) noexcept
        {
            return static_cast<double>(roll >> 11) * (1.0 / 9007199254740992.0);
        }

        // From -1 to 1, most often near 0, the way a player's small errors are: two rolls added.
        double Wobble(_In_ uint32_t seed, _In_ uint64_t pass, _In_ uint64_t key, _In_ uint64_t purpose) noexcept
        {
            return Unit(GeneratorRoll(seed, pass, key, purpose)) + Unit(GeneratorRoll(seed, pass, key, purpose + 1)) - 1.0;
        }
    }

    _Use_decl_annotations_
    double HumanizeMs(double wobble, double timingMs, bool onBeat) noexcept
    {
        return wobble * std::max(0.0, timingMs) * (onBeat ? OnBeatTightness : 1.0);
    }

    _Use_decl_annotations_
    uint16_t HumanizeVelocity(uint16_t velocity, double wobble, double percent) noexcept
    {
        auto const change = wobble * std::max(0.0, percent) / 100.0;
        return static_cast<uint16_t>(std::clamp<double>(std::round(static_cast<double>(velocity) * (1.0 + change)), QuietestVelocity, 65535.0));
    }

    _Use_decl_annotations_
    Humanizer::Humanizer(HumanizeAmount const& amount, uint32_t seed, uint64_t rollPass, int64_t passStart, int64_t passEnd, HumanizeContext const* context) :
        m_amount{ amount },
        m_seed{ seed },
        m_pass{ rollPass },
        m_passStart{ passStart },
        m_passEnd{ passEnd }
    {
        m_amount.TimingMs = std::min(m_amount.TimingMs, MaximumHumanizeMs);
        m_amount.VelocityPercent = std::min(m_amount.VelocityPercent, MaximumHumanizeVelocity);

        if (context != nullptr)
        {
            m_context = *context;
        }

        if (Moves() && m_context.Song != nullptr && !m_context.Song->Tempo.empty())
        {
            m_tempo.emplace(m_context.Song->Tempo);
        }
    }

    _Use_decl_annotations_
    int64_t Humanizer::ToSong(int64_t tick) const noexcept
    {
        if (m_context.SongTick == nullptr || !*m_context.SongTick)
        {
            return tick;
        }

        try
        {
            return (*m_context.SongTick)(tick);
        }
        catch (...)
        {
            return tick;
        }
    }

    _Use_decl_annotations_
    int64_t Humanizer::TicksForMs(int64_t tick, double ms) const noexcept
    {
        if (!m_tempo.has_value())
        {
            // 120 BPM.
            return static_cast<int64_t>(std::llround(ms / 1000.0 * 2.0 * static_cast<double>(TicksPerQuarterNote)));
        }

        auto const song = ToSong(tick);
        return m_tempo->TickAtSeconds(std::max(0.0, m_tempo->SecondsAtTick(song) + ms / 1000.0)) - song;
    }

    _Use_decl_annotations_
    bool Humanizer::OnBeat(int64_t tick) const noexcept
    {
        static std::vector<MeterChange> const common{ MeterChange{} };

        auto const& meter = m_context.Song != nullptr && !m_context.Song->Meter.empty() ? m_context.Song->Meter : common;
        auto const song = std::max<int64_t>(0, ToSong(tick));
        auto const& at = MeterAtTick(meter, song);
        auto const beat = std::max<int64_t>(1, TicksPerBeat(at));
        auto const into = ((song - at.Tick) % beat + beat) % beat;
        return std::min(into, beat - into) <= beat / OnBeatParts;
    }

    _Use_decl_annotations_
    int64_t Humanizer::Offset(int64_t tick, uint64_t key) const noexcept
    {
        if (!Moves())
        {
            return 0;
        }

        auto const onBeat = m_amount.TighterOnBeat && OnBeat(tick);
        auto const ms = HumanizeMs(Wobble(m_seed, m_pass, key, TimingPurpose), m_amount.TimingMs, onBeat);
        return std::clamp<int64_t>(TicksForMs(tick, ms), -MaximumHumanizeTicks, MaximumHumanizeTicks);
    }

    _Use_decl_annotations_
    int64_t Humanizer::Place(int64_t tick, uint64_t key) const noexcept
    {
        if (!Moves())
        {
            return tick;
        }

        // A pass's notes stay in the pass, so each pass plays its own notes and nothing goes out
        // before the clip starts.
        return std::clamp(tick + Offset(tick, key), m_passStart, std::max(m_passStart, m_passEnd - 1));
    }

    _Use_decl_annotations_
    uint16_t Humanizer::Velocity(uint16_t velocity, uint64_t key) const noexcept
    {
        if (m_amount.VelocityPercent == 0)
        {
            return velocity;
        }

        return HumanizeVelocity(velocity, Wobble(m_seed, m_pass, key, VelocityPurpose), m_amount.VelocityPercent);
    }

    _Use_decl_annotations_
    Note Humanizer::Apply(Note const& note, uint64_t key) const
    {
        auto played = m_context.Prepare != nullptr && *m_context.Prepare ? (*m_context.Prepare)(note) : note;
        played.Tick = Place(note.Tick, key);
        played.Velocity = Velocity(played.Velocity, key);
        return played;
    }
}
