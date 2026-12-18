// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "PaletteView.h"

// The tiles in a palette (MIDI Patchbay's Steps pane, MIDI Glass's Add pane): one set of sizes,
// one face and one list row, so the two tools look and behave the same. Each tool keeps its own
// container, its own art and its own clicks and drags; only what a tile looks like is here.
namespace midiapp::palette
{
    // The theme's brushes a tile uses, from whatever keeps the tool's brushes in step with the theme.
    struct TileBrushes
    {
        winrt::Microsoft::UI::Xaml::Media::Brush Face{ nullptr };       // SubtleFillColorSecondaryBrush
        winrt::Microsoft::UI::Xaml::Media::Brush Stroke{ nullptr };     // ControlStrokeColorDefaultBrush
        winrt::Microsoft::UI::Xaml::Media::Brush Secondary{ nullptr };  // TextFillColorSecondaryBrush
    };

    namespace details
    {
        // A quiet rounded face. A Rectangle rather than a Border: a Border's corners are stepped
        // at fractional scaling.
        inline winrt::Microsoft::UI::Xaml::Shapes::Rectangle Face(_In_ double radius, _In_ TileBrushes const& brushes)
        {
            winrt::Microsoft::UI::Xaml::Shapes::Rectangle face{};

            face.RadiusX(radius);
            face.RadiusY(radius);
            face.StrokeThickness(1);
            face.UseLayoutRounding(false);
            face.Fill(brushes.Face);
            face.Stroke(brushes.Stroke);

            return face;
        }

        // Art never grows, and shrinks to fit a smaller box.
        inline winrt::Microsoft::UI::Xaml::Controls::Viewbox FitArt(
            _In_ winrt::Microsoft::UI::Xaml::UIElement const& art,
            _In_ double width,
            _In_ double height)
        {
            namespace controls = winrt::Microsoft::UI::Xaml::Controls;

            controls::Viewbox box{};
            box.Stretch(winrt::Microsoft::UI::Xaml::Media::Stretch::Uniform);
            box.StretchDirection(controls::StretchDirection::DownOnly);
            box.MaxWidth(width);
            box.MaxHeight(height);
            box.HorizontalAlignment(winrt::Microsoft::UI::Xaml::HorizontalAlignment::Center);
            box.VerticalAlignment(winrt::Microsoft::UI::Xaml::VerticalAlignment::Center);
            box.Child(art);

            return box;
        }
    }

    // What a tile shows: its face, its art and its caption. The caller puts it in its own button
    // or list item and gives it its name, tooltip and tag.
    inline winrt::Microsoft::UI::Xaml::Controls::Grid MakeTileContent(
        _In_ PaletteView view,
        _In_ winrt::Microsoft::UI::Xaml::UIElement const& art,
        _In_ winrt::hstring const& caption,
        _In_ TileBrushes const& brushes)
    {
        namespace xaml = winrt::Microsoft::UI::Xaml;
        namespace controls = xaml::Controls;

        auto const& m = MetricsFor(view);

        controls::Grid tile{};
        tile.Width(m.Width);
        tile.Height(m.Height);
        tile.Children().Append(details::Face(6, brushes));

        controls::Grid rows{};
        rows.VerticalAlignment(xaml::VerticalAlignment::Center);

        controls::RowDefinition artRow{};
        artRow.Height(xaml::GridLengthHelper::FromPixels(m.ArtRow));
        rows.RowDefinitions().Append(artRow);

        controls::RowDefinition captionRow{};
        captionRow.Height(xaml::GridLengthHelper::FromPixels(m.CaptionRow));
        rows.RowDefinitions().Append(captionRow);

        if (art != nullptr)
        {
            auto fitted = details::FitArt(art, m.Width - 8, m.ArtRow);
            controls::Grid::SetRow(fitted, 0);
            rows.Children().Append(fitted);
        }

        controls::TextBlock text{};
        text.Text(caption);
        text.FontSize(m.CaptionSize);
        text.LineHeight(m.CaptionLineHeight);
        text.LineStackingStrategy(xaml::LineStackingStrategy::BlockLineHeight);
        text.TextWrapping(m.CaptionLines > 1 ? xaml::TextWrapping::WrapWholeWords : xaml::TextWrapping::NoWrap);
        text.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        text.MaxLines(m.CaptionLines);
        text.TextAlignment(xaml::TextAlignment::Center);
        text.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        text.VerticalAlignment(xaml::VerticalAlignment::Top);
        text.Margin(xaml::ThicknessHelper::FromLengths(3, 1, 3, 0));
        text.Foreground(brushes.Secondary);
        controls::Grid::SetRow(text, 1);
        rows.Children().Append(text);

        tile.Children().Append(rows);

        return tile;
    }

    // A row of the list view: the small face with the art on it, then the name and what it does.
    inline winrt::Microsoft::UI::Xaml::Controls::Grid MakeListRow(
        _In_ winrt::Microsoft::UI::Xaml::UIElement const& art,
        _In_ winrt::hstring const& name,
        _In_ winrt::hstring const& description,
        _In_ TileBrushes const& brushes)
    {
        namespace xaml = winrt::Microsoft::UI::Xaml;
        namespace controls = xaml::Controls;

        controls::Grid row{};
        row.ColumnSpacing(10);
        row.Padding(xaml::ThicknessHelper::FromLengths(0, 4, 0, 4));

        for (auto const width : { xaml::GridLength{ 0, xaml::GridUnitType::Auto },
                                  xaml::GridLength{ 1, xaml::GridUnitType::Star } })
        {
            controls::ColumnDefinition column{};
            column.Width(width);
            row.ColumnDefinitions().Append(column);
        }

        controls::Grid icon{};
        icon.Width(ListIconSize);
        icon.Height(ListIconSize);
        icon.VerticalAlignment(xaml::VerticalAlignment::Top);
        icon.Children().Append(details::Face(5, brushes));

        if (art != nullptr)
        {
            icon.Children().Append(details::FitArt(art, ListIconSize - 6, ListIconSize - 6));
        }

        controls::Grid::SetColumn(icon, 0);
        row.Children().Append(icon);

        controls::StackPanel words{};
        words.Spacing(1);
        words.VerticalAlignment(xaml::VerticalAlignment::Center);

        controls::TextBlock title{};
        title.Text(name);
        title.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        title.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        words.Children().Append(title);

        if (!description.empty())
        {
            controls::TextBlock detail{};
            detail.Text(description);
            detail.FontSize(12);
            detail.TextWrapping(xaml::TextWrapping::WrapWholeWords);
            detail.Foreground(brushes.Secondary);
            words.Children().Append(detail);
        }

        controls::Grid::SetColumn(words, 1);
        row.Children().Append(words);

        return row;
    }
}
