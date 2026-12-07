// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "NoteToolsTests.h"

#include "NoteTools.h"
#include "SequenceTestData.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;
using testdata::MakeNote;

namespace
{
    constexpr std::array<bool, 12> CMajor{ true, false, true, false, true, true, false, true, false, true, false, true };

    // The notes with the result applied, in start then note order.
    std::vector<Note> Applied(std::vector<Note> notes, NoteToolResult const& result)
    {
        for (auto const& removed : result.Removed)
        {
            auto const found = std::find(notes.begin(), notes.end(), removed);
            VERIFY_IS_TRUE(found != notes.end(), L"a removed note was one of the notes");

            if (found != notes.end())
            {
                notes.erase(found);
            }
        }

        notes.insert(notes.end(), result.Added.begin(), result.Added.end());
        std::sort(notes.begin(), notes.end(), [](Note const& a, Note const& b) { return a.Tick != b.Tick ? a.Tick < b.Tick : a.Number < b.Number; });
        return notes;
    }

    std::vector<int32_t> Numbers(std::vector<Note> const& notes)
    {
        std::vector<int32_t> numbers{};

        for (auto const& note : notes)
        {
            numbers.push_back(note.Number);
        }

        return numbers;
    }

    std::vector<Note> Triad(int64_t tick, uint8_t a, uint8_t b, uint8_t c)
    {
        return { MakeNote(tick, 480, a), MakeNote(tick, 480, b), MakeNote(tick, 480, c) };
    }
}

void NoteToolsTests::CurvesStartAtZeroAndEndAtOne()
{
    for (auto const shape : { CurveShape::Straight, CurveShape::FastFirst, CurveShape::SlowFirst, CurveShape::SCurve })
    {
        VERIFY_ARE_EQUAL(0.0, ShapeCurve(shape, 0.0, 0.7));
        VERIFY_ARE_EQUAL(1.0, ShapeCurve(shape, 1.0, 0.7));
        VERIFY_ARE_EQUAL(0.5, ShapeCurve(shape, 0.5, 0.0));
    }

    VERIFY_IS_GREATER_THAN(ShapeCurve(CurveShape::FastFirst, 0.5, 0.5), 0.5);
    VERIFY_IS_LESS_THAN(ShapeCurve(CurveShape::SlowFirst, 0.5, 0.5), 0.5);
}

void NoteToolsTests::ChordsAreFoundByStartTime()
{
    NoteToolContext context{};

    // 120 BPM: 30 ms is about 58 ticks.
    std::vector<Note> notes{ MakeNote(0, 480, 67), MakeNote(20, 480, 60), MakeNote(50, 480, 64), MakeNote(200, 480, 72) };
    auto const chords = FindChords(notes, context, 30.0);

    VERIFY_ARE_EQUAL(size_t{ 2 }, chords.size());
    VERIFY_IS_TRUE((Numbers(chords[0]) == std::vector<int32_t>{ 60, 64, 67 }));
    VERIFY_IS_TRUE((Numbers(chords[1]) == std::vector<int32_t>{ 72 }));
}

void NoteToolsTests::QuantizeWithStrengthSwingAndKeep()
{
    NoteToolContext context{};
    std::vector<Note> notes{ MakeNote(250, 100, 60) };

    QuantizeSettings settings{};
    VERIFY_ARE_EQUAL(int64_t{ 240 }, Applied(notes, Quantize(notes, context, settings))[0].Tick);

    settings.Strength = 0.5;
    VERIFY_ARE_EQUAL(int64_t{ 245 }, Applied(notes, Quantize(notes, context, settings))[0].Tick);

    // Within a tenth of the grid it stays put.
    settings.Strength = 1.0;
    settings.Keep = 0.1;
    VERIFY_IS_TRUE(Quantize(notes, context, settings).Empty());

    // 75% swing on sixteenths puts the second sixteenth of each pair at 360.
    settings.Keep = 0;
    settings.Swing = 0.75;
    std::vector<Note> swung{ MakeNote(350, 100, 60), MakeNote(470, 100, 62) };
    auto const result = Applied(swung, Quantize(swung, context, settings));
    VERIFY_ARE_EQUAL(int64_t{ 360 }, result[0].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 480 }, result[1].Tick);
}

void NoteToolsTests::QuantizeEnds()
{
    NoteToolContext context{};
    std::vector<Note> notes{ MakeNote(10, 225, 60) };

    QuantizeSettings settings{};
    settings.Ends = true;
    auto const result = Applied(notes, Quantize(notes, context, settings));
    VERIFY_ARE_EQUAL(int64_t{ 0 }, result[0].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 240 }, result[0].Length);

    // Without it, the length stays.
    settings.Ends = false;
    VERIFY_ARE_EQUAL(int64_t{ 225 }, Applied(notes, Quantize(notes, context, settings))[0].Length);
}

void NoteToolsTests::HumanizeIsRepeatableAndTighterOnTheBeat()
{
    NoteToolContext context{};
    std::vector<Note> notes{};

    for (int64_t i = 0; i < 64; ++i)
    {
        notes.push_back(MakeNote(i * 960, 240, 60));            // on the beat
        notes.push_back(MakeNote(i * 960 + 600, 240, 64));      // off it
    }

    HumanizeSettings settings{};
    settings.TimingMs = 20;
    settings.VelocityPercent = 0;
    settings.Seed = 7;

    auto const first = Humanize(notes, context, settings);
    auto const second = Humanize(notes, context, settings);
    VERIFY_IS_FALSE(first.Empty());
    VERIFY_IS_TRUE(first.Added == second.Added);

    settings.Seed = 8;
    VERIFY_IS_FALSE(Humanize(notes, context, settings).Added == first.Added);

    // 20 ms at 120 BPM is 38.4 ticks; on the beat it's about a third of that.
    for (size_t i = 0; i < first.Removed.size(); ++i)
    {
        auto const moved = std::llabs(first.Added[i].Tick - first.Removed[i].Tick);
        auto const onBeat = first.Removed[i].Tick % 960 == 0;
        VERIFY_IS_LESS_THAN_OR_EQUAL(moved, onBeat ? 14LL : 39LL);
        VERIFY_ARE_EQUAL(first.Removed[i].Velocity, first.Added[i].Velocity);
    }
}

void NoteToolsTests::GrooveFromAnotherClip()
{
    NoteToolContext context{};
    std::vector<Note> source{ MakeNote(0, 100, 36, 60000), MakeNote(270, 100, 36, 30000), MakeNote(480, 100, 36, 60000), MakeNote(750, 100, 36, 30000) };

    auto const groove = ExtractGroove(source, context, 240);
    VERIFY_ARE_EQUAL(size_t{ 16 }, groove.Offsets.size());
    VERIFY_ARE_EQUAL(30.0, groove.Offsets[1]);
    VERIFY_ARE_EQUAL(0.0, groove.Offsets[2]);

    std::vector<Note> notes{ MakeNote(240, 100, 60, 45000), MakeNote(3840 + 240, 100, 60, 45000), MakeNote(480, 100, 60, 45000) };
    GrooveSettings settings{};
    settings.VelocityStrength = 1.0;
    auto const result = Applied(notes, ApplyGroove(notes, context, groove, settings));

    VERIFY_ARE_EQUAL(int64_t{ 270 }, result[0].Tick);
    VERIFY_ARE_EQUAL(uint16_t{ 30000 }, result[0].Velocity);
    VERIFY_ARE_EQUAL(int64_t{ 480 }, result[1].Tick);
    VERIFY_ARE_EQUAL(uint16_t{ 60000 }, result[1].Velocity);
    VERIFY_ARE_EQUAL(int64_t{ 3840 + 270 }, result[2].Tick);
}

void NoteToolsTests::TimeFeelKeepsTheFirstStartAndLastEnd()
{
    std::vector<Note> notes{ MakeNote(0, 240, 60), MakeNote(960, 240, 62), MakeNote(1920, 240, 64) };

    TimeFeelSettings settings{};
    auto const faster = Applied(notes, TimeFeel(notes, settings));
    VERIFY_ARE_EQUAL(int64_t{ 0 }, faster[0].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 2160 }, faster[2].Tick + faster[2].Length);
    VERIFY_IS_GREATER_THAN(faster[1].Tick, int64_t{ 960 });

    settings.SpeedUp = false;
    auto const slower = Applied(notes, TimeFeel(notes, settings));
    VERIFY_IS_LESS_THAN(slower[1].Tick, int64_t{ 960 });
}

void NoteToolsTests::RatchetRepeatsInsideTheNote()
{
    std::vector<Note> notes{ MakeNote(0, 960, 38, 40000) };

    RatchetSettings settings{};
    settings.EndVelocity = 0.5;
    auto const result = Ratchet(notes, settings);

    VERIFY_ARE_EQUAL(size_t{ 1 }, result.Removed.size());
    VERIFY_ARE_EQUAL(size_t{ 4 }, result.Added.size());

    for (size_t i = 0; i < 4; ++i)
    {
        VERIFY_ARE_EQUAL(static_cast<int64_t>(i) * 240, result.Added[i].Tick);
        VERIFY_ARE_EQUAL(int64_t{ 120 }, result.Added[i].Length);
    }

    VERIFY_ARE_EQUAL(uint16_t{ 40000 }, result.Added.front().Velocity);
    VERIFY_ARE_EQUAL(uint16_t{ 20000 }, result.Added.back().Velocity);
}

void NoteToolsTests::TrillUsesTheKeyOrAWholeStep()
{
    std::vector<Note> notes{ MakeNote(0, 960, 60), MakeNote(960, 960, 64), MakeNote(1920, 960, 66) };

    TrillSettings settings{};
    settings.Step = 240;
    settings.EndOnMain = false;

    NoteToolContext context{};
    context.InKey = CMajor;
    auto const inKey = Applied(notes, Trill(notes, context, settings));

    // C to D, E to F, and F sharp (outside the key) to G.
    VERIFY_IS_TRUE((Numbers(inKey) == std::vector<int32_t>{ 60, 62, 60, 62, 64, 65, 64, 65, 66, 67, 66, 67 }));

    auto const noKey = Applied(notes, Trill(notes, NoteToolContext{}, settings));
    VERIFY_IS_TRUE((Numbers(noKey) == std::vector<int32_t>{ 60, 62, 60, 62, 64, 66, 64, 66, 66, 68, 66, 68 }));

    settings.Interval = TrillInterval::MinorThird;
    VERIFY_ARE_EQUAL(int32_t{ 63 }, static_cast<int32_t>(Trill({ notes[0] }, context, settings).Added[1].Number));

    settings.Interval = TrillInterval::Custom;
    settings.CustomSemitones = 5;
    VERIFY_ARE_EQUAL(int32_t{ 65 }, static_cast<int32_t>(Trill({ notes[0] }, context, settings).Added[1].Number));
}

void NoteToolsTests::TrillStartsAndEndsWhereAsked()
{
    std::vector<Note> notes{ MakeNote(0, 960, 60, 40000) };

    TrillSettings settings{};
    settings.Interval = TrillInterval::WholeStep;
    settings.Step = 240;
    settings.Gate = 1.0;
    settings.UpperVelocity = 0.5;

    // Four steps would end on the upper note, so the last main note is held for two.
    auto ends = Applied(notes, Trill(notes, NoteToolContext{}, settings));
    VERIFY_IS_TRUE((Numbers(ends) == std::vector<int32_t>{ 60, 62, 60 }));
    VERIFY_ARE_EQUAL(int64_t{ 480 }, ends[2].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 480 }, ends[2].Length);
    VERIFY_ARE_EQUAL(uint16_t{ 40000 }, ends[0].Velocity);
    VERIFY_ARE_EQUAL(uint16_t{ 20000 }, ends[1].Velocity);

    settings.EndOnMain = false;
    VERIFY_IS_TRUE((Numbers(Applied(notes, Trill(notes, NoteToolContext{}, settings))) == std::vector<int32_t>{ 60, 62, 60, 62 }));

    settings.StartOnUpper = true;
    VERIFY_IS_TRUE((Numbers(Applied(notes, Trill(notes, NoteToolContext{}, settings))) == std::vector<int32_t>{ 62, 60, 62, 60 }));

    settings.EndOnMain = true;
    VERIFY_IS_TRUE((Numbers(Applied(notes, Trill(notes, NoteToolContext{}, settings))) == std::vector<int32_t>{ 62, 60, 62, 60 }));
}

void NoteToolsTests::TrillSpeedsAndShortNotes()
{
    std::vector<Note> notes{ MakeNote(0, 960, 60) };

    TrillSettings settings{};
    settings.EndOnMain = false;

    for (auto const& [step, count] : std::vector<std::pair<int64_t, size_t>>{ { 240, 4 }, { 120, 8 }, { 160, 6 }, { 80, 12 }, { 60, 16 } })
    {
        settings.Step = step;
        auto const result = Trill(notes, NoteToolContext{}, settings);
        VERIFY_ARE_EQUAL(count, result.Added.size());
        VERIFY_ARE_EQUAL(step, result.Added[1].Tick);
    }

    settings.ByCount = true;
    settings.Count = 5;
    auto const counted = Trill(notes, NoteToolContext{}, settings);
    VERIFY_ARE_EQUAL(size_t{ 5 }, counted.Added.size());
    VERIFY_ARE_EQUAL(int64_t{ 192 }, counted.Added[1].Tick);

    // Speeding up: the gaps get shorter.
    settings.ByCount = false;
    settings.Step = 120;
    settings.Spacing = CurveShape::FastFirst;
    auto const faster = Applied(notes, Trill(notes, NoteToolContext{}, settings));
    VERIFY_IS_GREATER_THAN(faster[1].Tick - faster[0].Tick, faster[7].Tick - faster[6].Tick);

    // Loose timing is the same for the same seed, and keeps the notes in order.
    settings.Spacing = CurveShape::Straight;
    settings.Loose = 1.0;
    auto const loose = Trill(notes, NoteToolContext{}, settings);
    VERIFY_IS_TRUE(loose.Added == Trill(notes, NoteToolContext{}, settings).Added);
    auto reseeded = settings;
    ++reseeded.Seed;
    VERIFY_IS_FALSE(loose.Added == Trill(notes, NoteToolContext{}, reseeded).Added);

    for (size_t i = 1; i < loose.Added.size(); ++i)
    {
        VERIFY_IS_GREATER_THAN(loose.Added[i].Tick, loose.Added[i - 1].Tick);
    }

    // Too short for two notes of the trill, or with an upper note past 127: left alone.
    settings.Loose = 0.0;
    settings.Step = 240;
    std::vector<Note> mixed{ MakeNote(0, 400, 60), MakeNote(0, 960, 126), MakeNote(960, 960, 64) };
    settings.Interval = TrillInterval::WholeStep;
    auto const some = Trill(mixed, NoteToolContext{}, settings);
    VERIFY_ARE_EQUAL(size_t{ 1 }, some.Removed.size());
    VERIFY_ARE_EQUAL(int32_t{ 64 }, static_cast<int32_t>(some.Removed[0].Number));
}

void NoteToolsTests::TrillKeepsTheNotesOtherValues()
{
    auto note = MakeNote(480, 960, 60, 30000, 5);
    note.ReleaseVelocity = 1234;
    note.Chance = 70;
    note.AttributeType = 3;
    note.AttributeData = static_cast<uint16_t>((60 << 9) | 5);
    note.StrumOffset = 10;

    TrillSettings settings{};
    settings.Interval = TrillInterval::WholeStep;
    auto const result = Trill({ note }, NoteToolContext{}, settings);
    VERIFY_IS_GREATER_THAN(result.Added.size(), size_t{ 2 });

    for (auto const& part : result.Added)
    {
        VERIFY_ARE_EQUAL(uint8_t{ 5 }, part.Channel);
        VERIFY_ARE_EQUAL(uint16_t{ 1234 }, part.ReleaseVelocity);
        VERIFY_ARE_EQUAL(uint8_t{ 70 }, part.Chance);
        VERIFY_ARE_EQUAL(uint8_t{ 3 }, part.AttributeType);
        VERIFY_ARE_EQUAL(int32_t{ 0 }, part.StrumOffset);
        VERIFY_IS_TRUE(part.Tick >= 480 && part.Tick + part.Length <= 1440);
    }

    // The Pitch 7.9 attribute moves with the upper note.
    VERIFY_ARE_EQUAL(static_cast<uint16_t>((60 << 9) | 5), result.Added[0].AttributeData);
    VERIFY_ARE_EQUAL(static_cast<uint16_t>((62 << 9) | 5), result.Added[1].AttributeData);
}

void NoteToolsTests::LegatoFixedAndPercentLengths()
{
    std::vector<Note> notes{ MakeNote(0, 100, 60), MakeNote(0, 100, 64), MakeNote(480, 100, 67) };

    LengthSettings settings{};
    settings.Ticks = 0;
    auto legato = Applied(notes, SetLengths(notes, settings));
    VERIFY_ARE_EQUAL(int64_t{ 480 }, legato[0].Length);
    VERIFY_ARE_EQUAL(int64_t{ 480 }, legato[1].Length);
    VERIFY_ARE_EQUAL(int64_t{ 100 }, legato[2].Length);

    settings.Ticks = 30;
    VERIFY_ARE_EQUAL(int64_t{ 450 }, Applied(notes, SetLengths(notes, settings))[0].Length);

    settings.Mode = LengthMode::Fixed;
    settings.Ticks = 300;
    for (auto const& note : Applied(notes, SetLengths(notes, settings)))
    {
        VERIFY_ARE_EQUAL(int64_t{ 300 }, note.Length);
    }

    settings.Mode = LengthMode::Percent;
    settings.Percent = 50;
    for (auto const& note : Applied(notes, SetLengths(notes, settings)))
    {
        VERIFY_ARE_EQUAL(int64_t{ 50 }, note.Length);
    }
}

void NoteToolsTests::CleanUpFixesOverlapsDuplicatesAndShortNotes()
{
    NoteToolContext context{};
    std::vector<Note> notes{ MakeNote(0, 500, 60, 30000), MakeNote(240, 100, 60, 30000), MakeNote(240, 100, 60, 50000), MakeNote(1000, 5, 62) };

    VERIFY_ARE_EQUAL(size_t{ 2 }, CountSameNoteOverlaps(notes));

    CleanUpSettings settings{};
    settings.Short = true;
    auto const result = Applied(notes, CleanUp(notes, context, settings));

    VERIFY_ARE_EQUAL(size_t{ 2 }, result.size());
    VERIFY_ARE_EQUAL(int64_t{ 240 }, result[0].Length);
    VERIFY_ARE_EQUAL(uint16_t{ 50000 }, result[1].Velocity);
    VERIFY_ARE_EQUAL(size_t{ 0 }, CountSameNoteOverlaps(result));

    // A different channel isn't the same note.
    std::vector<Note> channels{ MakeNote(0, 500, 60, 30000, 0), MakeNote(240, 100, 60, 30000, 1) };
    VERIFY_IS_TRUE(CleanUp(channels, context, CleanUpSettings{}).Empty());
}

void NoteToolsTests::TransposeInKeyStaysInTheKey()
{
    NoteToolContext context{};
    context.InKey = CMajor;

    std::vector<Note> notes{ MakeNote(0, 100, 60), MakeNote(100, 100, 64), MakeNote(200, 100, 71), MakeNote(300, 100, 61) };

    VERIFY_IS_TRUE((Numbers(Applied(notes, TransposeInKey(notes, context, 2))) == std::vector<int32_t>{ 64, 67, 74, 65 }));
    VERIFY_IS_TRUE((Numbers(Applied(notes, TransposeInKey(notes, context, 1))) == std::vector<int32_t>{ 62, 65, 72, 63 }));
    VERIFY_IS_TRUE((Numbers(Applied(notes, TransposeInKey(notes, context, -1))) == std::vector<int32_t>{ 59, 62, 69, 60 }));
    VERIFY_IS_TRUE((Numbers(Applied(notes, TransposeInKey(notes, context, 7))) == std::vector<int32_t>{ 72, 76, 83, 73 }));

    // Without a key, by semitones.
    context.InKey.reset();
    VERIFY_IS_TRUE((Numbers(Applied(notes, TransposeInKey(notes, context, 2))) == std::vector<int32_t>{ 62, 66, 73, 63 }));
}

void NoteToolsTests::FitToChordsUsesTheChordThenTheKey()
{
    NoteToolContext context{};
    context.InKey = CMajor;
    context.Chords.push_back({ 0, 1920, { true, false, false, false, true, false, false, true, false, false, false, false } });

    std::vector<Note> notes{ MakeNote(0, 480, 62), MakeNote(600, 100, 62), MakeNote(2000, 480, 65), MakeNote(2400, 480, 66) };

    auto const all = Applied(notes, FitToChords(notes, context, FitWhich::All));
    VERIFY_IS_TRUE((Numbers(all) == std::vector<int32_t>{ 60, 60, 65, 65 }));

    auto const onBeats = Applied(notes, FitToChords(notes, context, FitWhich::OnBeats));
    VERIFY_IS_TRUE((Numbers(onBeats) == std::vector<int32_t>{ 60, 62, 65, 66 }));

    auto const longNotes = Applied(notes, FitToChords(notes, context, FitWhich::Long));
    VERIFY_IS_TRUE((Numbers(longNotes) == std::vector<int32_t>{ 62, 62, 65, 66 }));
}

void NoteToolsTests::VoicingInversionsDropsAndOctaves()
{
    NoteToolContext context{};
    auto const triad = Triad(0, 60, 64, 67);

    VERIFY_IS_TRUE((Numbers(Applied(triad, Voice(triad, context, VoicingKind::InversionUp))) == std::vector<int32_t>{ 64, 67, 72 }));
    VERIFY_IS_TRUE((Numbers(Applied(triad, Voice(triad, context, VoicingKind::InversionDown))) == std::vector<int32_t>{ 55, 60, 64 }));
    VERIFY_IS_TRUE((Numbers(Applied(triad, Voice(triad, context, VoicingKind::Open))) == std::vector<int32_t>{ 60, 67, 76 }));
    VERIFY_IS_TRUE((Numbers(Applied(triad, Voice(triad, context, VoicingKind::OctaveBelow))) == std::vector<int32_t>{ 48, 60, 64, 67 }));

    auto const wide = Triad(0, 48, 64, 79);
    VERIFY_IS_TRUE((Numbers(Applied(wide, Voice(wide, context, VoicingKind::Close))) == std::vector<int32_t>{ 48, 52, 55 }));

    auto seventh = Triad(0, 60, 64, 67);
    seventh.push_back(MakeNote(0, 480, 71));
    VERIFY_IS_TRUE((Numbers(Applied(seventh, Voice(seventh, context, VoicingKind::Drop2))) == std::vector<int32_t>{ 55, 60, 64, 71 }));
    VERIFY_IS_TRUE((Numbers(Applied(seventh, Voice(seventh, context, VoicingKind::Drop3))) == std::vector<int32_t>{ 52, 60, 67, 71 }));

    // A lone note isn't a chord to invert.
    std::vector<Note> single{ MakeNote(0, 480, 60) };
    VERIFY_IS_TRUE(Voice(single, context, VoicingKind::InversionUp).Empty());
}

void NoteToolsTests::SmoothVoiceLeadingMovesLittle()
{
    NoteToolContext context{};
    std::vector<Note> notes = Triad(0, 60, 64, 67);

    for (auto const& note : Triad(960, 65, 69, 72))
    {
        notes.push_back(note);
    }

    for (auto const& note : Triad(1920, 67, 71, 74))
    {
        notes.push_back(note);
    }

    auto const result = Applied(notes, Voice(notes, context, VoicingKind::SmoothLeading));
    auto const numbers = Numbers(result);

    // C stays; F becomes C F A; G moves no more than six semitones in all from there.
    VERIFY_IS_TRUE((std::vector<int32_t>(numbers.begin(), numbers.begin() + 3) == std::vector<int32_t>{ 60, 64, 67 }));
    VERIFY_IS_TRUE((std::vector<int32_t>(numbers.begin() + 3, numbers.begin() + 6) == std::vector<int32_t>{ 60, 65, 69 }));

    auto moved{ 0 };

    for (size_t i = 0; i < 3; ++i)
    {
        moved += std::abs(numbers[6 + i] - numbers[3 + i]);
    }

    VERIFY_IS_LESS_THAN_OR_EQUAL(moved, 6);

    for (size_t i = 0; i < result.size(); ++i)
    {
        VERIFY_ARE_EQUAL(int64_t{ 480 }, result[i].Length);
    }
}

void NoteToolsTests::MirrorAndReverse()
{
    NoteToolContext context{};
    context.InKey = CMajor;

    std::vector<Note> notes{ MakeNote(0, 240, 64), MakeNote(480, 480, 62) };

    VERIFY_IS_TRUE((Numbers(Applied(notes, Mirror(notes, context, 60, false))) == std::vector<int32_t>{ 56, 58 }));
    VERIFY_IS_TRUE((Numbers(Applied(notes, Mirror(notes, context, 60, true))) == std::vector<int32_t>{ 57, 59 }));

    auto const reversed = Applied(notes, Reverse(notes));
    VERIFY_ARE_EQUAL(int64_t{ 0 }, reversed[0].Tick);
    VERIFY_ARE_EQUAL(uint8_t{ 62 }, reversed[0].Number);
    VERIFY_ARE_EQUAL(int64_t{ 720 }, reversed[1].Tick);
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, reversed[1].Number);
}

void NoteToolsTests::ValuesSetRampAccentAndChance()
{
    NoteToolContext context{};
    std::vector<Note> notes{ MakeNote(0, 100, 60, 32768), MakeNote(480, 100, 60, 32768), MakeNote(960, 100, 60, 32768), MakeNote(1920, 100, 60, 32768) };

    ValueSettings settings{};
    settings.First = 25;
    for (auto const& note : Applied(notes, SetValues(notes, context, settings)))
    {
        VERIFY_ARE_EQUAL(uint16_t{ 16384 }, note.Velocity);
    }

    settings.Mode = ValueMode::Ramp;
    settings.First = 0;
    settings.Second = 100;
    auto const ramp = Applied(notes, SetValues(notes, context, settings));
    VERIFY_ARE_EQUAL(uint16_t{ 512 }, ramp[0].Velocity, L"never quieter than 1 in 7 bits");
    VERIFY_ARE_EQUAL(uint16_t{ 16384 }, ramp[1].Velocity);
    VERIFY_ARE_EQUAL(uint16_t{ 65535 }, ramp[3].Velocity);

    settings.Mode = ValueMode::Accent;
    settings.First = 10;
    auto const accent = Applied(notes, SetValues(notes, context, settings));
    VERIFY_IS_LESS_THAN(std::abs(static_cast<int32_t>(accent[0].Velocity) - 45875), 2);
    VERIFY_ARE_EQUAL(uint16_t{ 32768 }, accent[1].Velocity);
    VERIFY_IS_LESS_THAN(std::abs(static_cast<int32_t>(accent[2].Velocity) - 39322), 2);

    settings.Target = ValueTarget::Chance;
    settings.Mode = ValueMode::Set;
    settings.First = 25;
    for (auto const& note : Applied(notes, SetValues(notes, context, settings)))
    {
        VERIFY_ARE_EQUAL(uint8_t{ 25 }, note.Chance);
        VERIFY_ARE_EQUAL(uint16_t{ 32768 }, note.Velocity);
    }

    settings.Target = ValueTarget::ReleaseVelocity;
    settings.First = 40;
    for (auto const& note : Applied(notes, SetValues(notes, context, settings)))
    {
        VERIFY_ARE_EQUAL(uint16_t{ 26214 }, note.ReleaseVelocity);
    }
}

void NoteToolsTests::SelectingTopBottomEveryNthAndInvert()
{
    NoteToolContext context{};
    context.InKey = CMajor;

    std::vector<Note> all = Triad(0, 60, 64, 67);
    all.push_back(MakeNote(480, 240, 72, 20000));
    all.push_back(MakeNote(960, 240, 55));
    all.push_back(MakeNote(960, 240, 61));

    auto const pick = [&](SelectKind kind, std::vector<Note> const& selection = {})
    {
        SelectSettings settings{};
        settings.Kind = kind;
        return Numbers(SelectNotes(all, selection, context, settings));
    };

    VERIFY_IS_TRUE((pick(SelectKind::TopOfChords) == std::vector<int32_t>{ 67, 72, 61 }));
    VERIFY_IS_TRUE((pick(SelectKind::BottomOfChords) == std::vector<int32_t>{ 60, 72, 55 }));
    VERIFY_IS_TRUE((pick(SelectKind::EveryNth) == std::vector<int32_t>{ 60, 67, 55 }));
    VERIFY_IS_TRUE((pick(SelectKind::OffBeats) == std::vector<int32_t>{ 72 }));
    VERIFY_IS_TRUE((pick(SelectKind::OutsideKey) == std::vector<int32_t>{ 61 }));
    VERIFY_IS_TRUE((pick(SelectKind::VelocityRange) == std::vector<int32_t>{ 72 }));

    std::vector<Note> selection{ all[0], all[1] };
    VERIFY_IS_TRUE((pick(SelectKind::Invert, selection) == std::vector<int32_t>{ 67, 72, 55, 61 }));
    VERIFY_IS_TRUE((pick(SelectKind::SameNotes, { all[0] }) == std::vector<int32_t>{ 60 }));
}

void NoteToolsTests::SelectingAroundThePlayheadAndByPitch()
{
    NoteToolContext context{};

    // The first note still sounds at 960, but it starts before it.
    std::vector<Note> all{ MakeNote(0, 2000, 60), MakeNote(480, 240, 64), MakeNote(960, 240, 67), MakeNote(960, 240, 72), MakeNote(1440, 240, 48) };

    auto const pick = [&](SelectKind kind, std::vector<Note> const& selection, double low = 0.0, double high = 0.0)
    {
        SelectSettings settings{};
        settings.Kind = kind;
        settings.Tick = 960;
        settings.Low = low;
        settings.High = high;
        return Numbers(SelectNotes(all, selection, context, settings));
    };

    VERIFY_IS_TRUE((pick(SelectKind::StartsBefore, {}) == std::vector<int32_t>{ 60, 64 }));
    VERIFY_IS_TRUE((pick(SelectKind::StartsFrom, {}) == std::vector<int32_t>{ 67, 72, 48 }));

    // The playhead choices look at the whole clip, whatever is selected.
    VERIFY_IS_TRUE((pick(SelectKind::StartsFrom, { all[0] }) == std::vector<int32_t>{ 67, 72, 48 }));

    VERIFY_IS_TRUE((pick(SelectKind::PitchRange, {}, 60, 70) == std::vector<int32_t>{ 60, 64, 67 }));
    VERIFY_IS_TRUE((pick(SelectKind::PitchRange, {}, 70, 60) == std::vector<int32_t>{ 60, 64, 67 }));

    // The pitch range picks from the selection, the way the velocity range does.
    VERIFY_IS_TRUE((pick(SelectKind::PitchRange, { all[1], all[3] }, 60, 70) == std::vector<int32_t>{ 64 }));
}

void NoteToolsTests::MovingANoteStartKeepsItsEnd()
{
    auto const note = MakeNote(960, 480, 60);

    auto moved = MoveNoteStart(note, -240, 60);
    VERIFY_ARE_EQUAL(720, moved.Tick);
    VERIFY_ARE_EQUAL(720, moved.Length);

    moved = MoveNoteStart(note, 240, 60);
    VERIFY_ARE_EQUAL(1200, moved.Tick);
    VERIFY_ARE_EQUAL(240, moved.Length);

    // Never shorter than the minimum, and never before the clip's start.
    moved = MoveNoteStart(note, 1000, 60);
    VERIFY_ARE_EQUAL(1380, moved.Tick);
    VERIFY_ARE_EQUAL(60, moved.Length);

    moved = MoveNoteStart(note, -2000, 60);
    VERIFY_ARE_EQUAL(0, moved.Tick);
    VERIFY_ARE_EQUAL(1440, moved.Length);

    // A note already shorter than the minimum can get longer, not shorter.
    auto const tiny = MakeNote(960, 30, 60);
    VERIFY_IS_TRUE(MoveNoteStart(tiny, 100, 60) == tiny);
    moved = MoveNoteStart(tiny, -100, 60);
    VERIFY_ARE_EQUAL(860, moved.Tick);
    VERIFY_ARE_EQUAL(130, moved.Length);

    // It isn't where a strum put it any more.
    auto strummed = note;
    strummed.StrumOffset = 20;
    VERIFY_ARE_EQUAL(0, MoveNoteStart(strummed, -240, 60).StrumOffset);
    VERIFY_ARE_EQUAL(20, MoveNoteStart(strummed, 0, 60).StrumOffset);
}

void NoteToolsTests::ChangeNotesSetsAddsAndScalesInRange()
{
    std::vector<Note> const notes{ MakeNote(480, 240, 60, 0xC000), MakeNote(960, 480, 120, 600) };

    auto const change = [&](ChangeNotesSettings settings)
    {
        settings.ClipLength = 3840;
        auto const result = ChangeNotes(notes, settings);
        VERIFY_ARE_EQUAL(size_t{ 2 }, result.Added.size());
        return result.Added;
    };

    ChangeNotesSettings settings{};
    settings.Velocity = { ChangeHow::Set, 100 };
    auto changed = change(settings);
    VERIFY_ARE_EQUAL(static_cast<uint16_t>(ScaleUp(100, 7, 16)), changed[0].Velocity);
    VERIFY_ARE_EQUAL(static_cast<uint16_t>(ScaleUp(100, 7, 16)), changed[1].Velocity);

    // Only what was asked for changes.
    VERIFY_ARE_EQUAL(int64_t{ 240 }, changed[0].Length);
    VERIFY_ARE_EQUAL(int64_t{ 480 }, changed[0].Tick);
    VERIFY_ARE_EQUAL(60, static_cast<int32_t>(changed[0].Number));

    settings.Velocity = { ChangeHow::Add, 127 };
    VERIFY_ARE_EQUAL(uint16_t{ 65535 }, change(settings)[1].Velocity);
    settings.Velocity = { ChangeHow::Add, -127 };
    VERIFY_ARE_EQUAL(uint16_t{ 512 }, change(settings)[0].Velocity);
    settings.Velocity = { ChangeHow::Scale, 50 };
    VERIFY_ARE_EQUAL(uint16_t{ 0x6000 }, change(settings)[0].Velocity);

    settings = {};
    settings.Length = { ChangeHow::Add, -1000 };
    changed = change(settings);
    VERIFY_ARE_EQUAL(int64_t{ 1 }, changed[0].Length);
    VERIFY_ARE_EQUAL(int64_t{ 1 }, changed[1].Length);
    settings.Length = { ChangeHow::Scale, 50 };
    changed = change(settings);
    VERIFY_ARE_EQUAL(int64_t{ 120 }, changed[0].Length);
    VERIFY_ARE_EQUAL(int64_t{ 240 }, changed[1].Length);

    // Set start moves the first note there and the rest keep their distance from it.
    settings = {};
    settings.Start = { ChangeHow::Set, 0 };
    changed = change(settings);
    VERIFY_ARE_EQUAL(int64_t{ 0 }, changed[0].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 480 }, changed[1].Tick);
    settings.Start = { ChangeHow::Add, -1000 };
    changed = change(settings);
    VERIFY_ARE_EQUAL(int64_t{ 0 }, changed[0].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 0 }, changed[1].Tick);
    settings.Start = { ChangeHow::Add, 5000 };
    VERIFY_ARE_EQUAL(int64_t{ 3839 }, change(settings)[1].Tick);
    settings.Start = { ChangeHow::Scale, 200 };
    auto const stretched = ChangeNotes(notes, settings);
    VERIFY_ARE_EQUAL(size_t{ 1 }, stretched.Added.size());
    VERIFY_ARE_EQUAL(int64_t{ 1440 }, stretched.Added[0].Tick);

    settings = {};
    settings.Pitch = { ChangeHow::Add, 12 };
    changed = change(settings);
    VERIFY_ARE_EQUAL(72, static_cast<int32_t>(changed[0].Number));
    VERIFY_ARE_EQUAL(127, static_cast<int32_t>(changed[1].Number));

    // Scale pitch stretches the distances from the lowest note, which stays.
    settings.Pitch = { ChangeHow::Scale, 50 };
    auto const squeezed = ChangeNotes(notes, settings);
    VERIFY_ARE_EQUAL(size_t{ 1 }, squeezed.Added.size());
    VERIFY_ARE_EQUAL(90, static_cast<int32_t>(squeezed.Added[0].Number));
    settings.Pitch = { ChangeHow::Set, 200 };
    VERIFY_ARE_EQUAL(127, static_cast<int32_t>(change(settings)[0].Number));
}

void NoteToolsTests::ChangeNotesRandomizesTheSameWayEachTime()
{
    std::vector<Note> notes{};

    for (int64_t i = 0; i < 20; ++i)
    {
        notes.push_back(MakeNote(i * 240, 240, 60, 0x8000));
    }

    ChangeNotesSettings settings{};
    settings.Velocity = { ChangeHow::Randomize, 10 };
    settings.Pitch = { ChangeHow::Randomize, 2 };
    settings.Seed = 5;

    auto const first = Applied(notes, ChangeNotes(notes, settings));
    VERIFY_IS_TRUE(first == Applied(notes, ChangeNotes(notes, settings)));

    auto pitchMoved{ false };

    for (auto const& note : first)
    {
        VERIFY_IS_LESS_THAN_OR_EQUAL(std::abs(static_cast<int32_t>(note.Number) - 60), 2);
        VERIFY_IS_LESS_THAN_OR_EQUAL(std::abs(static_cast<int32_t>(note.Velocity) - 0x8000), 10 * 512 + 1);
        pitchMoved = pitchMoved || note.Number != 60;
    }

    VERIFY_IS_TRUE(pitchMoved);

    // Another seed, another result.
    settings.Seed = 6;
    VERIFY_IS_FALSE(first == Applied(notes, ChangeNotes(notes, settings)));

    // Randomizing pitch too doesn't change what the velocities got.
    settings.Seed = 5;
    settings.Pitch = {};
    auto const velocityOnly = ChangeNotes(notes, settings);
    auto const both = ChangeNotes(notes, ChangeNotesSettings{ { ChangeHow::Randomize, 10 }, {}, {}, { ChangeHow::Randomize, 2 }, 0, 5 });
    VERIFY_ARE_EQUAL(velocityOnly.Added.size(), both.Added.size());

    for (size_t i = 0; i < velocityOnly.Added.size() && i < both.Added.size(); ++i)
    {
        VERIFY_ARE_EQUAL(velocityOnly.Added[i].Velocity, both.Added[i].Velocity);
    }
}

void NoteToolsTests::MovedNotesKeepTheirPlaceInTheSong()
{
    Sequence sequence{};

    Clip target{};
    target.Id = L"target";
    target.Length = 7680;
    sequence.Clips.push_back(target);

    Track track{};
    track.Id = L"t";
    track.Timeline.push_back(Placement{ L"target", 3840, 0 });
    sequence.Tracks.push_back(track);

    // From a clip that starts at bar 2, beat 2 of the song: song ticks 4800 to 6000.
    std::vector<Note> const notes{ MakeNote(0, 480, 60), MakeNote(960, 240, 62) };
    auto const sourceSongTick = int64_t{ 4800 };

    // The target track's clip covers them: they go into it, at the same song time.
    auto plan = PlanNoteMove(sequence, sequence.Tracks[0], notes, sourceSongTick);
    VERIFY_IS_TRUE(plan.ClipId == L"target");
    VERIFY_ARE_EQUAL(int64_t{ 3840 }, plan.ClipSongTick);
    VERIFY_ARE_EQUAL(size_t{ 2 }, plan.Notes.size());
    VERIFY_ARE_EQUAL(int64_t{ 960 }, plan.Notes[0].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 1920 }, plan.Notes[1].Tick);

    // A clip used somewhere else too would change there: a new clip from the bar's start.
    sequence.Tracks[0].Slots.push_back(L"target");
    plan = PlanNoteMove(sequence, sequence.Tracks[0], notes, sourceSongTick);
    VERIFY_IS_TRUE(plan.ClipId.empty());
    VERIFY_ARE_EQUAL(int64_t{ 3840 }, plan.ClipSongTick);
    VERIFY_ARE_EQUAL(int64_t{ 3840 }, plan.NewClipLength);
    VERIFY_ARE_EQUAL(int64_t{ 960 }, plan.Notes[0].Tick);

    // A placement that only covers them by looping doesn't count either.
    sequence.Tracks[0].Slots.clear();
    sequence.Clips[0].Length = 1920;
    sequence.Tracks[0].Timeline[0].Length = 15360;
    plan = PlanNoteMove(sequence, sequence.Tracks[0], notes, sourceSongTick);
    VERIFY_IS_TRUE(plan.ClipId.empty());
}
