// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiMultitoolTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiMultitoolTelemetryProvider,
        "Microsoft.Windows.Midi2.Multitool",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.Multitool").Guid
        // {8af18d40-0d46-58c0-cddc-f448e207ef89}
        (0x8af18d40, 0x0d46, 0x58c0, 0xcd, 0xdc, 0xf4, 0x48, 0xe2, 0x07, 0xef, 0x89))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiMultitoolTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiMultitool"

#include "MidiAppTelemetry.h"
