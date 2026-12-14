// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Small pieces the sequencer's dialogs and flyouts are built from in code, so they look and
// read alike. Include after MainWindow.xaml.h.

#include "DeviceListChoices.h"
#include "StringResources.h"

namespace winrt::midisequencer::implementation::dialogparts
{
    // Names in a list, such as the tracks that play to a device.
    inline std::wstring JoinNames(_In_ std::vector<std::wstring> const& names)
    {
        std::wstring const separator{ ::midisequencer::resources::GetString(L"ListSeparator") };
        std::wstring joined{};

        for (auto const& name : names)
        {
            if (!joined.empty())
            {
                joined += separator;
            }

            joined += name;
        }

        return joined;
    }

    // Makes a list wide enough to show its longest choice in full while it's closed: the
    // text at the list's own font, its padding, and the drop-down arrow's column (32 in the
    // ComboBox template) with the border. Never narrower than the minimum. A fixed width cut
    // off choices such as "1/16 triplet" and "Whole note triplet" in the step lists.
    inline void FitComboToChoices(_In_ controls::ComboBox const& combo, _In_ double minimum = 0.0) noexcept
    {
        try
        {
            if (combo == nullptr)
            {
                return;
            }

            auto const fontSize = combo.FontSize() > 0 ? combo.FontSize() : 12.0;
            auto const unlimited = std::numeric_limits<float>::infinity();
            double widest{ 0.0 };

            for (auto const& item : combo.Items())
            {
                winrt::hstring text{};

                if (auto const named = item.try_as<winrt::MidiAppShared::NamedChoice>(); named != nullptr)
                {
                    text = named.DisplayName();
                }
                else if (auto const endpoint = item.try_as<winrt::MidiAppShared::EndpointChoice>(); endpoint != nullptr)
                {
                    text = endpoint.DisplayName();
                }
                else
                {
                    continue;
                }

                controls::TextBlock probe{};
                probe.Text(text);
                probe.FontSize(fontSize);
                probe.FontFamily(combo.FontFamily());
                probe.Measure(winrt::Windows::Foundation::Size{ unlimited, unlimited });
                widest = std::max(widest, static_cast<double>(probe.DesiredSize().Width));
            }

            auto const padding = combo.Padding();
            constexpr double ArrowAndBorder = 32.0 + 12.0;
            combo.Width(std::max(minimum, std::ceil(widest + padding.Left + padding.Right + ArrowAndBorder)));
        }
        catch (...)
        {
        }
    }

    inline controls::TextBlock Heading(_In_ winrt::hstring const& text)
    {
        controls::TextBlock heading{};
        heading.Text(text);
        heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        heading.Margin(xaml::Thickness{ 0, 12, 0, 2 });
        automation::AutomationProperties::SetHeadingLevel(heading, automation::Peers::AutomationHeadingLevel::Level2);
        return heading;
    }

    inline controls::TextBlock Note(_In_ winrt::hstring const& text, _In_ media::Brush const& brush)
    {
        controls::TextBlock note{};
        note.Text(text);
        note.TextWrapping(xaml::TextWrapping::Wrap);
        note.FontSize(12);
        note.Foreground(brush);
        return note;
    }

    inline void PlaceIn(_In_ controls::Grid const& grid, _In_ xaml::FrameworkElement const& element, _In_ int32_t column)
    {
        controls::Grid::SetColumn(element, column);
        grid.Children().Append(element);
    }

    inline controls::CheckBox TableCheck(_In_ bool value)
    {
        controls::CheckBox check{};
        check.IsChecked(value);
        check.MinWidth(0);
        check.Padding(xaml::Thickness{ 0, 0, 0, 0 });
        check.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        check.VerticalAlignment(xaml::VerticalAlignment::Center);
        return check;
    }

    inline bool IsChecked(_In_ primitives::ToggleButton const& check)
    {
        return check.IsChecked() != nullptr && check.IsChecked().GetBoolean();
    }

    // The endpoint a list's choice means: the one saved, until the person picks another, so a
    // device that isn't plugged in keeps its name. The entry for a saved device that isn't here
    // means the saved one too.
    inline ::midisequencer::EndpointRef ChosenEndpoint(_In_ controls::ComboBox const& combo, _In_ ::midisequencer::EndpointRef const& original, _In_ bool changed)
    {
        if (!changed)
        {
            return original;
        }

        return ::midisequencer::EndpointFromChoice(combo.SelectedItem(), original);
    }

    inline uint8_t ChosenGroup(_In_ controls::ComboBox const& combo, _In_ uint8_t fallback)
    {
        auto const choice = combo.SelectedItem().try_as<appshared::NamedChoice>();
        return choice != nullptr ? static_cast<uint8_t>(std::clamp(choice.Value(), 0, 15)) : fallback;
    }
}
