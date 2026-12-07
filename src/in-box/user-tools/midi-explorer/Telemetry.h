// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiExplorerTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiExplorerTelemetryProvider,
        "Microsoft.Windows.Midi2.Explorer",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.Explorer").Guid
        // {eaa77c28-1fc4-56db-b16b-bfbfd9128ac5}
        (0xeaa77c28, 0x1fc4, 0x56db, 0xb1, 0x6b, 0xbf, 0xbf, 0xd9, 0x12, 0x8a, 0xc5))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiExplorerTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiExplorer"

#include "MidiAppTelemetry.h"
