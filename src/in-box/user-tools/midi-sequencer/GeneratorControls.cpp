// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "GeneratorControls.h"

#include "HarmonyFollow.h"
#include "SequenceArpeggiator.h"
#include "SequencePattern.h"

#include <algorithm>
#include <iterator>

namespace midisequencer
{
    namespace
    {
        bool HasBusy(_In_ GeneratorType type) noexcept
        {
            return type == GeneratorType::ChanceMelody || type == GeneratorType::Evolve || type == GeneratorType::Infinity;
        }

        bool IsLife(_In_ GeneratorType type) noexcept
        {
            return type == GeneratorType::Life || type == GeneratorType::LifeDrums;
        }

        // The highest octave a range can start in, keeping its note name and width, and still fit.
        int32_t HighestRangeOctave(_In_ GeneratorSettings const& generator) noexcept
        {
            auto const low = std::min(generator.LowNote, generator.HighNote);
            auto const width = static_cast<int32_t>(std::max(generator.LowNote, generator.HighNote)) - low;
            return std::max(0, (127 - width - low % 12) / 12);
        }
    }

    _Use_decl_annotations_
    std::vector<int64_t> GeneratorStepChoices(bool arpeggiator)
    {
        std::vector<int64_t> choices{};

        if (arpeggiator)
        {
            choices.assign(std::begin(ArpeggiatorChipRates), std::end(ArpeggiatorChipRates));
        }

        choices.insert(choices.end(), std::begin(PatternStepSizes), std::end(PatternStepSizes));
        return choices;
    }

    _Use_decl_annotations_
    std::optional<LiveControlRange> GeneratorControlRange(GeneratorSettings const& generator, std::wstring_view target)
    {
        auto const type = generator.Type;

        if (target == GeneratorControlBusy && HasBusy(type))
        {
            return LiveControlRange{ 0, 100 };
        }

        if (target == GeneratorControlDensity && IsLife(type))
        {
            return LiveControlRange{ 1, 90 };
        }

        if (target == GeneratorControlLifeRule && IsLife(type))
        {
            return LiveControlRange{ 0, static_cast<int32_t>(LifeRule::Seeds) };
        }

        if (target == GeneratorControlMutations && type == GeneratorType::Evolve)
        {
            return LiveControlRange{ 1, 4 };
        }

        if (target == GeneratorControlRate)
        {
            return LiveControlRange{ 0, static_cast<int32_t>(GeneratorStepChoices(type == GeneratorType::Arpeggiator).size()) - 1 };
        }

        if (target == GeneratorControlBlockRhythm && type == GeneratorType::BlockChords)
        {
            return LiveControlRange{ 0, static_cast<int32_t>(BlockRhythm::Pattern) };
        }

        if (target == GeneratorControlStrumShape && type == GeneratorType::Strum)
        {
            return LiveControlRange{ 0, static_cast<int32_t>(StrumShape::Rake) };
        }

        if (target == GeneratorControlKey && GeneratorUsesKey(type))
        {
            return LiveControlRange{ 0, 11 };
        }

        if (target == GeneratorControlOctave && GeneratorUsesKey(type))
        {
            return LiveControlRange{ 0, HighestRangeOctave(generator) };
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    bool SetGeneratorControl(GeneratorSettings& generator, std::wstring_view target, int32_t value)
    {
        auto const range = GeneratorControlRange(generator, target);

        if (!range.has_value())
        {
            return false;
        }

        value = std::clamp(value, range->Minimum, range->Maximum);

        auto const set = [](auto& field, auto const now)
        {
            if (field == now)
            {
                return false;
            }

            field = now;
            return true;
        };

        if (target == GeneratorControlBusy)
        {
            return set(generator.Busy, static_cast<uint8_t>(value));
        }

        if (target == GeneratorControlDensity)
        {
            return set(generator.Density, static_cast<uint8_t>(value));
        }

        if (target == GeneratorControlLifeRule)
        {
            return set(generator.Rule, static_cast<LifeRule>(value));
        }

        if (target == GeneratorControlMutations)
        {
            return set(generator.Mutations, static_cast<uint8_t>(value));
        }

        if (target == GeneratorControlRate)
        {
            // From the slowest: the top of the travel is the shortest step.
            auto const choices = GeneratorStepChoices(generator.Type == GeneratorType::Arpeggiator);
            return set(generator.StepTicks, choices[choices.size() - 1 - static_cast<size_t>(value)]);
        }

        if (target == GeneratorControlBlockRhythm)
        {
            return set(generator.BlockHits, static_cast<BlockRhythm>(value));
        }

        if (target == GeneratorControlStrumShape)
        {
            return set(generator.StrumCurve, static_cast<StrumShape>(value));
        }

        if (target == GeneratorControlKey)
        {
            auto const songKey = set(generator.SongKey, false);
            return set(generator.ScaleRoot, static_cast<uint8_t>(value)) || songKey;
        }

        if (target == GeneratorControlOctave)
        {
            auto const low = std::min(generator.LowNote, generator.HighNote);
            auto const width = static_cast<int32_t>(std::max(generator.LowNote, generator.HighNote)) - low;
            auto const newLow = static_cast<uint8_t>(std::clamp(value * 12 + low % 12, 0, 127 - width));

            if (newLow == generator.LowNote && newLow + width == generator.HighNote)
            {
                return false;
            }

            generator.LowNote = newLow;
            generator.HighNote = static_cast<uint8_t>(newLow + width);
            return true;
        }

        return false;
    }

    // ---------------------------------------------------------------- Freeze

    _Use_decl_annotations_
    bool FrozenPasses::Freeze(std::wstring const& clipId, bool frozen)
    {
        if (!frozen)
        {
            m_frozen.erase(clipId);
            return true;
        }

        if (m_frozen.contains(clipId))
        {
            return true;
        }

        if (m_frozen.size() >= MaximumFrozen)
        {
            return false;
        }

        m_frozen.emplace(clipId, std::nullopt);
        return true;
    }

    _Use_decl_annotations_
    bool FrozenPasses::IsFrozen(std::wstring const& clipId) const noexcept
    {
        return m_frozen.contains(clipId);
    }

    _Use_decl_annotations_
    std::optional<uint64_t> FrozenPasses::PinnedPass(std::wstring const& clipId) const noexcept
    {
        auto const found = m_frozen.find(clipId);
        return found == m_frozen.end() ? std::nullopt : found->second;
    }

    _Use_decl_annotations_
    uint64_t FrozenPasses::PassToPlay(std::wstring const& clipId, uint64_t pass)
    {
        auto const found = m_frozen.find(clipId);

        if (found == m_frozen.end())
        {
            return pass;
        }

        if (!found->second.has_value())
        {
            found->second = pass;
        }

        if (m_pins != nullptr)
        {
            m_pins->Add(HeardClipHash(clipId), *found->second);
        }

        return *found->second;
    }

    std::vector<std::wstring> FrozenPasses::FrozenClips() const
    {
        std::vector<std::wstring> clips{};
        clips.reserve(m_frozen.size());

        for (auto const& [id, pass] : m_frozen)
        {
            clips.push_back(id);
        }

        std::sort(clips.begin(), clips.end());
        return clips;
    }
}
