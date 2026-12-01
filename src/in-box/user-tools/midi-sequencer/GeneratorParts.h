// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The parts the chord generators' panels share (comp 11): the source card's choices and the next
// chords on the Key and chords row it shows, and the notes the Transpose card lights. No XAML
// here, so the tests compile it unchanged.

#include <sal.h>

#include <cstdint>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // Whether a generator can take its chords or notes from this source. A choice it can't is
    // shown dimmed, never hidden: Block chords can't play keys you hold yet.
    bool GeneratorOffersSource(_In_ GeneratorType type, _In_ ArpeggiatorSource source) noexcept;

    // The chords on the row from one tick to another, the first few of them, and how many more.
    struct ChordsAhead
    {
        std::vector<ChordEvent> Shown{};
        size_t More{ 0 };
    };

    ChordsAhead ChordsBetween(_In_opt_ HarmonyTrack const* harmony, _In_ int64_t fromTick, _In_ int64_t toTick, _In_ size_t most);

    // The notes of the first chord at or after a tick, from notes a generator plays: the notes
    // that start within window ticks of the first one, lowest first, each once. Before the
    // first note when nothing starts after the tick.
    std::vector<uint8_t> ChordNotesFrom(_In_ std::vector<Note> const& notes, _In_ int64_t fromTick, _In_ int64_t window);

    // A transpose, kept to what a generator allows.
    int8_t ClampTranspose(_In_ int32_t semitones) noexcept;
}
