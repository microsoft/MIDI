// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// How the Multitool draws what a chord does: the color of its job, darker on a light background,
// and its shape, so color is never the only sign. The colors and shapes come from midi-app-shared,
// so they're the same as in the Windows MIDI Sequencer's Chords window.

#include <algorithm>

#include "ChordSuggest.h"
#include "ChordWords.h"

namespace midimultitool::ui
{
    inline winrt::Windows::UI::Color FunctionColor(_In_ ::midiapp::ChordFunction function, _In_ bool light) noexcept
    {
        auto const rgb = ::midiapp::ChordFunctionColor(function, light);
        return winrt::Windows::UI::Color{ 0xFF, static_cast<uint8_t>(rgb >> 16), static_cast<uint8_t>(rgb >> 8), static_cast<uint8_t>(rgb) };
    }

    inline wchar_t const* FunctionShape(_In_ ::midiapp::ChordFunction function) noexcept
    {
        return ::midiapp::ChordFunctionShapes[static_cast<size_t>(function) % std::size(::midiapp::ChordFunctionShapes)];
    }

    inline winrt::Windows::UI::Color WithAlpha(_In_ winrt::Windows::UI::Color color, _In_ double alpha) noexcept
    {
        color.A = static_cast<uint8_t>(std::clamp(alpha, 0.0, 1.0) * 255.0 + 0.5);
        return color;
    }
}
