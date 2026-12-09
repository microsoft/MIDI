// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Intensity and Variation (design section 75, idea 7 of section 66.3): two controls for the whole
// sequence, so an arrangement can build and drop with one hand. Intensity.h has the arithmetic.
//
// - Intensity, 0 to 150%, scales the velocity of every note a track that follows it plays, as the
//   engine sends it (PlaybackEngine::SetIntensity), so it's heard within the engine's look-ahead
//   and Record performance keeps the velocities as heard. Each track follows it unless its I is
//   off, in the mixer or in Track setup.
// - Variation, 0 to 200%, scales How busy, density and the rings' chance of each generator that
//   follows it, in the copy of the sequence the engine plays (PlayableSequence). The engine takes
//   a new copy a few times a second at most while it moves. The generator's header has the switch.
// - Both are in the mixer, at the end of the strips, and in the stage view's side panel. Both are
//   kept in the sequence, left out at 100%, and aren't edits to undo, like the live transpose
//   button. Double-click or double-tap one to put it back to 100%.
// - Right-click either for Learn controller and Forget controller (MainWindowLiveControls.cpp),
//   and the remote control's controllers 24 and 25 on the sequence's channel set them.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "Intensity.h"
#include "StringResources.h"

#include <cmath>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // While Variation moves, the engine takes a new copy of the sequence this often at most.
        constexpr auto VariationCatchUp = std::chrono::milliseconds{ 100 };

        winrt::hstring PercentText(_In_ int32_t percent)
        {
            return res::FormatString(L"IntensityPercentFormat", percent);
        }
    }

    _Use_decl_annotations_
    xaml::FrameworkElement MainWindow::MakeIntensityControl(bool variation, bool forStage)
    {
        auto const target = std::wstring{ variation ? seq::SequenceControlVariation : seq::SequenceControlIntensity };
        auto const name = res::GetString(variation ? L"VariationName" : L"IntensityName");
        auto const tip = res::GetString(variation ? L"VariationTip" : L"IntensityTip");
        auto const value = variation ? m_doc.Variation : m_doc.Intensity;

        controls::Slider slider{};
        slider.Minimum(variation ? seq::MinimumVariation : seq::MinimumIntensity);
        slider.Maximum(variation ? seq::MaximumVariation : seq::MaximumIntensity);
        slider.StepFrequency(1);
        slider.SmallChange(1);
        slider.LargeChange(10);
        slider.Value(value);
        slider.IsThumbToolTipEnabled(false);
        automation::AutomationProperties::SetName(slider, name);
        automation::AutomationProperties::SetHelpText(slider, tip);
        controls::ToolTipService::SetToolTip(slider, winrt::box_value(tip));

        controls::TextBlock shown{};
        shown.Text(PercentText(value));
        shown.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });

        controls::TextBlock caption{};
        caption.Text(name);
        caption.TextTrimming(xaml::TextTrimming::CharacterEllipsis);

        // The slider's value says it to a screen reader; the text beside it is for the eye.
        automation::AutomationProperties::SetAccessibilityView(caption, automation::Peers::AccessibilityView::Raw);
        automation::AutomationProperties::SetAccessibilityView(shown, automation::Peers::AccessibilityView::Raw);

        auto weak = get_weak();

        slider.ValueChanged([weak, variation](auto&&, primitives::RangeBaseValueChangedEventArgs const& args)
        {
            try
            {
                auto strong = weak.get();

                if (strong && !strong->m_showingIntensity)
                {
                    auto const percent = static_cast<int32_t>(std::lround(args.NewValue()));

                    if (variation)
                    {
                        strong->SetVariation(percent);
                    }
                    else
                    {
                        strong->SetIntensity(percent);
                    }
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to move Intensity or Variation.")
        });

        // Back to 100%.
        slider.DoubleTapped([weak, variation](auto&&, input::DoubleTappedRoutedEventArgs const& args)
        {
            try
            {
                if (auto strong = weak.get())
                {
                    strong->SetSequenceControl(variation ? seq::SequenceControlVariation : seq::SequenceControlIntensity, 100);
                    args.Handled(true);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to put Intensity or Variation back to 100%.")
        });

        AttachControllerMenu(slider, target);

        IntensityControlView view{};
        view.Slider = slider;
        view.Value = shown;
        view.Variation = variation;
        view.Stage = forStage;

        if (forStage)
        {
            // Big enough to read from a few feet away and to move with a finger.
            caption.FontSize(18);
            shown.FontSize(36);
            shown.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            slider.MinHeight(56);

            controls::StackPanel panel{};
            panel.Spacing(2);
            panel.Children().Append(caption);
            panel.Children().Append(shown);
            panel.Children().Append(slider);

            controls::Border card{};
            card.Padding(xaml::Thickness{ 16, 12, 16, 8 });
            card.CornerRadius(xaml::CornerRadius{ 8, 8, 8, 8 });
            card.BorderThickness(xaml::Thickness{ 1, 1, 1, 1 });
            card.BorderBrush(BrushFor(m_palette.Divider));
            card.Child(panel);

            m_intensityViews.push_back(std::move(view));
            return card;
        }

        // In the mixer, upright like a fader, with its name above and the amount under it.
        caption.FontSize(11);
        caption.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        shown.FontSize(11);
        shown.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        slider.Orientation(controls::Orientation::Vertical);
        slider.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        slider.VerticalAlignment(xaml::VerticalAlignment::Stretch);

        controls::Grid column{};
        column.RowSpacing(6);

        for (auto const height : { xaml::GridLengthHelper::Auto(), xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLengthHelper::Auto() })
        {
            controls::RowDefinition row{};
            row.Height(height);
            column.RowDefinitions().Append(row);
        }

        column.Children().Append(caption);
        controls::Grid::SetRow(slider, 1);
        column.Children().Append(slider);
        controls::Grid::SetRow(shown, 2);
        column.Children().Append(shown);

        m_intensityViews.push_back(std::move(view));
        return column;
    }

    xaml::UIElement MainWindow::MakeMixerIntensityStrip()
    {
        // The mixer's own are made again with its strips.
        std::erase_if(m_intensityViews, [](IntensityControlView const& view) { return !view.Stage; });

        controls::Grid grid{};
        grid.Padding(xaml::Thickness{ 6, 9, 6, 9 });
        grid.ColumnSpacing(4);

        for (int32_t i = 0; i < 2; ++i)
        {
            controls::ColumnDefinition column{};
            column.Width(xaml::GridLength{ 1, xaml::GridUnitType::Star });
            grid.ColumnDefinitions().Append(column);
        }

        grid.Children().Append(MakeIntensityControl(false, false));

        auto variation = MakeIntensityControl(true, false);
        controls::Grid::SetColumn(variation, 1);
        grid.Children().Append(variation);

        controls::Border strip{};
        strip.Width(118);
        strip.Margin(xaml::Thickness{ 6, 0, 0, 0 });
        strip.CornerRadius(xaml::CornerRadius{ 7, 7, 7, 7 });
        strip.BorderThickness(xaml::Thickness{ 1, 1, 1, 1 });
        strip.BorderBrush(BrushFor(m_palette.Divider));
        strip.Child(grid);
        automation::AutomationProperties::SetName(strip, res::GetString(L"IntensityStripName"));
        return strip;
    }

    void MainWindow::FillStageIntensity()
    {
        auto const side = StageSidePanel();

        // Before anything a later part adds.
        side.Children().InsertAt(0, MakeIntensityControl(false, true));
        side.Children().InsertAt(1, MakeIntensityControl(true, true));
        UpdateStageSlots();
    }

    // ---------------------------------------------------------------- changing them

    _Use_decl_annotations_
    void MainWindow::SetIntensity(int32_t percent) noexcept
    {
        try
        {
            percent = std::clamp(percent, seq::MinimumIntensity, seq::MaximumIntensity);

            if (m_doc.Intensity != percent)
            {
                m_doc.Intensity = static_cast<uint8_t>(percent);
                SequenceControlsChanged();

                if (m_engine != nullptr)
                {
                    m_engine->SetIntensity(percent);
                }
            }

            UpdateIntensityControls();
            UpdateRemoteFeedback();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set Intensity.")
    }

    _Use_decl_annotations_
    void MainWindow::SetVariation(int32_t percent) noexcept
    {
        try
        {
            percent = std::clamp(percent, seq::MinimumVariation, seq::MaximumVariation);

            if (m_doc.Variation != percent)
            {
                m_doc.Variation = static_cast<uint8_t>(percent);
                SequenceControlsChanged();

                // The engine takes a new copy of the sequence, with the generators varied, from
                // what it renders next. Notes already handed over keep their own ends.
                if (m_variationTimer == nullptr)
                {
                    m_variationTimer = DispatcherQueue().CreateTimer();
                    m_variationTimer.IsRepeating(false);
                    m_variationTimer.Interval(VariationCatchUp);
                    m_variationTimer.Tick([weak = get_weak()](auto&&, auto&&)
                    {
                        if (auto s = weak.get())
                        {
                            s->CatchUpVariation();
                        }
                    });
                }

                if (!m_variationTimer.IsRunning())
                {
                    m_variationTimer.Start();
                }
            }

            UpdateIntensityControls();
            UpdateRemoteFeedback();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set Variation.")
    }

    void MainWindow::CatchUpVariation() noexcept
    {
        try
        {
            if (m_engine != nullptr)
            {
                m_engine->SetSequence(PlayableSequence());
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play the new Variation.")
    }

    _Use_decl_annotations_
    bool MainWindow::SetSequenceControl(std::wstring_view target, int32_t value) noexcept
    {
        if (target == seq::SequenceControlIntensity)
        {
            SetIntensity(value);
            return true;
        }

        if (target == seq::SequenceControlVariation)
        {
            SetVariation(value);
            return true;
        }

        return false;
    }

    void MainWindow::SequenceControlsChanged() noexcept
    {
        try
        {
            // Kept in the file so the sequence opens the way it was left, but not an edit to
            // undo, like the live transpose button.
            m_dirty = true;
            ++m_version;
            UpdateTitle();
            UpdateSavedState();

            if (m_autosaveTimer != nullptr && !m_path.empty() && !m_readOnly)
            {
                m_autosaveTimer.Stop();
                m_autosaveTimer.Start();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to keep Intensity or Variation.")
    }

    void MainWindow::UpdateIntensityControls() noexcept
    {
        try
        {
            // Setting a slider here isn't a move of its own.
            auto const showing = std::exchange(m_showingIntensity, true);

            for (auto const& view : m_intensityViews)
            {
                auto const value = view.Variation ? m_doc.Variation : m_doc.Intensity;

                if (std::lround(view.Slider.Value()) != value)
                {
                    view.Slider.Value(value);
                }

                auto const text = PercentText(value);

                if (view.Value.Text() != text)
                {
                    view.Value.Text(text);
                }
            }

            m_showingIntensity = showing;
        }
        catch (...)
        {
            m_showingIntensity = false;
        }
    }

    // ---------------------------------------------------------------- who follows them

    _Use_decl_annotations_
    void MainWindow::SetTrackFollowsIntensity(std::wstring const& trackId, bool on) noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr || track->IsFolder || track->FollowsIntensity == on)
            {
                RefreshMixer();
                return;
            }

            EditTracks(std::wstring{ res::GetString(on ? L"UndoFollowIntensity" : L"UndoIgnoreIntensity") }, [&](seq::Sequence& doc)
            {
                if (auto changed = seq::FindTrack(doc, trackId); changed != nullptr && !changed->IsFolder)
                {
                    changed->FollowsIntensity = on;
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change whether a track follows Intensity.")
    }

    _Use_decl_annotations_
    void MainWindow::OnFollowsIntensityToggled(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (m_inspectorUpdating || m_inspectorTrackId.empty())
            {
                return;
            }

            SetTrackFollowsIntensity(m_inspectorTrackId, FollowsIntensitySwitch().IsOn());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change whether a track follows Intensity.")
    }

    _Use_decl_annotations_
    void ClipEditorController::OnGeneratorVariationClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());
            auto const checked = Widgets().GeneratorVariationToggle.IsChecked();
            auto const on = checked != nullptr && checked.GetBoolean();

            if (clip == nullptr || !clip->Generator.has_value() || clip->Generator->FollowsVariation == on)
            {
                UpdateVariationButton();
                return;
            }

            auto after = *clip->Generator;
            after.FollowsVariation = on;

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipGeneratorChange(ClipId(), *clip->Generator, std::move(after)));
            App().m_undo.ApplyAndCommit(App().m_doc, std::wstring{ res::GetString(on ? L"UndoFollowVariation" : L"UndoIgnoreVariation") }, std::move(changes));
            App().DocumentChanged();
            UpdateVariationButton();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change whether a generator follows Variation.")
    }

    void ClipEditorController::UpdateVariationButton() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());
            auto const shows = clip != nullptr && clip->Generator.has_value() && seq::GeneratorVaries(*clip->Generator);

            Widgets().GeneratorVariationToggle.Visibility(shows ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            Widgets().GeneratorVariationToggle.IsChecked(shows && clip->Generator->FollowsVariation);
        }
        catch (...)
        {
        }
    }
}
