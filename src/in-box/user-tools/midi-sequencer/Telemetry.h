// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <source_location>

class MidiSequencerTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiSequencerTelemetryProvider,
        "Microsoft.Windows.Midi2.Sequencer",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.Sequencer").Guid
        // {088f6e81-015a-5c8c-88eb-d409294999bb}
        (0x088f6e81, 0x015a, 0x5c8c, 0x88, 0xeb, 0xd4, 0x09, 0x29, 0x49, 0x99, 0xbb))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiSequencerTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiSequencer"

#include "MidiAppTelemetry.h"

namespace midisequencer
{
    inline void TraceOperation(_In_z_ wchar_t const* operation, _In_z_ wchar_t const* stage,
        _In_ std::source_location source = std::source_location::current()) noexcept
    {
        TraceLoggingWrite(MidiSequencerTelemetryProvider::Provider(), "MidiSequencer.Operation",
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingWideString(operation, "operation"),
            TraceLoggingWideString(stage, "stage"),
            TraceLoggingString(source.function_name(), "caller"),
            TraceLoggingUInt32(source.line(), "line"));
    }

    inline void TraceOperationFailure(_In_z_ wchar_t const* operation, _In_z_ wchar_t const* stage,
        _In_ HRESULT result, _In_ std::source_location source = std::source_location::current()) noexcept
    {
        TraceLoggingWrite(MidiSequencerTelemetryProvider::Provider(), "MidiSequencer.OperationFailed",
            TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
            TraceLoggingWideString(operation, "operation"),
            TraceLoggingWideString(stage, "stage"),
            TraceLoggingHResult(result, "hresult"),
            TraceLoggingString(source.function_name(), "caller"),
            TraceLoggingUInt32(source.line(), "line"));
    }
}
