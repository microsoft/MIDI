// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MiddleC.h"

#include <functional>

namespace midiapp
{
    // The middle C settings every tool that shows note names has: the default for every tool,
    // and this tool's own choice. Its words come from the app's resources, by key names every
    // app's Resources.resw shares (the keys starting MiddleC).
    //
    // getString reads one resource string by key. onChanged runs after this tool's octave may
    // have changed, so the app can redraw the note names it shows. Never throws; on failure it
    // returns an empty panel.
    winrt::Microsoft::UI::Xaml::UIElement MakeMiddleCPanel(
        _In_ std::function<winrt::hstring(std::wstring_view)> const& getString,
        _In_ std::function<void()> const& onChanged) noexcept;
}
