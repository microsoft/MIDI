// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// MusicXML import (design section 44). Reads the part of a score that plays: notes, tempo,
// meter, keys, chord symbols, lyrics, tags, repeats and each part's MIDI instrument. The look of the
// score (stems, beams, layout and the like) is left behind. Writing MusicXML is in
// MusicXmlExport.h.
//
// Uncompressed .musicxml and .xml files (score-partwise or score-timewise) and compressed .mxl
// files, which are zips whose META-INF/container.xml names the score inside. No XAML: the tests
// compile this unchanged. XML is read with XmlLite with DTDs refused, so nothing in a file is
// expanded or fetched. A DOCTYPE line, which most MusicXML files have, is blanked out unread
// first. A file from anywhere is capped in size, depth and count before any of it is used.

#include <sal.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "SequenceEdits.h"

namespace midisequencer
{
    enum class MusicXmlStatus : uint8_t
    {
        Read,

        // Not a MusicXML score: other XML, an opus, or a zip without a score in it.
        NotMusicXml,

        // The zip or the XML in it can't be read.
        Damaged,

        // Bigger, deeper or busier than an import allows.
        TooLarge,
    };

    // The largest file read, and the largest score inside a compressed file.
    inline constexpr size_t MaximumMusicXmlBytes = 64u * 1024u * 1024u;

    // Notes take the velocity MusicXML's dynamics give them, as a percent of 90 (forte). A score
    // that never says plays at this, in MIDI 1.0 terms: about 80% of 127.
    inline constexpr uint8_t MusicXmlDefaultVelocity = 102;

    // Grace notes play as short notes this long, just before the note they lead to.
    inline constexpr int64_t MusicXmlGraceTicks = TicksPerQuarterNote / 16;

    // What the import changed or left out, so it can say so. Each is a count.
    struct MusicXmlChanges
    {
        // Played as short notes just before the note they lead to.
        size_t GraceNotes{ 0 };

        // Cue notes are small notes for another player to follow. Left out.
        size_t CueNotes{ 0 };

        // Quarter tones and the like, rounded to the nearest semitone.
        size_t RoundedMicrotones{ 0 };

        // Below note 0 or above 127 once transposed. Left out.
        size_t NotesOutOfRange{ 0 };

        // Past the most notes an import takes. Left out.
        size_t NotesOverLimit{ 0 };

        // Past the most parts an import takes. Left out.
        size_t PartsOverLimit{ 0 };

        // Tags beyond the sequence's count or tick limit.
        size_t TagsOverLimit{ 0 };

        // Times a repeat sign sent playback back, which the import wrote out.
        size_t RepeatsPlayed{ 0 };

        // Da capo and dal segno jumps written out, and those that weren't (a second one, or a
        // segno that isn't there).
        size_t JumpsFollowed{ 0 };
        size_t JumpsSkipped{ 0 };

        // Chord symbols that became the nearest chord type the app has, and those left out (no
        // root, a pedal or a Roman numeral).
        size_t ApproximatedChords{ 0 };
        size_t SkippedChords{ 0 };

        // Keys in a mode the app doesn't have (Locrian became Phrygian), or written note by note.
        size_t ChangedKeys{ 0 };

        // Meters the app can't show, such as 3/10 or no meter at all. The bars still play.
        size_t SkippedMeters{ 0 };

        // Lyrics of other verses, or of parts other than the one that sings, that didn't come in as
        // another language's words.
        size_t LyricsLeftOut{ 0 };

        // The score plays longer than an import takes, so its end is left out.
        bool CutShort{ false };

        bool Any() const noexcept
        {
            return GraceNotes + CueNotes + RoundedMicrotones + NotesOutOfRange + NotesOverLimit + PartsOverLimit + TagsOverLimit +
                JumpsSkipped + ApproximatedChords + SkippedChords + ChangedKeys + SkippedMeters + LyricsLeftOut > 0 || CutShort;
        }
    };

    struct ImportedMusicXml
    {
        MusicXmlStatus Status{ MusicXmlStatus::Read };

        // Empty when the score says nothing about tempo, so the sequence keeps its own.
        std::vector<TempoPoint> Tempo{};
        std::vector<MeterChange> Meter{};

        // Rehearsal marks from the score. Words above a part go in that track's Tags instead.
        std::vector<Tag> Tags{};

        // One track and one clip for each part that plays a note. A part with only track tags
        // keeps a track but no clip. Each clip is placed at the start of its track.
        std::vector<Track> Tracks{};
        std::vector<Clip> Clips{};

        // From the part with the most lyrics, placed on its track. Lines in another language
        // become more streams, each sung by its own part.
        std::optional<LyricsTrack> Lyrics{};

        // Keys and chord symbols, for the Key and chords row.
        std::optional<HarmonyTrack> Harmony{};

        std::wstring Title{};
        std::wstring Copyright{};

        // The file was a compressed .mxl.
        bool Compressed{ false };

        // The file had a DOCTYPE line, which was blanked out without being read.
        bool HadDoctype{ false };

        MusicXmlChanges Changes{};
    };

    // A file's bytes: a compressed file is told apart from XML by its first bytes, not by its
    // name. fileName goes on each clip as where it came from.
    ImportedMusicXml ImportMusicXml(_In_ std::span<uint8_t const> file, _In_ std::wstring const& fileName);
    ImportedMusicXml ImportMusicXmlFile(_In_ std::filesystem::path const& path);

    // Adds the prepared tracks, their clips and the song tags. The caller keeps the track tree
    // change after assigning placement ids, in the same undo step as the clips and tags.
    void AppendMusicXmlParts(_Inout_ Sequence& song, _Inout_ ImportedMusicXml& score, _Inout_ ChangeList& changes);

    // The score inside a compressed file: the first one META-INF/container.xml names, or with no
    // container, the only .musicxml or .xml file outside META-INF.
    struct MusicXmlContainer
    {
        MusicXmlStatus Status{ MusicXmlStatus::Read };
        std::wstring RootFile{};
        std::vector<uint8_t> Score{};
    };

    MusicXmlContainer ReadMusicXmlContainer(_In_ std::span<uint8_t const> zip);

    // Blanks out a DOCTYPE declaration (with any internal subset) before the root element, with
    // spaces, so XmlLite can read the file with DTDs refused. Works on UTF-8 and UTF-16 either
    // way round. found says whether there was one. False when one starts and never ends.
    bool BlankDoctype(_Inout_ std::vector<uint8_t>& bytes, _Out_ bool& found) noexcept;
}
