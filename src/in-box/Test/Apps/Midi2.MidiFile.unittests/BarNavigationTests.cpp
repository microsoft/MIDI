// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "BarNavigationTests.h"
#include "SmfTestFileBuilder.h"

#include "midi_file_smf_reader.h"
#include "BarNavigation.h"

#include <windows.h>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;

using namespace midifile;
using namespace smftest;

namespace
{
    constexpr uint16_t TicksPerQuarterNote = 480;
    constexpr uint32_t TicksPerFourFourBar = TicksPerQuarterNote * 4;

    // At 120 beats per minute a 4/4 bar is exactly two seconds.
    constexpr uint64_t MicrosecondsPerFourFourBar = 2'000'000;

    MidiSequence Parse(std::vector<uint8_t> const& bytes)
    {
        MidiSequence sequence{};
        VERIFY_IS_TRUE(ParseStandardMidiFile(std::span<uint8_t const>{ bytes.data(), bytes.size() }, sequence, ReadLimits{}).Succeeded());
        return sequence;
    }

    // One note held for this many ticks, in 4/4 at 120 beats per minute.
    MidiSequence FourFourSequence(uint32_t lengthTicks)
    {
        TrackBuilder track{};

        track
            .Tempo(0, 500000)
            .TimeSignature(0, 4, 2)
            .NoteOn(0, 0, 60, 100)
            .NoteOff(lengthTicks, 0, 60, 0)
            .EndOfTrack();

        return Parse(BuildFile(0, TicksPerQuarterNote, { track }));
    }
}

void BarNavigationTests::StepsForwardOneBarAtATime()
{
    auto const sequence = FourFourSequence(TicksPerFourFourBar * 4);

    VERIFY_IS_TRUE(midiplayer::SequenceHasBars(sequence));

    VERIFY_ARE_EQUAL(MicrosecondsPerFourFourBar, midiplayer::BarForwardTarget(sequence, 0));
    VERIFY_ARE_EQUAL(MicrosecondsPerFourFourBar * 2, midiplayer::BarForwardTarget(sequence, MicrosecondsPerFourFourBar));
    VERIFY_ARE_EQUAL(MicrosecondsPerFourFourBar * 2, midiplayer::BarForwardTarget(sequence, MicrosecondsPerFourFourBar + 1'500'000));
}

void BarNavigationTests::StepsBackToTheBarStartThenTheBarBefore()
{
    auto const sequence = FourFourSequence(TicksPerFourFourBar * 4);

    // Part way into bar 3, back goes to its start.
    VERIFY_ARE_EQUAL(MicrosecondsPerFourFourBar * 2, midiplayer::BarBackTarget(sequence, MicrosecondsPerFourFourBar * 2 + 300'000, 0));

    // Already at the start of bar 3, it goes to bar 2.
    VERIFY_ARE_EQUAL(MicrosecondsPerFourFourBar, midiplayer::BarBackTarget(sequence, MicrosecondsPerFourFourBar * 2, 0));

    // Just after the start of bar 3 while playing, inside the grace, it goes to bar 2 as well.
    VERIFY_ARE_EQUAL(MicrosecondsPerFourFourBar, midiplayer::BarBackTarget(sequence, MicrosecondsPerFourFourBar * 2 + 300'000, 500'000));

    // Nothing before the first bar.
    VERIFY_ARE_EQUAL(uint64_t{ 0 }, midiplayer::BarBackTarget(sequence, 0, 500'000));
    VERIFY_ARE_EQUAL(uint64_t{ 0 }, midiplayer::BarBackTarget(sequence, 100'000, 500'000));
}

void BarNavigationTests::NewTimeSignatureStartsABar()
{
    TrackBuilder track{};

    // 4/4, then 3/4 written half way through the first bar.
    track
        .Tempo(0, 500000)
        .TimeSignature(0, 4, 2)
        .NoteOn(0, 0, 60, 100)
        .TimeSignature(960, 3, 2)
        .NoteOff(TicksPerFourFourBar * 3, 0, 60, 0)
        .EndOfTrack();

    auto const sequence = Parse(BuildFile(0, TicksPerQuarterNote, { track }));

    // Tick 960 is one second in, and a 3/4 bar lasts a second and a half.
    VERIFY_ARE_EQUAL(uint64_t{ 1'000'000 }, midiplayer::BarForwardTarget(sequence, 0));
    VERIFY_ARE_EQUAL(uint64_t{ 2'500'000 }, midiplayer::BarForwardTarget(sequence, 1'000'000));

    VERIFY_ARE_EQUAL(uint64_t{ 1'000'000 }, midiplayer::BarBackTarget(sequence, 2'000'000, 0));
    VERIFY_ARE_EQUAL(uint64_t{ 0 }, midiplayer::BarBackTarget(sequence, 1'000'000, 0));
}

void BarNavigationTests::ForwardFromTheLastBarGoesToTheEnd()
{
    // Two and a half bars, so the last one is cut short.
    auto const sequence = FourFourSequence(TicksPerFourFourBar * 5 / 2);

    VERIFY_ARE_EQUAL(uint64_t{ 5'000'000 }, sequence.DurationMicroseconds);
    VERIFY_ARE_EQUAL(sequence.DurationMicroseconds, midiplayer::BarForwardTarget(sequence, MicrosecondsPerFourFourBar * 2));
    VERIFY_ARE_EQUAL(sequence.DurationMicroseconds, midiplayer::BarForwardTarget(sequence, sequence.DurationMicroseconds));
}

void BarNavigationTests::DoesNotStickOnAnUnevenTempo()
{
    TrackBuilder track{};

    // 7/8 bars end half way through a beat, and the tempo is odd, so a bar start converted to
    // microseconds and back comes out a tick short unless the player allows for it.
    constexpr uint32_t TicksPerSevenEightBar = TicksPerQuarterNote * 7 / 2;

    track
        .Tempo(0, 437113)
        .TimeSignature(0, 7, 3)
        .NoteOn(0, 0, 60, 100)
        .NoteOff(TicksPerSevenEightBar * 40, 0, 60, 0)
        .EndOfTrack();

    auto const sequence = Parse(BuildFile(0, TicksPerQuarterNote, { track }));

    uint64_t position = 0;

    for (uint32_t bar = 1; bar <= 40; ++bar)
    {
        position = midiplayer::BarForwardTarget(sequence, position);

        VERIFY_ARE_EQUAL(sequence.MicrosecondsAtTick(bar * TicksPerSevenEightBar), position);
    }

    for (uint32_t bar = 39; bar != UINT32_MAX; --bar)
    {
        position = midiplayer::BarBackTarget(sequence, position, 0);

        VERIFY_ARE_EQUAL(sequence.MicrosecondsAtTick(bar * TicksPerSevenEightBar), position);
    }
}

void BarNavigationTests::SmpteFilesHaveNoBars()
{
    TrackBuilder track{};

    track
        .NoteOn(0, 0, 60, 100)
        .NoteOff(1000, 0, 60, 0)
        .EndOfTrack();

    // 25 frames per second, 40 ticks per frame.
    uint16_t const division = static_cast<uint16_t>((static_cast<uint8_t>(-25) << 8) | 40);

    auto const sequence = Parse(BuildFile(0, division, { track }));

    VERIFY_IS_FALSE(midiplayer::SequenceHasBars(sequence));
}
