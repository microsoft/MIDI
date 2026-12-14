// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "KeepPlayedNotesTests.h"

#include "KeepPlayedNotes.h"
#include "PlaybackEngine.h"
#include "SequenceSerializer.h"

#include <array>
#include <cmath>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    // One bit per pitch class, C in bit 0.
    constexpr uint16_t CMajor = 0x0AB5;

    uint32_t Midi1(uint8_t status, uint8_t note, uint8_t velocity) noexcept
    {
        return 0x20000000u | (static_cast<uint32_t>(status) << 16) | (static_cast<uint32_t>(note) << 8) | velocity;
    }

    uint8_t NoteOf(uint32_t word0) noexcept
    {
        return static_cast<uint8_t>((word0 >> 8) & 0x7F);
    }

    // Keeps one MIDI 1.0 message and says where it went, or 255 when it isn't sent.
    uint8_t Keep(PlayedNoteKeeper& keeper, uint16_t mask, uint32_t word0)
    {
        std::array<uint32_t, 1> words{ word0 };
        return keeper.Keep(mask, words.data(), 1) ? NoteOf(words[0]) : uint8_t{ 255 };
    }

    class Silent final : public IEngineOutput
    {
    public:
        void Send(EndpointRef const&, uint64_t, uint32_t const*, uint8_t) noexcept override
        {
        }
    };
}

void KeepPlayedNotesTests::ANoteGoesToTheNearestNoteAndTiesGoUp()
{
    // C♯ is as far from C as from D, and F♯ from F as from G: both go up.
    VERIFY_ARE_EQUAL(uint8_t{ 62 }, KeepNoteIn(61, CMajor));
    VERIFY_ARE_EQUAL(uint8_t{ 67 }, KeepNoteIn(66, CMajor));
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, KeepNoteIn(64, CMajor));

    // In C E G, F is nearer E, and A is nearer G.
    constexpr uint16_t CTriad = (1 << 0) | (1 << 4) | (1 << 7);
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, KeepNoteIn(65, CTriad));
    VERIFY_ARE_EQUAL(uint8_t{ 67 }, KeepNoteIn(69, CTriad));

    // Nothing to keep it in.
    VERIFY_ARE_EQUAL(uint8_t{ 61 }, KeepNoteIn(61, 0));
    VERIFY_ARE_EQUAL(uint16_t{ 0 }, KeepNotesMask(KeepNotesIn::Off, KeepNotesHarmony{ KeyChange{ 0, 0, ScaleKind::Major }, std::nullopt }));
    VERIFY_ARE_EQUAL(uint16_t{ 0 }, KeepNotesMask(KeepNotesIn::Key, KeepNotesHarmony{}));
    VERIFY_ARE_EQUAL(CMajor, KeepNotesMask(KeepNotesIn::Key, KeepNotesHarmony{ KeyChange{ 0, 0, ScaleKind::Major }, std::nullopt }));

    // The chord with no chord playing keeps notes in the key.
    VERIFY_ARE_EQUAL(CMajor, KeepNotesMask(KeepNotesIn::Chord, KeepNotesHarmony{ KeyChange{ 0, 0, ScaleKind::Major }, std::nullopt }));
}

void KeepPlayedNotesTests::ANoteAtTheEdgeStaysInRange()
{
    // G 127 in A alone: the A above is past 127, so it's the A below.
    VERIFY_ARE_EQUAL(uint8_t{ 117 }, KeepNoteIn(127, 1 << 9));

    // C 0 in B alone: the B below is under 0, so it's the B above.
    VERIFY_ARE_EQUAL(uint8_t{ 11 }, KeepNoteIn(0, 1 << 11));

    // G 127 in F♯ major: G♯ 128 doesn't exist, so it's F♯ 126 rather than a tie going up.
    auto const fSharp = KeepNotesMask(KeepNotesIn::Key, KeepNotesHarmony{ KeyChange{ 0, 6, ScaleKind::Major }, std::nullopt });
    VERIFY_ARE_EQUAL(uint8_t{ 126 }, KeepNoteIn(127, fSharp));
}

void KeepPlayedNotesTests::TheChordCountsItsSlashBass()
{
    KeepNotesHarmony harmony{};
    harmony.Key = KeyChange{ 0, 0, ScaleKind::Major };
    harmony.Chord = ChordEvent{ 0, Bar, 0, ChordType::Major, uint8_t{ 6 } };

    // C/F♯: F is as far from E as from the bass F♯, so it goes up to F♯.
    auto const mask = KeepNotesMask(KeepNotesIn::Chord, harmony);
    VERIFY_ARE_EQUAL(uint8_t{ 66 }, KeepNoteIn(65, mask));

    // Plain C: F goes down to E.
    harmony.Chord->Bass.reset();
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, KeepNoteIn(65, KeepNotesMask(KeepNotesIn::Chord, harmony)));
}

void KeepPlayedNotesTests::TheNoteOffFollowsTheNoteOnWhenTheKeyChanges()
{
    PlayedNoteKeeper keeper{};
    constexpr uint16_t DFlatMajor = (1 << 1) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 8) | (1 << 10) | (1 << 0);

    // C♯ in C major goes to D. The key changes to D♭ major, where C♯ is in the key, while it's
    // held: its pressure and its note off still go to D.
    VERIFY_ARE_EQUAL(uint8_t{ 62 }, Keep(keeper, CMajor, Midi1(0x90, 61, 100)));
    VERIFY_ARE_EQUAL(uint8_t{ 62 }, Keep(keeper, DFlatMajor, Midi1(0xA0, 61, 50)));
    VERIFY_ARE_EQUAL(uint8_t{ 62 }, Keep(keeper, DFlatMajor, Midi1(0x80, 61, 0)));
    VERIFY_IS_FALSE(keeper.HasHeldKeys());

    // Played again, it's in the key now. A note on at velocity 0 lets it go.
    VERIFY_ARE_EQUAL(uint8_t{ 61 }, Keep(keeper, DFlatMajor, Midi1(0x90, 61, 100)));
    VERIFY_ARE_EQUAL(uint8_t{ 61 }, Keep(keeper, CMajor, Midi1(0x90, 61, 0)));

    // MIDI 2.0: the note on, a per-note controller and the note off, on group 2 channel 3.
    std::array<uint32_t, 2> on{ 0x42933D00u, 0x80000000u };
    VERIFY_IS_TRUE(keeper.Keep(CMajor, on.data(), 2));
    VERIFY_ARE_EQUAL(uint8_t{ 62 }, NoteOf(on[0]));
    VERIFY_ARE_EQUAL(0x42930000u, on[0] & 0xFFFF00FFu);

    std::array<uint32_t, 2> controller{ 0x42033D01u, 0x12345678u };
    VERIFY_IS_TRUE(keeper.Keep(DFlatMajor, controller.data(), 2));
    VERIFY_ARE_EQUAL(uint8_t{ 62 }, NoteOf(controller[0]));
    VERIFY_ARE_EQUAL(0x12345678u, controller[1]);

    std::array<uint32_t, 2> off{ 0x42833D00u, 0x00000000u };
    VERIFY_IS_TRUE(keeper.Keep(DFlatMajor, off.data(), 2));
    VERIFY_ARE_EQUAL(uint8_t{ 62 }, NoteOf(off[0]));

    // The same key on another channel is another key.
    VERIFY_ARE_EQUAL(uint8_t{ 62 }, Keep(keeper, CMajor, Midi1(0x91, 61, 100)));
    VERIFY_ARE_EQUAL(uint8_t{ 61 }, Keep(keeper, CMajor, Midi1(0x80, 61, 0)));
    VERIFY_ARE_EQUAL(uint8_t{ 62 }, Keep(keeper, CMajor, Midi1(0x81, 61, 0)));

    // Controllers aren't notes.
    VERIFY_ARE_EQUAL(uint8_t{ 61 }, Keep(keeper, CMajor, Midi1(0xB0, 61, 0)));
}

void KeepPlayedNotesTests::TwoKeysOnOneNoteEndItOnce()
{
    PlayedNoteKeeper keeper{};
    constexpr uint16_t CTriad = (1 << 0) | (1 << 4) | (1 << 7);

    // F and E both go to E. Letting F go first sends nothing, so E keeps sounding while its key
    // is down; letting E go ends it.
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, Keep(keeper, CTriad, Midi1(0x90, 65, 100)));
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, Keep(keeper, CTriad, Midi1(0x90, 64, 100)));
    VERIFY_ARE_EQUAL(uint8_t{ 255 }, Keep(keeper, CTriad, Midi1(0x80, 65, 0)));
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, Keep(keeper, CTriad, Midi1(0x80, 64, 0)));
    VERIFY_IS_FALSE(keeper.HasHeldKeys());

    // A second note on for a key that's down keeps its note, so one note off ends it.
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, Keep(keeper, CTriad, Midi1(0x90, 65, 100)));
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, Keep(keeper, (1 << 5), Midi1(0x90, 65, 100)));
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, Keep(keeper, (1 << 5), Midi1(0x80, 65, 0)));
    VERIFY_IS_FALSE(keeper.HasHeldKeys());
}

void KeepPlayedNotesTests::TurningItOffStillEndsHeldNotes()
{
    PlayedNoteKeepers keepers{};
    PlayedHarmony harmony{};
    harmony.Written.Key = KeyChange{ 0, 0, ScaleKind::Major };
    harmony.Moved.Key = KeyChange{ 0, 5, ScaleKind::Major };

    // With T on, a note is kept in the key as live transpose moved it: in F major, B is as far from B♭ as from C, so it goes up to C. With T off, it stays in C major.
    std::array<uint32_t, 1> on{ Midi1(0x90, 71, 100) };
    VERIFY_IS_TRUE(KeepPlayedNote(keepers, L"t1", KeepNotesIn::Key, true, &harmony, on.data(), 1));
    VERIFY_ARE_EQUAL(uint8_t{ 72 }, NoteOf(on[0]));

    std::array<uint32_t, 1> written{ Midi1(0x90, 70, 100) };
    VERIFY_IS_TRUE(KeepPlayedNote(keepers, L"t2", KeepNotesIn::Key, false, &harmony, written.data(), 1));
    VERIFY_ARE_EQUAL(uint8_t{ 71 }, NoteOf(written[0]));

    // Turned off while the key is down: the note off still goes to the note it went to, and then
    // the track has nothing kept.
    std::array<uint32_t, 1> off{ Midi1(0x80, 71, 0) };
    VERIFY_IS_TRUE(KeepPlayedNote(keepers, L"t1", KeepNotesIn::Off, true, nullptr, off.data(), 1));
    VERIFY_ARE_EQUAL(uint8_t{ 72 }, NoteOf(off[0]));
    VERIFY_IS_FALSE(keepers.contains(L"t1"));

    // Off from the start leaves notes alone and keeps nothing.
    std::array<uint32_t, 1> plain{ Midi1(0x90, 61, 100) };
    VERIFY_IS_TRUE(KeepPlayedNote(keepers, L"t3", KeepNotesIn::Off, false, &harmony, plain.data(), 1));
    VERIFY_ARE_EQUAL(uint8_t{ 61 }, NoteOf(plain[0]));
    VERIFY_IS_FALSE(keepers.contains(L"t3"));
}

void KeepPlayedNotesTests::KeepNotesIsSavedInTheFile()
{
    Sequence sequence{};

    for (auto const& [id, keep] : { std::pair{ L"t1", KeepNotesIn::Key }, std::pair{ L"t2", KeepNotesIn::Chord }, std::pair{ L"t3", KeepNotesIn::Off } })
    {
        Track track{};
        track.Id = id;
        track.Name = id;
        track.Source.Endpoint = EndpointRef{ L"Keys", L"" };
        track.Source.KeepNotes = keep;
        sequence.Tracks.push_back(track);
    }

    auto const json = WriteSequenceJson(sequence);
    VERIFY_IS_TRUE(json.find(L"\"keepNotesIn\": \"key\"") != std::wstring::npos);
    VERIFY_IS_TRUE(json.find(L"\"keepNotesIn\": \"chord\"") != std::wstring::npos);

    // Left out when it's off.
    auto const first = json.find(L"\"keepNotesIn\"");
    auto const second = json.find(L"\"keepNotesIn\"", first + 1);
    VERIFY_IS_TRUE(second != std::wstring::npos);
    VERIFY_IS_TRUE(json.find(L"\"keepNotesIn\"", second + 1) == std::wstring::npos);

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(json, read).Succeeded());
    VERIFY_IS_TRUE(KeepNotesIn::Key == read.Tracks[0].Source.KeepNotes);
    VERIFY_IS_TRUE(KeepNotesIn::Chord == read.Tracks[1].Source.KeepNotes);
    VERIFY_IS_TRUE(KeepNotesIn::Off == read.Tracks[2].Source.KeepNotes);

    // A value this version doesn't know plays notes as played.
    auto hostile = json;
    auto const at = hostile.find(L"\"chord\"");
    hostile.replace(at, 7, L"\"scale\"");

    Sequence unknown{};
    VERIFY_IS_TRUE(ReadSequenceJson(hostile, unknown).Succeeded());
    VERIFY_IS_TRUE(KeepNotesIn::Off == unknown.Tracks[1].Source.KeepNotes);
}

void KeepPlayedNotesTests::TheEngineSaysWhichKeyAndChordANoteLandsIn()
{
    Sequence sequence{};
    sequence.Tempo = { TempoPoint{ 0, 120.0, false } };
    sequence.Harmony = HarmonyTrack{};
    sequence.Harmony->Keys = { KeyChange{ 0, 0, ScaleKind::Major } };
    sequence.Harmony->Chords = { ChordEvent{ 0, Bar, 0, ChordType::Major }, ChordEvent{ Bar, Bar, 7, ChordType::Major } };

    Track track{};
    track.Id = L"t1";
    track.Name = L"Keys";
    track.Timeline = { Placement{ L"c1", 0, 0 } };
    sequence.Tracks = { track };

    // Four bars of nothing, so the song is long enough to play into its second bar.
    Clip clip{};
    clip.Id = L"c1";
    clip.Length = Bar * 4;
    clip.Loop = false;
    sequence.Clips = { clip };
    NormalizeSequence(sequence);

    uint64_t now{ 1000000 };
    Silent output{};
    PlaybackEngine engine{ output, EngineClock{ [&now]() { return now; }, 1000000 } };
    engine.SetSequence(std::make_shared<Sequence const>(sequence));

    // Stopped: where the next Play starts.
    auto stopped = engine.PlayedHarmonyAt(0);
    VERIFY_IS_TRUE(stopped.Written.Key.has_value() && stopped.Written.Key->Root == 0);
    VERIFY_IS_TRUE(stopped.Written.Chord.has_value() && stopped.Written.Chord->Root == 0);

    // Playing, in the second bar: G.
    engine.Play(0);
    now += 2600000;
    auto playing = engine.PlayedHarmonyAt(now);
    VERIFY_IS_TRUE(playing.Written.Chord.has_value() && playing.Written.Chord->Root == 7);
    VERIFY_IS_TRUE(playing.Moved.Chord.has_value() && playing.Moved.Chord->Root == 7);

    // A chord held on the keyboard replaces the row's, from where it takes effect: past what the
    // engine has already handed over.
    engine.SetLiveChord(now, KeyboardChord{ 2, ChordType::Minor, std::nullopt }, true);
    now += 100000;
    auto held = engine.PlayedHarmonyAt(now);
    VERIFY_IS_TRUE(held.Written.Chord.has_value() && held.Written.Chord->Root == 2 && held.Written.Chord->Type == ChordType::Minor);

    engine.Stop();
}
