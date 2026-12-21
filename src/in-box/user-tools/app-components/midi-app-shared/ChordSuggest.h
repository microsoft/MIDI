// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Help picking chords: what each chord does in its key, what could come next from safe to
// adventurous with the reason for each, other ways to play a chord, and ready-made progressions.
// Fixed music theory rules, not AI, so the same chord always gets the same suggestions. Plain C++
// with no WinRT, so the unit tests compile it unchanged.
//
// Moved here from the Windows MIDI Sequencer's Key and chords row (HarmonySuggest.cpp), so the
// Sequencer's Chords window and the Windows MIDI Multitool suggest the same chords for the same
// reasons. Functions follow Open Music Theory's names.

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "ChordTheory.h"

namespace midiapp
{
    // ---- what a chord does ----

    // The apps show each with a shape and a word as well as a color, never color alone, and say
    // Home, Away and Tension instead when theory terms are off.
    enum class ChordFunction : uint8_t
    {
        Tonic = 0,          // sounds settled, like the end of a song
        Predominant,        // moves away from the tonic and sets up the dominant
        Dominant,           // tension that wants to resolve to the tonic
    };

    struct ChordRole
    {
        ChordFunction Function{ ChordFunction::Tonic };

        // A weak predominant: iii and vi in a major key, III, VI and VII in a minor one, and the
        // borrowed ♭III, ♭VI and ♭VII. Only explanations say so; a badge just says Predominant.
        bool Weak{ false };

        bool operator==(ChordRole const&) const = default;
    };

    // By scale degree: in C major, C is the tonic; Dm and F strong predominants; Em and Am weak
    // ones; G and B° dominants. Minor keys and modes use the same degrees. A chord from outside
    // the key gets the job it does: a secondary dominant (D7 in C), a tritone substitute (A♭7)
    // or a leading-tone chord (C♯°7) is a dominant of the chord it leads to, and borrowed chords
    // (iv, ♭VI, ♭VII, ♭III, ♭II) are predominants. A major chord on the tonic is still the tonic.
    ChordRole FunctionOf(_In_ ChordSymbol const& chord, _In_ MusicKey const& key);

    // The color each function is shown in, as 0xRRGGBB, so both apps use the same three: green
    // for the tonic, blue for a predominant and amber for a dominant, darker on a light
    // background so they're easy to read there.
    constexpr uint32_t ChordFunctionColor(_In_ ChordFunction function, _In_ bool light) noexcept
    {
        switch (function)
        {
        case ChordFunction::Tonic: return light ? 0x107C10 : 0x6CCB5F;
        case ChordFunction::Predominant: return light ? 0x005FB8 : 0x60CDFF;
        default: return light ? 0x9D5D00 : 0xFFB547;
        }
    }

    // The sound of a chord's triad, whatever is added to it: C7 and Cmaj9 are Major, Cm7♭5 is
    // Diminished, C7sus4 is Suspended.
    enum class ChordQuality : uint8_t
    {
        Major = 0,
        Minor,
        Diminished,
        Augmented,
        Suspended,
        Power,
    };

    ChordQuality QualityOf(_In_ ChordType type) noexcept;

    // Shared pitch classes in the first chord's order, counting each bass note only once.
    std::vector<uint8_t> CommonToneNotes(_In_ ChordSymbol const& first, _In_ ChordSymbol const& second);
    uint8_t CommonTones(_In_ ChordSymbol const& first, _In_ ChordSymbol const& second);

    // ---- suggestions ----

    // Why a chord was suggested. Each app words these two ways, as the theory term and in plain
    // words. Related, on the suggestion, names the chord a wording mentions.
    enum class SuggestionReason : uint8_t
    {
        None = 0,
        Opening,            // a usual first chord                      / a good start
        CommonTones,        // "3 common tones"                         / "shares 3 notes"
        TwoFive,            // ii–V, from the chord before              / builds tension
        TwoFiveInto,        // "ii–V into G7" (Related)                 / "sets up G7"
        Prolongation,       // the same as the chord after (Related)    / holds it longer
        BackToTonic,        // back to tonic                            / back home
        Resolves,           // "resolves to C" (Related)                / pulls home
        LeadingTone,        // leading-tone chord                       / builds tension
        SameFunction,       // same function                            / stays away
        Retrogression,      // retrogression                            / steps back
        MovesOn,            // on to the next function                  / moves on
        Cadence,            // cadence, at the end of a phrase          / ends the phrase
        ModalMixture,       // borrowed from the parallel key           / borrowed
        SecondaryDominant,  // secondary dominant of Related            / "leads to F"
        TritoneSubstitute,  // tritone substitute into Related          / "slides to G7"
        ChromaticMediant,   // chromatic mediant                        / surprise
        Suspension,         // suspended 2nd or 4th                     / holds back, or open
        Extension,          // extension                                / richer
        Triad,              // the triad alone                          / simpler
        Seventh,            // the seventh chord                        / fuller
        Inversion,          // "1st inversion", or root position        / "F in the bass"
        OtherQuality,       // major, minor or half-diminished instead  / brighter or darker
    };

    struct ChordSuggestion
    {
        ChordSymbol Chord{};

        // Has notes from outside the key. The apps mark these with a star, never as a mistake.
        bool Borrowed{ false };

        ChordRole Role{};
        SuggestionReason Reason{ SuggestionReason::None };

        // The chord the reason names: the chord after for ii–V into G7, the chord resolved to,
        // the chord a secondary dominant or tritone substitute leads to.
        std::optional<ChordSymbol> Related{};

        // Notes shared with the chord before. 0 when there's none.
        uint8_t CommonTones{ 0 };

        bool operator==(ChordSuggestion const&) const = default;
    };

    // Where a chord goes: the key, the chords around it, and the chord there now.
    struct ChordPlace
    {
        MusicKey Key{};
        std::optional<ChordSymbol> Previous{};
        std::optional<ChordSymbol> Next{};
        std::optional<ChordSymbol> Current{};

        // The chord's bar, counted from 0, for phrase endings. Negative leaves phrases out.
        int64_t PhraseBar{ -1 };

        // Suggest the key's seventh chords (Dm7, G7) rather than its triads.
        bool Sevenths{ false };
    };

    // Four rows, from safe to adventurous. Picking one replaces the chord there now.
    struct ChordSuggestions
    {
        // What usually follows the chord before, most likely first.
        std::vector<ChordSuggestion> Expected{};

        // Borrowed chords, the secondary dominant of the first Expected chord, and a sus4.
        std::vector<ChordSuggestion> Colorful{};

        // Bigger moves that still work: more borrowed chords, chromatic mediants, and a secondary
        // dominant or tritone substitute into the chord after.
        std::vector<ChordSuggestion> Bold{};

        // The chord there now, played differently: an extension, its triad or seventh, a sus
        // version, an inversion, and the other quality. Empty with no chord there.
        std::vector<ChordSuggestion> Variations{};
    };

    ChordSuggestions SuggestChords(_In_ ChordPlace const& place);

    // What's likely to come after a chord in a key, most likely first, four or five of them, never
    // the chord itself. With no chord before (the start of a song, or after "N.C."), places to
    // start. Each chord in the key has a job: home (I, vi), moving away (ii, IV) and pulling back
    // (V, vii°), and the next chord is usually the next job along. A dominant seventh goes first
    // to the chord a fifth below it. On the last bar of a four-bar phrase V moves to the front,
    // and on the last bar of an eight-bar phrase I does. phraseBar counts from 0; pass a negative
    // number to leave phrases out.
    std::vector<ChordSuggestion> ExpectedChords(
        _In_ std::optional<ChordSymbol> const& previous,
        _In_ MusicKey const& key,
        _In_ int64_t phraseBar);

    // A few choices with more color: chords borrowed from the parallel key (iv and ♭VII in a
    // major key; IV and ♭II in a minor one), the secondary dominant that leads to the first
    // Expected chord (V7 of it), and a sus4 on the key's V.
    std::vector<ChordSuggestion> ColorfulChords(
        _In_ std::optional<ChordSymbol> const& previous,
        _In_ MusicKey const& key,
        _In_ int64_t phraseBar);

    // ---- progressions ----

    // The value is the order the apps list them in, so only add.
    enum class ProgressionId : uint8_t
    {
        PopOneFiveSixFour = 0,      // I–V–vi–IV
        PopSixFourOneFive,          // vi–IV–I–V
        PopFifties,                 // I–vi–IV–V
        JazzTwoFiveOne,             // ii7–V7–Imaj7
        JazzTurnaround,             // Imaj7–vi7–ii7–V7
        TwelveBarBlues,             // I I I I IV IV I I V IV I V
        TwelveBarBluesSevenths,     // the same, all 7ths
        MinorFall,                  // i–VI–III–VII
        MinorOneFourFive,           // i–iv–v
        Andalusian,                 // i–VII–VI–V
        Canon,                      // I–V–vi–iii–IV–I–IV–V
        CircleOfFifths,             // I–IV–vii°–iii–vi–ii–V–I (i–iv–VII–III–VI–ii°–V–i in minor)
    };

    inline constexpr size_t ProgressionCount = static_cast<size_t>(ProgressionId::CircleOfFifths) + 1;

    // The groups the apps filter progressions by.
    enum class ProgressionGroup : uint8_t
    {
        Pop = 0,
        Jazz,
        Blues,
        Minor,
        Classical,
    };

    ProgressionGroup ProgressionGroupOf(_In_ ProgressionId id) noexcept;

    // The chords of a progression in a key, in order, with their functions. A progression written
    // for one kind of key keeps its sound in the other, with borrowed chords marked; jazz and the
    // circle of fifths have a minor form of their own. Nothing for an unknown id.
    std::vector<ChordSuggestion> ProgressionChords(_In_ ProgressionId id, _In_ MusicKey const& key);

    // A progression as a line of a chord chart, its chords spelled in the key: "Am | F | C | G".
    // Windows MIDI Sequencer pastes this onto the Key and chords row, a chord a bar. Empty for an
    // unknown id.
    std::wstring ProgressionText(_In_ ProgressionId id, _In_ MusicKey const& key);

    // A progression the chords so far are the start of.
    struct ProgressionFit
    {
        ProgressionId Id{ ProgressionId::PopOneFiveSixFour };

        // How many of the last chords so far match its start.
        size_t Matched{ 0 };

        // Its next chord.
        ChordSuggestion Next{};
    };

    // Which progressions the last chords so far start, longest match first, then in ProgressionId
    // order. A chord matches with the same root and quality, so C fits Cmaj7 and G fits G7. At
    // least three chords have to match, or two for a three-chord progression, and the
    // progression has to have a chord left after them.
    std::vector<ProgressionFit> ProgressionsThatFit(
        _In_ std::span<ChordSymbol const> soFar,
        _In_ MusicKey const& key);

    // ---- the circle of fifths ----

    // The rings of the chord wheel, outside in: major triads, their relative minors, and the
    // diminished triads, each the vii° of the major key at the same place.
    enum class CircleRing : uint8_t
    {
        Major = 0,
        Minor,
        Diminished,
    };

    // A place on the circle: 0 at the top for C (and Am and B°), then clockwise by fifths, so 1 is
    // G and 11 is F.
    struct CirclePlace
    {
        int32_t Position{ 0 };
        CircleRing Ring{ CircleRing::Major };

        bool operator==(CirclePlace const&) const = default;
    };

    // The triad at a place: C at Major 0, Am at Minor 0, B° at Diminished 0.
    ChordSymbol ChordAtPlace(_In_ CirclePlace const& place) noexcept;

    // Where a chord sits, by its root and the sound of its triad: G7 at Major 1, Dm7 at Minor 11,
    // Bm7♭5 at Diminished 0. Suspended, augmented and power chords go on the major ring.
    CirclePlace PlaceOfChord(_In_ ChordSymbol const& chord) noexcept;
}
