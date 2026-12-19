// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <stdint.h>
#include <stddef.h>

#include "MidiCiTransaction.h"

// The rules a device follows when it manages profiles for an application: which registration a
// Set Profile On or Off request means, which channel counts it can honor, and how long the
// application has to decide. Nothing here reads a clock or allocates, so the rules can be checked
// with made-up times.

namespace WindowsMidiServicesCapabilityInquiry
{
    // M2-101-UM NAK status code for a profile the device doesn't support. An address with no
    // profiles gets NakStatusNotInUse (0x03) from MidiCiMessage.h.
    inline constexpr uint8_t NakStatusProfileNotSupported{ 0x04 };

    // Byte 1 of a standard defined profile ID (array index 0).
    inline constexpr uint8_t ProfileIdStandard{ 0x7E };

    // In byte 5 of a standard profile ID (array index 4), a Set Profile On with this level asks
    // for the highest level the device supports.
    inline constexpr uint8_t ProfileLevelHighest{ 0x7F };

    // M2-102-UM section 2.5.1: Profile Details inquiry target 0x00 is the number of MIDI channels.
    inline constexpr uint8_t ProfileDetailsTargetChannelCount{ 0x00 };
    inline constexpr size_t ProfileDetailsChannelCountByteCount{ 4 };

    // A device that doesn't send a report soon after a Set Profile request looks like one that
    // refused it, so the application gets this long to decide.
    inline constexpr uint64_t ProfileDecisionBudgetMilliseconds{ 2000 };

    // The most a broadcast message may hold, unless a profile defines its own way to split data.
    inline constexpr size_t ProfileBroadcastMaximumByteCount{ 512 };

    inline uint64_t ProfileDecisionDeadline(
        _In_ uint64_t const requestArrived
    ) noexcept
    {
        return AddMillisecondsSaturating(requestArrived, ProfileDecisionBudgetMilliseconds);
    }

    inline bool ProfileDecisionExpired(
        _In_ uint64_t const now,
        _In_ uint64_t const deadline
    ) noexcept
    {
        return now >= deadline;
    }

    // Same profile and version, any level. A manufacturer defined profile owns all five bytes, so
    // it has to match exactly.
    inline bool IsSameProfileIgnoringLevel(
        _In_reads_(5) uint8_t const* const a,
        _In_reads_(5) uint8_t const* const b
    ) noexcept
    {
        if (a == nullptr || b == nullptr)
        {
            return false;
        }

        size_t const count = (a[0] & 0x7F) == ProfileIdStandard ? 4 : 5;

        for (size_t i = 0; i < count; i++)
        {
            if ((a[i] & 0x7F) != (b[i] & 0x7F))
            {
                return false;
            }
        }

        return true;
    }

    struct ProfileCandidate
    {
        uint8_t Id[5]{ 0, 0, 0, 0, 0 };
        bool Enabled{ false };
    };

    // Which registration at one address a Set Profile On or Off means, as an index into
    // candidates, or -1 when none does.
    //
    // A manufacturer profile needs all five bytes to match. A standard profile matches on bytes
    // 1 to 4 and the level is picked: On at level 0x7F takes the highest level registered; any
    // other On prefers an exact match, then the level already enabled, then the highest. Off
    // prefers the enabled level, then an exact match, then the highest.
    inline int SelectProfileForChange(
        _In_reads_(5) uint8_t const* const requested,
        _In_ bool const turnOn,
        _In_reads_(candidateCount) ProfileCandidate const* const candidates,
        _In_ size_t const candidateCount
    ) noexcept
    {
        if (requested == nullptr || candidates == nullptr)
        {
            return -1;
        }

        int exact{ -1 };
        int enabled{ -1 };
        int highest{ -1 };

        for (size_t i = 0; i < candidateCount; i++)
        {
            auto const& candidate = candidates[i];

            if (!IsSameProfileIgnoringLevel(requested, candidate.Id))
            {
                continue;
            }

            if ((candidate.Id[4] & 0x7F) == (requested[4] & 0x7F) && exact < 0)
            {
                exact = static_cast<int>(i);
            }

            if (candidate.Enabled && enabled < 0)
            {
                enabled = static_cast<int>(i);
            }

            if (highest < 0 || (candidate.Id[4] & 0x7F) > (candidates[highest].Id[4] & 0x7F))
            {
                highest = static_cast<int>(i);
            }
        }

        if (highest < 0)
        {
            return -1;
        }

        bool const isStandard = (requested[0] & 0x7F) == ProfileIdStandard;

        if (!isStandard)
        {
            return exact;
        }

        if (turnOn)
        {
            if ((requested[4] & 0x7F) == ProfileLevelHighest)
            {
                return highest;
            }

            if (exact >= 0)
            {
                return exact;
            }

            return enabled >= 0 ? enabled : highest;
        }

        if (enabled >= 0)
        {
            return enabled;
        }

        return exact >= 0 ? exact : highest;
    }

    // Whether a Set Profile On for a channel profile can be honored at the width it asks for.
    // Zero asks for the registered width. A profile that publishes a maximum in Details target
    // 0x00 can take any width from 1 to that maximum; otherwise only its registered width.
    inline bool ProfileWidthIsSupported(
        _In_ uint16_t const requested,
        _In_ uint16_t const registered,
        _In_ uint16_t const maximum
    ) noexcept
    {
        if (requested == 0 || requested == registered)
        {
            return true;
        }

        return maximum != 0 && requested <= maximum;
    }

    // Details target 0x00: the current count, then the maximum, each two seven bit bytes with the
    // least significant first.
    inline bool TryReadChannelCountDetails(
        _In_reads_(byteCount) uint8_t const* const data,
        _In_ size_t const byteCount,
        _Out_ uint16_t* const current,
        _Out_ uint16_t* const maximum
    ) noexcept
    {
        if (current != nullptr)
        {
            *current = 0;
        }

        if (maximum != nullptr)
        {
            *maximum = 0;
        }

        if (data == nullptr || current == nullptr || maximum == nullptr ||
            byteCount != ProfileDetailsChannelCountByteCount)
        {
            return false;
        }

        for (size_t i = 0; i < byteCount; i++)
        {
            if ((data[i] & 0x80) != 0)
            {
                return false;
            }
        }

        *current = static_cast<uint16_t>(data[0] | (data[1] << 7));
        *maximum = static_cast<uint16_t>(data[2] | (data[3] << 7));

        return true;
    }

    inline void WriteChannelCountDetails(
        _In_ uint16_t const current,
        _In_ uint16_t const maximum,
        _Out_writes_(4) uint8_t* const data
    ) noexcept
    {
        if (data == nullptr)
        {
            return;
        }

        data[0] = static_cast<uint8_t>(current & 0x7F);
        data[1] = static_cast<uint8_t>((current >> 7) & 0x7F);
        data[2] = static_cast<uint8_t>(maximum & 0x7F);
        data[3] = static_cast<uint8_t>((maximum >> 7) & 0x7F);
    }
}
