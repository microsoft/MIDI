// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PreviewVoicesTests.h"

#include "PreviewVoices.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    Note MakeNote(int64_t tick, int64_t length, uint8_t number, uint8_t channel = 0)
    {
        Note note{};
        note.Tick = tick;
        note.Length = length;
        note.Number = number;
        note.Channel = channel;
        note.Velocity = 0x8000;
        return note;
    }

    std::vector<int32_t> Numbers(std::vector<Note> const& notes)
    {
        std::vector<int32_t> numbers{};

        for (auto const& note : notes)
        {
            numbers.push_back(note.Number);
        }

        std::sort(numbers.begin(), numbers.end());
        return numbers;
    }

    std::vector<int32_t> Numbers(std::vector<PreviewVoice> const& voices)
    {
        std::vector<int32_t> numbers{};

        for (auto const& voice : voices)
        {
            numbers.push_back(voice.Number);
        }

        std::sort(numbers.begin(), numbers.end());
        return numbers;
    }

    Track MakeTrack(std::wstring id, std::wstring clipId, std::wstring endpoint)
    {
        Track track{};
        track.Id = std::move(id);
        track.Destination.Endpoint.Name = std::move(endpoint);
        track.Timeline.push_back(Placement{ std::move(clipId), 0, 0 });
        return track;
    }

    // Two tracks, each with a one-bar clip holding one note for the whole bar.
    Sequence MakeSong()
    {
        Sequence sequence{};

        Clip low{};
        low.Id = L"low";
        low.Length = 3840;
        low.Notes = { MakeNote(0, 3840, 40) };

        Clip high{};
        high.Id = L"high";
        high.Length = 3840;
        high.Notes = { MakeNote(0, 3840, 70) };

        sequence.Clips = { low, high };
        sequence.Tracks = { MakeTrack(L"a", L"low", L"Synth"), MakeTrack(L"b", L"high", L"Synth") };
        return sequence;
    }

    PreviewVoice MakeVoice(uint8_t number)
    {
        PreviewVoice voice{};
        voice.Destination.Endpoint.Name = L"Synth";
        voice.Number = number;
        return voice;
    }

    struct Sent
    {
        int32_t Number{ 0 };
        bool On{ false };
    };
}

void PreviewVoicesTests::ClipNotesSoundFromTheirStartUntilTheirEnd()
{
    Clip clip{};
    clip.Loop = false;
    clip.Length = 3840;
    clip.Notes = { MakeNote(0, 960, 60), MakeNote(0, 1920, 64), MakeNote(960, 960, 67) };

    VERIFY_ARE_EQUAL(std::vector<int32_t>({ 60, 64 }), Numbers(NotesSoundingInClip(clip, 0)));

    // A note ends where the next begins: at 960, 60 has stopped and 67 has started.
    VERIFY_ARE_EQUAL(std::vector<int32_t>({ 64, 67 }), Numbers(NotesSoundingInClip(clip, 960)));
    VERIFY_ARE_EQUAL(std::vector<int32_t>{}, Numbers(NotesSoundingInClip(clip, 1920)));
    VERIFY_ARE_EQUAL(std::vector<int32_t>{}, Numbers(NotesSoundingInClip(clip, -1)));

    // A clip that doesn't loop doesn't come round again.
    VERIFY_ARE_EQUAL(std::vector<int32_t>{}, Numbers(NotesSoundingInClip(clip, 3840)));
}

void PreviewVoicesTests::LoopingClipsGoRoundAndCutNotesAtTheirEnd()
{
    Clip clip{};
    clip.Loop = true;
    clip.Length = 1920;
    clip.Notes = { MakeNote(0, 480, 60), MakeNote(1440, 960, 62) };

    // The second pass plays the first again.
    VERIFY_ARE_EQUAL(std::vector<int32_t>({ 60 }), Numbers(NotesSoundingInClip(clip, 1920 + 100)));
    VERIFY_ARE_EQUAL(std::vector<int32_t>({ 62 }), Numbers(NotesSoundingInClip(clip, 1920 + 1500)));

    // 62 would run past the end, but a looping clip's notes stop where it goes round, so at the
    // start of the next pass only 60 sounds.
    VERIFY_ARE_EQUAL(std::vector<int32_t>({ 60 }), Numbers(NotesSoundingInClip(clip, 1920)));
}

void PreviewVoicesTests::PlacementsPlayTheirClipAtTheirPlace()
{
    Sequence sequence{};

    Clip clip{};
    clip.Id = L"c";
    clip.Loop = true;
    clip.Length = 960;
    clip.Notes = { MakeNote(0, 480, 60) };
    sequence.Clips = { clip };

    // At bar 2, played for two passes.
    Placement placement{ L"c", 3840, 1920 };

    VERIFY_ARE_EQUAL(std::vector<int32_t>{}, Numbers(NotesSoundingInPlacement(sequence, placement, 100)));
    VERIFY_ARE_EQUAL(std::vector<int32_t>({ 60 }), Numbers(NotesSoundingInPlacement(sequence, placement, 3840 + 100)));
    VERIFY_ARE_EQUAL(std::vector<int32_t>{}, Numbers(NotesSoundingInPlacement(sequence, placement, 3840 + 600)));
    VERIFY_ARE_EQUAL(std::vector<int32_t>({ 60 }), Numbers(NotesSoundingInPlacement(sequence, placement, 3840 + 960 + 100)));

    // Past the placement's end, nothing, though the clip would go on looping.
    VERIFY_ARE_EQUAL(std::vector<int32_t>{}, Numbers(NotesSoundingInPlacement(sequence, placement, 3840 + 1920 + 100)));

    // A clip that isn't there plays nothing.
    VERIFY_ARE_EQUAL(std::vector<int32_t>{}, Numbers(NotesSoundingInPlacement(sequence, Placement{ L"gone", 0, 0 }, 10)));
}

void PreviewVoicesTests::TheSongLeavesOutWhatPlaybackLeavesOut()
{
    auto sequence = MakeSong();
    VERIFY_ARE_EQUAL(std::vector<int32_t>({ 40, 70 }), Numbers(SongVoicesAt(sequence, 100, MaximumSongPreviewNotes)));

    sequence.Tracks[1].Muted = true;
    VERIFY_ARE_EQUAL(std::vector<int32_t>({ 40 }), Numbers(SongVoicesAt(sequence, 100, MaximumSongPreviewNotes)));

    sequence.Tracks[1].Muted = false;
    sequence.Tracks[1].Soloed = true;
    VERIFY_ARE_EQUAL(std::vector<int32_t>({ 70 }), Numbers(SongVoicesAt(sequence, 100, MaximumSongPreviewNotes)));

    // A soloed folder lets its tracks be heard; a muted one silences them.
    Track folder{};
    folder.Id = L"f";
    folder.IsFolder = true;
    folder.Soloed = true;
    folder.Children = { sequence.Tracks[0] };
    sequence.Tracks[1].Soloed = false;
    sequence.Tracks = { folder, sequence.Tracks[1] };
    VERIFY_ARE_EQUAL(std::vector<int32_t>({ 40 }), Numbers(SongVoicesAt(sequence, 100, MaximumSongPreviewNotes)));

    sequence.Tracks[0].Soloed = false;
    sequence.Tracks[0].Muted = true;
    VERIFY_ARE_EQUAL(std::vector<int32_t>({ 70 }), Numbers(SongVoicesAt(sequence, 100, MaximumSongPreviewNotes)));

    // A track with no device to play to has nothing to preview.
    sequence.Tracks[1].Destination.Endpoint = {};
    VERIFY_ARE_EQUAL(std::vector<int32_t>{}, Numbers(SongVoicesAt(sequence, 100, MaximumSongPreviewNotes)));
}

void PreviewVoicesTests::VoicesTakeTheDestinationChannelAndAreCapped()
{
    TrackDestination keepOwn{};
    keepOwn.Endpoint.Name = L"Synth";
    keepOwn.Channel = -1;

    std::vector<PreviewVoice> voices{};
    AddVoices(keepOwn, { MakeNote(0, 10, 60, 9), MakeNote(0, 10, 60, 9), MakeNote(0, 10, 60, 2) }, 32, voices);

    // The same note on the same channel is one voice; on another channel it's another.
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(voices.size()));
    VERIFY_ARE_EQUAL(9, static_cast<int32_t>(voices[0].Destination.Channel));
    VERIFY_ARE_EQUAL(2, static_cast<int32_t>(voices[1].Destination.Channel));

    TrackDestination channel5{};
    channel5.Endpoint.Name = L"Synth";
    channel5.Channel = 4;

    voices.clear();
    AddVoices(channel5, { MakeNote(0, 10, 60, 9), MakeNote(0, 10, 60, 2) }, 32, voices);
    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(voices.size()));
    VERIFY_ARE_EQUAL(4, static_cast<int32_t>(voices[0].Destination.Channel));

    std::vector<Note> many{};

    for (uint8_t number = 0; number < 100; ++number)
    {
        many.push_back(MakeNote(0, 10, number));
    }

    voices.clear();
    AddVoices(channel5, many, MaximumClipPreviewNotes, voices);
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(MaximumClipPreviewNotes), static_cast<uint32_t>(voices.size()));
}

void PreviewVoicesTests::MovingStopsOnlyTheNotesThatAreGone()
{
    PreviewVoices preview{};
    std::vector<Sent> sent{};
    auto const send = [&sent](PreviewVoice const& voice, bool on) { sent.push_back(Sent{ voice.Number, on }); };

    preview.Play({ MakeVoice(60), MakeVoice(64) }, 32, send);
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(sent.size()));
    VERIFY_IS_TRUE(sent[0].On && sent[1].On);

    // 64 keeps sounding untouched; 60 stops before 67 starts.
    sent.clear();
    preview.Play({ MakeVoice(64), MakeVoice(67) }, 32, send);
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(sent.size()));
    VERIFY_ARE_EQUAL(60, sent[0].Number);
    VERIFY_IS_FALSE(sent[0].On);
    VERIFY_ARE_EQUAL(67, sent[1].Number);
    VERIFY_IS_TRUE(sent[1].On);
    VERIFY_ARE_EQUAL(std::vector<int32_t>({ 64, 67 }), Numbers(preview.Sounding()));

    // The same notes again send nothing.
    sent.clear();
    preview.Play({ MakeVoice(67), MakeVoice(64) }, 32, send);
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(sent.size()));

    // No more than the cap sound at once.
    preview.Play({ MakeVoice(1), MakeVoice(2), MakeVoice(3) }, 2, send);
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(preview.Sounding().size()));

    // The same note on another channel is another note.
    auto other = MakeVoice(1);
    other.Destination.Channel = 5;
    auto const change = DiffVoices({ MakeVoice(1) }, { other });
    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(change.Stop.size()));
    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(change.Start.size()));
}

void PreviewVoicesTests::StopAllEndsEveryNoteEvenWhenSendingFails()
{
    PreviewVoices preview{};
    std::vector<Sent> sent{};
    auto fail = true;

    auto const send = [&sent, &fail](PreviewVoice const& voice, bool on)
    {
        sent.push_back(Sent{ voice.Number, on });

        if (fail)
        {
            throw std::runtime_error("the device went away");
        }
    };

    // A note whose note on failed still gets its note off.
    preview.Play({ MakeVoice(60), MakeVoice(64) }, 32, send);
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(preview.Sounding().size()));

    sent.clear();
    preview.StopAll(send);
    VERIFY_IS_FALSE(preview.IsSounding());
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(sent.size()));
    VERIFY_IS_FALSE(sent[0].On || sent[1].On);

    // Once stopped, stopping again sends nothing.
    fail = false;
    sent.clear();
    preview.StopAll(send);
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(sent.size()));
}
