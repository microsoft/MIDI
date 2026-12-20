// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Deliberately free of pch.h, WinRT and XAML, so the unit tests compile it unchanged.

#include "ChordWords.h"

#include <algorithm>
#include <iterator>

namespace midiapp
{
    namespace
    {
        // A resw key: the theory term's, or the plain words' with "Plain" on the end.
        ChordPhrase Phrase(
            _In_ std::wstring_view prefix,
            _In_ std::wstring_view stem,
            _In_ bool theory,
            _In_ std::vector<std::wstring> values = {})
        {
            ChordPhrase phrase{};
            phrase.Key.append(prefix).append(stem);

            if (!theory)
            {
                phrase.Key.append(L"Plain");
            }

            phrase.Values = std::move(values);
            return phrase;
        }

        std::wstring NameOf(_In_ ChordWording const& wording, _In_ ChordSymbol const& chord)
        {
            return wording.ChordName ? wording.ChordName(chord) : std::wstring{};
        }

        std::wstring NoteOf(_In_ ChordWording const& wording, _In_ uint8_t pitchClass)
        {
            return wording.NoteName ? wording.NoteName(static_cast<uint8_t>(pitchClass % 12)) : std::wstring{};
        }

        bool IsSuspendedSecond(_In_ ChordType type) noexcept
        {
            return type == ChordType::Sus2 || type == ChordType::SeventhSus2;
        }

        // 1, 2 or 3 for the chord over its own 3rd, 5th or 7th; 0 in root position; nothing for
        // another note in the bass, such as a 9th.
        std::optional<size_t> InversionOf(_In_ ChordSymbol const& chord)
        {
            if (!chord.Bass.has_value())
            {
                return size_t{ 0 };
            }

            auto const intervals = ChordIntervals(chord.Type);
            auto const above = static_cast<uint8_t>((*chord.Bass % 12 + 12 - chord.Root % 12) % 12);

            for (size_t i = 0; i < intervals.size() && i <= 3; ++i)
            {
                if (intervals[i] % 12 == above)
                {
                    return i;
                }
            }

            return std::nullopt;
        }

        // Darkest to brightest, by the sound of the triad.
        int32_t Brightness(_In_ ChordType type) noexcept
        {
            switch (QualityOf(type))
            {
            case ChordQuality::Diminished: return 0;
            case ChordQuality::Minor: return 1;
            case ChordQuality::Major: return 3;
            case ChordQuality::Augmented: return 4;
            default: return 2;
            }
        }

        // The other quality, by name: the stem of ChordReasonMajor, ChordReasonHalfDiminished and so on.
        std::wstring_view QualityStem(_In_ ChordType type) noexcept
        {
            if (type == ChordType::HalfDiminished)
            {
                return L"HalfDiminished";
            }

            switch (QualityOf(type))
            {
            case ChordQuality::Major: return L"Major";
            case ChordQuality::Minor: return L"Minor";
            case ChordQuality::Diminished: return L"Diminished";
            case ChordQuality::Augmented: return L"Augmented";
            default: return L"OtherQuality";
            }
        }

        // Brighter, Darker or OtherColor, from the chord there now to the suggestion.
        std::wstring_view ColorStem(_In_ ChordSuggestion const& suggestion, _In_ ChordPlace const& place) noexcept
        {
            if (!place.Current.has_value())
            {
                return L"OtherColor";
            }

            auto const before = Brightness(place.Current->Type);
            auto const after = Brightness(suggestion.Chord.Type);
            return after > before ? L"Brighter" : after < before ? L"Darker" : L"OtherColor";
        }

        bool Resolving(_In_ ChordSuggestion const& suggestion) noexcept
        {
            return suggestion.Role.Function == ChordFunction::Tonic;
        }
    }

    _Use_decl_annotations_
    std::wstring_view ChordFunctionKey(ChordFunction function, bool theory) noexcept
    {
        switch (function)
        {
        case ChordFunction::Tonic: return theory ? L"ChordFunctionTonic" : L"ChordFunctionTonicPlain";
        case ChordFunction::Predominant: return theory ? L"ChordFunctionPredominant" : L"ChordFunctionPredominantPlain";
        default: return theory ? L"ChordFunctionDominant" : L"ChordFunctionDominantPlain";
        }
    }

    _Use_decl_annotations_
    std::wstring_view ChordSentenceFunctionKey(ChordRole const& role, bool theory) noexcept
    {
        switch (role.Function)
        {
        case ChordFunction::Tonic:
            return theory ? L"ChordSentenceTonic" : L"ChordSentenceTonicPlain";
        case ChordFunction::Predominant:
            return theory ? (role.Weak ? L"ChordSentenceWeakPredominant" : L"ChordSentencePredominant") : L"ChordSentencePredominantPlain";
        default:
            return theory ? L"ChordSentenceDominant" : L"ChordSentenceDominantPlain";
        }
    }

    _Use_decl_annotations_
    ChordPhrase SuggestionWords(ChordSuggestion const& suggestion, ChordPlace const& place, ChordWording const& wording)
    {
        constexpr std::wstring_view Prefix{ L"ChordReason" };
        auto const theory = wording.Theory;
        auto const& chord = suggestion.Chord;
        auto const related = suggestion.Related;

        switch (suggestion.Reason)
        {
        case SuggestionReason::Opening:
            return Phrase(Prefix, L"Opening", theory);
        case SuggestionReason::CommonTones:
            return Phrase(Prefix, L"CommonTones", theory, { std::to_wstring(suggestion.CommonTones) });
        case SuggestionReason::TwoFive:
            return Phrase(Prefix, L"TwoFive", theory);
        case SuggestionReason::TwoFiveInto:
            return related ? Phrase(Prefix, L"TwoFiveInto", theory, { NameOf(wording, *related) }) : Phrase(Prefix, L"TwoFive", theory);
        case SuggestionReason::Prolongation:
            return related ? Phrase(Prefix, L"Prolongation", theory, { NameOf(wording, *related) }) : Phrase(Prefix, L"SameFunction", theory);
        case SuggestionReason::BackToTonic:
            return Phrase(Prefix, L"BackToTonic", theory);
        case SuggestionReason::Resolves:
            return theory ? Phrase(Prefix, L"Resolves", true, { NameOf(wording, related.value_or(chord)) }) :
                Phrase(Prefix, Resolving(suggestion) ? L"ResolvesHome" : L"Resolves", false);
        case SuggestionReason::LeadingTone:
            return Phrase(Prefix, L"LeadingTone", theory);
        case SuggestionReason::SameFunction:
            return Phrase(Prefix, L"SameFunction", theory);
        case SuggestionReason::Retrogression:
            return Phrase(Prefix, L"Retrogression", theory);
        case SuggestionReason::MovesOn:
            return Phrase(Prefix, L"MovesOn", theory);
        case SuggestionReason::Cadence:
            return Phrase(Prefix, L"Cadence", theory);
        case SuggestionReason::ModalMixture:
            return Phrase(Prefix, L"ModalMixture", theory);
        case SuggestionReason::SecondaryDominant:
            return theory || !related ? Phrase(Prefix, L"SecondaryDominant", theory) :
                Phrase(Prefix, L"LeadsTo", false, { NameOf(wording, *related) });
        case SuggestionReason::TritoneSubstitute:
            return theory || !related ? Phrase(Prefix, L"TritoneSubstitute", theory) :
                Phrase(Prefix, L"SlidesTo", false, { NameOf(wording, *related) });
        case SuggestionReason::ChromaticMediant:
            return Phrase(Prefix, L"ChromaticMediant", theory);
        case SuggestionReason::Suspension:
            return Phrase(Prefix, IsSuspendedSecond(chord.Type) ? L"SuspendedSecond" : L"SuspendedFourth", theory);
        case SuggestionReason::Extension:
            return Phrase(Prefix, L"Extension", theory);
        case SuggestionReason::Triad:
            return Phrase(Prefix, L"Triad", theory);
        case SuggestionReason::Seventh:
            return Phrase(Prefix, L"Seventh", theory);
        case SuggestionReason::Inversion:
        {
            auto const bass = NoteOf(wording, chord.Bass.value_or(chord.Root));
            auto const inversion = InversionOf(chord);

            if (!theory || !inversion)
            {
                return Phrase(Prefix, L"InTheBass", theory, { bass });
            }

            constexpr std::wstring_view Stems[]{ L"RootPosition", L"FirstInversion", L"SecondInversion", L"ThirdInversion" };
            return Phrase(Prefix, Stems[std::min<size_t>(*inversion, std::size(Stems) - 1)], true);
        }
        case SuggestionReason::OtherQuality:
            return theory ? Phrase(Prefix, QualityStem(chord.Type), true) : Phrase(Prefix, ColorStem(suggestion, place), false);
        default:
            return {};
        }
    }

    _Use_decl_annotations_
    ChordPhrase SuggestionSentence(ChordSuggestion const& suggestion, ChordPlace const& place, ChordWording const& wording)
    {
        constexpr std::wstring_view Prefix{ L"ChordWhy" };
        auto const theory = wording.Theory;
        auto const& chord = suggestion.Chord;
        auto const related = suggestion.Related;
        auto const previous = place.Previous;

        // The reasons that name the chord before. Without one, the chord is a place to start.
        auto const afterPrevious = [&](std::wstring_view stem, std::vector<std::wstring> values = {})
        {
            if (!previous)
            {
                return Phrase(Prefix, L"Opening", theory);
            }

            values.push_back(NameOf(wording, *previous));
            return Phrase(Prefix, stem, theory, std::move(values));
        };

        switch (suggestion.Reason)
        {
        case SuggestionReason::Opening:
            return Phrase(Prefix, L"Opening", theory);
        case SuggestionReason::CommonTones:
            return afterPrevious(L"CommonTones", { std::to_wstring(suggestion.CommonTones) });
        case SuggestionReason::TwoFive:
            return afterPrevious(L"TwoFive");
        case SuggestionReason::TwoFiveInto:
            return related ? Phrase(Prefix, L"TwoFiveInto", theory, { NameOf(wording, *related) }) : afterPrevious(L"TwoFive");
        case SuggestionReason::Prolongation:
            return related ? Phrase(Prefix, L"Prolongation", theory, { NameOf(wording, *related) }) : afterPrevious(L"SameFunction");
        case SuggestionReason::BackToTonic:
            return Phrase(Prefix, L"BackToTonic", theory);
        case SuggestionReason::Resolves:
            return afterPrevious(!theory && Resolving(suggestion) ? L"ResolvesHome" : L"Resolves");
        case SuggestionReason::LeadingTone:
            return Phrase(Prefix, L"LeadingTone", theory);
        case SuggestionReason::SameFunction:
            return afterPrevious(L"SameFunction");
        case SuggestionReason::Retrogression:
            return afterPrevious(L"Retrogression");
        case SuggestionReason::MovesOn:
            return afterPrevious(L"MovesOn");
        case SuggestionReason::Cadence:
            return Phrase(Prefix, L"Cadence", theory);
        case SuggestionReason::ModalMixture:
            return Phrase(Prefix, L"ModalMixture", theory);
        case SuggestionReason::SecondaryDominant:
            return related ? Phrase(Prefix, L"SecondaryDominant", theory, { NameOf(wording, *related) }) : Phrase(Prefix, L"SecondaryDominantAlone", theory);
        case SuggestionReason::TritoneSubstitute:
            return related ? Phrase(Prefix, L"TritoneSubstitute", theory, { NameOf(wording, *related) }) : Phrase(Prefix, L"TritoneSubstituteAlone", theory);
        case SuggestionReason::ChromaticMediant:
            return Phrase(Prefix, L"ChromaticMediant", theory);
        case SuggestionReason::Suspension:
            return Phrase(Prefix, IsSuspendedSecond(chord.Type) ? L"SuspendedSecond" : L"SuspendedFourth", theory);
        case SuggestionReason::Extension:
            return Phrase(Prefix, L"Extension", theory);
        case SuggestionReason::Triad:
            return Phrase(Prefix, L"Triad", theory);
        case SuggestionReason::Seventh:
            return Phrase(Prefix, L"Seventh", theory);
        case SuggestionReason::Inversion:
            return Phrase(Prefix, chord.Bass ? L"Inversion" : L"RootPosition", theory, { NoteOf(wording, chord.Bass.value_or(chord.Root)) });
        case SuggestionReason::OtherQuality:
            return Phrase(Prefix, ColorStem(suggestion, place), theory);
        default:
            return {};
        }
    }

    _Use_decl_annotations_
    std::wstring_view ProgressionNameKey(ProgressionId id) noexcept
    {
        // In ProgressionId order.
        constexpr std::wstring_view Keys[]{
            L"ProgressionPopOneFiveSixFour", L"ProgressionPopSixFourOneFive", L"ProgressionPopFifties",
            L"ProgressionJazzTwoFiveOne", L"ProgressionJazzTurnaround",
            L"ProgressionTwelveBarBlues", L"ProgressionTwelveBarBluesSevenths",
            L"ProgressionMinorFall", L"ProgressionMinorOneFourFive", L"ProgressionAndalusian",
            L"ProgressionCanon", L"ProgressionCircleOfFifths",
        };

        static_assert(std::size(Keys) == ProgressionCount);

        auto const index = static_cast<size_t>(id);
        return index < std::size(Keys) ? Keys[index] : Keys[0];
    }

    _Use_decl_annotations_
    std::wstring_view ProgressionGroupKey(ProgressionGroup group) noexcept
    {
        switch (group)
        {
        case ProgressionGroup::Jazz: return L"ProgressionGroupJazz";
        case ProgressionGroup::Blues: return L"ProgressionGroupBlues";
        case ProgressionGroup::Minor: return L"ProgressionGroupMinor";
        case ProgressionGroup::Classical: return L"ProgressionGroupClassical";
        default: return L"ProgressionGroupPop";
        }
    }
}
