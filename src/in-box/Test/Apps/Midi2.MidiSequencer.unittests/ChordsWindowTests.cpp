// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ChordsWindowTests.h"

#include "ChordsWindow.h"
#include "Harmony.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = Beat * 4;

    ChordEvent Chord(uint8_t root, ChordType type, int64_t tick = 0, int64_t length = Bar)
    {
        ChordEvent chord{};
        chord.Tick = tick;
        chord.Length = length;
        chord.Root = root;
        chord.Type = type;
        return chord;
    }

    KeyChange Key(uint8_t root, ScaleKind scale, int64_t tick = 0)
    {
        KeyChange key{};
        key.Tick = tick;
        key.Root = root;
        key.Scale = scale;
        return key;
    }

    bool Has(std::vector<ChordType> const& types, ChordType type)
    {
        return std::find(types.begin(), types.end(), type) != types.end();
    }

    Clip NotesClip(std::wstring id, std::vector<uint8_t> const& numbers, uint8_t channel = 0)
    {
        Clip clip{};
        clip.Id = std::move(id);
        clip.Kind = ClipKind::Notes;

        for (size_t i = 0; i < numbers.size(); ++i)
        {
            Note note{};
            note.Tick = static_cast<int64_t>(i) * Beat;
            note.Length = Beat;
            note.Channel = channel;
            note.Number = numbers[i];
            note.Velocity = 0x8000;
            clip.Notes.push_back(note);
        }

        return clip;
    }

    Track TrackWith(std::wstring id, int8_t channel, std::vector<std::wstring> const& clips)
    {
        Track track{};
        track.Id = std::move(id);
        track.Destination.Channel = channel;

        for (size_t i = 0; i < clips.size(); ++i)
        {
            Placement placement{};
            placement.ClipId = clips[i];
            placement.Tick = static_cast<int64_t>(i) * Bar;
            track.Timeline.push_back(placement);
        }

        return track;
    }

    std::vector<uint8_t> Numbers(std::vector<Note> const& notes)
    {
        std::vector<uint8_t> numbers{};

        for (auto const& note : notes)
        {
            numbers.push_back(note.Number);
        }

        std::sort(numbers.begin(), numbers.end());
        return numbers;
    }
}

void ChordsWindowTests::SmoothPreviewKeepsTheBassAndRepeatsTheVoicing()
{
    auto const c = Chord(0, ChordType::Major);
    auto g = Chord(7, ChordType::Major, Bar);
    g.Bass = uint8_t{ 11 };
    auto const plain = ChordPreviewSteps({ c, g }, false);
    VERIFY_IS_TRUE(plain.at(1) == ChordNotes(g));
    auto const smooth = ChordPreviewSteps({ c, g, g }, true);
    VERIFY_IS_TRUE(smooth.at(0) == ChordNotes(c));
    VERIFY_IS_TRUE((smooth.at(1) == std::vector<uint8_t>{ 59, 62, 67, 71 }));
    VERIFY_IS_TRUE(smooth.at(1) == smooth.at(2));
    VERIFY_IS_TRUE(ChordPreviewSteps({ g }, true).front() == plain.at(1));
}

void ChordsWindowTests::TargetFollowsTheSelectionWithoutChangingIt()
{
    HarmonyTrack harmony{};
    harmony.Keys = { Key(0, ScaleKind::Major), Key(7, ScaleKind::Major, Bar * 8) };
    harmony.Chords = { Chord(0, ChordType::Major), Chord(9, ChordType::Minor, Bar), Chord(5, ChordType::Major, Bar * 2) };

    VERIFY_IS_TRUE(ChordsTargetFor(nullptr, {}, SIZE_MAX).Shows == ChordsShows::NoRow);

    VERIFY_IS_TRUE((ChordsTargetFor(&harmony, {}, SIZE_MAX) == ChordsTarget{ ChordsShows::NoChord, SIZE_MAX, 0 }));
    VERIFY_IS_TRUE((ChordsTargetFor(&harmony, { 1 }, SIZE_MAX) == ChordsTarget{ ChordsShows::Chord, 1, 0 }));
    VERIFY_IS_TRUE((ChordsTargetFor(&harmony, {}, 1) == ChordsTarget{ ChordsShows::Key, 1, 0 }));

    // Two chords, or a chord and a key change, cover the window. It edits neither.
    VERIFY_IS_TRUE((ChordsTargetFor(&harmony, { 0, 2 }, SIZE_MAX) == ChordsTarget{ ChordsShows::Several, SIZE_MAX, 2 }));
    VERIFY_IS_TRUE((ChordsTargetFor(&harmony, { 0, 1, 2 }, 0) == ChordsTarget{ ChordsShows::Several, SIZE_MAX, 4 }));

    // Previews stop with the overlay, but are available again for a single chord or a new one.
    VERIFY_IS_TRUE(ChordsTargetFor(&harmony, { 0, 2 }, SIZE_MAX).Covered());
    VERIFY_IS_TRUE(ChordsTargetFor(&harmony, { 0 }, 1).Covered());
    VERIFY_IS_FALSE(ChordsTargetFor(&harmony, { 0 }, SIZE_MAX).Covered());
    VERIFY_IS_FALSE(ChordsTargetFor(&harmony, {}, SIZE_MAX).Covered());

    // An index past the end, left by an edit that took chords out, isn't counted.
    VERIFY_IS_TRUE((ChordsTargetFor(&harmony, { 2, 7 }, 5) == ChordsTarget{ ChordsShows::Chord, 2, 0 }));

    harmony.Hidden = true;
    VERIFY_IS_TRUE(ChordsTargetFor(&harmony, { 1 }, SIZE_MAX).Shows == ChordsShows::NoRow);
    VERIFY_IS_TRUE(ChordsTargetFor(&harmony, { 1 }, SIZE_MAX).Covered());
}

void ChordsWindowTests::KeyTargetIsTheKeyAtTheChord()
{
    HarmonyTrack harmony{};
    harmony.Keys = { Key(0, ScaleKind::Major, Bar * 2), Key(7, ScaleKind::Major, Bar * 8) };
    harmony.Chords = { Chord(0, ChordType::Major), Chord(9, ChordType::Minor, Bar * 9) };

    // A key change selected is the one shown.
    VERIFY_IS_TRUE((KeyTargetFor(&harmony, {}, 1, 0) == ChordsTarget{ ChordsShows::Key, 1, 0 }));

    // With a chord or nothing selected, the key change in effect at the tick. Before the first
    // one, that's the first, since it holds from the start.
    VERIFY_IS_TRUE((KeyTargetFor(&harmony, { 1 }, SIZE_MAX, Bar * 9) == ChordsTarget{ ChordsShows::Key, 1, 0 }));
    VERIFY_IS_TRUE((KeyTargetFor(&harmony, {}, SIZE_MAX, Bar * 8 - 1) == ChordsTarget{ ChordsShows::Key, 0, 0 }));
    VERIFY_IS_TRUE((KeyTargetFor(&harmony, { 0 }, SIZE_MAX, 0) == ChordsTarget{ ChordsShows::Key, 0, 0 }));

    // Several, or no row, as the Chords window.
    VERIFY_IS_TRUE((KeyTargetFor(&harmony, { 0, 1 }, SIZE_MAX, 0) == ChordsTarget{ ChordsShows::Several, SIZE_MAX, 2 }));
    VERIFY_IS_TRUE((KeyTargetFor(&harmony, { 0 }, 0, 0) == ChordsTarget{ ChordsShows::Several, SIZE_MAX, 2 }));
    VERIFY_IS_TRUE(KeyTargetFor(nullptr, {}, SIZE_MAX, 0).Shows == ChordsShows::NoRow);

    // No key change on the row.
    harmony.Keys.clear();
    VERIFY_IS_TRUE((KeyTargetFor(&harmony, { 0 }, SIZE_MAX, 0) == ChordsTarget{ ChordsShows::NoKey, SIZE_MAX, 0 }));
}

void ChordsWindowTests::SpanCountsBarsAndBeatsInTheMeterWhereItStarts()
{
    std::vector<MeterChange> const fourFour{ MeterChange{} };

    auto span = ChordSpanOf(fourFour, Bar * 2 + Beat, Bar + Beat * 2);
    VERIFY_ARE_EQUAL(3, span.Bar);
    VERIFY_ARE_EQUAL(2, span.Beat);
    VERIFY_ARE_EQUAL(1, span.Bars);
    VERIFY_ARE_EQUAL(2.0, span.Beats);

    span = ChordSpanOf(fourFour, 0, Beat / 2);
    VERIFY_ARE_EQUAL(1, span.Bar);
    VERIFY_ARE_EQUAL(0, span.Bars);
    VERIFY_ARE_EQUAL(0.5, span.Beats);

    // From bar 3 the song is in 3/4, so two of its bars are six beats.
    std::vector<MeterChange> const changing{ MeterChange{}, MeterChange{ Bar * 2, 3, 4 } };
    span = ChordSpanOf(changing, Bar * 2 + Beat * 3, Beat * 6);
    VERIFY_ARE_EQUAL(4, span.Bar);
    VERIFY_ARE_EQUAL(1, span.Beat);
    VERIFY_ARE_EQUAL(2, span.Bars);
    VERIFY_ARE_EQUAL(0.0, span.Beats);
}

void ChordsWindowTests::KeySpanCountsTheChordsUntilTheNextKey()
{
    HarmonyTrack harmony{};
    harmony.Keys = { Key(0, ScaleKind::Major), Key(7, ScaleKind::Major, Bar * 4) };
    harmony.Chords = {
        Chord(0, ChordType::Major), Chord(9, ChordType::Minor, Bar), Chord(7, ChordType::Major, Bar * 3),
        Chord(7, ChordType::Major, Bar * 4), Chord(2, ChordType::Major, Bar * 5) };

    std::vector<MeterChange> const meter{ MeterChange{} };

    auto span = KeySpanOf(harmony, meter, 0);
    VERIFY_ARE_EQUAL(1, span.Bar);
    VERIFY_IS_TRUE(span.UntilBar.has_value());
    VERIFY_ARE_EQUAL(5, *span.UntilBar);
    VERIFY_ARE_EQUAL(size_t{ 3 }, span.Chords);

    span = KeySpanOf(harmony, meter, 1);
    VERIFY_ARE_EQUAL(5, span.Bar);
    VERIFY_IS_FALSE(span.UntilBar.has_value());
    VERIFY_ARE_EQUAL(size_t{ 2 }, span.Chords);

    VERIFY_ARE_EQUAL(size_t{ 0 }, KeySpanOf(harmony, meter, 2).Chords);
}

void ChordsWindowTests::FamilyTypesPutTheKeysOwnFirst()
{
    auto const cMajor = Key(0, ScaleKind::Major);

    // D in C major: Dm and Dsus2 and Dsus4 stay in the key, D and Ddim don't.
    auto const triads = TypesForFamily(0, 2, &cMajor);
    VERIFY_IS_TRUE(Has(triads.InKey, ChordType::Minor));
    VERIFY_IS_TRUE(Has(triads.InKey, ChordType::Sus2));
    VERIFY_IS_TRUE(Has(triads.InKey, ChordType::Sus4));
    VERIFY_IS_TRUE(Has(triads.Outside, ChordType::Major));
    VERIFY_IS_TRUE(Has(triads.Outside, ChordType::Diminished));
    VERIFY_ARE_EQUAL(midiapp::ChordFamilies()[0].Types.size(), triads.InKey.size() + triads.Outside.size());

    // In the family's own order.
    auto const minor = std::find(triads.InKey.begin(), triads.InKey.end(), ChordType::Minor);
    auto const sus2 = std::find(triads.InKey.begin(), triads.InKey.end(), ChordType::Sus2);
    VERIFY_IS_TRUE(minor < sus2);

    // B in C major: Bm7♭5 is the key's own seventh.
    VERIFY_IS_TRUE(Has(TypesForFamily(2, 11, &cMajor).InKey, ChordType::HalfDiminished));

    // No key: everything's in.
    VERIFY_ARE_EQUAL(size_t{ 0 }, TypesForFamily(0, 2, nullptr).Outside.size());
    VERIFY_ARE_EQUAL(size_t{ 0 }, TypesForFamily(9, 0, &cMajor).InKey.size());

    VERIFY_ARE_EQUAL(size_t{ 0 }, FamilyOfType(ChordType::Minor));
    VERIFY_ARE_EQUAL(size_t{ 1 }, FamilyOfType(ChordType::Add9));
    VERIFY_ARE_EQUAL(size_t{ 2 }, FamilyOfType(ChordType::Minor7));
    VERIFY_ARE_EQUAL(size_t{ 3 }, FamilyOfType(ChordType::Thirteenth));
}

void ChordsWindowTests::ToneBassesNameEachNoteOfTheChord()
{
    VERIFY_IS_TRUE((ChordToneBasses(Chord(0, ChordType::Seventh)) == std::vector<ToneBass>{
        { ChordTone::Third, 4 }, { ChordTone::Fifth, 7 }, { ChordTone::Seventh, 10 } }));

    // A diminished seventh's seventh is nine semitones up, and still its 7th.
    VERIFY_IS_TRUE((ChordToneBasses(Chord(0, ChordType::Diminished7)) == std::vector<ToneBass>{
        { ChordTone::Third, 3 }, { ChordTone::Fifth, 6 }, { ChordTone::Seventh, 9 } }));

    VERIFY_IS_TRUE((ChordToneBasses(Chord(2, ChordType::Sus2)) == std::vector<ToneBass>{
        { ChordTone::Second, 4 }, { ChordTone::Fifth, 9 } }));

    auto const sixth = ChordToneBasses(Chord(0, ChordType::Sixth));
    VERIFY_IS_TRUE(std::find(sixth.begin(), sixth.end(), ToneBass{ ChordTone::Sixth, 9 }) != sixth.end());

    auto const ninth = ChordToneBasses(Chord(0, ChordType::Ninth));
    VERIFY_IS_TRUE(std::find(ninth.begin(), ninth.end(), ToneBass{ ChordTone::Ninth, 2 }) != ninth.end());

    // A power chord's only other note is its fifth.
    VERIFY_IS_TRUE((ChordToneBasses(Chord(9, ChordType::Power)) == std::vector<ToneBass>{ { ChordTone::Fifth, 4 } }));
}

void ChordsWindowTests::TypedChordsReadLowerCaseAndFindTheNearestName()
{
    auto reading = ReadChordText(L"dm7");
    VERIFY_IS_TRUE(reading.Read.has_value());
    VERIFY_ARE_EQUAL(2, static_cast<int>(reading.Read->Chord.Root));
    VERIFY_IS_TRUE(reading.Read->Chord.Type == ChordType::Minor7);

    reading = ReadChordText(L"  G  ");
    VERIFY_IS_TRUE(reading.Read.has_value());
    VERIFY_ARE_EQUAL(7, static_cast<int>(reading.Read->Chord.Root));

    reading = ReadChordText(L"C/E");
    VERIFY_IS_TRUE(reading.Read.has_value());
    VERIFY_IS_TRUE(reading.Read->Chord.Bass.has_value());
    VERIFY_ARE_EQUAL(4, static_cast<int>(*reading.Read->Chord.Bass));

    // Not a chord: the longest start of it that is.
    reading = ReadChordText(L"am7zz");
    VERIFY_IS_FALSE(reading.Read.has_value());
    VERIFY_IS_TRUE(reading.Nearest.has_value());
    VERIFY_IS_TRUE(reading.Nearest->Chord.Type == ChordType::Minor7);
    VERIFY_ARE_EQUAL(std::wstring{ L"Am7" }, reading.NearestText);

    reading = ReadChordText(L"xyz");
    VERIFY_IS_FALSE(reading.Read.has_value());
    VERIFY_IS_FALSE(reading.Nearest.has_value());

    reading = ReadChordText(L"   ");
    VERIFY_IS_FALSE(reading.Read.has_value());
    VERIFY_IS_FALSE(reading.Nearest.has_value());
}

void ChordsWindowTests::NearbyKeysOfMajorAndMinor()
{
    auto const fromC = NearbyKeysOf(Key(0, ScaleKind::Major, Bar * 2));
    VERIFY_IS_TRUE(fromC.Relative == Key(9, ScaleKind::NaturalMinor, Bar * 2));
    VERIFY_IS_TRUE(fromC.Parallel == Key(0, ScaleKind::NaturalMinor, Bar * 2));
    VERIFY_IS_TRUE(fromC.FifthUp == Key(7, ScaleKind::Major, Bar * 2));
    VERIFY_IS_TRUE(fromC.FifthDown == Key(5, ScaleKind::Major, Bar * 2));

    auto const fromA = NearbyKeysOf(Key(9, ScaleKind::NaturalMinor));
    VERIFY_IS_TRUE(fromA.Relative == Key(0, ScaleKind::Major));
    VERIFY_IS_TRUE(fromA.Parallel == Key(9, ScaleKind::Major));
    VERIFY_IS_TRUE(fromA.FifthUp == Key(4, ScaleKind::NaturalMinor));
    VERIFY_IS_TRUE(fromA.FifthDown == Key(2, ScaleKind::NaturalMinor));

    // D Dorian sounds minor, so its relative is F major, and its fifths stay Dorian.
    auto const fromDorian = NearbyKeysOf(Key(2, ScaleKind::Dorian));
    VERIFY_IS_TRUE(fromDorian.Relative == Key(5, ScaleKind::Major));
    VERIFY_IS_TRUE(fromDorian.FifthUp == Key(9, ScaleKind::Dorian));
}

void ChordsWindowTests::FindKeyLeavesOutDrumsAndRepeatedClips()
{
    Sequence sequence{};
    sequence.Clips.push_back(NotesClip(L"melody", { 60, 62, 64 }));
    sequence.Clips.push_back(NotesClip(L"beat", { 36, 38 }));
    sequence.Clips.push_back(NotesClip(L"mixed", { 48 }));
    sequence.Clips.back().Notes.push_back(NotesClip(L"x", { 42 }, 9).Notes.front());

    Clip drums{};
    drums.Id = L"pattern";
    drums.Kind = ClipKind::Pattern;
    drums.Pattern = PatternSettings{};
    drums.Pattern->Mode = PatternMode::Drums;
    drums.Notes = NotesClip(L"y", { 35 }).Notes;
    sequence.Clips.push_back(drums);

    Track folder{};
    folder.Id = L"folder";
    folder.IsFolder = true;
    folder.Children.push_back(TrackWith(L"keys", 0, { L"melody", L"melody", L"pattern" }));

    sequence.Tracks.push_back(folder);
    sequence.Tracks.push_back(TrackWith(L"drums", 9, { L"beat" }));
    sequence.Tracks.push_back(TrackWith(L"any", -1, { L"mixed" }));

    // The melody once, though it's placed twice; the note on channel 10 of a track that keeps
    // each note's channel and the drum pattern are left out.
    VERIFY_IS_TRUE((Numbers(NotesForFindKey(sequence)) == std::vector<uint8_t>{ 48, 60, 62, 64 }));
}
