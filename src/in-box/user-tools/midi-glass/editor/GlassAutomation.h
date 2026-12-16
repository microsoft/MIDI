// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What another program may do in a layout editor: which commands a request may run, and the
// command that reads the open layout. Command scripts in the Script pane and MCP clients both
// use it.
//
// A layout sends MIDI, and some of what it sends (SysEx most of all) can change or harm a device.
// So nothing here runs a layout, tries it, sends MIDI, syncs to a device, tests a sequence, imports
// anything, deletes a layout, changes the app's settings, or reads or writes a file. Only commands
// that change what the editor shows, and edits Undo can take back, are ever allowed.
//
// Pure: no WinUI and no precompiled header, so the unit tests check the rules exactly as they ship.
// Every command id here is English and permanent, like the ones in GlassCommands.cpp.

#pragma once

#include <sal.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "CommandRegistry.h"
#include "CommandRequests.h"

namespace midiglass::assist
{
    inline constexpr wchar_t InspectCommandId[]{ L"layout.inspect" };

    // How much a request may do. List only reads the command list. View may change what the
    // editor shows, but not the layout. Edit may also make changes that Undo can take back.
    enum class RequestLevel
    {
        List,
        View,
        Edit,
    };

    // The least level that may run a command. Never is for everything a person has to be there
    // for: dialogs, the clipboard, files, devices, sending MIDI, and anything Undo can't take back.
    enum class CommandAccess
    {
        Never,
        View,
        Edit,
    };

    CommandAccess AccessOf(_In_ std::wstring_view id) noexcept;

    // Who asks to run a command. The customer chooses, in Settings, which commands each may run.
    enum class Requester
    {
        Script,
        Mcp,
    };

    // Every command the customer may let scripts or MCP clients run, in the order Settings lists
    // them: each one AccessOf allows.
    std::vector<std::wstring_view> PermissionCommands();

    // What a new install allows. Scripts: every command in PermissionCommands. MCP clients get
    // less than a script the customer runs: reading the layout, and the edits Undo can take back.
    // Nothing that only moves the view.
    bool AllowedByDefault(_In_ Requester who, _In_ std::wstring_view id) noexcept;

    // The Settings id of one permission, like "mcp.allow.edit.undo".
    std::wstring PermissionSettingId(_In_ Requester who, _In_ std::wstring_view id);

    // Whether the customer lets this requester run a command now. Asked each time a step is checked.
    using Permission = std::function<bool(std::wstring_view id)>;

    // What layout.inspect reports. Target is the layout's id while the app runs; it's empty when
    // the editor has no layout, or is closing. Never a file path.
    struct LayoutInspection
    {
        std::wstring Target{};
        std::wstring Name{};
        int64_t PageCount{};
        int64_t ControlCount{};
        int64_t SelectedCount{};

        // The names the layout gives its devices, as the customer typed them.
        std::vector<std::wstring> Devices{};

        // A window is running the layout, so it's sending MIDI.
        bool Running{};
        bool TryMode{};
        bool CanUndo{};
        bool CanRedo{};
    };

    // text turns a resource key into words.
    using TextLookup = std::function<std::wstring(std::wstring_view)>;

    // Adds layout.inspect. It reads, and never changes anything, opens a dialog, or reads a file.
    bool RegisterLayoutInspection(
        _Inout_ commandkit::CommandRegistry& registry,
        _In_ std::function<LayoutInspection()> snapshot,
        _In_ TextLookup text);

    // currentTarget is read again before each step of a request, because the editor may have
    // closed while an earlier step ran.
    commandkit::RequestPolicy MakeRequestPolicy(
        _In_ RequestLevel level,
        _In_ std::function<std::wstring()> currentTarget,
        _In_ Permission permitted,
        _In_ TextLookup text);

    // What the editor is doing that an MCP edit mustn't interrupt.
    struct WindowActivity
    {
        // A text box has focus: an edit now would land in the middle of what the customer types.
        bool Typing{};

        // A dialog is open over the editor, and may be changing the same layout.
        bool DialogOpen{};
    };

    commandkit::RequestPolicy MakeMcpRequestPolicy(
        _In_ std::function<std::wstring()> currentTarget,
        _In_ std::function<WindowActivity()> activity,
        _In_ Permission permitted,
        _In_ TextLookup text);
}
