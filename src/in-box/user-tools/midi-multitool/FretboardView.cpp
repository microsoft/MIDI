// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "FretboardView.h"
#include "CalcPitch.h"
#include "StringResources.h"
#include "ThemeBrushes.h"

namespace res = ::midimultitool::resources;
namespace automation = ::winrt::Microsoft::UI::Xaml::Automation;

namespace midimultitool::ui
{
    namespace
    {
        constexpr double NameWidth = 30.0;
        constexpr double OpenWidth = 40.0;
        constexpr double FretWidth = 44.0;
        constexpr double RowHeight = 30.0;
        constexpr double NumberHeight = 18.0;

        media::Brush Brush(_In_ wchar_t const* key)
        {
            return ::midiapp::ThemeBrushes::Current().Get(key);
        }

        double FretX(_In_ int32_t fret) noexcept
        {
            return NameWidth + OpenWidth + FretWidth * fret;
        }

        xaml::Shapes::Line MakeLine(_In_ double x1, _In_ double y1, _In_ double x2, _In_ double y2, _In_ double thickness, _In_ media::Brush const& brush)
        {
            xaml::Shapes::Line line{};
            line.X1(x1);
            line.Y1(y1);
            line.X2(x2);
            line.Y2(y2);
            line.StrokeThickness(thickness);
            line.Stroke(brush);
            line.IsHitTestVisible(false);
            return line;
        }
    }

    _Use_decl_annotations_
    FretboardView::FretboardView(winrt::hstring const& name, std::function<void()> const& changed) :
        m_name(name),
        m_changed(changed)
    {
        m_root = controls::Grid{};
        m_root.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        automation::AutomationProperties::SetName(m_root, name);

        m_lines = controls::Canvas{};
        m_lines.IsHitTestVisible(false);
        m_places = controls::Grid{};

        m_root.Children().Append(m_lines);
        m_root.Children().Append(m_places);

        m_tuning = ::midiapp::TuningInfo(::midiapp::StringTuning::GuitarStandard);
        Build();
    }

    _Use_decl_annotations_
    void FretboardView::SetTuning(::midiapp::StringTuningInfo const& tuning, int32_t capo, uint8_t middleCOctave)
    {
        m_tuning = tuning;
        m_capo = capo;
        m_middleC = middleCOctave;
        Build();
    }

    void FretboardView::Build()
    {
        auto const strings = static_cast<size_t>(m_tuning.Count);
        auto const width = FretX(Frets);
        auto const height = RowHeight * strings + NumberHeight;

        m_current = {};
        m_current.Count = m_tuning.Count;
        m_current.Frets.fill(-1);

        m_root.Width(width);
        m_root.Height(height);
        m_lines.Width(width);
        m_lines.Height(height);
        m_lines.Children().Clear();
        m_places.Children().Clear();
        m_places.RowDefinitions().Clear();
        m_places.ColumnDefinitions().Clear();
        m_buttons.assign(strings, {});

        auto const quiet = Brush(L"TextFillColorTertiaryBrush");
        auto const wire = Brush(L"ControlStrongStrokeColorDisabledBrush");

        // inlay dots, between the middle strings
        auto const middle = RowHeight * strings / 2.0;

        for (int32_t fret = 1; fret <= Frets; ++fret)
        {
            auto const dots = fret % 12 == 0 ? 2 : ((fret % 12 == 3 || fret % 12 == 5 || fret % 12 == 7 || fret % 12 == 9) ? 1 : 0);

            for (int32_t d = 0; d < dots; ++d)
            {
                xaml::Shapes::Ellipse dot{};
                dot.Width(10);
                dot.Height(10);
                dot.Fill(wire);
                dot.IsHitTestVisible(false);
                auto const y = dots == 2 ? middle + (d == 0 ? -RowHeight : RowHeight) : middle;
                controls::Canvas::SetLeft(dot, FretX(fret) - FretWidth / 2.0 - 5.0);
                controls::Canvas::SetTop(dot, y - 5.0);
                m_lines.Children().Append(dot);
            }
        }

        // the frets, or none on a bowed instrument, and the nut
        if (m_tuning.Fretted)
        {
            for (int32_t fret = 1; fret <= Frets; ++fret)
            {
                m_lines.Children().Append(MakeLine(FretX(fret), RowHeight / 2.0, FretX(fret), RowHeight * strings - RowHeight / 2.0, 2.0, wire));
            }
        }

        m_lines.Children().Append(MakeLine(FretX(0), RowHeight / 2.0 - 2.0, FretX(0), RowHeight * strings - RowHeight / 2.0 + 2.0, m_capo > 0 ? 6.0 : 4.0, Brush(L"TextFillColorSecondaryBrush")));

        // the strings, a short one from where it starts
        for (size_t s = 0; s < strings; ++s)
        {
            auto const y = RowHeight * s + RowHeight / 2.0;
            auto const from = static_cast<int32_t>(s) == m_tuning.ShortString ? FretX(m_tuning.ShortStart) : NameWidth + OpenWidth / 2.0;
            m_lines.Children().Append(MakeLine(from, y, FretX(Frets), y, 1.0 + 0.3 * static_cast<double>(s), quiet));
        }

        // the grid of places
        for (size_t s = 0; s <= strings; ++s)
        {
            controls::RowDefinition row{};
            row.Height(xaml::GridLengthHelper::FromPixels(s < strings ? RowHeight : NumberHeight));
            m_places.RowDefinitions().Append(row);
        }

        for (int32_t column = 0; column <= Frets + 1; ++column)
        {
            controls::ColumnDefinition definition{};
            definition.Width(xaml::GridLengthHelper::FromPixels(column == 0 ? NameWidth : (column == 1 ? OpenWidth : FretWidth)));
            m_places.ColumnDefinitions().Append(definition);
        }

        for (size_t s = 0; s < strings; ++s)
        {
            controls::TextBlock name{};
            name.Text(m_tuning.TabNames[s]);
            name.FontSize(12);
            name.Foreground(Brush(L"TextFillColorSecondaryBrush"));
            name.VerticalAlignment(xaml::VerticalAlignment::Center);
            automation::AutomationProperties::SetAccessibilityView(name, automation::Peers::AccessibilityView::Raw);
            controls::Grid::SetRow(name, static_cast<int32_t>(s));
            m_places.Children().Append(name);

            for (int32_t fret = 0; fret <= Frets; ++fret)
            {
                controls::Primitives::ToggleButton button{};
                button.Width(fret == 0 ? 30.0 : 34.0);
                button.Height(24);
                button.MinWidth(0);
                button.MinHeight(0);
                button.Padding(xaml::Thickness{ 0 });
                button.FontSize(10);
                button.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(12));
                button.BorderThickness(xaml::Thickness{ 0 });
                button.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                button.VerticalAlignment(xaml::VerticalAlignment::Center);
                controls::Grid::SetRow(button, static_cast<int32_t>(s));
                controls::Grid::SetColumn(button, fret + 1);

                auto const note = ::midiapp::FretNote(m_tuning, s, fret, m_capo);

                if (!note)
                {
                    button.IsEnabled(false);
                    button.Opacity(0);
                }
                else
                {
                    auto const noteName = ::midicalc::NoteName(*note, m_middleC, false);
                    automation::AutomationProperties::SetName(button, fret == 0
                        ? res::FormatString(L"FretOpenName", std::wstring_view{ m_tuning.TabNames[s] }, noteName)
                        : res::FormatString(L"FretPlaceName", std::wstring_view{ m_tuning.TabNames[s] }, fret, noteName));
                    controls::ToolTipService::SetToolTip(button, winrt::box_value(winrt::hstring{ noteName }));
                }

                button.Checked([this, s, fret](auto&&, auto&&) { Toggle(s, fret, true); });
                button.Unchecked([this, s, fret](auto&&, auto&&) { Toggle(s, fret, false); });

                m_buttons[s].push_back(button);
                m_places.Children().Append(button);
            }
        }

        // fret numbers along the bottom
        for (int32_t fret = 0; fret <= Frets; ++fret)
        {
            controls::TextBlock number{};
            number.Text(winrt::to_hstring(fret + m_capo));
            number.FontSize(10);
            number.Foreground(quiet);
            number.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            automation::AutomationProperties::SetAccessibilityView(number, automation::Peers::AccessibilityView::Raw);
            controls::Grid::SetRow(number, static_cast<int32_t>(strings));
            controls::Grid::SetColumn(number, fret + 1);
            m_places.Children().Append(number);
        }

        Refresh();
    }

    _Use_decl_annotations_
    void FretboardView::Toggle(size_t string, int32_t fret, bool on)
    {
        if (m_updating || string >= m_current.Count)
        {
            return;
        }

        if (on)
        {
            m_current.Frets[string] = static_cast<int8_t>(fret);
        }
        else if (m_current.Frets[string] == fret)
        {
            m_current.Frets[string] = -1;
        }

        Refresh();

        if (m_changed)
        {
            m_changed();
        }
    }

    _Use_decl_annotations_
    void FretboardView::Show(::midiapp::Voicing const& voicing)
    {
        for (size_t s = 0; s < m_current.Count; ++s)
        {
            m_current.Frets[s] = s < voicing.Count ? voicing.Frets[s] : static_cast<int8_t>(-1);
        }

        Refresh();
    }

    void FretboardView::Clear()
    {
        m_current.Frets.fill(-1);
        Refresh();
    }

    void FretboardView::Refresh()
    {
        m_updating = true;

        auto const onAccent = Brush(L"TextOnAccentFillColorPrimaryBrush");

        for (size_t s = 0; s < m_buttons.size(); ++s)
        {
            for (int32_t fret = 0; fret < static_cast<int32_t>(m_buttons[s].size()); ++fret)
            {
                auto& button = m_buttons[s][fret];
                auto const on = m_current.Frets[s] == fret;
                button.IsChecked(on);

                // the note's name shows only where a finger is
                if (on)
                {
                    if (auto const note = ::midiapp::FretNote(m_tuning, s, fret, m_capo))
                    {
                        controls::TextBlock label{};
                        label.Text(::midicalc::NoteName(*note, m_middleC, false));
                        label.FontSize(10);
                        label.Foreground(onAccent);
                        button.Content(label);
                    }
                }
                else
                {
                    button.Content(nullptr);
                    button.Background(media::SolidColorBrush{ winrt::Microsoft::UI::Colors::Transparent() });
                }
            }
        }

        m_updating = false;
    }
}
