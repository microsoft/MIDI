// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Every command in a patch editor window: its id, its words, where it goes in the menus, and its
// default keys. The keys, the menu bar, the toolbar, the patch header, the context menus and the
// command palette all start these commands, so each action has one way in.
//
// Pure: no WinUI and no precompiled header, so the unit tests check the table exactly as it ships.
// The window (MainWindowCommands.cpp) says what each command does and when it can run.
//
// The ids and line names are English and permanent. The keyboard shortcuts file and, later,
// scripts name commands by them, so don't rename one. Add a new command instead.

#pragma once

#include <sal.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "CommandRegistry.h"
#include "Shortcuts.h"

namespace midipatchbay::commands
{
    struct CommandSpec
    {
        wchar_t const* Id{};
        wchar_t const* LineName{};

        // Keys into Strings\en-US\Resources.resw.
        wchar_t const* NameKey{};
        wchar_t const* DescriptionKey{};
        wchar_t const* GroupKey{};

        std::vector<commandkit::Shortcut> Defaults{};

        // On or off, like Route this patch. Its menu item has a check mark.
        bool Toggle{ false };

        // The command is the usual job of a standard Windows key, like Ctrl+C for Copy.
        bool Standard{ false };

        // Where its keys work: null for anywhere in the window, or a pane's scope, like
        // PatchPaneScope. The menus, the palette, scripts and MCP run it from anywhere.
        wchar_t const* Scope{};
    };

    // The keys of the commands that act on the patch's selection work only while the patch pane
    // has focus, so Delete or Ctrl+A in another pane never changes the patch.
    inline constexpr wchar_t PatchPaneScope[] = L"pane:pane.patch";

    // In menu order.
    std::vector<CommandSpec> const& CommandTable();

    // Null for an id that isn't in the table.
    CommandSpec const* FindCommandSpec(_In_ std::wstring_view id) noexcept;

    struct CommandAction
    {
        std::function<void()> Run{};

        // Why the command can't run now, in plain words, or nothing when it can.
        std::function<std::wstring()> WhyNot{};
    };

    // Registers every command in the table. text turns a resource key into words. action gives
    // what a command does; a command it gives no Run is listed but never runs. Returns the ids
    // that couldn't be registered because their id or line name was taken.
    std::vector<std::wstring> RegisterCommands(
        _Inout_ commandkit::CommandRegistry& registry,
        _In_ std::function<std::wstring(std::wstring const&)> const& text,
        _In_ std::function<CommandAction(CommandSpec const&)> const& action);
}
