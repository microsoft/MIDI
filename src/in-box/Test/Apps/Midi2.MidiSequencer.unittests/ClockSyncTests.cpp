// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ClockSyncTests.h"

#include "ClockSync.h"

#include <string>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    EndpointRef Device(std::wstring const& id)
    {
        return EndpointRef{ L"Device " + id, id };
    }

    FollowClockSetting SavedFollow()
    {
        FollowClockSetting saved{};
        saved.Enabled = false;
        saved.EndpointId = L"saved-device";
        saved.EndpointName = L"Saved device";
        saved.Group = 2;
        return saved;
    }

    TimeCodeSetting SavedTimeCode()
    {
        TimeCodeSetting saved{};
        saved.Enabled = true;
        saved.EndpointId = L"saved-device";
        saved.EndpointName = L"Saved device";
        saved.Group = 1;
        saved.Rate = 1;
        saved.Start = L"01:00:00:00";
        return saved;
    }

    void VerifySameFollow(FollowClockSetting const& expected, FollowClockSetting const& actual)
    {
        VERIFY_ARE_EQUAL(expected.Enabled, actual.Enabled);
        VERIFY_ARE_EQUAL(expected.EndpointId, actual.EndpointId);
        VERIFY_ARE_EQUAL(expected.EndpointName, actual.EndpointName);
        VERIFY_ARE_EQUAL(expected.Group, actual.Group);
    }

    void VerifySameTimeCode(TimeCodeSetting const& expected, TimeCodeSetting const& actual)
    {
        VERIFY_ARE_EQUAL(expected.Enabled, actual.Enabled);
        VERIFY_ARE_EQUAL(expected.EndpointId, actual.EndpointId);
        VERIFY_ARE_EQUAL(expected.EndpointName, actual.EndpointName);
        VERIFY_ARE_EQUAL(expected.Group, actual.Group);
        VERIFY_ARE_EQUAL(expected.Rate, actual.Rate);
        VERIFY_ARE_EQUAL(expected.Start, actual.Start);
    }
}

void ClockSyncTests::FollowingAnotherDeviceNeedsADevice()
{
    FollowClockChoice choice{};
    choice.FromDevice = true;

    auto const result = ResolveFollowClock(SavedFollow(), choice);

    VERIFY_IS_NOT_NULL(result.Problem);
    VERIFY_ARE_EQUAL(std::wstring{ L"FollowNoDevice" }, std::wstring{ result.Problem });
    VerifySameFollow(SavedFollow(), result.Kept);
}

void ClockSyncTests::TheSequencesOwnTempoKeepsTheChosenDevice()
{
    // Nothing chosen: the saved device stays, ready to follow again.
    FollowClockChoice nothing{};
    auto const unchanged = ResolveFollowClock(SavedFollow(), nothing);

    VERIFY_IS_NULL(unchanged.Problem);
    VerifySameFollow(SavedFollow(), unchanged.Kept);

    // A device chosen while the sequence keeps its own tempo is kept for next time.
    auto saved = SavedFollow();
    saved.Enabled = true;

    FollowClockChoice chosen{};
    chosen.Device = Device(L"other-device");
    chosen.Group = 5;

    auto const result = ResolveFollowClock(saved, chosen);

    VERIFY_IS_NULL(result.Problem);
    VERIFY_IS_FALSE(result.Kept.Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ L"other-device" }, result.Kept.EndpointId);
    VERIFY_ARE_EQUAL(uint8_t{ 5 }, result.Kept.Group);
}

void ClockSyncTests::FollowingKeepsTheChosenDeviceAndGroup()
{
    FollowClockChoice choice{};
    choice.FromDevice = true;
    choice.Device = Device(L"drum-machine");
    choice.Group = 9;

    auto const result = ResolveFollowClock(SavedFollow(), choice);

    VERIFY_IS_NULL(result.Problem);
    VERIFY_IS_TRUE(result.Kept.Enabled);
    VERIFY_IS_TRUE(result.Kept.IsOn());
    VERIFY_ARE_EQUAL(std::wstring{ L"drum-machine" }, result.Kept.EndpointId);
    VERIFY_ARE_EQUAL(std::wstring{ L"Device drum-machine" }, result.Kept.EndpointName);
    VERIFY_ARE_EQUAL(uint8_t{ 9 }, result.Kept.Group);
}

void ClockSyncTests::FollowingKeepsWhatHappensWhenTheClockStops()
{
    FollowClockChoice choice{};
    choice.FromDevice = true;
    choice.Device = Device(L"drum-machine");
    choice.KeepPlayingWhenLost = true;

    auto const keepPlaying = ResolveFollowClock(SavedFollow(), choice);
    VERIFY_IS_NULL(keepPlaying.Problem);
    VERIFY_IS_TRUE(keepPlaying.Kept.KeepPlayingWhenLost);

    // Choosing Stop again is kept too, and so is the choice with following turned off.
    choice.KeepPlayingWhenLost = false;
    VERIFY_IS_FALSE(ResolveFollowClock(keepPlaying.Kept, choice).Kept.KeepPlayingWhenLost);

    FollowClockChoice off{};
    off.KeepPlayingWhenLost = true;
    auto const kept = ResolveFollowClock(SavedFollow(), off);
    VERIFY_IS_FALSE(kept.Kept.Enabled);
    VERIFY_IS_TRUE(kept.Kept.KeepPlayingWhenLost);
}

void ClockSyncTests::TimeCodeThatsOnNeedsADevice()
{
    TimeCodeChoice choice{};
    choice.On = true;
    choice.Rate = 3;
    choice.Start = L"01:00:00:00";

    auto const result = ResolveTimeCode(SavedTimeCode(), choice);

    VERIFY_IS_NOT_NULL(result.Problem);
    VERIFY_ARE_EQUAL(std::wstring{ L"TimeCodeNoDevice" }, std::wstring{ result.Problem });
    VerifySameTimeCode(SavedTimeCode(), result.Kept);
}

void ClockSyncTests::TimeCodeThatsOnNeedsAStartItCanRead()
{
    TimeCodeChoice choice{};
    choice.On = true;
    choice.Device = Device(L"video-deck");
    choice.Start = L"not a time";

    auto result = ResolveTimeCode(SavedTimeCode(), choice);

    VERIFY_IS_NOT_NULL(result.Problem);
    VERIFY_ARE_EQUAL(std::wstring{ L"TimeCodeBadStart" }, std::wstring{ result.Problem });
    VerifySameTimeCode(SavedTimeCode(), result.Kept);

    // Frame 24 is past the end of a second at 24 frames, and fine at 25.
    choice.Start = L"00:00:00:24";
    choice.Rate = 0;
    result = ResolveTimeCode(SavedTimeCode(), choice);
    VERIFY_IS_NOT_NULL(result.Problem);
    VERIFY_ARE_EQUAL(std::wstring{ L"TimeCodeBadStart" }, std::wstring{ result.Problem });

    choice.Rate = 1;
    result = ResolveTimeCode(SavedTimeCode(), choice);
    VERIFY_IS_NULL(result.Problem);
    VERIFY_ARE_EQUAL(std::wstring{ L"00:00:00:24" }, result.Kept.Start);
}

void ClockSyncTests::TimeCodeKeepsItsStartInStandardForm()
{
    TimeCodeChoice choice{};
    choice.On = true;
    choice.Device = Device(L"video-deck");
    choice.Group = 3;
    choice.Rate = 3;
    choice.Start = L"1:20";

    auto const result = ResolveTimeCode(SavedTimeCode(), choice);

    VERIFY_IS_NULL(result.Problem);
    VERIFY_IS_TRUE(result.Kept.IsOn());
    VERIFY_ARE_EQUAL(std::wstring{ L"video-deck" }, result.Kept.EndpointId);
    VERIFY_ARE_EQUAL(uint8_t{ 3 }, result.Kept.Group);
    VERIFY_ARE_EQUAL(int32_t{ 3 }, result.Kept.Rate);
    VERIFY_ARE_EQUAL(std::wstring{ L"00:00:01:20" }, result.Kept.Start);
}

void ClockSyncTests::TimeCodeThatsOffKeepsTheSavedStart()
{
    // Off, nothing has to be right yet: a start it can't read keeps the saved one, and a rate
    // past the list is held to the last one.
    TimeCodeChoice choice{};
    choice.On = false;
    choice.Device = Device(L"saved-device");
    choice.Rate = 9;
    choice.Start = L"later";

    auto const result = ResolveTimeCode(SavedTimeCode(), choice);

    VERIFY_IS_NULL(result.Problem);
    VERIFY_IS_FALSE(result.Kept.Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ L"saved-device" }, result.Kept.EndpointId);
    VERIFY_ARE_EQUAL(int32_t{ 3 }, result.Kept.Rate);
    VERIFY_ARE_EQUAL(SavedTimeCode().Start, result.Kept.Start);
}
