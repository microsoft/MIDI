// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiBluetoothSetupTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiBluetoothSetupTelemetryProvider,
        "Microsoft.Windows.Midi2.BluetoothSetup",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.BluetoothSetup").Guid
        // {95d87ae2-f81b-51a8-a4a2-bdc459065b9f}
        (0x95d87ae2, 0xf81b, 0x51a8, 0xa4, 0xa2, 0xbd, 0xc4, 0x59, 0x06, 0x5b, 0x9f))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiBluetoothSetupTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiBluetoothSetup"

#include "MidiAppTelemetry.h"
