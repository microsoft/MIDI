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

        // A choice's value is the registry value it saves, so the order a list shows them in
        // can change without changing what a choice means. "Use default" has no registry value.
        constexpr int32_t UseDefaultValue{ -1 };

        struct ScaleChoice
        {
            ValueDisplayScale Scale;
            wchar_t const* Key;
        };

        constexpr ScaleChoice ScaleChoices[]
        {
            { ValueDisplayScale::Percent, L"HighResolutionPercent" },
            { ValueDisplayScale::SevenBit, L"HighResolutionSevenBit" },
            { ValueDisplayScale::Raw, L"HighResolutionRaw" },
        };

        enum class Row
        {
            DefaultScale,
            AppScale,
            DefaultPlaces,
            AppPlaces,
        };

        struct PanelState
        {
            std::function<winrt::hstring(std::wstring_view)> GetString{};
            std::function<void()> OnChanged{};
            winrt::weak_ref<controls::ComboBox> DefaultPicker{};
            winrt::weak_ref<controls::ComboBox> AppPicker{};
            winrt::weak_ref<controls::ComboBox> DefaultPlacesPicker{};
            winrt::weak_ref<controls::ComboBox> AppPlacesPicker{};
            winrt::weak_ref<controls::InfoBar> DefaultWarning{};
            winrt::weak_ref<controls::InfoBar> AppWarning{};
            winrt::weak_ref<controls::InfoBar> DefaultPlacesWarning{};
            winrt::weak_ref<controls::InfoBar> AppPlacesWarning{};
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

        void SelectValue(_In_ winrt::weak_ref<controls::ComboBox> const& weak, _In_ int32_t value)
        {
            auto const picker = weak.get();
            if (!picker)
            {
                return;
            }

            auto const items = picker.Items();
            for (uint32_t i = 0; i < items.Size(); i++)
            {
                if (ChoiceValue(items.GetAt(i), INT32_MIN) == value)
                {
                    picker.SelectedIndex(static_cast<int32_t>(i));
                    return;
                }
            }
        }

        // "Use default ({0})" with the current default in place of {0}.
        winrt::hstring UseDefaultText(_In_ PanelState const& state, _In_ std::wstring_view key, _In_ std::wstring const& current)
        {
            std::wstring text{ state.GetString(key) };
            auto const at = text.find(L"{0}");
            if (at != std::wstring::npos)
            {
                text.replace(at, 3, current);
            }

            return winrt::hstring{ text };
        }

        wchar_t const* ScaleKey(_In_ ValueDisplayScale scale)
        {
            for (auto const& choice : ScaleChoices)
            {
                if (choice.Scale == scale)
                {
                    return choice.Key;
                }
            }

            return ScaleChoices[0].Key;
        }

        // The text of the choice the default would pick, such as "0-100%" or "1.00".
        std::wstring DefaultScaleText(_In_ PanelState const& state, _In_ ValueDisplayScale scale)
        {
            return std::wstring{ state.GetString(ScaleKey(scale)) };
        }

        void Refresh(_In_ PanelState& state)
        {
            state.Updating = true;
            auto const done = wil::scope_exit([&state]() noexcept { state.Updating = false; });
            auto const current = valuedisplay::Current();
            auto const defaultScale = current.DefaultScale();
            auto const effectiveScale = current.EffectiveScale();

            SelectValue(state.DefaultPicker, static_cast<int32_t>(defaultScale));
            if (auto const picker = state.AppPicker.get())
            {
                picker.Items().SetAt(0, MakeChoice(UseDefaultText(state, L"HighResolutionUseDefault", DefaultScaleText(state, defaultScale)), UseDefaultValue));
            }
            SelectValue(state.AppPicker, current.Override.State == valuedisplay::ValueState::Valid
                ? static_cast<int32_t>(current.Override.Scale) : UseDefaultValue);

            SelectValue(state.DefaultPlacesPicker, current.DefaultPlaces());
            if (auto const picker = state.DefaultPlacesPicker.get())
            {
                picker.IsEnabled(defaultScale != ValueDisplayScale::Raw);
            }
            if (auto const picker = state.AppPlacesPicker.get())
            {
                picker.Items().SetAt(0, MakeChoice(UseDefaultText(state, L"HighResolutionUseDefaultDecimals",
                    FormatDecimalPlacesExample(current.DefaultPlaces())), UseDefaultValue));
                picker.IsEnabled(effectiveScale != ValueDisplayScale::Raw);
            }
            SelectValue(state.AppPlacesPicker, current.OverrideDecimals.State == valuedisplay::ValueState::Valid
                ? current.OverrideDecimals.Places : UseDefaultValue);

            ShowWarning(state.DefaultWarning, current.Default.State == valuedisplay::ValueState::Invalid);
            ShowWarning(state.AppWarning, current.Override.State == valuedisplay::ValueState::Invalid);
            ShowWarning(state.DefaultPlacesWarning, current.DefaultDecimals.State == valuedisplay::ValueState::Invalid);
            ShowWarning(state.AppPlacesWarning, current.OverrideDecimals.State == valuedisplay::ValueState::Invalid);
        }

        void Picked(_In_ PanelState& state, _In_ Row row)
        {
            auto const& weak = row == Row::DefaultScale ? state.DefaultPicker
                : row == Row::AppScale ? state.AppPicker
                : row == Row::DefaultPlaces ? state.DefaultPlacesPicker : state.AppPlacesPicker;
            auto const picker = weak.get();
            if (state.Updating || !picker || !picker.SelectedItem())
            {
                return;
            }

            auto const value = ChoiceValue(picker.SelectedItem(), INT32_MIN);
            if (value == INT32_MIN)
            {
                return;
            }

            auto const before = valuedisplay::Format();
            std::optional<int32_t> const chosen = value == UseDefaultValue ? std::nullopt : std::optional{ value };
            HRESULT result{ E_UNEXPECTED };

            switch (row)
            {
            case Row::DefaultScale:
                result = valuedisplay::SetDefault(static_cast<ValueDisplayScale>(value));
                break;

            case Row::AppScale:
                result = valuedisplay::SetOverride(chosen ? std::optional{ static_cast<ValueDisplayScale>(*chosen) } : std::nullopt);
                break;

            case Row::DefaultPlaces:
                result = valuedisplay::SetDefaultDecimalPlaces(value);
                break;

            case Row::AppPlaces:
                result = valuedisplay::SetOverrideDecimalPlaces(chosen);
                break;
            }

            LOG_IF_FAILED(result);
            Refresh(state);
            ShowWarning(state.SaveFailed, FAILED(result));
            if (SUCCEEDED(result) && valuedisplay::Format() != before && state.OnChanged)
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

        // Stretch with a MaxWidth centers the panel in a wider host, such as a flyout.
        panel.HorizontalAlignment(xaml::HorizontalAlignment::Left);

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

        auto const makeScalePicker = [&](std::wstring_view header, bool useDefault)
            {
                controls::ComboBox picker{};
                picker.Header(winrt::box_value(getString(header)));
                picker.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                if (useDefault)
                {
                    AppendChoice(picker.Items(), getString(L"HighResolutionUseDefault"), UseDefaultValue);
                }
                for (auto const& choice : ScaleChoices)
                {
                    AppendChoice(picker.Items(), getString(choice.Key), static_cast<int32_t>(choice.Scale));
                }
                panel.Children().Append(picker);
                return picker;
            };
        auto const makePlacesPicker = [&](std::wstring_view header, bool useDefault)
            {
                controls::ComboBox picker{};
                picker.Header(winrt::box_value(getString(header)));
                picker.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                if (useDefault)
                {
                    AppendChoice(picker.Items(), getString(L"HighResolutionUseDefaultDecimals"), UseDefaultValue);
                }
                for (int32_t places = 0; places <= MaximumDecimalPlaces; places++)
                {
                    AppendChoice(picker.Items(), FormatDecimalPlacesExample(places), places);
                }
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

        auto const defaultPicker = makeScalePicker(L"HighResolutionDefaultLabel", false);
        state->DefaultPicker = defaultPicker;
        auto const defaultPlacesPicker = makePlacesPicker(L"HighResolutionDecimalsDefaultLabel", false);
        state->DefaultPlacesPicker = defaultPlacesPicker;
        state->DefaultWarning = makeWarning(L"HighResolutionInvalidDefault");
        state->DefaultPlacesWarning = makeWarning(L"HighResolutionInvalidDecimalsDefault");
        text(L"HighResolutionDefaultHelp");
        auto const appPicker = makeScalePicker(L"HighResolutionAppLabel", true);
        state->AppPicker = appPicker;
        auto const appPlacesPicker = makePlacesPicker(L"HighResolutionDecimalsAppLabel", true);
        state->AppPlacesPicker = appPlacesPicker;
        state->AppWarning = makeWarning(L"HighResolutionInvalidOverride");
        state->AppPlacesWarning = makeWarning(L"HighResolutionInvalidDecimalsOverride");
        state->SaveFailed = makeWarning(L"HighResolutionSaveFailed");
        text(L"HighResolutionDecimalsHelp");
        text(L"SettingHighResolutionValuesHint");
        Refresh(*state);
        ShowWarning(state->SaveFailed, false);

        defaultPicker.SelectionChanged([state](auto const&, auto const&)
            {
                try
                {
                    Picked(*state, Row::DefaultScale);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change the default value display scale.")
            });
        appPicker.SelectionChanged([state](auto const&, auto const&)
            {
                try
                {
                    Picked(*state, Row::AppScale);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change this app's value display scale.")
            });
        defaultPlacesPicker.SelectionChanged([state](auto const&, auto const&)
            {
                try
                {
                    Picked(*state, Row::DefaultPlaces);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change the default decimal places.")
            });
        appPlacesPicker.SelectionChanged([state](auto const&, auto const&)
            {
                try
                {
                    Picked(*state, Row::AppPlaces);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change this app's decimal places.")
            });
        return panel;
    }
}
