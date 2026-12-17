// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The commands an MCP client sees. They belong to the app, not to one editor, so one client can
// work on several layouts: layouts.list says which layouts there are, layouts.open opens one in an
// editor, and every layout command takes a LayoutId saying which layout it acts on. A layout
// command runs the same command in that layout's editor, so it does exactly what the menu does.
//
// There's no tool that runs a layout, tries it, sends MIDI or syncs to a device, and none can be
// added through Settings: GlassAutomation.cpp decides what's possible at all.
//
// Pure: no WinUI and no precompiled header, so the unit tests check the tools exactly as they ship.
// The ids are English and permanent: AI apps name the tools by them.

#pragma once

#include <sal.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "CommandRegistry.h"
#include "CommandRequests.h"
#include "GlassAutomation.h"

namespace midiglass::assist
{
    inline constexpr wchar_t ListLayoutsCommandId[]{ L"layouts.list" };
    inline constexpr wchar_t OpenLayoutCommandId[]{ L"layouts.open" };
    inline constexpr wchar_t CreateLayoutCommandId[]{ L"layouts.create" };

    // layouts.create's optional name. The longest one it takes.
    inline constexpr wchar_t LayoutNameParam[]{ L"Name" };
    inline constexpr size_t MaximumMcpLayoutName = 256;

    // The argument every layout command takes, and layouts.open too.
    inline constexpr wchar_t LayoutIdParam[]{ L"LayoutId" };

    // What MCP requests name as their target. The app, since each command names its own layout.
    inline constexpr wchar_t McpAppTarget[]{ L"windows-midi-glass" };

    struct LayoutListing
    {
        // The id the layout has while the app runs. It changes when the app starts again, so a
        // client lists the layouts again rather than keeping one. Never a file path.
        std::wstring Id{};
        std::wstring Name{};

        // An editor is open on it, so its commands can run. A minimized editor counts.
        bool Open{};

        // A window is running it, so it's sending MIDI.
        bool Running{};
    };

    // An open layout editor, as a layout command needs it.
    struct McpLayoutEditor
    {
        // The editor's own commands. Must stay valid while Keep is held.
        commandkit::CommandRegistry* Commands{};
        std::function<WindowActivity()> Activity{};

        // Holds the editor until the command it runs has finished.
        std::shared_ptr<void> Keep{};
    };

    struct McpApp
    {
        // Every layout, in the order the Library shows them.
        std::function<std::vector<LayoutListing>()> List{};

        // Opens the layout in an editor, or brings its editor forward. Never runs it. False when
        // there's no such layout.
        std::function<bool(std::wstring const& id)> Open{};

        // Makes a new, empty layout, with one page, no controls and no devices, named as close to
        // name as is free, and opens it in an editor. Empty name: the usual new layout name.
        // Nothing when the layout can't be made.
        std::function<std::optional<LayoutListing>(std::wstring const& name)> Create{};

        // The layout's editor, when one is open and isn't closing.
        std::function<std::optional<McpLayoutEditor>(std::wstring const& id)> Find{};

        Permission Permitted{};
        TextLookup Text{};
    };

    // Registers layouts.list, layouts.open, layouts.create, and one layout command for each
    // command in PermissionCommands. An empty layout sends nothing, so making one comes with
    // letting the client in; it has no switch in Settings. Returns the ids that couldn't be
    // registered.
    std::vector<std::wstring> RegisterMcpTools(
        _Inout_ commandkit::CommandRegistry& registry,
        _In_ McpApp app);

    // What an MCP request may run from the registry RegisterMcpTools filled. A layout command is
    // checked again when it runs, against what its editor is doing.
    commandkit::RequestPolicy MakeMcpAppPolicy(
        _In_ Permission permitted,
        _In_ TextLookup text);
}
