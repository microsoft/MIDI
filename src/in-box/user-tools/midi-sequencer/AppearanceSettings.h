// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "EditJournal.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace midisequencer
{
    class AppSettings;

    enum class AppearanceSetting : uint8_t
    {
        Style,
        Theme,
        Backdrop,
        UseCustomBackgroundColor,
        BackgroundColorArgb,
    };

    struct AppearanceSettingChoice
    {
        std::wstring_view Value;
        std::wstring_view NameResourceKey;
    };

    struct AppearanceSettingDefinition
    {
        AppearanceSetting Setting;
        std::wstring_view Key;
        std::wstring_view NameResourceKey;
        bool Journaled;
        std::span<AppearanceSettingChoice const> Choices;
    };

    // App records and pane layouts are deliberately not part of this catalog.
    std::span<AppearanceSettingDefinition const> AppearanceSettingsCatalog() noexcept;
    AppearanceSettingDefinition const* FindAppearanceSetting(_In_ std::wstring_view key) noexcept;
    // Unknown but well-formed IDs retain the existing Night drive fallback and can be restored.
    inline bool IsValidAppearanceStyleId(_In_ std::wstring_view value) noexcept
    {
        return !value.empty() && value.size() <= 64 &&
            std::all_of(value.begin(), value.end(), [](wchar_t c)
            {
                return (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-';
            });
    }
    bool IsValidAppearanceSettingValue(_In_ AppearanceSetting setting, _In_ std::wstring_view value) noexcept;

    // Journal values are style IDs or canonical unsigned decimal strings. They are not a new
    // storage format: the AppSettings bridge keeps the existing strings, DWORDs and defaults.
    std::optional<uint32_t> AppearanceSettingNumber(_In_ std::wstring_view value) noexcept;

    struct AppearanceSettingsAccess
    {
        std::function<std::wstring(AppearanceSetting)> Read;
        std::function<void(AppearanceSetting, std::wstring const&)> Write;
        std::function<void()> Refresh;
        std::function<std::wstring(std::wstring_view)> Localize;
    };

    // The production accessors use AppSettings directly, with no cached copy. The app supplies
    // resource lookup and a checked apply callback (RefreshStyleChecked), not the legacy
    // noexcept entry point. The callback must also throw if its window is unavailable.
    AppearanceSettingsAccess MakeAppAppearanceSettingsAccess(
        _Inout_ AppSettings& settings,
        _In_ std::function<void()> refresh,
        _In_ std::function<std::wstring(std::wstring_view)> localize);

    // UI-thread only, one per window's journal. The journal and access callbacks must outlive
    // use of this adapter. Neither the adapter nor its callbacks own a backdrop or window.
    class AppearanceSettingsAdapter final : public SettingsJournalTarget
    {
    public:
        AppearanceSettingsAdapter(_Inout_ EditJournal& journal, _In_ AppearanceSettingsAccess access);
        AppearanceSettingsAdapter(AppearanceSettingsAdapter const&) = delete;
        AppearanceSettingsAdapter& operator=(AppearanceSettingsAdapter const&) = delete;

        // All controls and commands use this operation. A no-op makes no journal entry and
        // leaves redo intact. The caller reports CommandResult through the normal command path.
        CommandResult Change(_In_ std::wstring_view key, _In_ std::wstring_view value);

        SettingApplyResult ApplyIfUnchanged(
            _In_ std::wstring_view key,
            _In_ std::wstring_view expected,
            _In_ std::wstring_view value) override;

    private:
        SettingApplyResult Apply(
            _In_ AppearanceSettingDefinition const& definition,
            _In_ std::wstring const& expected,
            _In_ std::wstring const& value,
            _Inout_opt_ SettingsEdit* edit);

        EditJournal& m_journal;
        AppearanceSettingsAccess m_access;
        bool m_applying{ false };
    };
}
