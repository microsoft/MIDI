// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class Midi2MonitorTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        Midi2MonitorTelemetryProvider,
        "Microsoft.Windows.Midi2.Monitor",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.Monitor").Guid
        // {fd60bb52-ed89-5529-9203-76f87e574739}
        (0xfd60bb52, 0xed89, 0x5529, 0x92, 0x03, 0x76, 0xf8, 0x7e, 0x57, 0x47, 0x39))
};

#define MIDIAPP_TELEMETRY_PROVIDER      Midi2MonitorTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiMonitor"

#include "MidiAppTelemetry.h"
