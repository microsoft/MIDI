// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Four places where the Bluetooth MIDI transport and the service's protocol negotiation didn't do
// what BLE MIDI expects.
//
// 1. BLE MIDI 1.0 incoming data. A System Common message (MIDI Time Code, Song Position Pointer,
//    Song Select, Tune Request) between two Running Status messages cleared Running Status, so the
//    Running Status message after it was dropped. In BLE MIDI, unlike on a 5-pin DIN cable, System
//    Common and System Real-Time messages don't cancel Running Status. Real-Time already kept it.
//    The fix keeps Running Status across System Common too. A new channel status still replaces
//    it, and SysEx and the end of a packet still cancel it.
//
// 2. BLE MIDI 2.0 incoming data. A UMP payload which ended with one to three extra bytes was
//    dropped whole, including the complete UMPs in front of them. The fix delivers the complete
//    UMPs and drops only the incomplete one at the end, the same way an incomplete UMP made of
//    whole words was already handled.
//
// 3. BLE MIDI 2.0 with this PC as the Peripheral. A Central sends Endpoint Discovery as soon as it
//    has subscribed. That can arrive before this PC has approved the Central and attached a
//    connection for it, and it was dropped, so the Central never got an Endpoint Info
//    Notification. The fix keeps the UMP Stream requests the transport answers (Endpoint Discovery,
//    Function Block Discovery and Stream Configuration Request) for that subscription only.
//    The connection handles them after approval. Unsubscribing drops pending requests even if
//    the same Central returns. MIDI data from before attachment is still dropped.
//
// 4. BLE MIDI 2.0 with this PC as the Central. When the device's first Stream Configuration
//    Notification already matched what the service wanted, the service didn't send a Stream
//    Configuration Request. BLE MIDI 2.0 expects the Central to send one whenever both sides can do
//    Jitter Reduction (JR) Timestamps. The fix sends the request once, after Endpoint Discovery,
//    whenever JR is being negotiated with the endpoint. If the configuration arrives before
//    Endpoint Info, the service waits for the device's capabilities before requesting JR.
//    This applies only to Bluetooth MIDI.
//
// Rolling this back restores all four earlier behaviors.
class Feature_Servicing_MIDI2BluetoothMidiConformance
{
public:
    static bool IsEnabled()
    {
        return true;
    }
};

inline bool Feature_Servicing_MIDI2BluetoothMidiConformance_IsEnabled()
{
    return true;
}
