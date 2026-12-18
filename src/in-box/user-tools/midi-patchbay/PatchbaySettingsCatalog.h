// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What the Windows MIDI Patchbay Settings window shows: its areas, tabs and settings, in order,
// and the two commands that change a setting from the window, the command palette or a script.
//
// Pure: no WinUI and no precompiled header, so the unit tests check the catalog exactly as it
// ships. SettingsWindowHost.cpp binds each setting to where the app already keeps it.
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
#include "ToolSettingsCatalog.h"

namespace midipatchbay::settingsids
{
    // The areas, tabs and settings every tool has.
    using namespace ::midiapp::settingsids;

    inline constexpr wchar_t StartupTab[] = L"general.startup";

    inline constexpr wchar_t StartWithWindows[] = L"general.startWithWindows";
    inline constexpr wchar_t StartMinimized[] = L"general.startMinimized";
    inline constexpr wchar_t ActivateSavedPatches[] = L"general.activateSavedPatches";
    inline constexpr wchar_t MinimizeToNotificationArea[] = L"general.minimizeToNotificationArea";
    inline constexpr wchar_t WarnAboutLoops[] = L"general.warnAboutLoops";
    inline constexpr wchar_t ConfirmCanvasRemove[] = L"general.confirmCanvasRemove";
    inline constexpr wchar_t StepsView[] = L"appearance.stepsView";

    // One switch per command a script or MCP client may run is named by
    // automation::PermissionSettingId, like "scripts.allow.edit.undo" and "mcp.allow.patch.inspect".
}

namespace midipatchbay::settings
{
    using ::midiapp::toolsettings::ThemeWord;
    using ::midiapp::toolsettings::ThemeFromWord;
    using ::midiapp::toolsettings::BackdropWord;
    using ::midiapp::toolsettings::BackdropFromWord;
    using ::midiapp::toolsettings::ColorText;
    using ::midiapp::toolsettings::ColorFromText;

    // Steps pane words, in the order of midipatchbay::StepsView.
    std::wstring_view StepsViewWord(_In_ int32_t view) noexcept;
    std::optional<int32_t> StepsViewFromWord(_In_ std::wstring_view word) noexcept;

    // Adds every area, tab and setting, in the order the window shows them. text turns a resource
    // key into words; the tests pass the key back.
    void AddPatchbaySettings(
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
