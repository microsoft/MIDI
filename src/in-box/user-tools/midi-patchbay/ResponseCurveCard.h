// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The small picture of a curve in the corner of a Response curve step's card, so a patch can be
// read at a glance without opening each step.

#include "ResponseCurveStep.h"

namespace midipatchbay
{
    // The width and height of the picture, in pixels.
    constexpr double ResponseCurveCardPictureSize = 36.0;

    // The room the picture takes on the right side of the card, so the words beside it stay clear.
    constexpr double ResponseCurveCardPictureRoom = ResponseCurveCardPictureSize + 8.0;

    // Draws the curve for everything if there is one, else the first curve.
    winrt::Microsoft::UI::Xaml::Controls::Grid MakeResponseCurveCardPicture(
        _In_ ResponseCurveSettings const& settings,
        _In_ winrt::Microsoft::UI::Xaml::Media::Brush const& stroke,
        _In_ winrt::Microsoft::UI::Xaml::Media::Brush const& guide,
        _In_ winrt::Microsoft::UI::Xaml::Media::Brush const& background,
        _In_ winrt::Microsoft::UI::Xaml::Media::Brush const& border);
}
