// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The suggestion rows are checked against the Chords window design (Sequencer comp 14): editing
// Dm7 after Am, with G7 after it, in C major.

#include "ChordSuggestTests.h"

#include <optional>
#include <string>
#include <vector>

#include "ChordSuggest.h"

using namespace midiapp;

namespace
{
    constexpr uint8_t C = 0;
    constexpr uint8_t CSharp = 1;
    constexpr uint8_t D = 2;
    constexpr uint8_t EFlat = 3;
    constexpr uint8_t E = 4;
    constexpr uint8_t F = 5;
    constexpr uint8_t FSharp = 6;
    constexpr uint8_t G = 7;
    constexpr uint8_t GSharp = 8;
    constexpr uint8_t A = 9;
    constexpr uint8_t BFlat = 10;
    constexpr uint8_t B = 11;

    MusicKey const CMajor{ C, ScaleKind::Major };
    MusicKey const AMinor{ A, ScaleKind::NaturalMinor };

    ChordSymbol Chord(uint8_t root, ChordType type, std::optional<uint8_t> bass = std::nullopt)
    {
        return ChordSymbol{ root, type, bass };
    }

    // "Fmaj7 Dm7 G7" style, for readable failures.
    std::wstring Names(std::vector<ChordSuggestion> const& list, MusicKey const& key)
    {
        std::wstring text{};

        for (auto const& suggestion : list)
        {
            if (!text.empty())
            {
                text += L' ';
            }

            text += ChordName(suggestion.Chord, &key);
        }

        return text;
    }

    void VerifyReasons(std::vector<ChordSuggestion> const& list, std::vector<SuggestionReason> const& reasons)
    {
        VERIFY_ARE_EQUAL(reasons.size(), list.size());

        for (size_t i = 0; i < list.size() && i < reasons.size(); ++i)
        {
            VERIFY_ARE_EQUAL(static_cast<int>(reasons[i]), static_cast<int>(list[i].Reason));
        }
    }

    void VerifyRole(ChordSymbol const& chord, MusicKey const& key, ChordFunction function, bool weak)
    {
        auto const role = FunctionOf(chord, key);
        VERIFY_ARE_EQUAL(static_cast<int>(function), static_cast<int>(role.Function));
        VERIFY_ARE_EQUAL(weak, role.Weak);
    }

    constexpr auto Tonic = ChordFunction::Tonic;
    constexpr auto Predominant = ChordFunction::Predominant;
    constexpr auto Dominant = ChordFunction::Dominant;
}

void ChordSuggestTests::FunctionsFollowScaleDegrees()
{
    // C major: C tonic; Dm and F strong predominants; Em and Am weak ones; G and B° dominants.
    // The key's seventh chords do the same jobs.
    struct Job
    {
        ChordFunction Function;
        bool Weak;
    };
    Job const major[]{ { Tonic, false }, { Predominant, false }, { Predominant, true }, { Predominant, false }, { Dominant, false }, { Predominant, true }, { Dominant, false } };

    for (auto const sevenths : { false, true })
    {
        auto const chords = ChordsInKey(CMajor, sevenths);
        VERIFY_ARE_EQUAL(size_t{ 7 }, chords.size());

        for (size_t i = 0; i < chords.size(); ++i)
        {
            VerifyRole(chords[i], CMajor, major[i].Function, major[i].Weak);
        }
    }

    // A minor: Am tonic; B° and Dm strong predominants; C, F and G weak ones; Em, E and E7 dominants.
    Job const minor[]{ { Tonic, false }, { Predominant, false }, { Predominant, true }, { Predominant, false }, { Dominant, false }, { Predominant, true }, { Predominant, true } };
    auto const chords = ChordsInKey(AMinor, false);
    VERIFY_ARE_EQUAL(size_t{ 7 }, chords.size());

    for (size_t i = 0; i < chords.size(); ++i)
    {
        VerifyRole(chords[i], AMinor, minor[i].Function, minor[i].Weak);
    }

    VerifyRole(Chord(E, ChordType::Major), AMinor, Dominant, false);
    VerifyRole(Chord(E, ChordType::Seventh), AMinor, Dominant, false);
}

void ChordSuggestTests::ChordsFromOutsideTheKeyDoTheirJob()
{
    // Secondary dominants, tritone substitutes and leading-tone chords lead to another chord.
    VerifyRole(Chord(D, ChordType::Seventh), CMajor, Dominant, false);
    VerifyRole(Chord(D, ChordType::Major), CMajor, Dominant, false);
    VerifyRole(Chord(E, ChordType::Major), CMajor, Dominant, false);
    VerifyRole(Chord(C, ChordType::Seventh), CMajor, Dominant, false);
    VerifyRole(Chord(GSharp, ChordType::Seventh), CMajor, Dominant, false);
    VerifyRole(Chord(CSharp, ChordType::Seventh), CMajor, Dominant, false);
    VerifyRole(Chord(CSharp, ChordType::Diminished7), CMajor, Dominant, false);
    VerifyRole(Chord(FSharp, ChordType::Diminished), CMajor, Dominant, false);
    VerifyRole(Chord(GSharp, ChordType::Diminished), AMinor, Dominant, false);

    // Borrowed chords move away.
    VerifyRole(Chord(F, ChordType::Minor), CMajor, Predominant, false);
    VerifyRole(Chord(BFlat, ChordType::Major), CMajor, Predominant, true);
    VerifyRole(Chord(GSharp, ChordType::Major), CMajor, Predominant, true);
    VerifyRole(Chord(EFlat, ChordType::Major), CMajor, Predominant, true);
    VerifyRole(Chord(CSharp, ChordType::Major), CMajor, Predominant, false);
    VerifyRole(Chord(D, ChordType::HalfDiminished), CMajor, Predominant, false);
    VerifyRole(Chord(D, ChordType::Major), AMinor, Predominant, false);
    VerifyRole(Chord(BFlat, ChordType::Major), AMinor, Predominant, false);

    // A chord on the tonic is the tonic, whatever its kind, unless it leads somewhere else.
    VerifyRole(Chord(C, ChordType::Minor), CMajor, Tonic, false);
    VerifyRole(Chord(A, ChordType::Major), AMinor, Tonic, false);
}

void ChordSuggestTests::CommonTonesCountTheBass()
{
    VERIFY_ARE_EQUAL(uint8_t{ 3 }, CommonTones(Chord(A, ChordType::Minor), Chord(F, ChordType::Major7)));
    VERIFY_IS_TRUE((CommonToneNotes(Chord(A, ChordType::Minor, C), Chord(F, ChordType::Major7)) == std::vector<uint8_t>{ A, C, E }));
    VERIFY_IS_TRUE((CommonToneNotes(Chord(C, ChordType::Major), Chord(A, ChordType::Minor, G)) == std::vector<uint8_t>{ C, E, G }));
    VERIFY_ARE_EQUAL(uint8_t{ 1 }, CommonTones(Chord(G, ChordType::Seventh), Chord(C, ChordType::Major)));
    VERIFY_ARE_EQUAL(uint8_t{ 3 }, CommonTones(Chord(C, ChordType::Major), Chord(A, ChordType::Minor, G)));
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, CommonTones(Chord(C, ChordType::Major), Chord(FSharp, ChordType::Major)));
}

void ChordSuggestTests::EachRowMatchesTheDesign()
{
    ChordPlace place{};
    place.Key = CMajor;
    place.Previous = Chord(A, ChordType::Minor);
    place.Next = Chord(G, ChordType::Seventh);
    place.Current = Chord(D, ChordType::Minor7);
    place.Sevenths = true;

    auto const rows = SuggestChords(place);

    VERIFY_ARE_EQUAL(std::wstring{ L"Fmaj7 Dm7 G7 Cmaj7" }, Names(rows.Expected, CMajor));
    VerifyReasons(rows.Expected, { SuggestionReason::CommonTones, SuggestionReason::TwoFiveInto, SuggestionReason::Prolongation, SuggestionReason::BackToTonic });
    VERIFY_ARE_EQUAL(uint8_t{ 3 }, rows.Expected[0].CommonTones);
    VERIFY_IS_TRUE(rows.Expected[1].Related == place.Next);
    VERIFY_IS_TRUE(rows.Expected[2].Related == place.Next);
    VERIFY_IS_TRUE((rows.Expected[3].Role == ChordRole{ Tonic, false }));
    VERIFY_IS_TRUE((rows.Expected[2].Role == ChordRole{ Dominant, false }));

    for (auto const& suggestion : rows.Expected)
    {
        VERIFY_IS_FALSE(suggestion.Borrowed);
    }

    VERIFY_ARE_EQUAL(std::wstring{ L"Fm B\u266D C7 Gsus4" }, Names(rows.Colorful, CMajor));
    VerifyReasons(rows.Colorful, { SuggestionReason::ModalMixture, SuggestionReason::ModalMixture, SuggestionReason::SecondaryDominant, SuggestionReason::Suspension });
    VERIFY_IS_TRUE(rows.Colorful[2].Related == Chord(F, ChordType::Major));
    VERIFY_IS_TRUE(rows.Colorful[2].Borrowed);
    VERIFY_IS_FALSE(rows.Colorful[3].Borrowed);
    VERIFY_IS_TRUE((rows.Colorful[2].Role == ChordRole{ Dominant, false }));

    VERIFY_ARE_EQUAL(std::wstring{ L"A\u266D D7 A\u266D7 E\u266D" }, Names(rows.Bold, CMajor));
    VerifyReasons(rows.Bold, { SuggestionReason::ModalMixture, SuggestionReason::SecondaryDominant, SuggestionReason::TritoneSubstitute, SuggestionReason::ChromaticMediant });
    VERIFY_IS_TRUE(rows.Bold[1].Related == place.Next);
    VERIFY_IS_TRUE(rows.Bold[2].Related == place.Next);
    VERIFY_IS_TRUE((rows.Bold[2].Role == ChordRole{ Dominant, false }));
    VERIFY_IS_TRUE((rows.Bold[3].Role == ChordRole{ Predominant, true }));

    VERIFY_ARE_EQUAL(std::wstring{ L"Dm9 Dm Dsus2 Dm7/F Dm7\u266D5" }, Names(rows.Variations, CMajor));
    VerifyReasons(rows.Variations, { SuggestionReason::Extension, SuggestionReason::Triad, SuggestionReason::Suspension, SuggestionReason::Inversion, SuggestionReason::OtherQuality });

    for (size_t i = 0; i < rows.Variations.size(); ++i)
    {
        VERIFY_ARE_EQUAL(i == 4, rows.Variations[i].Borrowed);
    }
}

void ChordSuggestTests::ReasonsAfterTheTwoChord()
{
    ChordPlace place{};
    place.Key = CMajor;
    place.Previous = Chord(D, ChordType::Minor);

    auto const rows = SuggestChords(place);
    VERIFY_ARE_EQUAL(std::wstring{ L"G Bdim F C Am" }, Names(rows.Expected, CMajor));
    VerifyReasons(rows.Expected, { SuggestionReason::TwoFive, SuggestionReason::LeadingTone, SuggestionReason::SameFunction, SuggestionReason::BackToTonic, SuggestionReason::Retrogression });
    VERIFY_IS_TRUE(rows.Variations.empty());
}

void ChordSuggestTests::DominantsResolveAndPhrasesEndWithACadence()
{
    auto const afterV7 = ExpectedChords(Chord(G, ChordType::Seventh), CMajor, -1);
    VERIFY_IS_FALSE(afterV7.empty());
    VERIFY_IS_TRUE(afterV7[0].Chord == Chord(C, ChordType::Major));
    VERIFY_ARE_EQUAL(static_cast<int>(SuggestionReason::Resolves), static_cast<int>(afterV7[0].Reason));
    VERIFY_IS_TRUE(afterV7[0].Related == Chord(C, ChordType::Major));

    auto const minor = ExpectedChords(Chord(E, ChordType::Seventh), AMinor, -1);
    VERIFY_IS_FALSE(minor.empty());
    VERIFY_IS_TRUE(minor[0].Chord == Chord(A, ChordType::Minor));
    VERIFY_ARE_EQUAL(static_cast<int>(SuggestionReason::Resolves), static_cast<int>(minor[0].Reason));

    // The last bar of a four-bar phrase: V, then I, to end it.
    auto const phraseEnd = ExpectedChords(Chord(A, ChordType::Minor), CMajor, 3);
    VERIFY_IS_TRUE(phraseEnd.size() >= 2);
    VERIFY_IS_TRUE(phraseEnd[0].Chord == Chord(G, ChordType::Major));
    VERIFY_IS_TRUE(phraseEnd[1].Chord == Chord(C, ChordType::Major));
    VERIFY_ARE_EQUAL(static_cast<int>(SuggestionReason::Cadence), static_cast<int>(phraseEnd[0].Reason));
    VERIFY_ARE_EQUAL(static_cast<int>(SuggestionReason::Cadence), static_cast<int>(phraseEnd[1].Reason));

    // With nothing before, places to start.
    for (auto const& suggestion : ExpectedChords(std::nullopt, CMajor, -1))
    {
        VERIFY_ARE_EQUAL(static_cast<int>(SuggestionReason::Opening), static_cast<int>(suggestion.Reason));
        VERIFY_ARE_EQUAL(uint8_t{ 0 }, suggestion.CommonTones);
    }
}

void ChordSuggestTests::SeventhsNeverRepeatTheChordBefore()
{
    // Am is a likely chord after Am7 as a triad, and it's Am7 once it's a seventh chord.
    auto const previous = Chord(A, ChordType::Minor7);
    VERIFY_ARE_EQUAL(std::wstring{ L"F Dm G C Am" }, Names(ExpectedChords(previous, CMajor, -1), CMajor));

    ChordPlace place{};
    place.Key = CMajor;
    place.Previous = previous;
    place.Sevenths = true;
    VERIFY_ARE_EQUAL(std::wstring{ L"Fmaj7 Dm7 G7 Cmaj7" }, Names(SuggestChords(place).Expected, CMajor));

    // The major V of a minor key becomes its V7: after B7 in A minor, E resolves the secondary
    // dominant, and the key's V7 that would come next is the same chord.
    ChordPlace minor{};
    minor.Key = AMinor;
    minor.Previous = Chord(B, ChordType::Seventh);
    minor.Sevenths = true;
    VERIFY_ARE_EQUAL(std::wstring{ L"E7 Em7 Am7 Dm7" }, Names(SuggestChords(minor).Expected, AMinor));
}

void ChordSuggestTests::BoldWithNoChordAfterLeadsHome()
{
    ChordPlace place{};
    place.Key = CMajor;
    place.Previous = Chord(A, ChordType::Minor);

    auto const major = SuggestChords(place).Bold;
    VERIFY_ARE_EQUAL(std::wstring{ L"A\u266D D\u266D7 E\u266D E" }, Names(major, CMajor));
    VerifyReasons(major, { SuggestionReason::ModalMixture, SuggestionReason::TritoneSubstitute, SuggestionReason::ChromaticMediant, SuggestionReason::ChromaticMediant });
    VERIFY_IS_TRUE(major[1].Related == Chord(C, ChordType::Major));

    // A minor key borrows the major tonic, and its mediants are minor chords.
    ChordPlace minorPlace{};
    minorPlace.Key = AMinor;

    auto const minor = SuggestChords(minorPlace).Bold;
    VERIFY_ARE_EQUAL(std::wstring{ L"A B\u266D7 Cm Fm" }, Names(minor, AMinor));
    VERIFY_IS_TRUE(minor[1].Related == Chord(A, ChordType::Minor));
}

void ChordSuggestTests::VariationsOfATriadAndASlashChord()
{
    ChordPlace place{};
    place.Key = CMajor;
    place.Current = Chord(C, ChordType::Major);
    VERIFY_ARE_EQUAL(std::wstring{ L"Cadd9 Cmaj7 Csus4 C/E Cm" }, Names(SuggestChords(place).Variations, CMajor));

    // A slash chord's inversion goes back to root position.
    place.Current = Chord(C, ChordType::Major, E);
    VERIFY_ARE_EQUAL(std::wstring{ L"Cadd9 Cmaj7 Csus4 C Cm" }, Names(SuggestChords(place).Variations, CMajor));

    // A chord from outside the key gets the usual seventh for its sound, not the key's.
    place.Current = Chord(D, ChordType::Major);
    auto const outside = SuggestChords(place).Variations;
    VERIFY_IS_TRUE(outside.size() >= 2);
    VERIFY_IS_TRUE(outside[1].Chord == Chord(D, ChordType::Seventh));
    VERIFY_ARE_EQUAL(static_cast<int>(SuggestionReason::Seventh), static_cast<int>(outside[1].Reason));
}

void ChordSuggestTests::ProgressionsThatFitTheChordsSoFar()
{
    // C – Am – Dm7 so far fits the jazz turnaround, and G7 is next.
    std::vector<ChordSymbol> const turnaround{ Chord(C, ChordType::Major), Chord(A, ChordType::Minor), Chord(D, ChordType::Minor7) };
    auto const fits = ProgressionsThatFit(turnaround, CMajor);
    VERIFY_IS_FALSE(fits.empty());
    VERIFY_ARE_EQUAL(static_cast<int>(ProgressionId::JazzTurnaround), static_cast<int>(fits[0].Id));
    VERIFY_ARE_EQUAL(size_t{ 3 }, fits[0].Matched);
    VERIFY_IS_TRUE(fits[0].Next.Chord == Chord(G, ChordType::Seventh));

    // Two chords are enough for a three-chord progression.
    std::vector<ChordSymbol> const twoFive{ Chord(D, ChordType::Minor7), Chord(G, ChordType::Seventh) };
    auto const jazz = ProgressionsThatFit(twoFive, CMajor);
    VERIFY_IS_FALSE(jazz.empty());
    VERIFY_ARE_EQUAL(static_cast<int>(ProgressionId::JazzTwoFiveOne), static_cast<int>(jazz[0].Id));
    VERIFY_IS_TRUE(jazz[0].Next.Chord == Chord(C, ChordType::Major7));

    // It's the last chords that count, so a loop keeps fitting.
    std::vector<ChordSymbol> const loop{ Chord(C, ChordType::Major), Chord(G, ChordType::Major), Chord(A, ChordType::Minor), Chord(F, ChordType::Major),
        Chord(C, ChordType::Major), Chord(G, ChordType::Major), Chord(A, ChordType::Minor) };
    auto const pop = ProgressionsThatFit(loop, CMajor);
    VERIFY_IS_FALSE(pop.empty());
    VERIFY_ARE_EQUAL(static_cast<int>(ProgressionId::PopOneFiveSixFour), static_cast<int>(pop[0].Id));
    VERIFY_IS_TRUE(pop[0].Next.Chord == Chord(F, ChordType::Major));

    // Two chords aren't enough for a four-chord progression.
    std::vector<ChordSymbol> const tooFew{ Chord(C, ChordType::Major), Chord(G, ChordType::Major) };
    VERIFY_IS_TRUE(ProgressionsThatFit(tooFew, CMajor).empty());

    // Progression chords carry their jobs: ii7, V7, Imaj7.
    auto const chords = ProgressionChords(ProgressionId::JazzTwoFiveOne, CMajor);
    VERIFY_ARE_EQUAL(size_t{ 3 }, chords.size());
    VERIFY_IS_TRUE((chords[0].Role == ChordRole{ Predominant, false }));
    VERIFY_IS_TRUE((chords[1].Role == ChordRole{ Dominant, false }));
    VERIFY_IS_TRUE((chords[2].Role == ChordRole{ Tonic, false }));
}

void ChordSuggestTests::CirclePlacesGoByFifths()
{
    VERIFY_IS_TRUE(ChordAtPlace({ 0, CircleRing::Major }) == Chord(C, ChordType::Major));
    VERIFY_IS_TRUE(ChordAtPlace({ 1, CircleRing::Major }) == Chord(G, ChordType::Major));
    VERIFY_IS_TRUE(ChordAtPlace({ 11, CircleRing::Major }) == Chord(F, ChordType::Major));
    VERIFY_IS_TRUE(ChordAtPlace({ 6, CircleRing::Major }) == Chord(FSharp, ChordType::Major));
    VERIFY_IS_TRUE(ChordAtPlace({ 0, CircleRing::Minor }) == Chord(A, ChordType::Minor));
    VERIFY_IS_TRUE(ChordAtPlace({ 11, CircleRing::Minor }) == Chord(D, ChordType::Minor));
    VERIFY_IS_TRUE(ChordAtPlace({ 0, CircleRing::Diminished }) == Chord(B, ChordType::Diminished));
    VERIFY_IS_TRUE(ChordAtPlace({ 1, CircleRing::Diminished }) == Chord(FSharp, ChordType::Diminished));

    // Every place leads back to itself.
    for (auto const ring : { CircleRing::Major, CircleRing::Minor, CircleRing::Diminished })
    {
        for (int32_t position = 0; position < 12; ++position)
        {
            CirclePlace const place{ position, ring };
            VERIFY_IS_TRUE(PlaceOfChord(ChordAtPlace(place)) == place);
        }
    }

    // A chord goes where its triad is.
    VERIFY_IS_TRUE((PlaceOfChord(Chord(G, ChordType::Seventh)) == CirclePlace{ 1, CircleRing::Major }));
    VERIFY_IS_TRUE((PlaceOfChord(Chord(D, ChordType::Minor7, F)) == CirclePlace{ 11, CircleRing::Minor }));
    VERIFY_IS_TRUE((PlaceOfChord(Chord(B, ChordType::HalfDiminished)) == CirclePlace{ 0, CircleRing::Diminished }));
    VERIFY_IS_TRUE((PlaceOfChord(Chord(G, ChordType::Sus4)) == CirclePlace{ 1, CircleRing::Major }));
    VERIFY_IS_TRUE((PlaceOfChord(Chord(EFlat, ChordType::Major)) == CirclePlace{ 9, CircleRing::Major }));
}
