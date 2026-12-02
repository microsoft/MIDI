// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "BlockChordsTests.h"

#include "GeneratorKinds.h"
#include "SequenceArpeggiator.h"
#include "SequenceBlockChords.h"
#include "SequenceSerializer.h"
#include "SequenceStrum.h"
#include "SequenceTestData.h"

#include <algorithm>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;
using testdata::MakeNote;

namespace
{
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    bool ByTimeThenNote(Note const& a, Note const& b) noexcept
    {
        return a.Tick != b.Tick ? a.Tick < b.Tick : a.Number < b.Number;
    }

    // C major for a bar, then C/E for a bar, on the Key and chords row.
    Sequence SongWithChords()
    {
        Sequence sequence{};
        sequence.Harmony = HarmonyTrack{};
        sequence.Harmony->Chords.push_back(ChordEvent{ 0, Bar, 0, ChordType::Major });
        sequence.Harmony->Chords.push_back(ChordEvent{ Bar, Bar, 0, ChordType::Major, uint8_t{ 4 } });
        return sequence;
    }

    Clip BlockClip(BlockPlay play = BlockPlay::FullChord, BlockRhythm rhythm = BlockRhythm::ChordChange)
    {
        Clip clip{};
        clip.Id = L"block";
        clip.Kind = ClipKind::Generator;
        clip.Length = Bar * 2;
        clip.Seed = 7;
        clip.Generator = MakeBlockChordsGenerator();
        clip.Generator->BlockNotes = play;
        clip.Generator->BlockHits = rhythm;
        return clip;
    }

    std::vector<Note> Play(Sequence const& sequence, Clip const& clip, int64_t from = 0, int64_t to = Bar * 2, uint64_t pass = 0)
    {
        std::vector<Note> notes{};
        ForEachBlockChordNote(sequence, clip, 0, clip.Length, pass, from, to, [&notes](Note const& note) { notes.push_back(note); });
        std::stable_sort(notes.begin(), notes.end(), ByTimeThenNote);
        return notes;
    }

    // The note numbers that start at a tick.
    std::vector<int32_t> At(std::vector<Note> const& notes, int64_t tick)
    {
        std::vector<int32_t> numbers{};

        for (auto const& note : notes)
        {
            if (note.Tick == tick)
            {
                numbers.push_back(note.Number);
            }
        }

        return numbers;
    }

    std::vector<int64_t> Ticks(std::vector<Note> const& notes)
    {
        std::vector<int64_t> ticks{};

        for (auto const& note : notes)
        {
            if (ticks.empty() || ticks.back() != note.Tick)
            {
                ticks.push_back(note.Tick);
            }
        }

        return ticks;
    }

    template <typename T>
    std::wstring Listed(std::vector<T> const& values)
    {
        std::wstring text{};

        for (auto const value : values)
        {
            text += std::to_wstring(value) + L" ";
        }

        return text;
    }

    template <typename T>
    void Same(std::vector<T> const& actual, std::vector<T> const& expected)
    {
        VERIFY_IS_TRUE(actual == expected, (L"got " + Listed(actual) + L"expected " + Listed(expected)).c_str());
    }

    bool SameNotes(std::vector<Note> const& a, std::vector<Note> const& b)
    {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](Note const& x, Note const& y)
        {
            return x.Tick == y.Tick && x.Length == y.Length && x.Number == y.Number && x.Velocity == y.Velocity;
        });
    }
}

void BlockChordsTests::WhatToPlayOnAChordAndASlashChord()
{
    auto const sequence = SongWithChords();

    // As the row plays them: C is C3 under C4 E4 G4, and C/E is E3 under the same.
    struct Expected
    {
        BlockPlay Play;
        std::vector<int32_t> OnC;
        std::vector<int32_t> OnCOverE;
    };

    std::vector<Expected> const cases
    {
        { BlockPlay::FullChord, { 48, 60, 64, 67 }, { 52, 60, 64, 67 } },
        { BlockPlay::Root, { 48 }, { 60 } },
        { BlockPlay::Highest, { 67 }, { 67 } },
        { BlockPlay::Lowest, { 48 }, { 52 } },
        { BlockPlay::RootAndFifth, { 48, 55 }, { 60, 67 } },
        { BlockPlay::Bass, { 48 }, { 52 } },
        { BlockPlay::Third, { 64 }, { 64 } },
        { BlockPlay::WithoutRoot, { 64, 67 }, { 52, 64, 67 } },
        { BlockPlay::EachInTurn, { 48 }, { 52 } },
    };

    for (auto const& expected : cases)
    {
        Log::Comment(String().Format(L"What to play %d", static_cast<int>(expected.Play)));
        auto const notes = Play(sequence, BlockClip(expected.Play));
        Same(At(notes, 0), expected.OnC);
        Same(At(notes, Bar), expected.OnCOverE);
    }

    // A random note is one of the chord's.
    auto const random = Play(sequence, BlockClip(BlockPlay::Random));
    VERIFY_ARE_EQUAL(size_t{ 1 }, At(random, 0).size());
    auto const full = std::vector<int32_t>{ 48, 60, 64, 67 };
    VERIFY_IS_TRUE(std::find(full.begin(), full.end(), At(random, 0).front()) != full.end());
}

void BlockChordsTests::VoicingsStackTheChord()
{
    auto const sequence = SongWithChords();
    auto clip = BlockClip();

    clip.Generator->BlockVoice = BlockVoicing::Close;
    auto notes = Play(sequence, clip);
    Same(At(notes, 0), std::vector<int32_t>{ 60, 64, 67 });
    Same(At(notes, Bar), std::vector<int32_t>{ 52, 60, 64, 67 });

    clip.Generator->BlockVoice = BlockVoicing::Open;
    notes = Play(sequence, clip);
    Same(At(notes, 0), std::vector<int32_t>{ 60, 67, 76 });

    clip.Generator->BlockVoice = BlockVoicing::Drop2;
    notes = Play(sequence, clip);
    Same(At(notes, 0), std::vector<int32_t>{ 52, 60, 67 });
    Same(At(notes, Bar), std::vector<int32_t>{ 40, 52, 60, 67 });
}

void BlockChordsTests::TransposeKeepsNotesInRange()
{
    // Past either end of the range, a note comes back by octaves and keeps its name.
    VERIFY_ARE_EQUAL(uint8_t{ 120 }, TransposeInRange(120, 24));
    VERIFY_ARE_EQUAL(uint8_t{ 5 }, TransposeInRange(5, -24));
    VERIFY_ARE_EQUAL(uint8_t{ 84 }, TransposeInRange(60, 24));

    auto sequence = SongWithChords();
    auto clip = BlockClip();

    clip.Generator->Transpose = 24;
    Same(At(Play(sequence, clip), 0), std::vector<int32_t>{ 72, 84, 88, 91 });

    clip.Generator->Transpose = -48;
    Same(At(Play(sequence, clip), 0), std::vector<int32_t>{ 0, 12, 16, 19 });

    // B major voiced open is B4 F#5 D#6; up four octaves D#6 would be past G9, so it comes back
    // an octave, under F#. Highest is taken after that.
    sequence.Harmony->Chords = { ChordEvent{ 0, Bar * 2, 11, ChordType::Major } };
    clip.Generator->BlockVoice = BlockVoicing::Open;
    clip.Generator->Transpose = 48;
    Same(At(Play(sequence, clip), 0), std::vector<int32_t>{ 119, 123, 126 });

    clip.Generator->BlockNotes = BlockPlay::Highest;
    Same(At(Play(sequence, clip), 0), std::vector<int32_t>{ 126 });

    // The root moves with the transpose.
    clip.Generator->BlockNotes = BlockPlay::Root;
    clip.Generator->Transpose = 3;
    Same(At(Play(sequence, clip), 0), std::vector<int32_t>{ 74 });
}

void BlockChordsTests::RandomAndEachInTurnRepeat()
{
    auto const sequence = SongWithChords();

    for (auto const play : { BlockPlay::Random, BlockPlay::EachInTurn })
    {
        auto clip = BlockClip(play, BlockRhythm::Step);
        clip.Generator->StepTicks = Beat / 2;

        auto const whole = Play(sequence, clip);
        VERIFY_ARE_EQUAL(size_t{ 16 }, whole.size());

        // In small windows, starting anywhere, the same notes.
        std::vector<Note> pieces{};

        for (int64_t from = 0; from < Bar * 2; from += 70)
        {
            auto const piece = Play(sequence, clip, from, from + 70);
            pieces.insert(pieces.end(), piece.begin(), piece.end());
        }

        VERIFY_IS_TRUE(SameNotes(whole, pieces));
        VERIFY_IS_TRUE(SameNotes(whole, Play(sequence, clip)));

        // Not changing each pass, every pass plays the first one.
        VERIFY_IS_TRUE(SameNotes(whole, Play(sequence, clip, 0, Bar * 2, 3)));
    }

    // Each in turn climbs the chord a hit at a time, and starts again with a new chord.
    auto clip = BlockClip(BlockPlay::EachInTurn, BlockRhythm::Beat);
    auto const notes = Play(sequence, clip);
    std::vector<int32_t> numbers{};

    for (auto const& note : notes)
    {
        numbers.push_back(note.Number);
    }

    Same(numbers, std::vector<int32_t>{ 48, 60, 64, 67, 52, 60, 64, 67 });

    // A random note changes with the seed, and with the pass when it changes each pass.
    auto random = BlockClip(BlockPlay::Random, BlockRhythm::Step);
    random.Generator->StepTicks = Beat / 4;
    auto const first = Play(sequence, random);
    random.Seed = 8;
    VERIFY_IS_FALSE(SameNotes(first, Play(sequence, random)));
    random.Seed = 7;
    random.Generator->ChangesEachPass = true;
    VERIFY_IS_TRUE(SameNotes(first, Play(sequence, random, 0, Bar * 2, 0)));
    VERIFY_IS_FALSE(SameNotes(first, Play(sequence, random, 0, Bar * 2, 1)));
}

void BlockChordsTests::RhythmHitsWhereItShould()
{
    auto sequence = SongWithChords();

    Same(Ticks(Play(sequence, BlockClip())), std::vector<int64_t>{ 0, Bar });
    Same(Ticks(Play(sequence, BlockClip(BlockPlay::FullChord, BlockRhythm::Beat))), std::vector<int64_t>{ 0, Beat, Beat * 2, Beat * 3, Bar, Bar + Beat, Bar + Beat * 2, Bar + Beat * 3 });
    Same(Ticks(Play(sequence, BlockClip(BlockPlay::FullChord, BlockRhythm::Bar))), std::vector<int64_t>{ 0, Bar });

    auto stepped = BlockClip(BlockPlay::Root, BlockRhythm::Step);
    stepped.Generator->StepTicks = Beat * 2;
    Same(Ticks(Play(sequence, stepped)), std::vector<int64_t>{ 0, Beat * 2, Bar, Bar + Beat * 2 });

    // A pattern: X plays, x plays softer, - rests.
    auto patterned = BlockClip(BlockPlay::Root, BlockRhythm::Pattern);
    patterned.Generator->StepTicks = Beat / 2;
    patterned.Generator->BlockPattern = L"X-x-";
    auto const hits = Play(sequence, patterned, 0, Bar);
    Same(Ticks(hits), std::vector<int64_t>{ 0, Beat, Beat * 2, Beat * 3 });
    VERIFY_ARE_EQUAL(patterned.Generator->VelocityHigh, hits[0].Velocity);
    VERIFY_ARE_EQUAL(patterned.Generator->VelocityLow, hits[1].Velocity);

    // In 3/4, beats and bars follow the meter.
    sequence.Meter = { MeterChange{ 0, 3, 4 } };
    sequence.Harmony->Chords = { ChordEvent{ 0, Bar * 2, 0, ChordType::Major } };
    auto barred = BlockClip(BlockPlay::Root, BlockRhythm::Bar);
    Same(Ticks(Play(sequence, barred)), std::vector<int64_t>{ 0, Beat * 3, Beat * 6 });

    // A chord that starts between hits waits for the next one, unless it plays as it starts.
    sequence.Meter.clear();
    sequence.Harmony->Chords = { ChordEvent{ 0, Beat * 3, 0, ChordType::Major }, ChordEvent{ Beat * 3, Bar * 2 - Beat * 3, 7, ChordType::Major } };
    Same(Ticks(Play(sequence, barred)), std::vector<int64_t>{ 0, Bar });
    barred.Generator->BlockOnChange = true;
    Same(Ticks(Play(sequence, barred)), std::vector<int64_t>{ 0, Beat * 3, Bar });
}

void BlockChordsTests::NoteLengthAndHold()
{
    auto const sequence = SongWithChords();

    // As each chord starts, a whole chord lasts as long as the chord.
    auto clip = BlockClip(BlockPlay::Root);
    VERIFY_ARE_EQUAL(Bar, Play(sequence, clip).front().Length);

    // On the beat, a percent of a beat, and never past the chord.
    clip.Generator->BlockHits = BlockRhythm::Beat;
    clip.Generator->NoteLength = 50;
    VERIFY_ARE_EQUAL(Beat / 2, Play(sequence, clip).front().Length);
    clip.Generator->NoteLength = 1600;
    VERIFY_ARE_EQUAL(Bar, Play(sequence, clip).front().Length);

    // Hold: until the next hit.
    clip.Generator->BlockHold = true;
    VERIFY_ARE_EQUAL(Beat, Play(sequence, clip).front().Length);
}

void BlockChordsTests::FollowsEditsToTheChordRow()
{
    auto sequence = SongWithChords();
    auto const clip = BlockClip(BlockPlay::Root);
    Same(At(Play(sequence, clip), 0), std::vector<int32_t>{ 48 });

    sequence.Harmony->Chords[0].Root = 2;
    sequence.Harmony->Chords[0].Type = ChordType::Minor;
    Same(At(Play(sequence, clip), 0), std::vector<int32_t>{ 50 });

    // No chord, nothing to play.
    sequence.Harmony->Chords.clear();
    VERIFY_IS_TRUE(Play(sequence, clip).empty());
}

void BlockChordsTests::FollowsAnotherTrack()
{
    Sequence sequence{};

    Clip held{};
    held.Id = L"held";
    held.Length = Bar * 2;
    held.Notes = { MakeNote(0, Bar, 57), MakeNote(0, Bar, 60), MakeNote(0, Bar, 64), MakeNote(Bar, Bar, 55), MakeNote(Bar, Bar, 59), MakeNote(Bar, Bar, 62) };
    sequence.Clips.push_back(held);

    Track track{};
    track.Id = L"piano";
    track.Timeline.push_back(Placement{ L"held", 0, 0 });
    sequence.Tracks.push_back(track);

    auto clip = BlockClip();
    clip.Generator->ArpSource = ArpeggiatorSource::Track;
    clip.Generator->ArpTrackId = L"piano";
    clip.Generator->StepTicks = Beat;

    // As written plays the track's notes; a change of chord plays as it comes.
    auto notes = Play(sequence, clip);
    Same(At(notes, 0), std::vector<int32_t>{ 57, 60, 64 });
    Same(At(notes, Bar), std::vector<int32_t>{ 55, 59, 62 });

    // Close stacks them from the lowest note's name.
    clip.Generator->BlockVoice = BlockVoicing::Close;
    Same(At(Play(sequence, clip), 0), std::vector<int32_t>{ 69, 72, 76 });
}

void BlockChordsTests::MakeNotesBakesTheChords()
{
    auto const sequence = SongWithChords();
    auto clip = BlockClip(BlockPlay::Random, BlockRhythm::Beat);
    clip.Generator->Transpose = -12;

    VERIFY_IS_TRUE(PlaysAlong(clip));
    VERIFY_IS_FALSE(PlaysHeldKeys(clip));

    auto const made = MakeNotesFromArpeggiator(sequence, clip, Placement{ clip.Id, 0, 0 });
    VERIFY_IS_TRUE(made.Kind == ClipKind::Notes);

    auto baked = made.Notes;
    std::stable_sort(baked.begin(), baked.end(), ByTimeThenNote);
    VERIFY_IS_TRUE(SameNotes(Play(sequence, clip), baked));
}

void BlockChordsTests::SettingsRoundTrip()
{
    Sequence sequence{};

    auto block = BlockClip(BlockPlay::EachInTurn, BlockRhythm::Pattern);
    auto& generator = *block.Generator;
    generator.BlockPattern = L"X-xX";
    generator.BlockVoice = BlockVoicing::Drop2;
    generator.BlockOnChange = true;
    generator.BlockHold = true;
    generator.Transpose = -24;
    generator.ArpSource = ArpeggiatorSource::Track;
    generator.ArpTrackId = L"t";
    generator.VelocityLow = 20000;
    generator.VelocityHigh = 60000;
    sequence.Clips.push_back(block);

    Clip strum{};
    strum.Id = L"strum";
    strum.Kind = ClipKind::Generator;
    strum.Generator = MakeStrumGenerator();
    strum.Generator->Transpose = 12;
    sequence.Clips.push_back(strum);

    Track track{};
    track.Id = L"t";
    track.Timeline = { Placement{ L"block", 0, 0 }, Placement{ L"strum", Bar * 2, 0 } };
    sequence.Tracks.push_back(track);

    auto const text = WriteSequenceJson(sequence);

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, read).Succeeded());

    auto const readBlock = FindClip(read, L"block");
    VERIFY_IS_NOT_NULL(readBlock);
    VERIFY_IS_TRUE(readBlock->Generator.has_value());

    auto expected = generator;
    expected.Unknown = nullptr;
    auto actual = *readBlock->Generator;
    actual.Unknown = nullptr;
    VERIFY_IS_TRUE(actual.Type == GeneratorType::BlockChords);
    VERIFY_IS_TRUE(actual.BlockHits == expected.BlockHits && actual.BlockPattern == expected.BlockPattern && actual.BlockNotes == expected.BlockNotes &&
        actual.BlockVoice == expected.BlockVoice && actual.BlockOnChange == expected.BlockOnChange && actual.BlockHold == expected.BlockHold &&
        actual.Transpose == expected.Transpose && actual.ArpSource == expected.ArpSource && actual.ArpTrackId == expected.ArpTrackId &&
        actual.VelocityLow == expected.VelocityLow && actual.VelocityHigh == expected.VelocityHigh);

    auto const readStrum = FindClip(read, L"strum");
    VERIFY_IS_NOT_NULL(readStrum);
    VERIFY_ARE_EQUAL(12, static_cast<int>(readStrum->Generator->Transpose));

    // A file that comes back the same.
    VERIFY_ARE_EQUAL(text, WriteSequenceJson(read));

    // A Strum without a transpose doesn't write one, so it reads as older files did.
    sequence.Clips[1].Generator->Transpose = 0;
    auto const fewer = WriteSequenceJson(sequence);
    auto const first = fewer.find(L"\"transpose\"");
    VERIFY_IS_TRUE(first != std::wstring::npos && fewer.find(L"\"transpose\"", first + 1) == std::wstring::npos);
}

void BlockChordsTests::StrumTransposes()
{
    Sequence sequence{};
    sequence.Harmony = HarmonyTrack{};
    sequence.Harmony->Chords.push_back(ChordEvent{ 0, Bar, 0, ChordType::Major });

    Clip clip{};
    clip.Id = L"strum";
    clip.Kind = ClipKind::Generator;
    clip.Length = Bar;
    clip.Generator = MakeStrumGenerator();
    clip.Generator->StrumPattern = L"D";
    clip.Generator->StepTicks = Bar;
    clip.Generator->StrumHand = 0;

    auto const play = [&]()
    {
        std::vector<int32_t> numbers{};
        ForEachStrumNote(sequence, clip, 0, Bar, 0, 0, Bar, [&numbers](Note const& note) { numbers.push_back(note.Number); });
        std::sort(numbers.begin(), numbers.end());
        return numbers;
    };

    auto const plain = play();
    VERIFY_IS_FALSE(plain.empty());

    // Two octaves down, the same shape.
    clip.Generator->Transpose = -24;
    auto expected = plain;

    for (auto& number : expected)
    {
        number = TransposeInRange(number, -24);
    }

    std::sort(expected.begin(), expected.end());
    Same(play(), expected);
}

void BlockChordsTests::KnowsWhenThereAreNoChords()
{
    auto sequence = SongWithChords();

    // A pattern that's all rests still has chords to play: the lane can say why it's quiet.
    auto clip = BlockClip(BlockPlay::FullChord, BlockRhythm::Pattern);
    clip.Generator->BlockPattern = L"----";
    VERIFY_IS_TRUE(Play(sequence, clip).empty());
    VERIFY_IS_TRUE(HasChordsToPlay(sequence, clip, 0, clip.Length));

    // A chord only after the pass ends doesn't count.
    sequence.Harmony->Chords = { ChordEvent{ Bar * 2, Bar, 0, ChordType::Major } };
    VERIFY_IS_FALSE(HasChordsToPlay(sequence, clip, 0, clip.Length));
    VERIFY_IS_TRUE(HasChordsToPlay(sequence, clip, Bar * 2, Bar * 4));

    // No chords on the row, and a track that isn't there.
    sequence.Harmony->Chords.clear();
    VERIFY_IS_FALSE(HasChordsToPlay(sequence, clip, 0, clip.Length));
    clip.Generator->ArpSource = ArpeggiatorSource::Track;
    clip.Generator->ArpTrackId = L"missing";
    VERIFY_IS_FALSE(HasChordsToPlay(sequence, clip, 0, clip.Length));

    // A Strum asks the same, and keys held come live.
    Clip strum{};
    strum.Id = L"strum";
    strum.Kind = ClipKind::Generator;
    strum.Length = Bar;
    strum.Generator = MakeStrumGenerator();
    strum.Generator->ArpSource = ArpeggiatorSource::Chords;
    VERIFY_IS_FALSE(HasChordsToPlay(sequence, strum, 0, strum.Length));
    sequence.Harmony->Chords = { ChordEvent{ 0, Bar, 7, ChordType::Major } };
    VERIFY_IS_TRUE(HasChordsToPlay(sequence, strum, 0, strum.Length));
    sequence.Harmony->Chords.clear();
    strum.Generator->ArpSource = ArpeggiatorSource::Held;
    VERIFY_IS_TRUE(HasChordsToPlay(sequence, strum, 0, strum.Length));
}

void BlockChordsTests::OctaveBounceStartsEachChordLow()
{
    auto const sequence = SongWithChords();

    // Just the root, every beat: low, high, low, high, and the next chord starts low again.
    auto clip = BlockClip(BlockPlay::Root, BlockRhythm::Beat);
    clip.Generator->OctaveBounce = true;
    auto const notes = Play(sequence, clip);

    Same(At(notes, 0), { 48 });
    Same(At(notes, Beat), { 60 });
    Same(At(notes, Beat * 2), { 48 });
    Same(At(notes, Beat * 3), { 60 });
    Same(At(notes, Bar), { 60 });
    Same(At(notes, Bar + Beat), { 72 });

    // Off, every hit plays the same note.
    clip.Generator->OctaveBounce = false;
    Same(At(Play(sequence, clip), Beat), { 48 });
}
