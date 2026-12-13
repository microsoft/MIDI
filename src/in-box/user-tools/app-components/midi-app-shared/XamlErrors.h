// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

namespace midiapp
{
    // "Layout cycle detected. Layout could not complete." XAML gives up on layout for every window
    // on the thread and never picks it up again: windows stop taking the mouse, and a window opened
    // after that never draws.
    inline constexpr HRESULT XamlLayoutCycle = static_cast<HRESULT>(0x802B0014L);

    // An error that leaves the app unusable even when Application.UnhandledException marks it
    // handled. A tool lets these crash instead, so the crash dump shows the moment it went wrong
    // rather than a window that silently stopped working.
    inline bool IsUnrecoverableXamlError(_In_ HRESULT hr) noexcept
    {
        return hr == XamlLayoutCycle;
    }

    enum class XamlErrorPolicy
    {
        // Crash on an error XAML can't recover from, so the dump shows what happened
        CrashWhenUnrecoverable,

        // Never crash. For a tool that other apps depend on while it runs, such as the synths
        // in MIDI Sound Module or the routes in Windows MIDI Patchbay.
        KeepRunning,
    };

    // The body of every tool's Application.UnhandledException handler. Logs the exception to the
    // tool's provider and marks it handled, so the tool stays usable rather than closing in
    // front of the customer, except as the policy says. Needs the tool's Telemetry.h first.
    inline void HandleUnhandledXamlException(
        _In_ winrt::Microsoft::UI::Xaml::UnhandledExceptionEventArgs const& args,
        _In_ XamlErrorPolicy policy) noexcept
    {
        try
        {
            auto const hr = static_cast<HRESULT>(args.Exception());

            TraceLoggingWrite(
                MIDIAPP_TELEMETRY_PROVIDER::Provider(),
                MIDIAPP_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDIAPP_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingWideString(L"Unhandled XAML exception.", MIDIAPP_TRACE_MESSAGE_FIELD),
                TraceLoggingHResult(hr, MIDIAPP_TRACE_HRESULT_FIELD),
                TraceLoggingWideString(args.Message().c_str(), MIDIAPP_TRACE_ERROR_FIELD));

            args.Handled(policy == XamlErrorPolicy::KeepRunning || !IsUnrecoverableXamlError(hr));
        }
        catch (...)
        {
            // Nothing more can be done from inside the handler, and throwing here would end the app
        }
    }
}
