// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The commands an MCP client sees. They belong to the app, not to one patch window, so one
// client can work on several patches: patches.list says which patches there are, patches.open
// opens one, and every patch command takes a PatchId saying which patch it acts on. A patch
// command runs the same command in that patch's window, so it does exactly what the menu does.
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
#include "PatchbayAutomation.h"

namespace midipatchbay::automation
{
    inline constexpr wchar_t ListPatchesCommandId[]{ L"patches.list" };
    inline constexpr wchar_t OpenPatchCommandId[]{ L"patches.open" };
    inline constexpr wchar_t CreatePatchCommandId[]{ L"patches.create" };

    // patches.create's optional name. The longest one it takes.
    inline constexpr wchar_t PatchNameParam[]{ L"Name" };
    inline constexpr size_t MaximumMcpPatchName = 256;

    // The argument every patch command takes, and patches.open too.
    inline constexpr wchar_t PatchIdParam[]{ L"PatchId" };

    // What MCP requests name as their target. The app, since each command names its own patch.
    inline constexpr wchar_t McpAppTarget[]{ L"windows-midi-patchbay" };

    struct PatchListing
    {
        // The id the patch has while the app runs. It changes when the app starts again, so a
        // client lists the patches again rather than keeping one.
        std::wstring Id{};
        std::wstring Name{};

        // A window is open on it, so its commands can run.
        bool Open{};
        bool Routing{};
    };

    // An open patch window, as a patch command needs it.
    struct McpPatchWindow
    {
        // The window's own commands. Must stay valid while Keep is held.
        commandkit::CommandRegistry* Commands{};
        std::function<WindowActivity()> Activity{};

        // Holds the window until the command it runs has finished.
        std::shared_ptr<void> Keep{};
    };

    struct McpApp
    {
        // Every patch, in the order the Library shows them.
        std::function<std::vector<PatchListing>()> List{};

        // Opens the patch's window, or brings it forward. False when there's no such patch.
        std::function<bool(std::wstring const& id)> Open{};

        // Makes a new, empty patch that doesn't route, named as close to name as is free. Empty
        // name: the usual new patch name. Nothing when the Library can't take another patch.
        std::function<std::optional<PatchListing>(std::wstring const& name)> Create{};

        // The patch's window, when one is open and isn't closing.
        std::function<std::optional<McpPatchWindow>(std::wstring const& id)> Find{};

        Permission Permitted{};
        TextLookup Text{};
    };

    // Registers patches.list, patches.open, patches.create, and one patch command for each command
    // in PermissionCommands. Making a patch that doesn't route is harmless, so it comes with
    // letting the client in; it has no switch in Settings. Returns the ids that couldn't be registered.
    std::vector<std::wstring> RegisterMcpTools(
        _Inout_ commandkit::CommandRegistry& registry,
        _In_ McpApp app);

    // What an MCP request may run from the registry RegisterMcpTools filled. A patch command is
    // checked again when it runs, against what its window is doing.
    commandkit::RequestPolicy MakeMcpAppPolicy(
        _In_ Permission permitted,
        _In_ TextLookup text);
}
