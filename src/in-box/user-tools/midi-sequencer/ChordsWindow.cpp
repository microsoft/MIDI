// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ChordsWindow.h"
#include "NoteTools.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// windows.h renames GetObject, which Windows.Data.Json uses.
#undef GetObject

#include <algorithm>
#include <cwctype>
#include <set>

namespace midisequencer
{
    namespace
    {
        constexpr uint8_t DrumChannel = 9;

        ChordTone ToneOf(_In_ ChordType type, _In_ uint8_t interval) noexcept
        {
            switch (interval)
            {
            case 1:
            case 2:
                return ChordTone::Second;
            case 3:
            case 4:
                return ChordTone::Third;
            case 5:
                return ChordTone::Fourth;
            case 6:
            case 7:
            case 8:
                return ChordTone::Fifth;
            case 9:
                // A diminished seventh's seventh is written a step below a minor seventh.
                return type == ChordType::Diminished7 ? ChordTone::Seventh : ChordTone::Sixth;
            case 10:
            case 11:
                return ChordTone::Seventh;
            case 13:
            case 14:
            case 15:
                return ChordTone::Ninth;
            case 17:
            case 18:
                return ChordTone::Eleventh;
            default:
                return ChordTone::Thirteenth;
            }
        }

        std::optional<ParsedChord> ReadWithCapital(_In_ std::wstring text)
        {
            if (!text.empty() && text.front() >= L'a' && text.front() <= L'g')
            {
                text.front() = static_cast<wchar_t>(std::towupper(text.front()));
            }

            return ParseChordName(text);
        }

        std::wstring_view Trimmed(_In_ std::wstring_view text) noexcept
        {
            auto const first = text.find_first_not_of(L" \t\r\n");

            if (first == std::wstring_view::npos)
            {
                return {};
            }

            auto const last = text.find_last_not_of(L" \t\r\n");
            return text.substr(first, last - first + 1);
        }
    }

    _Use_decl_annotations_
    std::vector<std::vector<uint8_t>> ChordPreviewSteps(std::vector<ChordEvent> const& chords, bool smooth)
    {
        std::vector<std::vector<uint8_t>> steps;
        steps.reserve(chords.size());
        for (size_t i = 0; i < chords.size(); ++i)
        {
            auto notes = ChordNotes(chords[i]);
            if (smooth && i && notes.size() > 1 && steps.back().size() > 1)
            {
                auto const& previous = steps.back();
                if (ChordSymbolOf(chords[i]) == ChordSymbolOf(chords[i - 1]))
                {
                    notes = previous;
                }
                else
                {
                    // ChordNotes puts the root or the requested slash bass first.
                    auto const upper = SmoothVoicing({ notes.begin() + 1, notes.end() },
                        { previous.begin() + 1, previous.end() }, notes.front() + 1);
                    std::transform(upper.begin(), upper.end(), notes.begin() + 1, [](int32_t n) { return static_cast<uint8_t>(n); });
                }
            }
            steps.push_back(std::move(notes));
        }
        return steps;
    }

    _Use_decl_annotations_
    ChordsTarget ChordsTargetFor(HarmonyTrack const* harmony, std::vector<size_t> const& selectedChords, size_t selectedKey) noexcept
    {
        ChordsTarget target{};

        if (harmony == nullptr || harmony->Hidden)
        {
            return target;
        }

        size_t chords{ 0 };
        size_t chord{ SIZE_MAX };

        for (auto const index : selectedChords)
        {
            if (index < harmony->Chords.size())
            {
                ++chords;
                chord = index;
            }
        }

        auto const key = selectedKey < harmony->Keys.size();
        auto const count = chords + (key ? 1 : 0);

        if (count > 1)
        {
            target.Shows = ChordsShows::Several;
            target.Count = count;
        }
        else if (chords == 1)
        {
            target.Shows = ChordsShows::Chord;
            target.Index = chord;
        }
        else if (key)
        {
            target.Shows = ChordsShows::Key;
            target.Index = selectedKey;
        }
        else
        {
            target.Shows = ChordsShows::NoChord;
        }

        return target;
    }

    _Use_decl_annotations_
    ChordsTarget KeyTargetFor(HarmonyTrack const* harmony, std::vector<size_t> const& selectedChords, size_t selectedKey, int64_t tick) noexcept
    {
        auto target = ChordsTargetFor(harmony, selectedChords, selectedKey);

        if (target.Shows != ChordsShows::Chord && target.Shows != ChordsShows::NoChord)
        {
            return target;
        }

        // KeyAt gives the first key change before it starts, since it holds from the start.
        if (auto const key = KeyAt(*harmony, tick); key != nullptr)
        {
            return ChordsTarget{ ChordsShows::Key, static_cast<size_t>(key - harmony->Keys.data()), 0 };
        }

        return ChordsTarget{ ChordsShows::NoKey };
    }

    _Use_decl_annotations_
    ChordSpan ChordSpanOf(std::vector<MeterChange> const& meter, int64_t tick, int64_t length) noexcept
    {
        ChordSpan span{};
        auto const position = BarPositionAtTick(meter, std::max<int64_t>(0, tick));
        span.Bar = position.Bar;
        span.Beat = position.Beat;

        auto const& here = MeterAtTick(meter, std::max<int64_t>(0, tick));
        auto const bar = std::max<int64_t>(1, TicksPerBar(here));
        auto const beat = std::max<int64_t>(1, TicksPerBeat(here));
        auto const ticks = std::max<int64_t>(0, length);

        span.Bars = ticks / bar;
        span.Beats = static_cast<double>(ticks % bar) / static_cast<double>(beat);
        return span;
    }

    _Use_decl_annotations_
    KeySpan KeySpanOf(HarmonyTrack const& harmony, std::vector<MeterChange> const& meter, size_t keyIndex) noexcept
    {
        KeySpan span{};

        if (keyIndex >= harmony.Keys.size())
        {
            return span;
        }

        auto const start = harmony.Keys[keyIndex].Tick;
        span.Bar = BarPositionAtTick(meter, std::max<int64_t>(0, start)).Bar;

        auto end = INT64_MAX;

        if (keyIndex + 1 < harmony.Keys.size())
        {
            end = harmony.Keys[keyIndex + 1].Tick;
            span.UntilBar = BarPositionAtTick(meter, std::max<int64_t>(0, end)).Bar;
        }

        span.Chords = static_cast<size_t>(std::count_if(harmony.Chords.begin(), harmony.Chords.end(),
            [start, end](ChordEvent const& chord) { return chord.Tick >= start && chord.Tick < end; }));

        return span;
    }

    _Use_decl_annotations_
    FamilyTypes TypesForFamily(size_t family, uint8_t root, KeyChange const* key)
    {
        FamilyTypes types{};
        auto const families = midiapp::ChordFamilies();

        if (family >= families.size())
        {
            return types;
        }

        for (auto const type : families[family].Types)
        {
            ChordEvent chord{};
            chord.Root = static_cast<uint8_t>(root % 12);
            chord.Type = type;

            if (key == nullptr || ChordIsInKey(chord, *key))
            {
                types.InKey.push_back(type);
            }
            else
            {
                types.Outside.push_back(type);
            }
        }

        return types;
    }

    _Use_decl_annotations_
    size_t FamilyOfType(ChordType type) noexcept
    {
        auto const families = midiapp::ChordFamilies();

        for (size_t family = 0; family < families.size(); ++family)
        {
            auto const& listed = families[family].Types;

            if (std::find(listed.begin(), listed.end(), type) != listed.end())
            {
                return family;
            }
        }

        return 0;
    }

    _Use_decl_annotations_
    std::vector<ToneBass> ChordToneBasses(ChordEvent const& chord)
    {
        std::vector<ToneBass> basses{};
        std::set<uint8_t> seen{ static_cast<uint8_t>(chord.Root % 12) };

        for (auto const interval : midiapp::ChordIntervals(chord.Type))
        {
            if (interval == 0)
            {
                continue;
            }

            auto const pitchClass = static_cast<uint8_t>((chord.Root + interval) % 12);

            if (!seen.insert(pitchClass).second)
            {
                continue;
            }

            basses.push_back({ ToneOf(chord.Type, interval), pitchClass });
        }

        return basses;
    }

    _Use_decl_annotations_
    ChordReading ReadChordText(std::wstring_view text)
    {
        ChordReading reading{};
        auto const trimmed = Trimmed(text);

        if (trimmed.empty())
        {
            return reading;
        }

        reading.Read = ReadWithCapital(std::wstring{ trimmed });

        if (reading.Read)
        {
            return reading;
        }

        for (auto length = trimmed.size() - 1; length > 0; --length)
        {
            auto const start = Trimmed(trimmed.substr(0, length));

            if (start.empty())
            {
                break;
            }

            if (auto const nearest = ReadWithCapital(std::wstring{ start }); nearest)
            {
                reading.Nearest = nearest;
                reading.NearestText = std::wstring{ start };

                if (!reading.NearestText.empty() && reading.NearestText.front() >= L'a' && reading.NearestText.front() <= L'g')
                {
                    reading.NearestText.front() = static_cast<wchar_t>(std::towupper(reading.NearestText.front()));
                }

                break;
            }
        }

        return reading;
    }

    _Use_decl_annotations_
    NearbyKeys NearbyKeysOf(KeyChange const& key) noexcept
    {
        auto const minor = TonicChordType(key.Scale) == ChordType::Minor;
        auto const make = [&key](int semitones, ScaleKind scale)
        {
            KeyChange nearby{};
            nearby.Tick = key.Tick;
            nearby.Root = static_cast<uint8_t>((key.Root + 12 + semitones) % 12);
            nearby.Scale = scale;
            return nearby;
        };

        NearbyKeys keys{};
        keys.Relative = minor ? make(3, ScaleKind::Major) : make(9, ScaleKind::NaturalMinor);
        keys.Parallel = make(0, minor ? ScaleKind::Major : ScaleKind::NaturalMinor);
        keys.FifthUp = make(7, key.Scale);
        keys.FifthDown = make(5, key.Scale);
        return keys;
    }

    _Use_decl_annotations_
    std::vector<Note> NotesForFindKey(Sequence const& sequence)
    {
        std::vector<Note> notes{};
        std::set<std::wstring> used{};

        ForEachTrack(sequence, [&](Track const& track, size_t)
        {
            if (track.IsFolder || track.Destination.Channel == DrumChannel)
            {
                return true;
            }

            for (auto const& placement : track.Timeline)
            {
                if (!used.insert(placement.ClipId).second)
                {
                    continue;
                }

                auto const clip = FindClip(sequence, placement.ClipId);

                if (clip == nullptr)
                {
                    continue;
                }

                auto const melodic = clip->Kind == ClipKind::Notes ||
                    (clip->Kind == ClipKind::Pattern && clip->Pattern.has_value() && clip->Pattern->Mode == PatternMode::Melodic);

                if (!melodic)
                {
                    continue;
                }

                for (auto const& note : clip->Notes)
                {
                    if (track.Destination.Channel < 0 && note.Channel == DrumChannel)
                    {
                        continue;
                    }

                    notes.push_back(note);
                }
            }

            return true;
        });

        return notes;
    }
}
