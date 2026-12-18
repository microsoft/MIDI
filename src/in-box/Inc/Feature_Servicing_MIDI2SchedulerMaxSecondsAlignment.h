// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// MidiClock reported five minutes even though WinRT connections rejected
// timestamps more than 20 seconds ahead. Use one 20-second limit for the
// clock, the connection, and both message schedulers. Rollback restores
// five minutes for the clock and schedulers and 20 seconds for connections.

class Feature_Servicing_MIDI2SchedulerMaxSecondsAlignment
{
public:
    static bool IsEnabled()
    {
        return true;
    }
};

inline bool Feature_Servicing_MIDI2SchedulerMaxSecondsAlignment_IsEnabled()
{
    return true;
}
