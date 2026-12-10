// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Picture tiles and the small pictures on them (comp 12): Block chords' What to play and Voicing,
// and the Arpeggiator's Order, plus the roll of one pass both panels show.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "MainWindowGeneratorPictures.h"
#include "MainWindowStrumParts.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation::genpictures
{
    _Use_decl_annotations_
    void DrawLadder(
        canvas::CanvasDrawingSession const& ds,
        ::midisequencer::Palette const& colors,
        float width,
        float height,
        bool chosen,
        int32_t rows,
        std::vector<int32_t> const& lit,
        winrt::hstring const& mark)
    {
        rows = std::max(2, rows);
        auto const stroke = chosen ? colors.Accent : colors.Text2;
        auto const gap = (height - 8.0f) / static_cast<float>(rows - 1);

        for (int32_t i = 0; i < rows; ++i)
        {
            auto const y = height - 4.0f - static_cast<float>(i) * gap;
            auto const on = std::find(lit.begin(), lit.end(), i) != lit.end();
            ds.DrawLine(6.0f, y, width - 6.0f, y, colors.Divider, 1.0f);

            if (on)
            {
                ds.FillRoundedRectangle(width / 2.0f - 12.0f, y - 3.0f, 24.0f, 6.0f, 3.0f, 3.0f, stroke);
            }
            else
            {
                ds.DrawRoundedRectangle(width / 2.0f - 12.0f, y - 3.0f, 24.0f, 6.0f, 3.0f, 3.0f, ::midisequencer::WithAlpha(colors.Text3, 0.45), 1.0f);
            }
        }

        if (!mark.empty())
        {
            auto format = strumparts::CanvasFormat(9);
            ds.DrawText(mark, 2.0f, -1.0f, colors.Text2, format);
        }
    }

    _Use_decl_annotations_
    void DrawContour(
        canvas::CanvasDrawingSession const& ds,
        ::midisequencer::Palette const& colors,
        float width,
        float height,
        bool chosen,
        std::vector<int32_t> const& points)
    {
        if (points.empty())
        {
            return;
        }

        auto const stroke = chosen ? colors.Accent : colors.Text2;
        auto const most = static_cast<float>(std::max(1, *std::max_element(points.begin(), points.end())));
        auto const step = (width - 12.0f) / static_cast<float>(std::max<size_t>(1, points.size() - 1));
        auto const at = [&](size_t i)
        {
            return foundation::Numerics::float2{ 6.0f + static_cast<float>(i) * step, height - 5.0f - static_cast<float>(points[i]) / most * (height - 10.0f) };
        };

        canvasGeometry::CanvasStrokeStyle round{};
        round.LineJoin(canvasGeometry::CanvasLineJoin::Round);

        for (size_t i = 1; i < points.size(); ++i)
        {
            ds.DrawLine(at(i - 1), at(i), stroke, 1.6f, round);
        }

        for (size_t i = 0; i < points.size(); ++i)
        {
            ds.FillCircle(at(i), 2.4f, stroke);
        }
    }

    _Use_decl_annotations_
    float PassRollY(float height, bool labeled, uint8_t low, uint8_t high, uint8_t number) noexcept
    {
        auto const top = labeled ? 22.0f : 6.0f;
        auto const lo = static_cast<float>(std::min(low, high)) - 2.0f;
        auto const hi = static_cast<float>(std::max(low, high)) + 2.0f;
        return height - 6.0f - (static_cast<float>(number) - lo) / (hi - lo) * (height - 6.0f - top);
    }

    _Use_decl_annotations_
    void DrawPassRoll(
        canvas::CanvasDrawingSession const& ds,
        ::midisequencer::Palette const& colors,
        float width,
        float height,
        std::vector<RollNote> const& notes,
        int64_t length,
        int64_t beatTicks,
        int64_t barTicks,
        std::vector<RollLabel> const& labels,
        int64_t playhead)
    {
        ds.FillRoundedRectangle(0, 0, width, height, 6.0f, 6.0f, colors.RollBackground);

        length = std::max<int64_t>(1, length);
        auto const xOf = [&](int64_t tick) { return static_cast<float>(tick) / static_cast<float>(length) * width; };

        // A line each beat, stronger each bar.
        if (beatTicks > 0 && length / beatTicks <= 512)
        {
            for (int64_t tick = 0; tick <= length; tick += beatTicks)
            {
                auto const bar = barTicks > 0 && tick % barTicks == 0;
                ds.DrawLine(xOf(tick), 0, xOf(tick), height, colors.Divider, bar ? 1.5f : 0.6f);
            }
        }

        auto const labeled = !labels.empty();

        if (!notes.empty())
        {
            auto low = notes.front().Number;
            auto high = notes.front().Number;

            for (auto const& note : notes)
            {
                low = std::min(low, note.Number);
                high = std::max(high, note.Number);
            }

            for (auto const& note : notes)
            {
                auto const x = xOf(note.Tick) + 1.0f;
                auto const w = std::max(3.0f, xOf(note.Tick + note.Length) - xOf(note.Tick) - 2.0f);
                ds.FillRoundedRectangle(x, PassRollY(height, labeled, low, high, note.Number) - 3.0f, std::min(w, width - x), 6.0f, 2.0f, 2.0f,
                    ::midisequencer::WithAlpha(colors.Accent, 0.5 + 0.5 * std::clamp(note.Loudness, 0.0, 1.0)));
            }
        }

        auto format = strumparts::CanvasFormat(11, true);

        for (auto const& label : labels)
        {
            ds.DrawText(winrt::hstring{ label.Text }, xOf(label.Tick) + 4.0f, 3.0f, colors.Text2, format);
        }

        if (playhead >= 0 && playhead < length)
        {
            ds.DrawLine(xOf(playhead), 0, xOf(playhead), height, colors.Playhead, 2.0f);
        }
    }
}

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    xaml::FrameworkElement ClipEditorController::MakePictureTiles(
        winrt::hstring const& name,
        std::vector<PictureTile> const& tiles,
        size_t columns,
        size_t selected,
        foundation::Size picture,
        std::wstring const& focusKey,
        std::function<void(size_t)> const& choose)
    {
        using namespace strumparts;

        auto const weak = WeakEditor();
        auto const label = App().BrushFor(App().m_palette.Text2);
        auto const tileStyle = LookUpStyle(ResourceRoot(), L"SourceTileStyle");
        auto const group = winrt::hstring{ L"tiles:" + focusKey };
        auto const count = tiles.size();
        columns = std::max<size_t>(1, std::min(columns, std::max<size_t>(1, count)));

        controls::Grid grid{};
        grid.ColumnSpacing(6);
        grid.RowSpacing(6);
        grid.TabFocusNavigation(input::KeyboardNavigationMode::Once);
        automation::AutomationProperties::SetName(grid, name);

        for (size_t i = 0; i < columns; ++i)
        {
            controls::ColumnDefinition column{};
            column.Width(Star());
            grid.ColumnDefinitions().Append(column);
        }

        for (size_t i = 0; i < (count + columns - 1) / columns; ++i)
        {
            controls::RowDefinition row{};
            row.Height(xaml::GridLengthHelper::Auto());
            grid.RowDefinitions().Append(row);
        }

        auto const buttons = std::make_shared<std::vector<winrt::weak_ref<controls::RadioButton>>>();

        for (size_t i = 0; i < count; ++i)
        {
            auto const& tile = tiles[i];
            auto const chosen = i == selected;

            canvasXaml::CanvasControl drawing{};
            drawing.ClearColor(winrt::Microsoft::UI::Colors::Transparent());
            drawing.Width(picture.Width);
            drawing.Height(picture.Height);
            drawing.IsHitTestVisible(false);
            drawing.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            drawing.Draw([weak, draw = tile.Draw, chosen](canvasXaml::CanvasControl const& sender, canvasXaml::CanvasDrawEventArgs const& args)
            {
                try
                {
                    if (auto s = weak.get(); s && draw)
                    {
                        draw(args.DrawingSession(), s->App().m_palette, static_cast<float>(sender.ActualWidth()), static_cast<float>(sender.ActualHeight()), chosen);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to draw a picture tile.")
            });
            WatchGeneratorCanvas(drawing, L"generatorTile");
            m_generatorTiles.push_back(drawing);

            controls::StackPanel face{};
            face.Spacing(3);
            face.Children().Append(drawing);
            auto caption = Text(tile.Name, label, 11);
            caption.TextWrapping(xaml::TextWrapping::NoWrap);
            caption.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            face.Children().Append(caption);

            controls::RadioButton button{};
            button.Style(tileStyle);
            button.Height(picture.Height + 30.0f);
            button.Padding(xaml::Thickness{ 2, 4, 2, 4 });
            button.GroupName(group);
            button.Content(face);
            button.IsChecked(chosen);
            automation::AutomationProperties::SetName(button, tile.Name);
            automation::AutomationProperties::SetHelpText(button, tile.Help.empty() ? name : tile.Help);
            automation::AutomationProperties::SetPositionInSet(button, static_cast<int32_t>(i) + 1);
            automation::AutomationProperties::SetSizeOfSet(button, static_cast<int32_t>(count));

            if (!tile.Help.empty())
            {
                controls::ToolTipService::SetToolTip(button, winrt::box_value(tile.Help));
            }

            buttons->push_back(winrt::make_weak(button));

            auto const key = focusKey + L":" + std::to_wstring(i);
            RefocusIfAsked(button, key);

            button.Checked([choose, chosen, i](auto&&, auto&&)
            {
                try
                {
                    if (!chosen && choose)
                    {
                        choose(i);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to choose a tile.")
            });

            button.KeyDown([weak, buttons, i, columns, focusKey](auto&&, input::KeyRoutedEventArgs const& args)
            {
                try
                {
                    using winrt::Windows::System::VirtualKey;

                    int32_t by{ 0 };

                    switch (args.Key())
                    {
                    case VirtualKey::Left: by = -1; break;
                    case VirtualKey::Right: by = 1; break;
                    case VirtualKey::Up: by = -static_cast<int32_t>(columns); break;
                    case VirtualKey::Down: by = static_cast<int32_t>(columns); break;
                    default: return;
                    }

                    args.Handled(true);
                    auto const next = static_cast<int32_t>(i) + by;

                    if (next < 0 || next >= static_cast<int32_t>(buttons->size()))
                    {
                        return;
                    }

                    if (auto const target = (*buttons)[static_cast<size_t>(next)].get())
                    {
                        if (auto s = weak.get())
                        {
                            s->AskToRefocus(focusKey + L":" + std::to_wstring(next));
                        }

                        target.Focus(xaml::FocusState::Keyboard);
                        target.IsChecked(true);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to move between tiles.")
            });

            controls::Grid::SetColumn(button, static_cast<int32_t>(i % columns));
            controls::Grid::SetRow(button, static_cast<int32_t>(i / columns));
            grid.Children().Append(button);
        }

        return grid;
    }
}
