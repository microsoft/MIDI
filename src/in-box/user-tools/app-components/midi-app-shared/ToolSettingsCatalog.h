// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What every tool's Settings window has in common: its areas and tabs, the appearance rows, and
// the two commands that change a setting from the window, the command palette or a script. Each
// tool adds its own rows through ToolCatalog.
//
// Pure: no WinUI and no precompiled header, so the unit tests check the catalog exactly as it
// ships.
//
// The ids are English and permanent. Scripts and saved commands name settings by them, so don't
// rename one. Add a new setting instead.

#pragma once

#include <sal.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "CommandRegistry.h"
#include "SettingsCatalog.h"
#include "SettingsStore.h"

namespace midiapp::settingsids
{
    inline constexpr wchar_t GeneralArea[] = L"general";
    inline constexpr wchar_t AppearanceArea[] = L"appearance";
    inline constexpr wchar_t KeyboardArea[] = L"keyboard";

    // What a script or an AI assistant (an MCP client) may do.
    inline constexpr wchar_t AssistanceArea[] = L"assistance";

    inline constexpr wchar_t EditingTab[] = L"general.editing";
    inline constexpr wchar_t WindowTab[] = L"appearance.window";
    inline constexpr wchar_t ValuesTab[] = L"appearance.values";
    inline constexpr wchar_t MiddleCTab[] = L"appearance.middleC";
    inline constexpr wchar_t ShortcutsTab[] = L"keyboard.shortcuts";
    inline constexpr wchar_t ScriptCommandsTab[] = L"assistance.scriptCommands";
    inline constexpr wchar_t McpTab[] = L"assistance.mcp";
    inline constexpr wchar_t McpCommandsTab[] = L"assistance.mcpCommands";

    // What Tab::custom says for the tabs the tool draws itself.
    inline constexpr wchar_t ValuesPage[] = L"values";
    inline constexpr wchar_t MiddleCPage[] = L"middleC";
    inline constexpr wchar_t ShortcutsPage[] = L"shortcuts";
    inline constexpr wchar_t McpPage[] = L"app.mcpPermissions";

    inline constexpr wchar_t ShowAllFonts[] = L"general.showAllFonts";
    inline constexpr wchar_t ShowAssistant[] = L"general.showAssistant";

    inline constexpr wchar_t Theme[] = L"appearance.theme";
    inline constexpr wchar_t Backdrop[] = L"appearance.backdrop";
    inline constexpr wchar_t UseCustomColor[] = L"appearance.useCustomColor";
    inline constexpr wchar_t WindowColor[] = L"appearance.windowColor";
    inline constexpr wchar_t AlwaysOnTop[] = L"appearance.alwaysOnTop";

    // The commands the Settings window changes settings with.
    inline constexpr wchar_t SetCommand[] = L"settings.set";
    inline constexpr wchar_t ResetCommand[] = L"settings.reset";
}

namespace midiapp::toolsettings
{
    using TextFunction = std::function<std::wstring(std::wstring const&)>;

    // Theme and backdrop words, in the order of midiapp::AppTheme and midiapp::WindowBackdrop.
    std::wstring_view ThemeWord(_In_ int32_t theme) noexcept;
    std::optional<int32_t> ThemeFromWord(_In_ std::wstring_view word) noexcept;
    std::wstring_view BackdropWord(_In_ int32_t backdrop) noexcept;
    std::optional<int32_t> BackdropFromWord(_In_ std::wstring_view word) noexcept;

    // "#AARRGGBB", as a Color setting keeps it.
    std::wstring ColorText(_In_ uint32_t argb);
    std::optional<uint32_t> ColorFromText(_In_ std::wstring_view text) noexcept;

    struct SwitchRow
    {
        std::wstring Id;
        std::wstring Tab;
        std::wstring LabelKey;
        std::wstring DescriptionKey;
        bool Default{ false };
    };

    void AddSwitch(
        _Inout_ settingskit::Catalog& catalog,
        _In_ TextFunction const& text,
        _In_ SwitchRow const& row);

    // What a tool adds to the shared rows. The defaults match its AppSettings, so a reset puts
    // back what a new install has.
    struct ToolCatalog
    {
        // The first tab under General, before Editing, and its switches.
        std::wstring FirstTab;
        std::wstring FirstTabTitleKey;
        std::vector<SwitchRow> FirstTabSwitches;

        // Editing's switches, before Show all fonts and the assistant.
        std::vector<SwitchRow> EditingSwitches;

        // The icon or list choice for the tool's palette pane, last on the Window tab. Its
        // label is PaneViewKey, and its hint and choices add Hint, SmallIcons, LargeIcons and List.
        std::wstring PaneViewId;
        std::wstring PaneViewKey;

        // A switch for each command a script (mcp false) or an MCP client may be let run, last.
        std::function<std::vector<SwitchRow>(bool mcp)> PermissionSwitches;
    };

    // Adds every area, tab and setting, in the order the window shows them. text turns a resource
    // key into words; the tests pass the key back.
    void AddToolSettings(
        _Inout_ settingskit::Catalog& catalog,
        _In_ TextFunction const& text,
        _In_ ToolCatalog const& tool);

    // Registers settings.set (Path and Value) and settings.reset (Path, or Tab) against the store.
    // A value the setting can't take fails the run with the reason, and changes nothing. A value
    // the setting refused fails with notAppliedKey(id)'s words. Returns the ids that couldn't be
    // registered.
    std::vector<std::wstring> RegisterSettingsCommands(
        _Inout_ commandkit::CommandRegistry& registry,
        _In_ settingskit::Catalog const& catalog,
        _Inout_ settingskit::Store& store,
        _In_ TextFunction const& text,
        _In_ std::function<std::wstring(std::wstring const&)> const& notAppliedKey);
}
