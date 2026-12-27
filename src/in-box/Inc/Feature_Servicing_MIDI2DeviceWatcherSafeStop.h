// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Stopping an inactive endpoint or legacy port watcher can terminate the caller.
// Starting an active or stopping watcher can erase its cached device list.
// Guard both operations by state and log exceptions before they reach the WinRT ABI.
// Rollback restores the unchecked stop and the unconditional cache clear on start.

class Feature_Servicing_MIDI2DeviceWatcherSafeStop
{
public:
    static bool IsEnabled()
    {
        return true;
    }
};

inline bool Feature_Servicing_MIDI2DeviceWatcherSafeStop_IsEnabled()
{
    return Feature_Servicing_MIDI2DeviceWatcherSafeStop::IsEnabled();
}
