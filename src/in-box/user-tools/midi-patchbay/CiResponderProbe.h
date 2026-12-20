// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Whether an instrument already answers MIDI-CI on a group. A proxy is only put in front of one
// that doesn't, so nothing hides what the instrument says about itself.

namespace midipatchbay
{
    enum class CiResponderProbeResult : uint8_t
    {
        // Its function blocks don't say it does MIDI-CI, and nothing answered a Discovery. One
        // Discovery going unanswered isn't proof it never will.
        NoneFound,

        // A function block on the group says it does MIDI-CI, or something answered.
        Found,

        // The instrument couldn't be reached, so nothing is known.
        Unreachable,
    };

    // Blocks for as long as a Discovery takes, so never on the UI thread.
    CiResponderProbeResult ProbeCiResponder(_In_ std::wstring const& endpointDeviceId, _In_ uint8_t group) noexcept;
}
