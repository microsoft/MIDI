// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiClockTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiClockTelemetryProvider,
        "Microsoft.Windows.Midi2.Clock",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.Clock").Guid
        // {b66ed50c-069b-55bb-3c25-e6a2d8583a2c}
        (0xb66ed50c, 0x069b, 0x55bb, 0x3c, 0x25, 0xe6, 0xa2, 0xd8, 0x58, 0x3a, 0x2c))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiClockTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiClock"

#include "MidiAppTelemetry.h"
