// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Performance effects (design section 74, idea 6 of section 66.3): buttons held to repeat a
// slice, play at half time or play a fill. The engine's part is PlaybackEngineEffects.cpp; which
// buttons are held, from where, is seq::EffectsHeld (PerformanceEffects.h).
//
// - The buttons are in the stage view's effects strip, and in a flyout from the Effects button by
//   the transport. Each is held with the pointer, a finger, or Space or Enter while it has the
//   focus. A screen reader's Invoke can't hold, so it turns the effect on until it's invoked again
//   or playback stops.
// - Remote control notes 103 to 107 on the sequence's channel hold them too: on is held, off lets
//   go (MainWindowRemote.cpp). A button held from two places is let go when both let go.
// - A held button shows an accent edge and says "On" to a screen reader. Changing its style while
//   it's pressed would rebuild it and lose the pointer, so only the edge changes.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "PerformanceEffects.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr std::array<seq::PerformanceEffect, seq::PerformanceEffectCount> AllEffects{
            seq::PerformanceEffect::Repeat4,
            seq::PerformanceEffect::Repeat8,
            seq::PerformanceEffect::Repeat16,
            seq::PerformanceEffect::HalfTime,
            seq::PerformanceEffect::Fill,
        };

        wchar_t const* EffectNameKey(_In_ seq::PerformanceEffect effect) noexcept
        {
            switch (effect)
            {
            case seq::PerformanceEffect::Repeat4: return L"EffectRepeat4";
            case seq::PerformanceEffect::Repeat8: return L"EffectRepeat8";
            case seq::PerformanceEffect::Repeat16: return L"EffectRepeat16";
            case seq::PerformanceEffect::HalfTime: return L"EffectHalfTime";
            default: return L"EffectFill";
            }
        }

        wchar_t const* EffectHelpKey(_In_ seq::PerformanceEffect effect) noexcept
        {
            switch (effect)
            {
            case seq::PerformanceEffect::Repeat4: return L"EffectRepeat4Help";
            case seq::PerformanceEffect::Repeat8: return L"EffectRepeat8Help";
            case seq::PerformanceEffect::Repeat16: return L"EffectRepeat16Help";
            case seq::PerformanceEffect::HalfTime: return L"EffectHalfTimeHelp";
            default: return L"EffectFillHelp";
            }
        }

        bool IsHoldKey(_In_ winrt::Windows::System::VirtualKey key) noexcept
        {
            return key == winrt::Windows::System::VirtualKey::Space || key == winrt::Windows::System::VirtualKey::Enter;
        }

        // A click this soon after the pointer let go of the button is that pointer's own.
        constexpr uint64_t ClickAfterReleaseMilliseconds = 500;
    }

    _Use_decl_annotations_
    winrt::hstring MainWindow::PerformanceEffectName(int32_t effect)
    {
        if (effect < 0 || effect >= static_cast<int32_t>(seq::PerformanceEffectCount))
        {
            return {};
        }

        return res::GetString(EffectNameKey(static_cast<seq::PerformanceEffect>(effect)));
    }

    _Use_decl_annotations_
    void MainWindow::OnEffectsClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (m_effectsFlyout == nullptr)
            {
                controls::StackPanel panel{};
                panel.Spacing(8);

                controls::TextBlock hint{};
                hint.Text(res::GetString(L"EffectsFlyoutHint"));
                hint.TextWrapping(xaml::TextWrapping::Wrap);
                hint.MaxWidth(420);
                panel.Children().Append(hint);

                controls::StackPanel row{};
                row.Orientation(controls::Orientation::Horizontal);
                row.Spacing(6);

                for (auto const effect : AllEffects)
                {
                    row.Children().Append(MakeEffectButton(effect, seq::EffectSource::Transport, false));
                }

                panel.Children().Append(row);

                m_effectsFlyout = controls::Flyout{};
                m_effectsFlyout.Content(panel);

                // Closed while a button is held, nothing stays held.
                auto weak = get_weak();
                m_effectsFlyout.Closed([weak](auto&&, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        strong->ReleaseEffects(seq::EffectSource::Transport);
                    }
                });

                UpdateEffectButtons();
            }

            m_effectsFlyout.ShowAt(EffectsButton());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the performance effects.")
    }

    void MainWindow::FillStageEffectsStrip()
    {
        if (m_stageEffects == nullptr || m_stageEffects.Children().Size() > 0)
        {
            return;
        }

        for (auto const effect : AllEffects)
        {
            m_stageEffects.Children().Append(MakeEffectButton(effect, seq::EffectSource::Stage, true));
        }

        UpdateEffectButtons();
        UpdateStageSlots();
    }

    _Use_decl_annotations_
    controls::Button MainWindow::MakeEffectButton(seq::PerformanceEffect effect, seq::EffectSource source, bool forStage)
    {
        controls::Button button{};
        auto const index = m_effectButtons.size();
        m_effectButtons.push_back(EffectButton{ button, effect, source });

        controls::TextBlock label{};
        label.Text(res::GetString(EffectNameKey(effect)));
        label.FontSize(forStage ? 18 : 14);
        button.Content(label);

        button.MinWidth(forStage ? 112 : 76);
        button.MinHeight(forStage ? 56 : 40);
        button.Padding(forStage ? xaml::Thickness{ 16, 8, 16, 8 } : xaml::Thickness{ 10, 6, 10, 6 });
        button.BorderThickness(xaml::Thickness{ 2, 2, 2, 2 });

        // Space belongs to the button while it has the focus (MainWindowKeyRouting.cpp).
        button.Tag(winrt::box_value(L"EffectButton"));

        auto const name = res::GetString(EffectNameKey(effect));
        auto const help = res::GetString(EffectHelpKey(effect));
        automation::AutomationProperties::SetName(button, name);
        automation::AutomationProperties::SetHelpText(button, help);
        controls::ToolTipService::SetToolTip(button, winrt::box_value(help));
        AttachStatusHints(button, [effect](auto const& context)
        {
            auto const action = std::wstring{ res::FormatString(L"ActionHintHoldEffect", res::GetString(EffectNameKey(effect))) };
            seq::status::Hints hints{ { {}, std::wstring{ res::GetString(L"ActionHintPress") }, action } };
            if (context.Focused)
            {
                hints.push_back({ {}, std::wstring{ res::GetString(L"ActionHintHoldEnterSpace") }, action });
            }
            return hints;
        });

        auto weak = get_weak();

        // The button handles the pointer itself, so these listen to what it handled too.
        auto const press = winrt::box_value(input::PointerEventHandler([weak, index](auto&&, auto&&)
        {
            if (auto strong = weak.get()) { strong->HoldEffectButton(index, true, false); }
        }));

        auto const letGo = winrt::box_value(input::PointerEventHandler([weak, index](auto&&, auto&&)
        {
            if (auto strong = weak.get()) { strong->HoldEffectButton(index, false, false); }
        }));

        button.AddHandler(xaml::UIElement::PointerPressedEvent(), press, true);
        button.AddHandler(xaml::UIElement::PointerReleasedEvent(), letGo, true);
        button.AddHandler(xaml::UIElement::PointerCanceledEvent(), letGo, true);
        button.AddHandler(xaml::UIElement::PointerCaptureLostEvent(), letGo, true);

        // Space and Enter hold it while they're down. Handled here, they never click it.
        button.PreviewKeyDown([weak, index](auto&&, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                if (IsHoldKey(args.Key()))
                {
                    args.Handled(true);

                    if (auto strong = weak.get(); strong != nullptr && !args.KeyStatus().WasKeyDown)
                    {
                        strong->HoldEffectButton(index, true, true);
                    }
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to hold a performance effect.")
        });

        button.PreviewKeyUp([weak, index](auto&&, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                if (IsHoldKey(args.Key()))
                {
                    args.Handled(true);

                    if (auto strong = weak.get())
                    {
                        strong->HoldEffectButton(index, false, true);
                    }
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to let go of a performance effect.")
        });

        // Focus leaving the button while a key holds it lets go. A finger holding it doesn't
        // let go when another finger presses another button.
        button.LostFocus([weak, index](auto&&, auto&&)
        {
            if (auto strong = weak.get()) { strong->HoldEffectButton(index, false, true); }
        });

        // A click that isn't the pointer's own is a screen reader's Invoke: on until invoked again.
        button.Click([weak, index](auto&&, auto&&)
        {
            if (auto strong = weak.get()) { strong->InvokeEffectButton(index); }
        });

        return button;
    }

    _Use_decl_annotations_
    void MainWindow::HoldEffectButton(size_t index, bool held, bool byKey) noexcept
    {
        try
        {
            if (index >= m_effectButtons.size())
            {
                return;
            }

            auto& button = m_effectButtons[index];
            auto const before = button.PointerHeld || button.KeyHeld;
            (byKey ? button.KeyHeld : button.PointerHeld) = held;
            auto const now = button.PointerHeld || button.KeyHeld;

            if (!held && !byKey)
            {
                button.ReleasedAt = ::GetTickCount64();
            }

            if (now != before)
            {
                HoldEffect(button.Effect, button.Source, now);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to hold or let go of a performance effect.")
    }

    _Use_decl_annotations_
    void MainWindow::InvokeEffectButton(size_t index) noexcept
    {
        try
        {
            if (index >= m_effectButtons.size())
            {
                return;
            }

            auto const& button = m_effectButtons[index];

            if (button.PointerHeld || button.KeyHeld || ::GetTickCount64() - button.ReleasedAt < ClickAfterReleaseMilliseconds)
            {
                return;
            }

            HoldEffect(button.Effect, seq::EffectSource::Latch, !m_effectsHeld.IsHeldBy(button.Effect, seq::EffectSource::Latch));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to turn a performance effect on or off.")
    }

    _Use_decl_annotations_
    void MainWindow::HoldEffect(seq::PerformanceEffect effect, seq::EffectSource source, bool held) noexcept
    {
        try
        {
            auto const changed = held ? m_effectsHeld.Press(effect, source) : m_effectsHeld.Release(effect, source);

            if (changed && m_engine != nullptr)
            {
                m_engine->SetPerformanceEffects(m_effectsHeld.Now());
            }

            UpdateEffectButtons();
            UpdateRemoteFeedback();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the performance effects.")
    }

    _Use_decl_annotations_
    void MainWindow::ReleaseEffects(seq::EffectSource source) noexcept
    {
        try
        {
            for (auto& button : m_effectButtons)
            {
                if (button.Source == source)
                {
                    if (button.PointerHeld || button.KeyHeld)
                    {
                        // A late Click after canceling a physical press isn't an accessibility Invoke.
                        button.ReleasedAt = ::GetTickCount64();
                    }
                    button.PointerHeld = false;
                    button.KeyHeld = false;
                    if (button.Button) { button.Button.ReleasePointerCaptures(); }
                }
            }

            for (auto const effect : AllEffects)
            {
                if (m_effectsHeld.IsHeldBy(effect, source))
                {
                    HoldEffect(effect, source, false);
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to let go of the performance effects.")
    }

    void MainWindow::UpdateEffectButtons() noexcept
    {
        try
        {
            media::Brush accent{ nullptr };

            for (auto& button : m_effectButtons)
            {
                auto const on = m_effectsHeld.IsHeld(button.Effect);

                if (button.Button == nullptr || button.ShownOn == on)
                {
                    continue;
                }

                button.ShownOn = on;

                if (on)
                {
                    if (accent == nullptr)
                    {
                        accent = media::SolidColorBrush{ m_palette.Accent };
                    }

                    button.Button.BorderBrush(accent);
                    automation::AutomationProperties::SetItemStatus(button.Button, res::GetString(L"EffectOnStatus"));
                }
                else
                {
                    button.Button.ClearValue(controls::Control::BorderBrushProperty());
                    automation::AutomationProperties::SetItemStatus(button.Button, L"");
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show which performance effects are on.")
    }

    _Use_decl_annotations_
    void MainWindow::SetTrackEffects(std::wstring const& trackId, bool on) noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr || track->IsFolder || track->Effects == on)
            {
                RefreshMixer();
                return;
            }

            // The engine gets the new snapshot and cuts the track's effect where it can.
            EditTracks(std::wstring{ res::GetString(on ? L"UndoTrackEffectsOn" : L"UndoTrackEffectsOff") }, [&](seq::Sequence& doc)
            {
                if (auto changed = seq::FindTrack(doc, trackId); changed != nullptr && !changed->IsFolder)
                {
                    changed->Effects = on;
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change whether the performance effects act on a track.")
    }

    _Use_decl_annotations_
    void MainWindow::OnTrackEffectsToggled(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (m_inspectorUpdating || m_inspectorTrackId.empty())
            {
                return;
            }

            SetTrackEffects(m_inspectorTrackId, TrackEffectsSwitch().IsOn());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change whether the performance effects act on a track.")
    }
}
