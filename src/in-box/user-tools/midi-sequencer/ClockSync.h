// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The PC's Clock and sync choices: where the tempo comes from, and where MIDI Time Code goes.
// The Clock and sync page in Settings keeps each part as soon as it makes sense, and says what's
// missing when it doesn't.

#pragma once

#include <sal.h>

#include <cstdint>
#include <string>

#include "SequenceModel.h"

namespace midisequencer
{
    // Where MIDI Time Code goes, if anywhere.
    struct TimeCodeSetting
    {
        // Off keeps the device, so turning it on again needs no new choice.
        bool Enabled{ false };

        std::wstring EndpointId{};
        std::wstring EndpointName{};
        uint8_t Group{ 0 };

        // midiapp::MidiTimeCodeFrameRate: 0 is 24, 1 is 25, 2 is 29.97 drop and 3 is 30.
        int32_t Rate{ 3 };

        // The time code at the top of the sequence.
        std::wstring Start{ L"01:00:00:00" };

        bool IsOn() const noexcept { return Enabled && (!EndpointId.empty() || !EndpointName.empty()); }
    };

    // The device whose MIDI clock the sequencer follows, when it doesn't keep its own tempo.
    struct FollowClockSetting
    {
        // Off keeps the device, so following it again needs no new choice.
        bool Enabled{ false };

        std::wstring EndpointId{};
        std::wstring EndpointName{};
        uint8_t Group{ 0 };

        // When the pulses stop coming: false stops playback, true keeps playing at the last
        // tempo they set. Stop from the device stops playback either way.
        bool KeepPlayingWhenLost{ false };

        bool IsOn() const noexcept { return Enabled && (!EndpointId.empty() || !EndpointName.empty()); }
    };

    // Where the tempo comes from, as the page shows it now.
    struct FollowClockChoice
    {
        bool FromDevice{ false };

        // Empty when no device is chosen.
        EndpointRef Device{};
        uint8_t Group{ 0 };

        bool KeepPlayingWhenLost{ false };
    };

    // MIDI Time Code, as the page shows it now.
    struct TimeCodeChoice
    {
        bool On{ false };

        // Empty when no device is chosen.
        EndpointRef Device{};
        uint8_t Group{ 0 };

        // The list's index, which is the setting's rate.
        int32_t Rate{ 3 };

        // As typed.
        std::wstring Start{};
    };

    // What to keep. When Problem isn't null, it's the resource key of what's missing, and Kept
    // is the saved setting unchanged.
    template<typename Setting>
    struct ClockSyncResult
    {
        Setting Kept{};
        wchar_t const* Problem{ nullptr };
    };

    // Following another device needs a device. A device that's chosen is kept even while the
    // sequence keeps its own tempo, so following it again needs no new choice.
    ClockSyncResult<FollowClockSetting> ResolveFollowClock(
        _In_ FollowClockSetting const& saved,
        _In_ FollowClockChoice const& choice);

    // Time code that's on needs a device and a start it can read. The start is kept in its
    // standard form, held to what the rate can count.
    ClockSyncResult<TimeCodeSetting> ResolveTimeCode(
        _In_ TimeCodeSetting const& saved,
        _In_ TimeCodeChoice const& choice);
}
