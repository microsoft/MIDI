// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PatternTimingTests.h"

#include "SequenceHumanize.h"
#include "SequencePattern.h"
#include "SequencePatternTiming.h"
#include "SequenceRender.h"
#include "SequenceSerializer.h"

#include <algorithm>
#include <array>
#include <string>
#include <tuple>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Step = TicksPerQuarterNote / 4;
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    constexpr uint8_t Kick = 36;
    constexpr uint8_t Snare = 38;
    constexpr uint8_t Hat = 42;

    // Kick, snare, closed and open hi-hat, with ids as a file keeps them and nothing on.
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

    std::vector<Note> Pass(Clip const& clip, uint64_t pass, HumanizeContext const* context = nullptr)
    {
        auto const start = static_cast<int64_t>(pass) * clip.Length;
        std::vector<Note> notes{};
        ForEachPatternNote(clip, start, start + clip.Length, pass, start, start + clip.Length, true,
            [&notes](Note const& note) { notes.push_back(note); }, context);
        return notes;
    }

    // The ticks of one drum's notes, from the pass's start, in order.
    std::vector<int64_t> Ticks(std::vector<Note> const& notes, uint8_t number, int64_t passStart = 0)
    {
        std::vector<int64_t> ticks{};

        for (auto const& note : notes)
        {
            if (note.Number == number)
            {
                ticks.push_back(note.Tick - passStart);
            }
        }

        std::sort(ticks.begin(), ticks.end());
        return ticks;
    }

    std::vector<std::tuple<int64_t, int, std::array<uint32_t, 4>>> Messages(std::vector<RenderedMessage> const& rendered)
    {
        std::vector<std::tuple<int64_t, int, std::array<uint32_t, 4>>> messages{};

        for (auto const& message : rendered)
        {
            messages.emplace_back(message.Tick, static_cast<int>(message.Kind), message.Words);
        }

        std::sort(messages.begin(), messages.end());
        return messages;
    }
}

void PatternTimingTests::LanePushMovesTheWholeLane()
{
    auto clip = Drums();
    On(clip, 0, { 0, 4, 8, 12 });
    On(clip, 1, { 4, 12 });
    On(clip, 2, { 2, 6, 10, 14 });

    auto const before = Pass(clip, 1);

    // 20 ms early at 120 BPM is 38.4 ticks; 30 ticks late is 30 ticks.
    clip.Pattern->Lanes[1].Push = -20;
    clip.Pattern->Lanes[2].Push = 30;
    clip.Pattern->Lanes[2].PushInTicks = true;

    auto const after = Pass(clip, 1);

    VERIFY_IS_TRUE(Ticks(before, Kick, Bar) == Ticks(after, Kick, Bar));
    VERIFY_IS_TRUE((std::vector<int64_t>{ Step * 4 - 38, Step * 12 - 38 }) == Ticks(after, Snare, Bar));
    VERIFY_IS_TRUE((std::vector<int64_t>{ Step * 2 + 30, Step * 6 + 30, Step * 10 + 30, Step * 14 + 30 }) == Ticks(after, Hat, Bar));

    // Milliseconds go by the tempo: at 60 BPM, 20 ms is 19.2 ticks.
    Sequence slow{};
    slow.Tempo = { TempoPoint{ 0, 60.0 } };
    HumanizeContext const atSixty{ &slow, nullptr, nullptr };

    for (auto const tick : Ticks(Pass(clip, 1, &atSixty), Snare, Bar))
    {
        auto const early = (tick % Step == 0 ? 0 : Step - tick % Step);
        VERIFY_IS_TRUE(early == 19 || early == 20, String().Format(L"%lld ticks early", early));
    }

    // A file can't push further than the most there is.
    clip.Pattern->Lanes[1].Push = 900;
    NormalizePattern(*clip.Pattern);
    VERIFY_ARE_EQUAL(MaximumLanePushMs, clip.Pattern->Lanes[1].Push);
}

void PatternTimingTests::RatchetsSpeedUpAndSlowDown()
{
    auto clip = Drums();
    On(clip, 2, { 0 });

    auto& step = clip.Pattern->Lanes[2].Steps[0];
    step.Ratchet = 4;

    // Even is what ratchets always played.
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, 60, 120, 180 }) == Ticks(Pass(clip, 0), Hat));

    clip.Pattern->Lanes[2].Steps[0].Timing = RatchetTiming::SpeedingUp;
    auto const faster = Ticks(Pass(clip, 0), Hat);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, 105, 180, 225 }) == faster);

    clip.Pattern->Lanes[2].Steps[0].Timing = RatchetTiming::SlowingDown;
    auto const slower = Ticks(Pass(clip, 0), Hat);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, 15, 60, 135 }) == slower);

    // Each hit is no longer than the gap to the next, and the velocity shape still applies.
    clip.Pattern->Lanes[2].Steps[0].Length = 1600;
    clip.Pattern->Lanes[2].Steps[0].Shape = RatchetShape::Softer;

    auto const notes = Pass(clip, 0);
    VERIFY_ARE_EQUAL(size_t{ 4 }, notes.size());

    for (size_t i = 0; i + 1 < notes.size(); ++i)
    {
        VERIFY_IS_TRUE(notes[i].Tick + notes[i].Length <= notes[i + 1].Tick);
        VERIFY_IS_TRUE(notes[i].Velocity > notes[i + 1].Velocity);
    }
}

void PatternTimingTests::FlamsAndDragsPlayBeforeTheStep()
{
    auto clip = Drums();
    On(clip, 1, { 0, 4, 12 });

    auto& lane = clip.Pattern->Lanes[1];
    FindStep(lane, 0)->Grace = StepGrace::Flam;
    FindStep(lane, 4)->Grace = StepGrace::Flam;
    FindStep(lane, 12)->Grace = StepGrace::Drag;

    // 30 ms at 120 BPM is 57.6 ticks. A flam on the first step has nowhere to play before the clip.
    auto const notes = Pass(clip, 1);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Step * 4 - 58, Step * 4, Step * 12 - 116, Step * 12 - 58, Step * 12 }) == Ticks(notes, Snare, Bar));

    for (auto const& note : notes)
    {
        auto const main = (note.Tick - Bar) % Step == 0;
        VERIFY_ARE_EQUAL(static_cast<uint16_t>(main ? 51400 : 25700), note.Velocity);
    }

    // Closer and louder grace hits.
    clip.Pattern->GraceMs = 10;
    clip.Pattern->GraceVelocity = 80;

    for (auto const& note : Pass(clip, 0))
    {
        if (note.Tick == Step * 4 - 19)
        {
            VERIFY_ARE_EQUAL(uint16_t{ 41120 }, note.Velocity);
        }
    }

    VERIFY_ARE_EQUAL(size_t{ 6 }, Pass(clip, 0).size());
}

void PatternTimingTests::SwingForEachLaneAndOnAGrid()
{
    auto clip = Drums();
    On(clip, 0, { 0, 1, 2, 3 });
    On(clip, 2, { 0, 1, 2, 3 });

    // The pattern straight, and the hi-hat swung on its own: every second step, 20% of a step.
    clip.Pattern->Lanes[2].Swing = 60;
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Step, Step * 2, Step * 3 }) == Ticks(Pass(clip, 0), Kick));
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Step + 48, Step * 2, Step * 3 + 48 }) == Ticks(Pass(clip, 0), Hat));
    VERIFY_ARE_EQUAL(uint8_t{ 60 }, LaneSwing(*clip.Pattern, clip.Pattern->Lanes[2]));

    // On a grid of eighths, only the eighth between the beats moves, by 20% of an eighth.
    clip.Pattern->SwingEvery = SwingGrid::Eighths;
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Step, Step * 2 + 96, Step * 3 }) == Ticks(Pass(clip, 0), Hat));

    // The lane follows the pattern again.
    clip.Pattern->Lanes[2].Swing = 0;
    clip.Pattern->Swing = 60;
    clip.Pattern->SwingEvery = SwingGrid::Sixteenths;
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Step + 48, Step * 2, Step * 3 + 48 }) == Ticks(Pass(clip, 0), Kick));
}

void PatternTimingTests::GroovesMoveTheHitsTheyMatch()
{
    auto clip = Drums();
    On(clip, 2, { 0, 1, 2, 3 });

    clip.Pattern->Groove = GrooveKind::Swing62;
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Step + 58, Step * 2, Step * 3 + 58 }) == Ticks(Pass(clip, 0), Hat));

    clip.Pattern->GrooveAmount = 50;
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Step + 29, Step * 2, Step * 3 + 29 }) == Ticks(Pass(clip, 0), Hat));

    // The feel of another clip: every second sixteenth 40 ticks late, and louder.
    Sequence sequence{};
    Clip feel{};
    feel.Id = L"feel";
    feel.Kind = ClipKind::Notes;
    feel.Length = Bar;

    for (int64_t i = 0; i < 16; ++i)
    {
        Note note{};
        note.Tick = i * Step + (i % 2 == 1 ? 40 : 0);
        note.Length = 60;
        note.Number = 42;
        note.Velocity = i % 2 == 1 ? 40000 : 20000;
        feel.Notes.push_back(note);
    }

    sequence.Clips.push_back(feel);
    HumanizeContext const context{ &sequence, nullptr, nullptr };

    clip.Pattern->Groove = GrooveKind::FromClip;
    clip.Pattern->GrooveClipId = L"feel";
    clip.Pattern->GrooveAmount = 100;

    auto const grooved = Pass(clip, 0, &context);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Step + 40, Step * 2, Step * 3 + 40 }) == Ticks(grooved, Hat));
    VERIFY_IS_TRUE(grooved[1].Velocity > grooved[0].Velocity);

    // Without the clip, nothing moves.
    clip.Pattern->GrooveClipId = L"gone";
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Step, Step * 2, Step * 3 }) == Ticks(Pass(clip, 0, &context), Hat));

    // A hit off the groove's grid, a triplet over sixteenths, is left alone.
    clip.Pattern->Groove = GrooveKind::Swing62;
    SetLaneStepTicks(*clip.Pattern, 2, Step * 2 / 3);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, 160, 320, 480 }) == Ticks(Pass(clip, 0), Hat));
}

void PatternTimingTests::LanesWithTheirOwnStepSize()
{
    auto clip = Drums();
    auto& pattern = *clip.Pattern;
    On(clip, 0, { 0, 4, 8, 12 });

    // A sixteenth triplet hi-hat fills the bar with 24 steps.
    SetLaneStepTicks(pattern, 2, 160);
    VERIFY_ARE_EQUAL(int64_t{ 160 }, LaneStepTicks(pattern, pattern.Lanes[2]));
    VERIFY_ARE_EQUAL(uint16_t{ 24 }, LaneStepCount(pattern, pattern.Lanes[2]));
    VERIFY_ARE_EQUAL(uint64_t{ 24 }, LaneStepsPerPass(pattern, pattern.Lanes[2]));

    for (uint16_t i = 0; i < 24; ++i)
    {
        SetStepOn(pattern.Lanes[2], i, true, Hat);
    }

    auto const hats = Ticks(Pass(clip, 1), Hat, Bar);
    VERIFY_ARE_EQUAL(size_t{ 24 }, hats.size());

    for (size_t i = 0; i < hats.size(); ++i)
    {
        VERIFY_ARE_EQUAL(static_cast<int64_t>(i) * 160, hats[i]);
    }

    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Step * 4, Step * 8, Step * 12 }) == Ticks(Pass(clip, 1), Kick, Bar));
    VERIFY_ARE_EQUAL(uint64_t{ 16 }, PatternCycleSteps(pattern, false, 100000));

    // It keeps its own length with lanes not keeping theirs, and follows the pattern's length.
    pattern.LanesKeepLength = false;
    VERIFY_ARE_EQUAL(uint16_t{ 24 }, LaneStepCount(pattern, pattern.Lanes[2]));
    SetPatternStepCount(pattern, 8);
    VERIFY_ARE_EQUAL(uint16_t{ 12 }, LaneStepCount(pattern, pattern.Lanes[2]));
    SetPatternStepCount(pattern, 16);
    pattern.LanesKeepLength = true;

    // 9 triplet steps against 24 to a pass come back together after 3 passes. A step every second
    // time round still does, and one every third time round takes 9 passes.
    pattern.Lanes[2].StepCount = 9;
    VERIFY_ARE_EQUAL(uint64_t{ 48 }, PatternCycleSteps(pattern, false, 100000));
    FindStep(pattern.Lanes[2], 0)->Condition = StepCondition::Every;
    VERIFY_ARE_EQUAL(uint64_t{ 48 }, PatternCycleSteps(pattern, true, 100000));
    FindStep(pattern.Lanes[2], 0)->Every = 3;
    VERIFY_ARE_EQUAL(uint64_t{ 144 }, PatternCycleSteps(pattern, true, 100000));

    // Make notes plays what playback does, for as long as it takes to line up.
    auto const made = MakeNotesFromPattern(clip, Bar * 64);
    VERIFY_ARE_EQUAL(Bar * 9, made.Length);

    std::vector<Note> played{};

    for (uint64_t pass = 0; pass < 9; ++pass)
    {
        auto const start = static_cast<int64_t>(pass) * Bar;
        ForEachPatternNote(clip, start, start + Bar, pass, start, start + Bar, false, [&played](Note const& note) { played.push_back(note); });
    }

    VERIFY_ARE_EQUAL(played.size(), made.Notes.size());

    // A new pattern step size keeps a lane that filled the pass filling it, and the pattern's own
    // size takes the lane back.
    pattern.Lanes[2].StepCount = 24;
    SetPatternStepTicks(pattern, Step * 2);
    VERIFY_ARE_EQUAL(uint16_t{ 48 }, pattern.Lanes[2].StepCount);
    SetLaneStepTicks(pattern, 2, 0);
    VERIFY_IS_FALSE(LaneHasOwnStepSize(pattern, pattern.Lanes[2]));
    VERIFY_ARE_EQUAL(uint16_t{ 16 }, pattern.Lanes[2].StepCount);
}

void PatternTimingTests::SmallWindowsPlayWhatOneWindowPlays()
{
    Sequence sequence{};
    sequence.Tempo = { TempoPoint{ 0, 100.0, true }, TempoPoint{ Bar * 4, 70.0 } };

    Clip feel{};
    feel.Id = L"feel";
    feel.Kind = ClipKind::Notes;
    feel.Length = Bar;

    for (int64_t i = 0; i < 16; ++i)
    {
        Note note{};
        note.Tick = i * Step + (i % 2 == 1 ? 50 : -10 * (i % 4 == 2 ? 1 : 0));
        note.Length = 60;
        note.Number = 42;
        note.Velocity = static_cast<uint16_t>(20000 + i * 2000);
        feel.Notes.push_back(note);
    }

    sequence.Clips.push_back(feel);

    // Everything at once, on two patterns: one with a built-in groove, one with the other clip's.
    for (auto const groove : { GrooveKind::Swing66, GrooveKind::FromClip })
    {
        auto clip = Drums(groove == GrooveKind::Swing66 ? 21 : 22);
        clip.Id = groove == GrooveKind::Swing66 ? L"builtIn" : L"fromClip";

        On(clip, 0, { 0, 3, 8, 10, 15 });
        On(clip, 1, { 0, 4, 7, 12 });
        On(clip, 2, { 0, 1, 2, 3, 5, 6, 8, 9, 11, 13, 14, 15 });
        On(clip, 3, { 2, 6, 10 });

        auto& pattern = *clip.Pattern;
        pattern.Humanize.TimingMs = 20;
        pattern.Humanize.VelocityPercent = 10;
        pattern.Groove = groove;
        pattern.GrooveClipId = L"feel";
        pattern.GrooveAmount = 80;
        pattern.Swing = 58;
        pattern.SwingEvery = SwingGrid::Sixteenths;

        pattern.Lanes[0].Push = -40;
        pattern.Lanes[1].Push = 25;
        pattern.Lanes[1].PushInTicks = true;
        pattern.Lanes[2].Swing = 70;

        FindStep(pattern.Lanes[1], 0)->Grace = StepGrace::Drag;
        FindStep(pattern.Lanes[1], 4)->Grace = StepGrace::Flam;
        FindStep(pattern.Lanes[1], 12)->Grace = StepGrace::Drag;
        FindStep(pattern.Lanes[1], 7)->Nudge = -110;
        FindStep(pattern.Lanes[0], 15)->Nudge = 120;
        FindStep(pattern.Lanes[2], 3)->Ratchet = 4;
        FindStep(pattern.Lanes[2], 3)->Timing = RatchetTiming::SpeedingUp;
        FindStep(pattern.Lanes[2], 9)->Ratchet = 3;
        FindStep(pattern.Lanes[2], 9)->Timing = RatchetTiming::SlowingDown;

        // The open hi-hat in eighth triplets, 9 steps long so it drifts.
        SetLaneStepTicks(pattern, 3, Step * 4 / 3);
        pattern.Lanes[3].StepCount = 9;
        On(clip, 3, { 7, 8 });
        FindStep(pattern.Lanes[3], 8)->Grace = StepGrace::Flam;

        NormalizePattern(pattern);
        sequence.Clips.push_back(clip);
    }

    for (auto const& clip : sequence.Clips)
    {
        if (clip.Kind != ClipKind::Pattern)
        {
            continue;
        }

        Track track{};
        track.Id = L"t" + clip.Id;
        track.Timeline = { Placement{ clip.Id, Beat * 3, Bar * 5 } };
        sequence.Tracks.push_back(track);
    }

    auto const end = Beat * 3 + Bar * 5;

    for (auto const& track : sequence.Tracks)
    {
        Log::Comment(String().Format(L"Track %s", track.Id.c_str()));

        std::vector<RenderedMessage> whole{};
        RenderTrack(sequence, track, 0, end, whole);

        for (auto const size : { int64_t{ 37 }, int64_t{ 7 }, int64_t{ 500 } })
        {
            std::vector<RenderedMessage> pieces{};

            for (int64_t from = 0; from < end; from += size)
            {
                RenderTrack(sequence, track, from, std::min(from + size, end), pieces);
            }

            VERIFY_IS_TRUE(Messages(whole) == Messages(pieces), String().Format(L"windows of %lld ticks", size));
        }

        VERIFY_IS_TRUE(whole.size() > 100);

        // Every note on has its note off.
        auto const ons = std::count_if(whole.begin(), whole.end(), [](RenderedMessage const& m) { return m.Kind == RenderedKind::NoteOn; });
        auto const offs = std::count_if(whole.begin(), whole.end(), [](RenderedMessage const& m) { return m.Kind == RenderedKind::NoteOff; });
        VERIFY_ARE_EQUAL(ons, offs);
    }

    // Make notes plays what playback does, pass by pass, with the song's tempo and the other clip.
    auto const& clip = *FindClip(sequence, L"fromClip");
    HumanizeContext const context{ &sequence, nullptr, nullptr };
    auto const made = MakeNotesFromPattern(clip, Bar * 64, &context);

    std::vector<Note> played{};
    auto const passes = static_cast<uint64_t>(made.Length / clip.Length);
    VERIFY_IS_TRUE(passes > 1);

    for (uint64_t pass = 0; pass < passes; ++pass)
    {
        auto const start = static_cast<int64_t>(pass) * clip.Length;
        ForEachPatternNote(clip, start, start + clip.Length, pass, start, start + clip.Length, false,
            [&played](Note const& note) { played.push_back(note); }, &context);
    }

    Clip sorted{};
    sorted.Notes = played;
    SortClip(sorted);

    VERIFY_ARE_EQUAL(sorted.Notes.size(), made.Notes.size());

    for (size_t i = 0; i < sorted.Notes.size(); ++i)
    {
        VERIFY_ARE_EQUAL(sorted.Notes[i].Tick, made.Notes[i].Tick);
        VERIFY_ARE_EQUAL(sorted.Notes[i].Number, made.Notes[i].Number);
        VERIFY_ARE_EQUAL(sorted.Notes[i].Velocity, made.Notes[i].Velocity);
    }
}

void PatternTimingTests::SettingsRoundTrip()
{
    Sequence sequence{};

    auto clip = Drums();
    On(clip, 1, { 4, 12 });
    On(clip, 2, { 0, 1 });

    // Nothing new is written for a pattern without timing settings, so older files stay as they were.
    sequence.Clips = { clip };
    Track track{};
    track.Id = L"t";
    track.Timeline = { Placement{ L"drums", 0, 0 } };
    sequence.Tracks.push_back(track);

    auto const plain = WriteSequenceJson(sequence);

    for (auto const key : { L"swingEvery", L"grace", L"groove", L"push", L"ratchetTiming", L"stepTicks\": 0" })
    {
        VERIFY_IS_TRUE(plain.find(key) == std::wstring::npos, key);
    }

    auto& pattern = *sequence.Clips[0].Pattern;
    pattern.SwingEvery = SwingGrid::Eighths;
    pattern.GraceMs = 18;
    pattern.GraceVelocity = 35;
    pattern.Groove = GrooveKind::FromClip;
    pattern.GrooveAmount = 65;
    pattern.GrooveClipId = L"feel";
    pattern.Lanes[0].Push = -12;
    pattern.Lanes[1].Push = 40;
    pattern.Lanes[1].PushInTicks = true;
    pattern.Lanes[1].Swing = 66;
    pattern.Lanes[2].StepTicks = 160;
    pattern.Lanes[2].StepCount = 24;
    FindStep(pattern.Lanes[1], 4)->Grace = StepGrace::Flam;
    FindStep(pattern.Lanes[1], 12)->Grace = StepGrace::Drag;
    FindStep(pattern.Lanes[2], 1)->Ratchet = 3;
    FindStep(pattern.Lanes[2], 1)->Timing = RatchetTiming::SlowingDown;

    auto const text = WriteSequenceJson(sequence);

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, read).Succeeded());

    auto const& back = *FindClip(read, L"drums")->Pattern;
    VERIFY_IS_TRUE(SamePatternTiming(pattern, back));

    for (size_t i = 0; i < pattern.Lanes.size(); ++i)
    {
        VERIFY_IS_TRUE(SameLaneTiming(pattern.Lanes[i], back.Lanes[i]));
        VERIFY_IS_TRUE(pattern.Lanes[i].Steps == back.Lanes[i].Steps);
        VERIFY_IS_TRUE(back.Lanes[i].Unknown == nullptr || back.Lanes[i].Unknown.Size() == 0);
    }

    VERIFY_IS_TRUE(back.Unknown == nullptr || back.Unknown.Size() == 0);

    // A file from a newer version with a groove this one doesn't know plays no groove.
    std::wstring unknown = text;
    auto const at = unknown.find(L"\"groove\": \"clip\"");
    VERIFY_IS_TRUE(at != std::wstring::npos);
    unknown.replace(at, 16, L"\"groove\": \"zz\"");

    Sequence other{};
    VERIFY_IS_TRUE(ReadSequenceJson(unknown, other).Succeeded());
    VERIFY_IS_TRUE(FindClip(other, L"drums")->Pattern->Groove == GrooveKind::None);
}
