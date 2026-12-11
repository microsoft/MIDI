// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The command palette's list: the commands that match what was typed, best first, with what each
// one's keys are and why it can't run, if it can't. Plain C++ with no WinUI, like the rest of
// CommandKit. The ShortcutsView library's CommandPaletteView.h shows it.
//
// The app decides which commands are listed (include) and whether each can run (whyNot). Pass
// the app's own whyNot when the palette has focus: the registry's WhyNot reads where the focus is
// now, which is the palette's search box, not the place the palette was opened from.
//
// Matching ignores case. Every word typed must be found in the command's name, group, id, line
// name, keys or description. Then, best first:
//   1. the name starts with everything typed;
//   2. every word typed starts a word of the name;
//   3. every word typed is in the name;
//   4. the rest.
// Ties keep the order the commands were registered in. Nothing typed lists every command in that
// order. Use it on the UI thread only, like the registry.

#pragma once

#include <sal.h>

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace commandkit
{
    class CommandRegistry;
    struct CommandInfo;

    struct PaletteEntry
    {
        std::wstring id;
        std::wstring name;    // the full name
        std::wstring group;
        std::wstring keys;    // its keys, as the user set them: "Ctrl+S or F12"; empty for none
        std::wstring whyNot;  // empty when it can run now
    };

    struct PaletteQuery
    {
        // Which commands are listed. Empty lists every registered command.
        std::function<bool(CommandInfo const&)> include{};

        // Why a command can't run now. Empty asks the registry.
        std::function<std::wstring(CommandInfo const&)> whyNot{};

        // Leave out the commands that can't run now, instead of listing them with why.
        bool onlyAvailable{ false };

        size_t maximum{ 50 };
    };

    std::vector<PaletteEntry> FindCommands(
        _In_ CommandRegistry const& registry,
        _In_ std::wstring_view typed,
        _In_ PaletteQuery const& query = {});
}
