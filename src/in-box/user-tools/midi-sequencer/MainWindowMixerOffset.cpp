// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The track's Playback Offset on its mixer strip (issue #1381), so a late or early device can be
// lined up while listening to the mix. It's the same value as Playback Offset in Track setup
// (MainWindowPlaybackOffset.cpp), changed the same way, as one undo step. Every change to the
// document refreshes the strips (RefreshMixer), which keeps the two boxes in step.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "StringResources.h"
#include <winrt/Windows.Globalization.NumberFormatting.h>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    bool MainWindow::TryFinishMixerEdits() noexcept
    {
        try
        {
            // Before NumberBox loses focus its Value need not include what the person just typed.
            auto const root = MixerPanel().XamlRoot();
            auto const focused = root ? input::FocusManager::GetFocusedElement(root) : nullptr;
            auto const text = focused.try_as<controls::TextBox>();
            for (auto node = text.try_as<xaml::DependencyObject>(); node; node = media::VisualTreeHelper::GetParent(node))
            {
                auto const box = node.try_as<controls::NumberBox>();
                if (!box) { continue; }
                auto const match = std::find_if(m_mixerStrips.begin(), m_mixerStrips.end(), [&](auto const& strip)
                {
                    return strip.Offset == box;
                });
                if (match == m_mixerStrips.end()) { break; }

                auto const trackId = match->TrackId;
                auto const parser = box.NumberFormatter().as<winrt::Windows::Globalization::NumberFormatting::INumberParser>();
                auto const parsed = parser.ParseDouble(text.Text());
                auto const offset = parsed ? seq::TypedPlaybackOffset(parsed.Value()) : std::nullopt;
                if (!offset) { return false; }

                // Committing a fader can refresh every strip. Keep the target and value by copy.
                auto const document = m_document.Id();
                CommitMixerEdit();
                if (document != m_document.Id() || !SetPlaybackOffset(trackId, static_cast<double>(*offset))) { return false; }
                auto const track = seq::FindTrack(m_doc, trackId);
                return document == m_document.Id() && track && track->PlaybackOffsetMs == *offset;
            }
            CommitMixerEdit();
            return true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish the pending Mixer edits.")
        return false;
    }

    _Use_decl_annotations_
    xaml::FrameworkElement MainWindow::MakeMixerOffset(seq::Track const& track, MixerStripView& view)
    {
        auto const text3 = BrushFor(m_palette.Text3);

        controls::Grid row{};
        row.Margin(xaml::Thickness{ 6, 7, 6, 0 });
        row.ColumnSpacing(4);

        for (auto const width : { xaml::GridLengthHelper::Auto(), xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLengthHelper::Auto() })
        {
            controls::ColumnDefinition column{};
            column.Width(width);
            row.ColumnDefinitions().Append(column);
        }

        controls::TextBlock label{};
        label.Text(res::GetString(L"MixerOffsetShort"));
        label.FontSize(10);
        label.Foreground(text3);
        label.VerticalAlignment(xaml::VerticalAlignment::Center);
        row.Children().Append(label);

        controls::NumberBox box{};
        box.FontSize(11);
        box.MinWidth(0);
        box.Minimum(-static_cast<double>(seq::MaximumPlaybackOffsetMs));
        box.Maximum(static_cast<double>(seq::MaximumPlaybackOffsetMs));
        box.SmallChange(1);
        box.LargeChange(10);
        box.VerticalAlignment(xaml::VerticalAlignment::Center);

        // The text box inside is wider and taller than a strip has room for, by default.
        auto const resources = box.Resources();
        resources.Insert(winrt::box_value(L"TextControlThemeMinWidth"), winrt::box_value(0.0));
        resources.Insert(winrt::box_value(L"TextControlThemeMinHeight"), winrt::box_value(24.0));
        resources.Insert(winrt::box_value(L"TextControlThemePadding"), winrt::box_value(xaml::Thickness{ 5, 3, 3, 3 }));

        midiapp::UseTouchSpinButtons(box);
        automation::AutomationProperties::SetName(box, res::FormatString(L"MixerOffsetNameFormat", track.Name));
        controls::ToolTipService::SetToolTip(box, winrt::box_value(res::GetString(L"MixerOffsetTip")));

        // Set before the handler is added, so building the strip isn't taken as a change.
        box.Value(static_cast<double>(track.PlaybackOffsetMs));

        box.ValueChanged([weak = get_weak(), trackId = track.Id](controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args)
        {
            try
            {
                auto strong = weak.get();

                if (!strong || strong->m_mixerUpdating)
                {
                    return;
                }

                if (!strong->SetPlaybackOffset(trackId, args.NewValue()))
                {
                    // Cleared or not a number: back to what the track has.
                    if (auto const t = seq::FindTrack(strong->m_doc, trackId); t != nullptr)
                    {
                        sender.Value(static_cast<double>(t->PlaybackOffsetMs));
                    }
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the track's playback offset from the mixer.")
        });

        controls::Grid::SetColumn(box, 1);
        row.Children().Append(box);

        controls::TextBlock unit{};
        unit.Text(res::GetString(L"MixerOffsetUnit"));
        unit.FontSize(10);
        unit.Foreground(text3);
        unit.VerticalAlignment(xaml::VerticalAlignment::Center);
        controls::Grid::SetColumn(unit, 2);
        row.Children().Append(unit);

        view.Offset = box;
        return row;
    }

    _Use_decl_annotations_
    void MainWindow::ShowMixerOffset(MixerStripView const& view, seq::Track const& track) noexcept
    {
        auto const wasUpdating = m_mixerUpdating;

        try
        {
            if (view.Offset == nullptr)
            {
                return;
            }

            auto const value = static_cast<double>(track.PlaybackOffsetMs);

            if (view.Offset.Value() != value)
            {
                m_mixerUpdating = true;
                view.Offset.Value(value);
            }
        }
        catch (...)
        {
        }

        m_mixerUpdating = wasUpdating;
    }
}
