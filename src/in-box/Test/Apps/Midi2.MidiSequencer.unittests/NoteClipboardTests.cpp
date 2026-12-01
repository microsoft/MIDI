// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "NoteClipboardTests.h"

#include "NoteClipboard.h"
#include "MidiClipFile.h"

#include <algorithm>
#include <span>
#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    Note MakeNote(int64_t tick, int64_t length, uint8_t channel, uint8_t number, uint16_t velocity, uint16_t releaseVelocity)
    {
        Note note{};
        note.Tick = tick;
        note.Length = length;
        note.Channel = channel;
        note.Number = number;
        note.Velocity = velocity;
        note.ReleaseVelocity = releaseVelocity;
        return note;
    }

    // Two notes on one pitch end to end, a chord tone with MIDI 2.0 velocity 0 (still a note on),
    // and a note with an attribute, Chance and Strum offset. The first starts at beat 2.
    std::vector<Note> Riff()
    {
        auto first = MakeNote(480, 240, 2, 60, 0x1234, 0x4321);
        first.AttributeType = 3;
        first.AttributeData = 0x3C80;
        first.Chance = 50;
        first.StrumOffset = 10;

        return {
            first,
            MakeNote(720, 240, 2, 60, 0xFFFF, 0),
            MakeNote(480, 960, 5, 64, 0, 0x8000),
        };
    }

    NoteCopyContext RiffContext()
    {
        NoteCopyContext context{};
        context.Group = 3;
        context.BeatsPerMinute = 90.0;
        context.Meter = MeterChange{ 0, 3, 4 };
        context.Name = L"Riff";
        return context;
    }

    // What any form should read back: from time 0, in a clip's order, with this app's own fields
    // at their defaults.
    std::vector<Note> RiffFromZero()
    {
        auto notes = Riff();

        for (auto& note : notes)
        {
            note.Tick -= 480;
            note.Chance = 100;
            note.StrumOffset = 0;
        }

        std::stable_sort(notes.begin(), notes.end(), [](Note const& a, Note const& b) { return a.Tick != b.Tick ? a.Tick < b.Tick : a.Number < b.Number; });
        return notes;
    }

    uint32_t WordAt(std::vector<uint8_t> const& bytes, size_t at)
    {
        return (static_cast<uint32_t>(bytes[at]) << 24) | (static_cast<uint32_t>(bytes[at + 1]) << 16) |
            (static_cast<uint32_t>(bytes[at + 2]) << 8) | static_cast<uint32_t>(bytes[at + 3]);
    }
}

void NoteClipboardTests::TheClipFileKeepsEveryMidi2NoteField()
{
    auto const bytes = WriteNotesClipFile(Riff(), RiffContext());
    auto const pasted = ReadNotesClipFile(bytes);

    VERIFY_ARE_EQUAL(static_cast<int>(PastedNotesStatus::Read), static_cast<int>(pasted.Status));
    VERIFY_IS_FALSE(pasted.Truncated);
    VERIFY_ARE_EQUAL(size_t{ 0 }, pasted.SkippedNotes);
    VERIFY_IS_TRUE(pasted.Notes == RiffFromZero());
    VERIFY_ARE_EQUAL(int64_t{ 960 }, pasted.Length);

    // CopyNotes keeps the notes as written, with Chance and Strum offset, for a paste back here.
    auto const copied = CopyNotes(Riff(), RiffContext());
    VERIFY_IS_TRUE(copied.ClipFile == bytes);
    VERIFY_ARE_EQUAL(uint8_t{ 50 }, copied.Notes[0].Chance);
    VERIFY_ARE_EQUAL(int32_t{ 10 }, copied.Notes[0].StrumOffset);
    VERIFY_IS_FALSE(copied.StandardMidiFile.empty());
    VERIFY_IS_FALSE(copied.Text.empty());
}

void NoteClipboardTests::TheClipFileStartsAtTheFirstNoteWithItsTempoAndMeter()
{
    auto context = RiffContext();
    context.Channel = 9;
    auto const bytes = WriteNotesClipFile(Riff(), context);

    // "SMF2CLIP", then a Delta Clockstamp of 0 and 960 ticks per quarter note (M2-116-U 3.2.1).
    VERIFY_IS_TRUE(std::equal(bytes.begin(), bytes.begin() + 8, std::string_view{ "SMF2CLIP" }.begin()));
    VERIFY_ARE_EQUAL(0x00400000u, WordAt(bytes, 8));
    VERIFY_ARE_EQUAL(0x003003C0u, WordAt(bytes, 12));

    ClipFile file{};
    auto const read = ReadClipFile(bytes, file);
    VERIFY_IS_TRUE(read.Succeeded());
    VERIFY_IS_FALSE(read.Truncated);
    VERIFY_ARE_EQUAL(uint16_t{ 960 }, file.TicksPerQuarterNote);

    // The header has one Set Tempo, then one Set Time Signature.
    VERIFY_ARE_EQUAL(size_t{ 2 }, file.Configuration.size());
    double bpm{};
    VERIFY_IS_TRUE(ReadSetTempo(file.Configuration[0], bpm));
    VERIFY_IS_TRUE(bpm > 89.999 && bpm < 90.001);
    MeterChange meter{};
    VERIFY_IS_TRUE(ReadSetTimeSignature(file.Configuration[1], meter));
    VERIFY_ARE_EQUAL(uint8_t{ 3 }, meter.Numerator);
    VERIFY_ARE_EQUAL(uint8_t{ 4 }, meter.Denominator);

    // The clip name, then the notes on the track's group and channel, from the first note.
    VERIFY_ARE_EQUAL(0xDu, file.Events.front().Words[0] >> 28);
    size_t notes{ 0 };

    for (auto const& event : file.Events)
    {
        if ((event.Words[0] >> 28) == 0x4)
        {
            VERIFY_ARE_EQUAL(3u, (event.Words[0] >> 24) & 0x0F);
            VERIFY_ARE_EQUAL(9u, (event.Words[0] >> 16) & 0x0F);
            ++notes;
        }
    }

    VERIFY_ARE_EQUAL(size_t{ 6 }, notes);
    VERIFY_ARE_EQUAL(int64_t{ 960 }, file.EndTick);

    // A copy from a set point starts there, and leaves out notes before it.
    context.StartTick = 600;
    auto const later = ReadNotesClipFile(WriteNotesClipFile(Riff(), context));
    VERIFY_ARE_EQUAL(size_t{ 1 }, later.Notes.size());
    VERIFY_ARE_EQUAL(int64_t{ 120 }, later.Notes[0].Tick);
}

void NoteClipboardTests::AClipFileFromAnotherAppIsScaledAndUpgraded()
{
    // 480 ticks per quarter note and MIDI 1.0 notes, one ended by a note on at velocity 0.
    ClipFile file{};
    file.TicksPerQuarterNote = 480;
    file.Events.push_back(ClipEvent{ 0, { 0x20916264u, 0, 0, 0 }, 1 });
    file.Events.push_back(ClipEvent{ 120, { 0x20B00740u, 0, 0, 0 }, 1 });
    file.Events.push_back(ClipEvent{ 240, { 0x20816240u, 0, 0, 0 }, 1 });
    file.Events.push_back(ClipEvent{ 480, { 0x2091407Fu, 0, 0, 0 }, 1 });
    file.Events.push_back(ClipEvent{ 720, { 0x20914000u, 0, 0, 0 }, 1 });
    file.EndTick = 960;

    auto const pasted = ReadNotesClipFile(WriteClipFile(file));

    VERIFY_ARE_EQUAL(size_t{ 2 }, pasted.Notes.size());
    VERIFY_ARE_EQUAL(int64_t{ 0 }, pasted.Notes[0].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 480 }, pasted.Notes[0].Length);
    VERIFY_ARE_EQUAL(uint8_t{ 1 }, pasted.Notes[0].Channel);
    VERIFY_ARE_EQUAL(static_cast<uint16_t>(ScaleUp(100, 7, 16)), pasted.Notes[0].Velocity);
    VERIFY_ARE_EQUAL(static_cast<uint16_t>(ScaleUp(64, 7, 16)), pasted.Notes[0].ReleaseVelocity);
    VERIFY_ARE_EQUAL(int64_t{ 960 }, pasted.Notes[1].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 480 }, pasted.Notes[1].Length);
    VERIFY_ARE_EQUAL(uint16_t{ 0xFFFF }, pasted.Notes[1].Velocity);
    VERIFY_ARE_EQUAL(int64_t{ 1920 }, pasted.Length);
}

void NoteClipboardTests::TheStandardMidiFileIsFormatZeroWithScaledVelocity()
{
    auto const bytes = WriteNotesStandardMidiFile(Riff(), RiffContext());

    VERIFY_IS_TRUE(bytes.size() > 22);
    VERIFY_IS_TRUE(std::equal(bytes.begin(), bytes.begin() + 4, std::string_view{ "MThd" }.begin()));
    VERIFY_ARE_EQUAL(0x00000001u, WordAt(bytes, 8));            // format 0, one track
    VERIFY_ARE_EQUAL(uint8_t{ 0x03 }, bytes[12]);                 // 960 ticks per quarter note
    VERIFY_ARE_EQUAL(uint8_t{ 0xC0 }, bytes[13]);

    auto const pasted = ReadNotesStandardMidiFile(bytes);
    VERIFY_ARE_EQUAL(static_cast<int>(PastedNotesStatus::Read), static_cast<int>(pasted.Status));

    auto const expected = RiffFromZero();
    VERIFY_ARE_EQUAL(expected.size(), pasted.Notes.size());

    for (size_t i = 0; i < expected.size(); ++i)
    {
        VERIFY_ARE_EQUAL(expected[i].Tick, pasted.Notes[i].Tick);
        VERIFY_ARE_EQUAL(expected[i].Length, pasted.Notes[i].Length);
        VERIFY_ARE_EQUAL(expected[i].Channel, pasted.Notes[i].Channel);
        VERIFY_ARE_EQUAL(expected[i].Number, pasted.Notes[i].Number);

        // 7 bits and back. A note on that would scale to 0 goes out at 1, since 0 is a note off.
        auto const seven = std::max<uint32_t>(1, ScaleDown(expected[i].Velocity, 16, 7));
        VERIFY_ARE_EQUAL(static_cast<uint16_t>(ScaleUp(seven, 7, 16)), pasted.Notes[i].Velocity);
        VERIFY_ARE_EQUAL(uint8_t{ 0 }, pasted.Notes[i].AttributeType);
    }
}

void NoteClipboardTests::TheTextIsUmpWordsOneAStep()
{
    auto context = RiffContext();
    auto const one = std::vector<Note>{ Riff().front() };

    // What MIDI Monitor's Copy as UMP words writes, on group 3 (counted from 0).
    VERIFY_ARE_EQUAL(std::wstring{ L"43923C03 12343C80\r\n43823C00 43210000\r\n" }, WriteNotesText(one, context));

    auto const pasted = ReadNotesText(WriteNotesText(Riff(), context), 240);
    VERIFY_ARE_EQUAL(size_t{ 3 }, pasted.Notes.size());

    // A step apart in the order the note ons came, each a step long.
    VERIFY_ARE_EQUAL(int64_t{ 0 }, pasted.Notes[0].Tick);
    VERIFY_ARE_EQUAL(uint8_t{ 60 }, pasted.Notes[0].Number);
    VERIFY_ARE_EQUAL(uint16_t{ 0x1234 }, pasted.Notes[0].Velocity);
    VERIFY_ARE_EQUAL(uint16_t{ 0x4321 }, pasted.Notes[0].ReleaseVelocity);
    VERIFY_ARE_EQUAL(uint8_t{ 3 }, pasted.Notes[0].AttributeType);
    VERIFY_ARE_EQUAL(uint16_t{ 0x3C80 }, pasted.Notes[0].AttributeData);
    VERIFY_ARE_EQUAL(int64_t{ 240 }, pasted.Notes[0].Length);
    VERIFY_ARE_EQUAL(int64_t{ 240 }, pasted.Notes[1].Tick);
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, pasted.Notes[1].Number);
    VERIFY_ARE_EQUAL(int64_t{ 480 }, pasted.Notes[2].Tick);

    // MIDI 1.0 words too, with 0x, and a note on at velocity 0 as the note off.
    auto const midi1 = ReadNotesText(L"0x20903C64\r\n0x20903C00\r\n", 240);
    VERIFY_ARE_EQUAL(size_t{ 1 }, midi1.Notes.size());
    VERIFY_ARE_EQUAL(static_cast<uint16_t>(ScaleUp(100, 7, 16)), midi1.Notes[0].Velocity);
    VERIFY_ARE_EQUAL(uint16_t{ 0 }, midi1.Notes[0].ReleaseVelocity);

    // Messages that aren't notes aren't notes.
    VERIFY_ARE_EQUAL(static_cast<int>(PastedNotesStatus::NoNotes), static_cast<int>(ReadNotesText(L"20B00740\r\n", 240).Status));
    VERIFY_ARE_EQUAL(static_cast<int>(PastedNotesStatus::NoNotes), static_cast<int>(ReadNotesText(L"Snare: x... x...", 240).Status));
}

void NoteClipboardTests::BadDataIsRejectedOrCutShort()
{
    std::vector<uint8_t> const garbage{ 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    VERIFY_ARE_EQUAL(static_cast<int>(PastedNotesStatus::NotThisFormat), static_cast<int>(ReadNotesClipFile(garbage).Status));
    VERIFY_ARE_EQUAL(static_cast<int>(PastedNotesStatus::NotThisFormat), static_cast<int>(ReadNotesStandardMidiFile(garbage).Status));
    VERIFY_ARE_EQUAL(static_cast<int>(PastedNotesStatus::NotThisFormat), static_cast<int>(ReadNotesClipFile({}).Status));

    // Too big to read at all.
    std::vector<uint8_t> huge(MaximumNoteClipboardBytes + 1, 0);
    std::copy_n("SMF2CLIP", 8, huge.begin());
    VERIFY_ARE_EQUAL(static_cast<int>(PastedNotesStatus::TooLarge), static_cast<int>(ReadNotesClipFile(huge).Status));
    VERIFY_ARE_EQUAL(static_cast<int>(PastedNotesStatus::TooLarge), static_cast<int>(ReadNotesStandardMidiFile(huge).Status));
    VERIFY_ARE_EQUAL(static_cast<int>(PastedNotesStatus::TooLarge), static_cast<int>(ReadNotesText(std::wstring(MaximumNoteClipboardBytes + 1, L'0'), 240).Status));

    // Cut off in the middle of the last message: what came before is kept.
    auto bytes = WriteNotesClipFile(Riff(), RiffContext());
    bytes.resize(bytes.size() - 6);
    auto const cut = ReadNotesClipFile(bytes);
    VERIFY_IS_TRUE(cut.Truncated);
    VERIFY_ARE_EQUAL(size_t{ 3 }, cut.Notes.size());

    // A note past the end of a sequence is left out and counted.
    ClipFile far{};
    far.Events.push_back(ClipEvent{ 0, { 0x40903C00u, 0xC0000000u, 0, 0 }, 2 });
    far.Events.push_back(ClipEvent{ 240, { 0x40803C00u, 0, 0, 0 }, 2 });
    far.Events.push_back(ClipEvent{ 0x80000000ll, { 0x40903E00u, 0xC0000000u, 0, 0 }, 2 });
    far.Events.push_back(ClipEvent{ 0x80000100ll, { 0x40803E00u, 0, 0, 0 }, 2 });
    auto const distant = ReadNotesClipFile(WriteClipFile(far));
    VERIFY_ARE_EQUAL(size_t{ 1 }, distant.Notes.size());
    VERIFY_ARE_EQUAL(size_t{ 1 }, distant.SkippedNotes);

    // Damaged bytes anywhere never throw or crash, in either file format.
    auto const clipFile = WriteNotesClipFile(Riff(), RiffContext());
    auto const smf = WriteNotesStandardMidiFile(Riff(), RiffContext());
    uint32_t seed{ 12345 };

    for (int round = 0; round < 400; ++round)
    {
        auto damaged = (round % 2) == 0 ? clipFile : smf;

        for (int hit = 0; hit < 4; ++hit)
        {
            seed = seed * 1664525u + 1013904223u;
            auto const at = 8 + (seed >> 8) % (damaged.size() - 8);
            damaged[at] = static_cast<uint8_t>(seed >> 24);
        }

        seed = seed * 1664525u + 1013904223u;
        damaged.resize(damaged.size() - (seed >> 16) % 8);

        auto const pasted = (round % 2) == 0 ? ReadNotesClipFile(damaged) : ReadNotesStandardMidiFile(damaged);
        VERIFY_IS_TRUE(pasted.Notes.size() <= MaximumPastedNotes);

        for (auto const& note : pasted.Notes)
        {
            VERIFY_IS_TRUE(note.Tick >= 0 && note.Length >= 1 && note.Number < 128 && note.Channel < 16);
        }
    }
}

void NoteClipboardTests::PastedNotesLandAtThePastePoint()
{
    auto notes = RiffFromZero();
    notes.push_back(MakeNote(SequenceLimits{}.MaximumTick - 10, 5, 0, 70, 0x8000, 0x8000));

    auto const placed = PlacePastedNotes(notes, 1920);

    // The one that would land past the end of a sequence is dropped.
    VERIFY_ARE_EQUAL(size_t{ 3 }, placed.size());
    VERIFY_ARE_EQUAL(int64_t{ 1920 }, placed[0].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 1920 }, placed[1].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 2160 }, placed[2].Tick);
    VERIFY_ARE_EQUAL(uint8_t{ 60 }, placed[0].Number);
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, placed[1].Number);
}
