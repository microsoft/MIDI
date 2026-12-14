// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiNetworkSetupTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiNetworkSetupTelemetryProvider,
        "Microsoft.Windows.Midi2.NetworkSetup",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.NetworkSetup").Guid
        // {8d258c25-e7b4-5d73-ec89-d1532de50566}
        (0x8d258c25, 0xe7b4, 0x5d73, 0xec, 0x89, 0xd1, 0x53, 0x2d, 0xe5, 0x05, 0x66))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiNetworkSetupTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiNetworkSetup"

#include "MidiAppTelemetry.h"
