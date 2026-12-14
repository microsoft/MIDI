// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ClockSync.h"
#include "MidiTimeCode.h"

#include <algorithm>

namespace midisequencer
{
    _Use_decl_annotations_
    ClockSyncResult<FollowClockSetting> ResolveFollowClock(FollowClockSetting const& saved, FollowClockChoice const& choice)
    {
        ClockSyncResult<FollowClockSetting> result{ saved };

        if (choice.FromDevice && choice.Device.IsEmpty())
        {
            result.Problem = L"FollowNoDevice";
            return result;
        }

        result.Kept.Enabled = choice.FromDevice;
        result.Kept.KeepPlayingWhenLost = choice.KeepPlayingWhenLost;

        if (!choice.Device.IsEmpty())
        {
            result.Kept.EndpointName = choice.Device.Name;
            result.Kept.EndpointId = choice.Device.Id;
            result.Kept.Group = static_cast<uint8_t>(choice.Group & 0x0F);
        }

        return result;
    }

    _Use_decl_annotations_
    ClockSyncResult<TimeCodeSetting> ResolveTimeCode(TimeCodeSetting const& saved, TimeCodeChoice const& choice)
    {
        ClockSyncResult<TimeCodeSetting> result{ saved };

        auto const rate = std::clamp(choice.Rate, 0, 3);
        auto const frameRate = midiapp::FrameRateFromValue(rate);
        midiapp::MidiTimeCodePosition position{};
        auto const readable = midiapp::TryParsePosition(choice.Start, frameRate, position);

        if (choice.On && choice.Device.IsEmpty())
        {
            result.Problem = L"TimeCodeNoDevice";
            return result;
        }

        if (choice.On && !readable)
        {
            result.Problem = L"TimeCodeBadStart";
            return result;
        }

        result.Kept.Enabled = choice.On;
        result.Kept.EndpointName = choice.Device.Name;
        result.Kept.EndpointId = choice.Device.Id;
        result.Kept.Group = static_cast<uint8_t>(choice.Group & 0x0F);
        result.Kept.Rate = rate;

        // Off, a start it can't read keeps the one that was saved.
        if (readable)
        {
            result.Kept.Start = midiapp::FormatPosition(midiapp::ClampPosition(position, frameRate), frameRate);
        }

        return result;
    }
}
