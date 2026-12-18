// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What the Windows MIDI Glass Settings window shows: its areas, tabs and settings, in order, and
// the two commands that change a setting from the window or the command palette.
//
// Pure: no WinUI and no precompiled header, so the unit tests check the catalog exactly as it
// ships. SettingsWindowHost.cpp binds each setting to where the app already keeps it.
//
// The ids are English and permanent. Saved commands name settings by them, so don't rename one.
// Add a new setting instead.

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

namespace midiglass::settingsids
{
    inline constexpr wchar_t GeneralArea[] = L"general";
    inline constexpr wchar_t AppearanceArea[] = L"appearance";
    inline constexpr wchar_t KeyboardArea[] = L"keyboard";

    // What a script or an AI assistant (an MCP client) may do, as in Windows MIDI Patchbay.
    inline constexpr wchar_t AssistanceArea[] = L"assistance";

    inline constexpr wchar_t RunningTab[] = L"general.running";
    inline constexpr wchar_t EditingTab[] = L"general.editing";
    inline constexpr wchar_t WindowTab[] = L"appearance.window";
    inline constexpr wchar_t ValuesTab[] = L"appearance.values";
    inline constexpr wchar_t MiddleCTab[] = L"appearance.middleC";
    inline constexpr wchar_t ShortcutsTab[] = L"keyboard.shortcuts";
    inline constexpr wchar_t ScriptCommandsTab[] = L"assistance.scriptCommands";
    inline constexpr wchar_t McpTab[] = L"assistance.mcp";
    inline constexpr wchar_t McpCommandsTab[] = L"assistance.mcpCommands";

    // What Tab::custom says for the tabs the app draws itself.
    inline constexpr wchar_t ValuesPage[] = L"values";
    inline constexpr wchar_t MiddleCPage[] = L"middleC";
    inline constexpr wchar_t ShortcutsPage[] = L"shortcuts";
    inline constexpr wchar_t McpPage[] = L"app.mcpPermissions";

    inline constexpr wchar_t KeepAwakeWhileRunning[] = L"general.keepAwakeWhileRunning";
    inline constexpr wchar_t ShowAllFonts[] = L"general.showAllFonts";
    inline constexpr wchar_t ShowAssistant[] = L"general.showAssistant";

    inline constexpr wchar_t Theme[] = L"appearance.theme";
    inline constexpr wchar_t Backdrop[] = L"appearance.backdrop";
    inline constexpr wchar_t UseCustomColor[] = L"appearance.useCustomColor";
    inline constexpr wchar_t WindowColor[] = L"appearance.windowColor";
    inline constexpr wchar_t AlwaysOnTop[] = L"appearance.alwaysOnTop";
    inline constexpr wchar_t AddPaneView[] = L"appearance.addPaneView";

    // One switch per command a script or MCP client may run is named by
    // assist::PermissionSettingId, like "scripts.allow.edit.undo" and "mcp.allow.layout.inspect".

    // The commands the Settings window changes settings with.
    inline constexpr wchar_t SetCommand[] = L"settings.set";
    inline constexpr wchar_t ResetCommand[] = L"settings.reset";
}

namespace midiglass::settings
{
    // Theme and backdrop words, in the order of midiapp::AppTheme and midiapp::WindowBackdrop.
    std::wstring_view ThemeWord(_In_ int32_t theme) noexcept;
    std::optional<int32_t> ThemeFromWord(_In_ std::wstring_view word) noexcept;
    std::wstring_view BackdropWord(_In_ int32_t backdrop) noexcept;
    std::optional<int32_t> BackdropFromWord(_In_ std::wstring_view word) noexcept;

    // "#AARRGGBB", as a Color setting keeps it.
    std::wstring ColorText(_In_ uint32_t argb);
    std::optional<uint32_t> ColorFromText(_In_ std::wstring_view text) noexcept;

    // Adds every area, tab and setting, in the order the window shows them. text turns a resource
    // key into words; the tests pass the key back.
    void AddGlassSettings(
        _Inout_ settingskit::Catalog& catalog,
        _In_ std::function<std::wstring(std::wstring const&)> const& text);

    // Registers settings.set (Path and Value) and settings.reset (Path, or Tab) against the store.
    // A value the setting can't take fails the run with the reason, and changes nothing. Returns
    // the ids that couldn't be registered.
    std::vector<std::wstring> RegisterSettingsCommands(
        _Inout_ commandkit::CommandRegistry& registry,
        _In_ settingskit::Catalog const& catalog,
        _Inout_ settingskit::Store& store,
        _In_ std::function<std::wstring(std::wstring const&)> const& text);
}
