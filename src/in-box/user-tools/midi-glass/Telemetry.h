// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiGlassTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiGlassTelemetryProvider,
        "Microsoft.Windows.Midi2.Glass",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.Glass").Guid
        // {89ed34c8-8095-561e-2b3e-233b39f39631}
        (0x89ed34c8, 0x8095, 0x561e, 0x2b, 0x3e, 0x23, 0x3b, 0x39, 0xf3, 0x96, 0x31))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiGlassTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiGlass"

#include "MidiAppTelemetry.h"
