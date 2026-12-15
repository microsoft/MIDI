// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Problem: midisrv paid no attention to sleep, hibernate or resume.
// - A device unplugged while the PC was asleep could stay in the endpoint list after resume,
//   until the service was restarted.
// - Messages the scheduler was holding for later were all sent at once on resume.
// - Network MIDI 2.0 and RTP-MIDI sessions were left to time out at the other end, and their
//   endpoints stayed visible after resume while they could not carry any data.
// - Bluetooth LE MIDI links dropped by the sleep were not reconnected promptly.
// - Incoming KS MIDI 1.0 timestamps are "the time the port opened" plus the driver's
//   milliseconds since its pin started. If the driver's count restarts while the port is open,
//   or wraps (after about 49.7 days), every later timestamp would be off by the same amount,
//   and nothing corrected it.
//
// Fix: midisrv registers for suspend and resume notifications, and also watches for time spent
// asleep in case a notification is missed. It tells each transport and transform that
// implements the new optional IMidiSystemPowerEventSink interface. The scheduler discards its
// queue on suspend. KS and KS Aggregate compare the device interfaces present against their
// endpoints after resume and fix only the differences. Their device watcher callbacks only
// queue each change, and a worker thread applies the changes in order along with that
// comparison, so no callback waits. Network MIDI 2.0 and RTP-MIDI end their sessions and
// remove their endpoints on suspend, then rebind and create them again on resume.
// Bluetooth LE MIDI resets its timestamp tracking and reconnects. KS MIDI 1.0 input moves its
// time anchor when a driver timestamp lands in the future or more than a second in the past.
//
// Rollback: midisrv no longer registers for power notifications and calls no plugin about them,
// and KS MIDI 1.0 input timestamps are computed from the time the port opened, as before.

class Feature_Servicing_MIDI2SystemPowerEvents
{
public:
    static bool IsEnabled()
    {
        return true;
    }
};
