// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <WexTestClass.h>

#include "PlaybackChannelEdit.h"
#include "SmfTestFileBuilder.h"
#include "midi_file_smf_reader.h"

using namespace midifile;
using namespace midiplayer;
using namespace smftest;
using namespace WEX::TestExecution;

class PlaybackChannelEditTests : public WEX::TestClass<PlaybackChannelEditTests>
{
public:
    BEGIN_TEST_CLASS(PlaybackChannelEditTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(OverridesOnlyApplyToSingleChannelTracksInThatQueueEntry);
    TEST_METHOD(SharedDestinationUsesOtherTracksEffectiveChannels);
    TEST_METHOD(SetupFromAnotherTrackDoesNotAutomaticallyFollowTheNotes);
};

namespace
{
    MidiSequence ReadTracks(_In_ std::vector<TrackBuilder> const& tracks)
    {
        MidiSequence sequence{};
        auto const bytes = BuildFile(1, 480, tracks);
        VERIFY_IS_TRUE(ParseStandardMidiFile(bytes, sequence, ReadLimits{}).Succeeded());
        return sequence;
    }

    TrackBuilder Notes(_In_ uint8_t channel)
    {
        TrackBuilder track{};
        track.NoteOn(0, channel, 60, 100).NoteOff(240, channel, 60, 0).EndOfTrack();
        return track;
    }
}

void PlaybackChannelEditTests::OverridesOnlyApplyToSingleChannelTracksInThatQueueEntry()
{
    TrackBuilder multiple{};
    multiple.NoteOn(0, 0, 60, 100).NoteOn(0, 1, 64, 100)
        .NoteOff(240, 0, 60, 0).NoteOff(0, 1, 64, 0).EndOfTrack();
    auto const sequence = ReadTracks({ Notes(2), multiple });
    TrackChannelOverrides entry{
        { uint16_t{ 0 }, uint8_t{ 15 } },
        { uint16_t{ 1 }, uint8_t{ 15 } },
        { uint16_t{ 2 }, uint8_t{ 15 } }
    };

    VERIFY_ARE_EQUAL(uint8_t{ 15 }, PlaybackChannelOverride(sequence, entry, 0).value_or(0));
    VERIFY_IS_FALSE(PlaybackChannelOverride(sequence, entry, 1).has_value());
    VERIFY_IS_FALSE(PlaybackChannelOverride(sequence, entry, 2).has_value());
    VERIFY_IS_FALSE(PlaybackChannelOverride(sequence, {}, 0).has_value());

    entry.erase(0);
    VERIFY_IS_FALSE(PlaybackChannelOverride(sequence, entry, 0).has_value());
    VERIFY_ARE_EQUAL(uint16_t{ 1u << 2 }, sequence.Tracks[0].ChannelMask);
}

void PlaybackChannelEditTests::SharedDestinationUsesOtherTracksEffectiveChannels()
{
    auto const sequence = ReadTracks({ Notes(0), Notes(1), Notes(2) });

    VERIFY_IS_TRUE(GetPlaybackChannelWarnings(sequence, {}, 0, 0, 1).SharedDestination);
    VERIFY_IS_FALSE(GetPlaybackChannelWarnings(sequence, { { uint16_t{ 1 }, uint8_t{ 4 } } }, 0, 0, 1).SharedDestination);
    VERIFY_IS_TRUE(GetPlaybackChannelWarnings(sequence, { { uint16_t{ 2 }, uint8_t{ 4 } } }, 0, 0, 4).SharedDestination);
}

void PlaybackChannelEditTests::SetupFromAnotherTrackDoesNotAutomaticallyFollowTheNotes()
{
    TrackBuilder setup{};
    setup.ProgramChange(0, 0, 17).EndOfTrack();
    auto const sequence = ReadTracks({ Notes(0), setup, Notes(0) });

    VERIFY_IS_TRUE(GetPlaybackChannelWarnings(sequence, {}, 0, 0, 4).SetupLeftOnSource);
    VERIFY_IS_FALSE(GetPlaybackChannelWarnings(sequence, { { uint16_t{ 1 }, uint8_t{ 4 } } }, 0, 0, 4).SetupLeftOnSource);
}
