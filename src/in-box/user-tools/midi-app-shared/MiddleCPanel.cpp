// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MiddleCPanel.h"

#include <format>
#include <memory>

namespace wux = ::winrt::Microsoft::UI::Xaml;
namespace wuxc = ::winrt::Microsoft::UI::Xaml::Controls;
namespace wfc = ::winrt::Windows::Foundation::Collections;

namespace midiapp
{
    namespace
    {
        constexpr double PickerWidth = 260.0;
        constexpr double TextWidth = 320.0;

        struct PanelState
        {
            std::function<winrt::hstring(std::wstring_view)> GetString{};
            std::function<void()> OnChanged{};

            // Weak, because the pickers' handlers hold this state: strong references both ways
            // would keep the whole panel alive after the settings close.
            winrt::weak_ref<wuxc::ComboBox> DefaultPicker{};
            winrt::weak_ref<wuxc::ComboBox> AppPicker{};
            winrt::weak_ref<wuxc::InfoBar> DefaultWarning{};
            winrt::weak_ref<wuxc::InfoBar> AppWarning{};
            winrt::weak_ref<wuxc::InfoBar> SaveFailed{};

            // true while the code itself changes a picker, so its handler does nothing
            bool Updating{ false };
        };

        // Formats a resource string with {0} and {1}. A translation that breaks the format gives
        // the string as it is rather than nothing.
        std::wstring FormatText(winrt::hstring const& format, std::wstring const& first, std::wstring const& second = {})
        {
            try
            {
                return std::vformat(std::wstring_view{ format }, std::make_wformat_args(first, second));
            }
            catch (...)
            {
                return std::wstring{ format };
            }
        }

        std::wstring ChoiceName(PanelState const& state, uint8_t octave)
        {
            switch (octave)
            {
            case 3: return std::wstring{ state.GetString(L"MiddleCChoiceC3") };
            case 4: return std::wstring{ state.GetString(L"MiddleCChoiceC4") };
            case 5: return std::wstring{ state.GetString(L"MiddleCChoiceC5") };
            default: return std::format(L"C{}", octave);
            }
        }

        std::wstring UseDefaultText(PanelState const& state, uint8_t defaultOctave)
        {
            return FormatText(state.GetString(L"MiddleCUseDefault"), ChoiceName(state, defaultOctave));
        }

        wuxc::ComboBox MakePicker(winrt::hstring const& header, wfc::IVector<winrt::Windows::Foundation::IInspectable> const& items, int32_t selected)
        {
            wuxc::ComboBox box{};

            box.Header(winrt::box_value(header));
            box.Width(PickerWidth);
            box.HorizontalAlignment(wux::HorizontalAlignment::Left);
            box.ItemsSource(items);
            box.SelectedIndex(selected);

            return box;
        }

        wuxc::TextBlock MakeText(winrt::hstring const& text)
        {
            wuxc::TextBlock block{};

            block.Text(text);
            block.TextWrapping(wux::TextWrapping::Wrap);
            block.MaxWidth(TextWidth);
            block.HorizontalAlignment(wux::HorizontalAlignment::Left);

            return block;
        }

        wuxc::InfoBar MakeWarning(winrt::hstring const& message, bool open)
        {
            wuxc::InfoBar bar{};

            bar.Severity(wuxc::InfoBarSeverity::Warning);
            bar.IsClosable(false);
            bar.Message(message);
            bar.MaxWidth(TextWidth);
            bar.HorizontalAlignment(wux::HorizontalAlignment::Left);
            bar.IsOpen(open);
            bar.Visibility(open ? wux::Visibility::Visible : wux::Visibility::Collapsed);

            return bar;
        }

        void ShowBar(winrt::weak_ref<wuxc::InfoBar> const& weak, bool show)
        {
            if (auto const bar = weak.get())
            {
                bar.IsOpen(show);
                bar.Visibility(show ? wux::Visibility::Visible : wux::Visibility::Collapsed);
            }
        }

        std::wstring FoundText(PanelState const& state, middlec::StoredValue const& value)
        {
            return value.Found.empty() ? std::wstring{ state.GetString(L"MiddleCInvalidNotANumber") } : value.Found;
        }

        void NotifyChanged(PanelState const& state)
        {
            try
            {
                if (state.OnChanged)
                {
                    state.OnChanged();
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }

        void OnDefaultPicked(std::shared_ptr<PanelState> const& state)
        {
            auto const picker = state->DefaultPicker.get();

            if (state->Updating || !picker || picker.SelectedIndex() < 0)
            {
                return;
            }

            auto const octave = static_cast<uint8_t>(middlec::LowestChoice + picker.SelectedIndex());

            if (!middlec::SetDefault(octave))
            {
                ShowBar(state->SaveFailed, true);
                return;
            }

            ShowBar(state->SaveFailed, false);
            ShowBar(state->DefaultWarning, false);

            // the first choice for this app names the default, so it says the new one
            if (auto const appPicker = state->AppPicker.get())
            {
                auto const items = appPicker.ItemsSource().as<wfc::IVector<winrt::Windows::Foundation::IInspectable>>();
                auto const selected = appPicker.SelectedIndex();

                state->Updating = true;
                auto const done = wil::scope_exit([&state]() noexcept { state->Updating = false; });

                items.SetAt(0, winrt::box_value(winrt::hstring{ UseDefaultText(*state, octave) }));
                appPicker.SelectedIndex(selected);
            }

            NotifyChanged(*state);
        }

        void OnAppPicked(std::shared_ptr<PanelState> const& state)
        {
            auto const picker = state->AppPicker.get();

            if (state->Updating || !picker || picker.SelectedIndex() < 0)
            {
                return;
            }

            auto const index = picker.SelectedIndex();

            std::optional<uint8_t> octave{};

            if (index > 0)
            {
                octave = static_cast<uint8_t>(middlec::LowestChoice + index - 1);
            }

            if (!middlec::SetOverride(octave))
            {
                ShowBar(state->SaveFailed, true);
                return;
            }

            ShowBar(state->SaveFailed, false);
            ShowBar(state->AppWarning, false);

            NotifyChanged(*state);
        }
    }

    _Use_decl_annotations_
    wux::UIElement MakeMiddleCPanel(
        std::function<winrt::hstring(std::wstring_view)> const& getString,
        std::function<void()> const& onChanged) noexcept
    {
        try
        {
            auto state = std::make_shared<PanelState>();
            state->GetString = getString;
            state->OnChanged = onChanged;

            auto const current = middlec::Current();
            auto const defaultOctave = current.DefaultOctave();

            wuxc::StackPanel panel{};
            panel.Spacing(8);

            auto header = MakeText(getString(L"MiddleCHeader"));
            header.Style(wux::Application::Current().Resources().Lookup(winrt::box_value(L"BodyStrongTextBlockStyle")).as<wux::Style>());
            wux::Automation::AutomationProperties::SetHeadingLevel(header, wux::Automation::Peers::AutomationHeadingLevel::Level2);
            panel.Children().Append(header);

            panel.Children().Append(MakeText(getString(L"MiddleCIntro")));

            auto defaultItems = winrt::single_threaded_observable_vector<winrt::Windows::Foundation::IInspectable>();

            for (auto octave = middlec::LowestChoice; octave <= middlec::HighestChoice; ++octave)
            {
                defaultItems.Append(winrt::box_value(winrt::hstring{ ChoiceName(*state, octave) }));
            }

            auto const defaultPicker = MakePicker(getString(L"MiddleCDefaultLabel"), defaultItems, defaultOctave - middlec::LowestChoice);
            state->DefaultPicker = defaultPicker;
            panel.Children().Append(defaultPicker);

            auto const defaultWarning = MakeWarning(
                winrt::hstring{ FormatText(getString(L"MiddleCInvalidDefault"), FoundText(*state, current.Default), ChoiceName(*state, defaultOctave)) },
                current.Default.State == middlec::ValueState::Invalid);
            state->DefaultWarning = defaultWarning;
            panel.Children().Append(defaultWarning);

            auto defaultHelp = MakeText(getString(L"MiddleCDefaultHelp"));
            defaultHelp.Opacity(0.8);
            panel.Children().Append(defaultHelp);

            auto appItems = winrt::single_threaded_observable_vector<winrt::Windows::Foundation::IInspectable>();
            appItems.Append(winrt::box_value(winrt::hstring{ UseDefaultText(*state, defaultOctave) }));

            for (auto octave = middlec::LowestChoice; octave <= middlec::HighestChoice; ++octave)
            {
                appItems.Append(winrt::box_value(winrt::hstring{ ChoiceName(*state, octave) }));
            }

            auto const appSelected = current.Override.State == middlec::ValueState::Valid
                ? 1 + current.Override.Octave - middlec::LowestChoice
                : 0;

            auto const appPicker = MakePicker(getString(L"MiddleCAppLabel"), appItems, appSelected);
            state->AppPicker = appPicker;
            panel.Children().Append(appPicker);

            auto const appWarning = MakeWarning(
                winrt::hstring{ FormatText(getString(L"MiddleCInvalidOverride"), FoundText(*state, current.Override)) },
                current.Override.State == middlec::ValueState::Invalid);
            state->AppWarning = appWarning;
            panel.Children().Append(appWarning);

            auto const saveFailed = MakeWarning(getString(L"MiddleCSaveFailed"), false);
            state->SaveFailed = saveFailed;
            panel.Children().Append(saveFailed);

            // added after the selections are set, so building the panel writes nothing
            defaultPicker.SelectionChanged([state](auto&&, auto&&)
                {
                    try
                    {
                        OnDefaultPicked(state);
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                    }
                });

            appPicker.SelectionChanged([state](auto&&, auto&&)
                {
                    try
                    {
                        OnAppPicked(state);
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                    }
                });

            return panel;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return wuxc::StackPanel{};
        }
    }
}
