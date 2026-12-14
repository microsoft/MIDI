// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <functional>

namespace midiapp
{
    winrt::Microsoft::UI::Xaml::UIElement MakeHighResolutionValuePanel(
        _In_ std::function<winrt::hstring(std::wstring_view)> const& getString,
        _In_ std::function<void()> const& onChanged);
}
