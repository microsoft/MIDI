// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Small pieces the Strum panel's files share (comp 10): text, a heading, a label and value grid,
// and the canvas text format. Included after pch.h by MainWindowStrum*.cpp only.

#include <sal.h>

namespace winrt::midisequencer::implementation::strumparts
{
    inline controls::TextBlock Text(_In_ winrt::hstring const& text, _In_ media::Brush const& brush, _In_ double size = 12)
    {
        controls::TextBlock block{};
        block.Text(text);
        block.FontSize(size);
        block.Foreground(brush);
        block.TextWrapping(xaml::TextWrapping::Wrap);
        block.VerticalAlignment(xaml::VerticalAlignment::Center);
        return block;
    }

    inline controls::TextBlock Heading(_In_ winrt::hstring const& text, _In_ media::Brush const& brush)
    {
        auto heading = Text(text, brush, 12);
        heading.TextWrapping(xaml::TextWrapping::NoWrap);
        heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        automation::AutomationProperties::SetHeadingLevel(heading, automation::Peers::AutomationHeadingLevel::Level3);
        return heading;
    }

    inline void AddColumns(_In_ controls::Grid const& grid, _In_ std::initializer_list<xaml::GridLength> widths)
    {
        for (auto const width : widths)
        {
            controls::ColumnDefinition column{};
            column.Width(width);
            grid.ColumnDefinitions().Append(column);
        }
    }

    inline xaml::GridLength Star(_In_ double share = 1.0)
    {
        return xaml::GridLength{ share, xaml::GridUnitType::Star };
    }

    inline xaml::GridLength Pixels(_In_ double pixels)
    {
        return xaml::GridLength{ pixels, xaml::GridUnitType::Pixel };
    }

    // A label and value grid, the labels in a column of their own so the values line up.
    inline controls::Grid MakeForm(_In_ double labelWidth)
    {
        controls::Grid form{};
        form.ColumnSpacing(12);
        form.RowSpacing(8);
        AddColumns(form, { Pixels(labelWidth), Star() });
        return form;
    }

    inline void AddFormRow(_In_ controls::Grid const& form, _In_ winrt::hstring const& label, _In_ media::Brush const& brush, _In_ xaml::FrameworkElement const& value, _In_ int32_t column = 0)
    {
        auto row = static_cast<int32_t>(form.RowDefinitions().Size());

        // A form of two pairs a row (label, value, label, value) puts the second pair beside the first.
        if (column > 0 && row > 0)
        {
            --row;
        }
        else
        {
            controls::RowDefinition definition{};
            definition.Height(xaml::GridLengthHelper::Auto());
            form.RowDefinitions().Append(definition);
        }

        auto text = Text(label, brush, 12);
        text.TextWrapping(xaml::TextWrapping::NoWrap);
        controls::Grid::SetRow(text, row);
        controls::Grid::SetColumn(text, column);
        form.Children().Append(text);

        value.VerticalAlignment(xaml::VerticalAlignment::Center);
        controls::Grid::SetRow(value, row);
        controls::Grid::SetColumn(value, column + 1);
        form.Children().Append(value);
    }

    inline controls::StackPanel Row(_In_ double spacing = 8)
    {
        controls::StackPanel row{};
        row.Orientation(controls::Orientation::Horizontal);
        row.Spacing(spacing);
        return row;
    }

    inline canvasText::CanvasTextFormat CanvasFormat(_In_ float size, _In_ bool bold = false)
    {
        canvasText::CanvasTextFormat format{};
        format.FontFamily(L"Segoe UI Variable Text");
        format.FontSize(size);
        format.WordWrapping(canvasText::CanvasWordWrapping::NoWrap);

        if (bold)
        {
            format.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
        }

        return format;
    }

    // A small style from the window's resources.
    inline xaml::Style LookUpStyle(_In_ controls::Grid const& root, _In_ wchar_t const* key)
    {
        return root.Resources().Lookup(winrt::box_value(key)).as<xaml::Style>();
    }

    // The strum shapes, in StrumShape's order. Each has a "Help" string too.
    inline constexpr std::array<wchar_t const*, 5> StrumShapeKeys{ L"StrumShapeEven", L"StrumShapeSpeedingUp", L"StrumShapeSlowingDown", L"StrumShapeEase", L"StrumShapeRake" };

    // A drawing that takes letters, arrows and Page keys of its own, so the window's shortcuts
    // for those keys leave them to it (MainWindowKeyRouting.cpp).
    inline void TakeOwnKeys(_In_ xaml::FrameworkElement const& element)
    {
        element.Tag(winrt::box_value(L"TakesOwnKeys"));
    }

    // Tells a screen reader the drawing's name changed, after the keyboard moved something in it.
    inline void AnnounceName(_In_ xaml::UIElement const& element) noexcept
    {
        try
        {
            if (auto const peer = automation::Peers::FrameworkElementAutomationPeer::FromElement(element))
            {
                peer.RaiseAutomationEvent(automation::Peers::AutomationEvents::LiveRegionChanged);
            }
        }
        catch (...)
        {
        }
    }
}
