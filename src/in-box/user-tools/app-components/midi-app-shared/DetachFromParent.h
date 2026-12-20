// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

namespace midiapp
{
    // Takes an element out of whatever holds it, so it can be docked somewhere else.
    inline void DetachFromParent(_In_ winrt::Microsoft::UI::Xaml::UIElement const& element)
    {
        namespace controls = winrt::Microsoft::UI::Xaml::Controls;

        auto const parent = winrt::Microsoft::UI::Xaml::Media::VisualTreeHelper::GetParent(element);

        if (auto const panel = parent.try_as<controls::Panel>())
        {
            uint32_t index{};

            if (panel.Children().IndexOf(element, index))
            {
                panel.Children().RemoveAt(index);
            }
        }
        else if (auto const border = parent.try_as<controls::Border>())
        {
            border.Child(nullptr);
        }
        else if (auto const presenter = parent.try_as<controls::ContentPresenter>())
        {
            presenter.Content(nullptr);
        }
        else if (auto const content = parent.try_as<controls::ContentControl>())
        {
            content.Content(nullptr);
        }
    }
}
