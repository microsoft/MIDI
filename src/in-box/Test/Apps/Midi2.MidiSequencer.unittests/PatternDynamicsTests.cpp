// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PatternDynamicsTests.h"

#include "SequencePattern.h"
#include "SequencePatternDynamics.h"
#include "SequenceSerializer.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Step = TicksPerQuarterNote / 4;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    constexpr uint8_t Kick = 36;
    constexpr uint8_t Snare = 38;
    constexpr uint8_t Hat = 42;
    constexpr uint16_t Velocity = PatternStep{}.Velocity;

    Clip Drums(uint32_t seed = 11)
    {
        Clip clip{};
        clip.Id = L"drums";
        clip.Kind = ClipKind::Pattern;
        clip.Length = Bar;
        clip.Seed = seed;
        clip.Pattern = MakeDrumPattern();

        for (size_t lane = 0; lane < clip.Pattern->Lanes.size(); ++lane)
        {
            clip.Pattern->Lanes[lane].Id = L"lane" + std::to_wstring(lane);
        }

        return clip;
    }

    void On(Clip& clip, size_t lane, std::initializer_list<uint16_t> steps)
    {
        for (auto const index : steps)
        {
            SetStepOn(clip.Pattern->Lanes[lane], index, true, clip.Pattern->Lanes[lane].Note);
        }
    }

    std::vector<Note> Pass(Clip const& clip, uint64_t pass)
    {
        auto const start = static_cast<int64_t>(pass) * clip.Length;
        std::vector<Note> notes{};
        ForEachPatternNote(clip, start, start + clip.Length, pass, start, start + clip.Length, true, [&notes](Note const& note) { notes.push_back(note); });
        return notes;
    }

    // The velocity of the note at tick with this number, or 0 when there isn't one.
    uint16_t VelocityAt(std::vector<Note> const& notes, uint8_t number, int64_t tick)
    {
        auto const found = std::find_if(notes.begin(), notes.end(), [&](Note const& note) { return note.Number == number && note.Tick == tick; });
        return found != notes.end() ? found->Velocity : uint16_t{ 0 };
    }

    std::vector<uint16_t> Indexes(PatternLane const& lane)
    {
        std::vector<uint16_t> indexes{};

        for (auto const& step : lane.Steps)
        {
            indexes.push_back(step.Index);
        }

        return indexes;
    }
}

void PatternDynamicsTests::GhostAndAccentStepsPlaySofterAndLouder()
{
    auto clip = Drums();
    On(clip, 1, { 2, 4, 6 });

    auto& lane = clip.Pattern->Lanes[1];
    SetLevel(*FindStep(lane, 2), StepLevel::Ghost);
    SetLevel(*FindStep(lane, 6), StepLevel::Accent);

    auto notes = Pass(clip, 0);
    VERIFY_ARE_EQUAL(uint16_t{ 12850 }, VelocityAt(notes, Snare, Step * 2));
    VERIFY_ARE_EQUAL(Velocity, VelocityAt(notes, Snare, Step * 4));
    VERIFY_ARE_EQUAL(uint16_t{ 65535 }, VelocityAt(notes, Snare, Step * 6));

    // The amounts are the pattern's.
    clip.Pattern->GhostVelocity = 50;
    clip.Pattern->AccentAmount = 50;
    notes = Pass(clip, 0);
    VERIFY_ARE_EQUAL(uint16_t{ 25700 }, VelocityAt(notes, Snare, Step * 2));
    VERIFY_ARE_EQUAL(uint16_t{ 58468 }, VelocityAt(notes, Snare, Step * 6));

    // Shift+click: off goes on as an accent, then ghost, then normal, then accent again.
    auto& pattern = *clip.Pattern;
    VERIFY_IS_TRUE(CycleStepLevel(pattern, 0, 3, Kick));
    VERIFY_IS_TRUE(LevelOf(*FindStep(pattern.Lanes[0], 3)) == StepLevel::Accent);
    VERIFY_IS_TRUE(CycleStepLevel(pattern, 0, 3, Kick));
    VERIFY_IS_TRUE(LevelOf(*FindStep(pattern.Lanes[0], 3)) == StepLevel::Ghost);
    VERIFY_IS_TRUE(CycleStepLevel(pattern, 0, 3, Kick));
    VERIFY_IS_TRUE(LevelOf(*FindStep(pattern.Lanes[0], 3)) == StepLevel::Normal);
    VERIFY_IS_FALSE(CycleStepLevel(pattern, 0, 40, Kick));

    // A melodic accent still plays at full velocity, and an accent turned on over a ghost wins.
    Clip melodic{};
    melodic.Id = L"line";
    melodic.Kind = ClipKind::Pattern;
    melodic.Length = Bar;
    melodic.Pattern = MakeMelodicPattern();
    auto const step = SetStepOn(melodic.Pattern->Lanes[0], 0, true, 60);
    step->Ghost = true;
    step->Accent = true;
    NormalizePattern(*melodic.Pattern);

    VERIFY_IS_FALSE(melodic.Pattern->Lanes[0].Steps[0].Ghost);
    VERIFY_ARE_EQUAL(uint16_t{ 65535 }, VelocityAt(Pass(melodic, 0), 60, 0));
}

void PatternDynamicsTests::AccentRowLiftsEveryLaneOnItsSteps()
{
    auto clip = Drums();
    On(clip, 0, { 0, 4 });
    On(clip, 1, { 4 });
    On(clip, 2, { 4, 5 });
    SetLevel(*FindStep(clip.Pattern->Lanes[2], 4), StepLevel::Ghost);

    auto& pattern = *clip.Pattern;
    VERIFY_IS_TRUE(ToggleAccentRow(pattern, 4));
    VERIFY_IS_TRUE(AccentRowHas(pattern, 4));

    auto const notes = Pass(clip, 0);

    // Halfway from each hit's own velocity to full, on step 5 (index 4) only.
    VERIFY_ARE_EQUAL(Velocity, VelocityAt(notes, Kick, 0));
    VERIFY_ARE_EQUAL(uint16_t{ 58468 }, VelocityAt(notes, Kick, Step * 4));
    VERIFY_ARE_EQUAL(uint16_t{ 58468 }, VelocityAt(notes, Snare, Step * 4));
    VERIFY_ARE_EQUAL(uint16_t{ 39193 }, VelocityAt(notes, Hat, Step * 4));
    VERIFY_ARE_EQUAL(Velocity, VelocityAt(notes, Hat, Step * 5));

    // Off again, and a melodic pattern has no accent row.
    VERIFY_IS_TRUE(ToggleAccentRow(pattern, 4));
    VERIFY_IS_TRUE(pattern.AccentRow.empty());
    VERIFY_IS_FALSE(ToggleAccentRow(pattern, MaximumPatternSteps));

    auto melodic = MakeMelodicPattern();
    melodic.AccentRow = { 1, 2 };
    NormalizePattern(melodic);
    VERIFY_IS_TRUE(melodic.AccentRow.empty());
}

void PatternDynamicsTests::FillsPlayOnTheLastPassOfEachCycle()
{
    auto clip = Drums();
    On(clip, 0, { 0 });
    On(clip, 1, { 0 });
    FindStep(clip.Pattern->Lanes[0], 0)->Condition = StepCondition::Fill;
    FindStep(clip.Pattern->Lanes[1], 0)->Condition = StepCondition::NotFill;

    // A 12-step lane still fills on the clip's 4th pass, where its steps 0 and 12 land.
    clip.Pattern->LanesKeepLength = true;
    clip.Pattern->Lanes[2].StepCount = 12;
    On(clip, 2, { 0 });
    FindStep(clip.Pattern->Lanes[2], 0)->Condition = StepCondition::Fill;

    for (uint64_t pass = 0; pass < 8; ++pass)
    {
        auto const notes = Pass(clip, pass);
        auto const start = static_cast<int64_t>(pass) * Bar;
        auto const fill = pass % 4 == 3;

        VERIFY_ARE_EQUAL(fill, VelocityAt(notes, Kick, start) != 0);
        VERIFY_ARE_EQUAL(!fill, VelocityAt(notes, Snare, start) != 0);
    }

    auto const fourth = Pass(clip, 3);
    VERIFY_IS_TRUE(VelocityAt(fourth, Hat, Bar * 3) != 0 && VelocityAt(fourth, Hat, Bar * 3 + Step * 12) != 0);

    // Fill every is the pattern's.
    clip.Pattern->FillEvery = 2;
    VERIFY_IS_TRUE(VelocityAt(Pass(clip, 1), Kick, Bar) != 0);
    clip.Pattern->FillEvery = 4;

    // Make notes goes on until the fills come round again.
    auto const made = MakeNotesFromPattern(clip, Bar * 64);
    VERIFY_ARE_EQUAL(Bar * 12, made.Length);

    std::vector<int64_t> kicks{};

    for (auto const& note : made.Notes)
    {
        if (note.Number == Kick)
        {
            kicks.push_back(note.Tick);
        }
    }

    VERIFY_IS_TRUE((std::vector<int64_t>{ Bar * 3, Bar * 7, Bar * 11 }) == kicks);
}

void PatternDynamicsTests::LaneToolsShiftReverseFillAndClear()
{
    auto clip = Drums();
    auto& pattern = *clip.Pattern;
    On(clip, 0, { 0, 3, 15 });
    FindStep(pattern.Lanes[0], 3)->Velocity = 1000;

    VERIFY_IS_TRUE(ShiftLaneSteps(pattern, 0, 1));
    VERIFY_IS_TRUE((std::vector<uint16_t>{ 0, 1, 4 }) == Indexes(pattern.Lanes[0]));
    VERIFY_ARE_EQUAL(uint16_t{ 1000 }, FindStep(pattern.Lanes[0], 4)->Velocity);

    VERIFY_IS_TRUE(ShiftLaneSteps(pattern, 0, -2));
    VERIFY_IS_TRUE((std::vector<uint16_t>{ 2, 14, 15 }) == Indexes(pattern.Lanes[0]));
    VERIFY_IS_FALSE(ShiftLaneSteps(pattern, 0, 16));

    VERIFY_IS_TRUE(ReverseLaneSteps(pattern, 0));
    VERIFY_IS_TRUE((std::vector<uint16_t>{ 0, 1, 13 }) == Indexes(pattern.Lanes[0]));
    VERIFY_ARE_EQUAL(uint16_t{ 1000 }, FindStep(pattern.Lanes[0], 13)->Velocity);

    // The same seed fills the same steps, and the density is how many.
    VERIFY_IS_TRUE(RandomFillLane(pattern, 1, 50, 1234, Snare));
    auto const first = pattern.Lanes[1].Steps;
    VERIFY_IS_FALSE(RandomFillLane(pattern, 1, 50, 1234, Snare));
    VERIFY_IS_TRUE(first == pattern.Lanes[1].Steps);
    VERIFY_IS_TRUE(first.size() > 2 && first.size() < 14);
    VERIFY_IS_TRUE(RandomFillLane(pattern, 1, 50, 99, Snare));
    VERIFY_IS_FALSE(first == pattern.Lanes[1].Steps);
    VERIFY_IS_TRUE(RandomFillLane(pattern, 1, 100, 99, Snare));
    VERIFY_ARE_EQUAL(size_t{ 16 }, pattern.Lanes[1].Steps.size());

    VERIFY_IS_TRUE(ClearLaneSteps(pattern, 1));
    VERIFY_IS_TRUE(pattern.Lanes[1].Steps.empty());
    VERIFY_IS_FALSE(ClearLaneSteps(pattern, 1));
    VERIFY_IS_FALSE(RandomFillLane(pattern, 1, 0, 5, Snare));

    // Velocities drawn across the steps that are on.
    std::vector<std::pair<uint16_t, uint16_t>> const drawn{ { uint16_t{ 0 }, uint16_t{ 500 } }, { uint16_t{ 5 }, uint16_t{ 900 } }, { uint16_t{ 13 }, uint16_t{ 2000 } } };
    VERIFY_IS_TRUE(SetLaneVelocities(pattern, 0, drawn));
    VERIFY_ARE_EQUAL(uint16_t{ 500 }, FindStep(pattern.Lanes[0], 0)->Velocity);
    VERIFY_ARE_EQUAL(uint16_t{ 2000 }, FindStep(pattern.Lanes[0], 13)->Velocity);
    VERIFY_IS_TRUE(FindStep(pattern.Lanes[0], 5) == nullptr);
}

void PatternDynamicsTests::CopyAndPasteLanes()
{
    auto clip = Drums();
    auto& pattern = *clip.Pattern;
    On(clip, 1, { 4, 12 });
    SetLevel(*FindStep(pattern.Lanes[1], 12), StepLevel::Ghost);

    auto const copy = CopyPatternLane(pattern, 1);
    VERIFY_IS_TRUE(copy.has_value());
    VERIFY_IS_FALSE(CopyPatternLane(pattern, 9).has_value());

    // Into another lane, the steps play that lane's drum.
    VERIFY_IS_TRUE(PasteLaneSteps(pattern, 3, *copy));
    VERIFY_IS_TRUE((std::vector<uint16_t>{ 4, 12 }) == Indexes(pattern.Lanes[3]));
    VERIFY_ARE_EQUAL(uint8_t{ 46 }, pattern.Lanes[3].Steps[0].Note);
    VERIFY_IS_TRUE(pattern.Lanes[3].Steps[1].Ghost);
    VERIFY_IS_FALSE(PasteLaneSteps(pattern, 3, *copy));

    // As a new lane, with an id of its own.
    VERIFY_IS_TRUE(PasteAsNewLane(pattern, *copy));
    VERIFY_ARE_EQUAL(size_t{ 5 }, pattern.Lanes.size());
    VERIFY_ARE_EQUAL(Snare, pattern.Lanes[4].Note);
    VERIFY_IS_TRUE(pattern.Lanes[4].Id != pattern.Lanes[1].Id);
    VERIFY_IS_TRUE(pattern.Lanes[4].Steps == pattern.Lanes[1].Steps);

    // Into another pattern: a melodic one keeps the drum's note. It can't take a new lane.
    auto melodic = MakeMelodicPattern();
    VERIFY_IS_TRUE(PasteLaneSteps(melodic, 0, *copy));
    VERIFY_ARE_EQUAL(Snare, melodic.Lanes[0].Steps[0].Note);
    VERIFY_IS_FALSE(PasteAsNewLane(melodic, *copy));

    VERIFY_ARE_EQUAL(std::wstring{ L"Snare: .... x... .... g..." }, PatternLaneText(*copy, L"Snare"));
}

void PatternDynamicsTests::SettingsRoundTrip()
{
    Sequence sequence{};

    auto clip = Drums();
    On(clip, 1, { 4, 12 });
    sequence.Clips = { clip };
    Track track{};
    track.Id = L"t";
    track.Timeline = { Placement{ L"drums", 0, 0 } };
    sequence.Tracks.push_back(track);

    // Nothing new is written for a pattern that doesn't use them, so older files stay as they were.
    auto const plain = WriteSequenceJson(sequence);

    for (auto const key : { L"ghost", L"accentAmount", L"accentRow", L"fillEvery" })
    {
        VERIFY_IS_TRUE(plain.find(key) == std::wstring::npos, key);
    }

    auto& pattern = *sequence.Clips[0].Pattern;
    pattern.GhostVelocity = 30;
    pattern.AccentAmount = 70;
    pattern.AccentRowAmount = 40;
    pattern.FillEvery = 8;
    pattern.AccentRow = { 0, 8 };
    FindStep(pattern.Lanes[1], 4)->Ghost = true;
    FindStep(pattern.Lanes[1], 12)->Accent = true;
    FindStep(pattern.Lanes[1], 12)->Condition = StepCondition::Fill;
    On(sequence.Clips[0], 0, { 0 });
    FindStep(pattern.Lanes[0], 0)->Condition = StepCondition::NotFill;

    auto const text = WriteSequenceJson(sequence);

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, read).Succeeded());

    auto const& back = *FindClip(read, L"drums")->Pattern;
    VERIFY_IS_TRUE(SamePatternDynamics(pattern, back));

    for (size_t i = 0; i < pattern.Lanes.size(); ++i)
    {
        VERIFY_IS_TRUE(pattern.Lanes[i].Steps == back.Lanes[i].Steps);
    }

    VERIFY_IS_TRUE(back.Unknown == nullptr || back.Unknown.Size() == 0);

    // An accent row read from a file keeps only steps the pattern can have, once each.
    std::wstring odd = text;
    auto const at = odd.find(L"\"accentRow\": [ 0, 8 ]");
    VERIFY_IS_TRUE(at != std::wstring::npos);
    odd.replace(at, 21, L"\"accentRow\": [ 8, 8, -1, 64, \"x\", 2 ]");

    Sequence other{};
    VERIFY_IS_TRUE(ReadSequenceJson(odd, other).Succeeded());
    VERIFY_IS_TRUE((std::vector<uint16_t>{ 2, 8 }) == FindClip(other, L"drums")->Pattern->AccentRow);
}
