// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Problem: after a USB MIDI device on the KS transport (usbmidi2.sys) restarts quickly, for
// example a brief disconnect or a driver restart, apps that open its endpoint can send without
// any error while nothing reaches the device. It stays that way until the device is unplugged
// again or the service restarts.
//
// The KS endpoint manager learns about device interfaces from a WinRT DeviceWatcher. When an
// interface is removed and added again within a short time, the watcher sometimes reports it
// only as Updated, with System.Devices.InterfaceEnabled set to true, and never as Removed and
// Added. In testing that happened for between 1 in 6 and 1 in 3 restarts. The KS endpoint
// manager ignored Updated, so it never removed the old endpoint or built a new one. Apps then
// opened the old endpoint, which no longer has a working connection to the restarted device.
//
// Fix: when the watcher reports Updated with InterfaceEnabled set to true for an interface the
// KS endpoint manager already tracks, treat it as a removal followed by an arrival: remove the
// interface's endpoints and add the interface again, through the same paths the watcher's
// Removed and Added events use, and under the same lock. The watcher sends two Updated events for
// one restart, so a second one for the same interface within one second is ignored. This uses
// the tracked arrival and removal handling added for sleep and resume, so it only takes effect
// when that change is also enabled.
//
// Rollback: Updated events are ignored again, and a restart reported that way leaves the old
// endpoint in place.

class Feature_Servicing_MIDI2KSReaddReenabledInterface
{
public:
    static bool IsEnabled()
    {
        return true;
    }
};

inline bool Feature_Servicing_MIDI2KSReaddReenabledInterface_IsEnabled()
{
    return true;
}
