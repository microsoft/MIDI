// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LiveChordsTests.h"
#include "SequenceTestData.h"

#include "HarmonyFollow.h"
#include "LiveChords.h"
#include "PlaybackEngine.h"
#include "SequenceBlockChords.h"
#include "TransposeSource.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <tuple>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    // The fake clock counts microseconds: at 120 BPM a quarter note is 500,000, and the music
    // starts 20,000 after Play.
    constexpr uint64_t PlayPressedAt = 1000000;
    constexpr uint64_t MusicStartsAt = PlayPressedAt + 20000;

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
    };

    bool IsNoteOn(Sent const& message) noexcept
    {
        return (message.Words[0] >> 28) == 0x4 && ((message.Words[0] >> 20) & 0x0F) == 0x9;
    }

    bool IsNoteOff(Sent const& message) noexcept
    {
        return (message.Words[0] >> 28) == 0x4 && ((message.Words[0] >> 20) & 0x0F) == 0x8;
    }

    uint8_t Number(Sent const& message) noexcept
    {
        return static_cast<uint8_t>((message.Words[0] >> 8) & 0x7F);
    }

    // Every note started was ended, on the same number, as often as it was started.
    void VerifyEveryNoteEnded(std::vector<Sent> const& sent)
    {
        std::map<uint32_t, int32_t> open{};

        for (auto const& message : sent)
        {
            auto const key = message.Words[0] & 0x0F0F7F00u;

            if (IsNoteOn(message))
            {
                ++open[key];
            }
            else if (IsNoteOff(message))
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

    // Each note on and off as (when, which, number), sorted, so two runs can be compared.
    std::vector<std::tuple<uint64_t, bool, int32_t>> Notes(std::vector<Sent> const& sent)
    {
        std::vector<std::tuple<uint64_t, bool, int32_t>> notes{};

        for (auto const& message : sent)
        {
            if (IsNoteOn(message) || IsNoteOff(message))
            {
                notes.emplace_back(message.Timestamp, IsNoteOn(message), Number(message));
            }
        }

        std::sort(notes.begin(), notes.end());
        return notes;
    }

    // Block chords held from one chord change to the next, reading the Key and chords row.
    Sequence BlockChordsSong(std::vector<ChordEvent> chords, bool withRow = true)
    {
        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };

        if (withRow)
        {
            sequence.Harmony = HarmonyTrack{};
            sequence.Harmony->Chords = std::move(chords);
        }

        Clip clip{};
        clip.Id = L"c-block";
        clip.Kind = ClipKind::Generator;
        clip.Length = Bar * 2;
        clip.Loop = false;
        clip.Seed = 7;
        clip.Generator = MakeBlockChordsGenerator();
        clip.Generator->BlockHold = true;

        Track track{};
        track.Id = L"t-block";
        track.Name = L"Block";
        track.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
        track.Timeline = { Placement{ L"c-block", 0, 0 } };

        sequence.Clips = { clip };
        sequence.Tracks = { track };
        NormalizeSequence(sequence);
        return sequence;
    }

    // Plays to two bars and stops. A chord from the keyboard can be set before Play, and one
    // played at a tick while playing.
    std::vector<Sent> Played(
        Sequence const& sequence,
        std::optional<KeyboardChord> before = std::nullopt,
        std::optional<std::pair<int64_t, std::optional<KeyboardChord>>> during = std::nullopt,
        TransposeTakesEffect when = TransposeTakesEffect::NextBar)
    {
        Fixture f{};
        f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));

        LiveTransposeSettings settings{};
        settings.TakesEffect = when;
        f.Engine.SetTransposeSettings(settings);

        if (before.has_value())
        {
            f.Engine.SetLiveChord(0, before);
        }

        f.Engine.Play(0);

        for (auto tick = Beat / 4; tick <= Bar * 2 + Beat; tick += Beat / 4)
        {
            f.Now = At(tick);

            if (during.has_value() && tick == during->first)
            {
                f.Engine.SetLiveChord(f.Now, during->second);
            }

            f.Engine.Sweep();
        }

        f.Engine.Stop();
        return f.Output.All();
    }

    KeyboardChord DMinor() noexcept
    {
        return KeyboardChord{ 2, ChordType::Minor, std::nullopt };
    }
}

void LiveChordsTests::TheKeysHeldAreNamedAsAChord()
{
    VERIFY_IS_FALSE(ChordFromKeys({}).has_value());

    // C E G, and E G C with E lowest: C, and C over E.
    VERIFY_IS_TRUE((KeyboardChord{ 0, ChordType::Major, std::nullopt }) == ChordFromKeys({ 60, 64, 67 }));
    VERIFY_IS_TRUE((KeyboardChord{ 0, ChordType::Major, uint8_t{ 4 } }) == ChordFromKeys({ 64, 67, 72 }));
    VERIFY_IS_TRUE((KeyboardChord{ 9, ChordType::Minor7, std::nullopt }) == ChordFromKeys({ 57, 60, 64, 67 }));

    // One note name, however many octaves: a root on its own.
    VERIFY_IS_TRUE((KeyboardChord{ 2, std::nullopt, std::nullopt }) == ChordFromKeys({ 62 }));
    VERIFY_IS_TRUE((KeyboardChord{ 2, std::nullopt, std::nullopt }) == ChordFromKeys({ 50, 62, 74 }));

    // Keys that aren't a whole chord: the smallest chord on the lowest key that has them all.
    VERIFY_IS_TRUE((KeyboardChord{ 0, ChordType::Seventh, std::nullopt }) == ChordFromKeys({ 60, 64, 70 }));
    VERIFY_IS_TRUE((KeyboardChord{ 0, ChordType::Minor, std::nullopt }) == ChordFromKeys({ 60, 63 }));
}

void LiveChordsTests::OneKeyTakesTheRowsChordType()
{
    ChordEvent const row{ 0, Bar, 9, ChordType::Minor7 };
    KeyboardChord const d{ 2, std::nullopt, std::nullopt };

    auto played = PlayedChord(d, &row);
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, played.Root);
    VERIFY_IS_TRUE(played.Type == ChordType::Minor7);

    played = PlayedChord(d, nullptr);
    VERIFY_IS_TRUE(played.Type == ChordType::Major);

    // A chord with its own type keeps it, and a bass that's the root is dropped.
    played = PlayedChord(KeyboardChord{ 2, ChordType::Sus4, uint8_t{ 14 } }, &row);
    VERIFY_IS_TRUE(played.Type == ChordType::Sus4);
    VERIFY_IS_FALSE(played.Bass.has_value());

    // Named in the row's key.
    Sequence sequence{};
    sequence.Harmony = HarmonyTrack{};
    sequence.Harmony->Keys.push_back(KeyChange{ 0, 0, ScaleKind::Major });
    sequence.Harmony->Chords.push_back(row);
    VERIFY_ARE_EQUAL(std::wstring{ L"Dm7" }, KeyboardChordName(sequence, d, 0));
    VERIFY_ARE_EQUAL(std::wstring{ L"C/E" }, KeyboardChordName(sequence, KeyboardChord{ 0, ChordType::Major, uint8_t{ 4 } }, 0));
}

void LiveChordsTests::StaysAndWhileHeld()
{
    KeyboardChord const c{ 0, ChordType::Major, std::nullopt };

    // Stays: a chord built up key by key stays when they go up, and the next key starts afresh.
    ChordKeyboard stays{};
    VERIFY_IS_TRUE(stays.Press(60).Changed);
    VERIFY_IS_TRUE(stays.Press(64).Changed);
    auto change = stays.Press(67);
    VERIFY_IS_FALSE(change.Changed);       // C E was already C
    VERIFY_IS_TRUE(c == change.Chord);

    // The same chord an octave up changes nothing.
    VERIFY_IS_FALSE(stays.Press(72).Changed);

    for (auto const key : std::array<uint8_t, 4>{ 60, 64, 67, 72 })
    {
        VERIFY_IS_FALSE(stays.Release(key, false).Changed);
    }

    change = stays.Press(62);
    VERIFY_IS_TRUE(change.Changed);
    VERIFY_IS_TRUE((KeyboardChord{ 2, std::nullopt, std::nullopt }) == change.Chord);

    // While held: the keys still down make the chord, and the last one up goes back to the row.
    ChordKeyboard held{};
    held.Press(57);
    held.Press(60);
    VERIFY_IS_TRUE((KeyboardChord{ 9, ChordType::Minor, std::nullopt }) == held.Press(64).Chord);

    change = held.Release(57, true);
    VERIFY_IS_TRUE(change.Changed);
    VERIFY_IS_TRUE(c == change.Chord);

    change = held.Release(64, true);
    VERIFY_IS_TRUE(change.Changed);
    VERIFY_IS_TRUE((KeyboardChord{ 0, std::nullopt, std::nullopt }) == change.Chord);

    change = held.Release(60, true);
    VERIFY_IS_TRUE(change.Changed);
    VERIFY_IS_FALSE(change.Chord.has_value());

    // A key that wasn't down changes nothing.
    VERIFY_IS_FALSE(held.Release(61, true).Changed);
}

void LiveChordsTests::TheTransposeKeyboardMakesChordsInChords()
{
    TransposeSourceSettings settings{};
    settings.Endpoint = EndpointRef{ L"Keys", L"" };
    settings.KeysDo = TransposeKeysDo::Chords;
    settings.Playing.WhileHeld = true;

    auto const on = [](uint8_t key) { return std::array<uint32_t, 1>{ 0x20900064u | (static_cast<uint32_t>(key) << 8) }; };
    auto const off = [](uint8_t key) { return std::array<uint32_t, 1>{ 0x20800000u | (static_cast<uint32_t>(key) << 8) }; };

    TransposeInput input{};
    auto words = on(62);
    auto heard = input.Hear(settings, words.data(), 1);
    VERIFY_IS_TRUE(heard.Consumed);
    VERIFY_IS_FALSE(heard.Amount.has_value());
    VERIFY_IS_TRUE(heard.ChordChanged);

    words = on(65);
    input.Hear(settings, words.data(), 1);
    words = on(69);
    heard = input.Hear(settings, words.data(), 1);
    VERIFY_IS_TRUE(heard.Consumed);
    VERIFY_IS_TRUE(heard.Chord == DMinor());

    // Keys outside the range still play as usual.
    settings.OnlyKeysInRange = true;
    settings.LowestKey = 48;
    settings.HighestKey = 71;
    words = on(84);
    VERIFY_IS_FALSE(input.Hear(settings, words.data(), 1).Consumed);

    for (auto const key : std::array<uint8_t, 2>{ 62, 65 })
    {
        words = off(key);
        VERIFY_IS_TRUE(input.Hear(settings, words.data(), 1).Consumed);
    }

    words = off(69);
    heard = input.Hear(settings, words.data(), 1);
    VERIFY_IS_TRUE(heard.ChordChanged);
    VERIFY_IS_FALSE(heard.Chord.has_value());
}

void LiveChordsTests::TheKeyboardsChordReplacesTheRowUntilTheNextOne()
{
    Sequence sequence{};
    sequence.Harmony = HarmonyTrack{};
    sequence.Harmony->Chords = { ChordEvent{ 0, Bar * 2, 0, ChordType::Major }, ChordEvent{ Bar * 2, Bar * 2, 7, ChordType::Major } };

    // As written, and moved by live transpose.
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, PlayingChordAt(sequence, LiveHarmony{}, Beat)->Root);
    VERIFY_ARE_EQUAL(uint8_t{ 5 }, PlayingChordAt(sequence, LiveHarmony{ 5 }, Beat)->Root);

    // The keyboard's D minor from bar 2 on, until a chord that comes in at bar 3.
    LiveHarmony live{};
    live.Chord = DMinor();
    live.ChordStart = Bar;
    live.ChordsEndBy = Bar * 3;

    auto before = PlayingChordAt(sequence, live, Beat);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, before->Root);
    VERIFY_ARE_EQUAL(Bar, before->Tick + before->Length);

    auto during = PlayingChordAt(sequence, live, Bar * 2 + Beat);
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, during->Root);
    VERIFY_IS_TRUE(during->Type == ChordType::Minor);
    VERIFY_ARE_EQUAL(Bar, during->Tick);
    VERIFY_ARE_EQUAL(Bar * 3, during->Tick + during->Length);

    VERIFY_IS_FALSE(PlayingChordAt(sequence, live, Bar * 3).has_value());

    // The row's chord at bar 3 doesn't start a chord while the keyboard's plays.
    VERIFY_ARE_EQUAL(Bar, *NextChordStart(sequence, live, Beat));
    VERIFY_ARE_EQUAL(Bar * 3, *NextChordStart(sequence, live, Bar + Beat));

    // One key held starts again with the row's chord type where the row's chord changes.
    live.Chord = KeyboardChord{ 2, std::nullopt, std::nullopt };
    VERIFY_ARE_EQUAL(Bar * 2, *NextChordStart(sequence, live, Bar + Beat));

    // Back to the row at bar 2: the row's chord there starts again there.
    LiveHarmony back{};
    back.ChordStart = Bar;
    VERIFY_ARE_EQUAL(Bar, *NextChordStart(sequence, back, Beat));
    VERIFY_ARE_EQUAL(Bar, PlayingChordAt(sequence, back, Bar + Beat)->Tick);
    VERIFY_ARE_EQUAL(int64_t{ 0 }, PlayingChordAt(sequence, LiveHarmony{}, Bar + Beat)->Tick);

    // No chords on the row at all: the keyboard's is still there to read.
    Sequence empty{};
    VERIFY_IS_FALSE(HasChordsToRead(empty, LiveHarmony{}));
    VERIFY_IS_TRUE(HasChordsToRead(empty, live));
    VERIFY_IS_TRUE(PlayingChordAt(empty, live, Bar * 2).has_value());
}

void LiveChordsTests::TheKeyFollowsTheChordOnlyWhenTheRowHasNone()
{
    LiveHarmony live{};
    live.Chord = DMinor();
    live.ChordStart = 0;

    Sequence noKey{};
    auto const key = PlayingKeyAt(noKey, live, Beat, true);
    VERIFY_IS_TRUE(key.has_value());
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, key->Root);
    VERIFY_IS_TRUE(key->Scale == ScaleKind::NaturalMinor);
    VERIFY_IS_FALSE(PlayingKeyAt(noKey, LiveHarmony{}, Beat, true).has_value());

    Sequence withKey{};
    withKey.Harmony = HarmonyTrack{};
    withKey.Harmony->Keys.push_back(KeyChange{ 0, 7, ScaleKind::Major });
    VERIFY_ARE_EQUAL(uint8_t{ 7 }, PlayingKeyAt(withKey, live, Beat, true)->Root);

    // A clip written in C major that follows the key plays in D minor while the chord is held.
    Clip clip{};
    clip.Kind = ClipKind::Notes;
    clip.FollowKey = true;
    clip.WrittenRoot = 0;
    clip.WrittenScale = ScaleKind::Major;

    auto const note = AsPlayed(noKey, clip, testdata::MakeNote(0, Beat, 64), 0, live);
    VERIFY_ARE_EQUAL(uint8_t{ 65 }, note.Number);
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, AsPlayed(noKey, clip, testdata::MakeNote(0, Beat, 64), 0).Number);
}

void LiveChordsTests::AChordSetWhileStoppedPlaysFromTheStart()
{
    auto const asRow = Played(BlockChordsSong({ ChordEvent{ 0, Bar * 2, 2, ChordType::Minor } }));
    VERIFY_IS_FALSE(asRow.empty());

    // D minor from the keyboard over a row in C plays what D minor on the row plays.
    auto const overC = Played(BlockChordsSong({ ChordEvent{ 0, Bar * 2, 0, ChordType::Major } }), DMinor());
    VerifyEveryNoteEnded(overC);
    VERIFY_IS_TRUE(Notes(asRow) == Notes(overC));

    // With no Key and chords row at all.
    auto const noRow = Played(BlockChordsSong({}, false), DMinor());
    VERIFY_IS_TRUE(Notes(asRow) == Notes(noRow));

    // As written without it.
    VERIFY_IS_FALSE(Notes(asRow) == Notes(Played(BlockChordsSong({ ChordEvent{ 0, Bar * 2, 0, ChordType::Major } }))));
    VERIFY_IS_TRUE(Notes(Played(BlockChordsSong({}, false))).empty());
}

void LiveChordsTests::AChordTakesEffectAtTheNextBarAndEndsTheOldNotes()
{
    // C on the row for two bars; D minor played during the first beat, taking effect at bar 2.
    auto const live = Played(BlockChordsSong({ ChordEvent{ 0, Bar * 2, 0, ChordType::Major } }), std::nullopt, std::pair{ Beat, std::optional{ DMinor() } });
    VerifyEveryNoteEnded(live);

    // The same as a row with C for one bar and D minor for the next: the C notes end at bar 2.
    auto const written = Played(BlockChordsSong({ ChordEvent{ 0, Bar, 0, ChordType::Major }, ChordEvent{ Bar, Bar, 2, ChordType::Minor } }));
    VERIFY_IS_TRUE(Notes(written) == Notes(live));

    for (auto const& message : live)
    {
        if (IsNoteOff(message) && Number(message) % 12 == 4)
        {
            // E, only in C: ended where D minor came in.
            VERIFY_IS_TRUE(message.Timestamp <= At(Bar));
        }
    }

    // Back to the row at bar 2 sounds the row's C again there.
    auto const back = Played(BlockChordsSong({ ChordEvent{ 0, Bar * 2, 0, ChordType::Major } }), DMinor(), std::pair{ Beat, std::optional<KeyboardChord>{} });
    VerifyEveryNoteEnded(back);
    auto const halves = Played(BlockChordsSong({ ChordEvent{ 0, Bar, 2, ChordType::Minor }, ChordEvent{ Bar, Bar, 0, ChordType::Major } }));
    VERIFY_IS_TRUE(Notes(halves) == Notes(back));
}

void LiveChordsTests::StopGoesBackToTheRow()
{
    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(BlockChordsSong({ ChordEvent{ 0, Bar * 2, 0, ChordType::Major } })));

    // Set while stopped, it waits for Play.
    f.Engine.SetLiveChord(0, DMinor());
    VERIFY_IS_TRUE(f.Engine.LiveChord() == DMinor());

    auto tap = std::make_shared<PerformanceTap>();
    f.Engine.SetPerformanceTap(tap);
    f.Engine.Play(0);
    VERIFY_IS_TRUE(f.Engine.LiveChord() == DMinor());

    f.Now = At(Beat);
    f.Engine.Sweep();
    f.Engine.SetLiveChord(f.Now, KeyboardChord{ 7, ChordType::Major, std::nullopt }, true);

    f.Now = At(Bar);
    f.Engine.Sweep();
    VERIFY_IS_TRUE(f.Engine.LiveChord() == (KeyboardChord{ 7, ChordType::Major, std::nullopt }));

    f.Engine.Stop();
    VERIFY_IS_FALSE(f.Engine.LiveChord().has_value());
    VerifyEveryNoteEnded(f.Output.All());

    // The recording notes each chord where it took effect.
    std::vector<std::wstring> chords{};

    for (auto const& event : tap->Take())
    {
        if (event.Kind == PerformanceEventKind::Marker && event.Marker == PerformanceMarkerKind::Chord)
        {
            chords.push_back(event.Text);
        }
    }

    VERIFY_IS_TRUE((std::vector<std::wstring>{ L"Dm", L"G" }) == chords);
}
