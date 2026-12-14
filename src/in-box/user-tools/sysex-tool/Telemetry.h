// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiSysExToolTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiSysExToolTelemetryProvider,
        "Microsoft.Windows.Midi2.SysExTool",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.SysExTool").Guid
        // {cebee286-ab08-5aee-b8a4-5183ee4ed779}
        (0xcebee286, 0xab08, 0x5aee, 0xb8, 0xa4, 0x51, 0x83, 0xee, 0x4e, 0xd7, 0x79))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiSysExToolTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiSysExTool"

#include "MidiAppTelemetry.h"
