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
#include "ToolSettingsCatalog.h"

namespace midiglass::settingsids
{
    // The areas, tabs and settings every tool has.
    using namespace ::midiapp::settingsids;

    inline constexpr wchar_t RunningTab[] = L"general.running";

    inline constexpr wchar_t KeepAwakeWhileRunning[] = L"general.keepAwakeWhileRunning";
    inline constexpr wchar_t AddPaneView[] = L"appearance.addPaneView";

    // One switch per command a script or MCP client may run is named by
    // assist::PermissionSettingId, like "scripts.allow.edit.undo" and "mcp.allow.layout.inspect".
}

namespace midiglass::settings
{
    using ::midiapp::toolsettings::ThemeWord;
    using ::midiapp::toolsettings::ThemeFromWord;
    using ::midiapp::toolsettings::BackdropWord;
    using ::midiapp::toolsettings::BackdropFromWord;
    using ::midiapp::toolsettings::ColorText;
    using ::midiapp::toolsettings::ColorFromText;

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
