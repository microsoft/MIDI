// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "NoteFieldTests.h"

#include "GeneratorParts.h"
#include "NoteFieldText.h"

#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    std::vector<DrumName> const Drums{
        { 35, L"Acoustic kick" },
        { 37, L"Side stick" },
        { 38, L"Acoustic snare" },
        { 40, L"Electric snare" },
        { 42, L"Closed hi-hat" },
        { 49, L"Crash cymbal 1" },
        { 57, L"Crash cymbal 2" },
    };

    std::optional<uint8_t> Melodic(std::wstring_view text)
    {
        return ParseNoteField(text, false, Drums);
    }

    std::optional<uint8_t> Drum(std::wstring_view text)
    {
        return ParseNoteField(text, true, Drums);
    }

    void VerifyNote(std::optional<uint8_t> const& value, uint8_t expected)
    {
        VERIFY_IS_TRUE(value.has_value());
        VERIFY_ARE_EQUAL(static_cast<int32_t>(expected), static_cast<int32_t>(value.value_or(255)));
    }

    Note At(int64_t tick, uint8_t number)
    {
        Note note{};
        note.Tick = tick;
        note.Length = 120;
        note.Number = number;
        note.Velocity = 40000;
        return note;
    }

    ChordEvent Chord(int64_t tick, uint8_t root)
    {
        ChordEvent chord{};
        chord.Tick = tick;
        chord.Length = 1920;
        chord.Root = root;
        return chord;
    }
}

void NoteFieldTests::NumbersAndNoteNamesAreRead()
{
    VerifyNote(Melodic(L"52"), 52);
    VerifyNote(Melodic(L"E2"), 52);
    VerifyNote(Melodic(L"c#3"), 61);
    VerifyNote(Melodic(L"C#3"), 61);
    VerifyNote(Melodic(L"Db3"), 61);
    VerifyNote(Melodic(L"  E2 52 "), 52);
    VerifyNote(Melodic(L"E2 (52)"), 52);
    VerifyNote(Melodic(L"C-2 0"), 0);

    // What the field shows wins over the name: the number is the note.
    VerifyNote(Melodic(L"E2 60"), 60);

    VERIFY_IS_FALSE(Melodic(L"128").has_value());
    VERIFY_IS_FALSE(Melodic(L"H2").has_value());
    VERIFY_IS_FALSE(Melodic(L"").has_value());

    VERIFY_ARE_EQUAL(0, static_cast<int32_t>(MoveNote(5, -12)));
    VERIFY_ARE_EQUAL(127, static_cast<int32_t>(MoveNote(120, 12)));
    VERIFY_ARE_EQUAL(53, static_cast<int32_t>(MoveNote(52, 1)));
}

void NoteFieldTests::DrumNamesAreReadOnlyOnDrumFields()
{
    VerifyNote(Drum(L"side"), 37);
    VerifyNote(Drum(L"Side stick 37"), 37);
    VerifyNote(Drum(L"SIDE STICK"), 37);

    // A word of a name, the lowest number first.
    VerifyNote(Drum(L"snare"), 38);

    // A name that ends in a number is that drum, not note 2.
    VerifyNote(Drum(L"crash cymbal 2"), 57);
    VerifyNote(Drum(L"crash"), 49);

    // Numbers and note names still work on a drum field.
    VerifyNote(Drum(L"38"), 38);
    VerifyNote(Drum(L"E2"), 52);

    VERIFY_IS_FALSE(Melodic(L"side").has_value());
    VERIFY_IS_FALSE(Drum(L"cowbell").has_value());
}

void NoteFieldTests::TheTextFollowsTheNoteNamesSetting()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"C#3 61" }, NoteFieldText(61, false, Drums, NoteSpelling::Sharps));
    VERIFY_ARE_EQUAL(std::wstring{ L"Db3 61" }, NoteFieldText(61, false, Drums, NoteSpelling::Flats));

    // No key to follow here, so following the key gives sharps, as the labels always have.
    VERIFY_ARE_EQUAL(std::wstring{ L"C#3 61" }, NoteFieldText(61, false, Drums, NoteSpelling::FollowKey));
    VERIFY_ARE_EQUAL(std::wstring{ L"E2 52" }, NoteFieldText(52, false, Drums, NoteSpelling::Flats));
    VERIFY_ARE_EQUAL(std::wstring{ L"C-2 0" }, NoteFieldText(0, false, Drums, NoteSpelling::Sharps));

    // A drum field names the drums it has names for, and spells the rest as notes.
    VERIFY_ARE_EQUAL(std::wstring{ L"Side stick 37" }, NoteFieldText(37, true, Drums, NoteSpelling::Sharps));
    VERIFY_ARE_EQUAL(std::wstring{ L"Gb0 30" }, NoteFieldText(30, true, Drums, NoteSpelling::Flats));
    VERIFY_ARE_EQUAL(std::wstring{ L"C#1 37" }, NoteFieldText(37, false, Drums, NoteSpelling::Sharps));

    // Whatever the field shows reads back as the same note.
    for (auto const spelling : { NoteSpelling::Sharps, NoteSpelling::Flats })
    {
        for (int32_t number = 0; number <= 127; ++number)
        {
            for (auto const drums : { false, true })
            {
                VerifyNote(ParseNoteField(NoteFieldText(static_cast<uint8_t>(number), drums, Drums, spelling), drums, Drums), static_cast<uint8_t>(number));
            }
        }
    }
}

void NoteFieldTests::FindingADrumListsWholeNamesFirst()
{
    VERIFY_ARE_EQUAL(Drums.size(), FindDrums(L"", Drums).size());
    VERIFY_ARE_EQUAL(std::vector<uint8_t>({ 49, 57 }), FindDrums(L"Cr", Drums));

    // "Side stick" starts with s; the snares only have a word that does.
    VERIFY_ARE_EQUAL(std::vector<uint8_t>({ 37, 38, 40 }), FindDrums(L"s", Drums));
    VERIFY_ARE_EQUAL(std::vector<uint8_t>({ 42 }), FindDrums(L"hat", Drums));
    VERIFY_ARE_EQUAL(std::vector<uint8_t>({ 42 }), FindDrums(L"42", Drums));
    VERIFY_IS_TRUE(FindDrums(L"43", Drums).empty());

    VERIFY_IS_TRUE(GeneralMidiDrumGroup(36) == DrumGroup::KicksAndSnares);
    VERIFY_IS_TRUE(GeneralMidiDrumGroup(46) == DrumGroup::HiHats);
    VERIFY_IS_TRUE(GeneralMidiDrumGroup(50) == DrumGroup::Toms);
    VERIFY_IS_TRUE(GeneralMidiDrumGroup(57) == DrumGroup::Cymbals);
    VERIFY_IS_TRUE(GeneralMidiDrumGroup(56) == DrumGroup::Percussion);
}

void NoteFieldTests::ListenHearsNoteOnsInBothProtocols()
{
    uint32_t const midi1On[]{ 0x21933C64 };
    auto const heard = NoteOnIn(midi1On, 1);
    VERIFY_IS_TRUE(heard.has_value());
    VERIFY_ARE_EQUAL(60, static_cast<int32_t>(heard->Number));
    VERIFY_ARE_EQUAL(1, static_cast<int32_t>(heard->Group));
    VERIFY_ARE_EQUAL(3, static_cast<int32_t>(heard->Channel));

    // A MIDI 1.0 note-on with no velocity is a note-off.
    uint32_t const midi1Silent[]{ 0x20903C00 };
    VERIFY_IS_FALSE(NoteOnIn(midi1Silent, 1).has_value());

    uint32_t const midi1Off[]{ 0x20803C40 };
    VERIFY_IS_FALSE(NoteOnIn(midi1Off, 1).has_value());

    uint32_t const midi2On[]{ 0x40954000, 0xC0000000 };
    auto const heard2 = NoteOnIn(midi2On, 2);
    VERIFY_IS_TRUE(heard2.has_value());
    VERIFY_ARE_EQUAL(64, static_cast<int32_t>(heard2->Number));
    VERIFY_ARE_EQUAL(5, static_cast<int32_t>(heard2->Channel));

    VERIFY_IS_FALSE(NoteOnIn(midi2On, 1).has_value());

    uint32_t const clock[]{ 0x10F80000 };
    VERIFY_IS_FALSE(NoteOnIn(clock, 1).has_value());
    VERIFY_IS_FALSE(NoteOnIn(nullptr, 0).has_value());
}

void NoteFieldTests::ListenHearsNoteOffsInBothProtocols()
{
    uint32_t const midi1Off[]{ 0x21833C40 };
    auto const heard = NoteOffIn(midi1Off, 1);
    VERIFY_IS_TRUE(heard.has_value());
    VERIFY_ARE_EQUAL(60, static_cast<int32_t>(heard->Number));
    VERIFY_ARE_EQUAL(1, static_cast<int32_t>(heard->Group));
    VERIFY_ARE_EQUAL(3, static_cast<int32_t>(heard->Channel));

    // A MIDI 1.0 note-on with no velocity is a note-off. In MIDI 2.0 it's still a note-on.
    uint32_t const midi1Silent[]{ 0x20903C00 };
    VERIFY_IS_TRUE(NoteOffIn(midi1Silent, 1).has_value());

    uint32_t const midi2SilentOn[]{ 0x40903C00, 0x00000000 };
    VERIFY_IS_FALSE(NoteOffIn(midi2SilentOn, 2).has_value());

    uint32_t const midi1On[]{ 0x20903C64 };
    VERIFY_IS_FALSE(NoteOffIn(midi1On, 1).has_value());

    uint32_t const midi2Off[]{ 0x40854000, 0x00000000 };
    auto const heard2 = NoteOffIn(midi2Off, 2);
    VERIFY_IS_TRUE(heard2.has_value());
    VERIFY_ARE_EQUAL(64, static_cast<int32_t>(heard2->Number));
    VERIFY_ARE_EQUAL(5, static_cast<int32_t>(heard2->Channel));

    VERIFY_IS_FALSE(NoteOffIn(midi2Off, 1).has_value());

    uint32_t const pressure[]{ 0x20A03C40 };
    VERIFY_IS_FALSE(NoteOffIn(pressure, 1).has_value());
    VERIFY_IS_FALSE(NoteOffIn(nullptr, 0).has_value());
}

void NoteFieldTests::PickerKeysAreFoundWhereTheyAreDrawn()
{
    VERIFY_ARE_EQUAL(48, static_cast<int32_t>(PickerFirstNote(52)));
    VERIFY_ARE_EQUAL(71, static_cast<int32_t>(PickerLastNote(48)));
    VERIFY_ARE_EQUAL(127, static_cast<int32_t>(PickerLastNote(PickerFirstNote(127))));

    // Two octaves, 14 white keys of 10 each.
    VERIFY_ARE_EQUAL(48, PianoKeyAt(48, 71, 140, 60, 5, 50));
    VERIFY_ARE_EQUAL(49, PianoKeyAt(48, 71, 140, 60, 10, 10));
    VERIFY_ARE_EQUAL(50, PianoKeyAt(48, 71, 140, 60, 15, 50));
    VERIFY_ARE_EQUAL(50, PianoKeyAt(48, 71, 140, 60, 15, 10));
    VERIFY_ARE_EQUAL(71, PianoKeyAt(48, 71, 140, 60, 139, 50));
    VERIFY_ARE_EQUAL(-1, PianoKeyAt(48, 71, 140, 60, 141, 50));

    for (int32_t note = 48; note <= 71; ++note)
    {
        auto const box = PianoKeyBox(48, 71, 140, 60, static_cast<uint8_t>(note));
        VERIFY_ARE_EQUAL(note, PianoKeyAt(48, 71, 140, 60, box.X + box.Width / 2, box.Height - 2));
        VERIFY_ARE_EQUAL(IsBlackPianoKey(note), box.Black);
    }
}

void GeneratorPartsTests::BlockChordsDimsKeysYouHold()
{
    VERIFY_IS_FALSE(GeneratorOffersSource(GeneratorType::BlockChords, ArpeggiatorSource::Held));
    VERIFY_IS_TRUE(GeneratorOffersSource(GeneratorType::BlockChords, ArpeggiatorSource::Chords));
    VERIFY_IS_TRUE(GeneratorOffersSource(GeneratorType::BlockChords, ArpeggiatorSource::Track));
    VERIFY_IS_TRUE(GeneratorOffersSource(GeneratorType::Strum, ArpeggiatorSource::Held));
    VERIFY_IS_TRUE(GeneratorOffersSource(GeneratorType::Arpeggiator, ArpeggiatorSource::Held));
    VERIFY_IS_FALSE(GeneratorOffersSource(GeneratorType::Euclidean, ArpeggiatorSource::Chords));

    VERIFY_ARE_EQUAL(48, static_cast<int32_t>(ClampTranspose(60)));
    VERIFY_ARE_EQUAL(-48, static_cast<int32_t>(ClampTranspose(-100)));
}

void GeneratorPartsTests::TheNextChordsAreShownThenCounted()
{
    HarmonyTrack harmony{};

    for (int64_t i = 0; i < 10; ++i)
    {
        harmony.Chords.push_back(Chord(i * 1920, static_cast<uint8_t>(i % 12)));
    }

    // From the middle of the second chord: it's still sounding, so it's first.
    auto const ahead = ChordsBetween(&harmony, 1920 + 960, 1920 * 9, 5);
    VERIFY_ARE_EQUAL(size_t{ 5 }, ahead.Shown.size());
    VERIFY_ARE_EQUAL(int64_t{ 1920 }, ahead.Shown.front().Tick);
    VERIFY_ARE_EQUAL(size_t{ 3 }, ahead.More);

    VERIFY_IS_TRUE(ChordsBetween(nullptr, 0, 1920, 5).Shown.empty());
    VERIFY_IS_TRUE(ChordsBetween(&harmony, 1920 * 20, 1920 * 30, 5).Shown.empty());
}

void GeneratorPartsTests::TheLitNotesAreTheFirstChordFromTheTick()
{
    // Two strummed chords: the notes of each start a little apart.
    std::vector<Note> const notes{ At(960, 55), At(964, 59), At(968, 62), At(0, 48), At(4, 52), At(8, 55), At(8, 52) };

    VERIFY_ARE_EQUAL(std::vector<uint8_t>({ 48, 52, 55 }), ChordNotesFrom(notes, 0, 240));
    VERIFY_ARE_EQUAL(std::vector<uint8_t>({ 55, 59, 62 }), ChordNotesFrom(notes, 500, 240));

    // Past the last note, the first chord.
    VERIFY_ARE_EQUAL(std::vector<uint8_t>({ 48, 52, 55 }), ChordNotesFrom(notes, 5000, 240));
    VERIFY_IS_TRUE(ChordNotesFrom({}, 0, 240).empty());
}
