// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppearanceSettings.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace midisequencer
{
    namespace
    {
        constexpr AppearanceSettingChoice Styles[]{
            { L"night-drive", L"StyleNightDrive" },
            { L"tactile", L"StyleTactile" },
            { L"aluminum", L"StyleAluminum" },
            { L"vellum", L"StyleVellum" },
        };
        constexpr AppearanceSettingChoice Themes[]{
            { L"0", L"AppearanceThemeSystem" },
            { L"1", L"AppearanceThemeLight" },
            { L"2", L"AppearanceThemeDark" },
        };
        constexpr AppearanceSettingChoice Backdrops[]{
            { L"0", L"AppearanceBackdropSolid" },
            { L"1", L"AppearanceBackdropMica" },
            { L"2", L"AppearanceBackdropAcrylic" },
        };
        constexpr AppearanceSettingDefinition ColorDefinition{
            AppearanceSetting::BackgroundColorArgb, L"settings.backgroundColorArgb", L"AppearanceColorPickerName", true, {},
        };
        constexpr AppearanceSettingDefinition Catalog[]{
            { AppearanceSetting::Style, L"settings.style", L"AppearanceStyle", true, Styles },
            { AppearanceSetting::Theme, L"settings.theme", L"AppearanceTheme", true, Themes },
            { AppearanceSetting::Backdrop, L"settings.windowBackdrop", L"AppearanceBackdrop", true, Backdrops },
            { AppearanceSetting::UseCustomBackgroundColor, L"settings.useCustomBackgroundColor", L"AppearanceCustomColor", true, {} },
            ColorDefinition,
        };

        class ApplyingScope
        {
        public:
            explicit ApplyingScope(_Inout_ bool& applying) noexcept : m_applying(applying) { m_applying = true; }
            ~ApplyingScope() { m_applying = false; }
            ApplyingScope(ApplyingScope const&) = delete;
            ApplyingScope& operator=(ApplyingScope const&) = delete;
        private:
            bool& m_applying;
        };
    }

    std::span<AppearanceSettingDefinition const> AppearanceSettingsCatalog() noexcept
    {
        return Catalog;
    }

    _Use_decl_annotations_
    AppearanceSettingDefinition const* FindAppearanceSetting(std::wstring_view key) noexcept
    {
        auto const found = std::find_if(std::begin(Catalog), std::end(Catalog),
            [key](auto const& definition) { return definition.Key == key; });
        return found == std::end(Catalog) ? nullptr : found;
    }

    _Use_decl_annotations_
    std::optional<uint32_t> AppearanceSettingNumber(std::wstring_view value) noexcept
    {
        if (value.empty() || value.size() > 10 || (value.size() > 1 && value.front() == L'0'))
        {
            return std::nullopt;
        }

        uint32_t number{ 0 };
        for (auto const c : value)
        {
            if (c < L'0' || c > L'9')
            {
                return std::nullopt;
            }
            auto const digit = static_cast<uint32_t>(c - L'0');
            if (number > (std::numeric_limits<uint32_t>::max() - digit) / 10u)
            {
                return std::nullopt;
            }
            number = number * 10u + digit;
        }
        return number;
    }

    _Use_decl_annotations_
    bool IsValidAppearanceSettingValue(AppearanceSetting setting, std::wstring_view value) noexcept
    {
        if (setting == AppearanceSetting::Style)
        {
            return IsValidAppearanceStyleId(value);
        }
        auto const number = AppearanceSettingNumber(value);
        if (!number)
        {
            return false;
        }
        switch (setting)
        {
        case AppearanceSetting::Theme:
        case AppearanceSetting::Backdrop:
            return *number <= 2;
        case AppearanceSetting::UseCustomBackgroundColor:
            return *number <= 1;
        case AppearanceSetting::BackgroundColorArgb:
            return true;
        default:
            return false;
        }
    }

    _Use_decl_annotations_
    AppearanceSettingsAdapter::AppearanceSettingsAdapter(EditJournal& journal, AppearanceSettingsAccess access) :
        m_journal(journal), m_access(std::move(access))
    {
        if (!m_access.Read || !m_access.Write || !m_access.Refresh || !m_access.Localize || !m_access.EditGate)
        {
            throw std::invalid_argument("Appearance settings require read, write, refresh and localization callbacks and a shared edit gate.");
        }
    }

    AppearanceSettingsAdapter::~AppearanceSettingsAdapter() noexcept
    {
        EndColorEdit();
    }

    _Use_decl_annotations_
    CommandResult AppearanceSettingsAdapter::Change(std::wstring_view key, std::wstring_view value)
    {
        if (ColorEditActive())
        {
            return CommandNotAvailable(GestureMessageKey);
        }
        auto const definition = FindAppearanceSetting(key);
        if (definition == nullptr || !IsValidAppearanceSettingValue(definition->Setting, value))
        {
            return CommandFailed(UnexpectedFailureMessageKey, L"Unknown appearance setting or invalid value.");
        }
        if (m_access.EditGate->m_applying)
        {
            return CommandFailed(UnexpectedFailureMessageKey, L"An appearance change is already being applied.");
        }
        ApplyingScope applying{ m_access.EditGate->m_applying };

        std::wstring const after{ value };
        auto const before = m_access.Read(definition->Setting);
        if (before == after)
        {
            return CommandDone();
        }
        auto const name = m_access.Localize(definition->NameResourceKey);
        if (name.empty())
        {
            return CommandFailed(UnexpectedFailureMessageKey, L"The appearance setting's name resource is missing.");
        }
        SettingsEdit edit{ std::wstring{ key }, name, before, after };
        auto done = CommandDone(name);

        switch (Apply(*definition, before, after, definition->Journaled ? &edit : nullptr))
        {
        case SettingApplyResult::Done: return done;
        case SettingApplyResult::Changed: return CommandStale(StaleReason::SettingChanged);
        default: return CommandFailed(UnexpectedFailureMessageKey, L"The appearance setting could not be applied.");
        }
    }

    _Use_decl_annotations_
    CommandResult AppearanceSettingsAdapter::BeginColorEdit(AppearanceEditToken& token)
    {
        token = {};
        if (ColorEditActive() || m_access.EditGate->m_applying)
        {
            return CommandNotAvailable(GestureMessageKey);
        }
        ApplyingScope applying{ m_access.EditGate->m_applying };

        auto const before = m_access.Read(ColorDefinition.Setting);
        if (!IsValidAppearanceSettingValue(ColorDefinition.Setting, before))
        {
            return CommandFailed(UnexpectedFailureMessageKey, L"The stored appearance color is invalid.");
        }
        auto const name = m_access.Localize(ColorDefinition.NameResourceKey);
        if (name.empty())
        {
            return CommandFailed(UnexpectedFailureMessageKey, L"The appearance setting's name resource is missing.");
        }
        auto identity = std::make_shared<AppearanceEditToken::Identity const>();
        ColorEdit edit{ identity, { std::wstring{ ColorDefinition.Key }, name, before, before } };
        auto done = CommandDone();
        if (m_access.Read(ColorDefinition.Setting) != before)
        {
            return CommandStale(StaleReason::SettingChanged);
        }

        m_colorEdit.emplace(std::move(edit));
        m_access.EditGate->m_active = identity;
        token.m_identity = std::move(identity);
        return done;
    }

    _Use_decl_annotations_
    CommandResult AppearanceSettingsAdapter::PreviewColor(AppearanceEditToken const& token, uint32_t argb)
    {
        if (!OwnsColorEdit(token))
        {
            return CommandStale(StaleReason::SettingChanged);
        }
        if (m_access.EditGate->m_applying)
        {
            return CommandNotAvailable(GestureMessageKey);
        }
        ApplyingScope applying{ m_access.EditGate->m_applying };
        std::wstring after{};
        bool writeAttempted{ false };
        try
        {
            after = std::to_wstring(argb);
            auto done = CommandDone();
            auto const result = Apply(ColorDefinition, m_colorEdit->Edit.After, after, nullptr, &writeAttempted);
            if (result == SettingApplyResult::Done)
            {
                m_colorEdit->Edit.After = std::move(after);
                return done;
            }
            if (result == SettingApplyResult::Changed)
            {
                auto stale = CommandStale(StaleReason::SettingChanged);
                EndColorEdit();
                return stale;
            }
            throw std::runtime_error("Unable to apply the appearance color preview.");
        }
        catch (...)
        {
            AbortColorEdit(std::current_exception(), writeAttempted ? &after : nullptr);
        }
    }

    _Use_decl_annotations_
    CommandResult AppearanceSettingsAdapter::CommitColorEdit(AppearanceEditToken const& token)
    {
        if (!OwnsColorEdit(token))
        {
            return CommandStale(StaleReason::SettingChanged);
        }
        if (m_access.EditGate->m_applying)
        {
            return CommandNotAvailable(GestureMessageKey);
        }
        ApplyingScope applying{ m_access.EditGate->m_applying };
        try
        {
            // Keep the gesture's original and last values intact if recording throws.
            auto edit = m_colorEdit->Edit;
            auto done = CommandDone(edit.Before == edit.After ? std::wstring{} : edit.Name);
            auto const result = RecordIfCurrent(ColorDefinition, edit);
            if (result == SettingApplyResult::Done)
            {
                EndColorEdit();
                return done;
            }
            if (result == SettingApplyResult::Changed)
            {
                auto stale = CommandStale(StaleReason::SettingChanged);
                EndColorEdit();
                return stale;
            }
            throw std::runtime_error("Unable to commit the appearance color edit.");
        }
        catch (...)
        {
            AbortColorEdit(std::current_exception(), nullptr);
        }
    }

    _Use_decl_annotations_
    CommandResult AppearanceSettingsAdapter::CancelColorEdit(AppearanceEditToken const& token)
    {
        if (!OwnsColorEdit(token))
        {
            return CommandStale(StaleReason::SettingChanged);
        }
        if (m_access.EditGate->m_applying)
        {
            return CommandNotAvailable(GestureMessageKey);
        }
        ApplyingScope applying{ m_access.EditGate->m_applying };
        try
        {
            auto done = CommandDone();
            auto const result = RestoreColorEdit(nullptr);
            if (result == SettingApplyResult::Changed)
            {
                auto stale = CommandStale(StaleReason::SettingChanged);
                EndColorEdit();
                return stale;
            }
            EndColorEdit();
            return done;
        }
        catch (...)
        {
            EndColorEdit();
            std::throw_with_nested(std::runtime_error("Unable to restore the appearance setting while canceling a color edit."));
        }
    }

    bool AppearanceSettingsAdapter::ColorEditActive() const noexcept
    {
        return m_access.EditGate->m_active != nullptr;
    }

    _Use_decl_annotations_
    bool AppearanceSettingsAdapter::OwnsColorEdit(AppearanceEditToken const& token) const noexcept
    {
        return m_colorEdit && token.m_identity != nullptr &&
            token.m_identity == m_colorEdit->Identity && token.m_identity == m_access.EditGate->m_active;
    }

    void AppearanceSettingsAdapter::EndColorEdit() noexcept
    {
        if (m_colorEdit && m_colorEdit->Identity == m_access.EditGate->m_active)
        {
            m_access.EditGate->m_active.reset();
        }
        m_colorEdit.reset();
    }

    _Use_decl_annotations_
    SettingApplyResult AppearanceSettingsAdapter::RestoreColorEdit(std::wstring const* attempted)
    {
        auto const current = m_access.Read(ColorDefinition.Setting);
        if (current != m_colorEdit->Edit.After && (attempted == nullptr || current != *attempted))
        {
            return SettingApplyResult::Changed;
        }
        auto const result = Apply(ColorDefinition, current, m_colorEdit->Edit.Before, nullptr);
        if (result == SettingApplyResult::Failed)
        {
            throw std::runtime_error("The original appearance color could not be restored.");
        }
        return result;
    }

    _Use_decl_annotations_
    void AppearanceSettingsAdapter::AbortColorEdit(std::exception_ptr failure, std::wstring const* attempted)
    {
        try
        {
            (void)RestoreColorEdit(attempted);
        }
        catch (...)
        {
            EndColorEdit();
            std::throw_with_nested(std::runtime_error("Unable to restore the appearance setting after a failed color edit."));
        }
        EndColorEdit();
        std::rethrow_exception(failure);
    }

    _Use_decl_annotations_
    SettingApplyResult AppearanceSettingsAdapter::ApplyIfUnchanged(
        std::wstring_view key, std::wstring_view expected, std::wstring_view value)
    {
        if (ColorEditActive() || m_access.EditGate->m_applying)
        {
            return SettingApplyResult::Failed;
        }
        auto const definition = FindAppearanceSetting(key);
        if (definition == nullptr)
        {
            return SettingApplyResult::Gone;
        }
        ApplyingScope applying{ m_access.EditGate->m_applying };
        return Apply(*definition, std::wstring{ expected }, std::wstring{ value }, nullptr);
    }

    _Use_decl_annotations_
    SettingApplyResult AppearanceSettingsAdapter::RecordIfCurrent(
        AppearanceSettingDefinition const& definition, SettingsEdit& edit)
    {
        if (m_access.Read(definition.Setting) != edit.After)
        {
            return SettingApplyResult::Changed;
        }
        if (edit.Key != definition.Key ||
            !IsValidAppearanceSettingValue(definition.Setting, edit.Before) ||
            !IsValidAppearanceSettingValue(definition.Setting, edit.After))
        {
            return SettingApplyResult::Failed;
        }
        if (definition.Journaled && edit.Before != edit.After)
        {
            m_journal.RecordSetting(std::move(edit));
        }
        return SettingApplyResult::Done;
    }

    _Use_decl_annotations_
    SettingApplyResult AppearanceSettingsAdapter::Apply(
        AppearanceSettingDefinition const& definition, std::wstring const& expected,
        std::wstring const& value, SettingsEdit* edit, bool* writeAttempted)
    {
        if (writeAttempted != nullptr)
        {
            *writeAttempted = false;
        }
        if (m_access.Read(definition.Setting) != expected)
        {
            return SettingApplyResult::Changed;
        }
        if (!IsValidAppearanceSettingValue(definition.Setting, expected) ||
            !IsValidAppearanceSettingValue(definition.Setting, value))
        {
            return SettingApplyResult::Failed;
        }
        if (expected == value)
        {
            return SettingApplyResult::Done;
        }
        try
        {
            if (writeAttempted != nullptr)
            {
                *writeAttempted = true;
            }
            m_access.Write(definition.Setting, value);
            auto const actual = m_access.Read(definition.Setting);
            if (actual != value)
            {
                return actual == expected ? SettingApplyResult::Failed : SettingApplyResult::Changed;
            }
            m_access.Refresh();
            if (edit != nullptr)
            {
                return RecordIfCurrent(definition, *edit);
            }
            if (m_access.Read(definition.Setting) != value)
            {
                return SettingApplyResult::Changed;
            }
            return SettingApplyResult::Done;
        }
        catch (...)
        {
            // A failed refresh or journal insertion takes back only this write, never a value
            // another operation installed in the meantime. Propagate failures to command handling.
            try
            {
                if (m_access.Read(definition.Setting) == value)
                {
                    m_access.Write(definition.Setting, expected);
                    if (m_access.Read(definition.Setting) != expected)
                    {
                        throw std::runtime_error("The previous appearance value could not be restored.");
                    }
                    m_access.Refresh();
                }
            }
            catch (...)
            {
                std::throw_with_nested(std::runtime_error("Unable to restore the appearance setting after a failed change."));
            }
            throw;
        }
    }
}
