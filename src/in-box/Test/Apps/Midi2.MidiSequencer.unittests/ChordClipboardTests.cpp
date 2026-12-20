// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ChordClipboardTests.h"

#include "ChordClipboard.h"
#include "ChordSuggest.h"
#include "Harmony.h"
#include "MidiClipFile.h"
#include "NoteClipboard.h"

#include <span>
#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    ChordEvent MakeChord(int64_t tick, int64_t length, uint8_t root, ChordType type, std::optional<uint8_t> bass = std::nullopt)
    {
        ChordEvent chord{};
        chord.Tick = tick;
        chord.Length = length;
        chord.Root = root;
        chord.Type = type;
        chord.Bass = bass;
        return chord;
    }

    std::vector<size_t> All(HarmonyTrack const& harmony)
    {
        std::vector<size_t> indices{};

        for (size_t i = 0; i < harmony.Chords.size(); ++i)
        {
            indices.push_back(i);
        }

        return indices;
    }

    // C, F, G, Am, a bar each, in C major, with a key change to A minor at bar 3.
    HarmonyTrack FourBars()
    {
        HarmonyTrack harmony{};
        harmony.Keys.push_back(KeyChange{ 0, 0, ScaleKind::Major });
        harmony.Keys.push_back(KeyChange{ Bar * 2, 9, ScaleKind::NaturalMinor });
        harmony.Chords.push_back(MakeChord(0, Bar, 0, ChordType::Major));
        harmony.Chords.push_back(MakeChord(Bar, Bar, 5, ChordType::Major));
        harmony.Chords.push_back(MakeChord(Bar * 2, Bar, 7, ChordType::Major));
        harmony.Chords.push_back(MakeChord(Bar * 3, Bar, 9, ChordType::Minor));
        return harmony;
    }

    std::vector<uint8_t> AnotherAppsClipFile(uint16_t ticksPerQuarterNote, std::vector<ClipEvent> events, int64_t endTick)
    {
        ClipFile file{};
        file.TicksPerQuarterNote = ticksPerQuarterNote;
        file.Events = std::move(events);
        file.EndTick = endTick;
        return WriteClipFile(file);
    }
}

void ChordClipboardTests::EveryChordTypeSurvivesTheClipFile()
{
    HarmonyTrack harmony{};
    harmony.Keys.push_back(KeyChange{ 0, 10, ScaleKind::Major });

    // Every type, on every root in turn, some over a bass, starting a beat in.
    for (size_t i = 0; i < midiapp::ChordTypeCount; ++i)
    {
        auto const root = static_cast<uint8_t>(i % 12);
        auto const bass = i % 3 == 0 ? std::optional<uint8_t>{ static_cast<uint8_t>((root + 4) % 12) } : std::nullopt;
        harmony.Chords.push_back(MakeChord(TicksPerQuarterNote + static_cast<int64_t>(i) * 960, 960, root, static_cast<ChordType>(i), bass));
    }

    auto const copied = CopyChords(harmony, All(harmony), ChordCopyContext{});
    auto const pasted = ReadChordsClipFile(copied.ClipFile);

    VERIFY_ARE_EQUAL(static_cast<int>(PastedChordsStatus::Read), static_cast<int>(pasted.Status));
    VERIFY_ARE_EQUAL(size_t{ 0 }, pasted.SkippedChords);
    VERIFY_ARE_EQUAL(size_t{ 0 }, pasted.ApproximatedChords);
    VERIFY_IS_FALSE(pasted.Truncated);
    VERIFY_ARE_EQUAL(midiapp::ChordTypeCount, pasted.Chords.size());
    VERIFY_ARE_EQUAL(static_cast<int64_t>(midiapp::ChordTypeCount) * 960, pasted.Length);

    for (size_t i = 0; i < midiapp::ChordTypeCount; ++i)
    {
        auto expected = harmony.Chords[i];
        expected.Tick -= TicksPerQuarterNote;
        VERIFY_IS_TRUE(pasted.Chords[i] == expected);
    }

    VERIFY_IS_TRUE(copied.Chords == pasted.Chords);
}

void ChordClipboardTests::TheClipFileHasSetChordNameAndClearChord()
{
    auto harmony = FourBars();

    // F, then G, then a gap where Am was.
    harmony.Chords.erase(harmony.Chords.begin() + 3);
    harmony.Chords.push_back(MakeChord(Bar * 3 + Bar / 2, Bar / 2, 2, ChordType::Minor7));

    ChordCopyContext context{};
    context.Group = 5;
    context.BeatsPerMinute = 100.0;
    context.Meter = MeterChange{ 0, 3, 4 };

    auto const copied = CopyChords(harmony, { 3, 1, 2, 1, 99 }, context);

    ClipFile file{};
    VERIFY_IS_TRUE(ReadClipFile(copied.ClipFile, file).Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 2 }, file.Configuration.size());

    double bpm{};
    VERIFY_IS_TRUE(ReadSetTempo(file.Configuration[0], bpm));
    VERIFY_IS_TRUE(bpm > 99.999 && bpm < 100.001);

    // F, G, Clear Chord where G ends, Dm7: Flex Data to the whole group 5.
    VERIFY_ARE_EQUAL(size_t{ 4 }, file.Events.size());

    for (auto const& event : file.Events)
    {
        VERIFY_ARE_EQUAL(0xD5100006u, event.Words[0]);
    }

    VERIFY_ARE_EQUAL(int64_t{ 0 }, file.Events[0].Tick);
    VERIFY_ARE_EQUAL(0x06010000u, file.Events[0].Words[1]);     // F major
    VERIFY_ARE_EQUAL(0x80000000u, file.Events[0].Words[3]);     // the bass is the root
    VERIFY_ARE_EQUAL(Bar, file.Events[1].Tick);
    VERIFY_ARE_EQUAL(Bar * 2, file.Events[2].Tick);
    VERIFY_ARE_EQUAL(0u, file.Events[2].Words[1]);              // Clear Chord
    VERIFY_ARE_EQUAL(Bar * 2 + Bar / 2, file.Events[3].Tick);
    VERIFY_ARE_EQUAL(0x04090000u, file.Events[3].Words[1]);     // D minor 7th
    VERIFY_ARE_EQUAL(Bar * 3, file.EndTick);

    VERIFY_ARE_EQUAL(std::wstring{ L"F | G | N.C. | Dm7" }, copied.Text);

    auto const pasted = ReadChordsClipFile(copied.ClipFile);
    VERIFY_ARE_EQUAL(size_t{ 3 }, pasted.Chords.size());
    VERIFY_ARE_EQUAL(Bar * 3, pasted.Length);
    VERIFY_IS_TRUE(pasted.Chords == copied.Chords);
}

void ChordClipboardTests::AClipFileFromAnotherAppIsScaledAndApproximated()
{
    // At 480 ticks a quarter note: C7 with a raised 9th on channel 3, a pedal chord on D, then
    // G over B with a bass chord, and End of Clip at 1920.
    auto const bytes = AnotherAppsClipFile(480, {
        ClipEvent{ 0, { 0xD0020006u, 0x030D3900u, 0, 0x80000000u }, 4 },
        ClipEvent{ 480, { 0xD0100006u, 0x04170000u, 0, 0x80000000u }, 4 },
        ClipEvent{ 960, { 0xD0100006u, 0x07010000u, 0, 0x02070000u }, 4 },
        ClipEvent{ 1200, { 0x40903C00u, 0xFFFF0000u, 0, 0 }, 2 },
    }, 1920);

    auto const pasted = ReadChordsClipFile(bytes);

    VERIFY_ARE_EQUAL(static_cast<int>(PastedChordsStatus::Read), static_cast<int>(pasted.Status));
    VERIFY_ARE_EQUAL(size_t{ 1 }, pasted.SkippedChords);
    VERIFY_ARE_EQUAL(size_t{ 2 }, pasted.ApproximatedChords);
    VERIFY_ARE_EQUAL(size_t{ 2 }, pasted.Chords.size());
    VERIFY_IS_TRUE(pasted.Chords[0] == MakeChord(0, 960, 0, ChordType::Seventh));
    VERIFY_IS_TRUE(pasted.Chords[1] == MakeChord(1920, 1920, 7, ChordType::Major, uint8_t{ 11 }));
    VERIFY_ARE_EQUAL(int64_t{ 3840 }, pasted.Length);

    // The notes clipboard's clip file has no chords in it.
    Note note{};
    note.Length = 480;
    note.Number = 60;
    auto const notes = ReadChordsClipFile(WriteNotesClipFile({ note }, NoteCopyContext{}));
    VERIFY_ARE_EQUAL(static_cast<int>(PastedChordsStatus::NoChords), static_cast<int>(notes.Status));
}

void ChordClipboardTests::TheTextIsChordNamesABarEach()
{
    auto const harmony = FourBars();

    ChordCopyContext context{};
    auto const copied = CopyChords(harmony, All(harmony), context);
    VERIFY_ARE_EQUAL(std::wstring{ L"C | F | G | Am" }, copied.Text);

    auto const pasted = ReadChordsText(copied.Text, Bar);
    VERIFY_ARE_EQUAL(static_cast<int>(PastedChordsStatus::Read), static_cast<int>(pasted.Status));
    VERIFY_IS_TRUE(pasted.Chords == harmony.Chords);
    VERIFY_ARE_EQUAL(Bar * 4, pasted.Length);

    // Each chord spelled in its key, or as Settings says.
    HarmonyTrack flat{};
    flat.Keys.push_back(KeyChange{ 0, 5, ScaleKind::Major });
    flat.Chords.push_back(MakeChord(0, Bar, 10, ChordType::Major7, uint8_t{ 2 }));
    VERIFY_ARE_EQUAL(std::wstring{ L"B\u266Dmaj7/D" }, CopyChords(flat, { 0 }, context).Text);
    context.Spelling = NoteSpelling::Sharps;
    VERIFY_ARE_EQUAL(std::wstring{ L"A\u266Fmaj7/D" }, CopyChords(flat, { 0 }, context).Text);

    // Two chords to a bar, a repeat, no chord, repeat signs, and typed spellings.
    auto const chart = ReadChordsText(L"|: Am F | % | N.C. | Bbmaj7, C#m7b5 :|\r\n", Bar);
    VERIFY_ARE_EQUAL(size_t{ 5 }, chart.Chords.size());
    VERIFY_IS_TRUE(chart.Chords[0] == MakeChord(0, Bar / 2, 9, ChordType::Minor));
    VERIFY_IS_TRUE(chart.Chords[1] == MakeChord(Bar / 2, Bar / 2, 5, ChordType::Major));
    VERIFY_IS_TRUE(chart.Chords[2] == MakeChord(Bar, Bar, 5, ChordType::Major));
    VERIFY_IS_TRUE(chart.Chords[3] == MakeChord(Bar * 3, Bar / 2, 10, ChordType::Major7));
    VERIFY_IS_TRUE(chart.Chords[4] == MakeChord(Bar * 3 + Bar / 2, Bar / 2, 1, ChordType::HalfDiminished));
    VERIFY_ARE_EQUAL(Bar * 4, chart.Length);

    // Without bars, a chord a bar; a word that isn't a chord takes no time and is counted.
    auto const words = ReadChordsText(L"Dm7 G7 Cmaj7 x", Bar);
    VERIFY_ARE_EQUAL(size_t{ 3 }, words.Chords.size());
    VERIFY_ARE_EQUAL(size_t{ 1 }, words.SkippedChords);
    VERIFY_ARE_EQUAL(Bar * 2, words.Chords[2].Tick);

    // A progression copied from Windows MIDI Multitool pastes as the same chords, a bar each.
    for (auto const& key : { midiapp::MusicKey{ 7, ScaleKind::Major }, midiapp::MusicKey{ 9, ScaleKind::NaturalMinor }, midiapp::MusicKey{ 3, ScaleKind::Major } })
    {
        for (size_t index = 0; index < midiapp::ProgressionCount; ++index)
        {
            auto const id = static_cast<midiapp::ProgressionId>(index);
            auto const chords = midiapp::ProgressionChords(id, key);
            auto const fromChart = ReadChordsText(midiapp::ProgressionText(id, key), Bar);
            VERIFY_ARE_EQUAL(static_cast<int>(PastedChordsStatus::Read), static_cast<int>(fromChart.Status));
            VERIFY_ARE_EQUAL(chords.size(), fromChart.Chords.size());

            for (size_t i = 0; i < chords.size() && i < fromChart.Chords.size(); ++i)
            {
                VERIFY_IS_TRUE(fromChart.Chords[i] == MakeChord(Bar * static_cast<int64_t>(i), Bar, chords[i].Chord.Root, chords[i].Chord.Type, chords[i].Chord.Bass));
            }
        }
    }
}

void ChordClipboardTests::BadDataIsRejectedOrCutShort()
{
    // Not a clip file, an empty span, and one over the limit.
    std::vector<uint8_t> const junk{ 'S', 'M', 'F', '2', 'X', 'X', 'X', 'X', 0, 1, 2 };
    VERIFY_ARE_EQUAL(static_cast<int>(PastedChordsStatus::NotThisFormat), static_cast<int>(ReadChordsClipFile(junk).Status));
    VERIFY_ARE_EQUAL(static_cast<int>(PastedChordsStatus::NotThisFormat), static_cast<int>(ReadChordsClipFile({}).Status));

    std::vector<uint8_t> const huge(MaximumChordClipboardBytes + 1, 0);
    VERIFY_ARE_EQUAL(static_cast<int>(PastedChordsStatus::TooLarge), static_cast<int>(ReadChordsClipFile(huge).Status));

    // A clip file cut off in the middle of its third chord keeps the first two.
    auto const harmony = FourBars();
    auto bytes = CopyChords(harmony, All(harmony), ChordCopyContext{}).ClipFile;
    ClipFile file{};
    VERIFY_IS_TRUE(ReadClipFile(bytes, file).Succeeded());

    // Header, DCTPQ, tempo and time signature with their clockstamps, Start of Clip, then a
    // clockstamp and 16 bytes for each chord.
    auto const firstChord = bytes.size() - 4 * (4 + 16) - 4 - 16;
    bytes.resize(firstChord + 2 * (4 + 16) + 4 + 8);
    auto const cut = ReadChordsClipFile(bytes);
    VERIFY_IS_TRUE(cut.Truncated);
    VERIFY_ARE_EQUAL(size_t{ 2 }, cut.Chords.size());
    VERIFY_IS_TRUE(cut.Chords[0] == harmony.Chords[0]);

    // Messages that look like Set Chord Name but aren't: a bad tonic, a reserved type.
    auto const odd = ReadChordsClipFile(AnotherAppsClipFile(960, {
        ClipEvent{ 0, { 0xD0100006u, 0x09010000u, 0, 0x80000000u }, 4 },
        ClipEvent{ 960, { 0xD0100006u, 0x031C0000u, 0, 0x80000000u }, 4 },
        ClipEvent{ 1920, { 0xD0100006u, 0x05070000u, 0, 0x80000000u }, 4 },
    }, 0));
    VERIFY_ARE_EQUAL(size_t{ 2 }, odd.SkippedChords);
    VERIFY_ARE_EQUAL(size_t{ 1 }, odd.Chords.size());
    VERIFY_IS_TRUE(odd.Chords[0] == MakeChord(1920, Bar, 4, ChordType::Minor));

    // Text: too long, empty, and prose.
    std::wstring const longText(MaximumChordTextLength + 1, L'C');
    VERIFY_ARE_EQUAL(static_cast<int>(PastedChordsStatus::TooLarge), static_cast<int>(ReadChordsText(longText, Bar).Status));
    VERIFY_ARE_EQUAL(static_cast<int>(PastedChordsStatus::NoChords), static_cast<int>(ReadChordsText(L" | \r\n", Bar).Status));
    VERIFY_ARE_EQUAL(static_cast<int>(PastedChordsStatus::NotThisFormat), static_cast<int>(ReadChordsText(L"Call me at 5 today", Bar).Status));
    VERIFY_ARE_EQUAL(static_cast<int>(PastedChordsStatus::NotThisFormat), static_cast<int>(ReadChordsText(L"40903C00 FFFF0000", Bar).Status));

    // More chords than a paste takes.
    std::wstring many{};

    for (size_t i = 0; i < MaximumPastedChords + 5; ++i)
    {
        many += L"C ";
    }

    auto const capped = ReadChordsText(many, TicksPerQuarterNote);
    VERIFY_ARE_EQUAL(MaximumPastedChords, capped.Chords.size());
    VERIFY_ARE_EQUAL(size_t{ 5 }, capped.SkippedChords);
}

void ChordClipboardTests::APasteReplacesTheTimeItCovers()
{
    auto harmony = FourBars();
    auto const keys = harmony.Keys;

    // Dm for a beat, a beat with nothing, then Em for a beat: three beats from beat 3 of bar 1.
    std::vector<ChordEvent> const pasted{
        MakeChord(0, 960, 2, ChordType::Minor),
        MakeChord(1920, 960, 4, ChordType::Minor),
    };

    auto const indices = PasteChords(harmony, pasted, 2880, 1920);

    VERIFY_ARE_EQUAL(size_t{ 2 }, indices.size());
    VERIFY_ARE_EQUAL(size_t{ 1 }, indices[0]);
    VERIFY_ARE_EQUAL(size_t{ 2 }, indices[1]);
    VERIFY_ARE_EQUAL(size_t{ 6 }, harmony.Chords.size());
    VERIFY_IS_TRUE(harmony.Chords[0] == MakeChord(0, 1920, 0, ChordType::Major));
    VERIFY_IS_TRUE(harmony.Chords[1] == MakeChord(1920, 960, 2, ChordType::Minor));
    VERIFY_IS_TRUE(harmony.Chords[2] == MakeChord(3840, 960, 4, ChordType::Minor));
    VERIFY_IS_TRUE(harmony.Chords[3] == MakeChord(4800, 2880, 5, ChordType::Major));
    VERIFY_IS_TRUE(harmony.Keys == keys);

    // Inside one long chord, it splits around the paste.
    HarmonyTrack one{};
    one.Chords.push_back(MakeChord(0, Bar * 4, 0, ChordType::Major));
    auto const inside = PasteChords(one, { MakeChord(0, Bar, 7, ChordType::Seventh) }, Bar, Bar);
    VERIFY_ARE_EQUAL(size_t{ 3 }, one.Chords.size());
    VERIFY_ARE_EQUAL(size_t{ 1 }, inside.front());
    VERIFY_IS_TRUE(one.Chords[0] == MakeChord(0, Bar, 0, ChordType::Major));
    VERIFY_IS_TRUE(one.Chords[2] == MakeChord(Bar * 2, Bar * 2, 0, ChordType::Major));

    // Nothing to paste changes nothing.
    auto const before = one.Chords;
    VERIFY_IS_TRUE(PasteChords(one, {}, Bar, 0).empty());
    VERIFY_IS_TRUE(one.Chords == before);
}

void ChordClipboardTests::SeveralChordsAreDeletedAndMovedTogether()
{
    auto harmony = FourBars();

    VERIFY_IS_TRUE(ChordsTouching(harmony, Bar / 2, Bar + 1) == std::vector<size_t>({ 0, 1 }));
    VERIFY_IS_TRUE(ChordsTouching(harmony, Bar * 3, Bar) == std::vector<size_t>({ 1, 2 }));
    VERIFY_IS_TRUE(ChordsTouching(harmony, Bar, Bar) == std::vector<size_t>({ 1 }));

    // Repeats and indices past the end are ignored.
    auto deleted = harmony;
    DeleteChords(deleted, { 2, 0, 2, 42 });
    VERIFY_ARE_EQUAL(size_t{ 2 }, deleted.Chords.size());
    VERIFY_ARE_EQUAL(uint8_t{ 5 }, deleted.Chords[0].Root);
    VERIFY_ARE_EQUAL(uint8_t{ 9 }, deleted.Chords[1].Root);

    // C and F a bar and a half right: G gives way, and Am is cut to the half bar after F.
    auto moved = harmony;
    auto const indices = MoveChords(moved, { 0, 1 }, Bar + Bar / 2);
    VERIFY_ARE_EQUAL(size_t{ 3 }, moved.Chords.size());
    VERIFY_IS_TRUE(indices == std::vector<size_t>({ 0, 1 }));
    VERIFY_IS_TRUE(moved.Chords[0] == MakeChord(Bar + Bar / 2, Bar, 0, ChordType::Major));
    VERIFY_IS_TRUE(moved.Chords[1] == MakeChord(Bar * 2 + Bar / 2, Bar, 5, ChordType::Major));
    VERIFY_IS_TRUE(moved.Chords[2] == MakeChord(Bar * 3 + Bar / 2, Bar / 2, 9, ChordType::Minor));
    VERIFY_IS_TRUE(moved.Keys == harmony.Keys);

    // Never left of the start.
    auto left = harmony;
    auto const leftIndices = MoveChords(left, { 2, 3 }, -Bar * 10);
    VERIFY_IS_TRUE(leftIndices == std::vector<size_t>({ 0, 1 }));
    VERIFY_ARE_EQUAL(int64_t{ 0 }, left.Chords[0].Tick);
    VERIFY_ARE_EQUAL(uint8_t{ 7 }, left.Chords[0].Root);
    VERIFY_ARE_EQUAL(size_t{ 2 }, left.Chords.size());
}
