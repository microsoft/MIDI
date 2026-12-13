// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "HighResolutionValuePanel.h"
#include "HighResolutionValueSettings.h"
#include "ChoiceList.h"

namespace midiapp
{
    namespace
    {
        namespace xaml = winrt::Microsoft::UI::Xaml;
        namespace controls = xaml::Controls;

        struct PanelState
        {
            std::function<winrt::hstring(std::wstring_view)> GetString{};
            std::function<void()> OnChanged{};
            winrt::weak_ref<controls::ComboBox> DefaultPicker{};
            winrt::weak_ref<controls::ComboBox> AppPicker{};
            winrt::weak_ref<controls::InfoBar> DefaultWarning{};
            winrt::weak_ref<controls::InfoBar> AppWarning{};
            winrt::weak_ref<controls::InfoBar> SaveFailed{};
            bool Updating{ false };
        };

        void ShowWarning(_In_ winrt::weak_ref<controls::InfoBar> const& weak, _In_ bool show)
        {
            if (auto const bar = weak.get())
            {
                bar.IsOpen(show);
                bar.Visibility(show ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            }
        }

        void Refresh(_In_ PanelState& state)
        {
            state.Updating = true;
            auto const done = wil::scope_exit([&state]() noexcept { state.Updating = false; });
            auto const current = valuedisplay::Current();
            if (auto const picker = state.DefaultPicker.get())
            {
                picker.SelectedIndex(static_cast<int32_t>(current.DefaultScale()));
            }
            if (auto const picker = state.AppPicker.get())
            {
                picker.Items().SetAt(0, MakeChoice(state.GetString(current.DefaultScale() == ValueDisplayScale::Percent
                    ? L"HighResolutionUseDefaultPercent" : L"HighResolutionUseDefaultSevenBit"), 0));
                picker.SelectedIndex(current.Override.State == valuedisplay::ValueState::Valid
                    ? 1 + static_cast<int32_t>(current.Override.Scale) : 0);
            }
            ShowWarning(state.DefaultWarning, current.Default.State == valuedisplay::ValueState::Invalid);
            ShowWarning(state.AppWarning, current.Override.State == valuedisplay::ValueState::Invalid);
        }

        void Picked(_In_ PanelState& state, _In_ bool isDefault)
        {
            auto const picker = (isDefault ? state.DefaultPicker : state.AppPicker).get();
            if (state.Updating || !picker || picker.SelectedIndex() < 0)
            {
                return;
            }

            auto const before = valuedisplay::Scale();
            auto const index = picker.SelectedIndex();
            auto const result = isDefault
                ? valuedisplay::SetDefault(static_cast<ValueDisplayScale>(index))
                : valuedisplay::SetOverride(index == 0 ? std::nullopt
                    : std::optional{ static_cast<ValueDisplayScale>(index - 1) });
            LOG_IF_FAILED(result);
            Refresh(state);
            ShowWarning(state.SaveFailed, FAILED(result));
            if (SUCCEEDED(result) && valuedisplay::Scale() != before && state.OnChanged)
            {
                state.OnChanged();
            }
        }
    }

    _Use_decl_annotations_
    winrt::Microsoft::UI::Xaml::UIElement MakeHighResolutionValuePanel(
        std::function<winrt::hstring(std::wstring_view)> const& getString,
        std::function<void()> const& onChanged)
    {
        auto state = std::make_shared<PanelState>();
        state->GetString = getString;
        state->OnChanged = onChanged;

        controls::StackPanel panel{};
        panel.Spacing(8);
        panel.MaxWidth(320);

        auto const text = [&](std::wstring_view key)
            {
                controls::TextBlock block{};
                block.Text(getString(key));
                block.TextWrapping(xaml::TextWrapping::Wrap);
                panel.Children().Append(block);
                return block;
            };
        auto const heading = text(L"SettingHighResolutionValues");
        heading.Style(xaml::Application::Current().Resources().Lookup(winrt::box_value(L"BodyStrongTextBlockStyle")).as<xaml::Style>());
        xaml::Automation::AutomationProperties::SetHeadingLevel(heading, xaml::Automation::Peers::AutomationHeadingLevel::Level2);

        auto const makePicker = [&](std::wstring_view header, bool useDefault)
            {
                controls::ComboBox picker{};
                picker.Header(winrt::box_value(getString(header)));
                picker.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                if (useDefault)
                {
                    AppendChoice(picker.Items(), getString(L"HighResolutionUseDefaultSevenBit"));
                }
                AppendChoice(picker.Items(), getString(L"HighResolutionSevenBit"));
                AppendChoice(picker.Items(), getString(L"HighResolutionPercent"));
                panel.Children().Append(picker);
                return picker;
            };
        auto const makeWarning = [&](std::wstring_view key)
            {
                controls::InfoBar warning{};
                warning.IsClosable(false);
                warning.Severity(controls::InfoBarSeverity::Warning);
                warning.Message(getString(key));
                panel.Children().Append(warning);
                return warning;
            };

        auto const defaultPicker = makePicker(L"HighResolutionDefaultLabel", false);
        state->DefaultPicker = defaultPicker;
        state->DefaultWarning = makeWarning(L"HighResolutionInvalidDefault");
        text(L"HighResolutionDefaultHelp");
        auto const appPicker = makePicker(L"HighResolutionAppLabel", true);
        state->AppPicker = appPicker;
        state->AppWarning = makeWarning(L"HighResolutionInvalidOverride");
        state->SaveFailed = makeWarning(L"HighResolutionSaveFailed");
        text(L"SettingHighResolutionValuesHint");
        Refresh(*state);
        ShowWarning(state->SaveFailed, false);

        defaultPicker.SelectionChanged([state](auto const&, auto const&)
            {
                try
                {
                    Picked(*state, true);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change the default value display scale.")
            });
        appPicker.SelectionChanged([state](auto const&, auto const&)
            {
                try
                {
                    Picked(*state, false);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change this app's value display scale.")
            });
        return panel;
    }
}
