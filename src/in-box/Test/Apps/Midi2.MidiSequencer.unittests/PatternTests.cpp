// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PatternTests.h"
#include "SequenceTestData.h"

#include "MusicXmlExport.h"
#include "SequenceEdits.h"
#include "SequencePattern.h"
#include "SequencePatternEvents.h"
#include "SequencePatternLocks.h"
#include "SequencePatternTiming.h"
#include "SequenceRender.h"
#include "SequenceSerializer.h"
#include "SequenceUndo.h"
#include "StandardMidiFileBridge.h"

#include <algorithm>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Bar = TicksPerQuarterNote * 4;
    constexpr int64_t Step = TicksPerQuarterNote / 4;

    bool Contains(std::wstring const& text, std::wstring_view part)
    {
        return text.find(part) != std::wstring::npos;
    }

    PatternStep On(uint16_t index)
    {
        PatternStep step{};
        step.Index = index;
        return step;
    }

    // One track playing one pattern clip from the start, for a number of bars.
    Sequence PatternSequence(PatternSettings pattern, int64_t bars, uint32_t seed = 1234)
    {
        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };

        Clip clip{};
        clip.Id = L"c-p";
        clip.Kind = ClipKind::Pattern;
        clip.Name = L"Beat";
        clip.Seed = seed;
        clip.Pattern = std::move(pattern);
        sequence.Clips = { clip };

        Track track{};
        track.Id = L"t-1";
        track.Name = L"Drums";
        track.Destination.Endpoint = EndpointRef{ L"Drum machine", L"" };
        track.Timeline = { Placement{ L"c-p", 0, bars * Bar } };
        sequence.Tracks = { track };

        NormalizeSequence(sequence);
        return sequence;
    }

    std::vector<RenderedMessage> RenderAll(Sequence const& sequence, int64_t from, int64_t to)
    {
        std::vector<RenderedMessage> messages{};
        RenderTrack(sequence, sequence.Tracks[0], from, to, messages, RenderOptions{});
        return messages;
    }

    std::vector<RenderedMessage> NoteOns(Sequence const& sequence, int64_t from, int64_t to)
    {
        auto messages = RenderAll(sequence, from, to);
        std::erase_if(messages, [](RenderedMessage const& message) { return message.Kind != RenderedKind::NoteOn; });
        return messages;
    }

    std::vector<int64_t> Ticks(std::vector<RenderedMessage> const& messages)
    {
        std::vector<int64_t> ticks{};

        for (auto const& message : messages)
        {
            ticks.push_back(message.Tick);
        }

        return ticks;
    }

    uint8_t NoteNumber(RenderedMessage const& message) noexcept { return static_cast<uint8_t>((message.Words[0] >> 8) & 0x7F); }
    uint8_t Channel(RenderedMessage const& message) noexcept { return static_cast<uint8_t>((message.Words[0] >> 16) & 0x0F); }
    uint16_t Velocity(RenderedMessage const& message) noexcept { return static_cast<uint16_t>(message.Words[1] >> 16); }

    bool SameMessages(std::vector<RenderedMessage> const& a, std::vector<RenderedMessage> const& b)
    {
        if (a.size() != b.size())
        {
            return false;
        }

        for (size_t i = 0; i < a.size(); ++i)
        {
            if (a[i].Tick != b[i].Tick || a[i].Kind != b[i].Kind || a[i].Words != b[i].Words || a[i].WordCount != b[i].WordCount)
            {
                return false;
            }
        }

        return true;
    }

    // A pattern that uses most of what a step can do.
    PatternSettings BusyPattern()
    {
        auto pattern = MakeDrumPattern();
        pattern.Swing = 60;

        auto& kick = pattern.Lanes[0];
        kick.Steps = { On(0), On(4), On(8), On(12), On(14) };
        kick.Steps[4].Chance = 35;

        auto& snare = pattern.Lanes[1];
        snare.Steps = { On(4), On(12), On(15) };
        snare.Steps[0].Nudge = -20;
        snare.Steps[2].Velocity = 9000;
        snare.Steps[2].Condition = StepCondition::Every;
        snare.Steps[2].Every = 2;
        snare.Steps[2].Of = 2;

        auto& hat = pattern.Lanes[2];
        hat.StepCount = 12;
        hat.Steps = { On(0), On(2), On(3), On(6), On(9) };
        hat.Steps[2].Ratchet = 3;
        hat.Steps[2].Shape = RatchetShape::Softer;
        hat.Steps[4].Chance = 60;

        auto& open = pattern.Lanes[3];
        open.StepCount = 7;
        open.Steps = { On(0), On(5) };
        open.Steps[1].Condition = StepCondition::NotFirstPass;
        open.Steps[1].Length = 300;

        return pattern;
    }

    PatternEventStep EventOn(uint16_t index, uint32_t value)
    {
        PatternEventStep step{};
        step.Index = index;
        step.Value = value;
        return step;
    }

    PatternEventLane EventLane(LaneTarget target, uint16_t number, uint8_t channel, std::vector<PatternEventStep> steps)
    {
        auto lane = MakePatternEventLane(target, number, channel, 16);
        lane.Steps = std::move(steps);
        return lane;
    }

    // What the pattern's event lanes sent, in the order a render gave it.
    std::vector<RenderedMessage> EventMessages(Sequence const& sequence, int64_t from, int64_t to)
    {
        auto messages = RenderAll(sequence, from, to);
        std::erase_if(messages, [](RenderedMessage const& message) { return message.Origin != RenderedOrigin::PatternEventStep; });
        return messages;
    }

    StepLock Lock(LaneTarget target, uint8_t number, uint32_t value)
    {
        StepLock lock{};
        lock.Target = target;
        lock.Number = number;
        lock.Value = value;
        return lock;
    }

    PatternStep LockedOn(uint16_t index, std::initializer_list<StepLock> locks)
    {
        auto step = On(index);

        for (auto const& lock : locks)
        {
            VERIFY_IS_TRUE(SetStepLock(step, lock));
        }

        return step;
    }

    // A drum pattern where only the kick lane plays, these steps.
    PatternSettings KickOnly(std::vector<PatternStep> steps)
    {
        auto pattern = MakeDrumPattern();

        for (auto& lane : pattern.Lanes)
        {
            lane.Steps.clear();
        }

        pattern.Lanes[0].Steps = std::move(steps);
        return pattern;
    }

    std::vector<RenderedMessage> RenderFor(Sequence const& sequence, int64_t from, int64_t to, bool midi2)
    {
        RenderOptions options{};
        options.Midi2 = midi2;

        std::vector<RenderedMessage> messages{};
        RenderTrack(sequence, sequence.Tracks[0], from, to, messages, options);
        return messages;
    }

    // What the steps' locks sent, in the order a render gave it.
    std::vector<RenderedMessage> LockMessages(Sequence const& sequence, int64_t from, int64_t to, bool midi2 = true)
    {
        auto messages = RenderFor(sequence, from, to, midi2);
        std::erase_if(messages, [](RenderedMessage const& message) { return message.Origin != RenderedOrigin::PatternStepLock; });
        return messages;
    }

    // A MIDI 2.0 Control Change for this controller, on any channel.
    bool IsControlChange(RenderedMessage const& message, uint8_t controller) noexcept
    {
        return message.WordCount == 2 && (message.Words[0] & 0xFFF07F00u) == (0x40B00000u | (static_cast<uint32_t>(controller) << 8));
    }
}

void PatternTests::APatternPlaysItsSteps()
{
    auto pattern = MakeDrumPattern();
    pattern.Lanes[0].Steps = { On(0), On(4), On(8), On(12) };
    pattern.Lanes[1].Steps = { On(4) };

    auto const sequence = PatternSequence(pattern, 1);
    VERIFY_ARE_EQUAL(Bar, sequence.Clips[0].Length);

    auto const ons = NoteOns(sequence, 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 5 }, ons.size());
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, 960, 960, 1920, 2880 }) == Ticks(ons));

    VERIFY_ARE_EQUAL(uint8_t{ 36 }, NoteNumber(ons[0]));
    VERIFY_ARE_EQUAL(uint8_t{ 36 }, NoteNumber(ons[1]));
    VERIFY_ARE_EQUAL(uint8_t{ 38 }, NoteNumber(ons[2]));

    // On channel 10, the General MIDI drum channel, at the default velocity.
    VERIFY_ARE_EQUAL(uint8_t{ 9 }, Channel(ons[0]));
    VERIFY_ARE_EQUAL(PatternStep{}.Velocity, Velocity(ons[0]));

    // Each hit lasts half a step.
    auto const all = RenderAll(sequence, 0, Bar);
    auto const firstOff = std::find_if(all.begin(), all.end(), [](RenderedMessage const& message) { return message.Kind == RenderedKind::NoteOff; });
    VERIFY_IS_TRUE(firstOff != all.end());
    VERIFY_ARE_EQUAL(Step / 2, firstOff->Tick);
}

void PatternTests::LanesKeepTheirOwnLength()
{
    auto pattern = MakeDrumPattern();
    pattern.Lanes[0].Steps = { On(0) };
    pattern.Lanes[2].StepCount = 12;
    pattern.Lanes[2].Steps = { On(0) };

    // The 12-step hat comes round every 12 steps while the kick goes round every 16.
    auto sequence = PatternSequence(pattern, 3);
    auto hats = NoteOns(sequence, 0, 3 * Bar);
    std::erase_if(hats, [](RenderedMessage const& message) { return NoteNumber(message) != 42; });
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, 12 * Step, 24 * Step, 36 * Step }) == Ticks(hats));

    // They line up again after 48 steps, and a 7-step lane with a step on makes it 336.
    VERIFY_ARE_EQUAL(uint64_t{ 48 }, PatternCycleSteps(pattern, false, 100000));
    pattern.Lanes[3].StepCount = 7;
    pattern.Lanes[3].Steps = { On(1) };
    VERIFY_ARE_EQUAL(uint64_t{ 336 }, PatternCycleSteps(pattern, false, 100000));
    VERIFY_ARE_EQUAL(uint64_t{ 100 }, PatternCycleSteps(pattern, false, 100));

    // Turned off, every lane runs the pattern's 16 steps.
    pattern.LanesKeepLength = false;
    sequence = PatternSequence(pattern, 3);
    hats = NoteOns(sequence, 0, 3 * Bar);
    std::erase_if(hats, [](RenderedMessage const& message) { return NoteNumber(message) != 42; });
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Bar, 2 * Bar }) == Ticks(hats));

    // A new step count moves the lanes that ran the old one. The 12 and 7 step lanes keep theirs.
    SetPatternStepCount(pattern, 8);
    VERIFY_ARE_EQUAL(uint16_t{ 8 }, pattern.StepCount);
    VERIFY_ARE_EQUAL(uint16_t{ 8 }, pattern.Lanes[0].StepCount);
    VERIFY_ARE_EQUAL(uint16_t{ 8 }, pattern.Lanes[1].StepCount);
    VERIFY_ARE_EQUAL(uint16_t{ 12 }, pattern.Lanes[2].StepCount);
    VERIFY_ARE_EQUAL(uint16_t{ 7 }, pattern.Lanes[3].StepCount);
}

void PatternTests::SwingAndNudgeMoveSteps()
{
    auto pattern = MakeDrumPattern();
    pattern.Swing = 75;
    pattern.Lanes[0].Steps = { On(0), On(1), On(2), On(3) };

    auto const swung = NoteOns(PatternSequence(pattern, 1), 0, Bar);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Step + Step / 2, 2 * Step, 3 * Step + Step / 2 }) == Ticks(swung));

    // A nudge moves one step, never more than half a step, and never before the clip starts.
    pattern.Swing = 50;
    pattern.Lanes[0].Steps = { On(0), On(4), On(8) };
    pattern.Lanes[0].Steps[0].Nudge = -60;
    pattern.Lanes[0].Steps[1].Nudge = -30;
    pattern.Lanes[0].Steps[2].Nudge = 5000;

    auto const nudged = NoteOns(PatternSequence(pattern, 1), 0, Bar);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, 4 * Step - 30, 8 * Step + Step / 2 }) == Ticks(nudged));
}

void PatternTests::RatchetsRepeatInsideTheStep()
{
    auto pattern = MakeDrumPattern();
    pattern.Lanes[0].Steps = { On(0) };
    pattern.Lanes[0].Steps[0].Ratchet = 3;
    pattern.Lanes[0].Steps[0].Shape = RatchetShape::Softer;
    pattern.Lanes[0].Steps[0].Velocity = 50000;

    auto const sequence = PatternSequence(pattern, 1);
    auto const ons = NoteOns(sequence, 0, Bar);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, 80, 160 }) == Ticks(ons));
    VERIFY_ARE_EQUAL(uint16_t{ 50000 }, Velocity(ons[0]));
    VERIFY_ARE_EQUAL(uint16_t{ 40000 }, Velocity(ons[1]));
    VERIFY_ARE_EQUAL(uint16_t{ 30000 }, Velocity(ons[2]));

    // Each repeat lasts half of its share of the step.
    auto const all = RenderAll(sequence, 0, Bar);
    auto const firstOff = std::find_if(all.begin(), all.end(), [](RenderedMessage const& message) { return message.Kind == RenderedKind::NoteOff; });
    VERIFY_ARE_EQUAL(int64_t{ 40 }, firstOff->Tick);

    // Louder rises to the step's velocity on the last repeat.
    pattern.Lanes[0].Steps[0].Ratchet = 4;
    pattern.Lanes[0].Steps[0].Shape = RatchetShape::Louder;
    auto const louder = NoteOns(PatternSequence(pattern, 1), 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 4 }, louder.size());
    VERIFY_IS_TRUE(Velocity(louder[0]) < Velocity(louder[1]));
    VERIFY_IS_TRUE(Velocity(louder[1]) < Velocity(louder[2]));
    VERIFY_ARE_EQUAL(uint16_t{ 50000 }, Velocity(louder[3]));
}

void PatternTests::ConditionsCountPassesThroughTheLane()
{
    auto pattern = MakeDrumPattern();

    pattern.Lanes[0].Steps = { On(0) };
    pattern.Lanes[0].Steps[0].Condition = StepCondition::Every;
    pattern.Lanes[0].Steps[0].Every = 2;
    pattern.Lanes[0].Steps[0].Of = 1;

    pattern.Lanes[1].Steps = { On(0) };
    pattern.Lanes[1].Steps[0].Condition = StepCondition::FirstPass;

    pattern.Lanes[2].Steps = { On(0) };
    pattern.Lanes[2].Steps[0].Condition = StepCondition::NotFirstPass;

    // A 12-step lane counts its own passes.
    pattern.Lanes[3].StepCount = 12;
    pattern.Lanes[3].Steps = { On(0) };
    pattern.Lanes[3].Steps[0].Condition = StepCondition::Every;
    pattern.Lanes[3].Steps[0].Every = 2;
    pattern.Lanes[3].Steps[0].Of = 2;

    auto const ons = NoteOns(PatternSequence(pattern, 4), 0, 4 * Bar);

    auto const of = [&ons](uint8_t note)
    {
        std::vector<int64_t> ticks{};

        for (auto const& message : ons)
        {
            if (NoteNumber(message) == note)
            {
                ticks.push_back(message.Tick);
            }
        }

        return ticks;
    };

    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, 2 * Bar }) == of(36));
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0 }) == of(38));
    VERIFY_IS_TRUE((std::vector<int64_t>{ Bar, 2 * Bar, 3 * Bar }) == of(42));
    VERIFY_IS_TRUE((std::vector<int64_t>{ 12 * Step, 36 * Step, 60 * Step }) == of(46));

    // With conditions, the kick's lane takes 2 passes of 16 to come round and the 12-step lane 2
    // passes of 12, so everything lines up after 96 steps.
    VERIFY_ARE_EQUAL(uint64_t{ 96 }, PatternCycleSteps(pattern, true, 100000));
}

void PatternTests::ChanceIsTheSameEveryTime()
{
    auto pattern = MakeDrumPattern();

    for (uint16_t i = 0; i < 16; ++i)
    {
        pattern.Lanes[0].Steps.push_back(On(i));
        pattern.Lanes[0].Steps.back().Chance = 50;
    }

    auto const sequence = PatternSequence(pattern, 8, 777);
    auto const first = NoteOns(sequence, 0, 8 * Bar);
    auto const second = NoteOns(sequence, 0, 8 * Bar);

    VERIFY_IS_TRUE(SameMessages(first, second));
    VERIFY_IS_TRUE(first.size() > 128 * 3 / 10);
    VERIFY_IS_TRUE(first.size() < 128 * 7 / 10);

    // A new seed, which is what Vary does, gives other hits.
    auto const varied = NoteOns(PatternSequence(pattern, 8, 778), 0, 8 * Bar);
    VERIFY_IS_FALSE(SameMessages(first, varied));

    // Moving the lane doesn't change which of its steps play.
    auto moved = sequence;
    std::rotate(moved.Clips[0].Pattern->Lanes.begin(), moved.Clips[0].Pattern->Lanes.begin() + 1, moved.Clips[0].Pattern->Lanes.end());
    VERIFY_IS_TRUE(SameMessages(first, NoteOns(moved, 0, 8 * Bar)));

    // Never and always.
    for (auto& step : pattern.Lanes[0].Steps) { step.Chance = 0; }
    VERIFY_IS_TRUE(NoteOns(PatternSequence(pattern, 8), 0, 8 * Bar).empty());

    for (auto& step : pattern.Lanes[0].Steps) { step.Chance = 100; }
    VERIFY_ARE_EQUAL(size_t{ 128 }, NoteOns(PatternSequence(pattern, 8), 0, 8 * Bar).size());
}

void PatternTests::MelodicStepsPlayTheirOwnNotes()
{
    auto pattern = MakeMelodicPattern();
    VERIFY_ARE_EQUAL(size_t{ 1 }, pattern.Lanes.size());

    pattern.Lanes[0].Steps = { On(0), On(1), On(2) };
    pattern.Lanes[0].Steps[0].Note = 40;
    pattern.Lanes[0].Steps[1].Note = 43;
    pattern.Lanes[0].Steps[1].Accent = true;
    pattern.Lanes[0].Steps[2].Note = 45;
    pattern.Lanes[0].Steps[2].Slide = true;

    auto const sequence = PatternSequence(pattern, 1);
    auto const ons = NoteOns(sequence, 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 3 }, ons.size());
    VERIFY_ARE_EQUAL(uint8_t{ 40 }, NoteNumber(ons[0]));
    VERIFY_ARE_EQUAL(uint8_t{ 43 }, NoteNumber(ons[1]));
    VERIFY_ARE_EQUAL(uint8_t{ 45 }, NoteNumber(ons[2]));
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, Channel(ons[0]));

    // An accent plays at full velocity.
    VERIFY_ARE_EQUAL(uint16_t{ 0xFFFF }, Velocity(ons[1]));

    // A slide runs on into the next step.
    auto const all = RenderAll(sequence, 0, Bar);
    auto const slideOff = std::find_if(all.begin(), all.end(), [](RenderedMessage const& message)
    {
        return message.Kind == RenderedKind::NoteOff && NoteNumber(message) == 45;
    });

    VERIFY_ARE_EQUAL(2 * Step + Step + Step / 4, slideOff->Tick);

    // A melodic pattern has exactly one lane.
    pattern.Lanes.push_back(MakePatternLane(60, 16));
    NormalizePattern(pattern);
    VERIFY_ARE_EQUAL(size_t{ 1 }, pattern.Lanes.size());
}

void PatternTests::MutedAndSoloedLanes()
{
    auto pattern = MakeDrumPattern();
    pattern.Lanes[0].Steps = { On(0) };
    pattern.Lanes[1].Steps = { On(0) };

    pattern.Lanes[0].Muted = true;
    auto ons = NoteOns(PatternSequence(pattern, 1), 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 1 }, ons.size());
    VERIFY_ARE_EQUAL(uint8_t{ 38 }, NoteNumber(ons[0]));

    // A soloed lane with nothing on silences the rest.
    pattern.Lanes[0].Muted = false;
    pattern.Lanes[2].Soloed = true;
    VERIFY_IS_TRUE(NoteOns(PatternSequence(pattern, 1), 0, Bar).empty());

    pattern.Lanes[0].Soloed = true;
    ons = NoteOns(PatternSequence(pattern, 1), 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 1 }, ons.size());
    VERIFY_ARE_EQUAL(uint8_t{ 36 }, NoteNumber(ons[0]));
}

void PatternTests::APieceAtATimeMatchesTheWhole()
{
    auto const sequence = PatternSequence(BusyPattern(), 8);
    auto const whole = RenderAll(sequence, 0, 8 * Bar);
    VERIFY_IS_TRUE(whole.size() > 100);

    // The engine renders in short windows. Every hit comes out once, whatever the window.
    for (int64_t const window : { int64_t{ 37 }, int64_t{ 240 }, int64_t{ 1001 } })
    {
        std::vector<RenderedMessage> pieces{};

        for (int64_t from = 0; from < 8 * Bar; from += window)
        {
            RenderTrack(sequence, sequence.Tracks[0], from, std::min(from + window, 8 * Bar), pieces, RenderOptions{});
        }

        std::vector<RenderedMessage> wholeOns{ whole };
        std::erase_if(wholeOns, [](RenderedMessage const& message) { return message.Kind != RenderedKind::NoteOn; });
        std::erase_if(pieces, [](RenderedMessage const& message) { return message.Kind != RenderedKind::NoteOn; });

        Log::Comment(String().Format(L"Window %lld: %zu note ons, %zu whole", window, pieces.size(), wholeOns.size()));
        VERIFY_IS_TRUE(SameMessages(wholeOns, pieces));
    }
}

void PatternTests::PatternsRoundTripThroughTheFile()
{
    auto sequence = PatternSequence(BusyPattern(), 4);

    auto melodic = MakePatternClip(L"Acid line", PatternMode::Melodic);
    melodic.Pattern->Lanes[0].Steps = { On(0), On(3) };
    melodic.Pattern->Lanes[0].Steps[0].Note = 40;
    melodic.Pattern->Lanes[0].Steps[1].Accent = true;
    melodic.Pattern->Lanes[0].Steps[1].Slide = true;
    sequence.Clips.push_back(melodic);
    sequence.Clips[0].Pattern->Lanes[1].Name = L"Ghost snare";
    sequence.Clips[0].Pattern->Lanes[3].Muted = true;
    NormalizeSequence(sequence);

    auto const text = WriteSequenceJson(sequence);

    VERIFY_IS_TRUE(Contains(text, L"\"kind\": \"pattern\""));
    VERIFY_IS_TRUE(Contains(text, L"\"mode\": \"melodic\""));
    VERIFY_IS_TRUE(Contains(text, L"\"stepCount\": 12"));
    VERIFY_IS_TRUE(Contains(text, L"\"swing\": 60"));
    VERIFY_IS_TRUE(Contains(text, L"\"condition\": \"2:2\""));
    VERIFY_IS_TRUE(Contains(text, L"\"condition\": \"notFirstPass\""));
    VERIFY_IS_TRUE(Contains(text, L"\"ratchet\": 3, \"shape\": \"softer\""));
    VERIFY_IS_TRUE(Contains(text, L"\"note\": 40"));
    VERIFY_IS_TRUE(Contains(text, L"\"accent\": true, \"slide\": true"));

    // A pattern's notes come from its steps, so they aren't written.
    VERIFY_IS_FALSE(Contains(text, L"\"notes\""));

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, read).Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 2 }, read.Clips.size());

    for (size_t c = 0; c < 2; ++c)
    {
        auto const& before = *sequence.Clips[c].Pattern;
        auto const& after = *read.Clips[c].Pattern;

        VERIFY_ARE_EQUAL(static_cast<int>(before.Mode), static_cast<int>(after.Mode));
        VERIFY_ARE_EQUAL(before.StepCount, after.StepCount);
        VERIFY_ARE_EQUAL(before.StepTicks, after.StepTicks);
        VERIFY_ARE_EQUAL(before.Swing, after.Swing);
        VERIFY_ARE_EQUAL(before.LanesKeepLength, after.LanesKeepLength);
        VERIFY_ARE_EQUAL(before.Channel, after.Channel);
        VERIFY_ARE_EQUAL(before.Lanes.size(), after.Lanes.size());

        for (size_t i = 0; i < before.Lanes.size(); ++i)
        {
            VERIFY_ARE_EQUAL(before.Lanes[i].Id, after.Lanes[i].Id);
            VERIFY_ARE_EQUAL(before.Lanes[i].Name, after.Lanes[i].Name);
            VERIFY_ARE_EQUAL(before.Lanes[i].Note, after.Lanes[i].Note);
            VERIFY_ARE_EQUAL(before.Lanes[i].StepCount, after.Lanes[i].StepCount);
            VERIFY_ARE_EQUAL(before.Lanes[i].Muted, after.Lanes[i].Muted);
            VERIFY_ARE_EQUAL(before.Lanes[i].Soloed, after.Lanes[i].Soloed);
            VERIFY_IS_TRUE(before.Lanes[i].Steps == after.Lanes[i].Steps);
        }

        // The drawn notes are worked out again when it's read.
        VERIFY_ARE_EQUAL(sequence.Clips[c].Notes.size(), read.Clips[c].Notes.size());
        VERIFY_ARE_EQUAL(sequence.Clips[c].Length, read.Clips[c].Length);
    }

    VERIFY_ARE_EQUAL(text, WriteSequenceJson(read));
}

void PatternTests::DamagedPatternsAreClampedOrSkipped()
{
    std::wstring const text = LR"({
  "fileVersion": 1,
  "tracks": [],
  "clips": [ { "id": "c-1", "kind": "pattern", "name": "P", "length": 1,
    "notes": [ [0, 100, 0, 60, 1000] ],
    "settings": { "mode": "drums", "stepCount": 500, "stepTicks": 480, "swing": 99, "channel": 40, "futureKey": 1,
      "lanes": [
        { "id": "p-1", "note": 300, "stepCount": 0, "steps": [ [0, 70000], [3, 100, { "chance": 250, "ratchet": 30, "condition": "9:2", "length": 0, "nudge": 99999, "shape": "wobbly" }], [64, 1], "junk", [2] ] },
        "junk"
      ] } } ]
})";

    Sequence read{};
    auto const result = ReadSequenceJson(text, read);
    VERIFY_IS_TRUE(result.Succeeded());

    // Three steps and one lane that couldn't be used.
    VERIFY_ARE_EQUAL(size_t{ 4 }, result.SkippedItems);

    auto const& pattern = *read.Clips[0].Pattern;
    VERIFY_ARE_EQUAL(uint16_t{ MaximumPatternSteps }, pattern.StepCount);
    VERIFY_ARE_EQUAL(int64_t{ 480 }, pattern.StepTicks);
    VERIFY_ARE_EQUAL(MaximumSwing, pattern.Swing);
    VERIFY_ARE_EQUAL(uint8_t{ 15 }, pattern.Channel);
    VERIFY_ARE_EQUAL(size_t{ 1 }, pattern.Lanes.size());

    auto const& lane = pattern.Lanes[0];
    VERIFY_ARE_EQUAL(uint8_t{ 127 }, lane.Note);
    VERIFY_ARE_EQUAL(uint16_t{ 1 }, lane.StepCount);
    VERIFY_ARE_EQUAL(size_t{ 2 }, lane.Steps.size());
    VERIFY_ARE_EQUAL(uint16_t{ 0xFFFF }, lane.Steps[0].Velocity);

    auto const& step = lane.Steps[1];
    VERIFY_ARE_EQUAL(uint8_t{ 100 }, step.Chance);
    VERIFY_ARE_EQUAL(MaximumRatchet, step.Ratchet);
    VERIFY_ARE_EQUAL(static_cast<int>(StepCondition::Always), static_cast<int>(step.Condition));
    VERIFY_ARE_EQUAL(static_cast<int>(RatchetShape::Even), static_cast<int>(step.Shape));
    VERIFY_ARE_EQUAL(uint16_t{ 1 }, step.Length);
    VERIFY_ARE_EQUAL(int16_t{ 240 }, step.Nudge);

    // The notes written with it are left out, and its length comes from its steps.
    VERIFY_ARE_EQUAL(int64_t{ 64 * 480 }, read.Clips[0].Length);
    VERIFY_IS_TRUE(std::all_of(read.Clips[0].Notes.begin(), read.Clips[0].Notes.end(), [](Note const& note) { return note.Number == 127; }));

    VERIFY_IS_TRUE(Contains(WriteSequenceJson(read), L"\"futureKey\": 1"));
}

void PatternTests::ThePreviewFollowsThePattern()
{
    auto clip = MakePatternClip(L"Beat", PatternMode::Drums);
    VERIFY_ARE_EQUAL(static_cast<int>(ClipKind::Pattern), static_cast<int>(clip.Kind));
    VERIFY_ARE_EQUAL(size_t{ 4 }, clip.Pattern->Lanes.size());
    VERIFY_ARE_EQUAL(Bar, clip.Length);
    VERIFY_IS_TRUE(clip.Notes.empty());

    clip.Pattern->Lanes[0].Steps = { On(0), On(8) };
    clip.Pattern->Lanes[0].Steps[1].Chance = 40;
    RefreshPatternPreview(clip);

    // Every step that could play is drawn, with its chance on the note.
    VERIFY_ARE_EQUAL(size_t{ 2 }, clip.Notes.size());
    VERIFY_ARE_EQUAL(8 * Step, clip.Notes[1].Tick);
    VERIFY_ARE_EQUAL(uint8_t{ 40 }, clip.Notes[1].Chance);

    // Fewer, longer steps change the clip's length.
    clip.Pattern->StepCount = 8;
    clip.Pattern->StepTicks = 2 * Step;
    RefreshPatternPreview(clip);
    VERIFY_ARE_EQUAL(Bar, clip.Length);
    VERIFY_ARE_EQUAL(size_t{ 1 }, clip.Notes.size());

    // Turning steps on and off.
    auto& lane = clip.Pattern->Lanes[1];
    VERIFY_IS_NOT_NULL(SetStepOn(lane, 5, true, lane.Note));
    VERIFY_IS_NOT_NULL(SetStepOn(lane, 2, true, lane.Note));
    VERIFY_ARE_EQUAL(uint16_t{ 2 }, lane.Steps[0].Index);
    VERIFY_IS_NOT_NULL(FindStep(lane, 5));
    VERIFY_IS_NULL(SetStepOn(lane, 5, false, lane.Note));
    VERIFY_IS_NULL(FindStep(lane, 5));
    VERIFY_ARE_EQUAL(size_t{ 1 }, lane.Steps.size());
}

void PatternTests::MakeNotesPlaysWhatThePatternPlays()
{
    auto pattern = BusyPattern();

    // Chance is kept on the notes, and a notes clip rolls it differently, so leave it out here.
    for (auto& lane : pattern.Lanes)
    {
        for (auto& step : lane.Steps)
        {
            step.Chance = 100;
        }
    }

    auto sequence = PatternSequence(pattern, 16);
    auto const notes = MakeNotesFromPattern(sequence.Clips[0], 64 * Bar);

    // Lanes of 16, 12 and 7 steps, and a snare every 2nd pass of 16: they line up after 672 steps.
    VERIFY_ARE_EQUAL(static_cast<int>(ClipKind::Notes), static_cast<int>(notes.Kind));
    VERIFY_IS_FALSE(notes.Pattern.has_value());
    VERIFY_ARE_EQUAL(int64_t{ 672 } * Step, notes.Length);
    VERIFY_ARE_NOT_EQUAL(sequence.Clips[0].Id, notes.Id);

    // Placed for the same 16 bars, it plays exactly what the pattern played.
    auto copy = sequence;
    copy.Clips.push_back(notes);
    copy.Tracks[0].Timeline = { Placement{ notes.Id, 0, 16 * Bar } };

    VERIFY_IS_TRUE(SameMessages(NoteOns(sequence, 0, 16 * Bar), NoteOns(copy, 0, 16 * Bar)));

    // A step's chance stays on its note.
    sequence.Clips[0].Pattern->Lanes[0].Steps[4].Chance = 35;
    auto const withChance = MakeNotesFromPattern(sequence.Clips[0], 64 * Bar);
    VERIFY_IS_TRUE(std::any_of(withChance.Notes.begin(), withChance.Notes.end(), [](Note const& note) { return note.Chance == 35; }));

    // A short ceiling stops at whole passes.
    VERIFY_ARE_EQUAL(4 * Bar, MakeNotesFromPattern(sequence.Clips[0], 4 * Bar + 100).Length);
}

void PatternTests::PatternEditsUndo()
{
    auto pattern = MakeDrumPattern();
    pattern.Lanes[0].Steps = { On(0) };

    auto sequence = PatternSequence(pattern, 1);
    auto& clip = sequence.Clips[0];
    VERIFY_ARE_EQUAL(size_t{ 1 }, clip.Notes.size());

    auto const before = *clip.Pattern;
    auto after = before;
    SetStepOn(after.Lanes[1], 4, true, after.Lanes[1].Note);
    after.StepCount = 8;

    clip.Pattern = after;
    RefreshPatternPreview(clip);

    UndoStack undo{};
    ChangeList changes{};
    changes.push_back(MakeClipPatternChange(clip.Id, before, after));
    undo.Commit(L"Edit pattern", std::move(changes));

    VERIFY_ARE_EQUAL(size_t{ 2 }, sequence.Clips[0].Notes.size());
    VERIFY_ARE_EQUAL(8 * Step, sequence.Clips[0].Length);

    VERIFY_IS_TRUE(undo.Undo(sequence));
    VERIFY_ARE_EQUAL(size_t{ 1 }, sequence.Clips[0].Notes.size());
    VERIFY_ARE_EQUAL(Bar, sequence.Clips[0].Length);

    VERIFY_IS_TRUE(undo.Redo(sequence));
    VERIFY_ARE_EQUAL(size_t{ 2 }, sequence.Clips[0].Notes.size());
    VERIFY_ARE_EQUAL(8 * Step, sequence.Clips[0].Length);
}

void PatternTests::DraggedLanesMoveInPlace()
{
    auto const order = [](PatternSettings const& pattern)
    {
        std::wstring names{};

        for (auto const& lane : pattern.Lanes)
        {
            names += lane.Name;
        }

        return names;
    };

    PatternSettings pattern{};

    for (auto const name : { L"A", L"B", L"C", L"D" })
    {
        auto lane = MakePatternLane(36, 16);
        lane.Name = name;
        pattern.Lanes.push_back(lane);
    }

    // Down, to the end, and up to the top. A drop lands before the lane it's on.
    VERIFY_IS_TRUE(MovePatternLane(pattern, 0, 2));
    VERIFY_ARE_EQUAL(std::wstring{ L"BACD" }, order(pattern));

    VERIFY_IS_TRUE(MovePatternLane(pattern, 1, 4));
    VERIFY_ARE_EQUAL(std::wstring{ L"BCDA" }, order(pattern));

    VERIFY_IS_TRUE(MovePatternLane(pattern, 3, 0));
    VERIFY_ARE_EQUAL(std::wstring{ L"ABCD" }, order(pattern));

    // Dropped where it already is, or out of range, nothing moves.
    VERIFY_IS_FALSE(MovePatternLane(pattern, 1, 1));
    VERIFY_IS_FALSE(MovePatternLane(pattern, 1, 2));
    VERIFY_IS_FALSE(MovePatternLane(pattern, 4, 0));
    VERIFY_IS_FALSE(MovePatternLane(pattern, 0, 5));
    VERIFY_ARE_EQUAL(std::wstring{ L"ABCD" }, order(pattern));

    // A lane takes its steps with it.
    pattern.Lanes[2].Steps = { On(3) };
    VERIFY_IS_TRUE(MovePatternLane(pattern, 2, 0));
    VERIFY_ARE_EQUAL(std::wstring{ L"CABD" }, order(pattern));
    VERIFY_ARE_EQUAL(size_t{ 1 }, pattern.Lanes[0].Steps.size());
    VERIFY_IS_TRUE(pattern.Lanes[2].Steps.empty());
}

void PatternTests::WholeNoteAndTripletStepsLandOnTheirTicks()
{
    // Four whole-note steps: hits on the first and third are two bars apart.
    auto whole = MakeDrumPattern();
    whole.StepTicks = TicksPerQuarterNote * 4;
    SetPatternStepCount(whole, 4);
    whole.Lanes[0].Steps = { On(0), On(2) };

    auto const wholeSequence = PatternSequence(whole, 4);
    VERIFY_ARE_EQUAL(4 * Bar, wholeSequence.Clips[0].Length);
    VERIFY_ARE_EQUAL(TicksPerQuarterNote * 4, wholeSequence.Clips[0].Pattern->StepTicks);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, 2 * Bar }) == Ticks(NoteOns(wholeSequence, 0, 4 * Bar)));

    // Each hit still lasts half a step: half a bar.
    auto const all = RenderAll(wholeSequence, 0, 4 * Bar);
    auto const firstOff = std::find_if(all.begin(), all.end(), [](RenderedMessage const& message) { return message.Kind == RenderedKind::NoteOff; });
    VERIFY_IS_TRUE(firstOff != all.end());
    VERIFY_ARE_EQUAL(Bar / 2, firstOff->Tick);

    // Half-note triplets: three steps to the bar.
    auto triplets = MakeDrumPattern();
    triplets.StepTicks = TicksPerQuarterNote * 4 / 3;
    SetPatternStepCount(triplets, 3);
    triplets.Lanes[1].Steps = { On(0), On(1), On(2) };

    auto const tripletSequence = PatternSequence(triplets, 2);
    VERIFY_ARE_EQUAL(Bar, tripletSequence.Clips[0].Length);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, 1280, 2560, Bar, Bar + 1280, Bar + 2560 }) == Ticks(NoteOns(tripletSequence, 0, 2 * Bar)));
}

void PatternTests::EventStepsSendEachTargetOnce()
{
    // Program 11 as the UI counts, which is 10 on the wire and stored scaled up from 7 bits.
    auto program = EventLane(LaneTarget::Program, 0, 0, {});
    SetEventStepOn(program, 0, true, ScaleUp(10, 7, 32));
    SetEventStepOn(program, 4, true, ScaleUp(127, 7, 32));

    auto pattern = MakeDrumPattern();
    pattern.EventLanes = {
        EventLane(LaneTarget::Controller, 74, 2, { EventOn(0, 0x40000000), EventOn(4, 0xFFFFFFFF) }),
        EventLane(LaneTarget::PitchBend, 0, 0, { EventOn(0, 0x80000000), EventOn(4, 0) }),
        EventLane(LaneTarget::ChannelPressure, 0, 1, { EventOn(0, 0xFFFFFFFF), EventOn(4, 0) }),
        program,
        EventLane(LaneTarget::Registered, 3 * 128 + 5, 0, { EventOn(0, 0x12345678), EventOn(4, 0) }),
        EventLane(LaneTarget::Assignable, 128 + 2, 0, { EventOn(0, 0x01020304), EventOn(4, 0) }),
    };

    auto const sequence = PatternSequence(pattern, 1);
    auto const sent = EventMessages(sequence, 0, Bar);

    // Each step sends once, lane by lane at each tick, and a pattern with only event steps has no notes.
    VERIFY_ARE_EQUAL(size_t{ 12 }, sent.size());
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, 0, 0, 0, 0, 0, 960, 960, 960, 960, 960, 960 }) == Ticks(sent));
    VERIFY_IS_TRUE(NoteOns(sequence, 0, Bar).empty());

    uint32_t const first[6][2]{
        { 0x40B24A00u, 0x40000000u }, { 0x40E00000u, 0x80000000u }, { 0x40D10000u, 0xFFFFFFFFu },
        { 0x40C00000u, 0x0A000000u }, { 0x40200305u, 0x12345678u }, { 0x40300102u, 0x01020304u } };
    uint32_t const second[6][2]{
        { 0x40B24A00u, 0xFFFFFFFFu }, { 0x40E00000u, 0u }, { 0x40D10000u, 0u },
        { 0x40C00000u, 0x7F000000u }, { 0x40200305u, 0u }, { 0x40300102u, 0u } };

    for (size_t i = 0; i < 6; ++i)
    {
        VERIFY_ARE_EQUAL(uint8_t{ 2 }, sent[i].WordCount);
        VERIFY_ARE_EQUAL(first[i][0], sent[i].Words[0]);
        VERIFY_ARE_EQUAL(first[i][1], sent[i].Words[1]);
        VERIFY_ARE_EQUAL(second[i][0], sent[6 + i].Words[0]);
        VERIFY_ARE_EQUAL(second[i][1], sent[6 + i].Words[1]);
    }
}

void PatternTests::EventOnlyPatternsPlay()
{
    auto pattern = MakeDrumPattern();
    pattern.Lanes.clear();
    pattern.EventLanes = { EventLane(LaneTarget::Controller, 1, 0, { EventOn(2, 0x10000000) }) };

    auto const sequence = PatternSequence(pattern, 2);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 2 * Step, Bar + 2 * Step }) == Ticks(EventMessages(sequence, 0, 2 * Bar)));
}

void PatternTests::EventStepsFollowSwingPushAndNudge()
{
    // A lane pushed 30 ticks late, a step 20 early, and a lane pushed and nudged past the pass's end,
    // which plays at the pass's last tick.
    auto pattern = MakeDrumPattern();
    pattern.Swing = 50;

    auto early = EventLane(LaneTarget::Controller, 1, 0, { EventOn(0, 1), EventOn(4, 2) });
    early.PushInTicks = true;
    early.Push = 30;
    early.Steps[1].Nudge = -20;

    auto last = EventLane(LaneTarget::Controller, 2, 0, { EventOn(15, 3) });
    last.PushInTicks = true;
    last.Push = MaximumLanePushTicks;
    last.Steps[0].Nudge = static_cast<int16_t>(Step / 2);

    pattern.EventLanes = { early, last };

    auto const sequence = PatternSequence(pattern, 1);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 30, 970, Bar - 1 }) == Ticks(EventMessages(sequence, 0, Bar)));

    // Swing delays the odd steps of an event lane as it does a note lane's.
    auto swung = MakeDrumPattern();
    swung.Swing = 66;
    swung.EventLanes = { EventLane(LaneTarget::Controller, 1, 0, { EventOn(1, 1), EventOn(2, 2) }) };

    auto const swungTicks = Ticks(EventMessages(PatternSequence(swung, 1), 0, Bar));
    VERIFY_ARE_EQUAL(size_t{ 2 }, swungTicks.size());
    VERIFY_IS_TRUE(swungTicks[0] > Step && swungTicks[0] < 2 * Step);
    VERIFY_ARE_EQUAL(2 * Step, swungTicks[1]);
}

void PatternTests::EventsSortBetweenOtherMessagesAndNotes()
{
    auto pattern = MakeDrumPattern();
    pattern.Lanes[0].Steps = { On(0) };
    pattern.EventLanes = { EventLane(LaneTarget::Controller, 74, 0, { EventOn(0, 0x40000000) }) };

    auto sequence = PatternSequence(pattern, 1);
    sequence.Clips[0].Events = { testdata::MakeEvent(0, 0x20B00764) };
    NormalizeSequence(sequence);

    // At one tick: the clip's own message, the event step, then the note. The note's end comes with it.
    auto all = RenderAll(sequence, 0, 1);
    std::erase_if(all, [](RenderedMessage const& message) { return message.Kind == RenderedKind::NoteOff; });
    VERIFY_ARE_EQUAL(size_t{ 3 }, all.size());
    VERIFY_IS_TRUE(all[0].Kind == RenderedKind::Other && all[0].Origin == RenderedOrigin::Legacy);
    VERIFY_ARE_EQUAL(0x20B00764u, all[0].Words[0]);
    VERIFY_IS_TRUE(all[1].Kind == RenderedKind::Other && all[1].Origin == RenderedOrigin::PatternEventStep);
    VERIFY_ARE_EQUAL(0x40B04A00u, all[1].Words[0]);
    VERIFY_IS_TRUE(all[2].Kind == RenderedKind::NoteOn);
}

void PatternTests::EventStepsPlayTheSameInPieces()
{
    auto pattern = MakeDrumPattern();
    pattern.Swing = 60;

    auto cutoff = EventLane(LaneTarget::Controller, 1, 0, { EventOn(0, 1), EventOn(3, 2), EventOn(7, 3), EventOn(15, 4) });
    cutoff.Push = 20;
    cutoff.PushInTicks = true;
    cutoff.Steps[1].Chance = 50;
    cutoff.Steps[2].Condition = StepCondition::Every;
    cutoff.Steps[2].Every = 2;
    cutoff.Steps[2].Of = 2;
    cutoff.Steps[3].Nudge = 100;

    // A lane with its own step size, so its steps land between the pattern's.
    auto bend = EventLane(LaneTarget::PitchBend, 0, 1, { EventOn(2, 0x80000000), EventOn(9, 0x10000000) });
    bend.StepCount = 12;
    bend.StepTicks = 320;
    bend.Steps[1].Chance = 60;

    pattern.EventLanes = { cutoff, bend };

    auto const sequence = PatternSequence(pattern, 8);
    auto const whole = EventMessages(sequence, 0, 8 * Bar);

    // The steps that always play alone make 24, and chance and conditions add to them.
    VERIFY_IS_TRUE(whole.size() >= 24);
    VERIFY_IS_TRUE(SameMessages(whole, EventMessages(sequence, 0, 8 * Bar)));

    for (int64_t const window : { int64_t{ 37 }, int64_t{ 240 }, int64_t{ 1001 } })
    {
        std::vector<RenderedMessage> pieces{};

        for (int64_t from = 0; from < 8 * Bar; from += window)
        {
            RenderTrack(sequence, sequence.Tracks[0], from, std::min(from + window, 8 * Bar), pieces, RenderOptions{});
        }

        std::erase_if(pieces, [](RenderedMessage const& message) { return message.Origin != RenderedOrigin::PatternEventStep; });

        Log::Comment(String().Format(L"Window %lld: %zu event messages, %zu whole", window, pieces.size(), whole.size()));
        VERIFY_IS_TRUE(SameMessages(whole, pieces));
    }
}

void PatternTests::EventLanesLeaveNotesAlone()
{
    // One pattern for both renders: a lane's id seeds its chances, and a new pattern gets new ids.
    auto pattern = BusyPattern();
    auto const plain = PatternSequence(pattern, 8);

    pattern.EventLanes = { EventLane(LaneTarget::Controller, 74, 0, { EventOn(0, 1), EventOn(5, 2) }) };
    pattern.EventLanes[0].Steps[1].Chance = 50;
    auto const withEvents = PatternSequence(pattern, 8);

    // Everything the note lanes and the clip send comes out exactly as it did.
    auto const before = RenderAll(plain, 0, 8 * Bar);
    auto after = RenderAll(withEvents, 0, 8 * Bar);
    VERIFY_IS_TRUE(before.size() > 100);

    std::erase_if(after, [](RenderedMessage const& message) { return message.Origin == RenderedOrigin::PatternEventStep; });
    VERIFY_IS_TRUE(SameMessages(before, after));
    VERIFY_IS_FALSE(EventMessages(withEvents, 0, 8 * Bar).empty());
}

void PatternTests::EventLanesRoundTripThroughTheFile()
{
    // Nothing in the pattern needs the newer version, so it keeps the first.
    auto const plainText = WriteSequenceJson(PatternSequence(BusyPattern(), 2));
    VERIFY_IS_TRUE(Contains(plainText, L"\"fileVersion\": 1"));
    VERIFY_IS_FALSE(Contains(plainText, L"eventLanes"));

    auto program = EventLane(LaneTarget::Program, 0, 3, {});
    SetEventStepOn(program, 1, true, ScaleUp(10, 7, 32));

    auto pattern = BusyPattern();
    pattern.EventLanes = {
        EventLane(LaneTarget::Controller, 74, 2, { EventOn(0, 0x40000000), EventOn(4, 0xFFFFFFFF) }),
        EventLane(LaneTarget::PitchBend, 0, 0, { EventOn(0, 0x80000000) }),
        EventLane(LaneTarget::ChannelPressure, 0, 1, { EventOn(7, 0x01000000) }),
        program,
        EventLane(LaneTarget::Registered, 3 * 128 + 5, 0, { EventOn(0, 0x12345678) }),
        EventLane(LaneTarget::Assignable, 128 + 2, 0, { EventOn(2, 0x01020304) }),
    };

    auto& lane = pattern.EventLanes[0];
    lane.Name = L"Cutoff";
    lane.Muted = true;
    lane.Push = -15;
    lane.PushInTicks = true;
    lane.Swing = 62;
    lane.StepTicks = 320;
    lane.StepCount = 12;
    lane.Steps[0].Chance = 40;
    lane.Steps[1].Condition = StepCondition::Every;
    lane.Steps[1].Every = 3;
    lane.Steps[1].Of = 2;
    lane.Steps[1].Nudge = -30;

    auto const sequence = PatternSequence(pattern, 2);
    auto const text = WriteSequenceJson(sequence);

    VERIFY_IS_TRUE(Contains(text, L"\"fileVersion\": 2"));
    VERIFY_IS_TRUE(Contains(text, L"\"eventLanes\""));

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, read).Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 6 }, read.Clips[0].Pattern->EventLanes.size());
    VERIFY_IS_TRUE(SamePatternEvents(*sequence.Clips[0].Pattern, *read.Clips[0].Pattern));
    VERIFY_ARE_EQUAL(text, WriteSequenceJson(read));

    // It plays what it did before it was saved, and the note lanes are untouched.
    VERIFY_IS_TRUE(SameMessages(RenderAll(sequence, 0, 2 * Bar), RenderAll(read, 0, 2 * Bar)));
}

void PatternTests::MakeNotesCarriesTheEventMessages()
{
    auto pattern = MakeDrumPattern();
    pattern.Lanes[0].Steps = { On(0) };

    auto lane = EventLane(LaneTarget::Controller, 74, 0, { EventOn(0, 0x40000000), EventOn(8, 0xC0000000), EventOn(12, 0x20000000) });
    lane.Steps[1].Chance = 0;
    lane.Steps[2].Condition = StepCondition::Every;
    lane.Steps[2].Every = 2;
    lane.Steps[2].Of = 2;
    pattern.EventLanes = { lane };

    auto const sequence = PatternSequence(pattern, 2);
    auto const notes = MakeNotesFromPattern(sequence.Clips[0], 8 * Bar);

    // Two passes make the every-second-pass step line up. The step that never plays isn't there,
    // and the one that plays on the second pass only is.
    VERIFY_ARE_EQUAL(2 * Bar, notes.Length);
    VERIFY_ARE_EQUAL(size_t{ 3 }, notes.Events.size());
    VERIFY_ARE_EQUAL(int64_t{ 0 }, notes.Events[0].Tick);
    VERIFY_ARE_EQUAL(Bar, notes.Events[1].Tick);
    VERIFY_ARE_EQUAL(Bar + 12 * Step, notes.Events[2].Tick);

    // Placed, the notes clip sends the same messages the pattern did.
    auto copy = sequence;
    copy.Clips.push_back(notes);
    copy.Tracks[0].Timeline = { Placement{ notes.Id, 0, 2 * Bar } };

    auto const others = [](Sequence const& song)
    {
        auto messages = RenderAll(song, 0, 2 * Bar);
        std::erase_if(messages, [](RenderedMessage const& message) { return message.Kind != RenderedKind::Other; });
        return messages;
    };

    auto const fromPattern = others(sequence);
    VERIFY_ARE_EQUAL(size_t{ 3 }, fromPattern.size());
    VERIFY_IS_TRUE(SameMessages(fromPattern, others(copy)));
}

void PatternTests::OnlyEditsThatAddADuplicateTargetAreRefused()
{
    auto pattern = MakeDrumPattern();
    pattern.EventLanes = {
        EventLane(LaneTarget::Controller, 74, 1, { EventOn(0, 1) }),
        EventLane(LaneTarget::Controller, 74, 2, { EventOn(0, 2) }),
    };

    auto sequence = PatternSequence(pattern, 1);
    auto const clipId = sequence.Clips[0].Id;

    // The track keeps each message's own channel, so different channels are different messages.
    sequence.Tracks[0].Destination.Channel = -1;
    VERIFY_IS_TRUE(FindEventCollisions(sequence).empty());

    // An edit that gives both lanes the same channel is the one that's refused.
    auto duplicate = *sequence.Clips[0].Pattern;
    duplicate.EventLanes[1].Channel = 1;

    auto const refused = FindNewEventCollision(sequence, clipId, *sequence.Clips[0].Pattern, duplicate);
    VERIFY_IS_TRUE(refused.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"t-1" }, refused->TrackId);
    VERIFY_ARE_EQUAL(uint16_t{ 74 }, refused->Number);
    VERIFY_ARE_EQUAL(uint8_t{ 1 }, refused->Channel);

    // Once the song has it, an edit that's about something else isn't refused. Both lanes still play, in order.
    sequence.Clips[0].Pattern = duplicate;
    auto unrelated = duplicate;
    unrelated.EventLanes[0].Steps[0].Value = 5;
    VERIFY_IS_FALSE(FindNewEventCollision(sequence, clipId, duplicate, unrelated).has_value());
    VERIFY_ARE_EQUAL(size_t{ 1 }, FindEventCollisions(sequence).size());

    auto const both = EventMessages(sequence, 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 2 }, both.size());
    VERIFY_ARE_EQUAL(1u, both[0].Words[1]);
    VERIFY_ARE_EQUAL(2u, both[1].Words[1]);

    // A track that sets every channel to one makes lanes on different channels the same message.
    // That's a warning, and both lanes still play.
    sequence.Clips[0].Pattern = pattern;
    VERIFY_IS_TRUE(FindEventCollisions(sequence).empty());

    sequence.Tracks[0].Destination.Channel = 5;
    auto const routed = FindEventCollisions(sequence);
    VERIFY_ARE_EQUAL(size_t{ 1 }, routed.size());
    VERIFY_ARE_EQUAL(uint8_t{ 5 }, routed[0].Channel);
    VERIFY_ARE_EQUAL(std::wstring{ L"t-1" }, routed[0].TrackId);
    VERIFY_ARE_EQUAL(size_t{ 2 }, EventMessages(sequence, 0, Bar).size());

    // Three lanes that already send one message from the track, and one that sends another. A
    // warning names each lane with the first earlier lane it matches, so moving lanes or removing
    // one changes the pairs it names. Neither brings a lane into the collision, so neither is
    // refused. A lane added or edited to send that message too is.
    auto const named = [](wchar_t const* id, uint16_t number, uint8_t channel)
    {
        auto made = EventLane(LaneTarget::Controller, number, channel, { EventOn(0, 1) });
        made.Id = id;
        return made;
    };

    auto const onlyLanesJoiningAreRefused = [](Sequence const& song, PatternEventLane const& added)
    {
        auto const& before = *song.Clips[0].Pattern;
        auto const& clip = song.Clips[0].Id;
        VERIFY_ARE_EQUAL(size_t{ 2 }, FindEventCollisions(song).size());

        // a, b, c, other becomes b, c, other, a.
        auto moved = before;
        std::rotate(moved.EventLanes.begin(), moved.EventLanes.begin() + 1, moved.EventLanes.end());
        VERIFY_IS_FALSE(FindNewEventCollision(song, clip, before, moved).has_value());

        auto removed = before;
        removed.EventLanes.erase(removed.EventLanes.begin());
        VERIFY_IS_FALSE(FindNewEventCollision(song, clip, before, removed).has_value());

        auto more = moved;
        more.EventLanes.push_back(added);
        auto const refusedAdded = FindNewEventCollision(song, clip, before, more);
        VERIFY_IS_TRUE(refusedAdded.has_value());
        VERIFY_ARE_EQUAL(added.Id, refusedAdded->SecondLaneId);

        auto joined = moved;
        std::find_if(joined.EventLanes.begin(), joined.EventLanes.end(), [](PatternEventLane const& lane) { return lane.Id == L"other"; })->Number = 74;
        auto const refusedJoined = FindNewEventCollision(song, clip, before, joined);
        VERIFY_IS_TRUE(refusedJoined.has_value());
        VERIFY_ARE_EQUAL(std::wstring{ L"other" }, refusedJoined->SecondLaneId);
    };

    auto three = MakeDrumPattern();
    three.EventLanes = { named(L"a", 74, 1), named(L"b", 74, 1), named(L"c", 74, 1), named(L"other", 10, 1) };
    auto stored = PatternSequence(three, 1);
    stored.Tracks[0].Destination.Channel = -1;
    onlyLanesJoiningAreRefused(stored, named(L"added", 74, 1));

    // The same when it's the track that sends lanes on different channels on one.
    three.EventLanes = { named(L"a", 74, 1), named(L"b", 74, 2), named(L"c", 74, 3), named(L"other", 10, 4) };
    auto oneChannel = PatternSequence(three, 1);
    oneChannel.Tracks[0].Destination.Channel = -1;
    VERIFY_IS_TRUE(FindEventCollisions(oneChannel).empty());

    oneChannel.Tracks[0].Destination.Channel = 5;
    onlyLanesJoiningAreRefused(oneChannel, named(L"added", 74, 4));
}

void PatternTests::EventLanesMatchingAutomationOnlyWarn()
{
    auto pattern = MakeDrumPattern();
    pattern.EventLanes = { EventLane(LaneTarget::Controller, 74, 1, { EventOn(0, 1) }) };

    auto sequence = PatternSequence(pattern, 1);
    auto const clipId = sequence.Clips[0].Id;
    sequence.Tracks[0].Destination.Channel = -1;

    auto lane = MakeLane(LaneTarget::Controller, 74, 2);
    lane.Id = L"auto-1";
    lane.Points = { LanePoint{ 0, 0x10000000, false } };
    sequence.Tracks[0].Lanes.push_back(lane);

    // Another channel isn't the same message, and a lane without points sends nothing.
    VERIFY_IS_TRUE(FindEventCollisions(sequence).empty());

    sequence.Tracks[0].Lanes[0].Channel = 1;
    sequence.Tracks[0].Lanes.push_back(MakeLane(LaneTarget::Controller, 74, 1));

    auto const warned = FindEventCollisions(sequence);
    VERIFY_ARE_EQUAL(size_t{ 1 }, warned.size());
    VERIFY_IS_TRUE(warned[0].WithAutomation);
    VERIFY_ARE_EQUAL(std::wstring{ L"auto-1" }, warned[0].SecondLaneId);
    VERIFY_ARE_EQUAL(std::wstring{ L"t-1" }, warned[0].TrackId);
    VERIFY_ARE_EQUAL(uint8_t{ 1 }, warned[0].Channel);

    // The clip's own automation counts too, and nothing mutes the event or the lane: both play.
    sequence.Tracks[0].Lanes.clear();
    sequence.Clips[0].Lanes.push_back(lane);
    sequence.Clips[0].Lanes[0].Channel = 1;
    VERIFY_ARE_EQUAL(size_t{ 1 }, FindEventCollisions(sequence).size());
    VERIFY_IS_FALSE(EventMessages(sequence, 0, Bar).empty());

    // An edit is never refused for it.
    auto edited = *sequence.Clips[0].Pattern;
    edited.EventLanes[0].Steps[0].Value = 5;
    VERIFY_IS_FALSE(FindNewEventCollision(sequence, clipId, *sequence.Clips[0].Pattern, edited).has_value());

    // A muted event lane sends nothing, so there's nothing to warn about.
    sequence.Clips[0].Pattern->EventLanes[0].Muted = true;
    VERIFY_IS_TRUE(FindEventCollisions(sequence).empty());
}

void PatternTests::MusicXmlReportsEventStepsAsLeftOut()
{
    auto pattern = MakeDrumPattern();
    pattern.EventLanes = { EventLane(LaneTarget::Controller, 74, 0, { EventOn(0, 1), EventOn(4, 2) }) };

    auto const exported = ExportMusicXml(PatternSequence(pattern, 1), {}, MusicXmlText{});
    VERIFY_IS_TRUE(exported.Succeeded);

    // A score has no controllers: each step is one message left out, and the notes still go out.
    auto const noEvents = ExportMusicXml(PatternSequence(MakeDrumPattern(), 1), {}, MusicXmlText{});
    VERIFY_ARE_EQUAL(noEvents.LeftOut.SkippedMessages + 2, exported.LeftOut.SkippedMessages);
    VERIFY_IS_TRUE(exported.LeftOut.Any());
}

void PatternTests::EventLaneEditsUndoAndFollowTheStepCount()
{
    auto pattern = MakeDrumPattern();
    pattern.EventLanes = { EventLane(LaneTarget::Controller, 74, 0, { EventOn(0, 1), EventOn(15, 2) }) };

    auto sequence = PatternSequence(pattern, 1);
    auto& clip = sequence.Clips[0];

    // A lane that ran the pattern's steps goes on running them, so step 15 stops playing.
    auto const before = *clip.Pattern;
    auto after = before;
    SetPatternStepCount(after, 8);
    VERIFY_ARE_EQUAL(uint16_t{ 8 }, after.EventLanes[0].StepCount);

    clip.Pattern = after;
    RefreshPatternPreview(clip);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, 8 * Step }) == Ticks(EventMessages(sequence, 0, 2 * 8 * Step)));

    UndoStack undo{};
    ChangeList changes{};
    changes.push_back(MakeClipPatternChange(clip.Id, before, after));
    undo.Commit(L"Edit pattern", std::move(changes));

    VERIFY_IS_TRUE(undo.Undo(sequence));
    VERIFY_IS_TRUE(SamePatternEvents(before, *sequence.Clips[0].Pattern));
    VERIFY_ARE_EQUAL(uint16_t{ 16 }, sequence.Clips[0].Pattern->EventLanes[0].StepCount);

    VERIFY_IS_TRUE(undo.Redo(sequence));
    VERIFY_IS_TRUE(SamePatternEvents(after, *sequence.Clips[0].Pattern));

    // Shifting wraps steps round the lane and reversing mirrors them.
    auto tools = before;
    VERIFY_IS_TRUE(ShiftEventLaneSteps(tools, 0, 1));
    VERIFY_ARE_EQUAL(uint16_t{ 0 }, tools.EventLanes[0].Steps[0].Index);
    VERIFY_ARE_EQUAL(2u, tools.EventLanes[0].Steps[0].Value);
    VERIFY_ARE_EQUAL(uint16_t{ 1 }, tools.EventLanes[0].Steps[1].Index);

    VERIFY_IS_TRUE(ReverseEventLaneSteps(tools, 0));
    VERIFY_ARE_EQUAL(uint16_t{ 14 }, tools.EventLanes[0].Steps[0].Index);
    VERIFY_ARE_EQUAL(1u, tools.EventLanes[0].Steps[0].Value);
    VERIFY_ARE_EQUAL(uint16_t{ 15 }, tools.EventLanes[0].Steps[1].Index);

    // A pasted lane is a lane of its own, with its own id, and a copy never needs a note lane.
    auto const copied = CopyPatternEventLane(tools, 0);
    VERIFY_IS_TRUE(copied.has_value());
    VERIFY_IS_TRUE(PasteAsNewEventLane(tools, *copied));
    VERIFY_ARE_EQUAL(size_t{ 2 }, tools.EventLanes.size());
    VERIFY_ARE_NOT_EQUAL(tools.EventLanes[0].Id, tools.EventLanes[1].Id);
    VERIFY_IS_TRUE(tools.EventLanes[0].Steps == tools.EventLanes[1].Steps);

    // A program step is kept as the scaled-up program it sends, whatever bits it was given.
    auto programs = MakeDrumPattern();
    programs.EventLanes = { EventLane(LaneTarget::Program, 0, 0, { EventOn(0, 0x7FFFFFFF) }) };
    NormalizePattern(programs);
    VERIFY_ARE_EQUAL(ScaleUp(ScaleDown(0x7FFFFFFFu, 32, 7), 7, 32), programs.EventLanes[0].Steps[0].Value);
}

void PatternTests::StepLocksSetBeforeTheNoteAndGoBackAfter()
{
    auto pattern = KickOnly({ LockedOn(0, { Lock(LaneTarget::Controller, 74, 0x40000000) }) });
    auto sequence = PatternSequence(pattern, 1);

    // The lock, the note, the note's end, then the controller put back, all on the pattern's channel.
    auto const all = RenderAll(sequence, 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 4 }, all.size());

    VERIFY_IS_TRUE(all[0].Origin == RenderedOrigin::PatternStepLock && IsControlChange(all[0], 74));
    VERIFY_ARE_EQUAL(int64_t{ 0 }, all[0].Tick);
    VERIFY_ARE_EQUAL(0x40000000u, all[0].Words[1]);
    VERIFY_ARE_EQUAL(uint8_t{ 9 }, Channel(all[0]));

    VERIFY_IS_TRUE(all[1].Kind == RenderedKind::NoteOn && all[1].Tick == 0);
    VERIFY_IS_TRUE(all[2].Kind == RenderedKind::NoteOff);

    VERIFY_IS_TRUE(all[3].Origin == RenderedOrigin::PatternStepLock && IsControlChange(all[3], 74));
    VERIFY_ARE_EQUAL(all[2].Tick, all[3].Tick);
    VERIFY_ARE_EQUAL(DefaultLockRestore(74), all[3].Words[1]);
    VERIFY_ARE_EQUAL(uint8_t{ 9 }, Channel(all[3]));

    // The pattern's "Restore to" value, when it has one.
    SetLockRestore(*sequence.Clips[0].Pattern, 74, 0x10000000);
    auto const locks = LockMessages(sequence, 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 2 }, locks.size());
    VERIFY_ARE_EQUAL(0x10000000u, locks[1].Words[1]);
}

void PatternTests::LocksOnStepsInARowHoldTheController()
{
    auto pattern = KickOnly({
        LockedOn(0, { Lock(LaneTarget::Controller, 74, 0x10000000) }),
        LockedOn(1, { Lock(LaneTarget::Controller, 74, 0x20000000) }),
        LockedOn(2, { Lock(LaneTarget::Controller, 74, 0x30000000), Lock(LaneTarget::Controller, 71, 0x50000000) }),
        On(3) });

    // Each step sets its value, and the controller goes back once, after the last of them.
    auto const locks = LockMessages(PatternSequence(pattern, 1), 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 6 }, locks.size());
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Step, 2 * Step, 2 * Step, 2 * Step + Step / 2, 2 * Step + Step / 2 }) == Ticks(locks));

    VERIFY_ARE_EQUAL(0x10000000u, locks[0].Words[1]);
    VERIFY_ARE_EQUAL(0x20000000u, locks[1].Words[1]);

    auto const restores = std::count_if(locks.begin(), locks.end(), [](RenderedMessage const& message)
    {
        return message.Tick == 2 * Step + Step / 2;
    });
    VERIFY_ARE_EQUAL(ptrdiff_t{ 2 }, restores);
    VERIFY_IS_TRUE(std::any_of(locks.begin(), locks.end(), [](RenderedMessage const& message)
    {
        return message.Tick == 2 * Step + Step / 2 && IsControlChange(message, 74) && message.Words[1] == DefaultLockRestore(74);
    }));
    VERIFY_IS_TRUE(std::any_of(locks.begin(), locks.end(), [](RenderedMessage const& message)
    {
        return message.Tick == 2 * Step + Step / 2 && IsControlChange(message, 71) && message.Words[1] == DefaultLockRestore(71);
    }));
}

void PatternTests::LocksGoBackToTheEventLaneValue()
{
    auto pattern = KickOnly({
        LockedOn(4, { Lock(LaneTarget::Controller, 74, 0xF0000000) }),
        On(6),
        LockedOn(12, { Lock(LaneTarget::Controller, 74, 0xF0000000) }) });
    pattern.EventLanes = { EventLane(LaneTarget::Controller, 74, 9, { EventOn(0, 0x20000000), EventOn(8, 0x60000000) }) };

    // Each lock goes back to what the event lane is holding at that moment. The plain step at 6
    // comes between them, so the first lock isn't held over to the second.
    auto sequence = PatternSequence(pattern, 1);
    auto locks = LockMessages(sequence, 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 4 }, locks.size());
    VERIFY_ARE_EQUAL(4 * Step + Step / 2, locks[1].Tick);
    VERIFY_ARE_EQUAL(0x20000000u, locks[1].Words[1]);
    VERIFY_ARE_EQUAL(12 * Step + Step / 2, locks[3].Tick);
    VERIFY_ARE_EQUAL(0x60000000u, locks[3].Words[1]);

    // A muted lane, or one on another channel, isn't what the pattern's notes hear.
    sequence.Clips[0].Pattern->EventLanes[0].Muted = true;
    locks = LockMessages(sequence, 0, Bar);
    VERIFY_ARE_EQUAL(DefaultLockRestore(74), locks[1].Words[1]);

    sequence.Clips[0].Pattern->EventLanes[0].Muted = false;
    sequence.Clips[0].Pattern->EventLanes[0].Channel = 2;
    locks = LockMessages(sequence, 0, Bar);
    VERIFY_ARE_EQUAL(DefaultLockRestore(74), locks[1].Words[1]);

    // Before the lane's first step of a pass, it's holding the last value of the pass before.
    // The very first pass has none, so that one goes back to the pattern's value.
    auto later = KickOnly({ LockedOn(4, { Lock(LaneTarget::Controller, 74, 0xF0000000) }) });
    later.EventLanes = { EventLane(LaneTarget::Controller, 74, 9, { EventOn(8, 0x60000000) }) };

    locks = LockMessages(PatternSequence(later, 2), 0, 2 * Bar);
    VERIFY_ARE_EQUAL(size_t{ 4 }, locks.size());
    VERIFY_ARE_EQUAL(DefaultLockRestore(74), locks[1].Words[1]);
    VERIFY_ARE_EQUAL(Bar + 4 * Step + Step / 2, locks[3].Tick);
    VERIFY_ARE_EQUAL(0x60000000u, locks[3].Words[1]);
}

void PatternTests::StepsThatDontPlaySendNoLocks()
{
    auto pattern = KickOnly({
        LockedOn(0, { Lock(LaneTarget::Controller, 74, 0x10000000) }),
        LockedOn(1, { Lock(LaneTarget::Controller, 74, 0x20000000) }),
        LockedOn(4, { Lock(LaneTarget::Controller, 71, 0x30000000) }) });

    // Step 2 never plays, and step 5 only on the second of every two passes.
    pattern.Lanes[0].Steps[1].Chance = 0;
    pattern.Lanes[0].Steps[2].Condition = StepCondition::Every;
    pattern.Lanes[0].Steps[2].Every = 2;
    pattern.Lanes[0].Steps[2].Of = 2;

    // So the first step's lock isn't held by the one after it, and goes back each pass.
    auto const locks = LockMessages(PatternSequence(pattern, 2), 0, 2 * Bar);
    VERIFY_IS_TRUE((std::vector<int64_t>{ 0, Step / 2, Bar, Bar + Step / 2, Bar + 4 * Step, Bar + 4 * Step + Step / 2 }) == Ticks(locks));
    VERIFY_IS_FALSE(std::any_of(locks.begin(), locks.end(), [](RenderedMessage const& message) { return message.Words[1] == 0x20000000u; }));
    VERIFY_IS_TRUE(IsControlChange(locks[4], 71));
}

void PatternTests::RatchetsSetALockOnceAndGoBackAfterTheLastHit()
{
    auto pattern = KickOnly({ LockedOn(0, { Lock(LaneTarget::Controller, 74, 0x40000000) }) });
    pattern.Lanes[0].Steps[0].Ratchet = 3;

    auto const sequence = PatternSequence(pattern, 1);
    auto const all = RenderAll(sequence, 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 3 }, NoteOns(sequence, 0, Bar).size());

    int64_t lastEnd{ 0 };

    for (auto const& message : all)
    {
        if (message.Kind == RenderedKind::NoteOff)
        {
            lastEnd = std::max(lastEnd, message.Tick);
        }
    }

    auto const locks = LockMessages(sequence, 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 2 }, locks.size());
    VERIFY_ARE_EQUAL(int64_t{ 0 }, locks[0].Tick);
    VERIFY_ARE_EQUAL(lastEnd, locks[1].Tick);
    VERIFY_IS_TRUE(lastEnd > Step / 3);
}

void PatternTests::PerNoteLocksChangeJustTheNoteOnMidi2()
{
    auto pattern = KickOnly({ LockedOn(0, {
        Lock(LaneTarget::Registered, 74, 0x12345678),
        Lock(LaneTarget::Assignable, 5, 0x01020304) }) });
    pattern.Lanes[0].Steps[0].Ratchet = 2;

    auto const sequence = PatternSequence(pattern, 1);
    auto const all = RenderAll(sequence, 0, Bar);
    auto const locks = LockMessages(sequence, 0, Bar);

    // Before each hit, a Registered and an Assignable Per-Note Controller for the kick's note 36,
    // and nothing put back afterward.
    VERIFY_ARE_EQUAL(size_t{ 4 }, locks.size());

    auto const ons = NoteOns(sequence, 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 2 }, ons.size());

    for (size_t hit = 0; hit < 2; ++hit)
    {
        VERIFY_ARE_EQUAL(ons[hit].Tick, locks[2 * hit].Tick);
        VERIFY_ARE_EQUAL(ons[hit].Tick, locks[2 * hit + 1].Tick);
        VERIFY_ARE_EQUAL(0x4009244Au, locks[2 * hit].Words[0]);
        VERIFY_ARE_EQUAL(0x12345678u, locks[2 * hit].Words[1]);
        VERIFY_ARE_EQUAL(0x40192405u, locks[2 * hit + 1].Words[0]);
        VERIFY_ARE_EQUAL(0x01020304u, locks[2 * hit + 1].Words[1]);
    }

    // Each goes just before its note on.
    for (size_t i = 0; i < all.size(); ++i)
    {
        if (all[i].Kind == RenderedKind::NoteOn)
        {
            VERIFY_IS_TRUE(i >= 2);
            VERIFY_IS_TRUE(all[i - 1].Origin == RenderedOrigin::PatternStepLock && all[i - 1].Tick == all[i].Tick);
            VERIFY_IS_TRUE(all[i - 2].Origin == RenderedOrigin::PatternStepLock && all[i - 2].Tick == all[i].Tick);
        }
    }
}

void PatternTests::PerNoteLocksOnMidi1FallBackOrAreCounted()
{
    // Per-note volume has a channel controller of the same meaning. Per-note controller 3 and an
    // Assignable one don't.
    auto pattern = KickOnly({ LockedOn(0, {
        Lock(LaneTarget::Registered, 7, 0x40000000),
        Lock(LaneTarget::Registered, 3, 0x12345678),
        Lock(LaneTarget::Assignable, 5, 0x01020304) }) });

    auto const sequence = PatternSequence(pattern, 1);
    auto const locks = LockMessages(sequence, 0, Bar, false);

    // For MIDI 1.0, volume as Control Change 7, put back after the note; the others stay as they
    // are, for what MIDI 1.0 can't say to count.
    auto const volume = std::count_if(locks.begin(), locks.end(), [](RenderedMessage const& message) { return IsControlChange(message, 7); });
    VERIFY_ARE_EQUAL(ptrdiff_t{ 2 }, volume);
    VERIFY_IS_TRUE(std::any_of(locks.begin(), locks.end(), [](RenderedMessage const& message)
    {
        return IsControlChange(message, 7) && message.Tick == 0 && message.Words[1] == 0x40000000u;
    }));
    VERIFY_IS_TRUE(std::any_of(locks.begin(), locks.end(), [](RenderedMessage const& message)
    {
        return IsControlChange(message, 7) && message.Tick == Step / 2 && message.Words[1] == DefaultLockRestore(7);
    }));
    VERIFY_ARE_EQUAL(size_t{ 4 }, locks.size());

    // A Standard MIDI File gets the volume and counts the other two as left out.
    auto const plain = ExportStandardMidiFile(PatternSequence(KickOnly({ On(0) }), 1), {}, ClipFileText{});
    auto const exported = ExportStandardMidiFile(sequence, {}, ClipFileText{});
    VERIFY_IS_TRUE(plain.Succeeded && exported.Succeeded);
    VERIFY_ARE_EQUAL(plain.SkippedMessages + 2, exported.SkippedMessages);
    VERIFY_IS_TRUE(exported.Bytes.size() > plain.Bytes.size());

    // On MIDI 2.0 all three are per-note, and none is put back.
    auto const midi2 = LockMessages(sequence, 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 3 }, midi2.size());
    VERIFY_IS_FALSE(std::any_of(midi2.begin(), midi2.end(), [](RenderedMessage const& message) { return IsControlChange(message, 7); }));
}

void PatternTests::StepLocksPlayTheSameInPieces()
{
    auto pattern = BusyPattern();
    SetStepLock(pattern.Lanes[0].Steps[0], Lock(LaneTarget::Controller, 74, 0x10000000));
    SetStepLock(pattern.Lanes[0].Steps[1], Lock(LaneTarget::Controller, 74, 0x20000000));
    SetStepLock(pattern.Lanes[0].Steps[4], Lock(LaneTarget::Controller, 1, 0x30000000));
    SetStepLock(pattern.Lanes[1].Steps[0], Lock(LaneTarget::Controller, 10, 0x40000000));
    SetStepLock(pattern.Lanes[1].Steps[2], Lock(LaneTarget::Registered, 74, 0x50000000));
    SetStepLock(pattern.Lanes[2].Steps[2], Lock(LaneTarget::Controller, 71, 0x60000000));
    SetStepLock(pattern.Lanes[2].Steps[2], Lock(LaneTarget::Assignable, 9, 0x70000000));
    SetStepLock(pattern.Lanes[3].Steps[1], Lock(LaneTarget::Controller, 91, 0x80000000));
    pattern.EventLanes = { EventLane(LaneTarget::Controller, 74, 9, { EventOn(2, 1), EventOn(9, 2) }) };

    auto const sequence = PatternSequence(pattern, 8);

    auto const sorted = [](std::vector<RenderedMessage> messages)
    {
        std::stable_sort(messages.begin(), messages.end(), [](RenderedMessage const& a, RenderedMessage const& b)
        {
            return a.Tick != b.Tick ? a.Tick < b.Tick : a.Words < b.Words;
        });
        return messages;
    };

    for (bool const midi2 : { true, false })
    {
        auto const whole = sorted(LockMessages(sequence, 0, 8 * Bar, midi2));
        VERIFY_IS_TRUE(whole.size() > 40);

        for (int64_t const window : { int64_t{ 37 }, int64_t{ 240 }, int64_t{ 1001 } })
        {
            std::vector<RenderedMessage> pieces{};
            RenderOptions options{};
            options.Midi2 = midi2;

            for (int64_t from = 0; from < 8 * Bar; from += window)
            {
                RenderTrack(sequence, sequence.Tracks[0], from, std::min(from + window, 8 * Bar), pieces, options);
            }

            std::erase_if(pieces, [](RenderedMessage const& message) { return message.Origin != RenderedOrigin::PatternStepLock; });

            Log::Comment(String().Format(L"Window %lld: %zu lock messages, %zu whole", window, pieces.size(), whole.size()));
            VERIFY_IS_TRUE(SameMessages(whole, sorted(pieces)));
        }
    }

    // The note lanes play exactly what they did without the locks.
    auto notes = RenderAll(sequence, 0, 8 * Bar);
    std::erase_if(notes, [](RenderedMessage const& message) { return message.Origin == RenderedOrigin::PatternStepLock; });

    auto unlocked = sequence;

    for (auto& lane : unlocked.Clips[0].Pattern->Lanes)
    {
        for (auto& step : lane.Steps)
        {
            step.Locks = {};
            step.LockCount = 0;
        }
    }

    VERIFY_IS_TRUE(SameMessages(RenderAll(unlocked, 0, 8 * Bar), notes));
}

void PatternTests::MakeNotesCarriesTheLocks()
{
    auto pattern = KickOnly({
        LockedOn(0, { Lock(LaneTarget::Controller, 74, 0x40000000) }),
        LockedOn(8, { Lock(LaneTarget::Registered, 3, 0x12345678) }) });

    auto const sequence = PatternSequence(pattern, 1);
    auto const notes = MakeNotesFromPattern(sequence.Clips[0], 8 * Bar);
    VERIFY_ARE_EQUAL(size_t{ 3 }, notes.Events.size());

    // Placed, the notes clip sends the same messages the pattern did.
    auto copy = sequence;
    copy.Clips.push_back(notes);
    copy.Tracks[0].Timeline = { Placement{ notes.Id, 0, notes.Length } };

    auto const others = [](Sequence const& song)
    {
        auto messages = RenderAll(song, 0, Bar);
        std::erase_if(messages, [](RenderedMessage const& message) { return message.Kind != RenderedKind::Other; });
        return messages;
    };

    auto const fromPattern = others(sequence);
    VERIFY_ARE_EQUAL(size_t{ 3 }, fromPattern.size());
    VERIFY_IS_TRUE(SameMessages(fromPattern, others(copy)));
}
