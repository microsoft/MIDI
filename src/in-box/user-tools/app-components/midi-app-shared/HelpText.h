// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

namespace midiapp
{
    // Help text and instructions are one step smaller than pane text, in the secondary text color,
    // so they read as guidance rather than content. The caller passes the app's
    // TextFillColorSecondaryBrush, from whatever keeps its brushes in step with the window's theme.
    constexpr double HelpTextFontSize{ 12 };

    inline winrt::Microsoft::UI::Xaml::Controls::TextBlock MakeHelpText(
        _In_ winrt::hstring const& value,
        _In_opt_ winrt::Microsoft::UI::Xaml::Media::Brush const& secondaryBrush)
    {
        winrt::Microsoft::UI::Xaml::Controls::TextBlock text{};
        text.Text(value);
        text.FontSize(HelpTextFontSize);
        text.TextWrapping(winrt::Microsoft::UI::Xaml::TextWrapping::Wrap);

        if (secondaryBrush != nullptr)
        {
            text.Foreground(secondaryBrush);
        }

        return text;
    }
}
