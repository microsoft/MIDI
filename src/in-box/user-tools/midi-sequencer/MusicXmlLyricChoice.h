// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Which of a note's MusicXML lyrics is sung each time through a repeat, and what language each
// part of its text is in. Pure: no XML, no XAML and no sequence. The caller reads the <lyric>
// elements and keeps every one of them; this only says which one to use, and why the others
// weren't. The import reads each note's languages with it, to find lines in another language;
// nothing calls ChooseMusicXmlLyric from the import yet.
//
// What MusicXML 4.0 says (W3C musicxml.xsd, version 4.0):
// - A lyric's number tells lines apart, and its name can as well; "verse" and "chorus" are the
//   usual names.
// - time-only lists which times through a repeated section a lyric is sung: positive whole
//   numbers, comma separated (a space may follow each comma). Its description says they're in
//   ascending order. Its pattern doesn't check the order.
// - Each <text> can carry its own xml:lang. An empty xml:lang says there's no language (W3C
//   xml.xsd). <defaults> can hold <lyric-language> entries, each for a number, a name, both or
//   neither, giving the language of lyrics that match.
//
// What this app chooses (MusicXML doesn't say):
// - A <text> with its own xml:lang uses it. Otherwise the most specific <lyric-language> that
//   matches wins: name and number, then number, then name, then neither. Entries of that kind
//   that disagree are a conflict. A less specific entry is never used to hide one.
// - Ascending is read as each time bigger than the one before, so a time out of order or
//   repeated makes a time-only unreadable.
// - A time-only that lists this time through wins, whatever its language. When two do, the
//   first in the file is chosen and both are reported. A time-only that doesn't list this time
//   through, or can't be read, keeps that lyric out of every choice below.
// - Otherwise, as the import always has: the line numbered for this time through, then line 1,
//   then a line with no number. A numbered line isn't chosen as the numbered line when its known
//   languages differ from line 1's (or the unnumbered line's, when there's no line 1), or when
//   either has a language conflict. Line 1 is checked too. The fallback to line 1 or a line with
//   no number still includes every line it would have, checked or not. Lines with no known
//   language are chosen as before.
// - Names never mean anything here beyond matching a <lyric-language>. A line named "chorus"
//   isn't sung every time through.
// - Languages are compared ignoring ASCII case, and nothing else: "en" and "en-US" differ.

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace midisequencer
{
    // One <defaults>/<lyric-language>, as written.
    struct MusicXmlLyricLanguageDefault
    {
        std::optional<std::wstring> Number{};
        std::optional<std::wstring> Name{};
        std::wstring Language{};
    };

    // One <text> in a lyric, as written.
    struct MusicXmlLyricTextRun
    {
        std::wstring Text{};

        // Absent when the <text> has no xml:lang. Present and empty says it has no language.
        std::optional<std::wstring> Language{};
    };

    // One <lyric> on a note, as written. Its place in the note's list is its source order.
    struct MusicXmlLyricSource
    {
        // The caller's name for it, so a report can point at it. Never used to choose.
        std::wstring Id{};

        std::optional<std::wstring> Number{};
        std::optional<std::wstring> Name{};
        std::optional<std::wstring> TimeOnly{};
        std::vector<MusicXmlLyricTextRun> Runs{};
    };

    // Where a <text>'s language came from. The four kinds of <lyric-language> are listed from
    // most to least specific.
    enum class MusicXmlLanguageOrigin : uint8_t
    {
        // No xml:lang, and no <lyric-language> matches. The language isn't known.
        None,

        // The <text>'s own xml:lang.
        Text,

        NameAndNumber,
        Number,
        Name,
        Unscoped,

        // The most specific matching <lyric-language> entries disagree.
        Conflict,
    };

    // The <lyric-language> entries with one name and number, together.
    struct MusicXmlLyricLanguageScope
    {
        // NameAndNumber, Number, Name or Unscoped.
        MusicXmlLanguageOrigin Kind{ MusicXmlLanguageOrigin::Unscoped };

        // Trimmed. Empty when not part of this kind.
        std::wstring Number{};
        std::wstring Name{};

        // Every entry with this name and number, by place in the list, in file order.
        std::vector<size_t> Defaults{};

        // Trimmed, as the first entry spells it. Empty when they disagree.
        std::wstring Language{};
        bool Conflict{ false };
    };

    // A score's <lyric-language> list, read once for every note.
    struct MusicXmlLyricLanguages
    {
        std::vector<MusicXmlLyricLanguageDefault> Defaults{};
        std::vector<MusicXmlLyricLanguageScope> Scopes{};
    };

    // A number or name that's blank once trimmed counts as not given.
    MusicXmlLyricLanguages ReadMusicXmlLyricLanguages(_In_ std::vector<MusicXmlLyricLanguageDefault> defaults);

    enum class MusicXmlTimeOnlyState : uint8_t
    {
        Absent,
        Valid,

        // Not a list MusicXML's pattern allows, or each time isn't bigger than the one before.
        // The second is this app's reading of "ascending", not a rule the pattern checks. Kept,
        // never chosen.
        Malformed,
    };

    struct MusicXmlTimeOnly
    {
        MusicXmlTimeOnlyState State{ MusicXmlTimeOnlyState::Absent };

        // When valid: each time, in decimal without leading zeros, ascending. Kept as text so a
        // number too big for any repeat is still read.
        std::vector<std::wstring> Times{};

        bool Includes(_In_ int pass) const;
    };

    // Spaces are collapsed first, as MusicXML does for this attribute.
    MusicXmlTimeOnly ReadMusicXmlTimeOnly(_In_ std::optional<std::wstring> const& raw);

    // A <text>'s language, and where it came from.
    struct MusicXmlRunLanguage
    {
        MusicXmlLanguageOrigin Origin{ MusicXmlLanguageOrigin::None };

        // Trimmed, as written. Empty when not known, or on a conflict.
        std::wstring Language{};

        // The entries that gave it: a place in MusicXmlLyricLanguages::Scopes.
        std::optional<size_t> Scope{};
    };

    enum class MusicXmlLyricProblem : uint8_t
    {
        // Found once for a note. Sources: the lyric. Its time-only is kept as written.
        MalformedTimeOnly,

        // Found once for a note. Sources: the lyric. Scopes: the entries that disagree.
        LanguageConflict,

        // Found each time through. Sources: every lyric equally entitled, first is chosen.
        Tie,

        // Found each time through. Sources: the line the language check didn't take as the
        // numbered line. Guard: why. Kept even when the fallback chooses that line after.
        LanguageGuard,

        // Found each time through. The note has lyrics, and none is sung this time. Sources:
        // every lyric on the note.
        NoLyricChosen,
    };

    enum class MusicXmlLyricGuard : uint8_t
    {
        None,

        // The line's known languages aren't the same as the reference line's.
        DifferentLanguages,

        // The line has a language conflict.
        LineConflict,

        // The reference line has a language conflict.
        ReferenceConflict,
    };

    struct MusicXmlLyricDiagnostic
    {
        MusicXmlLyricProblem Problem{ MusicXmlLyricProblem::Tie };
        MusicXmlLyricGuard Guard{ MusicXmlLyricGuard::None };

        // Places in the note's list, in source order.
        std::vector<size_t> Sources{};
        std::vector<size_t> Scopes{};
    };

    // One lyric on a note, kept whole, with what was read from it.
    struct MusicXmlNoteLyric
    {
        MusicXmlLyricSource Source{};
        MusicXmlTimeOnly TimeOnly{};

        // One for each of the source's runs.
        std::vector<MusicXmlRunLanguage> Languages{};

        // Its known languages, lowercase ASCII, sorted, once each. A run with no language, or a
        // conflict, adds none.
        std::vector<std::wstring> Known{};

        // One of its runs has a language conflict.
        bool Conflict{ false };
    };

    // A note's lyrics, read once, in source order.
    struct MusicXmlNoteLyrics
    {
        std::vector<MusicXmlNoteLyric> Lyrics{};

        // MalformedTimeOnly and LanguageConflict, in source order.
        std::vector<MusicXmlLyricDiagnostic> Diagnostics{};
    };

    MusicXmlNoteLyrics ReadMusicXmlNoteLyrics(_In_ std::vector<MusicXmlLyricSource> sources, _In_ MusicXmlLyricLanguages const& languages);

    // How the chosen lyric was chosen.
    enum class MusicXmlLyricRule : uint8_t
    {
        // None is sung this time through.
        None,
        TimeOnly,
        PassNumber,
        LineOne,
        Unnumbered,
    };

    // What happened to one lyric this time through.
    enum class MusicXmlLyricStatus : uint8_t
    {
        Chosen,

        // Could have been, and another came first.
        NotChosen,

        // Its time-only doesn't list this time through.
        TimeOnlyExcludes,

        // Its time-only can't be read.
        TimeOnlyMalformed,

        // A line the language check didn't take as the numbered line, and that no fallback after
        // could choose. When a fallback could, it's NotChosen or Chosen like the rest, and its
        // LanguageGuard diagnostic still says what the check found.
        LanguageGuard,
    };

    struct MusicXmlLyricChoice
    {
        int Pass{ 1 };
        MusicXmlLyricRule Rule{ MusicXmlLyricRule::None };
        std::optional<size_t> Chosen{};

        // The line the language check compares to, when there is one and it was needed.
        std::optional<size_t> Reference{};

        // One for each source.
        std::vector<MusicXmlLyricStatus> Status{};

        // Tie, LanguageGuard and NoLyricChosen, in the order found.
        std::vector<MusicXmlLyricDiagnostic> Diagnostics{};
    };

    // pass counts times through from 1, as the import does.
    MusicXmlLyricChoice ChooseMusicXmlLyric(_In_ MusicXmlNoteLyrics const& note, _In_ int pass);
}
