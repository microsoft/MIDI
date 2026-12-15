// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MusicXmlImportTests.h"

#include "Harmony.h"
#include "MusicXmlImport.h"
#include "TrackSound.h"
#include "ZipArchive.h"

#include <span>
#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Quarter = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    std::string const PianoPart = "<score-part id=\"P1\"><part-name>Piano</part-name></score-part>";

    std::string Partwise(std::string const& parts, std::string const& partList = PianoPart)
    {
        return "<?xml version=\"1.0\" encoding=\"UTF-8\"?><score-partwise version=\"4.0\"><part-list>" + partList + "</part-list>" + parts + "</score-partwise>";
    }

    std::string Part(std::string const& measures, std::string const& id = "P1")
    {
        return "<part id=\"" + id + "\">" + measures + "</part>";
    }

    std::string Measure(int number, std::string const& content, std::string const& attributes = {})
    {
        return "<measure number=\"" + std::to_string(number) + "\"" + attributes + ">" + content + "</measure>";
    }

    std::string Attributes(int divisions, std::string const& more = {})
    {
        return "<attributes><divisions>" + std::to_string(divisions) + "</divisions>" + more + "</attributes>";
    }

    std::string Time(int beats, int type)
    {
        return "<time><beats>" + std::to_string(beats) + "</beats><beat-type>" + std::to_string(type) + "</beat-type></time>";
    }

    std::string XmlNote(std::string const& step, int octave, int duration, std::string const& more = {}, std::string const& first = {}, std::string const& alter = {})
    {
        return "<note>" + first + "<pitch><step>" + step + "</step>" + (alter.empty() ? std::string{} : "<alter>" + alter + "</alter>") +
            "<octave>" + std::to_string(octave) + "</octave></pitch><duration>" + std::to_string(duration) + "</duration>" + more + "</note>";
    }

    std::string Rest(int duration)
    {
        return "<note><rest/><duration>" + std::to_string(duration) + "</duration></note>";
    }

    std::string Harmony(std::string const& root, std::string const& kind, std::string const& more = {}, std::string const& rootAlter = {})
    {
        return "<harmony><root><root-step>" + root + "</root-step>" + (rootAlter.empty() ? std::string{} : "<root-alter>" + rootAlter + "</root-alter>") +
            "</root><kind>" + kind + "</kind>" + more + "</harmony>";
    }

    ImportedMusicXml Import(std::string const& xml)
    {
        return ImportMusicXml(std::span<uint8_t const>{ reinterpret_cast<uint8_t const*>(xml.data()), xml.size() }, L"test.musicxml");
    }

    struct Expected
    {
        int64_t Tick;
        int Number;
        int64_t Length;
    };

    void VerifyNotes(Clip const& clip, std::vector<Expected> const& expected)
    {
        VERIFY_ARE_EQUAL(expected.size(), clip.Notes.size());

        for (size_t i = 0; i < expected.size() && i < clip.Notes.size(); ++i)
        {
            Log::Comment(String().Format(L"note %zu: tick %lld number %d length %lld", i,
                clip.Notes[i].Tick, static_cast<int>(clip.Notes[i].Number), clip.Notes[i].Length));
            VERIFY_ARE_EQUAL(expected[i].Tick, clip.Notes[i].Tick);
            VERIFY_ARE_EQUAL(expected[i].Number, static_cast<int>(clip.Notes[i].Number));
            VERIFY_ARE_EQUAL(expected[i].Length, clip.Notes[i].Length);
        }
    }

    uint16_t Velocity(uint32_t seven)
    {
        return static_cast<uint16_t>(ScaleUp(seven, 7, 16));
    }

    std::vector<uint8_t> Utf16LittleEndian(std::string const& ascii)
    {
        std::vector<uint8_t> bytes{ 0xFF, 0xFE };

        for (auto const c : ascii)
        {
            bytes.push_back(static_cast<uint8_t>(c));
            bytes.push_back(0);
        }

        return bytes;
    }

    // A whole note on each measure, with whatever else the measure says.
    std::string WholeNoteMeasure(int number, std::string const& step, std::string const& before = {}, std::string const& after = {}, std::string const& lyric = {})
    {
        return Measure(number, before + XmlNote(step, 4, 4, lyric) + after);
    }
}

void MusicXmlImportTests::PitchesAndDivisionsBecomeNotes()
{
    auto const result = Import(Partwise(Part(
        Measure(1, Attributes(1, Time(4, 4)) +
            XmlNote("C", 4, 1) +
            XmlNote("F", 4, 1, {}, {}, "1") +
            XmlNote("B", 3, 1, {}, {}, "-1") +
            XmlNote("C", 0, 1)) +
        // Divisions change: a half note is now 8.
        Measure(2, Attributes(4) +
            "<note dynamics=\"50\"><pitch><step>D</step><octave>4</octave></pitch><duration>8</duration></note>" +
            XmlNote("E", 4, 8, {}, {}, "0.5")))));

    VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
    VERIFY_ARE_EQUAL(size_t{ 1 }, result.Tracks.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"Piano" }, result.Tracks[0].Name);

    VerifyNotes(result.Clips[0], {
        { 0, 60, Quarter }, { Quarter, 66, Quarter }, { 2 * Quarter, 58, Quarter }, { 3 * Quarter, 12, Quarter },
        { Bar, 62, 2 * Quarter }, { Bar + 2 * Quarter, 65, 2 * Quarter } });

    // A quarter tone is rounded to the semitone above it, and counted.
    VERIFY_ARE_EQUAL(size_t{ 1 }, result.Changes.RoundedMicrotones);

    // 50% of forte (90) is 45; without dynamics, the default.
    VERIFY_ARE_EQUAL(Velocity(MusicXmlDefaultVelocity), result.Clips[0].Notes[0].Velocity);
    VERIFY_ARE_EQUAL(Velocity(45), result.Clips[0].Notes[4].Velocity);
    VERIFY_ARE_EQUAL(2 * Bar, result.Clips[0].Length);
}

void MusicXmlImportTests::ChordsBackupAndForwardPlaceVoices()
{
    auto const result = Import(Partwise(Part(
        Measure(1, Attributes(1) +
            XmlNote("C", 4, 2, "<voice>1</voice>") +
            XmlNote("E", 4, 2, "<voice>1</voice>", "<chord/>") +
            XmlNote("G", 4, 2, "<voice>1</voice>", "<chord/>") +
            XmlNote("C", 5, 2, "<voice>1</voice>") +
            "<backup><duration>4</duration></backup>" +
            XmlNote("C", 3, 4, "<voice>2</voice>")) +
        Measure(2,
            XmlNote("E", 4, 4, "<voice>1</voice>") +
            "<backup><duration>4</duration></backup>" +
            "<forward><duration>2</duration></forward>" +
            XmlNote("D", 3, 2, "<voice>2</voice>")))));

    VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
    VerifyNotes(result.Clips[0], {
        { 0, 48, Bar }, { 0, 60, 2 * Quarter }, { 0, 64, 2 * Quarter }, { 0, 67, 2 * Quarter },
        { 2 * Quarter, 72, 2 * Quarter }, { Bar, 64, Bar }, { Bar + 2 * Quarter, 50, 2 * Quarter } });
}

void MusicXmlImportTests::TiesJoinAcrossBarLinesAndGraceNotesComeFirst()
{
    auto const result = Import(Partwise(Part(
        // A cue note takes time but doesn't play.
        Measure(1, Attributes(1) +
            "<note><cue/><pitch><step>E</step><octave>5</octave></pitch><duration>3</duration></note>" +
            XmlNote("C", 4, 1, "<tie type=\"start\"/>")) +
        Measure(2,
            XmlNote("C", 4, 2, "<tie type=\"stop\"/>") +
            "<note><grace/><pitch><step>D</step><octave>4</octave></pitch></note>" +
            XmlNote("E", 4, 2)) +
        // Only the drawn tie, in a file with no tie elements.
        Measure(3,
            XmlNote("G", 4, 2, "<notations><tied type=\"start\"/></notations>") +
            XmlNote("G", 4, 2, "<notations><tied type=\"stop\"/></notations>")))));

    VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
    VerifyNotes(result.Clips[0], {
        { 3 * Quarter, 60, 3 * Quarter },
        { Bar + 2 * Quarter - MusicXmlGraceTicks, 62, MusicXmlGraceTicks },
        { Bar + 2 * Quarter, 64, 2 * Quarter },
        { 2 * Bar, 67, Bar } });

    VERIFY_ARE_EQUAL(size_t{ 1 }, result.Changes.CueNotes);
    VERIFY_ARE_EQUAL(size_t{ 1 }, result.Changes.GraceNotes);
}

void MusicXmlImportTests::TempoMeterAndKeyChanges()
{
    auto const result = Import(Partwise(Part(
        // A pickup: one beat of 3/4.
        Measure(0, Attributes(1,
            "<key><fifths>-3</fifths><mode>minor</mode></key>" + Time(3, 4)) +
            "<direction><direction-type><words>Moderato</words></direction-type><sound tempo=\"100\"/></direction>" +
            XmlNote("G", 4, 1), " implicit=\"yes\"") +
        Measure(1,
            "<direction><direction-type><metronome><beat-unit>half</beat-unit><per-minute>60</per-minute></metronome></direction-type></direction>" +
            XmlNote("C", 4, 3)) +
        Measure(2, "<attributes><key><fifths>2</fifths><mode>dorian</mode></key>" + Time(6, 8) + "</attributes>" +
            XmlNote("E", 4, 3)) +
        // Short of a 6/8 bar: it becomes a bar of 4/8.
        Measure(3, XmlNote("E", 4, 2)) +
        Measure(4, "<attributes><key><fifths>0</fifths><mode>locrian</mode></key></attributes>" + XmlNote("B", 4, 3)))));

    VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);

    // The pickup's note lands on the last beat of the first bar.
    VERIFY_ARE_EQUAL(2 * Quarter, result.Clips[0].Notes[0].Tick);
    VERIFY_ARE_EQUAL(3 * Quarter, result.Clips[0].Notes[1].Tick);

    VERIFY_ARE_EQUAL(size_t{ 2 }, result.Tempo.size());
    VERIFY_ARE_EQUAL(int64_t{ 0 }, result.Tempo[0].Tick);
    VERIFY_ARE_EQUAL(100.0, result.Tempo[0].BeatsPerMinute);
    VERIFY_ARE_EQUAL(3 * Quarter, result.Tempo[1].Tick);
    VERIFY_ARE_EQUAL(120.0, result.Tempo[1].BeatsPerMinute);

    std::vector<MeterChange> const meters{ { 0, 3, 4 }, { 6 * Quarter, 6, 8 }, { 9 * Quarter, 4, 8 }, { 11 * Quarter, 6, 8 } };
    VERIFY_ARE_EQUAL(meters.size(), result.Meter.size());

    for (size_t i = 0; i < meters.size() && i < result.Meter.size(); ++i)
    {
        VERIFY_IS_TRUE(meters[i] == result.Meter[i]);
    }

    VERIFY_IS_TRUE(result.Harmony.has_value());
    auto const& keys = result.Harmony->Keys;
    VERIFY_ARE_EQUAL(size_t{ 3 }, keys.size());

    // Three flats, minor: C minor. Two sharps, Dorian: E Dorian. Locrian becomes Phrygian.
    VERIFY_IS_TRUE((KeyChange{ 0, 0, ScaleKind::NaturalMinor }) == keys[0]);
    VERIFY_IS_TRUE((KeyChange{ 6 * Quarter, 4, ScaleKind::Dorian }) == keys[1]);
    VERIFY_IS_TRUE((KeyChange{ 11 * Quarter, 11, ScaleKind::Phrygian }) == keys[2]);
    VERIFY_ARE_EQUAL(size_t{ 1 }, result.Changes.ChangedKeys);
}

void MusicXmlImportTests::ChordSymbolsMapToChordTypes()
{
    auto const result = Import(Partwise(Part(
        Measure(1, Attributes(1) +
            Harmony("C", "major") + XmlNote("C", 4, 2) +
            Harmony("A", "minor", "<degree><degree-value>9</degree-value><degree-alter>0</degree-alter><degree-type>add</degree-type></degree>") +
            XmlNote("A", 4, 2)) +
        Measure(2,
            Harmony("G", "dominant", "<degree><degree-value>5</degree-value><degree-alter>-1</degree-alter><degree-type>alter</degree-type></degree>") +
            XmlNote("G", 4, 1) +
            Harmony("F", "major", "<bass><bass-step>A</bass-step></bass>") + XmlNote("F", 4, 1) +
            Harmony("D", "pedal") + XmlNote("D", 4, 1) +
            "<harmony><kind>none</kind></harmony>" + XmlNote("C", 4, 1)) +
        Measure(3,
            Harmony("B", "Italian", {}, "-1") + XmlNote("B", 4, 2, {}, {}, "-1") +
            Harmony("C", "dominant", "<inversion>1</inversion>") + XmlNote("E", 4, 2)))));

    VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
    VERIFY_IS_TRUE(result.Harmony.has_value());

    std::vector<ChordEvent> const expected
    {
        { 0, 2 * Quarter, 0, ChordType::Major, std::nullopt },
        { 2 * Quarter, 2 * Quarter, 9, ChordType::MinorAdd9, std::nullopt },
        { Bar, Quarter, 7, ChordType::SeventhFlat5, std::nullopt },
        { Bar + Quarter, 2 * Quarter, 5, ChordType::Major, uint8_t{ 9 } },
        { 2 * Bar, 2 * Quarter, 10, ChordType::Seventh, std::nullopt },
        { 2 * Bar + 2 * Quarter, 2 * Quarter, 0, ChordType::Seventh, uint8_t{ 4 } },
    };

    auto const& chords = result.Harmony->Chords;
    VERIFY_ARE_EQUAL(expected.size(), chords.size());

    for (size_t i = 0; i < expected.size() && i < chords.size(); ++i)
    {
        Log::Comment(String().Format(L"chord %zu: tick %lld length %lld root %d type %d", i,
            chords[i].Tick, chords[i].Length, static_cast<int>(chords[i].Root), static_cast<int>(chords[i].Type)));
        VERIFY_IS_TRUE(expected[i] == chords[i]);
    }

    // The Italian sixth became the nearest type; the pedal was left out.
    VERIFY_ARE_EQUAL(size_t{ 1 }, result.Changes.ApproximatedChords);
    VERIFY_ARE_EQUAL(size_t{ 1 }, result.Changes.SkippedChords);
}

void MusicXmlImportTests::TagDirectionsFollowThePlayedScore()
{
    auto const result = Import(Partwise(
        Part(Measure(0, Attributes(2) + "<direction><direction-type><rehearsal>Pickup</rehearsal></direction-type></direction>" +
                XmlNote("C", 4, 2), " implicit=\"yes\"") +
            Measure(1, Attributes(4) + "<barline location=\"left\"><repeat direction=\"forward\"/></barline>"
                "<direction placement=\"above\"><direction-type><rehearsal>A</rehearsal></direction-type><offset>2</offset></direction>"
                "<direction placement=\"above\"><direction-type><words>D.C. al Fine</words></direction-type><offset>2</offset></direction>" +
                XmlNote("D", 4, 4, "<lyric><text>Sing</text></lyric>") +
                "<direction placement=\"above\"><direction-type><words>Warm</words></direction-type><offset>-4</offset></direction>"
                "<direction placement=\"below\"><direction-type><words>Loose syllable</words></direction-type></direction>"
                "<direction><direction-type><words>No placement</words></direction-type></direction>" +
                Rest(12) + "<barline location=\"right\"><repeat direction=\"backward\"/></barline>")) +
        Part(Measure(0, Attributes(1) + Rest(1)) +
            Measure(1, Attributes(2) +
                "<direction><direction-type><rehearsal>A</rehearsal><rehearsal>B</rehearsal></direction-type><offset>1</offset></direction>"
                "<direction placement=\"above\"><direction-type><words>Soft</words></direction-type><offset>1</offset></direction>" +
                XmlNote("G", 3, 8)), "P2"),
        PianoPart + "<score-part id=\"P2\"><part-name>Bass</part-name></score-part>"));

    VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
    VERIFY_ARE_EQUAL(size_t{ 2 }, result.Tracks.size());
    auto const mark = Bar + Quarter / 2;
    std::vector<Tag> const song{ { 3 * Quarter, L"Pickup" },
        { mark, L"A" }, { mark, L"B" }, { mark + Bar, L"A" }, { mark + Bar, L"B" } };
    std::vector<Tag> const piano{ { Bar, L"Warm" }, { mark, L"D.C. al Fine" },
        { 2 * Bar, L"Warm" }, { mark + Bar, L"D.C. al Fine" } };
    std::vector<Tag> const bass{ { mark, L"Soft" }, { mark + Bar, L"Soft" } };

    VERIFY_IS_TRUE(result.Tags == song);
    VERIFY_IS_TRUE(result.Tracks.at(0).Tags == piano);
    VERIFY_IS_TRUE(result.Tracks.at(1).Tags == bass);
    VERIFY_ARE_EQUAL(size_t{ 1 }, result.Changes.RepeatsPlayed);
    VERIFY_ARE_EQUAL(size_t{ 0 }, result.Changes.JumpsFollowed);
    VERIFY_IS_TRUE(result.Lyrics.has_value());
    VERIFY_ARE_EQUAL(size_t{ 2 }, result.Lyrics.value().Syllables.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"Sing" }, result.Lyrics.value().Syllables.at(1).Text);
}

void MusicXmlImportTests::RehearsalOnlyScoreUsesRemainingTagRoom()
{
    auto score = Import(Partwise(Part(Measure(1, Attributes(1) +
        "<direction><direction-type><rehearsal>A</rehearsal><rehearsal>B</rehearsal></direction-type></direction>" + Rest(4)))));
    VERIFY_IS_TRUE(score.Status == MusicXmlStatus::Read);
    VERIFY_IS_TRUE(score.Tracks.empty());
    VERIFY_ARE_EQUAL(size_t{ 2 }, score.Tags.size());

    Sequence song{};
    auto& folder = song.Tracks.emplace_back();
    folder.IsFolder = true;
    auto const existing = SequenceLimits{}.MaximumTags - 1;
    folder.Children.emplace_back().Tags.resize(existing, Tag{ 0, L"Keep" });
    ChangeList changes{};
    AppendMusicXmlParts(song, score, changes);

    std::vector<Tag> const expected{ { 0, L"A" } };
    VERIFY_IS_TRUE(song.Tags == expected);
    VERIFY_ARE_EQUAL(existing, song.Tracks.at(0).Children.at(0).Tags.size());
    VERIFY_IS_TRUE(song.Clips.empty());
    VERIFY_ARE_EQUAL(size_t{ 1 }, score.Changes.TagsOverLimit);
}

void MusicXmlImportTests::LyricsBecomeSyllables()
{
    auto const result = Import(Partwise(
        Part(Measure(1, Attributes(1) +
            XmlNote("C", 4, 1, "<lyric number=\"1\"><syllabic>begin</syllabic><text>Hel</text></lyric>") +
            XmlNote("D", 4, 1, "<lyric number=\"1\"><syllabic>end</syllabic><text>lo</text><end-line/></lyric>") +
            XmlNote("E", 4, 1, "<lyric number=\"1\"><syllabic>single</syllabic><text>my</text><elision/><text>own</text></lyric>") +
            XmlNote("F", 4, 1, "<lyric number=\"1\"><extend/></lyric>"))) +
        // Another part's words aren't the song's: they're counted as left out.
        Part(Measure(1, Attributes(1) + XmlNote("C", 3, 4, "<lyric><text>Ooh</text></lyric>")), "P2"),
        PianoPart + "<score-part id=\"P2\"><part-name>Choir</part-name></score-part>"));

    VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
    VERIFY_IS_TRUE(result.Lyrics.has_value());
    VERIFY_ARE_EQUAL(result.Tracks[0].Id, result.Lyrics->TrackId);

    std::vector<Lyric> const expected
    {
        { 0, L"Hel", LyricEnd::None, {} },
        { Quarter, L"lo", LyricEnd::Line, {} },
        { 2 * Quarter, L"my\u203Fown", LyricEnd::Word, {} },
        { 3 * Quarter, L"", LyricEnd::None, {} },
    };

    VERIFY_ARE_EQUAL(expected.size(), result.Lyrics->Syllables.size());

    for (size_t i = 0; i < expected.size() && i < result.Lyrics->Syllables.size(); ++i)
    {
        VERIFY_IS_TRUE(expected[i] == result.Lyrics->Syllables[i]);
    }

    VERIFY_ARE_EQUAL(size_t{ 1 }, result.Changes.LyricsLeftOut);
}

void MusicXmlImportTests::OtherLanguagesBecomeLyricStreams()
{
    auto const sky = "<lyric number=\"1\"><syllabic>single</syllabic><text xml:lang=\"en\">sky</text></lyric>";
    auto const blue = "<lyric number=\"1\"><syllabic>single</syllabic><text xml:lang=\"en\">blue</text></lyric>";
    auto const cie = "<lyric number=\"2\"><syllabic>begin</syllabic><text xml:lang=\"es\">cie</text></lyric>";
    auto const lo = "<lyric number=\"2\"><syllabic>end</syllabic><text xml:lang=\"es\">lo</text></lyric>";

    auto const plain = Import(Partwise(Part(Measure(1, Attributes(1) +
        XmlNote("C", 4, 1, sky) + XmlNote("D", 4, 1, blue)))));
    auto const both = Import(Partwise(Part(Measure(1, Attributes(1) +
        XmlNote("C", 4, 1, std::string{ sky } + cie) + XmlNote("D", 4, 1, std::string{ blue } + lo)))));

    VERIFY_IS_TRUE(plain.Status == MusicXmlStatus::Read);
    VERIFY_IS_TRUE(both.Status == MusicXmlStatus::Read);
    VERIFY_IS_TRUE(plain.Lyrics.has_value() && both.Lyrics.has_value());
    VERIFY_IS_TRUE(plain.Lyrics->Streams.empty());

    // The main words are just what they'd be without the other language.
    VERIFY_IS_TRUE(plain.Lyrics->Syllables == both.Lyrics->Syllables);
    VERIFY_ARE_EQUAL(both.Tracks.at(0).Id, both.Lyrics->TrackId);
    VERIFY_ARE_EQUAL(std::wstring{ L"en" }, both.Lyrics->Language);
    VERIFY_ARE_EQUAL(size_t{ 0 }, both.Changes.LyricsLeftOut);

    VERIFY_ARE_EQUAL(size_t{ 1 }, both.Lyrics->Streams.size());
    auto const& spanish = both.Lyrics->Streams.at(0);
    VERIFY_IS_FALSE(spanish.Id.empty());
    VERIFY_ARE_EQUAL(std::wstring{ L"es" }, spanish.Language);
    VERIFY_IS_TRUE(spanish.TrackId.empty());

    // Sung on the same notes as the main words.
    std::vector<Lyric> const expected{ { both.Lyrics->Syllables.at(0).Tick, L"cie", LyricEnd::None, {} }, { both.Lyrics->Syllables.at(1).Tick, L"lo", LyricEnd::Word, {} } };
    VERIFY_ARE_EQUAL(both.Lyrics->Syllables.at(0).Tick + Quarter, both.Lyrics->Syllables.at(1).Tick);
    VERIFY_ARE_EQUAL(expected.size(), spanish.Syllables.size());

    for (size_t i = 0; i < expected.size() && i < spanish.Syllables.size(); ++i)
    {
        auto const& read = spanish.Syllables[i];
        Log::Comment(String().Format(L"Syllable %zu: %lld \"%s\" end %d ruby \"%s\"", i, read.Tick, read.Text.c_str(), static_cast<int>(read.End), read.Ruby.c_str()));
        VERIFY_ARE_EQUAL(expected[i].Tick, read.Tick);
        VERIFY_ARE_EQUAL(expected[i].Text, read.Text);
        VERIFY_ARE_EQUAL(static_cast<int>(expected[i].End), static_cast<int>(read.End));
    }

    // Another part singing only in another language keeps its words, sung by that part.
    auto const parts = Import(Partwise(
        Part(Measure(1, Attributes(1) + XmlNote("C", 4, 1, sky) + XmlNote("D", 4, 1, blue))) +
        Part(Measure(1, Attributes(1) + XmlNote("C", 3, 2, "<lyric number=\"1\"><text xml:lang=\"es\">cielo</text></lyric>")), "P2"),
        PianoPart + "<score-part id=\"P2\"><part-name>Alto</part-name></score-part>"));

    VERIFY_IS_TRUE(parts.Status == MusicXmlStatus::Read);
    VERIFY_IS_TRUE(parts.Lyrics.has_value());
    VERIFY_ARE_EQUAL(size_t{ 2 }, parts.Tracks.size());
    VERIFY_ARE_EQUAL(parts.Tracks[0].Id, parts.Lyrics->TrackId);
    VERIFY_ARE_EQUAL(size_t{ 1 }, parts.Lyrics->Streams.size());
    VERIFY_ARE_EQUAL(parts.Tracks[1].Id, parts.Lyrics->Streams.at(0).TrackId);
    VERIFY_ARE_EQUAL(std::wstring{ L"es" }, parts.Lyrics->Streams.at(0).Language);
    VERIFY_ARE_EQUAL(size_t{ 1 }, parts.Lyrics->Streams.at(0).Syllables.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"cielo" }, parts.Lyrics->Streams.at(0).Syllables.at(0).Text);
    VERIFY_ARE_EQUAL(size_t{ 0 }, parts.Changes.LyricsLeftOut);
}

void MusicXmlImportTests::RepeatsEndingsAndJumpsAreWrittenOut()
{
    // 1 |: 2 | [1. 3 :| [2. 4 plays 1 2 3 2 4. Measure 2 has two verses: the second time through
    // sings verse 2.
    auto const repeats = Import(Partwise(Part(
        Measure(1, Attributes(1) + XmlNote("C", 4, 4)) +
        WholeNoteMeasure(2, "D", "<barline location=\"left\"><repeat direction=\"forward\"/></barline>", {},
            "<lyric number=\"1\"><text>one</text></lyric><lyric number=\"2\"><text>two</text></lyric>") +
        WholeNoteMeasure(3, "E", "<barline location=\"left\"><ending number=\"1\" type=\"start\"/></barline>",
            "<barline location=\"right\"><ending number=\"1\" type=\"stop\"/><repeat direction=\"backward\"/></barline>") +
        WholeNoteMeasure(4, "F", "<barline location=\"left\"><ending number=\"2\" type=\"start\"/></barline>",
            "<barline location=\"right\"><ending number=\"2\" type=\"discontinue\"/></barline>"))));

    VERIFY_IS_TRUE(repeats.Status == MusicXmlStatus::Read);
    VerifyNotes(repeats.Clips[0], { { 0, 60, Bar }, { Bar, 62, Bar }, { 2 * Bar, 64, Bar }, { 3 * Bar, 62, Bar }, { 4 * Bar, 65, Bar } });
    VERIFY_ARE_EQUAL(size_t{ 1 }, repeats.Changes.RepeatsPlayed);

    VERIFY_IS_TRUE(repeats.Lyrics.has_value());
    VERIFY_ARE_EQUAL(size_t{ 2 }, repeats.Lyrics->Syllables.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"one" }, repeats.Lyrics->Syllables[0].Text);
    VERIFY_ARE_EQUAL(std::wstring{ L"two" }, repeats.Lyrics->Syllables[1].Text);
    VERIFY_ARE_EQUAL(3 * Bar, repeats.Lyrics->Syllables[1].Tick);
    VERIFY_ARE_EQUAL(size_t{ 0 }, repeats.Changes.LyricsLeftOut);

    // D.C. al Fine: 1 2, back to the start, and stop at Fine.
    auto const daCapo = Import(Partwise(Part(
        Measure(1, Attributes(1) + XmlNote("C", 4, 4) + "<direction><direction-type><words>Fine</words></direction-type><sound fine=\"yes\"/></direction>") +
        WholeNoteMeasure(2, "D", {}, "<direction><direction-type><words>D.C. al Fine</words></direction-type><sound dacapo=\"yes\"/></direction>") +
        WholeNoteMeasure(3, "E"))));

    VERIFY_IS_TRUE(daCapo.Status == MusicXmlStatus::Read);
    VerifyNotes(daCapo.Clips[0], { { 0, 60, Bar }, { Bar, 62, Bar }, { 2 * Bar, 60, Bar } });
    VERIFY_ARE_EQUAL(size_t{ 1 }, daCapo.Changes.JumpsFollowed);

    // Repeats past the cap play the most times allowed.
    auto const many = Import(Partwise(Part(
        Measure(1, Attributes(1) + XmlNote("C", 4, 4) + "<barline location=\"right\"><repeat direction=\"backward\" times=\"1000000\"/></barline>"))));

    VERIFY_IS_TRUE(many.Status == MusicXmlStatus::Read);
    VERIFY_ARE_EQUAL(size_t{ 16 }, many.Clips[0].Notes.size());
}

void MusicXmlImportTests::TransposingPartsSoundAsWritten()
{
    // A B♭ clarinet: written D sounds C. Its key and chord symbols move with it.
    auto const result = Import(Partwise(Part(
        Measure(1, Attributes(1,
            "<key><fifths>2</fifths><mode>major</mode></key><transpose><diatonic>-1</diatonic><chromatic>-2</chromatic></transpose>") +
            Harmony("D", "major") + XmlNote("D", 4, 4))),
        "<score-part id=\"P1\"><part-name>Clarinet in B\xE2\x99\xAD</part-name></score-part>"));

    VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
    VERIFY_ARE_EQUAL(std::wstring{ L"Clarinet in B\u266D" }, result.Tracks[0].Name);
    VERIFY_ARE_EQUAL(60, static_cast<int>(result.Clips[0].Notes[0].Number));
    VERIFY_IS_TRUE(result.Harmony.has_value());
    VERIFY_ARE_EQUAL(0, static_cast<int>(result.Harmony->Keys[0].Root));
    VERIFY_ARE_EQUAL(0, static_cast<int>(result.Harmony->Chords[0].Root));
}

void MusicXmlImportTests::MidiInstrumentsSetChannelAndSound()
{
    auto const partList =
        "<score-part id=\"P1\"><part-name>Guitar</part-name><score-instrument id=\"P1-I1\"><instrument-name>Guitar</instrument-name></score-instrument>"
        "<midi-instrument id=\"P1-I1\"><midi-channel>3</midi-channel><midi-bank>2</midi-bank><midi-program>25</midi-program>"
        "<volume>80</volume><pan>-45</pan></midi-instrument></score-part>"
        "<score-part id=\"P2\"><part-name>Drums</part-name><score-instrument id=\"P2-I38\"><instrument-name>Snare</instrument-name></score-instrument>"
        "<midi-instrument id=\"P2-I38\"><midi-channel>10</midi-channel><midi-unpitched>39</midi-unpitched></midi-instrument></score-part>"
        "<score-part id=\"P3\"><part-name>Flute</part-name></score-part>";

    auto const result = Import(Partwise(
        Part(Measure(1, Attributes(1) + XmlNote("C", 4, 4))) +
        Part(Measure(1, Attributes(1) +
            "<note><unpitched><display-step>C</display-step><display-octave>5</display-octave></unpitched><duration>4</duration><instrument id=\"P2-I38\"/></note>"), "P2") +
        Part(Measure(1, Attributes(1) + "<sound><midi-instrument id=\"P3-I1\"><midi-program>74</midi-program></midi-instrument></sound>" + XmlNote("A", 5, 4)), "P3"),
        partList));

    VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
    VERIFY_ARE_EQUAL(size_t{ 3 }, result.Tracks.size());

    // Guitar: channel 3, program 25 in bank 2 (as people count them), volume and pan.
    auto const& guitar = result.Tracks[0];
    VERIFY_ARE_EQUAL(int8_t{ 2 }, guitar.Destination.Channel);
    VERIFY_ARE_EQUAL(2, static_cast<int>(result.Clips[0].Notes[0].Channel));

    auto const sound = StartupSound(guitar.Startup);
    VERIFY_IS_TRUE(sound.Set);
    VERIFY_ARE_EQUAL(24, static_cast<int>(sound.Program));
    VERIFY_IS_TRUE(sound.HasBank);
    VERIFY_ARE_EQUAL(0, static_cast<int>(sound.BankMsb));
    VERIFY_ARE_EQUAL(1, static_cast<int>(sound.BankLsb));

    auto const controller = [&](uint8_t number) -> std::optional<uint32_t>
    {
        for (auto const& message : guitar.Startup)
        {
            if ((message.Words[0] >> 28) == 0x4 && ((message.Words[0] >> 20) & 0xF) == 0xB && ((message.Words[0] >> 8) & 0x7F) == number)
            {
                return message.Words[1];
            }
        }

        return std::nullopt;
    };

    VERIFY_IS_TRUE(controller(7) == ScaleUp(102, 7, 32));
    VERIFY_IS_TRUE(controller(10) == ScaleUp(32, 7, 32));

    // Drums: the snare's own note on channel 10, not the note it's drawn on.
    VERIFY_ARE_EQUAL(int8_t{ 9 }, result.Tracks[1].Destination.Channel);
    VERIFY_ARE_EQUAL(38, static_cast<int>(result.Clips[1].Notes[0].Number));
    VERIFY_ARE_EQUAL(9, static_cast<int>(result.Clips[1].Notes[0].Channel));

    // Flute: no channel given, so the first one no other part uses; a sound change partway
    // through goes in the clip.
    VERIFY_ARE_EQUAL(int8_t{ 0 }, result.Tracks[2].Destination.Channel);
    VERIFY_ARE_EQUAL(size_t{ 1 }, result.Clips[2].Events.size());
    VERIFY_ARE_EQUAL(73u, result.Clips[2].Events[0].Words[1] >> 24);
}

void MusicXmlImportTests::DoctypeTimewiseUtf16AndCompressedFilesAreRead()
{
    std::string const doctype = "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">";
    std::string const body = "<score-partwise version=\"4.0\"><part-list>" + PianoPart + "</part-list>" +
        Part(Measure(1, Attributes(1) + XmlNote("A", 4, 4))) + "</score-partwise>";

    // The DOCTYPE is blanked, never read: the text keeps its length.
    {
        auto const text = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n" + doctype + "\n" + body;
        std::vector<uint8_t> bytes{ text.begin(), text.end() };
        bool found{ false };

        VERIFY_IS_TRUE(BlankDoctype(bytes, found));
        VERIFY_IS_TRUE(found);
        VERIFY_ARE_EQUAL(text.size(), bytes.size());
        VERIFY_IS_TRUE(std::string(bytes.begin(), bytes.end()).find("DOCTYPE") == std::string::npos);

        auto const result = Import(text);
        VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
        VERIFY_IS_TRUE(result.HadDoctype);
        VERIFY_ARE_EQUAL(69, static_cast<int>(result.Clips[0].Notes[0].Number));
    }

    // An entity from an internal subset is never defined, so a file that uses one is refused
    // rather than expanded.
    {
        auto const text = "<?xml version=\"1.0\"?><!DOCTYPE score-partwise [ <!ENTITY boom \"]>&quot;\"> <!-- ]> --> ]>" +
            Partwise(Part(Measure(1, Attributes(1) + XmlNote("A", 4, 4))), "<score-part id=\"P1\"><part-name>&boom;</part-name></score-part>").substr(38);
        VERIFY_IS_TRUE(Import(text).Status == MusicXmlStatus::Damaged);
    }

    // UTF-16 with a byte order mark.
    {
        auto const bytes = Utf16LittleEndian("<?xml version=\"1.0\"?>\r\n" + doctype + "\r\n" + body);
        auto const result = ImportMusicXml(bytes, L"utf16.musicxml");
        VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
        VERIFY_IS_TRUE(result.HadDoctype);
        VERIFY_ARE_EQUAL(size_t{ 1 }, result.Clips[0].Notes.size());
    }

    // score-timewise: measures hold parts.
    {
        auto const result = Import("<score-timewise version=\"4.0\"><part-list>" + PianoPart + "<score-part id=\"P2\"><part-name>Bass</part-name></score-part></part-list>"
            "<measure number=\"1\"><part id=\"P1\">" + Attributes(1) + XmlNote("A", 4, 4) + "</part><part id=\"P2\">" + Attributes(1) + XmlNote("A", 2, 4) + "</part></measure>"
            "<measure number=\"2\"><part id=\"P1\">" + XmlNote("B", 4, 4) + "</part><part id=\"P2\">" + XmlNote("B", 2, 4) + "</part></measure></score-timewise>");

        VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
        VERIFY_ARE_EQUAL(size_t{ 2 }, result.Tracks.size());
        VERIFY_ARE_EQUAL(std::wstring{ L"Bass" }, result.Tracks[1].Name);
        VerifyNotes(result.Clips[0], { { 0, 69, Bar }, { Bar, 71, Bar } });
        VerifyNotes(result.Clips[1], { { 0, 45, Bar }, { Bar, 47, Bar } });
    }

    // Compressed: the container names the score, after a PDF of it that's skipped.
    {
        auto const score = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>" + doctype + body;
        std::string const container =
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?><container><rootfiles>"
            "<rootfile full-path=\"song.pdf\" media-type=\"application/pdf\"/>"
            "<rootfile full-path=\"score/song.musicxml\" media-type=\"application/vnd.recordare.musicxml+xml\"/>"
            "</rootfiles></container>";

        std::vector<midiapp::ZipEntry> entries{};
        entries.push_back({ L"mimetype", std::vector<uint8_t>{ 'x' } });
        entries.push_back({ L"META-INF/container.xml", std::vector<uint8_t>{ container.begin(), container.end() } });
        entries.push_back({ L"song.pdf", std::vector<uint8_t>{ '%', 'P', 'D', 'F' } });
        entries.push_back({ L"score/song.musicxml", std::vector<uint8_t>{ score.begin(), score.end() } });

        auto const zip = midiapp::BuildZip(entries, midiapp::ZipCompression::Deflate);
        VERIFY_IS_FALSE(zip.empty());

        auto const found = ReadMusicXmlContainer(zip);
        VERIFY_IS_TRUE(found.Status == MusicXmlStatus::Read);
        VERIFY_ARE_EQUAL(std::wstring{ L"score/song.musicxml" }, found.RootFile);

        auto const result = ImportMusicXml(zip, L"song.mxl");
        VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
        VERIFY_IS_TRUE(result.Compressed);
        VERIFY_ARE_EQUAL(69, static_cast<int>(result.Clips[0].Notes[0].Number));
    }
}

void MusicXmlImportTests::BadAndHugeFilesAreRejectedOrCapped()
{
    VERIFY_IS_TRUE(Import("").Status == MusicXmlStatus::Damaged);
    VERIFY_IS_TRUE(Import("<score-partwise><part-list>").Status == MusicXmlStatus::Damaged);
    VERIFY_IS_TRUE(Import("<opus><title>Not a score</title></opus>").Status == MusicXmlStatus::NotMusicXml);
    VERIFY_IS_TRUE(Import("<?xml version=\"1.0\"?><!DOCTYPE score-partwise [ <!ENTITY a \"b\">").Status == MusicXmlStatus::Damaged);
    VERIFY_IS_TRUE(Import(std::string{ "PK\x03\x04", 4 } + "not really a zip").Status != MusicXmlStatus::Read);

    // Too deep to be a score.
    {
        std::string deep{};

        for (int i = 0; i < 100; ++i)
        {
            deep += "<a>";
        }

        for (int i = 0; i < 100; ++i)
        {
            deep += "</a>";
        }

        VERIFY_IS_TRUE(Import(Partwise(Part(Measure(1, deep)))).Status != MusicXmlStatus::Read);
    }

    // Bad numbers are left alone rather than trusted: no divisions, a negative duration, a step
    // that isn't a letter, an octave out of range.
    {
        auto const result = Import(Partwise(Part(Measure(1,
            "<attributes><divisions>0</divisions></attributes>" +
            XmlNote("C", 4, -5) + XmlNote("H", 4, 1) + XmlNote("C", 12, 1) + XmlNote("C", 4, 1) + Rest(1)))));

        VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
        VerifyNotes(result.Clips[0], { { 2 * Quarter, 60, Quarter } });
    }

    // Past the most parts an import takes.
    {
        std::string list{};
        std::string parts{};

        for (int i = 0; i < 300; ++i)
        {
            auto const id = "P" + std::to_string(i);
            list += "<score-part id=\"" + id + "\"><part-name>" + id + "</part-name></score-part>";
            parts += Part(Measure(1, Attributes(1) + XmlNote("C", 4, 4)), id);
        }

        auto const result = Import(Partwise(parts, list));
        VERIFY_IS_TRUE(result.Status == MusicXmlStatus::Read);
        VERIFY_ARE_EQUAL(size_t{ 256 }, result.Tracks.size());
        VERIFY_ARE_EQUAL(size_t{ 44 }, result.Changes.PartsOverLimit);
        VERIFY_IS_TRUE(result.Changes.Any());
    }
}
