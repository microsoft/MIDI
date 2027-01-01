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
            { L"night-drive", L"StyleNightDrive", L"night-drive", L"StyleNightDriveDescription" },
            { L"tactile", L"StyleTactile", L"tactile", L"StyleTactileDescription" },
            { L"aluminum", L"StyleAluminum", L"aluminum", L"StyleAluminumDescription" },
            { L"vellum", L"StyleVellum", L"vellum", L"StyleVellumDescription" },
        };
        constexpr AppearanceSettingChoice Themes[]{
            { L"0", L"AppearanceThemeSystem", L"system" },
            { L"1", L"AppearanceThemeLight", L"light" },
            { L"2", L"AppearanceThemeDark", L"dark" },
        };
        constexpr AppearanceSettingChoice Backdrops[]{
            { L"0", L"AppearanceBackdropSolid", L"solid" },
            { L"1", L"AppearanceBackdropMica", L"mica" },
            { L"2", L"AppearanceBackdropAcrylic", L"acrylic" },
        };
        // Stored as TimelineScrollBar: 0 is the overview.
        constexpr AppearanceSettingChoice TimelineBars[]{
            { L"0", L"TimelineBarOverviewItem", L"overview" },
            { L"1", L"TimelineBarPlainItem", L"standard" },
        };
        // Stored as TimelineScrollBarPlace: 1 is above the ruler.
        constexpr AppearanceSettingChoice TimelineBarPlaces[]{
            { L"0", L"TimelineBarUnderItem", L"bottom" },
            { L"1", L"TimelineBarAboveItem", L"top" },
        };
        constexpr AppearanceSettingChoice NoteNameChoices[]{
            { L"0", L"NoteNamesFollowKey", L"followKey" },
            { L"1", L"NoteNamesSharps", L"sharps" },
            { L"2", L"NoteNamesFlats", L"flats" },
            { L"3", L"NoteNamesCustom", L"custom" },
        };
        constexpr AppearanceSettingChoice MiddleCOverrides[]{
            { L"", L"MiddleCFollowDefault", L"default" },
            { L"3", L"MiddleCChoiceC3", L"c3" },
            { L"4", L"MiddleCChoiceC4", L"c4" },
            { L"5", L"MiddleCChoiceC5", L"c5" },
        };
        // The panel never removes the shared default, so it has no empty choice.
        constexpr AppearanceSettingChoice MiddleCDefaults[]{
            { L"3", L"MiddleCChoiceC3", L"c3" },
            { L"4", L"MiddleCChoiceC4", L"c4" },
            { L"5", L"MiddleCChoiceC5", L"c5" },
        };
        constexpr AppearanceSettingChoice PerformanceFormats[]{
            { L"0", L"PerformanceFormatStandard", L"standardMidiFile" },
            { L"1", L"PerformanceFormatClip", L"clipFile" },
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
            { AppearanceSetting::TimelineScrollBar, L"settings.timelineScrollBar", L"AppearanceTimelineBar", true, TimelineBars },
            { AppearanceSetting::TimelineScrollBarPlace, L"settings.timelineScrollBarPlace", L"TimelineBarPlaceName", true, TimelineBarPlaces },
            // An app record (contracts 6.1 and 6.4): replaying it would start or stop saving the
            // song file, which an undo can't take back.
            { AppearanceSetting::AutoSave, L"settings.autoSave", L"AutoSaveHeader", false, {} },
            { AppearanceSetting::ShowRomanNumerals, L"settings.showRomanNumerals", L"RomanNumeralsHeader", true, {} },
            { AppearanceSetting::NoteNames, L"settings.noteNames", L"NoteNamesHeader", true, NoteNameChoices },
            { AppearanceSetting::NoteNamesCustomFlats, L"settings.noteNamesCustomFlats", L"NoteNamesCustomFlatsName", true, {} },
            // Undo of an invalid stored override removes it, which names middle C the same way.
            { AppearanceSetting::MiddleCOverride, L"settings.middleCOverride", L"MiddleCOverrideName", true, MiddleCOverrides },
            // Shared by every Windows MIDI tool. Another tool can change it without this one
            // seeing it, so an undo couldn't tell whether it would overwrite a newer choice.
            { AppearanceSetting::MiddleCDefault, L"settings.middleCDefault", L"MiddleCDefaultName", false, MiddleCDefaults },
            { AppearanceSetting::DefaultOutput, L"settings.defaultOutput", L"DefaultOutputHeader", true, {} },
            { AppearanceSetting::ShowAssistant, L"settings.showAssistant", L"AssistantSettingHeader", true, {} },
            // Window state, an app record like the window's placement, even on a Settings page.
            { AppearanceSetting::AlwaysOnTop, L"settings.alwaysOnTop", L"AlwaysOnTopName", false, {} },
            // Only where the next performance is saved, and in what kind of file, so putting the
            // old choice back is the whole undo.
            { AppearanceSetting::PerformanceFolder, L"settings.performanceFolder", L"PerformanceFolderTitle", true, {} },
            { AppearanceSetting::PerformanceFormat, L"settings.performanceFormat", L"PerformanceFormatTitle", true, PerformanceFormats },
            { AppearanceSetting::ChordTheoryTerms, L"settings.chordTheoryTerms", L"ChordTheoryTermsName", true, {} },
            { AppearanceSetting::PlayChordsOnHover, L"settings.playChordsOnHover", L"PlayChordsOnHoverName", true, {} },
            // Read only when File > New makes a sequence, so putting the old choice back is the whole undo.
            { AppearanceSetting::KeyAndChordsInNewSequences, L"settings.keyAndChordsInNewSequences", L"KeyAndChordsInNewSequencesName", true, {} },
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
    std::wstring EncodeDefaultOutputSetting(std::wstring_view id, std::wstring_view name)
    {
        if (id.size() > std::numeric_limits<uint32_t>::max())
        {
            throw std::length_error("The default output's id is too long.");
        }
        auto value = std::to_wstring(id.size());
        value.reserve(value.size() + 1 + id.size() + name.size());
        value += L':';
        value += id;
        value += name;
        return value;
    }

    _Use_decl_annotations_
    std::optional<DefaultOutputSettingParts> DecodeDefaultOutputSetting(std::wstring_view value) noexcept
    {
        auto const colon = value.find(L':');
        if (colon == std::wstring_view::npos)
        {
            return std::nullopt;
        }
        auto const length = AppearanceSettingNumber(value.substr(0, colon));
        auto const rest = value.substr(colon + 1);
        if (!length || *length > rest.size())
        {
            return std::nullopt;
        }
        return DefaultOutputSettingParts{ rest.substr(0, *length), rest.substr(*length) };
    }

    namespace
    {
        // An extended-length path ("\\?\") is passed to the file system as it is, so only "\"
        // separates its folders. Anywhere else, Windows takes "/" as "\".
        bool IsFolderSeparator(_In_ wchar_t c, _In_ bool extended) noexcept
        {
            return c == L'\\' || (!extended && c == L'/');
        }

        bool StartsWithIgnoringCase(_In_ std::wstring_view value, _In_ std::wstring_view prefix) noexcept
        {
            if (value.size() < prefix.size())
            {
                return false;
            }
            for (size_t index = 0; index < prefix.size(); ++index)
            {
                auto const upper = [](wchar_t c) noexcept { return c >= L'a' && c <= L'z' ? static_cast<wchar_t>(c - L'a' + L'A') : c; };
                if (upper(value[index]) != upper(prefix[index]))
                {
                    return false;
                }
            }
            return true;
        }

        size_t NameEnd(_In_ std::wstring_view value, _In_ size_t start, _In_ bool extended) noexcept
        {
            while (start < value.size() && !IsFolderSeparator(value[start], extended))
            {
                ++start;
            }
            return start;
        }
    }

    _Use_decl_annotations_
    bool IsValidPerformanceFolder(std::wstring_view value) noexcept
    {
        // Windows' own longest path.
        constexpr size_t LongestPath{ 32767 };
        constexpr std::wstring_view ExtendedPrefix{ L"\\\\?\\" };
        constexpr std::wstring_view ExtendedSharePrefix{ L"UNC\\" };
        if (value.empty())
        {
            return true;
        }
        if (value.size() > LongestPath)
        {
            return false;
        }

        auto const extended = value.starts_with(ExtendedPrefix);
        auto const path = extended ? value.substr(ExtendedPrefix.size()) : value;
        auto const letter = !path.empty() && ((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z'));
        auto const drive = path.size() >= 3 && letter && path[1] == L':' && IsFolderSeparator(path[2], extended);
        if (!drive)
        {
            // A share needs both its server and its share name: "\\server" alone isn't a folder.
            size_t start{};
            if (extended)
            {
                if (!StartsWithIgnoringCase(path, ExtendedSharePrefix))
                {
                    return false;
                }
                start = ExtendedSharePrefix.size();
            }
            else
            {
                if (path.size() < 2 || !IsFolderSeparator(path[0], false) || !IsFolderSeparator(path[1], false))
                {
                    return false;
                }
                start = 2;
            }
            auto const serverEnd = NameEnd(path, start, extended);
            auto const server = path.substr(start, serverEnd - start);
            // "\\.\" and "\\?\" name devices, not servers.
            if (server.empty() || server == L"." || server == L"?" || serverEnd >= path.size())
            {
                return false;
            }
            if (NameEnd(path, serverEnd + 1, extended) == serverEnd + 1)
            {
                return false;
            }
        }

        for (size_t index = 0; index < path.size(); ++index)
        {
            auto const c = path[index];
            if (c < L' ' || c == L'<' || c == L'>' || c == L'"' || c == L'|' || c == L'?' || c == L'*' ||
                (c == L'/' && extended) || (c == L':' && !(drive && index == 1)))
            {
                return false;
            }
        }
        return true;
    }

    _Use_decl_annotations_
    bool IsValidAppearanceSettingValue(AppearanceSetting setting, std::wstring_view value) noexcept
    {
        switch (setting)
        {
        case AppearanceSetting::Style:
            return IsValidAppearanceStyleId(value);
        case AppearanceSetting::DefaultOutput:
            return DecodeDefaultOutputSetting(value).has_value();
        case AppearanceSetting::PerformanceFolder:
            return IsValidPerformanceFolder(value);
        case AppearanceSetting::MiddleCOverride:
        case AppearanceSetting::MiddleCDefault:
            if (value.empty())
            {
                return true;
            }
            break;
        default:
            break;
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
        case AppearanceSetting::TimelineScrollBar:
        case AppearanceSetting::TimelineScrollBarPlace:
        case AppearanceSetting::AutoSave:
        case AppearanceSetting::ShowRomanNumerals:
        case AppearanceSetting::ShowAssistant:
        case AppearanceSetting::AlwaysOnTop:
        case AppearanceSetting::PerformanceFormat:
        case AppearanceSetting::ChordTheoryTerms:
        case AppearanceSetting::PlayChordsOnHover:
        case AppearanceSetting::KeyAndChordsInNewSequences:
            return *number <= 1;
        case AppearanceSetting::NoteNames:
            return *number <= 3;
        case AppearanceSetting::NoteNamesCustomFlats:
            return (*number & ~CustomFlatsMask) == 0;
        case AppearanceSetting::MiddleCOverride:
        case AppearanceSetting::MiddleCDefault:
            return *number >= LowestMiddleCOctave && *number <= HighestMiddleCOctave;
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
        // The Middle C panel never removes the default every tool shares, so neither does Change.
        if (definition == nullptr || !IsValidAppearanceSettingValue(definition->Setting, value) ||
            (definition->Setting == AppearanceSetting::MiddleCDefault && value.empty()))
        {
            return CommandFailed(UnexpectedFailureMessageKey, L"Unknown setting or invalid value.");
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
        if (!definition->Journaled)
        {
            auto done = CommandDone();
            switch (Apply(*definition, before, after, nullptr))
            {
            case SettingApplyResult::Done: return done;
            case SettingApplyResult::Changed: return CommandStale(StaleReason::SettingChanged);
            default: return CommandFailed(UnexpectedFailureMessageKey, L"The setting could not be applied.");
            }
        }
        auto const name = m_access.Localize(definition->NameResourceKey);
        if (name.empty())
        {
            return CommandFailed(UnexpectedFailureMessageKey, L"The appearance setting's name resource is missing.");
        }
        SettingsEdit edit{ std::wstring{ key }, name, before, after };
        auto done = CommandDone(name);

        switch (Apply(*definition, before, after, &edit))
        {
        case SettingApplyResult::Done: return done;
        case SettingApplyResult::Changed: return CommandStale(StaleReason::SettingChanged);
        default: return CommandFailed(UnexpectedFailureMessageKey, L"The appearance setting could not be applied.");
        }
    }

    _Use_decl_annotations_
    std::wstring AppearanceSettingsAdapter::Current(AppearanceSetting setting) const
    {
        return m_access.Read(setting);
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
        // The journal never holds an entry for a setting that isn't journaled.
        if (definition == nullptr || !definition->Journaled)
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
            m_access.Refresh(definition.Setting);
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
                    m_access.Refresh(definition.Setting);
                }
            }
            catch (...)
            {
                std::throw_with_nested(std::runtime_error("Unable to restore the setting after a failed change."));
            }
            throw;
        }
    }
}
