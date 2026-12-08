// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "TransposeStepsTests.h"
#include "SequenceTestData.h"

#include "LiveChords.h"
#include "LiveTranspose.h"
#include "PlaybackEngine.h"
#include "SequenceBlockChords.h"
#include "TransposeSteps.h"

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
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    constexpr uint64_t PlayPressedAt = 1000000;
    constexpr uint64_t MusicStartsAt = PlayPressedAt + 20000;

    KeyChange const CMajor{ 0, 0, ScaleKind::Major };
    KeyChange const AMinor{ 0, 9, ScaleKind::NaturalMinor };

    uint64_t At(int64_t tick)
    {
        return MusicStartsAt + static_cast<uint64_t>(std::llround(static_cast<double>(tick) * 500000.0 / TicksPerQuarterNote));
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

        Fixture()
        {
            LiveTransposeSettings settings{};
            settings.Mode = TransposeMode::ScaleSteps;
            Engine.SetTransposeSettings(settings);
        }
    };

    bool IsNote(Sent const& message, uint32_t const status) noexcept
    {
        return (message.Words[0] >> 28) == 0x4 && ((message.Words[0] >> 20) & 0x0F) == status;
    }

    std::vector<int32_t> NotesStarted(std::vector<Sent> const& sent)
    {
        std::vector<int32_t> numbers{};

        for (auto const& message : sent)
        {
            if (IsNote(message, 0x9))
            {
                numbers.push_back(static_cast<int32_t>((message.Words[0] >> 8) & 0x7F));
            }
        }

        return numbers;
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
            Log::Comment(String().Format(L"note %u: %d started and not ended", (key >> 8) & 0x7F, count));
            VERIFY_IS_TRUE(count <= 0);
        }
    }

    Sequence OneTrack(Clip clip)
    {
        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };

        Track track{};
        track.Id = L"t-keys";
        track.Name = L"Keys";
        track.Transpose = true;
        track.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
        track.Destination.Channel = 0;
        track.Timeline = { Placement{ clip.Id, 0, 0 } };

        sequence.Clips = { std::move(clip) };
        sequence.Tracks = { std::move(track) };
        NormalizeSequence(sequence);
        return sequence;
    }

    Sequence NotesSong(std::vector<Note> notes)
    {
        Clip clip{};
        clip.Id = L"c-notes";
        clip.Length = Bar * 2;
        clip.Loop = false;
        clip.Notes = std::move(notes);
        return OneTrack(std::move(clip));
    }

    Sequence BlockChordsSong(ChordEvent const& chord)
    {
        Clip clip{};
        clip.Id = L"c-block";
        clip.Kind = ClipKind::Generator;
        clip.Length = Bar * 2;
        clip.Loop = false;
        clip.Seed = 7;
        clip.Generator = MakeBlockChordsGenerator();

        auto sequence = OneTrack(std::move(clip));
        sequence.Harmony = HarmonyTrack{};
        sequence.Harmony->Chords.push_back(chord);
        return sequence;
    }

    // Plays a sequence by scale steps, with the amount set before Play, and stops.
    std::vector<int32_t> PlayedWith(Sequence const& sequence, int32_t amount)
    {
        Fixture f{};
        f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
        f.Engine.SetTransposeAmount(0, amount);
        f.Engine.Play(0);

        for (auto tick = Beat / 2; tick <= Bar * 2; tick += Beat / 2)
        {
            f.Now = At(tick);
            f.Engine.Sweep();
        }

        f.Engine.Stop();

        auto const sent = f.Output.All();
        VerifyEveryNoteEnded(sent);
        return NotesStarted(sent);
    }
}

void TransposeStepsTests::KeysCountInScaleSteps()
{
    // With C as the no-transpose key in C major: D is one step, E two, B one down, C an octave up seven.
    VERIFY_ARE_EQUAL(1, TransposeStepsForAmount(CMajor, 60, 2));
    VERIFY_ARE_EQUAL(2, TransposeStepsForAmount(CMajor, 60, 4));
    VERIFY_ARE_EQUAL(-1, TransposeStepsForAmount(CMajor, 60, -1));
    VERIFY_ARE_EQUAL(7, TransposeStepsForAmount(CMajor, 60, 12));

    // A key that isn't in the scale rounds to the step below: C♯ is no transpose, E♭ is one step.
    VERIFY_ARE_EQUAL(0, TransposeStepsForAmount(CMajor, 60, 1));
    VERIFY_ARE_EQUAL(1, TransposeStepsForAmount(CMajor, 60, 3));
    VERIFY_ARE_EQUAL(-2, TransposeStepsForAmount(CMajor, 60, -2));

    // Counted in the song's scale: in A minor, C to E♭ rounds down to D, one step.
    VERIFY_ARE_EQUAL(1, TransposeStepsForAmount(AMinor, 60, 3));
}

void TransposeStepsTests::NotesMoveUpAndDownTheScale()
{
    // C E G up one step in C major is D F A, not D F♯ A.
    VERIFY_ARE_EQUAL(uint8_t{ 62 }, MoveNoteByScaleSteps(60, CMajor, 1));
    VERIFY_ARE_EQUAL(uint8_t{ 65 }, MoveNoteByScaleSteps(64, CMajor, 1));
    VERIFY_ARE_EQUAL(uint8_t{ 69 }, MoveNoteByScaleSteps(67, CMajor, 1));

    // Down two, and across the octave.
    VERIFY_ARE_EQUAL(uint8_t{ 57 }, MoveNoteByScaleSteps(60, CMajor, -2));
    VERIFY_ARE_EQUAL(uint8_t{ 72 }, MoveNoteByScaleSteps(71, CMajor, 1));
    VERIFY_ARE_EQUAL(uint8_t{ 74 }, MoveNoteByScaleSteps(60, CMajor, 8));

    // A minor: A C E up one step is B D F.
    VERIFY_ARE_EQUAL(uint8_t{ 71 }, MoveNoteByScaleSteps(69, AMinor, 1));
    VERIFY_ARE_EQUAL(uint8_t{ 74 }, MoveNoteByScaleSteps(72, AMinor, 1));
    VERIFY_ARE_EQUAL(uint8_t{ 77 }, MoveNoteByScaleSteps(76, AMinor, 1));
}

void TransposeStepsTests::ANoteOutsideTheScaleKeepsItsOffset()
{
    // F♯ is F plus one: up a step it's G plus one, G♯. C♯ down a step is B plus one, C.
    VERIFY_ARE_EQUAL(uint8_t{ 68 }, MoveNoteByScaleSteps(66, CMajor, 1));
    VERIFY_ARE_EQUAL(uint8_t{ 60 }, MoveNoteByScaleSteps(61, CMajor, -1));

    // In A minor, G♯ (a raised seventh) up a step is A plus one.
    VERIFY_ARE_EQUAL(uint8_t{ 70 }, MoveNoteByScaleSteps(68, AMinor, 1));
}

void TransposeStepsTests::NotesOutOfRangeFoldBackByOctaves()
{
    // G9 up a step is A9, past 127, so it plays an octave down. C-1 down a step is an octave up.
    VERIFY_ARE_EQUAL(uint8_t{ 117 }, MoveNoteByScaleSteps(127, CMajor, 1));
    VERIFY_ARE_EQUAL(uint8_t{ 11 }, MoveNoteByScaleSteps(0, CMajor, -1));

    // Far past either end, it still lands inside, on the right note name.
    auto const high = MoveNoteByScaleSteps(120, CMajor, 70);
    VERIFY_IS_TRUE(high <= 127);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, static_cast<uint8_t>(high % 12));
}

void TransposeStepsTests::ChordsMoveByDegree()
{
    // C up a step in C major is Dm, G7 is Am7, B dim is C, and C/E is Dm/F.
    auto const dm = ChordMovedByScaleSteps(ChordEvent{ 0, Bar, 0, ChordType::Major }, CMajor, 1);
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, dm.Root);
    VERIFY_IS_TRUE(dm.Type == ChordType::Minor);

    auto const am7 = ChordMovedByScaleSteps(ChordEvent{ 0, Bar, 7, ChordType::Seventh }, CMajor, 1);
    VERIFY_ARE_EQUAL(uint8_t{ 9 }, am7.Root);
    VERIFY_IS_TRUE(am7.Type == ChordType::Minor7);

    auto const c = ChordMovedByScaleSteps(ChordEvent{ 0, Bar, 11, ChordType::Diminished }, CMajor, 1);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, c.Root);
    VERIFY_IS_TRUE(c.Type == ChordType::Major);

    auto const over = ChordMovedByScaleSteps(ChordEvent{ 0, Bar, 0, ChordType::Major, std::optional<uint8_t>{ uint8_t{ 4 } } }, CMajor, 1);
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, over.Root);
    VERIFY_IS_TRUE(over.Type == ChordType::Minor);
    VERIFY_IS_TRUE(over.Bass == std::optional<uint8_t>{ uint8_t{ 5 } });

    // In A minor, Am down a step is G.
    auto const g = ChordMovedByScaleSteps(ChordEvent{ 0, Bar, 9, ChordType::Minor }, AMinor, -1);
    VERIFY_ARE_EQUAL(uint8_t{ 7 }, g.Root);
    VERIFY_IS_TRUE(g.Type == ChordType::Major);

    // The Key and chords row read by scale steps: C becomes Dm, and the key stays C major.
    Sequence sequence{};
    sequence.Harmony = HarmonyTrack{};
    sequence.Harmony->Keys.push_back(CMajor);
    sequence.Harmony->Chords.push_back(ChordEvent{ 0, Bar, 0, ChordType::Major });

    LiveHarmony live{ 2 };
    live.ShiftInScaleSteps = true;
    live.NoTransposeKey = 60;

    auto const read = PlayingChordAt(sequence, live, Beat);
    VERIFY_IS_TRUE(read.has_value());
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, read->Root);
    VERIFY_IS_TRUE(read->Type == ChordType::Minor);

    auto const key = PlayingKeyAt(sequence, live, Beat, true);
    VERIFY_IS_TRUE(key.has_value());
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, key->Root);
}

void TransposeStepsTests::EachNoteCountsInTheKeyWhereItPlays()
{
    // E in each bar, with C major in the first and G major in the second. D pressed (one step):
    // E goes to F in C major, and to F♯ in G major, where C to D is still one step.
    auto sequence = NotesSong({ testdata::MakeNote(0, Beat, 64), testdata::MakeNote(Bar, Beat, 64) });
    sequence.Harmony = HarmonyTrack{};
    sequence.Harmony->Keys.push_back(CMajor);
    sequence.Harmony->Keys.push_back(KeyChange{ Bar, 7, ScaleKind::Major });

    VERIFY_IS_TRUE((std::vector<int32_t>{ 65, 66 }) == PlayedWith(sequence, 2));

    // No key on the row counts in C major.
    auto const plain = NotesSong({ testdata::MakeNote(0, Beat, 60), testdata::MakeNote(0, Beat, 64), testdata::MakeNote(0, Beat, 67) });
    auto started = PlayedWith(plain, 2);
    std::sort(started.begin(), started.end());
    VERIFY_IS_TRUE((std::vector<int32_t>{ 62, 65, 69 }) == started);

    // A new amount, and back to semitones, while a long note sounds: its end still matches.
    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(NotesSong({ testdata::MakeNote(0, Bar, 64), testdata::MakeNote(Beat * 2, Beat, 64) })));
    f.Engine.SetTransposeAmount(0, 2);
    f.Engine.Play(0);

    f.Now = At(Beat);
    f.Engine.SetTransposeAmount(f.Now, 4);
    f.Engine.SetTransposeSettings(LiveTransposeSettings{});
    f.Engine.Sweep();

    f.Now = At(Bar * 2);
    f.Engine.Sweep();
    f.Engine.Stop();

    auto const sent = f.Output.All();
    VERIFY_IS_TRUE((std::vector<int32_t>{ 65, 68 }) == NotesStarted(sent));
    VerifyEveryNoteEnded(sent);
}

void TransposeStepsTests::ChordGeneratorsReadChordsMovedByDegree()
{
    // Block chords reading C, one step up in C major, play what Dm on the row plays.
    auto const moved = PlayedWith(BlockChordsSong(ChordEvent{ 0, Bar * 2, 0, ChordType::Major }), 2);
    VERIFY_IS_FALSE(moved.empty());
    VERIFY_IS_TRUE(moved == PlayedWith(BlockChordsSong(ChordEvent{ 0, Bar * 2, 2, ChordType::Minor }), 0));
}

void TransposeStepsTests::ARecordedPerformanceMarksTheSteps()
{
    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(NotesSong({ testdata::MakeNote(0, Beat, 60) })));

    auto tap = std::make_shared<PerformanceTap>();
    f.Engine.SetPerformanceTap(tap);

    // E set while stopped is two steps at Play, then D one step.
    f.Engine.SetTransposeAmount(0, 4);
    f.Engine.Play(0);

    f.Now = At(Beat);
    f.Engine.Sweep();
    f.Engine.SetTransposeAmount(f.Now, 2, true);

    f.Now = At(Bar);
    f.Engine.Sweep();
    f.Engine.Stop();

    std::vector<int32_t> steps{};

    for (auto const& event : tap->Take())
    {
        if (event.Kind == PerformanceEventKind::Marker)
        {
            VERIFY_IS_TRUE(event.Marker != PerformanceMarkerKind::Transpose);

            if (event.Marker == PerformanceMarkerKind::TransposeSteps)
            {
                steps.push_back(event.Amount);
            }
        }
    }

    VERIFY_IS_TRUE((std::vector<int32_t>{ 2, 1 }) == steps);
}
