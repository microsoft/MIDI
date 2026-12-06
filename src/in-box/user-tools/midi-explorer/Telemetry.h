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

#define MIDI_EXPLORER_TRACE_EVENT_ERROR                  "MidiExplorer.Error"
#define MIDI_EXPLORER_TRACE_EVENT_WARNING                "MidiExplorer.Warning"
#define MIDI_EXPLORER_TRACE_EVENT_INFO                   "MidiExplorer.Info"

#define MIDI_EXPLORER_TRACE_LOCATION_FIELD               "location"
#define MIDI_EXPLORER_TRACE_MESSAGE_FIELD                "message"
#define MIDI_EXPLORER_TRACE_HRESULT_FIELD                "hresult"
#define MIDI_EXPLORER_TRACE_ERROR_FIELD                  "error"
#define MIDI_EXPLORER_TRACE_ENDPOINT_DEVICE_ID_FIELD     "endpoint id"

#define MIDI_EXPLORER_LOG_INFO(messageText)                                                       \
    TraceLoggingWrite(                                                                           \
        MidiExplorerTelemetryProvider::Provider(),                                               \
        MIDI_EXPLORER_TRACE_EVENT_INFO,                                                           \
        TraceLoggingString(__FUNCTION__, MIDI_EXPLORER_TRACE_LOCATION_FIELD),                     \
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),                                                  \
        TraceLoggingWideString((messageText), MIDI_EXPLORER_TRACE_MESSAGE_FIELD)                  \
    )

#define MIDI_EXPLORER_LOG_INFO_WITH_ENDPOINT(messageText, endpointId)                             \
    TraceLoggingWrite(                                                                           \
        MidiExplorerTelemetryProvider::Provider(),                                               \
        MIDI_EXPLORER_TRACE_EVENT_INFO,                                                           \
        TraceLoggingString(__FUNCTION__, MIDI_EXPLORER_TRACE_LOCATION_FIELD),                     \
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),                                                  \
        TraceLoggingWideString((messageText), MIDI_EXPLORER_TRACE_MESSAGE_FIELD),                 \
        TraceLoggingWideString((endpointId), MIDI_EXPLORER_TRACE_ENDPOINT_DEVICE_ID_FIELD)        \
    )

#define MIDI_EXPLORER_LOG_HRESULT_EXCEPTION(ex, messageText)                                      \
    LOG_IF_FAILED(static_cast<HRESULT>((ex).code()));                                            \
    TraceLoggingWrite(                                                                           \
        MidiExplorerTelemetryProvider::Provider(),                                               \
        MIDI_EXPLORER_TRACE_EVENT_ERROR,                                                          \
        TraceLoggingString(__FUNCTION__, MIDI_EXPLORER_TRACE_LOCATION_FIELD),                     \
        TraceLoggingLevel(WINEVENT_LEVEL_ERROR),                                                 \
        TraceLoggingWideString((messageText), MIDI_EXPLORER_TRACE_MESSAGE_FIELD),                 \
        TraceLoggingHResult(static_cast<HRESULT>((ex).code()), MIDI_EXPLORER_TRACE_HRESULT_FIELD),\
        TraceLoggingWideString((ex).message().c_str(), MIDI_EXPLORER_TRACE_ERROR_FIELD)           \
    )

#define MIDI_EXPLORER_LOG_GENERAL_EXCEPTION(messageText)                                          \
    LOG_IF_FAILED(E_FAIL);                                                                       \
    TraceLoggingWrite(                                                                           \
        MidiExplorerTelemetryProvider::Provider(),                                               \
        MIDI_EXPLORER_TRACE_EVENT_ERROR,                                                          \
        TraceLoggingString(__FUNCTION__, MIDI_EXPLORER_TRACE_LOCATION_FIELD),                     \
        TraceLoggingLevel(WINEVENT_LEVEL_ERROR),                                                 \
        TraceLoggingWideString((messageText), MIDI_EXPLORER_TRACE_MESSAGE_FIELD)                  \
    )

// Every public entry point that can be reached from XAML or from a MIDI callback is wrapped
// so that an escaping exception can never terminate the process.
#define MIDI_EXPLORER_CATCH_AND_LOG(messageText)                                                  \
    catch (winrt::hresult_error const& ex)                                                       \
    {                                                                                            \
        MIDI_EXPLORER_LOG_HRESULT_EXCEPTION(ex, messageText);                                     \
    }                                                                                            \
    catch (...)                                                                                  \
    {                                                                                            \
        MIDI_EXPLORER_LOG_GENERAL_EXCEPTION(messageText);                                         \
    }
