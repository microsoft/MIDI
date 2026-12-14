// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Live transpose by scale steps (design section 70): the distance from the no-transpose key is
// counted in steps of the song's scale where a note plays, and each moved note goes that many
// steps up or down that scale, so it stays in the key. No XAML here, so the tests compile it
// unchanged.

#include <sal.h>

#include <cstdint>

#include "SequenceModel.h"

namespace midisequencer
{
    // How live transpose counts the distance from the no-transpose key. Kept in the PC's settings
    // with the transpose source, so only add.
    enum class TransposeMode : uint8_t
    {
        Semitones = 0,
        ScaleSteps = 1,
    };

    // The scale live transpose counts steps in at a song tick: the Key and chords row's key there,
    // or C major when the row has none.
    KeyChange TransposeScaleAt(_In_ Sequence const& sequence, _In_ int64_t songTick) noexcept;

    // How many steps of a scale a key is from the no-transpose key, when amount is its distance
    // in semitones. A key that isn't in the scale counts as the scale step below it, and so does a
    // no-transpose key that isn't.
    int32_t TransposeStepsForAmount(_In_ KeyChange const& scale, _In_ uint8_t noTransposeKey, _In_ int32_t amount) noexcept;

    // A note moved a number of steps up or down a scale. A note that isn't in the scale moves with
    // the step below it and keeps its distance above that step. One that would land below 0 or
    // above 127 is moved back by octaves until it fits.
    uint8_t MoveNoteByScaleSteps(_In_ uint8_t note, _In_ KeyChange const& scale, _In_ int32_t steps) noexcept;

    // A chord moved by degree: each of its notes, and its bass, moved a number of steps up or down
    // a scale, then named again, so C in C major moved up one step is Dm. A chord whose moved notes
    // make no chord type the row knows keeps its type on the moved root.
    ChordEvent ChordMovedByScaleSteps(_In_ ChordEvent chord, _In_ KeyChange const& scale, _In_ int32_t steps) noexcept;
}
