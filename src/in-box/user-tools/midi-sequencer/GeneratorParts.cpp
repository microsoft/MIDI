// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "GeneratorParts.h"

#include <algorithm>
#include <optional>

#include "SequenceBlockChords.h"

namespace midisequencer
{
    _Use_decl_annotations_
    bool GeneratorOffersSource(GeneratorType type, ArpeggiatorSource source) noexcept
    {
        switch (type)
        {
        case GeneratorType::Arpeggiator:
        case GeneratorType::Strum:
            return true;

        case GeneratorType::BlockChords:
            return source != ArpeggiatorSource::Held;

        default:
            return false;
        }
    }

    _Use_decl_annotations_
    ChordsAhead ChordsBetween(HarmonyTrack const* harmony, int64_t fromTick, int64_t toTick, size_t most)
    {
        ChordsAhead ahead{};

        if (harmony == nullptr)
        {
            return ahead;
        }

        for (auto const& chord : harmony->Chords)
        {
            // A chord already sounding at the start counts: it's what plays first.
            if (chord.Tick >= toTick || chord.Tick + std::max<int64_t>(1, chord.Length) <= fromTick)
            {
                continue;
            }

            if (ahead.Shown.size() < most)
            {
                ahead.Shown.push_back(chord);
            }
            else
            {
                ++ahead.More;
            }
        }

        return ahead;
    }

    _Use_decl_annotations_
    std::vector<uint8_t> ChordNotesFrom(std::vector<Note> const& notes, int64_t fromTick, int64_t window)
    {
        std::vector<uint8_t> chord{};

        if (notes.empty())
        {
            return chord;
        }

        std::optional<int64_t> start{};
        auto earliest = notes.front().Tick;

        for (auto const& note : notes)
        {
            earliest = std::min(earliest, note.Tick);

            if (note.Tick >= fromTick && (!start.has_value() || note.Tick < *start))
            {
                start = note.Tick;
            }
        }

        auto const from = start.value_or(earliest);
        auto const until = from + std::max<int64_t>(1, window);

        for (auto const& note : notes)
        {
            if (note.Tick >= from && note.Tick < until && note.Number <= 127)
            {
                chord.push_back(note.Number);
            }
        }

        std::sort(chord.begin(), chord.end());
        chord.erase(std::unique(chord.begin(), chord.end()), chord.end());
        return chord;
    }

    _Use_decl_annotations_
    int8_t ClampTranspose(int32_t semitones) noexcept
    {
        return static_cast<int8_t>(std::clamp<int32_t>(semitones, MinimumTranspose, MaximumTranspose));
    }
}
