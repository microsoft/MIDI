// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Output from UMP (SDK) clients to a MIDI 1.0 device stops for every client on that device as
// soon as the first UMP client on it disconnects. The sends still report success. It recovers
// only when every client on the device has closed. Issue #564.
//
// For an endpoint whose native data format is bytestream, CMidiClientManager::CreateMidiClient
// builds the outgoing chain client -> scheduler -> protocol downscaler -> device pipe.
// GetMidiScheduler reuses one scheduler per device, matching on the device pipe and the transform
// GUID, and connects it to the downscaler only when it creates it. GetMidiProtocolDownscalerTransform
// is meant to reuse one downscaler per device too, but its search also requires
// flow == transform->Flow() with flow set to MidiFlowOut, and transform pipes always initialize as
// MidiFlowBidirectional. The search never matches, so every client gets its own downscaler, and
// the shared scheduler stays connected to the first client's. When that client closes, its
// downscaler has no clients left, so it is disconnected and shut down while the scheduler, still
// held by the other clients, has nothing left to send to.
//
// The fix matches an existing downscaler on the device pipe and the transform GUID, the same way
// the scheduler is matched. Each device then has one downscaler, every client that holds the
// scheduler also holds it, and it lasts as long as the scheduler does. The downscaler already
// receives the merged output of every client, because everything after the per-device scheduler
// is one stream. It converts whole packets one call at a time under its own lock.
//
// Rolling this back restores one downscaler per client, with the scheduler connected only to the
// first client's.
class Feature_Servicing_MIDI2OneProtocolDownscalerPerDevice
{
public:
    static bool IsEnabled()
    {
        return true;
    }
};

inline bool Feature_Servicing_MIDI2OneProtocolDownscalerPerDevice_IsEnabled()
{
    return true;
}
