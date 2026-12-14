// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiPatchbayTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiPatchbayTelemetryProvider,
        "Microsoft.Windows.Midi2.Patchbay",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.Patchbay").Guid
        // {63051d43-f3c0-5fc5-8e54-6ff2ad9480ce}
        (0x63051d43, 0xf3c0, 0x5fc5, 0x8e, 0x54, 0x6f, 0xf2, 0xad, 0x94, 0x80, 0xce))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiPatchbayTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiPatchbay"

#include "MidiAppTelemetry.h"
