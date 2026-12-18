// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "GlassSettingsTests.h"

#include "GlassCommands.h"
#include "GlassSettingsCatalog.h"
#include "ControlFactory.h"
#include <fstream>
#include <sstream>

#include <Windows.h>

#include <filesystem>
#include <map>
#include <string>
#include <vector>

using commandkit::Value;
using namespace midiglass;

namespace
{
    std::wstring EchoKey(std::wstring const& key)
    {
        return key;
    }

    // Every setting kept in a map, the way the app keeps them in the registry.
    struct Settings
    {
        settingskit::Catalog Catalog{};
        settingskit::Store Store{ Catalog };
        std::map<std::wstring, Value> Kept{};
        commandkit::CommandRegistry Registry{};

        Settings()
        {
            settings::AddGlassSettings(Catalog, EchoKey);

            for (auto const* setting : Catalog.All())
            {
                Kept[setting->id] = setting->defaultValue;
                Store.Bind(setting->id, settingskit::Binding{
                    [this, id = setting->id]() { return Kept[id]; },
                    [this, id = setting->id](Value const& value) { Kept[id] = value; } });
            }

            VERIFY_IS_TRUE(settings::RegisterSettingsCommands(Registry, Catalog, Store, EchoKey).empty());
        }

        commandkit::RunState Run(_In_ std::wstring const& id, _In_ commandkit::Record args)
        {
            commandkit::RunOptions options{};
            options.args = std::move(args);
            return Registry.Start(id, std::move(options))->State();
        }
    };

    commandkit::Shortcut Keys(_In_ wchar_t const* text)
    {
        auto const shortcut = commandkit::ParseShortcut(text);
        VERIFY_IS_TRUE(shortcut.has_value());
        return *shortcut;
    }

    void RegisterEditorCommands(_Inout_ commandkit::CommandRegistry& registry)
    {
        VERIFY_IS_TRUE(commands::RegisterCommands(
            registry,
            EchoKey,
            [](commands::CommandSpec const&)
            {
                commands::CommandAction action{};
                action.Run = []() {};
                return action;
            }).empty());
    }
}

void GlassSettingsTests::EveryAreaTabAndSettingIsThereInOrder()
{
    settingskit::Catalog catalog{};
    settings::AddGlassSettings(catalog, EchoKey);

    std::vector<std::wstring> areas{};
    for (auto const& area : catalog.Areas())
    {
        VERIFY_IS_FALSE(area.title.empty());
        VERIFY_IS_FALSE(area.glyph.empty());
        areas.push_back(area.id);
    }
    VERIFY_IS_TRUE(areas == (std::vector<std::wstring>{ settingsids::GeneralArea, settingsids::AppearanceArea, settingsids::KeyboardArea, settingsids::AssistanceArea }));

    struct TabRow
    {
        wchar_t const* Id;
        wchar_t const* Area;
        wchar_t const* Custom;
    };

    for (auto const& row : {
        TabRow{ settingsids::RunningTab, settingsids::GeneralArea, L"" },
        TabRow{ settingsids::EditingTab, settingsids::GeneralArea, L"" },
        TabRow{ settingsids::WindowTab, settingsids::AppearanceArea, L"" },
        TabRow{ settingsids::ValuesTab, settingsids::AppearanceArea, settingsids::ValuesPage },
        TabRow{ settingsids::MiddleCTab, settingsids::AppearanceArea, settingsids::MiddleCPage },
        TabRow{ settingsids::ShortcutsTab, settingsids::KeyboardArea, settingsids::ShortcutsPage },
        TabRow{ settingsids::ScriptCommandsTab, settingsids::AssistanceArea, L"" },
        TabRow{ settingsids::McpTab, settingsids::AssistanceArea, settingsids::McpPage },
        TabRow{ settingsids::McpCommandsTab, settingsids::AssistanceArea, L"" } })
    {
        auto const* tab = catalog.FindTab(row.Id);
        VERIFY_IS_NOT_NULL(tab);
        VERIFY_ARE_EQUAL(std::wstring{ row.Area }, tab->area);
        VERIFY_ARE_EQUAL(std::wstring{ row.Custom }, tab->custom);
        VERIFY_IS_FALSE(tab->title.empty());
    }

    // Every setting the customer chooses has a row, in the order the window shows them.
    std::vector<std::wstring> ids{};
    for (auto const* setting : catalog.All())
    {
        VERIFY_IS_FALSE(setting->label.empty());
        VERIFY_IS_FALSE(setting->description.empty());
        VERIFY_IS_NOT_NULL(catalog.FindTab(setting->tab));

        // GlassAutomationTests checks the per-command switches on the Assistance tabs.
        if (setting->tab == settingsids::ScriptCommandsTab || setting->tab == settingsids::McpCommandsTab)
        {
            continue;
        }
        ids.push_back(setting->id);
    }

    VERIFY_IS_TRUE(ids == (std::vector<std::wstring>{
        settingsids::KeepAwakeWhileRunning, settingsids::ShowAllFonts, settingsids::ShowAssistant,
        settingsids::Theme, settingsids::Backdrop, settingsids::UseCustomColor, settingsids::WindowColor, settingsids::AlwaysOnTop, settingsids::AddPaneView }));

    // The custom tabs draw their own controls, so they have no rows.
    VERIFY_ARE_EQUAL(size_t{ 0 }, catalog.SettingsOf(settingsids::ValuesTab).size());
    VERIFY_ARE_EQUAL(size_t{ 0 }, catalog.SettingsOf(settingsids::MiddleCTab).size());
    VERIFY_ARE_EQUAL(size_t{ 0 }, catalog.SettingsOf(settingsids::ShortcutsTab).size());
    VERIFY_ARE_EQUAL(size_t{ 0 }, catalog.SettingsOf(settingsids::McpTab).size());
}

void GlassSettingsTests::DefaultsMatchANewInstall()
{
    settingskit::Catalog catalog{};
    settings::AddGlassSettings(catalog, EchoKey);

    // AppSettings' own defaults.
    VERIFY_IS_TRUE(catalog.Find(settingsids::KeepAwakeWhileRunning)->defaultValue == Value(false));
    VERIFY_IS_TRUE(catalog.Find(settingsids::ShowAllFonts)->defaultValue == Value(false));
    VERIFY_IS_TRUE(catalog.Find(settingsids::ShowAssistant)->defaultValue == Value(true));

    // midiapp::MidiAppSettings' defaults.
    VERIFY_IS_TRUE(catalog.Find(settingsids::Theme)->defaultValue == Value(L"system"));
    VERIFY_IS_TRUE(catalog.Find(settingsids::Backdrop)->defaultValue == Value(L"solid"));
    VERIFY_IS_TRUE(catalog.Find(settingsids::UseCustomColor)->defaultValue == Value(false));
    VERIFY_IS_TRUE(catalog.Find(settingsids::WindowColor)->defaultValue == Value(L"#FF202020"));
    VERIFY_IS_TRUE(catalog.Find(settingsids::AlwaysOnTop)->defaultValue == Value(false));
    VERIFY_IS_TRUE(catalog.Find(settingsids::AddPaneView)->defaultValue == Value(L"largeIcons"));
    VERIFY_ARE_EQUAL(size_t{ 3 }, catalog.Find(settingsids::AddPaneView)->choices.size());

    VERIFY_ARE_EQUAL(size_t{ 3 }, catalog.Find(settingsids::Theme)->choices.size());
    VERIFY_ARE_EQUAL(size_t{ 3 }, catalog.Find(settingsids::Backdrop)->choices.size());
}

void GlassSettingsTests::ThemeBackdropAndColorWordsRoundTrip()
{
    for (int32_t i = 0; i < 3; i++)
    {
        VERIFY_ARE_EQUAL(i, settings::ThemeFromWord(settings::ThemeWord(i)).value_or(-1));
        VERIFY_ARE_EQUAL(i, settings::BackdropFromWord(settings::BackdropWord(i)).value_or(-1));
    }

    // A number out of range reads as the default, and an unknown word is refused.
    VERIFY_ARE_EQUAL(std::wstring{ L"system" }, std::wstring{ settings::ThemeWord(7) });
    VERIFY_ARE_EQUAL(std::wstring{ L"solid" }, std::wstring{ settings::BackdropWord(-1) });
    VERIFY_IS_FALSE(settings::ThemeFromWord(L"purple").has_value());
    VERIFY_IS_FALSE(settings::BackdropFromWord(L"").has_value());

    VERIFY_ARE_EQUAL(std::wstring{ L"#FF0A1B2C" }, settings::ColorText(0xFF0A1B2C));
    VERIFY_ARE_EQUAL(0x80ABCDEFu, settings::ColorFromText(L"#80abcdef").value_or(0));
    VERIFY_IS_FALSE(settings::ColorFromText(L"FF202020").has_value());
    VERIFY_IS_FALSE(settings::ColorFromText(L"#FF2020").has_value());
    VERIFY_IS_FALSE(settings::ColorFromText(L"#FF20202G").has_value());
}

void GlassSettingsTests::SetAndResetChangeTheStore()
{
    Settings settings{};

    VERIFY_IS_TRUE(settings.Run(settingsids::SetCommand, { { L"Path", Value(settingsids::Theme) }, { L"Value", Value(L"dark") } }) == commandkit::RunState::Done);
    VERIFY_IS_TRUE(settings.Kept[settingsids::Theme] == Value(L"dark"));

    VERIFY_IS_TRUE(settings.Run(settingsids::SetCommand, { { L"Path", Value(settingsids::ShowAllFonts) }, { L"Value", Value(true) } }) == commandkit::RunState::Done);
    VERIFY_IS_TRUE(settings.Kept[settingsids::ShowAllFonts] == Value(true));

    // A value the setting can't take, or a setting that isn't there, changes nothing.
    VERIFY_IS_TRUE(settings.Run(settingsids::SetCommand, { { L"Path", Value(settingsids::Theme) }, { L"Value", Value(L"purple") } }) == commandkit::RunState::Failed);
    VERIFY_IS_TRUE(settings.Kept[settingsids::Theme] == Value(L"dark"));
    VERIFY_IS_TRUE(settings.Run(settingsids::SetCommand, { { L"Path", Value(settingsids::WindowColor) }, { L"Value", Value(L"blue") } }) == commandkit::RunState::Failed);
    VERIFY_IS_TRUE(settings.Kept[settingsids::WindowColor] == Value(L"#FF202020"));
    VERIFY_IS_TRUE(settings.Run(settingsids::SetCommand, { { L"Path", Value(L"general.noSuchSetting") }, { L"Value", Value(true) } }) == commandkit::RunState::Failed);
    VERIFY_IS_TRUE(settings.Run(settingsids::SetCommand, { { L"Path", Value(settingsids::Theme) } }) == commandkit::RunState::Failed);

    // One setting, then a whole tab.
    VERIFY_IS_TRUE(settings.Run(settingsids::ResetCommand, { { L"Path", Value(settingsids::Theme) } }) == commandkit::RunState::Done);
    VERIFY_IS_TRUE(settings.Kept[settingsids::Theme] == Value(L"system"));
    VERIFY_IS_TRUE(settings.Kept[settingsids::ShowAllFonts] == Value(true));

    VERIFY_IS_TRUE(settings.Run(settingsids::ResetCommand, { { L"Tab", Value(settingsids::EditingTab) } }) == commandkit::RunState::Done);
    VERIFY_IS_TRUE(settings.Kept[settingsids::ShowAllFonts] == Value(false));

    // A path and a tab together, or neither, is refused.
    VERIFY_IS_TRUE(settings.Run(settingsids::ResetCommand, { { L"Path", Value(settingsids::Theme) }, { L"Tab", Value(settingsids::WindowTab) } }) == commandkit::RunState::Failed);
    VERIFY_IS_TRUE(settings.Run(settingsids::ResetCommand, {}) == commandkit::RunState::Failed);
    VERIFY_IS_TRUE(settings.Run(settingsids::ResetCommand, { { L"Tab", Value(L"general.noSuchTab") } }) == commandkit::RunState::Failed);
}

void GlassSettingsTests::ASettingThatRefusesTheChangeFails()
{
    Settings settings{};

    // A value that doesn't stick is a failure, not a quiet success.
    settings.Store.Bind(settingsids::KeepAwakeWhileRunning, settingskit::Binding{
        []() { return Value(false); },
        [](Value const&) {} });

    VERIFY_IS_TRUE(settings.Run(settingsids::SetCommand, { { L"Path", Value(settingsids::KeepAwakeWhileRunning) }, { L"Value", Value(true) } }) == commandkit::RunState::Failed);
}

void GlassSettingsTests::SettingsOpensWithCtrlComma()
{
    auto const* spec = commands::FindCommandSpec(L"settings.open");
    VERIFY_IS_NOT_NULL(spec);

    commandkit::CommandRegistry registry{};
    RegisterEditorCommands(registry);

    auto const keys = registry.Effective(L"settings.open");
    VERIFY_ARE_EQUAL(size_t{ 1 }, keys.size());
    VERIFY_IS_TRUE(keys[0] == Keys(L"Ctrl+Comma"));
}

void GlassSettingsTests::ShortcutOverridesRoundTripThroughTheFile()
{
    wchar_t temp[MAX_PATH + 1]{};
    VERIFY_ARE_NOT_EQUAL(DWORD{ 0 }, ::GetTempPathW(MAX_PATH + 1, temp));
    auto const folder = std::filesystem::path{ temp } / L"Midi2.MidiGlass.unittests.settings";
    std::error_code ignored{};
    std::filesystem::remove_all(folder, ignored);
    std::filesystem::create_directories(folder);
    auto const file = folder / L"Shortcuts.json";

    {
        commandkit::CommandRegistry registry{};
        RegisterEditorCommands(registry);
        registry.SetOverride(L"settings.open", { Keys(L"Ctrl+Shift+F12") });
        registry.SetOverride(L"edit.selectAll", {});
        VERIFY_IS_TRUE(registry.SaveOverridesFile(file));
    }

    // An editor that opens later reads the same keys.
    {
        commandkit::CommandRegistry registry{};
        RegisterEditorCommands(registry);
        VERIFY_IS_TRUE(registry.LoadOverridesFile(file));

        auto const keys = registry.Effective(L"settings.open");
        VERIFY_ARE_EQUAL(size_t{ 1 }, keys.size());
        VERIFY_IS_TRUE(keys[0] == Keys(L"Ctrl+Shift+F12"));
        VERIFY_ARE_EQUAL(size_t{ 0 }, registry.Effective(L"edit.selectAll").size());

        // The Settings window hands the open editors the file's text, and they load that.
        commandkit::CommandRegistry other{};
        RegisterEditorCommands(other);
        VERIFY_IS_TRUE(other.LoadOverrides(registry.OverridesToJson()));
        VERIFY_IS_TRUE(other.Effective(L"settings.open")[0] == Keys(L"Ctrl+Shift+F12"));
    }

    std::filesystem::remove_all(folder, ignored);
}

void GlassSettingsTests::EveryAddPaneControlHasANameAndADescription()
{
    // Found from this source file, so it is the copy in the same checkout.
    auto const path = std::filesystem::path{ __FILE__ }.parent_path() /
        L"../../../user-tools/midi-glass/Strings/en-US/Resources.resw";

    if (!std::filesystem::exists(path))
    {
        WEX::Logging::Log::Comment(L"The Glass source isn't next to this build, so its strings aren't checked here.");
        return;
    }

    std::ifstream file{ path, std::ios::binary };
    std::stringstream bytes{};
    bytes << file.rdbuf();
    auto const text = bytes.str();

    auto const has = [&text](std::wstring const& key)
    {
        return text.find("name=\"" + winrt::to_string(key) + "\"") != std::string::npos;
    };

    for (auto const& entry : glass::Palette())
    {
        VERIFY_IS_TRUE(has(entry.NameResourceKey), entry.NameResourceKey.c_str());
        VERIFY_IS_TRUE(has(glass::PaletteHintKey(entry)), glass::PaletteHintKey(entry).c_str());
    }
}

void GlassSettingsTests::AnOverrideThatClashesIsFound()
{
    commandkit::CommandRegistry registry{};
    RegisterEditorCommands(registry);

    auto const theirs = registry.Effective(L"edit.selectAll");
    VERIFY_IS_FALSE(theirs.empty());

    registry.SetOverride(L"settings.open", { theirs[0] });

    auto found = false;
    for (auto const& conflict : registry.FindConflicts())
    {
        if (conflict.kind == commandkit::Conflict::Kind::App &&
            ((conflict.commandId == L"settings.open" && conflict.otherCommandId == L"edit.selectAll") ||
                (conflict.commandId == L"edit.selectAll" && conflict.otherCommandId == L"settings.open")))
        {
            found = true;
        }
    }

    VERIFY_IS_TRUE(found);
}
