// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "EditJournal.h"

#include <algorithm>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace midisequencer
{
    class AppSettings;

    // Every setting from the former gear popup, and the window's Always on top. The type names
    // keep the Appearance prefix they had when this held only the Appearance page.
    enum class AppearanceSetting : uint8_t
    {
        Style,
        Theme,
        Backdrop,
        UseCustomBackgroundColor,
        BackgroundColorArgb,
        TimelineScrollBar,
        TimelineScrollBarPlace,
        AutoSave,
        ShowRomanNumerals,
        NoteNames,
        NoteNamesCustomFlats,
        MiddleCOverride,
        MiddleCDefault,
        DefaultOutput,
        ShowAssistant,
        AlwaysOnTop,
        // Record performance: where its files go, and whether they're clip files.
        PerformanceFolder,
        PerformanceFormat,
        // The Chords window: theory terms or plain words, and whether pointing at a chord plays it.
        ChordTheoryTerms,
        PlayChordsOnHover,
        // Whether File > New starts with the Key and chords row.
        KeyAndChordsInNewSequences,
    };

    struct AppearanceSettingChoice
    {
        std::wstring_view Value;
        std::wstring_view NameResourceKey;
        // The SettingsModel value: a stable English word that scripts and macros can use.
        std::wstring_view ModelValue{};
        std::wstring_view DescriptionResourceKey{};
    };

    struct AppearanceSettingDefinition
    {
        AppearanceSetting Setting;
        std::wstring_view Key;
        std::wstring_view NameResourceKey;
        // False for app records and for settings an undo can't safely replay. Those still apply
        // through Change, but make no journal entry.
        bool Journaled;
        std::span<AppearanceSettingChoice const> Choices;
    };

    // Middle C is named in octave 3, 4 or 5. An empty value means the octave isn't chosen (or the
    // stored one isn't valid), so the tool follows the default.
    inline constexpr uint32_t LowestMiddleCOctave = 3;
    inline constexpr uint32_t HighestMiddleCOctave = 5;

    // The bits Custom note names keep, one for each black key.
    inline constexpr uint32_t CustomFlatsMask = 0x1F;

    // The default output is one value: "<length of id>:<id><name>", with the length in canonical
    // decimal. "0:" is no device, which means the General MIDI Synth. Any characters are allowed,
    // so every stored id and name round-trips.
    struct DefaultOutputSettingParts
    {
        std::wstring_view Id;
        std::wstring_view Name;
    };
    std::wstring EncodeDefaultOutputSetting(_In_ std::wstring_view id, _In_ std::wstring_view name);
    // The parts view into value, so value must outlive them.
    std::optional<DefaultOutputSettingParts> DecodeDefaultOutputSetting(_In_ std::wstring_view value) noexcept;

    // The performance folder is empty for the usual folder, or a full path: a drive ("C:\..."), a
    // network share with its share name ("\\server\share..."), or the extended-length form of
    // either ("\\?\C:\...", "\\?\UNC\server\share..."). Outside the extended form, "/" separates
    // folders as "\" does, as it does everywhere in Windows. None of the characters Windows doesn't
    // allow in a path. Whether the folder is there is checked when a performance is saved, not here.
    bool IsValidPerformanceFolder(_In_ std::wstring_view value) noexcept;

    // Window placement, recent lists, the last folder and pane layouts are not part of this catalog.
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

    // Journal values are style IDs, canonical unsigned decimal strings, an empty or decimal middle C
    // octave, or the default output's encoding above. They are not a new storage format: the
    // AppSettings bridge keeps the existing strings, DWORDs and defaults.
    std::optional<uint32_t> AppearanceSettingNumber(_In_ std::wstring_view value) noexcept;

    class AppearanceEditToken
    {
    public:
        AppearanceEditToken() noexcept = default;

    private:
        friend class AppearanceEditGate;
        friend class AppearanceSettingsAdapter;
        struct Identity {};
        std::shared_ptr<Identity const> m_identity{};
    };

    // UI-thread only. Every adapter for the same settings instance shares this ownership,
    // including the short apply guard. No preferences are stored here.
    class AppearanceEditGate
    {
    public:
        AppearanceEditGate() noexcept = default;
        AppearanceEditGate(AppearanceEditGate const&) = delete;
        AppearanceEditGate& operator=(AppearanceEditGate const&) = delete;

    private:
        friend class AppearanceSettingsAdapter;
        std::shared_ptr<AppearanceEditToken::Identity const> m_active{};
        bool m_applying{ false };
    };

    struct AppearanceSettingsAccess
    {
        std::function<std::wstring(AppearanceSetting)> Read;
        std::function<void(AppearanceSetting, std::wstring const&)> Write;
        // Called with the setting just written. Must throw if the change can't be shown.
        std::function<void(AppearanceSetting)> Refresh;
        std::function<std::wstring(std::wstring_view)> Localize;
        std::shared_ptr<AppearanceEditGate> EditGate;
    };

    // The production accessors use AppSettings directly, with no cached copy. The app supplies
    // resource lookup and a checked refresh for each setting: RefreshStyleChecked for the five
    // Appearance settings, not the legacy noexcept entry point. The callback must also throw if
    // its window is unavailable.
    AppearanceSettingsAccess MakeAppAppearanceSettingsAccess(
        _Inout_ AppSettings& settings,
        _In_ std::function<void(AppearanceSetting)> refresh,
        _In_ std::function<std::wstring(std::wstring_view)> localize);

    // UI-thread only, one per window's journal. The journal and access callbacks must outlive
    // use of this adapter. Neither the adapter nor its callbacks own a backdrop or window.
    class AppearanceSettingsAdapter final : public SettingsJournalTarget
    {
    public:
        AppearanceSettingsAdapter(_Inout_ EditJournal& journal, _In_ AppearanceSettingsAccess access);
        // Cancel before closing/disconnecting the window. Destruction only releases ownership;
        // it cannot restore settings because the apply callback may no longer be usable.
        ~AppearanceSettingsAdapter() noexcept override;
        AppearanceSettingsAdapter(AppearanceSettingsAdapter const&) = delete;
        AppearanceSettingsAdapter& operator=(AppearanceSettingsAdapter const&) = delete;

        // Immediate controls and commands use this operation. A no-op makes no journal entry and
        // leaves redo intact. A setting that isn't journaled reports Done with no step name. The
        // caller reports CommandResult through the normal command path.
        CommandResult Change(_In_ std::wstring_view key, _In_ std::wstring_view value);

        // The value as Change and the journal see it, read from the settings each time.
        std::wstring Current(_In_ AppearanceSetting setting) const;

        // Use a fresh output token and retain it only on Done. Tokens may be copied into
        // callbacks; an old token cannot affect a later gesture or another adapter.
        // Begin writes nothing. Previews apply without history; Commit records one original-
        // to-final edit without reapplying it. Cancel restores only a still-owned value.
        // A stale stored value or an apply failure ends the owning gesture, not a newer one.
        CommandResult BeginColorEdit(_Out_ AppearanceEditToken& token);
        CommandResult PreviewColor(_In_ AppearanceEditToken const& token, _In_ uint32_t argb);
        CommandResult CommitColorEdit(_In_ AppearanceEditToken const& token);
        CommandResult CancelColorEdit(_In_ AppearanceEditToken const& token);

        // True for any adapter sharing these settings. Gate Undo/Redo before entering the
        // journal, and invalidate every participating window's command state after each gesture
        // operation, even on failure.
        bool ColorEditActive() const noexcept;

        SettingApplyResult ApplyIfUnchanged(
            _In_ std::wstring_view key,
            _In_ std::wstring_view expected,
            _In_ std::wstring_view value) override;

    private:
        struct ColorEdit
        {
            std::shared_ptr<AppearanceEditToken::Identity const> Identity;
            SettingsEdit Edit;
        };

        SettingApplyResult Apply(
            _In_ AppearanceSettingDefinition const& definition,
            _In_ std::wstring const& expected,
            _In_ std::wstring const& value,
            _Inout_opt_ SettingsEdit* edit,
            _Out_opt_ bool* writeAttempted = nullptr);

        SettingApplyResult RecordIfCurrent(
            _In_ AppearanceSettingDefinition const& definition,
            _Inout_ SettingsEdit& edit);
        bool OwnsColorEdit(_In_ AppearanceEditToken const& token) const noexcept;
        void EndColorEdit() noexcept;
        SettingApplyResult RestoreColorEdit(_In_opt_ std::wstring const* attempted);
        [[noreturn]] void AbortColorEdit(
            _In_ std::exception_ptr failure,
            _In_opt_ std::wstring const* attempted);

        EditJournal& m_journal;
        AppearanceSettingsAccess m_access;
        std::optional<ColorEdit> m_colorEdit{};
    };
}
