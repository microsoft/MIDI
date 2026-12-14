// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiTroubleshooterTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiTroubleshooterTelemetryProvider,
        "Microsoft.Windows.Midi2.Troubleshooter",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.Troubleshooter").Guid
        // {3b9d5955-7963-50ee-a951-d1752f852cad}
        (0x3b9d5955, 0x7963, 0x50ee, 0xa9, 0x51, 0xd1, 0x75, 0x2f, 0x85, 0x2c, 0xad))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiTroubleshooterTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiTroubleshooter"

#include "MidiAppTelemetry.h"
