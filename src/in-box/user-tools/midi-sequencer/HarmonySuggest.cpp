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
#include <cmath>
#include <cwctype>

namespace midisequencer
{
    namespace
    {
        namespace json = winrt::Windows::Data::Json;

        midiapp::ChordSymbol ShiftSymbol(_In_ midiapp::ChordSymbol chord, _In_ int semitones) noexcept
        {
            auto const shift = [semitones](uint8_t pitch) { return static_cast<uint8_t>((pitch + 12 + semitones) % 12); };
            chord.Root = shift(chord.Root);
            if (chord.Bass) { chord.Bass = shift(*chord.Bass); }
            return chord;
        }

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
    midiapp::ChordSymbol ProgressionDegree(ChordEvent const& chord, KeyChange const& key) noexcept
    {
        return ShiftSymbol(ChordSymbolOf(chord), -key.Root);
    }

    _Use_decl_annotations_
    std::vector<midiapp::ChordSuggestion> ProgressionChords(SavedProgression const& saved, KeyChange const& key)
    {
        auto const musicKey = MusicKeyOf(key);
        std::vector<midiapp::ChordSuggestion> steps;
        for (auto const& degree : saved.Degrees)
        {
            auto const chord = ShiftSymbol(degree, key.Root);
            steps.push_back({ chord, !midiapp::ChordIsInKey(chord, musicKey), midiapp::FunctionOf(chord, musicKey) });
        }
        return steps;
    }

    _Use_decl_annotations_
    bool ValidProgressionName(std::wstring_view name) noexcept
    {
        return !name.empty() && name.size() <= MaximumProgressionName &&
            !std::iswspace(name.front()) && !std::iswspace(name.back()) &&
            std::none_of(name.begin(), name.end(), [](wchar_t c) { return std::iswcntrl(c); });
    }

    _Use_decl_annotations_
    bool HasProgressionName(std::span<SavedProgression const> saved, std::wstring const& name) noexcept
    {
        return std::any_of(saved.begin(), saved.end(), [&](auto const& item)
        {
            return ::CompareStringOrdinal(item.Name.c_str(), -1, name.c_str(), -1, TRUE) == CSTR_EQUAL;
        });
    }

    _Use_decl_annotations_
    std::wstring SavedProgressionsText(std::span<SavedProgression const> saved)
    {
        json::JsonArray list{};
        for (auto const& item : saved)
        {
            json::JsonObject entry{};
            entry.SetNamedValue(L"name", json::JsonValue::CreateStringValue(item.Name));
            json::JsonArray steps{};
            for (auto const& degree : item.Degrees)
            {
                json::JsonArray step{};
                step.Append(json::JsonValue::CreateNumberValue(degree.Root));
                step.Append(json::JsonValue::CreateNumberValue(static_cast<uint8_t>(degree.Type)));
                if (degree.Bass) { step.Append(json::JsonValue::CreateNumberValue(*degree.Bass)); }
                steps.Append(step);
            }
            entry.SetNamedValue(L"steps", steps);
            list.Append(entry);
        }
        return std::wstring{ list.Stringify() };
    }

    _Use_decl_annotations_
    std::optional<std::vector<SavedProgression>> ReadSavedProgressions(std::wstring const& text)
    {
        std::vector<SavedProgression> result;
        if (text.empty()) { return result; }
        json::JsonArray list{ nullptr };
        // Reject the whole list rather than losing an unreadable entry on the next save.
        if (text.size() > 65536 || !json::JsonArray::TryParse(text, list) || list.Size() > MaximumSavedProgressions) { return std::nullopt; }
        for (auto const& value : list)
        {
            if (value.ValueType() != json::JsonValueType::Object) { return std::nullopt; }
            auto const entry = value.GetObject();
            if (!entry.HasKey(L"name") || entry.Lookup(L"name").ValueType() != json::JsonValueType::String ||
                !entry.HasKey(L"steps") || entry.Lookup(L"steps").ValueType() != json::JsonValueType::Array) { return std::nullopt; }
            SavedProgression item{ std::wstring{ entry.GetNamedString(L"name") }, {} };
            auto const steps = entry.GetNamedArray(L"steps");
            if (!ValidProgressionName(item.Name) || HasProgressionName(result, item.Name) ||
                !steps.Size() || steps.Size() > MaximumProgressionSteps) { return std::nullopt; }
            for (auto const& step : steps)
            {
                if (step.ValueType() != json::JsonValueType::Array) { return std::nullopt; }
                auto const fields = step.GetArray();
                if (fields.Size() != 2 && fields.Size() != 3) { return std::nullopt; }
                uint8_t numbers[3]{};
                for (uint32_t i = 0; i < fields.Size(); ++i)
                {
                    if (fields.GetAt(i).ValueType() != json::JsonValueType::Number) { return std::nullopt; }
                    auto const number = fields.GetNumberAt(i);
                    if (number < 0 || number >= (i == 1 ? midiapp::ChordTypeCount : 12) || std::floor(number) != number) { return std::nullopt; }
                    numbers[i] = static_cast<uint8_t>(number);
                }
                midiapp::ChordSymbol degree{ numbers[0], static_cast<ChordType>(numbers[1]) };
                if (fields.Size() == 3) { degree.Bass = numbers[2]; }
                item.Degrees.push_back(degree);
            }
            result.push_back(std::move(item));
        }
        return result;
    }

    _Use_decl_annotations_
    std::vector<ChordEvent> LayOutProgression(
        ProgressionId id,
        KeyChange const& key,
        std::vector<MeterChange> const& meter,
        int64_t fromTick,
        ProgressionRate rate)
    {
        return LayOutProgression(midiapp::ProgressionChords(id, MusicKeyOf(key)), meter, fromTick, rate);
    }

    _Use_decl_annotations_
    std::vector<ChordEvent> LayOutProgression(
        std::span<midiapp::ChordSuggestion const> steps,
        std::vector<MeterChange> const& meter,
        int64_t fromTick,
        ProgressionRate rate)
    {
        std::vector<ChordEvent> result{};
        auto tick = std::max<int64_t>(0, fromTick);

        for (auto const& suggestion : steps)
        {
            auto const barStart = BarStart(meter, tick);
            auto const step = StepTicks(rate, BarLength(meter, tick));

            // The next step boundary after tick, counted from the start of its bar.
            auto const end = barStart + ((tick - barStart) / step + 1) * step;

            ChordEvent chord{};
            chord.Tick = tick;
            chord.Length = std::max<int64_t>(1, end - tick);
            chord.Root = suggestion.Chord.Root;
            chord.Type = suggestion.Chord.Type;
            chord.Bass = suggestion.Chord.Bass;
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
