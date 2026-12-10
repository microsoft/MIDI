// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The playback speed: the whole song at 10% to 400% of its tempo, in steps of 5%, from the next
// beat. It is the live tempo's scale (LiveTempo.h), the same one Half tempo and Double tempo set
// to 50% and 200%, so there is one clock and one place that plays it (PlaybackEngineLiveTempo.cpp).
//
// - The Speed button, beside Tap, shows the percent and opens a flyout with a slider, Slower,
//   Faster and Normal speed. The slider changes the speed as it moves; the buttons run the same
//   commands as their keys (transport.speedSlower, transport.speedFaster, transport.speedNormal).
// - The speed isn't saved, isn't an undo step and doesn't change the song's own tempo. It stays
//   on through Stop and a setlist's next song, like Half tempo does, until it's set back to normal.
// - While the sequence follows another device's clock, that clock sets the tempo, so the commands
//   are unavailable and the flyout's controls are off, as Half tempo and Double tempo are.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "LiveTempo.h"
#include "StringResources.h"

#include <cmath>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // "75%".
        winrt::hstring SpeedWords(_In_ seq::TempoScale scale)
        {
            return res::FormatString(L"SpeedPercentFormat", scale.Percent);
        }
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::SetPlaybackSpeed(seq::TempoScale scale) noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                return seq::CommandNotAvailable(L"MidiNotReady");
            }

            if (m_engine->IsFollowing())
            {
                return seq::CommandNotAvailable(L"LiveTempoFollowing");
            }

            SetTempoScale(scale);
            UpdateSpeedDisplay();
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the playback speed.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Changing the playback speed threw.");
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::StepPlaybackSpeed(int32_t steps) noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                return seq::CommandNotAvailable(L"MidiNotReady");
            }

            return SetPlaybackSpeed(seq::SteppedTempoScale(m_engine->LiveTempoState().Scale, steps));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to step the playback speed.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Stepping the playback speed threw.");
    }

    void MainWindow::UpdateSpeedDisplay() noexcept
    {
        try
        {
            if (m_closing)
            {
                return;
            }

            // Before MIDI is ready the speed is normal.
            auto const scale = m_engine == nullptr || m_engine->IsFollowing() ? seq::TempoScale::Normal : m_engine->LiveTempoState().Scale;
            auto const words = SpeedWords(scale);

            if (SpeedButtonText().Text() != words)
            {
                SpeedButtonText().Text(words);
                automation::AutomationProperties::SetName(SpeedButton(), res::FormatString(L"SpeedButtonNameFormat", scale.Percent));
            }

            if (auto const text = m_speedFlyoutText.get(); text != nullptr && text.Text() != words)
            {
                text.Text(words);
            }

            if (auto const slider = m_speedSlider.get(); slider != nullptr && std::lround(slider.Value()) != scale.Percent)
            {
                // Moving the slider from here isn't the person asking for a speed.
                m_speedSliderSyncing = true;
                auto const done = wil::scope_exit([&]() noexcept { m_speedSliderSyncing = false; });
                slider.Value(scale.Percent);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the playback speed.")
    }

    _Use_decl_annotations_
    void MainWindow::OnSpeedClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (auto const anchor = sender.try_as<xaml::FrameworkElement>(); anchor != nullptr)
            {
                ShowSpeedFlyout(anchor);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the playback speed.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowSpeedFlyout(xaml::FrameworkElement const& anchor)
    {
        auto const following = m_engine != nullptr && m_engine->IsFollowing();
        auto const scale = m_engine != nullptr && !following ? m_engine->LiveTempoState().Scale : seq::TempoScale::Normal;
        auto const small = RootGrid().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>();
        auto const weak = get_weak();

        controls::StackPanel panel{};
        panel.Spacing(10);
        panel.Width(300);

        controls::TextBlock header{};
        header.Text(res::GetString(L"SpeedFlyoutHeader"));
        header.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        panel.Children().Append(header);

        controls::TextBlock percent{};
        percent.Text(SpeedWords(scale));
        percent.FontSize(24);
        percent.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        panel.Children().Append(percent);
        m_speedFlyoutText = winrt::make_weak(percent);

        controls::Slider slider{};
        slider.Minimum(seq::MinimumTempoScalePercent);
        slider.Maximum(seq::MaximumTempoScalePercent);
        slider.StepFrequency(seq::TempoScaleStepPercent);
        slider.SmallChange(seq::TempoScaleStepPercent);
        slider.LargeChange(seq::TempoScaleStepPercent * 5);
        slider.SnapsTo(primitives::SliderSnapsTo::StepValues);
        slider.IsThumbToolTipEnabled(false);
        slider.Value(scale.Percent);
        slider.IsEnabled(!following);
        automation::AutomationProperties::SetName(slider, res::GetString(L"SpeedSliderName"));
        slider.ValueChanged([weak](foundation::IInspectable const&, primitives::RangeBaseValueChangedEventArgs const& args)
        {
            try
            {
                auto const window = weak.get();

                if (!window || window->m_closing || window->m_speedSliderSyncing)
                {
                    return;
                }

                auto const steps = static_cast<int32_t>(std::lround(args.NewValue() / seq::TempoScaleStepPercent));
                window->SetPlaybackSpeed(seq::MakeTempoScale(steps * seq::TempoScaleStepPercent));
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the playback speed.")
        });
        panel.Children().Append(slider);
        m_speedSlider = winrt::make_weak(slider);

        controls::StackPanel buttons{};
        buttons.Orientation(controls::Orientation::Horizontal);
        buttons.Spacing(6);

        auto const addButton = [&](wchar_t const* contentKey, wchar_t const* commandId)
        {
            controls::Button button{};
            button.Style(small);
            button.Content(winrt::box_value(res::GetString(contentKey)));
            button.IsEnabled(!following);
            button.Click([weak, id = std::wstring{ commandId }](auto&&, auto&&)
            {
                try
                {
                    if (auto const window = weak.get(); window && !window->m_closing)
                    {
                        window->InvokeApplicationCommand(id, commandkit::Source::Button);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change the playback speed.")
            });
            buttons.Children().Append(button);
        };

        addButton(L"SpeedSlowerButton", L"transport.speedSlower");
        addButton(L"SpeedFasterButton", L"transport.speedFaster");
        addButton(L"SpeedNormalButton", L"transport.speedNormal");
        panel.Children().Append(buttons);

        controls::TextBlock help{};
        help.Text(res::GetString(following ? L"LiveTempoFollowing" : L"SpeedHelp"));
        help.TextWrapping(xaml::TextWrapping::Wrap);
        help.FontSize(12);
        help.Foreground(BrushFor(m_palette.Text2));
        panel.Children().Append(help);

        if (!following)
        {
            controls::TextBlock limits{};
            limits.Text(res::GetString(L"SpeedLimitsHelp"));
            limits.TextWrapping(xaml::TextWrapping::Wrap);
            limits.FontSize(12);
            limits.Foreground(BrushFor(m_palette.Text2));
            panel.Children().Append(limits);
        }

        controls::Flyout flyout{};
        flyout.Content(panel);
        midiapp::UseMenuBackdrop(flyout);
        flyout.ShowAt(anchor);
    }
}
