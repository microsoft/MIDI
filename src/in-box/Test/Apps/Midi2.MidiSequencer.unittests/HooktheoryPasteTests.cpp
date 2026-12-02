// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "HooktheoryPasteTests.h"

#include "Harmony.h"
#include "HooktheoryPaste.h"

#include <optional>
#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    std::wstring Key(std::wstring const& tonic, std::wstring const& scale, int startTick = 0)
    {
        return L"{\"startTick\":" + std::to_wstring(startTick) + L",\"tonic\":\"" + tonic + L"\",\"scale\":\"" + scale + L"\"}";
    }

    std::wstring Modern(std::wstring const& keys, std::wstring const& notes, std::wstring const& chords, std::wstring const& extra = L"")
    {
        return L"{\"fp\":\"0\",\"modern\":{\"version\":\"hooktheory-clipboard-v1\",\"fp\":\"0\",\"payload\":{\"keys\":[" + keys +
            L"],\"notes\":[" + notes + L"],\"chords\":[" + chords + L"]" + extra + L",\"baseTick\":0}}}";
    }

    // One chord, a bar long, in C major unless a key is given.
    HooktheoryPaste OneChord(std::wstring const& fields, std::wstring const& key = Key(L"C", L"major"))
    {
        return ReadHooktheoryText(Modern(key, L"", L"{\"startTick\":0,\"durationTicks\":1920," + fields + L"}"));
    }

    void VerifyChord(std::wstring const& fields, uint8_t root, ChordType type, std::optional<uint8_t> bass = std::nullopt, size_t approximated = 0, std::wstring const& key = Key(L"C", L"major"))
    {
        auto const paste = OneChord(fields, key);

        Log::Comment(fields.c_str());
        VERIFY_ARE_EQUAL(size_t{ 1 }, paste.Chords.size());
        VERIFY_ARE_EQUAL(root, paste.Chords[0].Root);
        VERIFY_ARE_EQUAL(static_cast<int>(type), static_cast<int>(paste.Chords[0].Type));
        VERIFY_IS_TRUE(bass == paste.Chords[0].Bass);
        VERIFY_ARE_EQUAL(approximated, paste.ApproximatedChords);
    }
}

void HooktheoryPasteTests::TheMelodyBecomesNotesInTheKey()
{
    // G minor: degree 1 at octave 0 is G below middle C (55), the tonic nearest it.
    auto const paste = ReadHooktheoryText(Modern(Key(L"G", L"minor"),
        L"{\"sd\":\"1\",\"octave\":0,\"startTick\":0,\"durationTicks\":480,\"isRest\":false,\"voice\":1},"
        L"{\"sd\":\"5\",\"octave\":0,\"startTick\":480,\"durationTicks\":480,\"isRest\":false},"
        L"{\"sd\":\"7\",\"octave\":-1,\"startTick\":960,\"durationTicks\":240,\"isRest\":false},"
        L"{\"sd\":\"b2\",\"octave\":0,\"startTick\":1200,\"durationTicks\":240,\"isRest\":false},"
        L"{\"sd\":\"#4\",\"octave\":1,\"startTick\":1440,\"durationTicks\":480,\"isRest\":false},"
        L"{\"sd\":\"1\",\"octave\":0,\"startTick\":1920,\"durationTicks\":1920,\"isRest\":true}",
        L""));

    VERIFY_IS_TRUE(paste.Status == HooktheoryStatus::Read);
    VERIFY_IS_TRUE(paste.Layout == HooktheoryLayout::Modern);
    VERIFY_ARE_EQUAL(size_t{ 5 }, paste.Notes.size());

    std::vector<int> const numbers{ 55, 62, 53, 56, 73 };
    std::vector<int64_t> const ticks{ 0, 960, 1920, 2400, 2880 };

    for (size_t i = 0; i < numbers.size(); ++i)
    {
        VERIFY_ARE_EQUAL(numbers[i], static_cast<int>(paste.Notes[i].Number));
        VERIFY_ARE_EQUAL(ticks[i], paste.Notes[i].Tick);
        VERIFY_ARE_EQUAL(HooktheoryNoteVelocity, paste.Notes[i].Velocity);
    }

    VERIFY_ARE_EQUAL(int64_t{ 960 }, paste.Notes[0].Length);

    // The rest takes no note but the copy still ends after it.
    VERIFY_ARE_EQUAL(int64_t{ 7680 }, paste.Length);
    VERIFY_ARE_EQUAL(size_t{ 0 }, paste.SkippedNotes);

    // C major starts on middle C, and A major below it.
    auto const c = ReadHooktheoryText(Modern(Key(L"C", L"major"), L"{\"sd\":\"3\",\"octave\":0,\"startTick\":0,\"durationTicks\":480}", L""));
    VERIFY_ARE_EQUAL(64, static_cast<int>(c.Notes.at(0).Number));
    auto const a = ReadHooktheoryText(Modern(Key(L"A", L"major"), L"{\"sd\":\"3\",\"octave\":0,\"startTick\":0,\"durationTicks\":480}", L""));
    VERIFY_ARE_EQUAL(61, static_cast<int>(a.Notes.at(0).Number));

    // A copy that counts from where it started in the song starts at 0 here, and the parts
    // this app doesn't paste are counted.
    auto const based = ReadHooktheoryText(
        L"{\"modern\":{\"version\":\"hooktheory-clipboard-v1\",\"payload\":{\"keys\":[" + Key(L"C", L"major", 1920) +
        L"],\"notes\":[{\"sd\":\"1\",\"octave\":0,\"startTick\":2400,\"durationTicks\":480}],\"chords\":[],"
        L"\"tempos\":[{\"startTick\":0,\"bpm\":90}],\"meters\":[{\"startTick\":0}],\"swings\":[],\"baseTick\":1920}}}");
    VERIFY_ARE_EQUAL(int64_t{ 960 }, based.Notes.at(0).Tick);
    VERIFY_ARE_EQUAL(size_t{ 2 }, based.IgnoredEvents);
}

void HooktheoryPasteTests::BothLayoutsReadTheSameSecondaryChord()
{
    // V7/VII in G minor (C7, resolving to F). The older layout has the target in root and the
    // secondary degree in applied; the modern one the other way around. Beat 1 is time 0.
    std::wstring const older =
        L"\"keys\":[{\"beat\":1,\"scale\":\"minor\",\"tonic\":\"G\"}],"
        L"\"notes\":[{\"beat\":1,\"duration\":2,\"sd\":\"1\",\"octave\":0,\"isRest\":false}],"
        L"\"chords\":[{\"beat\":1,\"duration\":4,\"root\":1,\"type\":5,\"inversion\":0,\"applied\":0,\"adds\":[],\"omits\":[],\"alterations\":[],\"suspensions\":[],\"borrowed\":\"\",\"pedal\":null,\"substitutions\":[],\"isRest\":false},"
        L"{\"beat\":5,\"duration\":4,\"root\":7,\"type\":7,\"inversion\":0,\"applied\":5,\"adds\":[],\"omits\":[],\"alterations\":[],\"suspensions\":[4],\"borrowed\":\"\",\"pedal\":null,\"substitutions\":[],\"isRest\":false}]";
    std::wstring const modern =
        L"\"payload\":{\"keys\":[" + Key(L"G", L"minor") + L"],"
        L"\"notes\":[{\"sd\":\"1\",\"octave\":0,\"startTick\":0,\"durationTicks\":960}],"
        L"\"chords\":[{\"root\":1,\"startTick\":0,\"durationTicks\":1920,\"type\":5,\"applied\":0},"
        L"{\"root\":5,\"startTick\":1920,\"durationTicks\":1920,\"type\":7,\"applied\":7,\"suspensions\":[4]}],\"baseTick\":0}";

    auto const check = [](HooktheoryPaste const& paste, HooktheoryLayout layout)
    {
        VERIFY_IS_TRUE(paste.Layout == layout);
        VERIFY_ARE_EQUAL(size_t{ 2 }, paste.Chords.size());
        VERIFY_ARE_EQUAL(7, static_cast<int>(paste.Chords[0].Root));
        VERIFY_ARE_EQUAL(static_cast<int>(ChordType::Minor), static_cast<int>(paste.Chords[0].Type));
        VERIFY_ARE_EQUAL(0, static_cast<int>(paste.Chords[1].Root));
        VERIFY_ARE_EQUAL(static_cast<int>(ChordType::SeventhSus4), static_cast<int>(paste.Chords[1].Type));
        VERIFY_ARE_EQUAL(Bar, paste.Chords[1].Tick);
        VERIFY_ARE_EQUAL(Bar, paste.Chords[1].Length);
        VERIFY_ARE_EQUAL(int64_t{ 1920 }, paste.Notes.at(0).Length);
        VERIFY_ARE_EQUAL(size_t{ 0 }, paste.ApproximatedChords);
        VERIFY_ARE_EQUAL(size_t{ 1 }, paste.Keys.size());
        VERIFY_ARE_EQUAL(7, static_cast<int>(paste.Keys[0].Root));
        VERIFY_IS_TRUE(paste.Keys[0].Scale == ScaleKind::NaturalMinor);
    };

    // Both together, as Hooktheory copies: modern wins.
    check(ReadHooktheoryText(L"{" + older + L",\"modern\":{\"version\":\"hooktheory-clipboard-v1\"," + modern + L"}}"), HooktheoryLayout::Modern);

    // A modern version this app doesn't know: the older layout.
    check(ReadHooktheoryText(L"{" + older + L",\"modern\":{\"version\":\"hooktheory-clipboard-v9\"," + modern + L"}}"), HooktheoryLayout::Older);

    // Each alone.
    check(ReadHooktheoryText(L"{" + older + L"}"), HooktheoryLayout::Older);
    check(ReadHooktheoryText(L"{\"modern\":{\"version\":\"hooktheory-clipboard-v1\"," + modern + L"}}"), HooktheoryLayout::Modern);

    // A modern version this app doesn't know, with nothing else: read as the one it knows.
    check(ReadHooktheoryText(L"{\"modern\":{\"version\":\"hooktheory-clipboard-v2\"," + modern + L"}}"), HooktheoryLayout::Modern);
}

void HooktheoryPasteTests::EveryChordFeatureMapsToAChordType()
{
    // Triads and sevenths in C major.
    VerifyChord(L"\"root\":1,\"type\":5", 0, ChordType::Major);
    VerifyChord(L"\"root\":2,\"type\":7", 2, ChordType::Minor7);
    VerifyChord(L"\"root\":1,\"type\":7", 0, ChordType::Major7);
    VerifyChord(L"\"root\":5,\"type\":7", 7, ChordType::Seventh);
    VerifyChord(L"\"root\":7,\"type\":5", 11, ChordType::Diminished);
    VerifyChord(L"\"root\":7,\"type\":7", 11, ChordType::HalfDiminished);

    // Ninths, elevenths and thirteenths, the way this app spells them.
    VerifyChord(L"\"root\":5,\"type\":9", 7, ChordType::Ninth);
    VerifyChord(L"\"root\":2,\"type\":9", 2, ChordType::Minor9);
    VerifyChord(L"\"root\":5,\"type\":11", 7, ChordType::Eleventh);
    VerifyChord(L"\"root\":5,\"type\":13", 7, ChordType::Thirteenth);

    // Inversions: the third, fifth or seventh in the bass.
    VerifyChord(L"\"root\":1,\"type\":5,\"inversion\":1", 0, ChordType::Major, uint8_t{ 4 });
    VerifyChord(L"\"root\":1,\"type\":5,\"inversion\":2", 0, ChordType::Major, uint8_t{ 7 });
    VerifyChord(L"\"root\":5,\"type\":7,\"inversion\":3", 7, ChordType::Seventh, uint8_t{ 5 });

    // Suspensions, added notes, left-out notes and alterations.
    VerifyChord(L"\"root\":5,\"type\":5,\"suspensions\":[4]", 7, ChordType::Sus4);
    VerifyChord(L"\"root\":5,\"type\":5,\"suspensions\":[2]", 7, ChordType::Sus2);
    VerifyChord(L"\"root\":5,\"type\":7,\"suspensions\":[4]", 7, ChordType::SeventhSus4);
    VerifyChord(L"\"root\":1,\"type\":5,\"adds\":[9]", 0, ChordType::Add9);
    VerifyChord(L"\"root\":6,\"type\":5,\"adds\":[9]", 9, ChordType::MinorAdd9);
    VerifyChord(L"\"root\":1,\"type\":5,\"adds\":[6]", 0, ChordType::Sixth);
    VerifyChord(L"\"root\":1,\"type\":5,\"omits\":[3]", 0, ChordType::Power);
    VerifyChord(L"\"root\":5,\"type\":7,\"omits\":[5]", 7, ChordType::Seventh);
    VerifyChord(L"\"root\":5,\"type\":7,\"alterations\":[\"b5\"]", 7, ChordType::SeventhFlat5);
    VerifyChord(L"\"root\":5,\"type\":7,\"alterations\":[\"#5\"]", 7, ChordType::Augmented7);

    // A pedal note in the bass.
    VerifyChord(L"\"root\":5,\"type\":5,\"pedal\":1", 7, ChordType::Major, uint8_t{ 0 });

    // Secondary chords: V7/V, vii°7/ii (a diminished seventh before a minor chord) and
    // viiø7/V (half diminished before a major one).
    VerifyChord(L"\"root\":5,\"type\":7,\"applied\":5", 2, ChordType::Seventh);
    VerifyChord(L"\"root\":7,\"type\":7,\"applied\":2", 1, ChordType::Diminished7);
    VerifyChord(L"\"root\":7,\"type\":7,\"applied\":5", 6, ChordType::HalfDiminished);

    // What no chord type here holds: the nearest, counted.
    VerifyChord(L"\"root\":5,\"type\":7,\"alterations\":[\"#9\"]", 7, ChordType::Seventh, std::nullopt, 1);
    VerifyChord(L"\"root\":5,\"type\":7,\"substitutions\":[\"tritone\"]", 7, ChordType::Seventh, std::nullopt, 1);
    VerifyChord(L"\"root\":5,\"type\":6", 7, ChordType::Major, std::nullopt, 1);
    VerifyChord(L"\"root\":1,\"type\":5,\"omits\":[5],\"inversion\":2", 0, ChordType::Major, std::nullopt, 1);
}

void HooktheoryPasteTests::BorrowedScalesChangeTheChords()
{
    auto const gMinor = Key(L"G", L"minor");

    // IV from G Dorian, first inversion: C/E.
    VerifyChord(L"\"root\":4,\"type\":5,\"inversion\":1,\"borrowed\":\"dorian\"", 0, ChordType::Major, uint8_t{ 4 }, 0, gMinor);

    // A list of seven semitones from the tonic, one for each degree. Here the tonic itself is
    // lowered: degree 7 is F, and its triad F, A♭, C.
    VerifyChord(L"\"root\":7,\"type\":5,\"borrowed\":[-1,1,3,5,6,8,10]", 5, ChordType::Minor, std::nullopt, 0, gMinor);
    VerifyChord(L"\"root\":5,\"type\":7,\"borrowed\":[-1,1,3,5,6,8,10]", 1, ChordType::Major7, std::nullopt, 0, gMinor);
    VerifyChord(L"\"root\":4,\"type\":7,\"borrowed\":[-1,1,3,4,6,8,10]", 11, ChordType::Major7, std::nullopt, 0, gMinor);

    // In C major, bVII from mixolydian.
    VerifyChord(L"\"root\":7,\"type\":5,\"borrowed\":\"mixolydian\"", 10, ChordType::Major);

    // A scale name or list this app can't read: the key's own scale, counted.
    VerifyChord(L"\"root\":5,\"type\":5,\"borrowed\":\"hypothetical\"", 7, ChordType::Major, std::nullopt, 1);
    VerifyChord(L"\"root\":5,\"type\":5,\"borrowed\":[1,2,3]", 7, ChordType::Major, std::nullopt, 1);
}

void HooktheoryPasteTests::KeysAndModesBecomeKeyChanges()
{
    // B Locrian has no scale here: its own steps place the notes (degree 5 is F), and the key
    // shown is B Phrygian. A key change to D Lydian halfway: degree 4 is G♯.
    auto const paste = ReadHooktheoryText(Modern(Key(L"B", L"locrian") + L"," + Key(L"D", L"lydian", 1920),
        L"{\"sd\":\"5\",\"octave\":0,\"startTick\":0,\"durationTicks\":480},"
        L"{\"sd\":\"4\",\"octave\":0,\"startTick\":1920,\"durationTicks\":480}",
        L"{\"root\":1,\"type\":5,\"startTick\":0,\"durationTicks\":1920}"));

    VERIFY_ARE_EQUAL(size_t{ 2 }, paste.Keys.size());
    VERIFY_ARE_EQUAL(11, static_cast<int>(paste.Keys[0].Root));
    VERIFY_IS_TRUE(paste.Keys[0].Scale == ScaleKind::Phrygian);
    VERIFY_ARE_EQUAL(Bar, paste.Keys[1].Tick);
    VERIFY_IS_TRUE(paste.Keys[1].Scale == ScaleKind::Lydian);
    VERIFY_ARE_EQUAL(size_t{ 1 }, paste.ApproximatedKeys);

    VERIFY_ARE_EQUAL(53 + 12, static_cast<int>(paste.Notes.at(0).Number));
    VERIFY_ARE_EQUAL(68, static_cast<int>(paste.Notes.at(1).Number));

    // B Locrian's I is B diminished.
    VERIFY_ARE_EQUAL(11, static_cast<int>(paste.Chords.at(0).Root));
    VERIFY_IS_TRUE(paste.Chords[0].Type == ChordType::Diminished);

    // Every mode the app has, by name, and a flat tonic.
    std::vector<std::pair<std::wstring, ScaleKind>> const modes{
        { L"major", ScaleKind::Major }, { L"minor", ScaleKind::NaturalMinor }, { L"dorian", ScaleKind::Dorian },
        { L"phrygian", ScaleKind::Phrygian }, { L"lydian", ScaleKind::Lydian }, { L"mixolydian", ScaleKind::Mixolydian },
        { L"harmonicMinor", ScaleKind::HarmonicMinor }, { L"aeolian", ScaleKind::NaturalMinor } };

    for (auto const& [name, kind] : modes)
    {
        auto const one = ReadHooktheoryText(Modern(Key(L"Bb", name), L"{\"sd\":\"1\",\"octave\":0,\"startTick\":0,\"durationTicks\":480}", L""));
        VERIFY_IS_TRUE(one.Keys.at(0).Scale == kind);
        VERIFY_ARE_EQUAL(10, static_cast<int>(one.Keys[0].Root));
        VERIFY_ARE_EQUAL(size_t{ 0 }, one.ApproximatedKeys);
    }

    // A first key after the start still starts at 0: what's before it was read in it.
    auto const late = ReadHooktheoryText(Modern(Key(L"E", L"minor", 960), L"{\"sd\":\"1\",\"octave\":0,\"startTick\":0,\"durationTicks\":480}", L""));
    VERIFY_ARE_EQUAL(int64_t{ 0 }, late.Keys.at(0).Tick);
    VERIFY_ARE_EQUAL(64, static_cast<int>(late.Notes.at(0).Number));
}

void HooktheoryPasteTests::BadTextIsRejectedOrSkipped()
{
    // Not Hooktheory's text at all.
    VERIFY_IS_TRUE(ReadHooktheoryText(L"").Status == HooktheoryStatus::NotThisFormat);
    VERIFY_IS_TRUE(ReadHooktheoryText(L"Am | F | C | G").Status == HooktheoryStatus::NotThisFormat);
    VERIFY_IS_TRUE(ReadHooktheoryText(L"40903C00 00000000").Status == HooktheoryStatus::NotThisFormat);
    VERIFY_IS_TRUE(ReadHooktheoryText(L"[1,2,3]").Status == HooktheoryStatus::NotThisFormat);
    VERIFY_IS_TRUE(ReadHooktheoryText(L"{\"notes\":[").Status == HooktheoryStatus::NotThisFormat);
    VERIFY_IS_TRUE(ReadHooktheoryText(L"{\"name\":\"a sequence\",\"tracks\":[]}").Status == HooktheoryStatus::NotThisFormat);
    VERIFY_IS_TRUE(ReadHooktheoryText(L"{\"modern\":{\"version\":\"something-else\",\"payload\":{\"notes\":[]}}}").Status == HooktheoryStatus::NotThisFormat);
    VERIFY_IS_TRUE(ReadHooktheoryText(L"{\"modern\":\"text\",\"notes\":5}").Status == HooktheoryStatus::NotThisFormat);

    // Too long to read.
    std::wstring huge(MaximumHooktheoryTextLength + 1, L' ');
    huge[0] = L'{';
    VERIFY_IS_TRUE(ReadHooktheoryText(huge).Status == HooktheoryStatus::TooLarge);

    // Hooktheory's text with nothing to paste.
    VERIFY_IS_TRUE(ReadHooktheoryText(Modern(Key(L"C", L"major"), L"", L"")).Status == HooktheoryStatus::NothingToPaste);

    // Values of the wrong kind are skipped and counted; the good ones are kept.
    auto const paste = ReadHooktheoryText(Modern(
        Key(L"C", L"major") + L",{\"startTick\":960,\"tonic\":\"H\",\"scale\":\"major\"},\"key\"",
        L"{\"sd\":\"1\",\"octave\":0,\"startTick\":0,\"durationTicks\":480},"
        L"{\"sd\":\"9\",\"octave\":0,\"startTick\":0,\"durationTicks\":480},"
        L"{\"sd\":\"1\",\"octave\":\"up\",\"startTick\":0,\"durationTicks\":480},"
        L"{\"sd\":\"1\",\"octave\":0,\"startTick\":\"soon\",\"durationTicks\":480},"
        L"{\"sd\":\"1\",\"octave\":0,\"startTick\":0,\"durationTicks\":-480},"
        L"{\"sd\":\"1\",\"octave\":0,\"startTick\":1e300,\"durationTicks\":480},"
        L"{\"sd\":\"1\",\"octave\":10,\"startTick\":0,\"durationTicks\":480},"
        L"7,null",
        L"{\"root\":0,\"type\":5,\"startTick\":0,\"durationTicks\":1920},"
        L"{\"root\":\"V\",\"type\":5,\"startTick\":0,\"durationTicks\":1920},"
        L"{\"root\":5,\"type\":5,\"startTick\":1920,\"durationTicks\":1920,\"adds\":\"lots\",\"suspensions\":{}},"
        L"[]"));

    VERIFY_IS_TRUE(paste.Status == HooktheoryStatus::Read);
    VERIFY_ARE_EQUAL(size_t{ 1 }, paste.Notes.size());
    VERIFY_ARE_EQUAL(size_t{ 8 }, paste.SkippedNotes);
    VERIFY_ARE_EQUAL(size_t{ 1 }, paste.Chords.size());
    VERIFY_ARE_EQUAL(size_t{ 3 }, paste.SkippedChords);
    VERIFY_ARE_EQUAL(size_t{ 1 }, paste.ApproximatedChords);
    VERIFY_ARE_EQUAL(size_t{ 2 }, paste.SkippedKeys);
    VERIFY_ARE_EQUAL(size_t{ 1 }, paste.Keys.size());
}

void HooktheoryPasteTests::PastedKeysReplaceTheTimeTheyCover()
{
    // C major, then A minor from bar 3. Paste G minor then D major, a bar each, at bar 2.
    HarmonyTrack harmony{};
    harmony.Keys.push_back(KeyChange{ 0, 0, ScaleKind::Major });
    harmony.Keys.push_back(KeyChange{ Bar * 2, 9, ScaleKind::NaturalMinor });

    PasteKeys(harmony, { KeyChange{ 0, 7, ScaleKind::NaturalMinor }, KeyChange{ Bar, 2, ScaleKind::Major } }, Bar * 2, Bar);

    // A minor, which was in force where the paste ends, starts again there.
    VERIFY_ARE_EQUAL(size_t{ 4 }, harmony.Keys.size());
    VERIFY_ARE_EQUAL(int64_t{ 0 }, harmony.Keys[0].Tick);
    VERIFY_ARE_EQUAL(Bar, harmony.Keys[1].Tick);
    VERIFY_ARE_EQUAL(7, static_cast<int>(harmony.Keys[1].Root));
    VERIFY_ARE_EQUAL(Bar * 2, harmony.Keys[2].Tick);
    VERIFY_ARE_EQUAL(2, static_cast<int>(harmony.Keys[2].Root));
    VERIFY_ARE_EQUAL(Bar * 3, harmony.Keys[3].Tick);
    VERIFY_ARE_EQUAL(9, static_cast<int>(harmony.Keys[3].Root));

    // Pasting the key already in force adds no change.
    HarmonyTrack same{};
    same.Keys.push_back(KeyChange{ 0, 0, ScaleKind::Major });
    PasteKeys(same, { KeyChange{ 0, 0, ScaleKind::Major } }, Bar, Bar);
    VERIFY_ARE_EQUAL(size_t{ 1 }, same.Keys.size());
}
