// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PerformanceRecorderTests.h"
#include "SequenceTestData.h"

#include "MidiClipFile.h"
#include "PerformanceRecorder.h"
#include "PlaybackEngine.h"

#include "midi_file_smf_reader.h"

#include <algorithm>
#include <format>
#include <map>
#include <mutex>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    // The fake clock counts microseconds: at 120 BPM a quarter note is 500,000.
    constexpr uint64_t PlayPressedAt = 1000000;
    constexpr uint64_t MusicStartsAt = PlayPressedAt + 20000;

    uint64_t At(int64_t tick)
    {
        return MusicStartsAt + static_cast<uint64_t>(std::llround(static_cast<double>(tick) * 500000.0 / TicksPerQuarterNote));
    }

    class NullOutput final : public IEngineOutput
    {
    public:
        void Send(EndpointRef const&, uint64_t, uint32_t const*, uint8_t) noexcept override {}
    };

    struct Fixture
    {
        uint64_t Now{ PlayPressedAt };
        NullOutput Output{};
        PlaybackEngine Engine{ Output, EngineClock{ [this]() { return Now; }, 1000000 } };
        std::shared_ptr<PerformanceTap> Tap{ std::make_shared<PerformanceTap>() };

        void SweepUntil(uint64_t until)
        {
            for (; Now < until; Now += 5000)
            {
                Engine.Sweep();
            }
        }
    };

    Sequence OneTrack(std::vector<Note> notes, int64_t length = Bar)
    {
        Clip clip{};
        clip.Id = L"c-notes";
        clip.Length = length;
        clip.Notes = std::move(notes);

        Track track{};
        track.Id = L"t-keys";
        track.Name = L"Keys";
        track.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
        track.Timeline = { Placement{ clip.Id, 0, 0 } };

        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };
        sequence.Clips = { clip };
        sequence.Tracks = { track };
        NormalizeSequence(sequence);
        return sequence;
    }

    std::wstring MarkerText(PerformanceEvent const& event)
    {
        switch (event.Marker)
        {
        case PerformanceMarkerKind::Scene: return L"Scene: " + event.Text;
        case PerformanceMarkerKind::Transpose: return std::format(L"Transpose {:+}", event.Amount);
        case PerformanceMarkerKind::Jump: return L"Jump";
        default: return event.Text;
        }
    }

    // What the window does: Start begins, Stop ends, and markers get their words.
    PerformanceRecording Drain(PerformanceTap& tap)
    {
        PerformanceRecorder recorder{};

        for (auto& event : tap.Take())
        {
            switch (event.Kind)
            {
            case PerformanceEventKind::Start:
            {
                PerformanceRecording header{};
                header.SequenceName = L"Test";
                header.TicksPerSecond = 1000000;
                header.StartTimestamp = event.Timestamp;
                recorder.Begin(header);
                break;
            }

            case PerformanceEventKind::Stop:
                recorder.End(event.Timestamp);
                break;

            case PerformanceEventKind::Marker:
                event.Text = MarkerText(event);
                recorder.Add(event);
                break;

            default:
                recorder.Add(event);
                break;
            }
        }

        return recorder.Take();
    }

    bool IsOn(PerformanceTimedMessage const& message) noexcept
    {
        return (message.Words[0] >> 28) == 0x4 && ((message.Words[0] >> 20) & 0x0F) == 0x9;
    }

    bool IsOff(PerformanceTimedMessage const& message) noexcept
    {
        return (message.Words[0] >> 28) == 0x4 && ((message.Words[0] >> 20) & 0x0F) == 0x8;
    }

    uint8_t Number(PerformanceTimedMessage const& message) noexcept
    {
        return static_cast<uint8_t>((message.Words[0] >> 8) & 0x7F);
    }

    void VerifyEveryNoteEnded(PerformanceTimeline const& timeline)
    {
        std::map<uint32_t, int32_t> open{};

        for (auto const& message : timeline.Messages)
        {
            auto const key = (message.Track << 16) | Number(message);

            if (IsOn(message))
            {
                ++open[key];
            }
            else if (IsOff(message))
            {
                VERIFY_IS_TRUE(open[key] > 0);
                --open[key];
            }
        }

        for (auto const& [key, count] : open)
        {
            VERIFY_ARE_EQUAL(0, count);
        }
    }

    PerformanceMessage Message(uint64_t timestamp, uint32_t track, uint32_t word0, uint32_t word1 = 0, uint8_t count = 2)
    {
        return PerformanceMessage{ timestamp, track, count, { word0, word1, 0, 0 } };
    }

    PerformanceEvent MessageEvent(std::wstring const& track, uint64_t timestamp, uint32_t word0, uint32_t word1 = 0, uint8_t count = 2)
    {
        PerformanceEvent event{};
        event.Kind = PerformanceEventKind::Message;
        event.TrackId = track;
        event.Timestamp = timestamp;
        event.Words = { word0, word1, 0, 0 };
        event.WordCount = count;
        return event;
    }

    PerformanceEvent TempoEvent(uint64_t timestamp, double bpm)
    {
        PerformanceEvent event{};
        event.Kind = PerformanceEventKind::Tempo;
        event.Timestamp = timestamp;
        event.BeatsPerMinute = bpm;
        return event;
    }

    PerformanceRecording Header(uint64_t start)
    {
        PerformanceRecording header{};
        header.SequenceName = L"Test";
        header.TicksPerSecond = 1000000;
        header.StartTimestamp = start;
        return header;
    }
}

void PerformanceRecorderTests::TheLoopIsUnrolledAtTheBeat()
{
    Fixture f{};

    // The device wants its messages 10 ms early. The recording keeps them at the beat anyway.
    f.Engine.SetDestinationLookup([](EndpointRef const&, uint8_t)
    {
        DestinationInfo info{};
        info.OffsetMicroseconds = 10000;
        return info;
    });

    EngineSettings settings{};
    settings.LoopEnabled = true;
    settings.LoopStart = 0;
    settings.LoopEnd = Bar;
    f.Engine.SetSettings(settings);

    f.Engine.SetSequence(std::make_shared<Sequence const>(OneTrack({
        testdata::MakeNote(0, Beat / 2, 60),
        testdata::MakeNote(Beat, Beat / 2, 62),
        testdata::MakeNote(Beat * 2, Beat / 2, 64),
        testdata::MakeNote(Beat * 3, Beat / 2, 65) })));

    f.Engine.SetPerformanceTap(f.Tap);
    f.Engine.Play(0);

    // Three times round the one-bar loop, at two seconds a bar.
    f.SweepUntil(PlayPressedAt + 6000000);
    f.Engine.Stop();

    auto const timeline = BuildPerformanceTimeline(Drain(*f.Tap));

    std::vector<std::pair<int64_t, uint8_t>> started{};

    for (auto const& message : timeline.Messages)
    {
        if (IsOn(message))
        {
            started.emplace_back(message.Tick, Number(message));
        }
    }

    VERIFY_ARE_EQUAL(size_t{ 12 }, started.size());

    uint8_t const numbers[]{ 60, 62, 64, 65 };

    for (size_t i = 0; i < started.size(); ++i)
    {
        VERIFY_ARE_EQUAL(static_cast<int64_t>(i) * Beat, started[i].first);
        VERIFY_ARE_EQUAL(numbers[i % 4], started[i].second);
    }

    VerifyEveryNoteEnded(timeline);
}

void PerformanceRecorderTests::AJumpEndsWhatWasHeldAndCarriesOn()
{
    Fixture f{};

    f.Engine.SetSequence(std::make_shared<Sequence const>(OneTrack({
        testdata::MakeNote(0, Bar * 2, 60),
        testdata::MakeNote(Bar * 4, Beat, 67) }, Bar * 8)));

    f.Engine.SetPerformanceTap(f.Tap);
    f.Engine.Play(0);
    f.SweepUntil(At(Beat));

    // The playhead moved while playing: the long note is silenced, and the music goes on from bar 5.
    f.Engine.Play(Bar * 4);
    f.SweepUntil(At(Beat) + 1000000);
    f.Engine.Stop();

    auto const timeline = BuildPerformanceTimeline(Drain(*f.Tap));

    // The jump's start is 20 ms after it was asked for, one beat and 20 ms after the start.
    auto const jumpTick = static_cast<int64_t>(std::llround((At(Beat) + 20000 - MusicStartsAt) * 960.0 / 500000.0));

    std::optional<size_t> ended{};
    std::optional<size_t> next{};

    for (size_t i = 0; i < timeline.Messages.size(); ++i)
    {
        auto const& message = timeline.Messages[i];

        if (IsOff(message) && Number(message) == 60)
        {
            VERIFY_ARE_EQUAL(jumpTick, message.Tick);
            ended = i;
        }
        else if (IsOn(message) && Number(message) == 67)
        {
            VERIFY_ARE_EQUAL(jumpTick, message.Tick);
            next = i;
        }
    }

    VERIFY_IS_TRUE(ended.has_value() && next.has_value() && *ended < *next);

    auto const jump = std::find_if(timeline.Markers.begin(), timeline.Markers.end(), [](PerformanceTimedText const& marker) { return marker.Text == L"Jump"; });
    VERIFY_IS_TRUE(jump != timeline.Markers.end());
    VERIFY_ARE_EQUAL(jumpTick, jump->Tick);

    VerifyEveryNoteEnded(timeline);
}

void PerformanceRecorderTests::NotesHeldAtStopEndAtStop()
{
    PerformanceRecorder recorder{};
    recorder.Begin(Header(1000));
    recorder.AddTrack(PerformanceTrack{ L"t-1", L"Lead", L"Synth" });

    recorder.Add(TempoEvent(1000, 120.0));
    recorder.Add(MessageEvent(L"t-1", 1000, 0x40903C00u, 0xC0000000u));
    recorder.Add(MessageEvent(L"t-1", 1000, 0x40903E00u, 0xC0000000u));
    recorder.Add(MessageEvent(L"t-1", 251000, 0x40803E00u));

    // An end whose start came before the recording, and a note after Stop, aren't kept.
    recorder.Add(MessageEvent(L"t-1", 300000, 0x40804000u));
    recorder.Add(MessageEvent(L"t-1", 2000000, 0x40904300u, 0xC0000000u));

    recorder.End(1001000);

    auto const timeline = BuildPerformanceTimeline(recorder.Take());

    VERIFY_ARE_EQUAL(size_t{ 4 }, timeline.Messages.size());
    VERIFY_ARE_EQUAL(int64_t{ 480 }, timeline.Messages[2].Tick);

    // The held note ends at Stop, one second in: two beats.
    VERIFY_ARE_EQUAL(int64_t{ 1920 }, timeline.EndTick);
    VERIFY_ARE_EQUAL(int64_t{ 1920 }, timeline.Messages[3].Tick);
    VERIFY_ARE_EQUAL(0x40803C00u, timeline.Messages[3].Words[0]);
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, timeline.Messages[3].WordCount);
}

void PerformanceRecorderTests::TempoChangesKeepTheTimes()
{
    PerformanceRecorder recorder{};
    recorder.Begin(Header(1000));

    // 120 BPM for a second, then 60.
    recorder.Add(TempoEvent(1000, 120.0));
    recorder.Add(TempoEvent(1001000, 60.0));
    recorder.Add(MessageEvent(L"t-1", 501000, 0x40903C00u, 0xC0000000u));
    recorder.Add(MessageEvent(L"t-1", 1501000, 0x40803C00u));
    recorder.End(2001000);

    auto const recording = recorder.Take();
    auto const timeline = BuildPerformanceTimeline(recording);

    VERIFY_ARE_EQUAL(size_t{ 2 }, timeline.Tempo.size());
    VERIFY_ARE_EQUAL(int64_t{ 0 }, timeline.Tempo[0].first);
    VERIFY_ARE_EQUAL(uint32_t{ 500000 }, timeline.Tempo[0].second);
    VERIFY_ARE_EQUAL(int64_t{ 1920 }, timeline.Tempo[1].first);
    VERIFY_ARE_EQUAL(uint32_t{ 1000000 }, timeline.Tempo[1].second);

    VERIFY_ARE_EQUAL(int64_t{ 960 }, timeline.Messages[0].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 2400 }, timeline.Messages[1].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 2880 }, timeline.EndTick);

    // The file holds the same map.
    auto const file = WritePerformanceStandardMidiFile(recording);
    VERIFY_IS_TRUE(file.Succeeded);

    midifile::MidiSequence read{};
    VERIFY_IS_TRUE(midifile::ParseStandardMidiFile(file.Bytes, read).Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 2 }, read.TempoMap.size());
    VERIFY_ARE_EQUAL(uint32_t{ 1920 }, read.TempoMap[1].Tick);
    VERIFY_ARE_EQUAL(uint32_t{ 1000000 }, read.TempoMap[1].MicrosecondsPerQuarterNote);
}

void PerformanceRecorderTests::MarkersForTagsScenesAndTranspose()
{
    Fixture f{};

    auto sequence = OneTrack({
        testdata::MakeNote(0, Beat / 2, 60),
        testdata::MakeNote(Bar, Beat / 2, 62) }, Bar * 2);
    sequence.Tracks.front().Transpose = true;
    sequence.Tags = { Tag{ Bar, L"Verse" } };

    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    f.Engine.SetPerformanceTap(f.Tap);
    f.Engine.Play(0);

    f.SweepUntil(At(Beat));
    f.Engine.SetTransposeAmount(0, 5, true);

    f.SweepUntil(At(Beat * 2));
    f.Engine.LaunchScene({}, 0, 0, L"Chorus");

    f.SweepUntil(At(Bar * 2 - Beat));
    f.Engine.Stop();

    auto const recording = Drain(*f.Tap);
    auto const timeline = BuildPerformanceTimeline(recording);

    auto const find = [&timeline](std::wstring const& text)
    {
        return std::find_if(timeline.Markers.begin(), timeline.Markers.end(), [&text](PerformanceTimedText const& marker) { return marker.Text == text; });
    };

    auto const verse = find(L"Verse");
    auto const transpose = find(L"Transpose +5");
    auto const scene = find(L"Scene: Chorus");

    VERIFY_IS_TRUE(verse != timeline.Markers.end() && transpose != timeline.Markers.end() && scene != timeline.Markers.end());
    VERIFY_ARE_EQUAL(Bar, verse->Tick);
    VERIFY_IS_TRUE(std::abs(transpose->Tick - Beat) <= 2);

    // A scene takes over past what was already handed over: up to the look-ahead later.
    VERIFY_IS_TRUE(scene->Tick >= Beat * 2 && scene->Tick <= Beat * 2 + 100);

    // The second note was played moved, and that's what's kept.
    std::vector<uint8_t> started{};

    for (auto const& message : timeline.Messages)
    {
        if (IsOn(message))
        {
            started.push_back(Number(message));
        }
    }

    VERIFY_ARE_EQUAL(size_t{ 2 }, started.size());
    VERIFY_ARE_EQUAL(uint8_t{ 60 }, started[0]);
    VERIFY_ARE_EQUAL(uint8_t{ 67 }, started[1]);

    // In the file, the markers are on the first track.
    auto const file = WritePerformanceStandardMidiFile(recording);
    midifile::MidiSequence read{};
    VERIFY_IS_TRUE(midifile::ParseStandardMidiFile(file.Bytes, read).Succeeded());

    size_t markers{ 0 };

    for (auto const& text : read.TextEvents)
    {
        if (text.Kind == midifile::TextKind::Marker)
        {
            VERIFY_ARE_EQUAL(uint16_t{ 0 }, text.TrackIndex);
            ++markers;
        }
    }

    VERIFY_ARE_EQUAL(size_t{ 3 }, markers);
}

void PerformanceRecorderTests::EachTrackGetsAFileTrackInMidi1()
{
    PerformanceRecorder recorder{};
    recorder.Begin(Header(1000));
    recorder.AddTrack(PerformanceTrack{ L"t-lead", L"Lead", L"Synth A" });
    recorder.AddTrack(PerformanceTrack{ L"t-quiet", L"Quiet", L"Synth C" });
    recorder.AddTrack(PerformanceTrack{ L"t-bass", L"Bass", L"Synth B" });

    recorder.Add(TempoEvent(1000, 120.0));
    recorder.Add(MessageEvent(L"t-lead", 1000, 0x40903C00u, 0xC0000000u));
    recorder.Add(MessageEvent(L"t-lead", 101000, 0x40603C00u, 0x80000000u));
    recorder.Add(MessageEvent(L"t-lead", 251000, 0x40803C00u));
    recorder.Add(MessageEvent(L"t-bass", 1000, 0x20B10764u, 0, 1));
    recorder.End(501000);

    auto const file = WritePerformanceStandardMidiFile(recorder.Take());
    VERIFY_IS_TRUE(file.Succeeded);

    // MIDI 1.0 has no per-note pitch bend.
    VERIFY_IS_TRUE(file.SkippedMessages >= 1);

    midifile::MidiSequence read{};
    VERIFY_IS_TRUE(midifile::ParseStandardMidiFile(file.Bytes, read).Succeeded());

    // The first track, then one for each track that played: Quiet played nothing.
    VERIFY_ARE_EQUAL(size_t{ 3 }, read.Tracks.size());
    VERIFY_ARE_EQUAL(std::string{ "Lead" }, read.Tracks[1].Name);
    VERIFY_ARE_EQUAL(std::string{ "Synth A" }, read.Tracks[1].DeviceName);
    VERIFY_ARE_EQUAL(std::string{ "Bass" }, read.Tracks[2].Name);
    VERIFY_ARE_EQUAL(std::string{ "Synth B" }, read.Tracks[2].DeviceName);

    bool noteOn{ false };
    bool controller{ false };

    for (auto const& event : read.Events)
    {
        if (event.Kind == midifile::EventKind::NoteOn && event.TrackIndex == 1)
        {
            // A MIDI 2.0 velocity of 0xC000 is 96 in MIDI 1.0.
            VERIFY_ARE_EQUAL(uint8_t{ 0x90 }, read.EventBytes[event.ByteOffset]);
            VERIFY_ARE_EQUAL(uint8_t{ 60 }, read.EventBytes[event.ByteOffset + 1]);
            VERIFY_ARE_EQUAL(uint8_t{ 96 }, read.EventBytes[event.ByteOffset + 2]);
            noteOn = true;
        }
        else if (event.Kind == midifile::EventKind::ControlChange && event.TrackIndex == 2)
        {
            VERIFY_ARE_EQUAL(uint8_t{ 1 }, event.Channel);
            controller = true;
        }
    }

    VERIFY_IS_TRUE(noteOn && controller);
}

void PerformanceRecorderTests::TheClipFileKeepsMidi2()
{
    PerformanceRecorder recorder{};
    auto header = Header(1000);
    header.Format = PerformanceFileFormat::ClipFile;
    recorder.Begin(header);

    recorder.Add(TempoEvent(1000, 120.0));
    recorder.Add(MessageEvent(L"t-lead", 1000, 0x42903C00u, 0x12340000u));
    recorder.Add(MessageEvent(L"t-lead", 501000, 0x42803C00u));
    recorder.End(1001000);

    auto const file = WritePerformanceFile(recorder.Take());
    VERIFY_IS_TRUE(file.Succeeded);

    ClipFile read{};
    VERIFY_IS_TRUE(ReadClipFile(file.Bytes, read).Succeeded());

    bool on{ false };
    bool off{ false };

    for (auto const& event : read.Events)
    {
        if (event.Words[0] == 0x42903C00u && (event.Words[1] >> 16) == 0x1234)
        {
            VERIFY_ARE_EQUAL(int64_t{ 0 }, event.Tick);
            on = true;
        }
        else if (event.Words[0] == 0x42803C00u)
        {
            VERIFY_ARE_EQUAL(int64_t{ 960 }, event.Tick);
            off = true;
        }
    }

    VERIFY_IS_TRUE(on && off);
}

void PerformanceRecorderTests::TheWorkingFileComesBack()
{
    PerformanceRecorder recorder{};

    auto header = Header(5000);
    header.SequenceName = L"Midnight drive";
    header.Format = PerformanceFileFormat::ClipFile;
    header.StartedAt = PerformanceTime{ 2026, 12, 7, 21, 14, 5 };
    recorder.Begin(header);
    recorder.AddTrack(PerformanceTrack{ L"t-1", L"Lead", L"Synth" });
    recorder.Add(MessageEvent(L"t-1", 5000, 0x40903C00u, 0xC0000000u));

    // Written about every second: what's new each time.
    auto bytes = recorder.TakeWorkingBytes();

    PerformanceEvent marker{};
    marker.Kind = PerformanceEventKind::Marker;
    marker.Marker = PerformanceMarkerKind::Scene;
    marker.Timestamp = 6000;
    marker.Text = L"Scene: Chorus";

    PerformanceEvent meter{};
    meter.Kind = PerformanceEventKind::Meter;
    meter.Timestamp = 6000;
    meter.Meter = MeterChange{ 0, 3, 4 };

    PerformanceEvent key{};
    key.Kind = PerformanceEventKind::Key;
    key.Timestamp = 6000;
    key.Key = KeyChange{ 0, 2, ScaleKind::NaturalMinor };

    recorder.Add(TempoEvent(5500, 96.5));
    recorder.Add(marker);
    recorder.Add(meter);
    recorder.Add(key);

    // A track nobody named gets its id.
    recorder.Add(MessageEvent(L"t-2", 7000, 0x20B00764u, 0, 1));
    recorder.End(9000);

    auto const more = recorder.TakeWorkingBytes();
    bytes.insert(bytes.end(), more.begin(), more.end());
    VERIFY_IS_TRUE(recorder.TakeWorkingBytes().empty());

    auto const read = ReadPerformanceWorkingFile(bytes);
    VERIFY_IS_TRUE(read.has_value());

    VERIFY_ARE_EQUAL(std::wstring{ L"Midnight drive" }, read->SequenceName);
    VERIFY_IS_TRUE(read->Format == PerformanceFileFormat::ClipFile);
    VERIFY_ARE_EQUAL(uint64_t{ 1000000 }, read->TicksPerSecond);
    VERIFY_ARE_EQUAL(uint64_t{ 5000 }, read->StartTimestamp);
    VERIFY_ARE_EQUAL(uint16_t{ 2026 }, read->StartedAt.Year);
    VERIFY_ARE_EQUAL(uint16_t{ 5 }, read->StartedAt.Second);

    VERIFY_ARE_EQUAL(size_t{ 2 }, read->Tracks.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"Lead" }, read->Tracks[0].Name);
    VERIFY_ARE_EQUAL(std::wstring{ L"Synth" }, read->Tracks[0].DeviceName);
    VERIFY_ARE_EQUAL(std::wstring{ L"t-2" }, read->Tracks[1].Name);

    VERIFY_ARE_EQUAL(size_t{ 2 }, read->Messages.size());
    VERIFY_ARE_EQUAL(0xC0000000u, read->Messages[0].Words[1]);
    VERIFY_ARE_EQUAL(uint32_t{ 1 }, read->Messages[1].Track);
    VERIFY_ARE_EQUAL(uint8_t{ 1 }, read->Messages[1].WordCount);

    VERIFY_ARE_EQUAL(size_t{ 4 }, read->Events.size());
    VERIFY_ARE_EQUAL(96.5, read->Events[0].BeatsPerMinute);
    VERIFY_ARE_EQUAL(std::wstring{ L"Scene: Chorus" }, read->Events[1].Text);
    VERIFY_IS_TRUE(read->Events[1].Marker == PerformanceMarkerKind::Scene);
    VERIFY_ARE_EQUAL(uint8_t{ 3 }, read->Events[2].Meter.Numerator);
    VERIFY_IS_TRUE(read->Events[3].Key.Scale == ScaleKind::NaturalMinor);
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, read->Events[3].Key.Root);

    VERIFY_IS_TRUE(read->StopTimestamp.has_value() && *read->StopTimestamp == 9000);
}

void PerformanceRecorderTests::ATruncatedWorkingFileKeepsWhatWasRead()
{
    PerformanceRecorder recorder{};
    recorder.Begin(Header(5000));

    for (uint64_t i = 0; i < 10; ++i)
    {
        recorder.Add(MessageEvent(L"t-1", 5000 + i * 1000, 0x40903C00u + static_cast<uint32_t>(i << 8), 0xC0000000u));
    }

    recorder.End(20000);
    auto const bytes = recorder.TakeWorkingBytes();
    VERIFY_IS_TRUE(bytes.size() > 100);

    // The app stopped part way through writing the end.
    auto cut = ReadPerformanceWorkingFile(std::span<uint8_t const>{ bytes.data(), bytes.size() - 3 });
    VERIFY_IS_TRUE(cut.has_value());
    VERIFY_ARE_EQUAL(size_t{ 10 }, cut->Messages.size());
    VERIFY_IS_FALSE(cut->StopTimestamp.has_value());

    // ... and part way through a message: the ones before it are kept.
    auto const end = bytes.size() - 13 - 10;
    cut = ReadPerformanceWorkingFile(std::span<uint8_t const>{ bytes.data(), end });
    VERIFY_IS_TRUE(cut.has_value());
    VERIFY_ARE_EQUAL(size_t{ 9 }, cut->Messages.size());

    // A file that claims a record longer than it is keeps what came before.
    auto lying = std::vector<uint8_t>(bytes.begin(), bytes.begin() + static_cast<ptrdiff_t>(end));
    lying.insert(lying.end(), { 3, 0xFF, 0xFF, 0xFF, 0x7F, 1, 2, 3 });
    cut = ReadPerformanceWorkingFile(lying);
    VERIFY_IS_TRUE(cut.has_value());
    VERIFY_ARE_EQUAL(size_t{ 9 }, cut->Messages.size());

    // Cut inside its start, or not a working file at all: nothing.
    VERIFY_IS_FALSE(ReadPerformanceWorkingFile(std::span<uint8_t const>{ bytes.data(), 12 }).has_value());

    std::vector<uint8_t> const notOne{ 'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 1, 0, 2 };
    VERIFY_IS_FALSE(ReadPerformanceWorkingFile(notOne).has_value());

    // What was kept still makes a file, with the held notes ended at the last thing recorded.
    auto const timeline = BuildPerformanceTimeline(*cut);
    VerifyEveryNoteEnded(timeline);
}

void PerformanceRecorderTests::TheFileNameIsSafe()
{
    PerformanceTime const time{ 2026, 12, 7, 21, 14, 5 };

    VERIFY_ARE_EQUAL(std::wstring{ L"Midnight drive 2026-12-07 21.14.05.mid" },
        PerformanceFileName(L"Midnight drive", L"Untitled", time, PerformanceFileFormat::StandardMidiFile));

    VERIFY_ARE_EQUAL(std::wstring{ L"A_B_C 2026-12-07 21.14.05.mid" },
        PerformanceFileName(L" A:B/C. ", L"Untitled", time, PerformanceFileFormat::StandardMidiFile));

    VERIFY_ARE_EQUAL(std::wstring{ L"Untitled 2026-12-07 21.14.05.midi2" },
        PerformanceFileName(L"  ", L"Untitled", time, PerformanceFileFormat::ClipFile));
}
