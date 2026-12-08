// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "IntensityTests.h"
#include "SequenceTestData.h"

#include "Intensity.h"
#include "LiveControls.h"
#include "PerformanceRecorder.h"
#include "PlaybackEngine.h"
#include "RemoteControl.h"
#include "SequenceGenerator.h"
#include "SequenceSerializer.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    constexpr uint64_t PlayPressedAt = 1000000;
    constexpr uint64_t MusicStartsAt = PlayPressedAt + 20000;

    uint64_t At(int64_t tick)
    {
        return MusicStartsAt + static_cast<uint64_t>(std::llround(static_cast<double>(tick) * 500000.0 / TicksPerQuarterNote));
    }

    uint32_t Midi1(uint8_t group, uint8_t status, uint8_t channel, uint8_t data1, uint8_t data2)
    {
        return 0x20000000u | (static_cast<uint32_t>(group) << 24) | (static_cast<uint32_t>(status) << 20) |
            (static_cast<uint32_t>(channel) << 16) | (static_cast<uint32_t>(data1) << 8) | data2;
    }

    uint32_t Midi2Word0(uint8_t status, uint8_t channel, uint8_t index)
    {
        return 0x40000000u | (static_cast<uint32_t>(status) << 20) | (static_cast<uint32_t>(channel) << 16) | (static_cast<uint32_t>(index) << 8);
    }

    struct Sent
    {
        uint64_t Timestamp{ 0 };
        std::array<uint32_t, 4> Words{};
    };

    class Recorder final : public IEngineOutput
    {
    public:
        void Send(EndpointRef const&, uint64_t timestamp, uint32_t const* words, uint8_t wordCount) noexcept override
        {
            try
            {
                Sent message{ timestamp, {} };
                std::copy_n(words, std::min<uint8_t>(wordCount, 4), message.Words.begin());

                std::scoped_lock guard{ m_lock };
                m_sent.push_back(message);
            }
            catch (...)
            {
            }
        }

        std::vector<Sent> All()
        {
            std::scoped_lock guard{ m_lock };
            return m_sent;
        }

    private:
        std::mutex m_lock{};
        std::vector<Sent> m_sent{};
    };

    struct Fixture
    {
        uint64_t Now{ PlayPressedAt };
        Recorder Output{};
        PlaybackEngine Engine{ Output, EngineClock{ [this]() { return Now; }, 1000000 } };
    };

    void RunUntil(Fixture& f, uint64_t end)
    {
        for (; f.Now < end; f.Now += 5000)
        {
            f.Engine.Sweep();
        }
    }

    bool IsNote(std::array<uint32_t, 4> const& words, uint32_t status) noexcept
    {
        return (words[0] >> 28) == 0x4 && ((words[0] >> 20) & 0x0F) == status;
    }

    uint8_t ChannelOf(std::array<uint32_t, 4> const& words) noexcept
    {
        return static_cast<uint8_t>((words[0] >> 16) & 0x0F);
    }

    uint16_t VelocityOf(std::array<uint32_t, 4> const& words) noexcept
    {
        return static_cast<uint16_t>(words[1] >> 16);
    }

    // A note on every beat for two bars, at velocity 40000, played by two tracks: Lead follows
    // Intensity, on channel 1, and Drums doesn't, on channel 2.
    Sequence TwoTracks()
    {
        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };

        Clip clip{};
        clip.Id = L"c-1";
        clip.Name = L"Beats";
        clip.Length = Bar * 2;
        clip.Loop = false;

        for (int64_t beat = 0; beat < 8; ++beat)
        {
            Note note{};
            note.Tick = beat * TicksPerQuarterNote;
            note.Length = TicksPerQuarterNote / 2;
            note.Number = static_cast<uint8_t>(60 + beat);
            note.Velocity = 40000;
            clip.Notes.push_back(note);
        }

        sequence.Clips = { clip };

        Track lead{};
        lead.Id = L"t-1";
        lead.Name = L"Lead";
        lead.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
        lead.Destination.Channel = 0;
        lead.Timeline = { Placement{ L"c-1", 0, Bar * 2 } };

        auto drums = lead;
        drums.Id = L"t-2";
        drums.Name = L"Drums";
        drums.Destination.Channel = 1;
        drums.FollowsIntensity = false;

        sequence.Tracks = { lead, drums };
        NormalizeSequence(sequence);
        return sequence;
    }
}

void IntensityTests::VelocityIsScaledButNeverZero()
{
    // MIDI 1.0: 7 bits, rounded.
    uint32_t midi1[1]{ Midi1(0, 0x9, 0, 60, 64) };
    VERIFY_IS_TRUE(ScaleNoteVelocity(midi1, 1, 50));
    VERIFY_ARE_EQUAL(Midi1(0, 0x9, 0, 60, 32), midi1[0]);

    // The quietest note stays a note on, and the loudest stops at the top.
    uint32_t quiet[1]{ Midi1(0, 0x9, 0, 60, 1) };
    ScaleNoteVelocity(quiet, 1, 0);
    VERIFY_ARE_EQUAL(Midi1(0, 0x9, 0, 60, 1), quiet[0]);

    uint32_t loud[1]{ Midi1(0, 0x9, 0, 60, 100) };
    VERIFY_IS_TRUE(ScaleNoteVelocity(loud, 1, 150));
    VERIFY_ARE_EQUAL(Midi1(0, 0x9, 0, 60, 127), loud[0]);

    // A MIDI 1.0 note on at velocity 0 is a note off, and a note off is left alone.
    uint32_t off[1]{ Midi1(0, 0x9, 0, 60, 0) };
    VERIFY_IS_FALSE(ScaleNoteVelocity(off, 1, 150));
    VERIFY_ARE_EQUAL(Midi1(0, 0x9, 0, 60, 0), off[0]);

    uint32_t noteOff[1]{ Midi1(0, 0x8, 0, 60, 64) };
    VERIFY_IS_FALSE(ScaleNoteVelocity(noteOff, 1, 50));
    VERIFY_ARE_EQUAL(Midi1(0, 0x8, 0, 60, 64), noteOff[0]);

    // MIDI 2.0: 16 bits, with the attribute kept.
    uint32_t midi2[2]{ Midi2Word0(0x9, 3, 64), (0x8000u << 16) | 0x1234u };
    VERIFY_IS_TRUE(ScaleNoteVelocity(midi2, 2, 50));
    VERIFY_ARE_EQUAL((0x4000u << 16) | 0x1234u, midi2[1]);
    VERIFY_ARE_EQUAL(Midi2Word0(0x9, 3, 64), midi2[0]);

    uint32_t top[2]{ Midi2Word0(0x9, 0, 64), 0xF000u << 16 };
    ScaleNoteVelocity(top, 2, 150);
    VERIFY_ARE_EQUAL(0xFFFFu, top[1] >> 16);

    uint32_t softest[2]{ Midi2Word0(0x9, 0, 64), 0x0100u << 16 };
    ScaleNoteVelocity(softest, 2, 0);
    VERIFY_ARE_EQUAL(1u, softest[1] >> 16);

    // 100% and anything that isn't a note on change nothing.
    uint32_t same[2]{ Midi2Word0(0x9, 0, 64), 0x8000u << 16 };
    VERIFY_IS_FALSE(ScaleNoteVelocity(same, 2, 100));
    uint32_t controller[2]{ Midi2Word0(0xB, 0, 7), 0x80000000u };
    VERIFY_IS_FALSE(ScaleNoteVelocity(controller, 2, 50));
    VERIFY_ARE_EQUAL(0x80000000u, controller[1]);
}

void IntensityTests::VariationScalesChosenGenerators()
{
    auto melody = MakeChanceMelodyGenerator();
    melody.Busy = 60;
    VERIFY_IS_TRUE(GeneratorVaries(melody));
    VERIFY_IS_TRUE(VaryGenerator(melody, 50));
    VERIFY_ARE_EQUAL(uint8_t{ 30 }, melody.Busy);
    VERIFY_IS_TRUE(VaryGenerator(melody, 200));
    VERIFY_ARE_EQUAL(uint8_t{ 60 }, melody.Busy);

    // Each in its own range.
    melody.Busy = 80;
    VaryGenerator(melody, 200);
    VERIFY_ARE_EQUAL(uint8_t{ 100 }, melody.Busy);

    auto euclid = MakeEuclideanGenerator();
    VERIFY_IS_FALSE(euclid.Rings.empty());
    euclid.Rings[0].Chance = 80;
    VaryGenerator(euclid, 0);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, euclid.Rings[0].Chance);

    GeneratorSettings life{};
    life.Type = GeneratorType::Life;
    life.Density = 25;
    VaryGenerator(life, 0);
    VERIFY_ARE_EQUAL(uint8_t{ 1 }, life.Density);
    life.Density = 60;
    VaryGenerator(life, 200);
    VERIFY_ARE_EQUAL(uint8_t{ 90 }, life.Density);

    GeneratorSettings arpeggiator{};
    arpeggiator.Type = GeneratorType::Arpeggiator;
    VERIFY_IS_FALSE(GeneratorVaries(arpeggiator));
    VERIFY_IS_FALSE(VaryGenerator(arpeggiator, 50));

    // The sequence's Variation reaches only the generators that follow it.
    Sequence sequence{};
    sequence.Variation = 50;

    auto following = MakeChanceMelodyGenerator();
    following.Busy = 40;
    auto ignoring = following;
    ignoring.FollowsVariation = false;

    Clip first{};
    first.Id = L"c-1";
    first.Kind = ClipKind::Generator;
    first.Generator = following;

    Clip second = first;
    second.Id = L"c-2";
    second.Generator = ignoring;

    sequence.Clips = { first, second };
    ApplyVariation(sequence);
    VERIFY_ARE_EQUAL(uint8_t{ 20 }, sequence.Clips[0].Generator->Busy);
    VERIFY_ARE_EQUAL(uint8_t{ 40 }, sequence.Clips[1].Generator->Busy);

    sequence.Variation = DefaultVariation;
    ApplyVariation(sequence);
    VERIFY_ARE_EQUAL(uint8_t{ 20 }, sequence.Clips[0].Generator->Busy);
}

void IntensityTests::ControllersReachTheWholeRange()
{
    auto const intensity = *SequenceControlRange(SequenceControlIntensity);
    auto const variation = *SequenceControlRange(SequenceControlVariation);
    VERIFY_IS_FALSE(SequenceControlRange(L"busy").has_value());

    auto const seven = [](uint32_t value) { return HeardController{ 0, 15, 24, value, false }; };
    auto const wide = [](uint32_t value) { return HeardController{ 0, 15, 24, value, true }; };

    // A 7-bit controller reaches the bottom and the top of a range with more values than it has.
    VERIFY_ARE_EQUAL(0, ScaleController(seven(0), intensity));
    VERIFY_ARE_EQUAL(150, ScaleController(seven(127), intensity));
    VERIFY_ARE_EQUAL(200, ScaleController(seven(127), variation));
    VERIFY_ARE_EQUAL(150, ScaleController(wide(0xFFFFFFFFu), intensity));
    VERIFY_ARE_EQUAL(100, ScaleController(seven(85), intensity));

    // What goes back to a surface lands on the same value again, so a fader isn't moved.
    for (auto const range : { intensity, variation, LiveControlRange{ 0, 100 }, LiveControlRange{ 1, 90 }, LiveControlRange{ 0, 2 } })
    {
        for (uint32_t value = 0; value < 128; ++value)
        {
            auto const setting = ScaleController(seven(value), range);
            VERIFY_ARE_EQUAL(setting, ScaleController(seven(ControllerPosition(range, setting)), range));
        }

        VERIFY_ARE_EQUAL(uint8_t{ 0 }, ControllerPosition(range, range.Minimum));
        VERIFY_IS_TRUE(ControllerPosition(range, range.Maximum) <= 127);
    }

    VERIFY_ARE_EQUAL(uint8_t{ 127 }, ControllerPosition(intensity, 150));
}

void IntensityTests::EngineScalesOnlyTracksThatFollow()
{
    auto sequence = TwoTracks();
    sequence.Intensity = 50;

    Fixture f{};
    auto const tap = std::make_shared<PerformanceTap>();
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    f.Engine.SetPerformanceTap(tap);
    f.Engine.Play(0);
    RunUntil(f, At(Bar));

    // Turned up part way, while a note is held: later notes are louder, and every note still ends.
    f.Engine.SetIntensity(150);
    RunUntil(f, At(Bar * 2) + 200000);
    f.Engine.Stop();

    auto const sent = f.Output.All();
    size_t lead{ 0 };
    size_t drums{ 0 };
    std::map<uint32_t, int32_t> open{};

    for (auto const& message : sent)
    {
        if (IsNote(message.Words, 0x9))
        {
            ++open[message.Words[0] & 0x0F0F7F00u];

            if (ChannelOf(message.Words) == 1)
            {
                ++drums;
                VERIFY_ARE_EQUAL(uint16_t{ 40000 }, VelocityOf(message.Words));
            }
            else if (message.Timestamp <= At(Bar))
            {
                ++lead;
                VERIFY_ARE_EQUAL(uint16_t{ 20000 }, VelocityOf(message.Words));
            }
            else if (message.Timestamp > At(Bar) + 100000)
            {
                ++lead;
                VERIFY_ARE_EQUAL(uint16_t{ 60000 }, VelocityOf(message.Words));
            }
        }
        else if (IsNote(message.Words, 0x8))
        {
            --open[message.Words[0] & 0x0F0F7F00u];
        }
    }

    VERIFY_ARE_EQUAL(size_t{ 8 }, drums);
    VERIFY_ARE_EQUAL(size_t{ 8 }, lead);

    for (auto const& [key, count] : open)
    {
        VERIFY_ARE_EQUAL(0, count);
    }

    // A performance being recorded keeps the velocities as they were heard.
    size_t tapped{ 0 };

    for (auto const& event : tap->Take())
    {
        if (event.Kind == PerformanceEventKind::Message && event.TrackId == L"t-1" && IsNote(event.Words, 0x9))
        {
            auto const velocity = VelocityOf(event.Words);
            VERIFY_IS_TRUE(velocity == 20000 || velocity == 60000);
            ++tapped;
        }
    }

    VERIFY_ARE_EQUAL(size_t{ 8 }, tapped);
}

void IntensityTests::FileKeepsIntensityAndVariation()
{
    auto sequence = TwoTracks();
    sequence.Intensity = 120;
    sequence.Variation = 35;

    auto generator = MakeChanceMelodyGenerator();
    generator.FollowsVariation = false;

    Clip clip{};
    clip.Id = L"c-g";
    clip.Kind = ClipKind::Generator;
    clip.Name = L"Melody";
    clip.Generator = generator;
    sequence.Clips.push_back(clip);

    ControllerMapping mapping{};
    mapping.Target = SequenceControlIntensity;
    mapping.Remote = true;
    mapping.Channel = 15;
    mapping.Controller = 74;
    sequence.Controllers = { mapping };

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(WriteSequenceJson(sequence), read).Succeeded());
    VERIFY_ARE_EQUAL(uint8_t{ 120 }, read.Intensity);
    VERIFY_ARE_EQUAL(uint8_t{ 35 }, read.Variation);
    VERIFY_IS_TRUE(read.Controllers == sequence.Controllers);
    VERIFY_IS_TRUE(read.Tracks[0].FollowsIntensity);
    VERIFY_IS_FALSE(read.Tracks[1].FollowsIntensity);
    VERIFY_IS_FALSE(FindClip(read, L"c-g")->Generator->FollowsVariation);

    // Left out at their defaults, so an older file and a new one with nothing set are the same.
    auto const plain = WriteSequenceJson(TwoTracks());
    VERIFY_IS_TRUE(plain.find(L"\"intensity\"") == std::wstring::npos);
    VERIFY_IS_TRUE(plain.find(L"\"variation\"") == std::wstring::npos);
    VERIFY_IS_TRUE(plain.find(L"\"followsVariation\"") == std::wstring::npos);

    // A file can't push them out of range.
    auto hostile = plain;
    hostile.insert(1, L"\"intensity\": 900, \"variation\": -40, ");
    Sequence clamped{};
    VERIFY_IS_TRUE(ReadSequenceJson(hostile, clamped).Succeeded());
    VERIFY_ARE_EQUAL(uint8_t{ 150 }, clamped.Intensity);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, clamped.Variation);
}

void IntensityTests::RemoteSetsIntensityAndVariation()
{
    // Controller 24 and 25 on the sequence's channel, from a MIDI 1.0 and a MIDI 2.0 surface.
    uint32_t const intensity[1]{ Midi1(0, 0xB, RemoteSequenceChannel, RemoteControllerIntensity, 127) };
    auto const command = ParseRemoteMessage(intensity, 1);
    VERIFY_IS_TRUE(command.has_value());
    VERIFY_IS_TRUE(command->Action == RemoteAction::Intensity);
    VERIFY_ARE_EQUAL(127u, command->Value);
    VERIFY_IS_FALSE(command->Wide);

    uint32_t const variation[2]{ Midi2Word0(0xB, RemoteSequenceChannel, RemoteControllerVariation), 0xFFFFFFFFu };
    auto const wide = ParseRemoteMessage(variation, 2);
    VERIFY_IS_TRUE(wide.has_value());
    VERIFY_IS_TRUE(wide->Action == RemoteAction::Variation);
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, wide->Value);
    VERIFY_IS_TRUE(wide->Wide);

    // Controller 24 on a track's channel is still Freeze.
    uint32_t const freeze[1]{ Midi1(0, 0xB, 2, RemoteControllerFreeze, 127) };
    VERIFY_IS_TRUE(ParseRemoteMessage(freeze, 1)->Action == RemoteAction::Freeze);

    // What goes back is where a fader would be.
    RemoteState state{};
    state.Intensity = ControllerPosition(*SequenceControlRange(SequenceControlIntensity), 100);
    state.Variation = ControllerPosition(*SequenceControlRange(SequenceControlVariation), 100);

    auto const everything = RemoteFeedback(nullptr, state);
    VERIFY_IS_TRUE(std::find(everything.begin(), everything.end(), Midi1(0, 0xB, RemoteSequenceChannel, RemoteControllerIntensity, state.Intensity)) != everything.end());
    VERIFY_IS_TRUE(std::find(everything.begin(), everything.end(), Midi1(0, 0xB, RemoteSequenceChannel, RemoteControllerVariation, state.Variation)) != everything.end());

    auto moved = state;
    moved.Variation = 127;
    auto const change = RemoteFeedback(&state, moved);
    VERIFY_ARE_EQUAL(size_t{ 1 }, change.size());
    VERIFY_ARE_EQUAL(Midi1(0, 0xB, RemoteSequenceChannel, RemoteControllerVariation, 127), change[0]);
}
