// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "HarmonySuggest.h"
#include "Harmony.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// windows.h renames GetObject, which Windows.Data.Json uses.
#undef GetObject

#include <algorithm>

namespace midisequencer
{
    namespace
    {
        std::optional<midiapp::ChordSymbol> SymbolOf(ChordEvent const* chord)
        {
            return chord != nullptr ? std::optional<midiapp::ChordSymbol>{ ChordSymbolOf(*chord) } : std::nullopt;
        }

        std::vector<ChordSuggestion> FromShared(std::vector<midiapp::ChordSuggestion> const& list)
        {
            std::vector<ChordSuggestion> result{};
            result.reserve(list.size());

            for (auto const& suggestion : list)
            {
                result.push_back(ChordSuggestion{ suggestion.Chord.Root, suggestion.Chord.Type, suggestion.Borrowed });
            }

            return result;
        }

        int64_t StepTicks(ProgressionRate rate, int64_t bar) noexcept
        {
            switch (rate)
            {
            case ProgressionRate::TwoPerBar:
                return std::max<int64_t>(1, bar / 2);
            case ProgressionRate::OnePerTwoBars:
                return bar * 2;
            case ProgressionRate::OnePerBar:
            default:
                return bar;
            }
        }

        int64_t BarStart(std::vector<MeterChange> const& meter, int64_t tick) noexcept
        {
            return TickAtBar(meter, BarPositionAtTick(meter, tick).Bar);
        }

        int64_t BarLength(std::vector<MeterChange> const& meter, int64_t tick) noexcept
        {
            return std::max<int64_t>(1, TicksPerBar(MeterAtTick(meter, tick)));
        }

        // Counted from 0, for phrases.
        int64_t PhraseBar(std::vector<MeterChange> const& meter, int64_t tick) noexcept
        {
            return BarPositionAtTick(meter, tick).Bar - 1;
        }
    }

    _Use_decl_annotations_
    std::vector<ChordSuggestion> SuggestNextChords(ChordEvent const* previous, KeyChange const& key, int64_t phraseBar)
    {
        return FromShared(midiapp::ExpectedChords(SymbolOf(previous), MusicKeyOf(key), phraseBar));
    }

    _Use_decl_annotations_
    std::vector<ChordSuggestion> MoreChordSuggestions(ChordEvent const* previous, KeyChange const& key, int64_t phraseBar)
    {
        return FromShared(midiapp::ColorfulChords(SymbolOf(previous), MusicKeyOf(key), phraseBar));
    }

    _Use_decl_annotations_
    std::vector<ChordSuggestion> ProgressionChords(ProgressionId id, KeyChange const& key)
    {
        return FromShared(midiapp::ProgressionChords(id, MusicKeyOf(key)));
    }

    _Use_decl_annotations_
    std::vector<ChordEvent> LayOutProgression(
        ProgressionId id,
        KeyChange const& key,
        std::vector<MeterChange> const& meter,
        int64_t fromTick,
        ProgressionRate rate)
    {
        std::vector<ChordEvent> result{};
        auto tick = std::max<int64_t>(0, fromTick);

        for (auto const& suggestion : ProgressionChords(id, key))
        {
            auto const barStart = BarStart(meter, tick);
            auto const step = StepTicks(rate, BarLength(meter, tick));

            // The next step boundary after tick, counted from the start of its bar.
            auto const end = barStart + ((tick - barStart) / step + 1) * step;

            ChordEvent chord{};
            chord.Tick = tick;
            chord.Length = std::max<int64_t>(1, end - tick);
            chord.Root = suggestion.Root;
            chord.Type = suggestion.Type;
            result.push_back(chord);

            tick = end;
        }

        return result;
    }

    _Use_decl_annotations_
    std::vector<ChordEvent> SuggestChordsToFill(
        HarmonyTrack const& harmony,
        std::vector<MeterChange> const& meter,
        int64_t fromTick)
    {
        constexpr size_t MaximumFill = 512;

        auto tick = std::max<int64_t>(0, fromTick);
        std::optional<ChordEvent> previous{};

        // Starting inside a chord starts after it.
        for (auto const& chord : harmony.Chords)
        {
            if (chord.Tick <= tick && tick < chord.Tick + chord.Length)
            {
                tick = chord.Tick + chord.Length;
                previous = chord;
            }
            else if (chord.Tick + chord.Length <= tick)
            {
                previous = chord;
            }
        }

        if (KeyAt(harmony, tick) == nullptr)
        {
            return {};
        }

        // Up to the next chord, or the end of this four-bar phrase.
        int64_t limit{ INT64_MAX };

        for (auto const& chord : harmony.Chords)
        {
            if (chord.Tick >= tick)
            {
                limit = chord.Tick;
                break;
            }
        }

        if (limit == INT64_MAX)
        {
            auto const bar = PhraseBar(meter, tick);
            limit = TickAtBar(meter, (bar / 4 + 1) * 4 + 1);
        }

        std::vector<ChordEvent> result{};

        while (tick < limit && result.size() < MaximumFill)
        {
            auto const key = KeyAt(harmony, tick);
            auto const end = std::min(limit, BarStart(meter, tick) + BarLength(meter, tick));

            if (key == nullptr || end <= tick)
            {
                break;
            }

            auto const suggestions = SuggestNextChords(previous ? &*previous : nullptr, *key, PhraseBar(meter, tick));

            if (suggestions.empty())
            {
                break;
            }

            ChordEvent chord{};
            chord.Tick = tick;
            chord.Length = end - tick;
            chord.Root = suggestions.front().Root;
            chord.Type = suggestions.front().Type;
            result.push_back(chord);

            previous = chord;
            tick = end;
        }

        return result;
    }
}
