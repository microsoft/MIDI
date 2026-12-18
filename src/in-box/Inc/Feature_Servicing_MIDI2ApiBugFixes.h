// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Fixes six Windows.Devices.Midi2 API behaviors. Copy only the four bytes of a
// 32-bit packet, return the connection's actual settings, attach plugins only
// after successful initialization, silence notes without stopping playback,
// export each packet in a sequence event, and refuse to save virtual device
// creation requests that only make sense while the app is running.
//
// Rollback restores the eight-byte copy, null settings, attachment before
// initialization, stop and rewind, first-packet-only export, and passing
// virtual device creation requests on to configuration storage.

class Feature_Servicing_MIDI2ApiBugFixes
{
public:
    static bool IsEnabled()
    {
        return true;
    }
};

inline bool Feature_Servicing_MIDI2ApiBugFixes_IsEnabled()
{
    return true;
}
