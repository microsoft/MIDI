// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Deliberately free of pch.h, WinRT and XAML, so the unit tests compile it unchanged.

#include "ChordTheory.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <tuple>
#include <utility>

namespace midiapp
{
    namespace
    {
        constexpr wchar_t Sharp = L'\u266F';
        constexpr wchar_t Flat = L'\u266D';

        // The same steps the Sequencer's generators use (SequenceGenerator.cpp).
        struct ScaleSteps
        {
            std::array<uint8_t, 12> Steps{};
            size_t Count{ 0 };
        };

        constexpr std::array<ScaleSteps, ScaleKindCount> Scales{ {
            { { 0, 2, 4, 5, 7, 9, 11 }, 7 },                        // major
            { { 0, 2, 3, 5, 7, 8, 10 }, 7 },                        // natural minor
            { { 0, 2, 3, 5, 7, 9, 10 }, 7 },                        // dorian
            { { 0, 1, 3, 5, 7, 8, 10 }, 7 },                        // phrygian
            { { 0, 2, 4, 6, 7, 9, 11 }, 7 },                        // lydian
            { { 0, 2, 4, 5, 7, 9, 10 }, 7 },                        // mixolydian
            { { 0, 2, 3, 5, 7, 8, 11 }, 7 },                        // harmonic minor
            { { 0, 2, 4, 7, 9 }, 5 },                               // major pentatonic
            { { 0, 3, 5, 7, 10 }, 5 },                              // minor pentatonic
            { { 0, 3, 5, 6, 7, 10 }, 6 },                           // blues
            { { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }, 12 },       // chromatic
        } };

        // Semitones from a key's root up to the root of the major key that shares its notes.
        constexpr std::array<uint8_t, ScaleKindCount> ParentMajorOffsets{ 0, 3, 10, 8, 7, 5, 3, 0, 3, 3, 0 };

        constexpr std::array<std::wstring_view, ScaleKindCount> ScaleIds{
            L"major", L"naturalMinor", L"dorian", L"phrygian", L"lydian", L"mixolydian",
            L"harmonicMinor", L"majorPentatonic", L"minorPentatonic", L"blues", L"chromatic" };

        struct ChordShape
        {
            std::array<uint8_t, 6> Intervals{};
            size_t Count{ 0 };
            std::wstring_view Suffix{};
            std::wstring_view NumeralSuffix{};
            bool MinorThird{ false };
        };

        constexpr std::array<ChordShape, ChordTypeCount> Shapes{ {
            { { 0, 4, 7 }, 3, L"", L"", false },
            { { 0, 3, 7 }, 3, L"m", L"", true },
            { { 0, 4, 7, 10 }, 4, L"7", L"7", false },
            { { 0, 4, 7, 11 }, 4, L"maj7", L"maj7", false },
            { { 0, 3, 7, 10 }, 4, L"m7", L"7", true },
            { { 0, 3, 6 }, 3, L"dim", L"\u00B0", true },
            { { 0, 5, 7 }, 3, L"sus4", L"sus4", false },
            { { 0, 2, 7 }, 3, L"sus2", L"sus2", false },
            { { 0, 4, 7, 9 }, 4, L"6", L"6", false },
            { { 0, 3, 7, 9 }, 4, L"m6", L"6", true },
            { { 0, 4, 7, 10, 14 }, 5, L"9", L"9", false },
            { { 0, 4, 7, 11, 14 }, 5, L"maj9", L"maj9", false },
            { { 0, 3, 7, 10, 14 }, 5, L"m9", L"9", true },
            { { 0, 4, 7, 14 }, 4, L"add9", L"add9", false },
            { { 0, 4, 8 }, 3, L"aug", L"+", false },
            { { 0, 3, 6, 9 }, 4, L"dim7", L"\u00B07", true },
            { { 0, 3, 6, 10 }, 4, L"m7\u266D5", L"\u00F87", true },
            { { 0, 5, 7, 10 }, 4, L"7sus4", L"7sus4", false },
            // An eleventh leaves out the third, which clashes with the eleventh.
            { { 0, 7, 10, 14, 17 }, 5, L"11", L"11", false },
            { { 0, 4, 7, 10, 14, 21 }, 6, L"13", L"13", false },
            { { 0, 2, 7, 10 }, 4, L"7sus2", L"7sus2", false },
            { { 0, 3, 7, 14 }, 4, L"madd9", L"add9", true },
            { { 0, 4, 6, 10 }, 4, L"7\u266D5", L"7\u266D5", false },
            { { 0, 3, 7, 11 }, 4, L"m(maj7)", L"(maj7)", true },
            { { 0, 4, 6 }, 3, L"(\u266D5)", L"(\u266D5)", false },
            { { 0, 3, 6, 11 }, 4, L"dim(maj7)", L"\u00B0(maj7)", true },
            { { 0, 4, 6, 11 }, 4, L"maj7\u266D5", L"maj7\u266D5", false },
            { { 0, 4, 8, 10 }, 4, L"aug7", L"+7", false },
            { { 0, 4, 8, 11 }, 4, L"aug(maj7)", L"+(maj7)", false },
            { { 0, 4, 7, 9, 14 }, 5, L"6/9", L"6/9", false },
            { { 0, 3, 7, 9, 14 }, 5, L"m6/9", L"6/9", true },
            { { 0, 3, 7, 11, 14 }, 5, L"m(maj9)", L"(maj9)", true },
            // Like the thirteenth, the major and minor thirteenths leave out the eleventh.
            { { 0, 4, 7, 11, 14, 17 }, 6, L"maj11", L"maj11", false },
            { { 0, 4, 7, 11, 14, 21 }, 6, L"maj13", L"maj13", false },
            { { 0, 3, 7, 10, 14, 17 }, 6, L"m11", L"11", true },
            { { 0, 3, 7, 10, 14, 21 }, 6, L"m13", L"13", true },
            { { 0, 7 }, 2, L"5", L"5", false },
        } };

        // Everything a chord's suffix can be typed as, the names it's written with included.
        struct SuffixAlias
        {
            std::wstring_view Text{};
            ChordType Type{ ChordType::Major };
        };

        constexpr std::array SuffixAliases{
            SuffixAlias{ L"", ChordType::Major },
            SuffixAlias{ L"maj", ChordType::Major },
            SuffixAlias{ L"M", ChordType::Major },
            SuffixAlias{ L"m", ChordType::Minor },
            SuffixAlias{ L"min", ChordType::Minor },
            SuffixAlias{ L"-", ChordType::Minor },
            SuffixAlias{ L"7", ChordType::Seventh },
            SuffixAlias{ L"maj7", ChordType::Major7 },
            SuffixAlias{ L"M7", ChordType::Major7 },
            SuffixAlias{ L"m7", ChordType::Minor7 },
            SuffixAlias{ L"min7", ChordType::Minor7 },
            SuffixAlias{ L"-7", ChordType::Minor7 },
            SuffixAlias{ L"dim", ChordType::Diminished },
            SuffixAlias{ L"\u00B0", ChordType::Diminished },
            SuffixAlias{ L"sus4", ChordType::Sus4 },
            SuffixAlias{ L"sus", ChordType::Sus4 },
            SuffixAlias{ L"sus2", ChordType::Sus2 },
            SuffixAlias{ L"6", ChordType::Sixth },
            SuffixAlias{ L"m6", ChordType::Minor6 },
            SuffixAlias{ L"min6", ChordType::Minor6 },
            SuffixAlias{ L"-6", ChordType::Minor6 },
            SuffixAlias{ L"9", ChordType::Ninth },
            SuffixAlias{ L"maj9", ChordType::Major9 },
            SuffixAlias{ L"M9", ChordType::Major9 },
            SuffixAlias{ L"m9", ChordType::Minor9 },
            SuffixAlias{ L"min9", ChordType::Minor9 },
            SuffixAlias{ L"-9", ChordType::Minor9 },
            SuffixAlias{ L"add9", ChordType::Add9 },
            SuffixAlias{ L"aug", ChordType::Augmented },
            SuffixAlias{ L"+", ChordType::Augmented },
            SuffixAlias{ L"dim7", ChordType::Diminished7 },
            SuffixAlias{ L"\u00B07", ChordType::Diminished7 },
            SuffixAlias{ L"m7\u266D5", ChordType::HalfDiminished },
            SuffixAlias{ L"m7b5", ChordType::HalfDiminished },
            SuffixAlias{ L"min7b5", ChordType::HalfDiminished },
            SuffixAlias{ L"-7b5", ChordType::HalfDiminished },
            SuffixAlias{ L"\u00F8", ChordType::HalfDiminished },
            SuffixAlias{ L"\u00F87", ChordType::HalfDiminished },
            SuffixAlias{ L"7sus4", ChordType::SeventhSus4 },
            SuffixAlias{ L"7sus", ChordType::SeventhSus4 },
            SuffixAlias{ L"11", ChordType::Eleventh },
            SuffixAlias{ L"13", ChordType::Thirteenth },
            SuffixAlias{ L"M6", ChordType::Sixth },
            SuffixAlias{ L"maj6", ChordType::Sixth },
            SuffixAlias{ L"mM6", ChordType::Minor6 },
            SuffixAlias{ L"mmaj6", ChordType::Minor6 },
            SuffixAlias{ L"Madd9", ChordType::Add9 },
            SuffixAlias{ L"majadd9", ChordType::Add9 },
            SuffixAlias{ L"\u0394", ChordType::Major7 },
            SuffixAlias{ L"\u03947", ChordType::Major7 },
            SuffixAlias{ L"\u03949", ChordType::Major9 },
            SuffixAlias{ L"7sus2", ChordType::SeventhSus2 },
            SuffixAlias{ L"madd9", ChordType::MinorAdd9 },
            SuffixAlias{ L"minadd9", ChordType::MinorAdd9 },
            SuffixAlias{ L"-add9", ChordType::MinorAdd9 },
            SuffixAlias{ L"7b5", ChordType::SeventhFlat5 },
            SuffixAlias{ L"7-5", ChordType::SeventhFlat5 },
            SuffixAlias{ L"mmaj7", ChordType::MinorMajor7 },
            SuffixAlias{ L"mM7", ChordType::MinorMajor7 },
            SuffixAlias{ L"minmaj7", ChordType::MinorMajor7 },
            SuffixAlias{ L"-maj7", ChordType::MinorMajor7 },
            SuffixAlias{ L"m\u03947", ChordType::MinorMajor7 },
            SuffixAlias{ L"-\u03947", ChordType::MinorMajor7 },
            SuffixAlias{ L"b5", ChordType::MajorFlat5 },
            SuffixAlias{ L"majb5", ChordType::MajorFlat5 },
            SuffixAlias{ L"Mb5", ChordType::MajorFlat5 },
            SuffixAlias{ L"dimmaj7", ChordType::DiminishedMajor7 },
            SuffixAlias{ L"dimM7", ChordType::DiminishedMajor7 },
            SuffixAlias{ L"\u00B0maj7", ChordType::DiminishedMajor7 },
            SuffixAlias{ L"\u00B0M7", ChordType::DiminishedMajor7 },
            SuffixAlias{ L"maj7b5", ChordType::Major7Flat5 },
            SuffixAlias{ L"M7b5", ChordType::Major7Flat5 },
            SuffixAlias{ L"\u03947b5", ChordType::Major7Flat5 },
            SuffixAlias{ L"maj7-5", ChordType::Major7Flat5 },
            SuffixAlias{ L"aug7", ChordType::Augmented7 },
            SuffixAlias{ L"+7", ChordType::Augmented7 },
            SuffixAlias{ L"7#5", ChordType::Augmented7 },
            SuffixAlias{ L"7+5", ChordType::Augmented7 },
            SuffixAlias{ L"augmaj7", ChordType::AugmentedMajor7 },
            SuffixAlias{ L"augM7", ChordType::AugmentedMajor7 },
            SuffixAlias{ L"+maj7", ChordType::AugmentedMajor7 },
            SuffixAlias{ L"+M7", ChordType::AugmentedMajor7 },
            SuffixAlias{ L"maj7#5", ChordType::AugmentedMajor7 },
            SuffixAlias{ L"M7#5", ChordType::AugmentedMajor7 },
            SuffixAlias{ L"maj7+5", ChordType::AugmentedMajor7 },
            SuffixAlias{ L"\u03947#5", ChordType::AugmentedMajor7 },
            SuffixAlias{ L"6/9", ChordType::SixNine },
            SuffixAlias{ L"69", ChordType::SixNine },
            SuffixAlias{ L"6add9", ChordType::SixNine },
            SuffixAlias{ L"M69", ChordType::SixNine },
            SuffixAlias{ L"maj69", ChordType::SixNine },
            SuffixAlias{ L"M6/9", ChordType::SixNine },
            SuffixAlias{ L"maj6/9", ChordType::SixNine },
            SuffixAlias{ L"m6/9", ChordType::MinorSixNine },
            SuffixAlias{ L"m69", ChordType::MinorSixNine },
            SuffixAlias{ L"min69", ChordType::MinorSixNine },
            SuffixAlias{ L"min6/9", ChordType::MinorSixNine },
            SuffixAlias{ L"-69", ChordType::MinorSixNine },
            SuffixAlias{ L"-6/9", ChordType::MinorSixNine },
            SuffixAlias{ L"m6add9", ChordType::MinorSixNine },
            // the sixth of a minor sixth chord is already a major sixth
            SuffixAlias{ L"mM69", ChordType::MinorSixNine },
            SuffixAlias{ L"mmaj69", ChordType::MinorSixNine },
            SuffixAlias{ L"mmaj9", ChordType::MinorMajor9 },
            SuffixAlias{ L"mM9", ChordType::MinorMajor9 },
            SuffixAlias{ L"minmaj9", ChordType::MinorMajor9 },
            SuffixAlias{ L"-maj9", ChordType::MinorMajor9 },
            SuffixAlias{ L"m\u03949", ChordType::MinorMajor9 },
            SuffixAlias{ L"maj11", ChordType::Major11 },
            SuffixAlias{ L"M11", ChordType::Major11 },
            SuffixAlias{ L"\u039411", ChordType::Major11 },
            SuffixAlias{ L"maj13", ChordType::Major13 },
            SuffixAlias{ L"M13", ChordType::Major13 },
            SuffixAlias{ L"\u039413", ChordType::Major13 },
            SuffixAlias{ L"m11", ChordType::Minor11 },
            SuffixAlias{ L"min11", ChordType::Minor11 },
            SuffixAlias{ L"-11", ChordType::Minor11 },
            SuffixAlias{ L"m13", ChordType::Minor13 },
            SuffixAlias{ L"min13", ChordType::Minor13 },
            SuffixAlias{ L"-13", ChordType::Minor13 },
            SuffixAlias{ L"5", ChordType::Power },
        };

        constexpr std::array<std::wstring_view, 7> Numerals{ L"I", L"II", L"III", L"IV", L"V", L"VI", L"VII" };
        constexpr std::array<std::wstring_view, 7> LowerNumerals{ L"i", L"ii", L"iii", L"iv", L"v", L"vi", L"vii" };

        ScaleSteps const& StepsOf(_In_ ScaleKind scale) noexcept
        {
            auto const index = static_cast<size_t>(scale);
            return Scales[index < Scales.size() ? index : 0];
        }

        ChordShape const& ShapeOf(_In_ ChordType type) noexcept
        {
            auto const index = static_cast<size_t>(type);
            return Shapes[index < Shapes.size() ? index : 0];
        }

        bool InSteps(_In_ ScaleSteps const& steps, _In_ uint8_t interval) noexcept
        {
            return std::find(steps.Steps.begin(), steps.Steps.begin() + static_cast<ptrdiff_t>(steps.Count), interval) !=
                steps.Steps.begin() + static_cast<ptrdiff_t>(steps.Count);
        }

        // A black key with no key to spell it in: E♭, A♭ and B♭ are more common than D♯, G♯ and
        // A♯, and F♯ and C♯ more common than G♭ and D♭.
        bool DefaultFlat(_In_ uint8_t pitchClass) noexcept
        {
            return pitchClass == 3 || pitchClass == 8 || pitchClass == 10;
        }

        std::wstring_view Trim(_In_ std::wstring_view text) noexcept
        {
            auto const space = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == L'\u00A0'; };

            while (!text.empty() && space(text.front()))
            {
                text.remove_prefix(1);
            }

            while (!text.empty() && space(text.back()))
            {
                text.remove_suffix(1);
            }

            return text;
        }

        // A note name at the start of the text: an upper case letter A to G, then at most one
        // sharp or flat. Takes what it read off the text.
        std::optional<uint8_t> ReadNoteName(_Inout_ std::wstring_view& text) noexcept
        {
            static constexpr std::array<uint8_t, 7> Letters{ 9, 11, 0, 2, 4, 5, 7 };

            if (text.empty() || text.front() < L'A' || text.front() > L'G')
            {
                return std::nullopt;
            }

            int pitch = Letters[static_cast<size_t>(text.front() - L'A')];
            text.remove_prefix(1);

            if (!text.empty())
            {
                if (text.front() == Sharp || text.front() == L'#')
                {
                    ++pitch;
                    text.remove_prefix(1);
                }
                else if (text.front() == Flat || text.front() == L'b')
                {
                    pitch += 11;
                    text.remove_prefix(1);
                }
            }

            return static_cast<uint8_t>(pitch % 12);
        }

        // A suffix the way the alias list compares it: ♭ and ♯ as b and #, without parentheses or
        // spaces, so "7(♭5)" and "7b5" are the same.
        std::wstring NormalizedSuffix(_In_ std::wstring_view text)
        {
            std::wstring normalized{};
            normalized.reserve(text.size());

            for (auto const c : text)
            {
                if (c == L'(' || c == L')' || c == L' ')
                {
                    continue;
                }

                normalized.push_back(c == Flat ? L'b' : (c == Sharp ? L'#' : c));
            }

            return normalized;
        }

        std::optional<ChordType> ParseSuffix(_In_ std::wstring_view text)
        {
            auto const wanted = NormalizedSuffix(text);

            for (auto const& alias : SuffixAliases)
            {
                if (NormalizedSuffix(alias.Text) == wanted)
                {
                    return alias.Type;
                }
            }

            return std::nullopt;
        }

        // Pentatonic, blues and chromatic keys count degrees like the major or natural minor
        // scale they sound like.
        ScaleKind ReferenceScale(_In_ ScaleKind scale) noexcept
        {
            if (scale == ScaleKind::MajorPentatonic || scale == ScaleKind::Chromatic)
            {
                return ScaleKind::Major;
            }

            if (scale == ScaleKind::MinorPentatonic || scale == ScaleKind::Blues)
            {
                return ScaleKind::NaturalMinor;
            }

            return scale;
        }

        // The numeral for a note in a key, with ♭ or ♯ before it when the note isn't the scale's
        // own degree.
        std::pair<std::wstring, size_t> Degree(_In_ uint8_t pitchClass, _In_ MusicKey const& key)
        {
            auto const& steps = StepsOf(ReferenceScale(key.Scale));
            auto const interval = static_cast<uint8_t>((pitchClass % 12 + 12 - key.Root % 12) % 12);

            for (size_t i = 0; i < steps.Count; ++i)
            {
                if (steps.Steps[i] == interval)
                {
                    return { std::wstring{}, i };
                }
            }

            // Outside the scale: the major scale's degree for the note, or the degree above it for
            // a note between two, then a sharp or flat for how far it is from this scale's degree.
            auto const& major = StepsOf(ScaleKind::Major);

            auto const step = [&](uint8_t wanted)
            {
                for (size_t i = 0; i < major.Count; ++i)
                {
                    if (major.Steps[i] == wanted)
                    {
                        return std::optional<size_t>{ i };
                    }
                }

                return std::optional<size_t>{};
            };

            auto const exact = step(interval);
            auto const degree = exact ? *exact : step(static_cast<uint8_t>((interval + 1) % 12)).value_or(0);

            auto difference = static_cast<int>(interval) - static_cast<int>(steps.Steps[degree]);

            if (difference > 6)
            {
                difference -= 12;
            }
            else if (difference < -6)
            {
                difference += 12;
            }

            std::wstring prefix(static_cast<size_t>(std::abs(difference)), difference < 0 ? Flat : Sharp);
            return { std::move(prefix), degree };
        }

        // The type whose notes are exactly these intervals above a root, if one is.
        std::optional<ChordType> TypeOfIntervals(_In_ std::vector<uint8_t> intervals)
        {
            std::sort(intervals.begin(), intervals.end());

            for (size_t i = 0; i < ChordTypeCount; ++i)
            {
                auto const type = static_cast<ChordType>(i);
                auto shape = ChordIntervals(type);

                for (auto& interval : shape)
                {
                    interval %= 12;
                }

                std::sort(shape.begin(), shape.end());
                shape.erase(std::unique(shape.begin(), shape.end()), shape.end());

                if (shape == intervals)
                {
                    return type;
                }
            }

            return std::nullopt;
        }
    }

    // ---- names ----

    _Use_decl_annotations_
    bool KeyUsesFlats(uint8_t root, ScaleKind scale) noexcept
    {
        auto const parent = ParentMajorRoot({ root, scale });

        // F, B♭, E♭, A♭, D♭ and G♭ major.
        return parent == 5 || parent == 10 || parent == 3 || parent == 8 || parent == 1 || parent == 6;
    }

    _Use_decl_annotations_
    uint8_t ParentMajorRoot(MusicKey const& key) noexcept
    {
        auto const index = static_cast<size_t>(key.Scale) < ScaleKindCount ? static_cast<size_t>(key.Scale) : 0;
        return static_cast<uint8_t>((key.Root % 12 + ParentMajorOffsets[index]) % 12);
    }

    _Use_decl_annotations_
    std::wstring NoteName(uint8_t pitchClass, bool flats)
    {
        static constexpr std::array<std::wstring_view, 12> SharpNames{
            L"C", L"C\u266F", L"D", L"D\u266F", L"E", L"F", L"F\u266F", L"G", L"G\u266F", L"A", L"A\u266F", L"B" };
        static constexpr std::array<std::wstring_view, 12> FlatNames{
            L"C", L"D\u266D", L"D", L"E\u266D", L"E", L"F", L"G\u266D", L"G", L"A\u266D", L"A", L"B\u266D", L"B" };

        return std::wstring{ (flats ? FlatNames : SharpNames)[pitchClass % 12] };
    }

    _Use_decl_annotations_
    std::wstring NoteNameInKey(uint8_t pitchClass, MusicKey const* key)
    {
        auto flats = key != nullptr ? KeyUsesFlats(key->Root, key->Scale) : DefaultFlat(pitchClass % 12);

        if (key != nullptr)
        {
            auto const [prefix, degree] = Degree(pitchClass, *key);

            if (!prefix.empty())
            {
                flats = prefix.front() == Flat;
            }
        }

        return NoteName(pitchClass, flats);
    }

    _Use_decl_annotations_
    std::wstring ChordTypeSuffix(ChordType type)
    {
        return std::wstring{ ShapeOf(type).Suffix };
    }

    _Use_decl_annotations_
    std::wstring ChordName(ChordSymbol const& chord, MusicKey const* key)
    {
        auto name = NoteNameInKey(chord.Root, key) + ChordTypeSuffix(chord.Type);

        if (chord.Bass && *chord.Bass % 12 != chord.Root % 12)
        {
            name += L"/";
            name += NoteNameInKey(*chord.Bass, key);
        }

        return name;
    }

    _Use_decl_annotations_
    std::optional<uint8_t> ParseNoteName(std::wstring_view text) noexcept
    {
        text = Trim(text);
        auto const pitch = ReadNoteName(text);

        if (!pitch || !text.empty())
        {
            return std::nullopt;
        }

        return pitch;
    }

    _Use_decl_annotations_
    std::optional<ParsedChordSymbol> ParseChordName(std::wstring_view text)
    {
        text = Trim(text);

        if (text == L"N.C." || text == L"N.C" || text == L"NC")
        {
            return ParsedChordSymbol{ true, ChordSymbol{} };
        }

        auto const root = ReadNoteName(text);

        if (!root)
        {
            return std::nullopt;
        }

        std::wstring_view suffix{ text };
        std::optional<uint8_t> bass{};

        // The bass is after a slash followed by a note name. A slash followed by a number is
        // part of the suffix, as in C6/9.
        size_t slash = text.find(L'/');

        while (slash != std::wstring_view::npos)
        {
            auto const after = Trim(text.substr(slash + 1));

            if (!after.empty() && after.front() >= L'A' && after.front() <= L'G')
            {
                break;
            }

            if (!after.empty() && after.front() >= L'0' && after.front() <= L'9')
            {
                slash = text.find(L'/', slash + 1);
                continue;
            }

            // a slash followed by anything else is a bass that isn't a note
            return std::nullopt;
        }

        if (slash != std::wstring_view::npos)
        {
            suffix = text.substr(0, slash);
            bass = ParseNoteName(text.substr(slash + 1));

            if (!bass)
            {
                return std::nullopt;
            }
        }

        auto const type = ParseSuffix(Trim(suffix));

        if (!type)
        {
            return std::nullopt;
        }

        ParsedChordSymbol parsed{};
        parsed.Chord.Root = *root;
        parsed.Chord.Type = *type;

        if (bass && *bass != *root)
        {
            parsed.Chord.Bass = bass;
        }

        return parsed;
    }

    _Use_decl_annotations_
    std::wstring RomanNumeral(ChordSymbol const& chord, MusicKey const& key)
    {
        auto const& shape = ShapeOf(chord.Type);
        auto [prefix, degree] = Degree(chord.Root, key);

        auto numeral = std::move(prefix);
        numeral += shape.MinorThird ? LowerNumerals[degree] : Numerals[degree];
        numeral += shape.NumeralSuffix;

        if (chord.Bass && *chord.Bass % 12 != chord.Root % 12)
        {
            auto [bassPrefix, bassDegree] = Degree(*chord.Bass, key);
            numeral += L"/";
            numeral += bassPrefix;
            numeral += Numerals[bassDegree];
        }

        return numeral;
    }

    _Use_decl_annotations_
    bool ChordIsInKey(ChordSymbol const& chord, MusicKey const& key)
    {
        if (key.Scale == ScaleKind::Chromatic)
        {
            return true;
        }

        auto const& steps = StepsOf(key.Scale);
        auto const inKey = [&](uint8_t pitchClass)
        {
            return InSteps(steps, static_cast<uint8_t>((pitchClass % 12 + 12 - key.Root % 12) % 12));
        };

        for (auto const pitchClass : ChordPitchClasses(chord))
        {
            if (!inKey(pitchClass))
            {
                return false;
            }
        }

        return !chord.Bass || inKey(*chord.Bass);
    }

    _Use_decl_annotations_
    std::wstring_view ScaleId(ScaleKind scale) noexcept
    {
        auto const index = static_cast<size_t>(scale);
        return ScaleIds[index < ScaleIds.size() ? index : 0];
    }

    _Use_decl_annotations_
    std::optional<ScaleKind> ScaleFromId(std::wstring_view id) noexcept
    {
        for (size_t i = 0; i < ScaleIds.size(); ++i)
        {
            if (ScaleIds[i] == id)
            {
                return static_cast<ScaleKind>(i);
            }
        }

        return std::nullopt;
    }

    // ---- notes ----

    _Use_decl_annotations_
    std::vector<uint8_t> ChordIntervals(ChordType type)
    {
        auto const& shape = ShapeOf(type);
        return std::vector<uint8_t>(shape.Intervals.begin(), shape.Intervals.begin() + static_cast<ptrdiff_t>(shape.Count));
    }

    _Use_decl_annotations_
    std::vector<uint8_t> ChordPitchClasses(ChordSymbol const& chord)
    {
        auto const& shape = ShapeOf(chord.Type);
        std::vector<uint8_t> pitchClasses{};

        for (size_t i = 0; i < shape.Count; ++i)
        {
            auto const pitchClass = static_cast<uint8_t>((chord.Root % 12 + shape.Intervals[i]) % 12);

            if (std::find(pitchClasses.begin(), pitchClasses.end(), pitchClass) == pitchClasses.end())
            {
                pitchClasses.push_back(pitchClass);
            }
        }

        return pitchClasses;
    }

    _Use_decl_annotations_
    std::vector<uint8_t> ChordNotes(ChordSymbol const& chord)
    {
        auto const& shape = ShapeOf(chord.Type);
        auto const root = 60 + chord.Root % 12;

        std::vector<uint8_t> notes{};

        for (size_t i = 0; i < shape.Count; ++i)
        {
            notes.push_back(static_cast<uint8_t>(std::min(root + shape.Intervals[i], 127)));
        }

        notes.push_back(static_cast<uint8_t>(48 + (chord.Bass ? *chord.Bass : chord.Root) % 12));

        std::sort(notes.begin(), notes.end());
        notes.erase(std::unique(notes.begin(), notes.end()), notes.end());
        return notes;
    }

    _Use_decl_annotations_
    ChordType TonicChordType(ScaleKind scale) noexcept
    {
        switch (scale)
        {
        case ScaleKind::NaturalMinor:
        case ScaleKind::HarmonicMinor:
        case ScaleKind::Dorian:
        case ScaleKind::Phrygian:
        case ScaleKind::MinorPentatonic:
        case ScaleKind::Blues:
            return ChordType::Minor;
        default:
            return ChordType::Major;
        }
    }

    _Use_decl_annotations_
    std::vector<uint8_t> ScalePitchClasses(MusicKey const& key)
    {
        auto const& steps = StepsOf(key.Scale);
        std::vector<uint8_t> pitchClasses{};

        for (size_t i = 0; i < steps.Count; ++i)
        {
            pitchClasses.push_back(static_cast<uint8_t>((key.Root % 12 + steps.Steps[i]) % 12));
        }

        return pitchClasses;
    }

    _Use_decl_annotations_
    std::vector<ChordSymbol> ChordsInKey(MusicKey const& key, bool sevenths)
    {
        auto const& steps = StepsOf(ReferenceScale(key.Scale));
        std::vector<ChordSymbol> chords{};

        for (size_t degree = 0; degree < steps.Count; ++degree)
        {
            // every other scale note above this one, as semitones above it
            auto const above = [&](size_t count)
            {
                auto const index = degree + count;
                auto const semitones = steps.Steps[index % steps.Count] + (index >= steps.Count ? 12 : 0) - steps.Steps[degree];
                return static_cast<uint8_t>(semitones % 12);
            };

            std::vector<uint8_t> triad{ 0, above(2), above(4) };
            auto type = TypeOfIntervals(triad);

            if (sevenths)
            {
                auto seventh = triad;
                seventh.push_back(above(6));

                if (auto const fourNotes = TypeOfIntervals(seventh))
                {
                    type = fourNotes;
                }
            }

            ChordSymbol chord{};
            chord.Root = static_cast<uint8_t>((key.Root % 12 + steps.Steps[degree]) % 12);
            chord.Type = type.value_or(ChordType::Major);
            chords.push_back(chord);
        }

        return chords;
    }

    _Use_decl_annotations_
    std::vector<ChordSymbol> NameChords(std::vector<uint8_t> const& notes)
    {
        if (notes.empty())
        {
            return {};
        }

        auto const lowest = static_cast<uint8_t>(*std::min_element(notes.begin(), notes.end()) % 12);

        std::vector<uint8_t> pitchClasses{};

        for (auto const note : notes)
        {
            pitchClasses.push_back(static_cast<uint8_t>(note % 12));
        }

        std::sort(pitchClasses.begin(), pitchClasses.end());
        pitchClasses.erase(std::unique(pitchClasses.begin(), pitchClasses.end()), pitchClasses.end());

        if (pitchClasses.size() < 2)
        {
            return {};
        }

        struct Candidate
        {
            ChordSymbol Chord{};
            size_t Notes{ 0 };
        };

        std::vector<Candidate> found{};

        for (uint8_t root = 0; root < 12; ++root)
        {
            for (size_t i = 0; i < ChordTypeCount; ++i)
            {
                ChordSymbol chord{};
                chord.Root = root;
                chord.Type = static_cast<ChordType>(i);

                auto chordClasses = ChordPitchClasses(chord);
                std::sort(chordClasses.begin(), chordClasses.end());

                if (chordClasses != pitchClasses)
                {
                    continue;
                }

                if (lowest != root)
                {
                    chord.Bass = lowest;
                }

                found.push_back({ chord, ChordIntervals(chord.Type).size() });
            }
        }

        std::stable_sort(found.begin(), found.end(), [](Candidate const& a, Candidate const& b)
            {
                auto const aOver = a.Chord.Bass.has_value();
                auto const bOver = b.Chord.Bass.has_value();

                if (aOver != bOver)
                {
                    return !aOver;
                }

                return a.Notes < b.Notes;
            });

        std::vector<ChordSymbol> chords{};

        for (auto const& candidate : found)
        {
            chords.push_back(candidate.Chord);
        }

        return chords;
    }

    // ---- MIDI 2.0 ----

    namespace
    {
        // M2-104-UM 7.5.8, Table 14 and the alteration fields.
        namespace ump
        {
            constexpr uint8_t Major = 0x01, Major6 = 0x02, Major7 = 0x03, Major9 = 0x04, Major11 = 0x05, Major13 = 0x06;
            constexpr uint8_t Minor = 0x07, Minor6 = 0x08, Minor7 = 0x09, Minor9 = 0x0A, Minor11 = 0x0B, Minor13 = 0x0C;
            constexpr uint8_t Dominant = 0x0D, Dominant9 = 0x0E, Dominant11 = 0x0F, Dominant13 = 0x10;
            constexpr uint8_t Augmented = 0x11, Augmented7 = 0x12, Diminished = 0x13, Diminished7 = 0x14;
            constexpr uint8_t HalfDiminished = 0x15, MinorMajor7 = 0x16, Power = 0x18;
            constexpr uint8_t Sus2 = 0x19, Sus4 = 0x1A, SeventhSus4 = 0x1B;

            // an alteration is its type in the high four bits and the degree in the low four
            constexpr uint8_t Add(uint8_t degree) { return static_cast<uint8_t>(0x10 | degree); }
            constexpr uint8_t Subtract(uint8_t degree) { return static_cast<uint8_t>(0x20 | degree); }
            constexpr uint8_t Raise(uint8_t degree) { return static_cast<uint8_t>(0x30 | degree); }
            constexpr uint8_t Lower(uint8_t degree) { return static_cast<uint8_t>(0x40 | degree); }

            constexpr uint32_t MessageType = 0xD;
            constexpr uint32_t StatusBank = 0x00;
            constexpr uint32_t Status = 0x06;

            // the bass sharps and flats value for "the bass is the chord's root"
            constexpr uint8_t SameAsTonic = 0x8;
        }

        struct UmpChordType
        {
            uint8_t Type{ 0 };
            std::array<uint8_t, 2> Alterations{};
        };

        // In ChordType order.
        constexpr std::array<UmpChordType, ChordTypeCount> UmpChordTypes{ {
            { ump::Major },
            { ump::Minor },
            { ump::Dominant },
            { ump::Major7 },
            { ump::Minor7 },
            { ump::Diminished },
            { ump::Sus4 },
            { ump::Sus2 },
            { ump::Major6 },
            { ump::Minor6 },
            { ump::Dominant9 },
            { ump::Major9 },
            { ump::Minor9 },
            { ump::Major, { ump::Add(9) } },
            { ump::Augmented },
            { ump::Diminished7 },
            { ump::HalfDiminished },
            { ump::SeventhSus4 },
            { ump::Dominant11 },
            { ump::Dominant13 },
            { ump::Dominant, { ump::Subtract(3), ump::Add(2) } },
            { ump::Minor, { ump::Add(9) } },
            { ump::Dominant, { ump::Lower(5) } },
            { ump::MinorMajor7 },
            { ump::Major, { ump::Lower(5) } },
            { ump::MinorMajor7, { ump::Lower(5) } },
            { ump::Major7, { ump::Lower(5) } },
            { ump::Augmented7 },
            { ump::Major7, { ump::Raise(5) } },
            { ump::Major6, { ump::Add(9) } },
            { ump::Minor6, { ump::Add(9) } },
            { ump::MinorMajor7, { ump::Add(9) } },
            { ump::Major11 },
            { ump::Major13 },
            { ump::Minor11 },
            { ump::Minor13 },
            { ump::Power },
        } };

        // A spelled note as the message carries it: the letter, A = 1 to G = 7, and the sharps
        // (positive) or flats (negative) as a four-bit two's complement value.
        std::pair<uint8_t, uint8_t> SpelledNote(_In_ std::wstring const& name) noexcept
        {
            if (name.empty() || name.front() < L'A' || name.front() > L'G')
            {
                return { uint8_t{ 0 }, uint8_t{ 0 } };
            }

            int accidentals{ 0 };

            for (size_t i = 1; i < name.size(); ++i)
            {
                accidentals += name[i] == Sharp ? 1 : (name[i] == Flat ? -1 : 0);
            }

            return { static_cast<uint8_t>(name.front() - L'A' + 1), static_cast<uint8_t>(accidentals & 0xF) };
        }

        std::optional<uint8_t> NoteFromMessage(_In_ uint8_t letter, _In_ uint8_t sharpsFlats) noexcept
        {
            static constexpr std::array<int, 7> Letters{ 9, 11, 0, 2, 4, 5, 7 };

            if (letter < 1 || letter > 7)
            {
                return std::nullopt;
            }

            // four-bit two's complement
            auto const accidentals = sharpsFlats >= 8 ? static_cast<int>(sharpsFlats) - 16 : static_cast<int>(sharpsFlats);

            if (accidentals < -2 || accidentals > 2)
            {
                return std::nullopt;
            }

            return static_cast<uint8_t>((Letters[letter - 1] + accidentals + 12) % 12);
        }
    }

    _Use_decl_annotations_
    std::array<uint32_t, 4> SetChordNameMessage(ChordSymbol const& chord, MusicKey const* key, uint8_t group, std::optional<uint8_t> channel)
    {
        auto const index = static_cast<size_t>(chord.Type) < ChordTypeCount ? static_cast<size_t>(chord.Type) : 0;
        auto const& type = UmpChordTypes[index];

        auto const [tonic, tonicSharpsFlats] = SpelledNote(NoteNameInKey(chord.Root, key));

        uint8_t bassNote{ 0 };
        uint8_t bassSharpsFlats{ ump::SameAsTonic };

        if (chord.Bass && *chord.Bass % 12 != chord.Root % 12)
        {
            std::tie(bassNote, bassSharpsFlats) = SpelledNote(NoteNameInKey(*chord.Bass, key));
        }

        // address 0 is one channel, 1 is the whole group
        uint32_t const address = channel ? 0u : 1u;

        std::array<uint32_t, 4> words{};
        words[0] = (ump::MessageType << 28) | (static_cast<uint32_t>(group & 0xF) << 24) | (address << 20) |
            (static_cast<uint32_t>(channel.value_or(0) & 0xF) << 16) | (ump::StatusBank << 8) | ump::Status;
        words[1] = (static_cast<uint32_t>(tonicSharpsFlats) << 28) | (static_cast<uint32_t>(tonic) << 24) |
            (static_cast<uint32_t>(type.Type) << 16) | (static_cast<uint32_t>(type.Alterations[0]) << 8) | type.Alterations[1];
        words[2] = 0;
        words[3] = (static_cast<uint32_t>(bassSharpsFlats) << 28) | (static_cast<uint32_t>(bassNote) << 24);

        return words;
    }

    _Use_decl_annotations_
    std::optional<ParsedChordSymbol> ChordFromSetChordName(uint32_t const* words) noexcept
    {
        if (words == nullptr ||
            (words[0] >> 28) != ump::MessageType ||
            ((words[0] >> 22) & 0x3) != 0 ||
            ((words[0] >> 8) & 0xFF) != ump::StatusBank ||
            (words[0] & 0xFF) != ump::Status)
        {
            return std::nullopt;
        }

        auto const typeValue = static_cast<uint8_t>((words[1] >> 16) & 0xFF);

        if (typeValue == 0)
        {
            return ParsedChordSymbol{ true, ChordSymbol{} };
        }

        auto const root = NoteFromMessage(static_cast<uint8_t>((words[1] >> 24) & 0xF), static_cast<uint8_t>(words[1] >> 28));

        if (!root)
        {
            return std::nullopt;
        }

        // the alterations in any order, the empty ones left out
        std::array<uint8_t, 4> alterations{
            static_cast<uint8_t>((words[1] >> 8) & 0xFF), static_cast<uint8_t>(words[1] & 0xFF),
            static_cast<uint8_t>(words[2] >> 24), static_cast<uint8_t>((words[2] >> 16) & 0xFF) };

        auto const sorted = [](std::array<uint8_t, 4> values)
            {
                std::sort(values.begin(), values.end());
                return values;
            };

        auto const wanted = sorted(alterations);

        for (size_t i = 0; i < ChordTypeCount; ++i)
        {
            auto const& candidate = UmpChordTypes[i];

            if (candidate.Type != typeValue ||
                sorted({ candidate.Alterations[0], candidate.Alterations[1], 0, 0 }) != wanted)
            {
                continue;
            }

            ParsedChordSymbol parsed{};
            parsed.Chord.Root = *root;
            parsed.Chord.Type = static_cast<ChordType>(i);

            auto const bassSharpsFlats = static_cast<uint8_t>(words[3] >> 28);

            if (bassSharpsFlats != ump::SameAsTonic)
            {
                auto const bass = NoteFromMessage(static_cast<uint8_t>((words[3] >> 24) & 0xF), bassSharpsFlats);

                if (bass && *bass != *root)
                {
                    parsed.Chord.Bass = bass;
                }
            }

            return parsed;
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    std::optional<int32_t> KeySignatureAccidentals(MusicKey const& key) noexcept
    {
        if (key.Scale == ScaleKind::Chromatic)
        {
            return std::nullopt;
        }

        // around the circle of fifths from C: sharps one way, flats the other
        static constexpr std::array<int32_t, 12> Sharps{ 0, 7, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5 };
        static constexpr std::array<int32_t, 12> Flats{ 0, -5, 2, -3, 4, -1, -6, 1, -4, 3, -2, 5 };

        auto const parent = ParentMajorRoot(key);
        auto const flats = KeyUsesFlats(key.Root, key.Scale);

        // the black-key majors go by KeyUsesFlats: D♭ rather than C♯, G♭ for F♯ when it says flats
        return (flats ? Flats : Sharps)[parent % 12];
    }

    _Use_decl_annotations_
    std::array<uint32_t, 4> SetKeySignatureMessage(MusicKey const& key, uint8_t group, std::optional<uint8_t> channel)
    {
        constexpr uint32_t Status = 0x05;
        constexpr uint8_t Unknown = 0x8;

        auto const accidentals = KeySignatureAccidentals(key);
        auto const sharpsFlats = accidentals ? static_cast<uint8_t>(*accidentals & 0xF) : Unknown;

        // the tonic's letter; its sharp or flat comes from the key signature
        auto const letter = SpelledNote(NoteNameInKey(key.Root, &key)).first;

        uint32_t const address = channel ? 0u : 1u;

        std::array<uint32_t, 4> words{};
        words[0] = (ump::MessageType << 28) | (static_cast<uint32_t>(group & 0xF) << 24) | (address << 20) |
            (static_cast<uint32_t>(channel.value_or(0) & 0xF) << 16) | (ump::StatusBank << 8) | Status;
        words[1] = (static_cast<uint32_t>(sharpsFlats) << 28) | (static_cast<uint32_t>(letter) << 24);
        return words;
    }

    namespace
    {
        constexpr ChordType Triads[]{
            ChordType::Major, ChordType::Minor, ChordType::Diminished, ChordType::Augmented,
            ChordType::Sus2, ChordType::Sus4, ChordType::MajorFlat5, ChordType::Power };

        constexpr ChordType Sixths[]{
            ChordType::Sixth, ChordType::Minor6, ChordType::SixNine, ChordType::MinorSixNine,
            ChordType::Add9, ChordType::MinorAdd9 };

        constexpr ChordType Sevenths[]{
            ChordType::Seventh, ChordType::Major7, ChordType::Minor7, ChordType::MinorMajor7,
            ChordType::Diminished7, ChordType::HalfDiminished, ChordType::DiminishedMajor7,
            ChordType::Augmented7, ChordType::AugmentedMajor7, ChordType::SeventhFlat5,
            ChordType::Major7Flat5, ChordType::SeventhSus4, ChordType::SeventhSus2 };

        constexpr ChordType Extended[]{
            ChordType::Ninth, ChordType::Major9, ChordType::Minor9, ChordType::MinorMajor9,
            ChordType::Eleventh, ChordType::Major11, ChordType::Minor11,
            ChordType::Thirteenth, ChordType::Major13, ChordType::Minor13 };

        static_assert(std::size(Triads) + std::size(Sixths) + std::size(Sevenths) + std::size(Extended) == ChordTypeCount,
            "every chord type is in a family");

        constexpr std::array<ChordFamily, 4> Families{ {
            { L"ChordFamilyTriads", Triads },
            { L"ChordFamilySixths", Sixths },
            { L"ChordFamilySevenths", Sevenths },
            { L"ChordFamilyExtended", Extended },
        } };
    }

    std::span<ChordFamily const> ChordFamilies() noexcept
    {
        return Families;
    }
}