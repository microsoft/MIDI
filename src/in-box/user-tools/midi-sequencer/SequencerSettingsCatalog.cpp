// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencerSettingsCatalog.h"

#include "AppCommandBindings.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace midisequencer
{
    namespace
    {
        using commandkit::Value;
        using settingskit::Kind;

        struct AreaText
        {
            wchar_t const* Id;
            wchar_t const* TitleKey;
            wchar_t const* Glyph;
        };

        struct TabText
        {
            wchar_t const* Id;
            wchar_t const* Area;
            wchar_t const* TitleKey;
            wchar_t const* Custom;
        };

        // One row for each setting with a place in the Settings window, in the order shown.
        // Defaults are journal values, matching AppSettings' and middle C's own defaults.
        struct RowText
        {
            AppearanceSetting Setting;
            wchar_t const* Tab;
            wchar_t const* DescriptionKey;
            wchar_t const* GroupKey;
            wchar_t const* Default;
        };

        // Contract order. Playback and performance goes between MIDI and studio and Assistance
        // when it has settings; an area with no tabs would be an empty page.
        constexpr AreaText Areas[]{
            { settingsids::AppearanceArea, L"AppearanceTitle", L"\uE790" },
            { settingsids::EditingArea, L"SettingsAreaEditing", L"\uE70F" },
            { settingsids::FilesArea, L"SettingsAreaFiles", L"\uE8B7" },
            { settingsids::MidiArea, L"SettingsAreaMidi", L"\uEC4F" },
            { settingsids::RemoteArea, L"SettingsAreaRemote", L"\uE8AF" },
            { settingsids::AssistanceArea, L"SettingsAreaAssistance", L"\uE897" },
        };

        constexpr TabText Tabs[]{
            { settingsids::StyleTab, settingsids::AppearanceArea, L"SettingsTabStyle", settingsids::StylePage },
            { settingsids::WindowTab, settingsids::AppearanceArea, L"SettingsTabWindow", L"" },
            { settingsids::TimelineTab, settingsids::EditingArea, L"TimelineBarName", L"" },
            { settingsids::NoteNamesTab, settingsids::EditingArea, L"NoteNamesHeader", settingsids::NoteNamesPage },
            { settingsids::KeyAndChordsTab, settingsids::EditingArea, L"KeyAndChordsRowName", L"" },
            { settingsids::SavingTab, settingsids::FilesArea, L"SettingsTabSaving", L"" },
            { settingsids::PerformanceTab, settingsids::FilesArea, L"PerformanceSettingsTitle", settingsids::PerformancePage },
            { settingsids::DefaultOutputTab, settingsids::MidiArea, L"DefaultOutputHeader", settingsids::DefaultOutputPage },
            { settingsids::StudioSetupTab, settingsids::MidiArea, L"StudioDialogTitle", settingsids::StudioSetupPage },
            { settingsids::ClockTab, settingsids::MidiArea, L"ClockDialogTitle", settingsids::ClockPage },
            { settingsids::RemoteControlTab, settingsids::RemoteArea, L"RemoteDialogTitle", settingsids::RemoteControlPage },
            { settingsids::AssistantTab, settingsids::AssistanceArea, L"AssistantSettingHeader", L"" },
            { settingsids::McpTab, settingsids::AssistanceArea, L"SettingsTabMcp", settingsids::McpPage },
        };

        constexpr RowText Rows[]{
            { AppearanceSetting::Style, settingsids::StyleTab, L"AppearanceStyleHelp", nullptr, L"night-drive" },
            { AppearanceSetting::Theme, settingsids::StyleTab, L"AppearanceThemeHelp", nullptr, L"0" },
            { AppearanceSetting::Backdrop, settingsids::StyleTab, L"AppearanceBackdropHelp", nullptr, L"0" },
            { AppearanceSetting::UseCustomBackgroundColor, settingsids::StyleTab, L"AppearanceCustomColorHelp", nullptr, L"0" },
            // 0xFF202020
            { AppearanceSetting::BackgroundColorArgb, settingsids::StyleTab, L"AppearanceColorPickerHelp", nullptr, L"4280295456" },
            { AppearanceSetting::AlwaysOnTop, settingsids::WindowTab, L"AlwaysOnTopHelp", nullptr, L"0" },
            { AppearanceSetting::TimelineScrollBar, settingsids::TimelineTab, L"TimelineBarHelp", nullptr, L"0" },
            { AppearanceSetting::TimelineScrollBarPlace, settingsids::TimelineTab, L"TimelineBarPlaceHelp", nullptr, L"0" },
            { AppearanceSetting::NoteNames, settingsids::NoteNamesTab, L"NoteNamesHelp", nullptr, L"0" },
            // CommonBlackKeys: E flat, A flat and B flat.
            { AppearanceSetting::NoteNamesCustomFlats, settingsids::NoteNamesTab, L"NoteNamesCustomFlatsHelp", nullptr, L"26" },
            { AppearanceSetting::MiddleCOverride, settingsids::NoteNamesTab, L"MiddleCIntro", L"MiddleCHeader", L"" },
            // No stored default reads as Nothing, so this row is at its default until one is chosen.
            { AppearanceSetting::MiddleCDefault, settingsids::NoteNamesTab, L"MiddleCDefaultHelp", L"MiddleCHeader", L"" },
            { AppearanceSetting::ShowRomanNumerals, settingsids::KeyAndChordsTab, L"RomanNumeralsHelp", nullptr, L"1" },
            { AppearanceSetting::ChordTheoryTerms, settingsids::KeyAndChordsTab, L"ChordTheoryTermsHelp", nullptr, L"1" },
            { AppearanceSetting::PlayChordsOnHover, settingsids::KeyAndChordsTab, L"PlayChordsOnHoverHelp", nullptr, L"1" },
            { AppearanceSetting::KeyAndChordsInNewSequences, settingsids::KeyAndChordsTab, L"KeyAndChordsInNewSequencesHelp", nullptr, L"1" },
            { AppearanceSetting::AutoSave, settingsids::SavingTab, L"AutoSaveHelp", nullptr, L"1" },
            // An empty folder is the usual one, in Documents.
            { AppearanceSetting::PerformanceFolder, settingsids::PerformanceTab, L"PerformanceFolderHelp", nullptr, L"" },
            { AppearanceSetting::PerformanceFormat, settingsids::PerformanceTab, L"PerformanceFormatHelp", nullptr, L"0" },
            { AppearanceSetting::DefaultOutput, settingsids::DefaultOutputTab, L"DefaultOutputHelp", nullptr, L"0:" },
            { AppearanceSetting::ShowAssistant, settingsids::AssistantTab, L"AssistantSettingHelp", nullptr, L"1" },
        };

        // Other words people search with for a row, when its name and description don't use them.
        // Each resource holds a list separated by semicolons; a missing one adds no keywords.
        struct KeywordText
        {
            AppearanceSetting Setting;
            wchar_t const* KeywordsKey;
        };

        constexpr KeywordText Keywords[]{
            { AppearanceSetting::Backdrop, L"AppearanceBackdropKeywords" },
        };

        std::vector<std::wstring> SplitKeywords(_In_ std::wstring_view text)
        {
            constexpr std::wstring_view Space{ L" \t\r\n" };
            std::vector<std::wstring> words{};
            while (!text.empty())
            {
                auto const end = text.find(L';');
                auto word = text.substr(0, end);
                if (auto const first = word.find_first_not_of(Space); first != std::wstring_view::npos)
                {
                    word = word.substr(first, word.find_last_not_of(Space) - first + 1);
                    words.emplace_back(word);
                }
                text = end == std::wstring_view::npos ? std::wstring_view{} : text.substr(end + 1);
            }
            return words;
        }

        AppearanceSettingDefinition const* DefinitionFor(_In_ AppearanceSetting setting) noexcept
        {
            for (auto const& definition : AppearanceSettingsCatalog())
            {
                if (definition.Setting == setting)
                {
                    return &definition;
                }
            }
            return nullptr;
        }

        std::wstring ColorText(_In_ uint32_t argb)
        {
            constexpr wchar_t Digits[]{ L"0123456789ABCDEF" };
            std::wstring text(9, L'#');
            for (size_t i = 8; i >= 1; --i)
            {
                text[i] = Digits[argb & 0xF];
                argb >>= 4;
            }
            return text;
        }

        std::optional<uint32_t> ColorNumber(_In_ std::wstring_view text) noexcept
        {
            if (text.size() != 9 || text.front() != L'#')
            {
                return std::nullopt;
            }
            uint32_t argb{ 0 };
            for (auto const c : text.substr(1))
            {
                uint32_t digit{ 0 };
                if (c >= L'0' && c <= L'9')
                {
                    digit = static_cast<uint32_t>(c - L'0');
                }
                else if (c >= L'A' && c <= L'F')
                {
                    digit = static_cast<uint32_t>(c - L'A') + 10u;
                }
                else if (c >= L'a' && c <= L'f')
                {
                    digit = static_cast<uint32_t>(c - L'a') + 10u;
                }
                else
                {
                    return std::nullopt;
                }
                argb = (argb << 4) | digit;
            }
            return argb;
        }

        std::optional<uint32_t> WholeNumber(_In_ Value const& value)
        {
            constexpr auto Highest = std::numeric_limits<uint32_t>::max();
            if (value.GetKind() == Value::Kind::Int)
            {
                auto const number = value.AsInt();
                if (number < 0 || number > static_cast<int64_t>(Highest))
                {
                    return std::nullopt;
                }
                return static_cast<uint32_t>(number);
            }
            if (value.GetKind() == Value::Kind::Number)
            {
                auto const number = value.AsNumber();
                if (!(number >= 0.0 && number <= static_cast<double>(Highest)) || number != std::floor(number))
                {
                    return std::nullopt;
                }
                return static_cast<uint32_t>(number);
            }
            return std::nullopt;
        }

        // The caller holds the result until it's done with the adapter.
        std::shared_ptr<AppearanceSettingsAdapter> LiveAdapter(
            _In_ std::function<std::shared_ptr<AppearanceSettingsAdapter>()> const& adapter)
        {
            auto target = adapter();
            if (!target)
            {
                throw std::logic_error("The Sequencer settings were used after their adapter closed.");
            }
            return target;
        }
    }

    _Use_decl_annotations_
    wchar_t const* SettingsTabForCommand(ApplicationCommand operation) noexcept
    {
        switch (operation)
        {
        case ApplicationCommand::ShowStudioSetup:
            return settingsids::StudioSetupTab;
        case ApplicationCommand::ShowClock:
            return settingsids::ClockTab;
        case ApplicationCommand::ShowPerformanceSettings:
            return settingsids::PerformanceTab;
        case ApplicationCommand::ShowRemoteControl:
            return settingsids::RemoteControlTab;
        default:
            return nullptr;
        }
    }

    _Use_decl_annotations_
    bool HasSequencerSettingRow(AppearanceSetting setting) noexcept
    {
        return std::any_of(std::begin(Rows), std::end(Rows),
            [setting](RowText const& row) { return row.Setting == setting; });
    }

    _Use_decl_annotations_
    Kind SequencerSettingKind(AppearanceSetting setting) noexcept
    {
        switch (setting)
        {
        case AppearanceSetting::Style:
        case AppearanceSetting::Theme:
        case AppearanceSetting::Backdrop:
        case AppearanceSetting::TimelineScrollBar:
        case AppearanceSetting::TimelineScrollBarPlace:
        case AppearanceSetting::NoteNames:
        case AppearanceSetting::MiddleCOverride:
        case AppearanceSetting::MiddleCDefault:
        case AppearanceSetting::PerformanceFormat:
            return Kind::Choice;
        case AppearanceSetting::BackgroundColorArgb:
            return Kind::Color;
        case AppearanceSetting::NoteNamesCustomFlats:
            return Kind::Number;
        case AppearanceSetting::DefaultOutput:
        case AppearanceSetting::PerformanceFolder:
            return Kind::Text;
        default:
            return Kind::Switch;
        }
    }

    _Use_decl_annotations_
    std::optional<Value> ToSequencerModelValue(AppearanceSettingDefinition const& definition, std::wstring_view value)
    {
        if (!IsValidAppearanceSettingValue(definition.Setting, value))
        {
            return std::nullopt;
        }

        switch (SequencerSettingKind(definition.Setting))
        {
        case Kind::Choice:
            if (definition.Setting == AppearanceSetting::MiddleCDefault && value.empty())
            {
                return Value{};
            }
            for (auto const& choice : definition.Choices)
            {
                if (choice.Value == value)
                {
                    return Value(choice.ModelValue);
                }
            }
            if (definition.Setting == AppearanceSetting::Style)
            {
                return Value(value);
            }
            return std::nullopt;
        case Kind::Switch:
            return Value(value == L"1");
        case Kind::Color:
            return Value(ColorText(*AppearanceSettingNumber(value)));
        case Kind::Number:
            return Value(static_cast<int64_t>(*AppearanceSettingNumber(value)));
        default:
            return Value(value);
        }
    }

    _Use_decl_annotations_
    std::optional<std::wstring> FromSequencerModelValue(AppearanceSettingDefinition const& definition, Value const& value)
    {
        std::optional<std::wstring> journal{};

        switch (SequencerSettingKind(definition.Setting))
        {
        case Kind::Choice:
            if (value.GetKind() == Value::Kind::Text)
            {
                auto const& text = value.AsText();
                for (auto const& choice : definition.Choices)
                {
                    if (choice.ModelValue == text)
                    {
                        journal = std::wstring{ choice.Value };
                        break;
                    }
                }
                if (!journal && definition.Setting == AppearanceSetting::Style)
                {
                    journal = text;
                }
            }
            break;
        case Kind::Switch:
            if (value.GetKind() == Value::Kind::Bool)
            {
                journal = value.AsBool() ? L"1" : L"0";
            }
            break;
        case Kind::Color:
            if (value.GetKind() == Value::Kind::Text)
            {
                if (auto const argb = ColorNumber(value.AsText()))
                {
                    journal = std::to_wstring(*argb);
                }
            }
            break;
        case Kind::Number:
            if (auto const number = WholeNumber(value))
            {
                journal = std::to_wstring(*number);
            }
            break;
        default:
            if (value.GetKind() == Value::Kind::Text)
            {
                journal = value.AsText();
            }
            break;
        }

        if (!journal || !IsValidAppearanceSettingValue(definition.Setting, *journal))
        {
            return std::nullopt;
        }
        return journal;
    }

    _Use_decl_annotations_
    bool AddSequencerSettings(settingskit::Catalog& catalog, std::function<std::wstring(std::wstring_view)> const& localize)
    {
        if (!localize)
        {
            return false;
        }

        std::vector<settingskit::Area> areas{};
        for (auto const& area : Areas)
        {
            if (catalog.FindArea(area.Id))
            {
                continue;
            }
            auto title = localize(area.TitleKey);
            if (title.empty())
            {
                return false;
            }
            areas.push_back({ area.Id, std::move(title), L"", area.Glyph });
        }

        std::vector<settingskit::Tab> tabs{};
        for (auto const& tab : Tabs)
        {
            auto title = localize(tab.TitleKey);
            if (title.empty() || catalog.FindTab(tab.Id))
            {
                return false;
            }
            settingskit::Tab added{};
            added.id = tab.Id;
            added.area = tab.Area;
            added.title = std::move(title);
            added.custom = tab.Custom;
            tabs.push_back(std::move(added));
        }

        std::vector<settingskit::Setting> settings{};
        for (auto const& row : Rows)
        {
            auto const definition = DefinitionFor(row.Setting);
            if (!definition || !HasSequencerSettingRow(row.Setting) || catalog.Find(std::wstring{ definition->Key }))
            {
                return false;
            }

            settingskit::Setting setting{};
            setting.id = definition->Key;
            setting.tab = row.Tab;
            setting.label = localize(definition->NameResourceKey);
            setting.description = localize(row.DescriptionKey);
            setting.kind = SequencerSettingKind(row.Setting);
            for (auto const& keywords : Keywords)
            {
                if (keywords.Setting == row.Setting)
                {
                    setting.keywords = SplitKeywords(localize(keywords.KeywordsKey));
                }
            }
            if (setting.label.empty())
            {
                return false;
            }
            if (row.GroupKey)
            {
                setting.group = localize(row.GroupKey);
                if (setting.group.empty())
                {
                    return false;
                }
            }

            for (auto const& choice : definition->Choices)
            {
                auto label = localize(choice.NameResourceKey);
                if (label.empty())
                {
                    return false;
                }
                setting.choices.push_back({ Value(choice.ModelValue), std::move(label) });
            }

            if (row.Setting == AppearanceSetting::NoteNamesCustomFlats)
            {
                setting.min = 0;
                setting.max = CustomFlatsMask;
                setting.step = 1;
            }

            auto defaultValue = ToSequencerModelValue(*definition, row.Default);
            if (!defaultValue)
            {
                return false;
            }
            setting.defaultValue = std::move(*defaultValue);
            settings.push_back(std::move(setting));
        }

        for (auto& area : areas)
        {
            if (!catalog.AddArea(std::move(area)))
            {
                return false;
            }
        }
        for (auto& tab : tabs)
        {
            if (!catalog.AddTab(std::move(tab)))
            {
                return false;
            }
        }
        for (auto& setting : settings)
        {
            if (!catalog.AddSetting(std::move(setting)))
            {
                return false;
            }
        }
        return true;
    }

    _Use_decl_annotations_
    CommandResult ApplySequencerSetting(AppearanceSettingsAdapter& adapter, std::wstring_view id, Value const& value)
    {
        auto const definition = FindAppearanceSetting(id);
        if (!definition)
        {
            return CommandFailed(CommandArgumentsMessageKey, L"This isn't one of the Sequencer's settings.");
        }
        auto const journal = FromSequencerModelValue(*definition, value);
        if (!journal)
        {
            return CommandFailed(CommandArgumentsMessageKey, L"The value doesn't fit this setting.");
        }
        return adapter.Change(definition->Key, *journal);
    }

    _Use_decl_annotations_
    void BindSequencerSettings(settingskit::Store& store, std::function<std::shared_ptr<AppearanceSettingsAdapter>()> adapter)
    {
        if (!adapter)
        {
            throw std::invalid_argument("Binding the Sequencer settings needs an adapter.");
        }

        for (auto const& definition : AppearanceSettingsCatalog())
        {
            if (!HasSequencerSettingRow(definition.Setting))
            {
                continue;
            }

            auto const found = &definition;
            store.Bind(std::wstring{ definition.Key }, settingskit::Binding{
                [adapter, found]() -> Value
                {
                    auto const live = LiveAdapter(adapter);
                    auto model = ToSequencerModelValue(*found, live->Current(found->Setting));
                    if (!model)
                    {
                        throw std::runtime_error("A stored Sequencer setting doesn't fit its Settings row.");
                    }
                    return std::move(*model);
                },
                [adapter, found](Value const& value)
                {
                    // Held until Change returns: its refresh can drop the window's reference.
                    auto const live = LiveAdapter(adapter);
                    if (!ApplySequencerSetting(*live, found->Key, value).IsDone())
                    {
                        throw std::runtime_error("A Sequencer setting couldn't be changed.");
                    }
                } });
        }
    }
}
