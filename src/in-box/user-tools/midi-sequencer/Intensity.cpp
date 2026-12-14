// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "Intensity.h"

#include <algorithm>

namespace midisequencer
{
    namespace
    {
        // value * percent / 100, rounded, kept from low to high.
        int64_t Scaled(_In_ int64_t value, _In_ int32_t percent, _In_ int64_t low, _In_ int64_t high) noexcept
        {
            auto const scaled = (value * std::max(percent, 0) + 50) / 100;
            return std::clamp(scaled, low, high);
        }

        bool SetScaled(_Inout_ uint8_t& value, _In_ int32_t percent, _In_ int64_t low, _In_ int64_t high) noexcept
        {
            auto const scaled = static_cast<uint8_t>(Scaled(value, percent, low, high));

            if (scaled == value)
            {
                return false;
            }

            value = scaled;
            return true;
        }
    }

    _Use_decl_annotations_
    std::optional<LiveControlRange> SequenceControlRange(std::wstring_view target) noexcept
    {
        if (target == SequenceControlIntensity)
        {
            return LiveControlRange{ MinimumIntensity, MaximumIntensity };
        }

        if (target == SequenceControlVariation)
        {
            return LiveControlRange{ MinimumVariation, MaximumVariation };
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    bool ScaleNoteVelocity(uint32_t* words, uint8_t wordCount, int32_t percent) noexcept
    {
        if (words == nullptr || wordCount == 0 || percent == 100 || ((words[0] >> 20) & 0x0F) != 0x9)
        {
            return false;
        }

        auto const type = words[0] >> 28;

        if (type == 0x2)
        {
            auto const velocity = static_cast<int64_t>(words[0] & 0x7F);

            if (velocity == 0)
            {
                return false;
            }

            auto const scaled = static_cast<uint32_t>(Scaled(velocity, percent, 1, 127));
            words[0] = (words[0] & ~0x7Fu) | scaled;
            return scaled != velocity;
        }

        if (type == 0x4 && wordCount >= 2)
        {
            auto const velocity = static_cast<int64_t>(words[1] >> 16);

            if (velocity == 0)
            {
                return false;
            }

            auto const scaled = static_cast<uint32_t>(Scaled(velocity, percent, 1, 0xFFFF));
            words[1] = (words[1] & 0xFFFFu) | (scaled << 16);
            return scaled != velocity;
        }

        return false;
    }

    _Use_decl_annotations_
    bool GeneratorVaries(GeneratorSettings const& generator) noexcept
    {
        switch (generator.Type)
        {
        case GeneratorType::Euclidean:
        case GeneratorType::ChanceMelody:
        case GeneratorType::Evolve:
        case GeneratorType::Infinity:
        case GeneratorType::Life:
        case GeneratorType::LifeDrums:
            return true;

        default:
            return false;
        }
    }

    _Use_decl_annotations_
    bool VaryGenerator(GeneratorSettings& generator, int32_t percent) noexcept
    {
        if (percent == 100)
        {
            return false;
        }

        auto changed{ false };

        switch (generator.Type)
        {
        case GeneratorType::Euclidean:
            for (auto& ring : generator.Rings)
            {
                changed = SetScaled(ring.Chance, percent, 0, 100) || changed;
            }
            break;

        case GeneratorType::ChanceMelody:
        case GeneratorType::Evolve:
        case GeneratorType::Infinity:
            changed = SetScaled(generator.Busy, percent, 0, 100);
            break;

        case GeneratorType::Life:
        case GeneratorType::LifeDrums:
            changed = SetScaled(generator.Density, percent, 1, 90);
            break;

        default:
            break;
        }

        return changed;
    }

    _Use_decl_annotations_
    void ApplyVariation(Sequence& sequence) noexcept
    {
        auto const percent = std::clamp<int32_t>(sequence.Variation, MinimumVariation, MaximumVariation);

        if (percent == DefaultVariation)
        {
            return;
        }

        for (auto& clip : sequence.Clips)
        {
            if (clip.Kind == ClipKind::Generator && clip.Generator.has_value() && clip.Generator->FollowsVariation)
            {
                VaryGenerator(*clip.Generator, percent);
            }
        }
    }
}
