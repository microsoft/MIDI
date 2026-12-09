// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "AppearanceSettings.h"
#include "AppSettings.h"

namespace midisequencer
{
    _Use_decl_annotations_
    AppearanceSettingsAccess MakeAppAppearanceSettingsAccess(
        AppSettings& settings, std::function<void()> refresh,
        std::function<std::wstring(std::wstring_view)> localize)
    {
        AppearanceSettingsAccess access{};
        access.Read = [&settings](AppearanceSetting setting) -> std::wstring
        {
            switch (setting)
            {
            case AppearanceSetting::Style: return settings.StyleId();
            case AppearanceSetting::Theme: return std::to_wstring(static_cast<uint32_t>(settings.Theme()));
            case AppearanceSetting::Backdrop: return std::to_wstring(static_cast<uint32_t>(settings.Backdrop()));
            case AppearanceSetting::UseCustomBackgroundColor: return settings.UseCustomBackgroundColor() ? L"1" : L"0";
            case AppearanceSetting::BackgroundColorArgb: return std::to_wstring(settings.BackgroundColorArgb());
            default: winrt::throw_hresult(E_INVALIDARG);
            }
        };
        access.Write = [&settings](AppearanceSetting setting, std::wstring const& value)
        {
            THROW_HR_IF(E_INVALIDARG, !IsValidAppearanceSettingValue(setting, value));
            if (setting == AppearanceSetting::Style)
            {
                settings.StyleId(value);
                return;
            }
            auto const number = AppearanceSettingNumber(value);
            THROW_HR_IF(E_INVALIDARG, !number);
            switch (setting)
            {
            case AppearanceSetting::Theme: settings.Theme(static_cast<AppTheme>(*number)); break;
            case AppearanceSetting::Backdrop: settings.Backdrop(static_cast<WindowBackdrop>(*number)); break;
            case AppearanceSetting::UseCustomBackgroundColor: settings.UseCustomBackgroundColor(*number != 0); break;
            case AppearanceSetting::BackgroundColorArgb: settings.BackgroundColorArgb(*number); break;
            default: winrt::throw_hresult(E_INVALIDARG);
            }
        };
        access.Refresh = std::move(refresh);
        access.Localize = std::move(localize);
        access.EditGate = settings.AppearanceEdits();
        return access;
    }
}
