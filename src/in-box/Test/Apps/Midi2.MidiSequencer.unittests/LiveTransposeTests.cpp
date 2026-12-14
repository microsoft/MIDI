// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LiveTransposeTests.h"
#include "SequenceTestData.h"

#include "LiveTranspose.h"
#include "PlaybackEngine.h"
#include "SequenceBlockChords.h"
#include "SequenceSerializer.h"

#include <algorithm>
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

    uint32_t Status(Sent const& message) noexcept
    {
        return (message.Words[0] >> 20) & 0x0F;
    }

    uint8_t Number(Sent const& message) noexcept
    {
        return static_cast<uint8_t>((message.Words[0] >> 8) & 0x7F);
    }

    bool IsNoteOn(Sent const& message) noexcept
    {
        return (message.Words[0] >> 28) == 0x4 && Status(message) == 0x9;
    }

    bool IsNoteOff(Sent const& message) noexcept
    {
        return (message.Words[0] >> 28) == 0x4 && Status(message) == 0x8;
    }

    // The note numbers started, in the order they were handed over.
    std::vector<int32_t> NotesStarted(std::vector<Sent> const& sent)
    {
        std::vector<int32_t> numbers{};

        for (auto const& message : sent)
        {
            if (IsNoteOn(message))
            {
                numbers.push_back(Number(message));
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

    Track MakeTrack(std::wstring const& id, std::wstring const& clipId, bool transpose)
    {
        Track track{};
        track.Id = id;
        track.Name = id;
        track.Transpose = transpose;
        track.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
        track.Destination.Channel = 0;
        track.Timeline = { Placement{ clipId, 0, 0 } };
        return track;
    }

    Clip NotesClip(std::wstring const& id, std::vector<Note> notes, int64_t length = Bar)
    {
        Clip clip{};
        clip.Id = id;
        clip.Length = length;
        clip.Loop = false;
        clip.Notes = std::move(notes);
        return clip;
    }

    // One track of notes, with T on or off.
    Sequence OneTrack(std::vector<Note> notes, bool transpose = true, int64_t length = Bar)
    {
        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };
        sequence.Clips = { NotesClip(L"c-notes", std::move(notes), length) };
        sequence.Tracks = { MakeTrack(L"t-keys", L"c-notes", transpose) };
        NormalizeSequence(sequence);
        return sequence;
    }

    std::shared_ptr<Sequence const> Snapshot(Sequence const& sequence)
    {
        return std::make_shared<Sequence const>(sequence);
    }

    // Plays a sequence through to a tick with the amount set before Play, and stops.
    std::vector<int32_t> PlayedWith(Sequence const& sequence, int32_t amount, int64_t until = Bar * 2)
    {
        Fixture f{};
        f.Engine.SetSequence(Snapshot(sequence));
        f.Engine.SetTransposeAmount(0, amount);
        f.Engine.Play(0);

        for (auto tick = Beat / 2; tick <= until; tick += Beat / 2)
        {
            f.Now = At(tick);
            f.Engine.Sweep();
        }

        f.Engine.Stop();

        auto const sent = f.Output.All();
        VerifyEveryNoteEnded(sent);

        auto numbers = NotesStarted(sent);
        std::sort(numbers.begin(), numbers.end());
        return numbers;
    }
}

void LiveTransposeTests::AKeySetsTheAmountFromTheNoTransposeKey()
{
    VERIFY_ARE_EQUAL(5, TransposeAmountForKey(65, 60));
    VERIFY_ARE_EQUAL(-3, TransposeAmountForKey(57, 60));
    VERIFY_ARE_EQUAL(0, TransposeAmountForKey(48, 48));
    VERIFY_ARE_EQUAL(-127, TransposeAmountForKey(0, 127));

    VERIFY_ARE_EQUAL(std::wstring{ L"+5" }, TransposeAmountText(5));
    VERIFY_ARE_EQUAL(std::wstring{ L"\u22123" }, TransposeAmountText(-3));
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, TransposeAmountText(0));
}

void LiveTransposeTests::NotesOutOfRangeFoldBackByOctaves()
{
    VERIFY_ARE_EQUAL(uint8_t{ 65 }, TransposeNoteNumber(60, 5));
    VERIFY_ARE_EQUAL(uint8_t{ 57 }, TransposeNoteNumber(60, -3));

    // Past 127 or below 0, an octave at a time until it fits.
    VERIFY_ARE_EQUAL(uint8_t{ 120 }, TransposeNoteNumber(120, 12));
    VERIFY_ARE_EQUAL(uint8_t{ 118 }, TransposeNoteNumber(125, 5));
    VERIFY_ARE_EQUAL(uint8_t{ 10 }, TransposeNoteNumber(3, -5));
    VERIFY_ARE_EQUAL(uint8_t{ 127 }, TransposeNoteNumber(127, 0));
    VERIFY_ARE_EQUAL(uint8_t{ 5 }, TransposeNoteNumber(0, -127));
    VERIFY_ARE_EQUAL(uint8_t{ 122 }, TransposeNoteNumber(127, 1000));
}

void LiveTransposeTests::OnlyMessagesThatNameANoteAreMoved()
{
    auto const names = [](uint32_t word0, uint8_t count = 2)
    {
        uint32_t words[2]{ word0, 0 };
        return MessageNamesNote(words, count);
    };

    // MIDI 1.0 note off, note on and poly pressure.
    VERIFY_IS_TRUE(names(0x20803C40u, 1));
    VERIFY_IS_TRUE(names(0x20903C40u, 1));
    VERIFY_IS_TRUE(names(0x20A03C40u, 1));

    // MIDI 2.0 notes, poly pressure, per-note controllers, per-note pitch bend and management.
    VERIFY_IS_TRUE(names(0x40803C00u));
    VERIFY_IS_TRUE(names(0x40903C00u));
    VERIFY_IS_TRUE(names(0x40A03C00u));
    VERIFY_IS_TRUE(names(0x40003C4Au));
    VERIFY_IS_TRUE(names(0x40103C4Au));
    VERIFY_IS_TRUE(names(0x40603C00u));
    VERIFY_IS_TRUE(names(0x40F03C01u));

    // Channel messages and everything else stay as they are.
    VERIFY_IS_FALSE(names(0x20B00740u, 1));
    VERIFY_IS_FALSE(names(0x20E00040u, 1));
    VERIFY_IS_FALSE(names(0x20D04000u, 1));
    VERIFY_IS_FALSE(names(0x20C00500u, 1));
    VERIFY_IS_FALSE(names(0x40B00700u));
    VERIFY_IS_FALSE(names(0x40D00000u));
    VERIFY_IS_FALSE(names(0x40E00000u));
    VERIFY_IS_FALSE(names(0x40C00000u));
    VERIFY_IS_FALSE(names(0x40200000u));
    VERIFY_IS_FALSE(names(0x10F80000u, 1));
    VERIFY_IS_FALSE(names(0x30160000u));

    // A MIDI 2.0 message cut short names nothing.
    VERIFY_IS_FALSE(names(0x40903C00u, 1));

    // A note on with a pitch attribute has its pitch moved by the same distance.
    uint32_t pitched[2]{ 0x40903C03u, 0xC0007800u };
    SetMessageNoteNumber(pitched, 2, 65);
    VERIFY_ARE_EQUAL(0x40904103u, pitched[0]);
    VERIFY_ARE_EQUAL(uint32_t{ 65 }, (pitched[1] >> 9) & 0x7F);
    VERIFY_ARE_EQUAL(0xC000u, pitched[1] >> 16);

    // Anything else keeps its other bits.
    uint32_t bend[2]{ 0x40613C00u, 0x12345678u };
    SetMessageNoteNumber(bend, 2, 50);
    VERIFY_ARE_EQUAL(0x40613200u, bend[0]);
    VERIFY_ARE_EQUAL(0x12345678u, bend[1]);
}

void LiveTransposeTests::AChangeTakesEffectNowAtTheNextBeatOrAtTheNextBar()
{
    std::vector<MeterChange> const meter{ MeterChange{ 0, 4, 4 }, MeterChange{ Bar, 3, 4 } };

    VERIFY_ARE_EQUAL(int64_t{ 1000 }, TransposeTakesEffectAt(meter, 1000, TransposeTakesEffect::RightAway));

    VERIFY_ARE_EQUAL(Beat * 2, TransposeTakesEffectAt(meter, 1000, TransposeTakesEffect::NextBeat));
    VERIFY_ARE_EQUAL(Beat, TransposeTakesEffectAt(meter, Beat, TransposeTakesEffect::NextBeat));

    // Pressed during the first bar, it waits for the second; on a bar line, it's there.
    VERIFY_ARE_EQUAL(Bar, TransposeTakesEffectAt(meter, 1000, TransposeTakesEffect::NextBar));
    VERIFY_ARE_EQUAL(int64_t{ 0 }, TransposeTakesEffectAt(meter, 0, TransposeTakesEffect::NextBar));

    // The meter after the change: bars of three beats.
    VERIFY_ARE_EQUAL(Bar + Beat * 3, TransposeTakesEffectAt(meter, Bar + 10, TransposeTakesEffect::NextBar));
}

void LiveTransposeTests::StaysAndWhileHeld()
{
    LiveTransposeSettings stays{};
    TransposeKeyboard keyboard{};

    VERIFY_ARE_EQUAL(5, keyboard.Press(65, stays));
    VERIFY_IS_FALSE(keyboard.Release(65, stays).has_value());

    LiveTransposeSettings held{};
    held.WhileHeld = true;
    held.NoTransposeKey = 48;
    keyboard.Clear();

    VERIFY_ARE_EQUAL(7, keyboard.Press(55, held));
    VERIFY_ARE_EQUAL(4, keyboard.Press(52, held));

    // The newest key up: the one still held takes over. The other up: nothing changes.
    auto const back = keyboard.Release(52, held);
    VERIFY_IS_TRUE(back.has_value() && *back == 7);

    VERIFY_ARE_EQUAL(2, keyboard.Press(50, held));
    VERIFY_IS_FALSE(keyboard.Release(55, held).has_value());

    // The last key up goes back to no transpose.
    auto const none = keyboard.Release(50, held);
    VERIFY_IS_TRUE(none.has_value() && *none == 0);

    // A key that wasn't down changes nothing.
    VERIFY_IS_FALSE(keyboard.Release(60, held).has_value());
}

void LiveTransposeTests::TheSwitchesAreSavedInTheFile()
{
    auto sequence = testdata::SampleSequence();
    VERIFY_IS_FALSE(sequence.Tracks.empty());

    auto const plain = WriteSequenceJson(sequence);
    VERIFY_IS_TRUE(plain.find(L"\"transpose\": true") == std::wstring::npos);
    VERIFY_IS_TRUE(plain.find(L"liveTranspose") == std::wstring::npos);

    // A track's T, and the global button turned off.
    Track* first{ nullptr };

    for (auto& track : sequence.Tracks)
    {
        if (!track.IsFolder)
        {
            first = &track;
            break;
        }
    }

    VERIFY_IS_NOT_NULL(first);
    first->Transpose = true;
    sequence.LiveTranspose = false;

    auto const text = WriteSequenceJson(sequence);
    VERIFY_IS_TRUE(text.find(L"\"transpose\": true") != std::wstring::npos);
    VERIFY_IS_TRUE(text.find(L"\"liveTranspose\": false") != std::wstring::npos);

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, read).Succeeded());
    VERIFY_IS_FALSE(read.LiveTranspose);

    auto const found = FindTrack(read, first->Id);
    VERIFY_IS_NOT_NULL(found);
    VERIFY_IS_TRUE(found->Transpose);
    VERIFY_ARE_EQUAL(text, WriteSequenceJson(read));

    // An older file has neither: T is off and the button is on. A folder never has T.
    Sequence older{};
    VERIFY_IS_TRUE(ReadSequenceJson(plain, older).Succeeded());
    VERIFY_IS_TRUE(older.LiveTranspose);

    ForEachTrack(older, [](Track const& track, size_t)
    {
        VERIFY_IS_FALSE(track.Transpose);
        return true;
    });

    Sequence folder{};
    auto const withFolder = std::wstring{ L"{ \"fileVersion\": 1, \"tracks\": [ { \"id\": \"f-1\", \"kind\": \"folder\", \"name\": \"F\", \"transpose\": true, \"tracks\": [] } ] }" };
    VERIFY_IS_TRUE(ReadSequenceJson(withFolder, folder).Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 1 }, folder.Tracks.size());
    VERIFY_IS_FALSE(folder.Tracks[0].Transpose);
}

void LiveTransposeTests::NoteOffsMatchTheirNoteOnsAcrossChanges()
{
    // Long notes, so each change lands while one is sounding.
    Fixture f{};
    f.Engine.SetSequence(Snapshot(OneTrack({
        testdata::MakeNote(0, Beat * 3, 60),
        testdata::MakeNote(Beat, Beat * 3, 60),
        testdata::MakeNote(Beat * 2, Beat, 64),
        testdata::MakeNote(Beat * 3, Beat, 67),
    })));

    // Set while stopped, it's where Play starts.
    f.Engine.SetTransposeAmount(0, 2);
    VERIFY_ARE_EQUAL(2, f.Engine.TransposeAmount());
    f.Engine.Play(0);

    f.Now = At(Beat / 2);
    f.Engine.SetTransposeAmount(f.Now, 5);
    f.Engine.Sweep();
    VERIFY_ARE_EQUAL(5, f.Engine.TransposeAmount());

    f.Now = At(Beat * 3 / 2);
    f.Engine.SetTransposeAmount(f.Now, -3);
    f.Engine.Sweep();

    f.Now = At(Beat * 5 / 2);
    f.Engine.SetTransposeAmount(f.Now, 0);
    f.Engine.Sweep();

    f.Now = At(Bar * 2);
    f.Engine.Sweep();

    auto const sent = f.Output.All();
    std::vector<int32_t> const expected{ 62, 65, 61, 67 };
    VERIFY_IS_TRUE(expected == NotesStarted(sent));

    // Each end went to the number its start was sent as.
    VerifyEveryNoteEnded(sent);

    std::vector<int32_t> ends{};

    for (auto const& message : sent)
    {
        if (IsNoteOff(message))
        {
            ends.push_back(Number(message));
        }
    }

    std::sort(ends.begin(), ends.end());
    VERIFY_IS_TRUE((std::vector<int32_t>{ 61, 62, 65, 67 }) == ends);
}

void LiveTransposeTests::NoteOffsMatchAcrossTheLoopAndStop()
{
    // A note that runs past the loop's end, and one held when Stop comes.
    Fixture f{};
    f.Engine.SetSequence(Snapshot(OneTrack({ testdata::MakeNote(0, Bar * 2, 60) }, true, Bar * 2)));

    EngineSettings settings{};
    settings.LoopEnabled = true;
    settings.LoopStart = 0;
    settings.LoopEnd = Bar;
    f.Engine.SetSettings(settings);

    f.Engine.SetTransposeAmount(0, 5);
    f.Engine.Play(0);

    // Changed just before the loop goes round: the second pass starts at the new amount.
    f.Now = At(Bar - Beat / 2);
    f.Engine.SetTransposeAmount(f.Now, 3);
    f.Engine.Sweep();

    f.Now = At(Bar + Beat);
    f.Engine.Sweep();
    f.Engine.Stop();

    auto const sent = f.Output.All();
    VERIFY_IS_TRUE((std::vector<int32_t>{ 65, 63 }) == NotesStarted(sent));
    VerifyEveryNoteEnded(sent);
}

void LiveTransposeTests::PerNoteMessagesFollowTheirNote()
{
    auto sequence = OneTrack({ testdata::MakeNote(0, Bar, 60) });

    // A per-note pitch bend and a poly pressure half way through the note.
    sequence.Clips[0].Events = {
        testdata::MakeEvent(Beat * 2, 0x40603C00u, 0x90000000u),
        testdata::MakeEvent(Beat * 2, 0x40A03C00u, 0x80000000u),
    };

    Fixture f{};
    f.Engine.SetSequence(Snapshot(sequence));
    f.Engine.SetTransposeAmount(0, 5);
    f.Engine.Play(0);

    // A new amount while the note sounds doesn't move what follows it.
    f.Now = At(Beat);
    f.Engine.SetTransposeAmount(f.Now, -2);
    f.Engine.Sweep();

    f.Now = At(Bar * 2);
    f.Engine.Sweep();

    size_t followed{ 0 };

    for (auto const& message : f.Output.All())
    {
        auto const status = Status(message);

        if ((message.Words[0] >> 28) == 0x4 && (status == 0x6 || status == 0xA))
        {
            VERIFY_ARE_EQUAL(uint8_t{ 65 }, Number(message));
            ++followed;
        }
    }

    VERIFY_ARE_EQUAL(size_t{ 2 }, followed);
}

void LiveTransposeTests::OnlyTracksWithTOnAreMoved()
{
    auto sequence = OneTrack({ testdata::MakeNote(0, Beat, 60) });
    sequence.Clips.push_back(NotesClip(L"c-drums", { testdata::MakeNote(0, Beat, 36) }));
    sequence.Tracks.push_back(MakeTrack(L"t-drums", L"c-drums", false));

    VERIFY_IS_TRUE((std::vector<int32_t>{ 36, 67 }) == PlayedWith(sequence, 7));

    // The global button off: nothing moves.
    sequence.LiveTranspose = false;
    VERIFY_IS_TRUE((std::vector<int32_t>{ 36, 60 }) == PlayedWith(sequence, 7));

    // T turned off while a moved note sounds: its end still goes to the moved number.
    Fixture f{};
    f.Engine.SetSequence(Snapshot(OneTrack({ testdata::MakeNote(0, Bar, 60), testdata::MakeNote(Beat * 2, Beat, 62) })));
    f.Engine.SetTransposeAmount(0, 7);
    f.Engine.Play(0);
    f.Now = At(Beat);
    f.Engine.Sweep();

    auto changed = OneTrack({ testdata::MakeNote(0, Bar, 60), testdata::MakeNote(Beat * 2, Beat, 62) }, false);
    f.Engine.SetSequence(Snapshot(changed));
    f.Now = At(Bar * 2);
    f.Engine.Sweep();

    auto const sent = f.Output.All();
    VERIFY_IS_TRUE((std::vector<int32_t>{ 67, 62 }) == NotesStarted(sent));
    VerifyEveryNoteEnded(sent);
}

void LiveTransposeTests::StopGoesBackToNoTranspose()
{
    auto const sequence = OneTrack({ testdata::MakeNote(0, Beat, 60) });

    Fixture f{};
    f.Engine.SetSequence(Snapshot(sequence));
    f.Engine.SetTransposeAmount(0, 4);
    f.Engine.Play(0);
    VERIFY_ARE_EQUAL(4, f.Engine.TransposeAmount());

    f.Now = At(Beat * 2);
    f.Engine.Sweep();
    f.Engine.Stop();
    VERIFY_ARE_EQUAL(0, f.Engine.TransposeAmount());

    f.Now = At(Beat * 3);
    f.Engine.Play(0);
    f.Now = At(Beat * 6);
    f.Engine.Sweep();
    f.Engine.Stop();

    auto const sent = f.Output.All();
    VERIFY_IS_TRUE((std::vector<int32_t>{ 64, 60 }) == NotesStarted(sent));
    VerifyEveryNoteEnded(sent);
}

void LiveTransposeTests::ChordGeneratorsRevoiceInsteadOfShifting()
{
    // Block chords on a track with T on, reading C major from the Key and chords row.
    auto const song = [](uint8_t root)
    {
        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };
        sequence.Harmony = HarmonyTrack{};
        sequence.Harmony->Chords.push_back(ChordEvent{ 0, Bar * 2, root, ChordType::Major });

        Clip clip{};
        clip.Id = L"c-block";
        clip.Kind = ClipKind::Generator;
        clip.Length = Bar * 2;
        clip.Loop = false;
        clip.Seed = 7;
        clip.Generator = MakeBlockChordsGenerator();

        sequence.Clips = { clip };
        sequence.Tracks = { MakeTrack(L"t-block", L"c-block", true) };
        NormalizeSequence(sequence);
        return sequence;
    };

    auto const asWritten = PlayedWith(song(0), 0);
    VERIFY_IS_FALSE(asWritten.empty());

    // An octave up reads the same chord, so it plays as written rather than an octave higher.
    VERIFY_IS_TRUE(asWritten == PlayedWith(song(0), 12));

    // Up a fifth plays what a G chord on the row plays, voiced in its own range, and isn't moved again.
    VERIFY_IS_TRUE(PlayedWith(song(7), 0) == PlayedWith(song(0), 7));
}

void LiveTransposeTests::FollowKeyClipsAreMovedOnce()
{
    // Written in C major, following a song in D major: C plays as D, then moved up 5 to G.
    auto sequence = OneTrack({ testdata::MakeNote(0, Beat, 60) });
    sequence.Clips[0].FollowKey = true;
    sequence.Clips[0].WrittenRoot = 0;
    sequence.Clips[0].WrittenScale = ScaleKind::Major;
    sequence.Harmony = HarmonyTrack{};
    sequence.Harmony->Keys.push_back(KeyChange{ 0, 2, ScaleKind::Major });

    VERIFY_IS_TRUE((std::vector<int32_t>{ 62 }) == PlayedWith(sequence, 0));
    VERIFY_IS_TRUE((std::vector<int32_t>{ 67 }) == PlayedWith(sequence, 5));
}
