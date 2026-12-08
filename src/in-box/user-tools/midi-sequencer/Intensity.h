// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Intensity and Variation (design section 75, idea 7 of section 66.3): two controls for the whole
// sequence, so an arrangement can build and drop with one hand. Intensity scales the velocity of
// the notes tracks that follow it play, as they're sent. Variation scales how busy generators that
// follow it are: the chance melody's, Evolve's and the infinity series' How busy, Life's density
// and the Euclidean rings' chance. Both can be learned for a controller (LiveControls.h), by the
// target ids here.
//
// Free of pch.h and XAML, so the unit tests use it unchanged.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <string_view>

#include "LiveControls.h"
#include "SequenceModel.h"

namespace midisequencer
{
    inline constexpr int32_t MinimumIntensity = 0;
    inline constexpr int32_t MaximumIntensity = 150;
    inline constexpr int32_t DefaultIntensity = 100;

    inline constexpr int32_t MinimumVariation = 0;
    inline constexpr int32_t MaximumVariation = 200;
    inline constexpr int32_t DefaultVariation = 100;

    // The ids a controller is learned for. They're saved in files, so they never change.
    inline constexpr wchar_t SequenceControlIntensity[] = L"intensity";
    inline constexpr wchar_t SequenceControlVariation[] = L"variation";

    // The range of a sequence control, or nothing for a target that isn't one.
    std::optional<LiveControlRange> SequenceControlRange(_In_ std::wstring_view target) noexcept;

    // Scales a note on's velocity by percent: a MIDI 1.0 one's 7 bits and a MIDI 2.0 one's 16. It
    // never makes a velocity 0, which would be a note off in MIDI 1.0, and stops at the most there
    // is. Anything else, and a note on that already has velocity 0, is left as it is. True when
    // the velocity changed.
    bool ScaleNoteVelocity(_Inout_updates_(wordCount) uint32_t* words, _In_ uint8_t wordCount, _In_ int32_t percent) noexcept;

    // Whether a generator has a setting Variation scales.
    bool GeneratorVaries(_In_ GeneratorSettings const& generator) noexcept;

    // Scales a generator's How busy, density and rings' chance by percent, each kept in its own
    // range. False when nothing changed.
    bool VaryGenerator(_Inout_ GeneratorSettings& generator, _In_ int32_t percent) noexcept;

    // What the engine plays: each generator that follows Variation, varied by the sequence's.
    void ApplyVariation(_Inout_ Sequence& sequence) noexcept;
}
