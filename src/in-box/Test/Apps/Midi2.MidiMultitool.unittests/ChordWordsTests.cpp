// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Checked against the Chords window design (Sequencer comp 14): editing Dm7 after Am, with G7 after
// it, in C major.

#include "ChordWordsTests.h"

#include <optional>
#include <string>
#include <vector>

#include "ChordWords.h"

using namespace midiapp;

namespace
{
    constexpr uint8_t C = 0;
    constexpr uint8_t D = 2;
    constexpr uint8_t E = 4;
    constexpr uint8_t F = 5;
    constexpr uint8_t G = 7;
    constexpr uint8_t A = 9;

    MusicKey const CMajor{ C, ScaleKind::Major };

    ChordSymbol Chord(uint8_t root, ChordType type, std::optional<uint8_t> bass = std::nullopt)
    {
        return ChordSymbol{ root, type, bass };
    }

    ChordWording Wording(bool theory)
    {
        ChordWording wording{};
        wording.Theory = theory;
        wording.ChordName = [](ChordSymbol const& chord) { return ChordName(chord, &CMajor); };
        wording.NoteName = [](uint8_t pitchClass) { return ChordName(ChordSymbol{ pitchClass, ChordType::Major }, &CMajor); };
        return wording;
    }

    ChordPlace DesignPlace()
    {
        ChordPlace place{};
        place.Key = CMajor;
        place.Previous = Chord(A, ChordType::Minor);
        place.Next = Chord(G, ChordType::Seventh);
        place.Current = Chord(D, ChordType::Minor7);
        place.Sevenths = true;
        return place;
    }

    ChordSuggestion Suggestion(ChordSymbol const& chord, SuggestionReason reason)
    {
        ChordSuggestion suggestion{};
        suggestion.Chord = chord;
        suggestion.Reason = reason;
        suggestion.Role = FunctionOf(chord, CMajor);
        return suggestion;
    }

    void VerifyPhrase(std::wstring const& key, std::vector<std::wstring> const& values, ChordPhrase const& phrase)
    {
        VERIFY_ARE_EQUAL(key, phrase.Key);
        VERIFY_ARE_EQUAL(values.size(), phrase.Values.size());

        for (size_t i = 0; i < values.size() && i < phrase.Values.size(); ++i)
        {
            VERIFY_ARE_EQUAL(values[i], phrase.Values[i]);
        }
    }
}

void ChordWordsTests::CardsNameTheChordsAroundThem()
{
    auto const place = DesignPlace();
    auto const rows = SuggestChords(place);
    auto const theory = Wording(true);
    auto const plain = Wording(false);

    VERIFY_IS_TRUE(rows.Expected.size() >= 2);
    VERIFY_IS_TRUE(rows.Colorful.size() >= 3);
    VERIFY_IS_TRUE(rows.Bold.size() >= 3);

    // Fmaj7: 3 common tones with Am.
    VerifyPhrase(L"ChordReasonCommonTones", { L"3" }, SuggestionWords(rows.Expected[0], place, theory));
    VerifyPhrase(L"ChordReasonCommonTonesPlain", { L"3" }, SuggestionWords(rows.Expected[0], place, plain));
    VerifyPhrase(L"ChordWhyCommonTones", { L"3", L"Am" }, SuggestionSentence(rows.Expected[0], place, theory));

    // Dm7: ii–V into the G7 after it.
    VerifyPhrase(L"ChordReasonTwoFiveInto", { L"G7" }, SuggestionWords(rows.Expected[1], place, theory));
    VerifyPhrase(L"ChordReasonTwoFiveIntoPlain", { L"G7" }, SuggestionWords(rows.Expected[1], place, plain));

    // C7 leads to F; A♭7 slides to G7. Theory terms name the device, plain words the chord.
    VerifyPhrase(L"ChordReasonSecondaryDominant", {}, SuggestionWords(rows.Colorful[2], place, theory));
    VerifyPhrase(L"ChordReasonLeadsToPlain", { L"F" }, SuggestionWords(rows.Colorful[2], place, plain));
    VerifyPhrase(L"ChordWhySecondaryDominant", { L"F" }, SuggestionSentence(rows.Colorful[2], place, theory));
    VerifyPhrase(L"ChordReasonSlidesToPlain", { L"G7" }, SuggestionWords(rows.Bold[2], place, plain));

    // A reason with no chord to name says it another way.
    auto alone = rows.Bold[2];
    alone.Related.reset();
    VerifyPhrase(L"ChordReasonTritoneSubstitutePlain", {}, SuggestionWords(alone, place, plain));
    VerifyPhrase(L"ChordWhyTritoneSubstituteAlone", {}, SuggestionSentence(alone, place, theory));

    // No reason, no words.
    VERIFY_IS_TRUE(SuggestionWords(ChordSuggestion{}, place, theory).Key.empty());
}

void ChordWordsTests::InversionsByTheirName()
{
    auto const place = DesignPlace();
    auto const rows = SuggestChords(place);
    auto const theory = Wording(true);
    auto const plain = Wording(false);

    // Dm7/F, from the design's Variations.
    VERIFY_IS_TRUE(rows.Variations.size() >= 4);
    VerifyPhrase(L"ChordReasonFirstInversion", {}, SuggestionWords(rows.Variations[3], place, theory));
    VerifyPhrase(L"ChordReasonInTheBassPlain", { L"F" }, SuggestionWords(rows.Variations[3], place, plain));
    VerifyPhrase(L"ChordWhyInversion", { L"F" }, SuggestionSentence(rows.Variations[3], place, theory));

    VerifyPhrase(L"ChordReasonSecondInversion", {}, SuggestionWords(Suggestion(Chord(D, ChordType::Minor7, A), SuggestionReason::Inversion), place, theory));
    VerifyPhrase(L"ChordReasonThirdInversion", {}, SuggestionWords(Suggestion(Chord(D, ChordType::Minor7, C), SuggestionReason::Inversion), place, theory));

    // A 9th in the bass has no inversion's name.
    VerifyPhrase(L"ChordReasonInTheBass", { L"E" }, SuggestionWords(Suggestion(Chord(D, ChordType::Minor9, E), SuggestionReason::Inversion), place, theory));

    // Back to root position, from a slash chord.
    auto slash = place;
    slash.Current = Chord(D, ChordType::Minor7, F);
    auto const root = Suggestion(Chord(D, ChordType::Minor7), SuggestionReason::Inversion);
    VerifyPhrase(L"ChordReasonRootPosition", {}, SuggestionWords(root, slash, theory));
    VerifyPhrase(L"ChordReasonInTheBassPlain", { L"D" }, SuggestionWords(root, slash, plain));
    VerifyPhrase(L"ChordWhyRootPositionPlain", { L"D" }, SuggestionSentence(root, slash, plain));
}

void ChordWordsTests::OtherQualityIsBrighterOrDarker()
{
    auto const place = DesignPlace();
    auto const rows = SuggestChords(place);
    auto const theory = Wording(true);
    auto const plain = Wording(false);

    // Dm7 to Dm7♭5.
    VERIFY_IS_TRUE(rows.Variations.size() >= 5);
    VerifyPhrase(L"ChordReasonHalfDiminished", {}, SuggestionWords(rows.Variations[4], place, theory));
    VerifyPhrase(L"ChordReasonDarkerPlain", {}, SuggestionWords(rows.Variations[4], place, plain));
    VerifyPhrase(L"ChordWhyDarker", {}, SuggestionSentence(rows.Variations[4], place, theory));

    // Dm to D.
    auto minor = place;
    minor.Current = Chord(D, ChordType::Minor);
    auto const major = Suggestion(Chord(D, ChordType::Major), SuggestionReason::OtherQuality);
    VerifyPhrase(L"ChordReasonMajor", {}, SuggestionWords(major, minor, theory));
    VerifyPhrase(L"ChordReasonBrighterPlain", {}, SuggestionWords(major, minor, plain));

    // Cdim7 to Cm7♭5 stays diminished.
    auto diminished = place;
    diminished.Current = Chord(C, ChordType::Diminished7);
    VerifyPhrase(L"ChordReasonOtherColorPlain", {}, SuggestionWords(Suggestion(Chord(C, ChordType::HalfDiminished), SuggestionReason::OtherQuality), diminished, plain));
}

void ChordWordsTests::SentencesWithNoChordBefore()
{
    auto const theory = Wording(true);
    auto const plain = Wording(false);

    // At the start of a song, a reason about the chord before becomes a place to start.
    ChordPlace start{};
    start.Key = CMajor;
    VerifyPhrase(L"ChordWhyOpening", {}, SuggestionSentence(Suggestion(Chord(F, ChordType::Major), SuggestionReason::MovesOn), start, theory));
    VerifyPhrase(L"ChordWhyOpeningPlain", {}, SuggestionSentence(Suggestion(Chord(F, ChordType::Major), SuggestionReason::CommonTones), start, plain));

    // After G7, C resolves it: in plain words, it pulls home.
    ChordPlace afterG7{};
    afterG7.Key = CMajor;
    afterG7.Previous = Chord(G, ChordType::Seventh);
    auto const expected = SuggestChords(afterG7).Expected;
    VERIFY_IS_FALSE(expected.empty());
    VERIFY_ARE_EQUAL(static_cast<int>(SuggestionReason::Resolves), static_cast<int>(expected.front().Reason));
    VerifyPhrase(L"ChordReasonResolves", { L"C" }, SuggestionWords(expected.front(), afterG7, theory));
    VerifyPhrase(L"ChordReasonResolvesHomePlain", {}, SuggestionWords(expected.front(), afterG7, plain));
    VerifyPhrase(L"ChordWhyResolvesHomePlain", { L"G7" }, SuggestionSentence(expected.front(), afterG7, plain));
    VerifyPhrase(L"ChordWhyResolves", { L"G7" }, SuggestionSentence(expected.front(), afterG7, theory));
}

void ChordWordsTests::FunctionWords()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"ChordFunctionTonic" }, std::wstring{ ChordFunctionKey(ChordFunction::Tonic, true) });
    VERIFY_ARE_EQUAL(std::wstring{ L"ChordFunctionDominantPlain" }, std::wstring{ ChordFunctionKey(ChordFunction::Dominant, false) });

    // "Weak predominant" only in a sentence, and only with theory terms.
    VERIFY_ARE_EQUAL(std::wstring{ L"ChordSentenceWeakPredominant" }, std::wstring{ ChordSentenceFunctionKey(ChordRole{ ChordFunction::Predominant, true }, true) });
    VERIFY_ARE_EQUAL(std::wstring{ L"ChordSentencePredominant" }, std::wstring{ ChordSentenceFunctionKey(ChordRole{ ChordFunction::Predominant, false }, true) });
    VERIFY_ARE_EQUAL(std::wstring{ L"ChordSentencePredominantPlain" }, std::wstring{ ChordSentenceFunctionKey(ChordRole{ ChordFunction::Predominant, true }, false) });
}
