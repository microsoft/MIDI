// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MuteGroupsTests.h"

#include "MuteGroups.h"
#include "PlaybackEngine.h"
#include "RemoteControl.h"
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
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    constexpr uint64_t PlayPressedAt = 1000000;
    constexpr uint64_t MusicStartsAt = PlayPressedAt + 20000;

    uint64_t At(int64_t tick)
    {
        return MusicStartsAt + static_cast<uint64_t>(std::llround(static_cast<double>(tick) * 500000.0 / TicksPerQuarterNote));
    }

    struct Sent
    {
        uint64_t Timestamp{ 0 };
        uint32_t Word0{ 0 };
    };

    class Recorder final : public IEngineOutput
    {
    public:
        void Send(EndpointRef const&, uint64_t timestamp, uint32_t const* words, uint8_t wordCount) noexcept override
        {
            try
            {
                if (wordCount > 0)
                {
                    std::scoped_lock guard{ m_lock };
                    m_sent.push_back(Sent{ timestamp, words[0] });
                }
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

    bool IsNote(Sent const& message, uint32_t status) noexcept
    {
        return (message.Word0 >> 28) == 0x4 && ((message.Word0 >> 20) & 0x0F) == status;
    }

    uint32_t NoteNumber(Sent const& message) noexcept
    {
        return (message.Word0 >> 8) & 0x7F;
    }

    bool StartsAt(std::vector<Sent> const& sent, uint32_t number, uint64_t timestamp)
    {
        return std::any_of(sent.begin(), sent.end(), [&](Sent const& message)
        {
            return IsNote(message, 0x9) && NoteNumber(message) == number && message.Timestamp == timestamp;
        });
    }

    uint32_t Midi1(uint8_t group, uint8_t status, uint8_t channel, uint8_t data1, uint8_t data2)
    {
        return 0x20000000u | (static_cast<uint32_t>(group) << 24) | (static_cast<uint32_t>(status) << 20) |
            (static_cast<uint32_t>(channel) << 16) | (static_cast<uint32_t>(data1) << 8) | data2;
    }

    Track MakeTrack(std::wstring const& id, uint8_t group, bool muted)
    {
        Track track{};
        track.Id = id;
        track.Name = id;
        track.MuteGroup = group;
        track.Muted = muted;
        return track;
    }

    // Two tracks in group A that take turns, a third in no group: "t-a" plays note 60 and is on,
    // "t-b" plays 72 and is muted. Each plays a two-beat note at the top of each half bar.
    Sequence TakingTurns()
    {
        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };

        for (uint8_t number : { uint8_t{ 60 }, uint8_t{ 72 } })
        {
            Clip clip{};
            clip.Id = L"c-" + std::to_wstring(number);
            clip.Length = Bar;
            clip.Loop = true;

            for (int64_t half = 0; half < 2; ++half)
            {
                Note note{};
                note.Tick = half * Beat * 2;
                note.Length = Beat * 2 - Beat / 4;
                note.Number = number;
                note.Velocity = 40000;
                clip.Notes.push_back(note);
            }

            sequence.Clips.push_back(clip);
        }

        auto a = MakeTrack(L"t-a", 1, false);
        a.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
        a.Timeline = { Placement{ L"c-60", 0, Bar * 8 } };

        auto b = MakeTrack(L"t-b", 1, true);
        b.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
        b.Destination.Channel = 1;
        b.Timeline = { Placement{ L"c-72", 0, Bar * 8 } };

        sequence.Tracks = { a, b };
        NormalizeSequence(sequence);
        return sequence;
    }
}

void MuteGroupsTests::UnmutingATrackInAGroupMutesTheRest()
{
    auto folder = MakeTrack(L"f-loops", 0, false);
    folder.IsFolder = true;
    folder.Children = { MakeTrack(L"t-loop1", 1, false), MakeTrack(L"t-loop2", 1, true) };

    Sequence sequence{};
    sequence.Tracks = { MakeTrack(L"t-drums", 1, true), folder, MakeTrack(L"t-bass", 2, false), MakeTrack(L"t-keys", 0, false) };

    // Unmuting a grouped track mutes the rest of its group, inside folders too, and nothing else.
    VERIFY_IS_TRUE(SetTrackMuted(sequence, L"t-drums", false));
    VERIFY_IS_FALSE(FindTrack(sequence, L"t-drums")->Muted);
    VERIFY_IS_TRUE(FindTrack(sequence, L"t-loop1")->Muted);
    VERIFY_IS_TRUE(FindTrack(sequence, L"t-loop2")->Muted);
    VERIFY_IS_FALSE(FindTrack(sequence, L"t-bass")->Muted);
    VERIFY_IS_FALSE(FindTrack(sequence, L"t-keys")->Muted);
    VERIFY_IS_FALSE(FindTrack(sequence, L"f-loops")->Muted);

    // Muting one leaves the others alone, and a track in no group never mutes anything.
    VERIFY_IS_TRUE(SetTrackMuted(sequence, L"t-drums", true));
    VERIFY_IS_TRUE(SetTrackMuted(sequence, L"t-keys", true));
    VERIFY_IS_TRUE(SetTrackMuted(sequence, L"t-keys", false));
    VERIFY_IS_FALSE(FindTrack(sequence, L"t-bass")->Muted);
    VERIFY_IS_TRUE(FindTrack(sequence, L"t-loop1")->Muted);

    VERIFY_IS_FALSE(SetTrackMuted(sequence, L"t-missing", false));

    VERIFY_ARE_EQUAL(std::wstring{ L"A" }, MuteGroupLetter(1));
    VERIFY_ARE_EQUAL(std::wstring{ L"H" }, MuteGroupLetter(8));
    VERIFY_IS_TRUE(MuteGroupLetter(9).empty());
    VERIFY_ARE_EQUAL(uint8_t{ 8 }, MuteGroupFromLetter(L"h"));
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, MuteGroupFromLetter(L"I"));
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, MuteGroupFromLetter(L"AB"));
}

void MuteGroupsTests::HeldSwitchesFlipOnlyWhileHeld()
{
    Sequence sequence{};
    auto soloed = MakeTrack(L"t-pad", 0, false);
    soloed.Soloed = true;
    sequence.Tracks = { MakeTrack(L"t-a", 1, false), MakeTrack(L"t-b", 1, true), MakeTrack(L"t-c", 1, true), soloed };

    HeldSwitches mutes{};
    HeldSwitches solos{};
    VERIFY_IS_TRUE(HeldMuteSolo(sequence, mutes, solos).empty());

    // Holding a muted track's M plays it and quiets the rest of its group, while held.
    VERIFY_IS_TRUE(mutes.Press(L"t-b", MomentarySource::Header));
    auto held = HeldMuteSolo(sequence, mutes, solos);
    VERIFY_ARE_EQUAL(size_t{ 1 + 1 }, held.size());
    VERIFY_IS_TRUE((held[L"t-b"] == MuteSoloShown{ false, false }));
    VERIFY_IS_TRUE((held[L"t-a"] == MuteSoloShown{ true, false }));

    // Two held in one group both play.
    VERIFY_IS_TRUE(mutes.Press(L"t-c", MomentarySource::Remote));
    held = HeldMuteSolo(sequence, mutes, solos);
    VERIFY_IS_FALSE(held[L"t-c"].Muted);
    VERIFY_IS_FALSE(held[L"t-b"].Muted);
    VERIFY_IS_TRUE(held[L"t-a"].Muted);

    // Held from two places, it's let go when both let go.
    VERIFY_IS_FALSE(mutes.Press(L"t-b", MomentarySource::Remote));
    VERIFY_IS_FALSE(mutes.Release(L"t-b", MomentarySource::Header));
    VERIFY_IS_TRUE(mutes.IsHeld(L"t-b"));
    VERIFY_IS_TRUE(mutes.ReleaseAll(MomentarySource::Remote));
    VERIFY_IS_TRUE(mutes.Empty());

    // A held solo flips the track's solo; a held mute on a track that's playing mutes it.
    VERIFY_IS_TRUE(solos.Press(L"t-pad", MomentarySource::Mixer));
    VERIFY_IS_TRUE(mutes.Press(L"t-a", MomentarySource::Mixer));
    held = HeldMuteSolo(sequence, mutes, solos);
    VERIFY_IS_TRUE((held[L"t-pad"] == MuteSoloShown{ false, false }));
    VERIFY_IS_TRUE((held[L"t-a"] == MuteSoloShown{ true, false }));
    VERIFY_IS_FALSE(held.contains(L"t-b"));

    // Applied to a copy, the saved sequence is unchanged.
    auto playable = sequence;
    ApplyMuteSolo(playable.Tracks, held);
    VERIFY_IS_TRUE(FindTrack(playable, L"t-a")->Muted);
    VERIFY_IS_FALSE(FindTrack(playable, L"t-pad")->Soloed);
    VERIFY_IS_FALSE(FindTrack(sequence, L"t-a")->Muted);

    // Letting go of something not held changes nothing.
    VERIFY_IS_FALSE(solos.Release(L"t-a", MomentarySource::Mixer));
}

void MuteGroupsTests::AShortPressClicksAndALongOneHolds()
{
    MomentaryPress press{};

    // A quick press is a click.
    press.Press(1000);
    VERIFY_IS_FALSE(press.HoldIfDue(1000 + MomentaryHoldMilliseconds - 1));
    VERIFY_ARE_EQUAL(uint64_t{ 1 }, press.MillisecondsUntilHold(1000 + MomentaryHoldMilliseconds - 1));
    VERIFY_IS_TRUE(press.Release() == PressEnd::Click);
    VERIFY_IS_FALSE(press.IsDown());

    // A long one holds once, and letting go ends the hold without a click.
    press.Press(2000);
    VERIFY_IS_TRUE(press.HoldIfDue(2000 + MomentaryHoldMilliseconds));
    VERIFY_IS_FALSE(press.HoldIfDue(2000 + MomentaryHoldMilliseconds * 2));
    VERIFY_IS_TRUE(press.IsHeld());
    VERIFY_IS_TRUE(press.Release() == PressEnd::LetGo);
    VERIFY_IS_TRUE(press.Release() == PressEnd::Nothing);

    // With nothing pressed, nothing is due.
    VERIFY_IS_FALSE(press.HoldIfDue(10000));

    // Focus leaving or the button going away: a hold is let go, a short press doesn't click.
    press.Press(3000);
    VERIFY_IS_TRUE(press.Cancel() == PressEnd::Nothing);
    press.Press(4000);
    VERIFY_IS_TRUE(press.HoldIfDue(4000 + MomentaryHoldMilliseconds));
    VERIFY_IS_TRUE(press.Cancel() == PressEnd::LetGo);
    VERIFY_IS_FALSE(press.IsHeld());
}

void MuteGroupsTests::MuteGroupIsSavedInTheFile()
{
    auto sequence = TakingTurns();
    sequence.Tracks[0].MuteGroup = 3;
    sequence.Tracks[1].MuteGroup = 0;

    auto const json = WriteSequenceJson(sequence);
    auto const first = json.find(L"\"muteGroup\"");
    VERIFY_IS_TRUE(first != std::wstring::npos);
    VERIFY_IS_TRUE(json.find(L"\"muteGroup\"", first + 1) == std::wstring::npos);

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(json, read).Succeeded());
    VERIFY_ARE_EQUAL(uint8_t{ 3 }, read.Tracks[0].MuteGroup);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, read.Tracks[1].MuteGroup);

    // A letter this version doesn't know, or a number, is no group.
    auto hostile = json;
    auto const at = hostile.find(L"\"C\"");
    VERIFY_IS_TRUE(at != std::wstring::npos);
    hostile.replace(at, 3, L"\"Z\"");

    Sequence clamped{};
    VERIFY_IS_TRUE(ReadSequenceJson(hostile, clamped).Succeeded());
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, clamped.Tracks[0].MuteGroup);

    hostile.replace(at, 3, L"7  ");
    VERIFY_IS_TRUE(ReadSequenceJson(hostile, clamped).Succeeded());
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, clamped.Tracks[0].MuteGroup);
}

void MuteGroupsTests::AHeldMuteEndsEveryNoteItStarted()
{
    auto const sequence = TakingTurns();

    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    f.Engine.Play(0);

    // Hold t-b's M part way through a note of t-a's: t-b plays, and t-a is quiet while it's held.
    RunUntil(f, At(Bar + Beat));

    HeldSwitches mutes{};
    mutes.Press(L"t-b", MomentarySource::Header);
    auto playable = sequence;
    ApplyMuteSolo(playable.Tracks, HeldMuteSolo(sequence, mutes, HeldSwitches{}));
    f.Engine.SetSequence(std::make_shared<Sequence const>(playable));

    // Let go part way through a note of t-b's.
    RunUntil(f, At(Bar * 3 + Beat));
    mutes.Release(L"t-b", MomentarySource::Header);
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));

    RunUntil(f, At(Bar * 5 + Beat));
    f.Engine.Stop();

    auto sent = f.Output.All();

    VERIFY_IS_TRUE(StartsAt(sent, 60, At(0)));
    VERIFY_IS_FALSE(StartsAt(sent, 72, At(0)));
    VERIFY_IS_TRUE(StartsAt(sent, 72, At(Bar * 2)));
    VERIFY_IS_FALSE(StartsAt(sent, 60, At(Bar * 2)));
    VERIFY_IS_TRUE(StartsAt(sent, 60, At(Bar * 4)));
    VERIFY_IS_FALSE(StartsAt(sent, 72, At(Bar * 4)));

    // In time order, ends first at a time: every end before Stop ends a note that's sounding, and
    // after Stop nothing sounds. Stop may end a note more than once, to be sure.
    auto const stoppedAt = f.Now;

    for (auto& message : sent)
    {
        if (message.Timestamp == 0)
        {
            message.Timestamp = stoppedAt;
        }
    }

    std::stable_sort(sent.begin(), sent.end(), [](Sent const& a, Sent const& b)
    {
        if (a.Timestamp != b.Timestamp)
        {
            return a.Timestamp < b.Timestamp;
        }

        return IsNote(a, 0x8) && !IsNote(b, 0x8);
    });

    std::map<uint32_t, int32_t> open{};

    for (auto const& message : sent)
    {
        auto const key = message.Word0 & 0x0F0F7F00u;

        if (IsNote(message, 0x9))
        {
            VERIFY_IS_TRUE(message.Timestamp < stoppedAt);
            ++open[key];
        }
        else if (IsNote(message, 0x8))
        {
            if (message.Timestamp < stoppedAt)
            {
                VERIFY_IS_TRUE(open[key] > 0);
            }

            open[key] = std::max(0, open[key] - 1);
        }
    }

    for (auto const& [key, count] : open)
    {
        VERIFY_ARE_EQUAL(0, count);
    }
}

void MuteGroupsTests::RemoteControllersHoldMuteAndSolo()
{
    // Controller 26 on track 3's channel holds its mute; below 64 lets go. 27 is solo.
    uint32_t const hold[1]{ Midi1(0, 0xB, 2, RemoteControllerMomentaryMute, 127) };
    auto command = ParseRemoteMessage(hold, 1);
    VERIFY_IS_TRUE(command.has_value());
    VERIFY_IS_TRUE(command->Action == RemoteAction::MomentaryMute);
    VERIFY_ARE_EQUAL(size_t{ 2 }, command->Track);
    VERIFY_IS_TRUE(command->On);

    uint32_t const letGo[1]{ Midi1(0, 0xB, 2, RemoteControllerMomentarySolo, 0) };
    command = ParseRemoteMessage(letGo, 1);
    VERIFY_IS_TRUE(command.has_value());
    VERIFY_IS_TRUE(command->Action == RemoteAction::MomentarySolo);
    VERIFY_IS_FALSE(command->On);

    // 24 on a track's channel is still Freeze, and 25 there does nothing.
    uint32_t const freeze[1]{ Midi1(0, 0xB, 2, RemoteControllerFreeze, 127) };
    VERIFY_IS_TRUE(ParseRemoteMessage(freeze, 1)->Action == RemoteAction::Freeze);
    uint32_t const free[1]{ Midi1(0, 0xB, 2, 25, 127) };
    VERIFY_IS_FALSE(ParseRemoteMessage(free, 1).has_value());

    // The surface sees 26 lit while the mute is held, and only the change after that.
    RemoteState before{};
    before.SlotsLit = { {} };
    before.MuteHeld = { false };
    before.SoloHeld = { false };

    auto now = before;
    now.MuteHeld = { true };

    auto const changes = RemoteFeedback(&before, now);
    VERIFY_ARE_EQUAL(size_t{ 1 }, changes.size());
    VERIFY_ARE_EQUAL(Midi1(0, 0xB, 0, RemoteControllerMomentaryMute, 127), changes[0]);
}
