// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Moving around a clip in the editor: the piano roll's scroll bars, its zoom buttons and slider,
// the row height buttons, Follow, the wheel, a pinch, and Ctrl+plus, Ctrl+minus and Ctrl+0. A
// pattern clip shares the scroll bars when its steps don't fit. The arithmetic is in RollView.h,
// so the tests take it as it is.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        using winrt::Windows::System::VirtualKey;
        using winrt::Windows::System::VirtualKeyModifiers;

        constexpr double ZoomStep = 1.25;
        constexpr double RowStep = 1.2;
        constexpr double WheelZoomStep = 1.2;
        constexpr double WheelRowStep = 1.15;

        // A notch of the wheel scrolls this much of the view across, or this many rows.
        constexpr double WheelScrollShare = 0.15;
        constexpr double WheelRows = 3.0;

        // The plus and minus keys on the main part of the keyboard.
        constexpr auto OemPlus = static_cast<VirtualKey>(187);
        constexpr auto OemMinus = static_cast<VirtualKey>(189);

        bool Has(VirtualKeyModifiers modifiers, VirtualKeyModifiers key) noexcept
        {
            return (modifiers & key) == key;
        }
    }

    _Use_decl_annotations_
    void ClipEditorController::WireRollViewCanvas(canvasXaml::CanvasControl const& editorCanvas)
    {
        auto weak = WeakEditor();

        // The bars follow what was drawn, once the drawing has its size.
        editorCanvas.Draw([weak](auto&&, auto&&)
        {
            auto strong = weak.get();

            if (!strong || strong->m_rollBarsQueued)
            {
                return;
            }

            try
            {
                strong->m_rollBarsQueued = strong->EditorQueue().TryEnqueue([weak]()
                {
                    if (auto again = weak.get())
                    {
                        again->m_rollBarsQueued = false;
                        again->UpdateRollViewBars();
                    }
                });
            }
            catch (...)
            {
                strong->m_rollBarsQueued = false;
            }
        });

        // A pinch on a touch screen zooms about the pinch. A touchpad's comes as Ctrl and the
        // wheel, which OnRollViewWheel takes.
        editorCanvas.ManipulationMode(input::ManipulationModes::Scale);
        editorCanvas.ManipulationDelta([weak](auto&&, input::ManipulationDeltaRoutedEventArgs const& args)
        {
            auto strong = weak.get();

            if (!strong)
            {
                return;
            }

            try
            {
                auto const scale = static_cast<double>(args.Delta().Scale);

                if (!strong->EditorShowsPattern() && strong->m_roll.HasClip() && scale > 0.0 && std::abs(scale - 1.0) > 1.0e-4)
                {
                    auto position = args.Position();
                    xaml::UIElement const canvas = strong->m_editorCanvas;

                    if (auto const container = args.Container(); container != nullptr && container != canvas)
                    {
                        position = container.TransformToVisual(canvas).TransformPoint(position);
                    }

                    auto const span = seq::ZoomRollAbout(strong->m_roll.Span(), scale, static_cast<double>(position.X) - seq::PianoRoll::KeysWidth,
                        strong->m_roll.ClipLength(), strong->m_roll.NotesWidth());
                    strong->m_roll.SetSpan(span, static_cast<float>(strong->m_editorCanvas.ActualWidth()), strong->NotesEditorRollHeight());
                    strong->InvalidateEditor();
                }

                args.Handled(true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to zoom the clip editor.")
        });
    }

    void ClipEditorController::SetUpRollView()
    {
        auto weak = WeakEditor();

        // The canvas with a scroll bar under it and one on its right. They take room only while
        // they're shown, so they never sit on the notes or the lanes.
        auto const host = Widgets().EditorCanvasHost;
        host.RowDefinitions().Append(controls::RowDefinition{});
        controls::RowDefinition barRow{};
        barRow.Height(xaml::GridLengthHelper::Auto());
        host.RowDefinitions().Append(barRow);
        host.ColumnDefinitions().Append(controls::ColumnDefinition{});
        controls::ColumnDefinition barColumn{};
        barColumn.Width(xaml::GridLengthHelper::Auto());
        host.ColumnDefinitions().Append(barColumn);

        m_editorAcrossBar = primitives::ScrollBar{};
        m_editorAcrossBar.Orientation(controls::Orientation::Horizontal);
        m_editorAcrossBar.IndicatorMode(primitives::ScrollingIndicatorMode::MouseIndicator);
        m_editorAcrossBar.Minimum(0);
        m_editorAcrossBar.Visibility(xaml::Visibility::Collapsed);
        controls::Grid::SetRow(m_editorAcrossBar, 1);
        host.Children().Append(m_editorAcrossBar);

        m_editorDownBar = primitives::ScrollBar{};
        m_editorDownBar.Orientation(controls::Orientation::Vertical);
        m_editorDownBar.IndicatorMode(primitives::ScrollingIndicatorMode::MouseIndicator);
        m_editorDownBar.Minimum(0);
        m_editorDownBar.Visibility(xaml::Visibility::Collapsed);
        controls::Grid::SetColumn(m_editorDownBar, 1);
        host.Children().Append(m_editorDownBar);

        m_editorAcrossBar.ValueChanged([weak](auto&&, primitives::RangeBaseValueChangedEventArgs const& args)
        {
            auto strong = weak.get();

            if (!strong || strong->m_updatingRollBars)
            {
                return;
            }

            try
            {
                if (strong->EditorShowsPattern())
                {
                    strong->m_pattern.ScrollTo(static_cast<float>(args.NewValue()), strong->m_pattern.Down().Value);
                }
                else
                {
                    auto span = strong->m_roll.Span();
                    span.ScrollTick = args.NewValue();
                    strong->m_roll.SetSpan(span, static_cast<float>(strong->m_editorCanvas.ActualWidth()), strong->NotesEditorRollHeight());
                }

                strong->m_editorCanvas.Invalidate();
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to scroll the clip editor across.")
        });

        m_editorDownBar.ValueChanged([weak](auto&&, primitives::RangeBaseValueChangedEventArgs const& args)
        {
            auto strong = weak.get();

            if (!strong || strong->m_updatingRollBars)
            {
                return;
            }

            try
            {
                if (strong->EditorShowsPattern())
                {
                    strong->m_pattern.ScrollTo(strong->m_pattern.Across().Value, static_cast<float>(args.NewValue()));
                }
                else
                {
                    auto rows = strong->m_roll.Rows();
                    rows.TopNote = 127.0 - args.NewValue();
                    strong->m_roll.SetRows(rows, static_cast<float>(strong->m_editorCanvas.ActualWidth()), strong->NotesEditorRollHeight());
                }

                strong->m_editorCanvas.Invalidate();
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to scroll the clip editor down.")
        });

        // The zoom and row controls, at the right end of the notes toolbar.
        auto const buttonStyle = ResourceRoot().Resources().Lookup(winrt::box_value(L"SubtleSmallButtonStyle")).as<xaml::Style>();
        auto const toggleStyle = ResourceRoot().Resources().Lookup(winrt::box_value(L"SubtleSmallToggleStyle")).as<xaml::Style>();
        auto const labelStyle = ResourceRoot().Resources().Lookup(winrt::box_value(L"TransportLabelStyle")).as<xaml::Style>();

        auto const describe = [](xaml::UIElement const& element, wchar_t const* nameKey, wchar_t const* tipKey)
        {
            automation::AutomationProperties::SetName(element, res::GetString(nameKey));
            controls::ToolTipService::SetToolTip(element, winrt::box_value(res::GetString(tipKey)));
        };

        auto const button = [&](wchar_t const* glyph, wchar_t const* nameKey, wchar_t const* tipKey, auto action)
        {
            controls::Button made{};
            made.Style(buttonStyle);
            made.Width(28);
            made.Padding(xaml::Thickness{ 0, 0, 0, 0 });

            controls::FontIcon icon{};
            icon.Glyph(glyph);
            icon.FontSize(12);
            made.Content(icon);

            describe(made, nameKey, tipKey);
            made.Click([weak, action](auto&&, auto&&)
            {
                if (auto strong = weak.get())
                {
                    action(*strong);
                }
            });

            return made;
        };

        auto const separator = [divider = Widgets().NoteToolsSeparator.Fill()]()
        {
            shapes::Rectangle line{};
            line.Width(1);
            line.Height(20);
            line.Margin(xaml::Thickness{ 2, 0, 2, 0 });
            line.Fill(divider);
            return line;
        };

        controls::StackPanel strip{};
        strip.Orientation(controls::Orientation::Horizontal);
        strip.Spacing(4);
        strip.VerticalAlignment(xaml::VerticalAlignment::Center);
        strip.Margin(xaml::Thickness{ 8, 0, 0, 0 });

        auto const group = []()
        {
            controls::StackPanel panel;
            panel.Orientation(controls::Orientation::Horizontal);
            panel.Spacing(4);
            panel.VerticalAlignment(xaml::VerticalAlignment::Center);
            return panel;
        };
        auto const zoom = group();
        strip.Children().Append(zoom);
        zoom.Children().Append(button(L"\uE71F", L"RollZoomOutName", L"RollZoomOutTip", [](ClipEditorController& window) { window.ZoomRoll(1.0 / ZoomStep); }));

        m_rollZoomSlider = controls::Slider{};
        m_rollZoomSlider.Width(96);
        m_rollZoomSlider.Minimum(0);
        m_rollZoomSlider.Maximum(100);
        m_rollZoomSlider.StepFrequency(1);
        m_rollZoomSlider.SmallChange(4);
        m_rollZoomSlider.LargeChange(16);
        m_rollZoomSlider.IsThumbToolTipEnabled(false);
        m_rollZoomSlider.VerticalAlignment(xaml::VerticalAlignment::Center);
        describe(m_rollZoomSlider, L"RollZoomSliderName", L"RollZoomSliderTip");
        m_rollZoomSlider.ValueChanged([weak](auto&&, primitives::RangeBaseValueChangedEventArgs const& args)
        {
            auto strong = weak.get();

            if (!strong || strong->m_updatingRollBars || !strong->m_roll.HasClip())
            {
                return;
            }

            auto const current = strong->m_roll.Span().PixelsPerTick;
            strong->ZoomRoll(seq::RollSliderToZoom(args.NewValue()) / current);
        });
        zoom.Children().Append(m_rollZoomSlider);

        zoom.Children().Append(button(L"\uE8A3", L"RollZoomInName", L"RollZoomInTip", [](ClipEditorController& window) { window.ZoomRoll(ZoomStep); }));
        zoom.Children().Append(button(L"\uE9A6", L"RollFitName", L"RollFitTip", [](ClipEditorController& window) { window.FitRoll(); }));
        auto const rows = group();
        strip.Children().Append(rows);
        rows.Children().Append(separator());

        controls::TextBlock rowsLabel{};
        rowsLabel.Style(labelStyle);
        rowsLabel.Text(res::GetString(L"RollRowsLabel"));
        automation::AutomationProperties::SetAccessibilityView(rowsLabel, automation::Peers::AccessibilityView::Raw);
        rows.Children().Append(rowsLabel);

        rows.Children().Append(button(L"\uE738", L"RollRowsShorterName", L"RollRowsShorterTip", [](ClipEditorController& window) { window.ZoomRollRows(1.0 / RowStep); }));
        rows.Children().Append(button(L"\uE710", L"RollRowsTallerName", L"RollRowsTallerTip", [](ClipEditorController& window) { window.ZoomRollRows(RowStep); }));
        auto const preview = group();
        strip.Children().Append(preview);
        preview.Children().Append(separator());

        primitives::ToggleButton follow{};
        follow.Style(toggleStyle);
        follow.Content(winrt::box_value(res::GetString(L"RollFollowText")));
        follow.IsChecked(seq::AppSettings::Current().RollFollowPlayhead());
        describe(follow, L"RollFollowName", L"RollFollowTip");
        follow.Click([](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                if (auto const toggle = sender.try_as<primitives::ToggleButton>())
                {
                    seq::AppSettings::Current().RollFollowPlayhead(toggle.IsChecked() != nullptr && toggle.IsChecked().GetBoolean());
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change whether the piano roll follows the playhead.")
        });
        preview.Children().Append(follow);

        // Play notes when selecting or moving them (MainWindowPreview.cpp).
        AddHearNotesToggle(preview, toggleStyle);

        auto const toolbar = Widgets().NoteToolbar;
        controls::ColumnDefinition stripColumn{};
        stripColumn.Width(xaml::GridLengthHelper::Auto());
        toolbar.ColumnDefinitions().Append(stripColumn);
        controls::Grid::SetColumn(strip, static_cast<int32_t>(toolbar.ColumnDefinitions().Size() - 1));
        toolbar.Children().Append(strip);
    }

    void ClipEditorController::OpenRollView() noexcept
    {
        try
        {
            if (m_editorCanvas == nullptr || !m_roll.HasClip() || m_editorCanvas.ActualHeight() <= 1)
            {
                return;
            }

            auto const perBar = App().m_doc.Meter.empty() ? seq::TicksPerBar(seq::MeterChange{}) : seq::TicksPerBar(App().m_doc.Meter.front());
            m_roll.OpenView(static_cast<float>(m_editorCanvas.ActualWidth()), NotesEditorRollHeight(), perBar, m_roll.Playhead());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the clip in the editor.")
    }

    void ClipEditorController::UpdateRollViewBars() noexcept
    {
        if (m_editorAcrossBar == nullptr || m_editorDownBar == nullptr)
        {
            return;
        }

        m_updatingRollBars = true;

        try
        {
            auto const show = [](primitives::ScrollBar const& bar, bool visible)
            {
                auto const value = visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;

                if (bar.Visibility() != value)
                {
                    bar.Visibility(value);
                }
            };

            auto const set = [](primitives::ScrollBar const& bar, double value, double maximum, double viewport)
            {
                bar.Maximum(std::max(0.0, maximum));
                bar.ViewportSize(std::max(1.0, viewport));
                bar.LargeChange(std::max(1.0, viewport * 0.9));
                bar.SmallChange(std::max(1.0, viewport * 0.1));
                bar.Value(std::clamp(value, 0.0, std::max(0.0, maximum)));
            };

            auto const editorOpen = !ClipId().empty() && !EditorShowsGenerator();

            if (editorOpen && EditorShowsPattern())
            {
                auto const across = m_pattern.Across();
                auto const down = m_pattern.Down();

                set(m_editorAcrossBar, across.Value, across.Maximum, across.Viewport);
                set(m_editorDownBar, down.Value, down.Maximum, down.Viewport);
                m_editorAcrossBar.Margin(xaml::Thickness{ seq::PatternEditor::LaneHeaderWidth, 0, 0, 0 });
                m_editorDownBar.Margin(xaml::Thickness{ 0, seq::PatternEditor::TitleHeight + seq::PatternEditor::NumbersHeight, 0, seq::PatternEditor::FooterHeight });
                automation::AutomationProperties::SetName(m_editorAcrossBar, res::GetString(L"PatternAcrossBarName"));
                automation::AutomationProperties::SetName(m_editorDownBar, res::GetString(L"PatternDownBarName"));
                show(m_editorAcrossBar, across.Maximum > 0.5f);
                show(m_editorDownBar, down.Maximum > 0.5f);
            }
            else if (editorOpen && m_roll.HasClip())
            {
                auto const span = m_roll.Span();
                auto const width = m_roll.NotesWidth();
                auto const visible = width / span.PixelsPerTick;
                auto const extent = seq::RollExtent(m_roll.ClipLength(), width, span.PixelsPerTick);
                set(m_editorAcrossBar, span.ScrollTick, extent - visible, visible);

                auto const rows = m_roll.Rows();
                auto const height = m_roll.NotesHeight();
                set(m_editorDownBar, seq::RollRowsScrollValue(rows), seq::RollRowsScrollMaximum(rows, height), seq::RollVisibleRows(rows, height));

                // Beside the notes only, not the keys, the ruler, the velocity lane or the clip's lanes.
                auto const below = std::max(0.0, m_editorCanvas.ActualHeight() - (static_cast<double>(seq::PianoRoll::RulerHeight) + height));
                m_editorAcrossBar.Margin(xaml::Thickness{ seq::PianoRoll::KeysWidth, 0, 0, 0 });
                m_editorDownBar.Margin(xaml::Thickness{ 0, seq::PianoRoll::RulerHeight, 0, below });
                automation::AutomationProperties::SetName(m_editorAcrossBar, res::GetString(L"RollAcrossBarName"));
                automation::AutomationProperties::SetName(m_editorDownBar, res::GetString(L"RollDownBarName"));
                show(m_editorAcrossBar, true);
                show(m_editorDownBar, seq::RollRowsScrollMaximum(rows, height) > 0.0);

                if (m_rollZoomSlider != nullptr)
                {
                    m_rollZoomSlider.Value(seq::RollZoomToSlider(span.PixelsPerTick));
                }
            }
            else
            {
                show(m_editorAcrossBar, false);
                show(m_editorDownBar, false);
            }
        }
        catch (...)
        {
        }

        m_updatingRollBars = false;
    }

    _Use_decl_annotations_
    void ClipEditorController::FollowRollPlayhead(int64_t playhead) noexcept
    {
        try
        {
            if (!seq::AppSettings::Current().RollFollowPlayhead() || App().m_engine == nullptr || !App().m_engine->IsPlaying() ||
                m_editorGesture || m_roll.InGesture() || !m_roll.HasClip() || EditorShowsPattern() || EditorShowsGenerator())
            {
                return;
            }

            auto const span = m_roll.Span();

            if (auto const page = seq::FollowRollPlayhead(span, m_roll.NotesWidth(), playhead, m_roll.ClipLength()); page.has_value())
            {
                m_roll.SetSpan(seq::RollSpan{ *page, span.PixelsPerTick }, static_cast<float>(m_editorCanvas.ActualWidth()), NotesEditorRollHeight());
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    bool ClipEditorController::OnRollViewWheel(input::PointerRoutedEventArgs const& args)
    {
        auto const point = args.GetCurrentPoint(m_editorCanvas);
        auto const properties = point.Properties();
        auto const delta = properties.MouseWheelDelta();
        auto const horizontal = properties.IsHorizontalMouseWheel();
        auto const modifiers = args.KeyModifiers();
        auto const shift = Has(modifiers, VirtualKeyModifiers::Shift);
        auto const control = Has(modifiers, VirtualKeyModifiers::Control);
        auto const alt = Has(modifiers, VirtualKeyModifiers::Menu);

        if (EditorShowsPattern())
        {
            // A horizontal wheel, or Shift, scrolls across when the steps don't fit.
            auto changed = false;

            if ((shift || horizontal) && m_pattern.Across().Maximum > 0.0f)
            {
                changed = m_pattern.WheelAcross(horizontal ? delta : -delta);
            }
            else if (!horizontal)
            {
                changed = m_pattern.Wheel(delta);
            }

            if (changed)
            {
                InvalidateEditor();
            }

            return true;
        }

        if (!m_roll.HasClip())
        {
            return false;
        }

        auto const width = static_cast<float>(m_editorCanvas.ActualWidth());
        auto const height = NotesEditorRollHeight();
        auto const steps = static_cast<double>(delta) / 120.0;
        auto const position = point.Position();

        if (!horizontal && ((control && shift) || alt))
        {
            auto const rows = seq::ZoomRollRowsAbout(m_roll.Rows(), std::pow(WheelRowStep, steps),
                static_cast<double>(position.Y) - seq::PianoRoll::RulerHeight, m_roll.NotesHeight());
            m_roll.SetRows(rows, width, height);
        }
        else if (control && !horizontal)
        {
            // A touchpad's pinch comes this way too, in small steps.
            auto const span = seq::ZoomRollAbout(m_roll.Span(), std::pow(WheelZoomStep, steps), static_cast<double>(position.X) - seq::PianoRoll::KeysWidth,
                m_roll.ClipLength(), m_roll.NotesWidth());
            m_roll.SetSpan(span, width, height);
        }
        else if (shift || horizontal)
        {
            // A horizontal wheel or a two-finger swipe goes the way the fingers go; Shift and the
            // wheel up goes back toward the start.
            auto span = m_roll.Span();
            auto const direction = horizontal ? 1.0 : -1.0;
            span.ScrollTick += direction * steps * m_roll.NotesWidth() * WheelScrollShare / span.PixelsPerTick;
            m_roll.SetSpan(span, width, height);
        }
        else
        {
            auto rows = m_roll.Rows();
            rows.TopNote += steps * WheelRows;
            m_roll.SetRows(rows, width, height);
        }

        InvalidateEditor();
        return true;
    }

    _Use_decl_annotations_
    bool ClipEditorController::OnRollViewKeyDown(VirtualKey key, bool control, bool shift)
    {
        if (!control)
        {
            return false;
        }

        // Shift too, because on many keyboards plus is Shift and the equals key.
        if (key == VirtualKey::Add || key == OemPlus)
        {
            ZoomRoll(ZoomStep);
            return true;
        }

        if (key == VirtualKey::Subtract || key == OemMinus)
        {
            ZoomRoll(1.0 / ZoomStep);
            return true;
        }

        if (!shift && (key == VirtualKey::Number0 || key == VirtualKey::NumberPad0))
        {
            FitRoll();
            return true;
        }

        return false;
    }

    _Use_decl_annotations_
    void ClipEditorController::ZoomRoll(double factor) noexcept
    {
        try
        {
            if (!m_roll.HasClip() || m_editorCanvas == nullptr)
            {
                return;
            }

            auto const span = m_roll.Span();
            auto const anchor = seq::RollZoomAnchor(span, m_roll.NotesWidth(), m_roll.Playhead());
            m_roll.SetSpan(seq::ZoomRollAbout(span, factor, anchor, m_roll.ClipLength(), m_roll.NotesWidth()),
                static_cast<float>(m_editorCanvas.ActualWidth()), NotesEditorRollHeight());
            InvalidateEditor();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to zoom the piano roll.")
    }

    _Use_decl_annotations_
    void ClipEditorController::ZoomRollRows(double factor) noexcept
    {
        try
        {
            if (!m_roll.HasClip() || m_editorCanvas == nullptr)
            {
                return;
            }

            auto const height = m_roll.NotesHeight();
            m_roll.SetRows(seq::ZoomRollRowsAbout(m_roll.Rows(), factor, height / 2.0, height),
                static_cast<float>(m_editorCanvas.ActualWidth()), NotesEditorRollHeight());
            InvalidateEditor();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the piano roll's row height.")
    }

    void ClipEditorController::FitRoll() noexcept
    {
        try
        {
            if (!m_roll.HasClip() || m_editorCanvas == nullptr)
            {
                return;
            }

            m_roll.FitToClip(static_cast<float>(m_editorCanvas.ActualWidth()), NotesEditorRollHeight());
            InvalidateEditor();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to fit the clip in the piano roll.")
    }
}
