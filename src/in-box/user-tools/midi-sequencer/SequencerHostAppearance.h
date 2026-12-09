// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <functional>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace midisequencer
{
    struct SequencerAppearanceSource
    {
        winrt::Microsoft::UI::Xaml::Controls::Grid Root{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border Fill{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border Surface{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Grid Title{ nullptr };
    };

    // Called on the UI thread, once per host. The main host inherits the existing window's
    // layers; each floating window needs its own material controller. Call cleanup before close.
    std::function<void()> AttachSequencerAppearance(
        _In_ SequencerAppearanceSource const& source,
        _In_ bool isMain,
        _In_ winrt::Microsoft::UI::Xaml::Window const& window,
        _In_ winrt::Microsoft::UI::Xaml::Controls::Grid const& root,
        _In_ winrt::Microsoft::UI::Xaml::Controls::Grid const& title,
        _In_ winrt::Microsoft::UI::Xaml::Controls::Grid const& backdrop);
}
