// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LiveControlsTests.h"
#include "SequenceTestData.h"

#include "GeneratorControls.h"
#include "LiveControls.h"
#include "PlaybackEngine.h"
#include "RemoteControl.h"
#include "SequenceEdits.h"
#include "SequenceGenerator.h"
#include "SequenceRender.h"
#include "SequenceSerializer.h"
#include "SequenceUndo.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <set>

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

    uint32_t Midi1Controller(uint8_t group, uint8_t channel, uint8_t number, uint8_t value)
    {
        return 0x20000000u | (static_cast<uint32_t>(group) << 24) | (0xBu << 20) | (static_cast<uint32_t>(channel) << 16) | (static_cast<uint32_t>(number) << 8) | value;
    }

    HeardController Seven(uint32_t value)
    {
        return HeardController{ 0, 0, 74, value, false };
    }

    HeardController ThirtyTwo(uint32_t value)
    {
        return HeardController{ 0, 0, 74, value, true };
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

    bool IsNote(Sent const& message, uint32_t const status) noexcept
    {
        return (message.Words[0] >> 28) == 0x4 && ((message.Words[0] >> 20) & 0x0F) == status;
    }

    // Every note started was ended, on the same number, as often as it was started.
    void VerifyEveryNoteEnded(std::vector<Sent> const& sent)
    {
        std::map<uint32_t, int32_t> open{};

        for (auto const& message : sent)
        {
            auto const key = message.Words[0] & 0x0F0F7F00u;

            if (IsNote(message, 0x9))
            {
                ++open[key];
            }
            else if (IsNote(message, 0x8))
            {
                --open[key];
            }
        }

        for (auto const& [key, count] : open)
        {
            VERIFY_IS_TRUE(count <= 0);
        }
    }

    // A chance melody that changes completely each pass, a bar long, played for four bars.
    Sequence ChanceMelody()
    {
        auto generator = MakeChanceMelodyGenerator();
        generator.ChangesEachPass = true;
        generator.Busy = 60;
        generator.Keep = 0;

        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };

        Clip clip{};
        clip.Id = L"c-g";
        clip.Kind = ClipKind::Generator;
        clip.Name = L"Melody";
        clip.Seed = 4321;
        clip.Length = Bar;
        clip.Loop = true;
        clip.Generator = std::move(generator);
        sequence.Clips = { clip };

        Track track{};
        track.Id = L"t-1";
        track.Name = L"Lead";
        track.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
        track.Timeline = { Placement{ L"c-g", 0, Bar * 4 } };
        sequence.Tracks = { track };

        NormalizeSequence(sequence);
        return sequence;
    }

    // Each bar's notes, as places in the bar and note numbers.
    std::vector<std::set<std::pair<int64_t, uint32_t>>> Bars(Sequence const& sequence, int64_t from, RenderOptions const& options)
    {
        std::vector<RenderedMessage> messages{};
        RenderTrack(sequence, sequence.Tracks[0], from, Bar * 4, messages, options);

        std::vector<std::set<std::pair<int64_t, uint32_t>>> bars(4);

        for (auto const& message : messages)
        {
            if (message.Kind == RenderedKind::NoteOn)
            {
                bars[static_cast<size_t>(message.Tick / Bar)].emplace(message.Tick % Bar, (message.Words[0] >> 8) & 0x7F);
            }
        }

        return bars;
    }
}

void LiveControlsTests::ControllersScaleToEachKindOfSetting()
{
    // A MIDI 1.0 controller and a MIDI 2.0 one, from their words.
    uint32_t const midi1[1]{ Midi1Controller(1, 2, 74, 100) };
    auto const heard1 = ControllerIn(midi1, 1);
    VERIFY_IS_TRUE(heard1.has_value());
    VERIFY_ARE_EQUAL(uint8_t{ 1 }, heard1->Group);
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, heard1->Channel);
    VERIFY_ARE_EQUAL(uint8_t{ 74 }, heard1->Number);
    VERIFY_ARE_EQUAL(uint32_t{ 100 }, heard1->Value);
    VERIFY_IS_FALSE(heard1->Wide);

    uint32_t const midi2[2]{ 0x40B34A00u, 0x80000000u };
    auto const heard2 = ControllerIn(midi2, 2);
    VERIFY_IS_TRUE(heard2.has_value() && heard2->Wide && heard2->Channel == 3 && heard2->Value == 0x80000000u);

    // A note, or a MIDI 2.0 controller cut short, isn't a controller.
    uint32_t const note[1]{ 0x20903C64u };
    VERIFY_IS_FALSE(ControllerIn(note, 1).has_value());
    VERIFY_IS_FALSE(ControllerIn(midi2, 1).has_value());

    auto evolve = MakeSectionTwentyEightGenerator(GeneratorType::Evolve);
    auto life = MakeSectionTwentyEightGenerator(GeneratorType::Life);

    auto const scale = [](GeneratorSettings const& generator, wchar_t const* target, uint32_t value)
    {
        return ScaleController(Seven(value), *GeneratorControlRange(generator, target));
    };

    // A percent: bottom 0, middle 50, top 100.
    VERIFY_ARE_EQUAL(0, scale(evolve, GeneratorControlBusy, 0));
    VERIFY_ARE_EQUAL(50, scale(evolve, GeneratorControlBusy, 64));
    VERIFY_ARE_EQUAL(100, scale(evolve, GeneratorControlBusy, 127));

    // Life's density is 1 to 90.
    VERIFY_ARE_EQUAL(1, scale(life, GeneratorControlDensity, 0));
    VERIFY_ARE_EQUAL(90, scale(life, GeneratorControlDensity, 127));

    // A choice of three: the travel in three equal parts.
    VERIFY_ARE_EQUAL(0, scale(life, GeneratorControlLifeRule, 42));
    VERIFY_ARE_EQUAL(1, scale(life, GeneratorControlLifeRule, 43));
    VERIFY_ARE_EQUAL(1, scale(life, GeneratorControlLifeRule, 85));
    VERIFY_ARE_EQUAL(2, scale(life, GeneratorControlLifeRule, 86));

    // A count from 1 to 4, and a key from C to B.
    VERIFY_ARE_EQUAL(1, scale(evolve, GeneratorControlMutations, 0));
    VERIFY_ARE_EQUAL(4, scale(evolve, GeneratorControlMutations, 127));
    VERIFY_ARE_EQUAL(0, scale(evolve, GeneratorControlKey, 0));
    VERIFY_ARE_EQUAL(11, scale(evolve, GeneratorControlKey, 127));

    // The rate: the top of the travel plays fastest.
    auto arpeggiator = MakeEuclideanGenerator();
    arpeggiator.Type = GeneratorType::Arpeggiator;
    auto const steps = GeneratorStepChoices(true);
    VERIFY_IS_TRUE(SetGeneratorControl(arpeggiator, GeneratorControlRate, scale(arpeggiator, GeneratorControlRate, 127)));
    VERIFY_ARE_EQUAL(steps.front(), arpeggiator.StepTicks);
    VERIFY_IS_TRUE(SetGeneratorControl(arpeggiator, GeneratorControlRate, scale(arpeggiator, GeneratorControlRate, 0)));
    VERIFY_ARE_EQUAL(steps.back(), arpeggiator.StepTicks);

    // A type without the setting has no range.
    VERIFY_IS_FALSE(GeneratorControlRange(arpeggiator, GeneratorControlBusy).has_value());
    VERIFY_IS_FALSE(GeneratorControlRange(evolve, GeneratorControlStrumShape).has_value());
    VERIFY_IS_FALSE(GeneratorControlRange(evolve, L"nothing").has_value());
}

void LiveControlsTests::SevenAndThirtyTwoBitControllersAgree()
{
    LiveControlRange const percent{ 0, 100 };
    LiveControlRange const three{ 0, 2 };

    // The ends.
    VERIFY_ARE_EQUAL(0, ScaleController(ThirtyTwo(0), percent));
    VERIFY_ARE_EQUAL(100, ScaleController(ThirtyTwo(0xFFFFFFFFu), percent));
    VERIFY_ARE_EQUAL(2, ScaleController(ThirtyTwo(0xFFFFFFFFu), three));

    // A MIDI 1.0 value made into a MIDI 2.0 one (shifted up, as the service and the spec's simple
    // scaling do) lands on the same setting, for every value.
    for (uint32_t value = 0; value < 128; ++value)
    {
        auto const wide = value == 127 ? 0xFFFFFFFFu : value << 25;
        VERIFY_ARE_EQUAL(ScaleController(Seven(value), percent), ScaleController(ThirtyTwo(wide), percent));
        VERIFY_ARE_EQUAL(ScaleController(Seven(value), three), ScaleController(ThirtyTwo(wide), three));
    }

    // A 32-bit controller reaches values between a 7-bit one's.
    std::set<int32_t> reached{};

    for (uint64_t value = 0; value <= 0xFFFFFFFFull; value += 0x01000000ull)
    {
        reached.insert(ScaleController(ThirtyTwo(static_cast<uint32_t>(value)), LiveControlRange{ 0, 1000 }));
    }

    VERIFY_IS_TRUE(reached.size() > 128);

    // A 7-bit value past 127 can't come from a real message, but can't go past the top either.
    VERIFY_ARE_EQUAL(100, ScaleController(Seven(255), percent));
}

void LiveControlsTests::SettingsMoveAndStayInTheirRange()
{
    auto generator = MakeSectionTwentyEightGenerator(GeneratorType::Learn);
    generator.LowNote = 50;
    generator.HighNote = 74;
    generator.SongKey = true;

    // The octave moves the whole range and keeps its width and its note names.
    VERIFY_IS_TRUE(SetGeneratorControl(generator, GeneratorControlOctave, 2));
    VERIFY_ARE_EQUAL(uint8_t{ 26 }, generator.LowNote);
    VERIFY_ARE_EQUAL(uint8_t{ 50 }, generator.HighNote);

    // The top of its range still fits under 127.
    auto const highest = GeneratorControlRange(generator, GeneratorControlOctave)->Maximum;
    VERIFY_IS_TRUE(SetGeneratorControl(generator, GeneratorControlOctave, highest));
    VERIFY_IS_TRUE(generator.HighNote <= 127);
    VERIFY_IS_TRUE(generator.HighNote + 12 > 127);
    VERIFY_ARE_EQUAL(24, generator.HighNote - generator.LowNote);
    VERIFY_ARE_EQUAL(2, generator.LowNote % 12);

    // A value past the range is kept to it.
    VERIFY_IS_FALSE(SetGeneratorControl(generator, GeneratorControlOctave, highest + 5));

    // The key turns Song key off: a controller picks the key itself.
    VERIFY_IS_TRUE(SetGeneratorControl(generator, GeneratorControlKey, 7));
    VERIFY_ARE_EQUAL(uint8_t{ 7 }, generator.ScaleRoot);
    VERIFY_IS_FALSE(generator.SongKey);

    // The same value again changes nothing, so nothing is published or recorded.
    VERIFY_IS_FALSE(SetGeneratorControl(generator, GeneratorControlKey, 7));

    // A setting this type doesn't have is left alone.
    auto const before = generator;
    VERIFY_IS_FALSE(SetGeneratorControl(generator, GeneratorControlStrumShape, 3));
    VERIFY_IS_TRUE(SameGeneratorSettings(before, generator));

    // The choices land on what they say.
    auto strum = MakeEuclideanGenerator();
    strum.Type = GeneratorType::Strum;
    VERIFY_IS_TRUE(SetGeneratorControl(strum, GeneratorControlStrumShape, 4));
    VERIFY_IS_TRUE(strum.StrumCurve == StrumShape::Rake);

    auto block = MakeEuclideanGenerator();
    block.Type = GeneratorType::BlockChords;
    VERIFY_IS_TRUE(SetGeneratorControl(block, GeneratorControlBlockRhythm, 2));
    VERIFY_IS_TRUE(block.BlockHits == BlockRhythm::Bar);
}

void LiveControlsTests::MappingsAreLearnedHeardAndForgotten()
{
    EndpointRef const keystep{ L"KeyStep", L"\\\\?\\swd#midisrv#keystep" };
    std::vector<ControllerMapping> mappings{};

    auto const busy = LearnedMapping(GeneratorControlBusy, keystep, false, HeardController{ 1, 2, 74, 9, false });
    VERIFY_IS_TRUE(SetMapping(mappings, busy));
    VERIFY_ARE_EQUAL(std::wstring{ L"KeyStep" }, mappings[0].Endpoint.Name);

    // It hears its own controller from a device, and nothing else.
    VERIFY_IS_TRUE(MappingHears(busy, false, HeardController{ 1, 2, 74, 100, true }));
    VERIFY_IS_FALSE(MappingHears(busy, false, HeardController{ 0, 2, 74, 100, false }));
    VERIFY_IS_FALSE(MappingHears(busy, false, HeardController{ 1, 3, 74, 100, false }));
    VERIFY_IS_FALSE(MappingHears(busy, false, HeardController{ 1, 2, 75, 100, false }));
    VERIFY_IS_FALSE(MappingHears(busy, true, HeardController{ 1, 2, 74, 100, false }));

    // One learned from the remote control keeps no device.
    auto const key = LearnedMapping(GeneratorControlKey, keystep, true, HeardController{ 0, 0, 20, 0, false });
    VERIFY_IS_TRUE(key.Remote && key.Endpoint.IsEmpty());
    VERIFY_IS_TRUE(SetMapping(mappings, key));
    VERIFY_IS_TRUE(MappingHears(key, true, HeardController{ 0, 0, 20, 64, false }));

    // Learning the same setting again replaces its controller.
    VERIFY_IS_TRUE(SetMapping(mappings, LearnedMapping(GeneratorControlBusy, keystep, false, HeardController{ 1, 2, 71, 9, false })));
    VERIFY_ARE_EQUAL(size_t{ 2 }, mappings.size());
    VERIFY_ARE_EQUAL(uint8_t{ 71 }, FindMapping(mappings, GeneratorControlBusy)->Controller);

    // Forget.
    VERIFY_IS_TRUE(ForgetMapping(mappings, GeneratorControlBusy));
    VERIFY_IS_FALSE(ForgetMapping(mappings, GeneratorControlBusy));
    VERIFY_IS_TRUE(FindMapping(mappings, GeneratorControlBusy) == nullptr);

    // A full list takes no more, and a target with no name is never kept.
    for (size_t i = mappings.size(); i < MaximumControllerMappings; ++i)
    {
        VERIFY_IS_TRUE(SetMapping(mappings, LearnedMapping(L"t" + std::to_wstring(i), keystep, false, HeardController{})));
    }

    VERIFY_IS_FALSE(SetMapping(mappings, LearnedMapping(L"one more", keystep, false, HeardController{})));
    VERIFY_IS_FALSE(SetMapping(mappings, ControllerMapping{}));
    VERIFY_ARE_EQUAL(MaximumControllerMappings, mappings.size());
}

void LiveControlsTests::MappingsAreSavedAndUntrustedOnesLeftOut()
{
    auto sequence = ChanceMelody();
    auto& controllers = sequence.Clips[0].Generator->Controllers;
    controllers.push_back(LearnedMapping(GeneratorControlBusy, EndpointRef{ L"KeyStep", L"id-1" }, false, HeardController{ 1, 2, 74, 0, false }));
    controllers.push_back(LearnedMapping(GeneratorControlKey, EndpointRef{}, true, HeardController{ 0, 15, 30, 0, false }));

    auto const text = WriteSequenceJson(sequence);
    VERIFY_IS_TRUE(text.find(L"\"controllers\"") != std::wstring::npos);

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, read).Succeeded());
    VERIFY_IS_TRUE(read.Clips[0].Generator->Controllers == controllers);

    // Left out at its default, so a generator with none writes nothing new.
    VERIFY_IS_TRUE(WriteSequenceJson(ChanceMelody()).find(L"\"controllers\"") == std::wstring::npos);

    // A file can hold anything: no target, a controller that isn't one, a number in place of a
    // mapping, and the same setting twice. Each is left out and counted; the good one is kept.
    auto hostile = text;
    auto const at = hostile.find(L"\"controllers\": [");
    VERIFY_IS_TRUE(at != std::wstring::npos);
    hostile.insert(at + std::wstring_view{ L"\"controllers\": [" }.size(),
        L"{ \"target\": \"\", \"number\": 3 }, { \"target\": \"busy\", \"number\": 300 }, 5, ");
    hostile.insert(hostile.find(L"]", at), L", { \"target\": \"busy\", \"number\": 12 }");

    Sequence damaged{};
    auto const result = ReadSequenceJson(hostile, damaged);
    VERIFY_IS_TRUE(result.Succeeded());
    VERIFY_IS_TRUE(result.SkippedItems >= 3);
    VERIFY_IS_TRUE(damaged.Clips[0].Generator->Controllers == controllers);
}

void LiveControlsTests::FreezeRepeatsTheSamePass()
{
    auto const sequence = ChanceMelody();

    // Without Freeze, the passes differ.
    auto const played = Bars(sequence, 0, RenderOptions{});
    VERIFY_IS_FALSE(played[0].empty());
    VERIFY_IS_TRUE(played[0] != played[1] || played[1] != played[2]);

    // Frozen from the start, every bar plays the first pass.
    FrozenPasses frozen{};
    VERIFY_IS_TRUE(frozen.Freeze(L"c-g", true));
    VERIFY_IS_FALSE(frozen.PinnedPass(L"c-g").has_value());

    RenderOptions options{};
    options.Frozen = &frozen;
    auto const repeated = Bars(sequence, 0, options);

    for (size_t bar = 0; bar < 4; ++bar)
    {
        VERIFY_IS_TRUE(repeated[bar] == played[0]);
    }

    VERIFY_ARE_EQUAL(uint64_t{ 0 }, *frozen.PinnedPass(L"c-g"));

    // Frozen part way, it keeps the pass it was on.
    FrozenPasses later{};
    later.Freeze(L"c-g", true);
    options.Frozen = &later;
    auto const fromThird = Bars(sequence, Bar * 2, options);
    VERIFY_IS_TRUE(fromThird[2] == played[2]);
    VERIFY_IS_TRUE(fromThird[3] == played[2]);

    // Thawed, it plays on as written.
    later.Freeze(L"c-g", false);
    VERIFY_IS_TRUE(Bars(sequence, Bar * 2, options)[3] == played[3]);
}

void LiveControlsTests::ChangingAndFreezingWhilePlayingLeavesNoNoteSounding()
{
    auto sequence = ChanceMelody();
    sequence.Clips[0].Generator->NoteLength = 200;

    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    f.Engine.Play(0);

    // A controller moves How busy and the step while notes are sounding, as live knobs do.
    RunUntil(f, At(Bar + Bar / 3));
    sequence.Clips[0].Generator->Busy = 100;
    SetGeneratorControl(*sequence.Clips[0].Generator, GeneratorControlRate, 2);
    RefreshGeneratorPreview(sequence.Clips[0]);
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));

    // Freeze, then thaw part way through a pass.
    RunUntil(f, At(Bar + Bar / 2));
    f.Engine.SetGeneratorFrozen(L"c-g", true);
    VERIFY_IS_TRUE(f.Engine.IsGeneratorFrozen(L"c-g"));
    RunUntil(f, At(Bar * 2 + Bar / 2));
    VERIFY_ARE_EQUAL(uint64_t{ 1 }, *f.Engine.FrozenPass(L"c-g"));
    f.Engine.SetGeneratorFrozen(L"c-g", false);

    sequence.Clips[0].Generator->Busy = 10;
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    RunUntil(f, At(Bar * 3 + Bar / 5));

    f.Engine.Stop();

    auto const sent = f.Output.All();
    VERIFY_IS_TRUE(std::count_if(sent.begin(), sent.end(), [](Sent const& message) { return IsNote(message, 0x9); }) > 8);
    VerifyEveryNoteEnded(sent);

    // Stop doesn't thaw what's frozen; a new sequence does that from the window.
    f.Engine.SetGeneratorFrozen(L"c-g", true);
    f.Engine.Stop();
    VERIFY_IS_TRUE(f.Engine.IsGeneratorFrozen(L"c-g"));
    f.Engine.ThawAllGenerators();
    VERIFY_IS_FALSE(f.Engine.IsGeneratorFrozen(L"c-g"));
}

void LiveControlsTests::ControllerMovesAreOneStepBeforeTheNextEdit()
{
    Sequence sequence{};
    sequence.Tempo = { TempoPoint{ 0, 120.0, false } };
    sequence.Meter = { MeterChange{} };

    UndoStack history{};

    // The window keeps the tempo as it was before the first move, and commits the moves as one
    // step when the history asks.
    std::optional<std::vector<TempoPoint>> movedFrom{};

    history.SetBeforeEdit([&]()
    {
        if (movedFrom.has_value())
        {
            ChangeList changes{};
            changes.push_back(MakeTempoChange(std::exchange(movedFrom, std::nullopt).value(), sequence.Tempo));
            history.Commit(L"Controller moves", std::move(changes));
        }
    });

    auto const move = [&](double beatsPerMinute)
    {
        if (!movedFrom.has_value())
        {
            movedFrom = sequence.Tempo;
        }

        sequence.Tempo[0].BeatsPerMinute = beatsPerMinute;
    };

    // Several moves, then an edit: the moves are a step of their own, before it.
    move(100.0);
    move(90.0);
    move(80.0);

    auto meter = sequence.Meter;
    meter[0].Numerator = 3;
    ChangeList edit{};
    edit.push_back(MakeMeterChange(sequence.Meter, meter));
    history.ApplyAndCommit(sequence, L"Meter", std::move(edit));

    VERIFY_ARE_EQUAL(size_t{ 2 }, history.UndoCount());
    VERIFY_ARE_EQUAL(std::wstring{ L"Meter" }, history.UndoName());

    VERIFY_IS_TRUE(history.Undo(sequence));
    VERIFY_ARE_EQUAL(uint8_t{ 4 }, sequence.Meter[0].Numerator);
    VERIFY_ARE_EQUAL(80.0, sequence.Tempo[0].BeatsPerMinute);

    VERIFY_IS_TRUE(history.Undo(sequence));
    VERIFY_ARE_EQUAL(120.0, sequence.Tempo[0].BeatsPerMinute);

    // Moves and then Undo: Undo takes back the moves, the last thing done.
    VERIFY_IS_TRUE(history.Redo(sequence));
    VERIFY_IS_TRUE(history.Redo(sequence));
    move(140.0);
    VERIFY_IS_TRUE(history.Undo(sequence));
    VERIFY_ARE_EQUAL(80.0, sequence.Tempo[0].BeatsPerMinute);
    VERIFY_ARE_EQUAL(std::wstring{ L"Controller moves" }, history.RedoName());
    VERIFY_ARE_EQUAL(std::wstring{ L"Meter" }, history.UndoName());
}

void LiveControlsTests::FreezeIsOnTheRemoteControlMap()
{
    // Controller 24 on a track's channel freezes the generators it plays.
    uint32_t const on[1]{ Midi1Controller(0, 3, RemoteControllerFreeze, 127) };
    auto const command = ParseRemoteMessage(on, 1);
    VERIFY_IS_TRUE(command.has_value() && command->Action == RemoteAction::Freeze);
    VERIFY_ARE_EQUAL(size_t{ 3 }, command->Track);
    VERIFY_IS_TRUE(command->On);

    // What goes back: the switch, only when it changes.
    RemoteState before{};
    before.SlotsLit = { {}, {} };
    before.Frozen = { false, false };

    auto after = before;
    after.Frozen = { false, true };

    auto const changes = RemoteFeedback(&before, after);
    VERIFY_ARE_EQUAL(size_t{ 1 }, changes.size());
    VERIFY_ARE_EQUAL(Midi1Controller(0, 1, RemoteControllerFreeze, 127), changes[0]);
}
