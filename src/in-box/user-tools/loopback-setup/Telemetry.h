// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiLoopbackSetupTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiLoopbackSetupTelemetryProvider,
        "Microsoft.Windows.Midi2.LoopbackSetup",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.LoopbackSetup").Guid
        // {779e7e5e-1ce4-54bb-17f0-b57b95f9e41f}
        (0x779e7e5e, 0x1ce4, 0x54bb, 0x17, 0xf0, 0xb5, 0x7b, 0x95, 0xf9, 0xe4, 0x1f))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiLoopbackSetupTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiLoopbackSetup"

#include "MidiAppTelemetry.h"
