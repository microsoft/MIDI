// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Pure: no precompiled header, so the unit tests compile this file exactly as it ships.

#include "GlassCommands.h"

#include <utility>

// A command's words are named after its line name: CommandName<line>, CommandDescription<line>.
#define GLASS_COMMAND(id, line, group) \
    .Id = id, .LineName = line, .NameKey = L"CommandName" line, \
    .DescriptionKey = L"CommandDescription" line, .GroupKey = L"CommandGroup" group

namespace midiglass::commands
{
    namespace
    {
        // Virtual key codes, here so this file needs no Windows headers.
        constexpr uint16_t KeyEnter = 0x0D;
        constexpr uint16_t KeyDelete = 0x2E;
        constexpr uint16_t KeyF1 = 0x70;
        constexpr uint16_t KeyF2 = 0x71;
        constexpr uint16_t KeyF5 = 0x74;
        constexpr uint16_t KeyOemPlus = 0xBB;
        constexpr uint16_t KeyOemComma = 0xBC;
        constexpr uint16_t KeyOemMinus = 0xBD;
        constexpr uint16_t KeyOpenBracket = 0xDB;
        constexpr uint16_t KeyCloseBracket = 0xDD;

        commandkit::Shortcut Key(_In_ uint16_t key, _In_ int modifiers)
        {
            return commandkit::Shortcut{ { commandkit::KeyChord{ key, static_cast<uint8_t>(modifiers) } } };
        }

        std::vector<CommandSpec> BuildTable()
        {
            using commandkit::Ctrl;
            using commandkit::None;
            using commandkit::Shift;

            // The keys the editor had before it had commands are kept as they were. Zoom, Help and
            // the command palette take the keys the other Windows MIDI Services apps use.
            return {
                // File
                { GLASS_COMMAND(L"file.save", L"SaveLayout", L"File"), .Defaults = { Key('S', Ctrl) } },
                { GLASS_COMMAND(L"file.saveAndRun", L"SaveAndRun", L"File"), .Defaults = { Key(KeyF5, None) } },
                { GLASS_COMMAND(L"file.syncToDevice", L"SyncToDevice", L"File") },
                { GLASS_COMMAND(L"file.renameLayout", L"RenameLayout", L"File") },
                { GLASS_COMMAND(L"file.layoutDetails", L"LayoutDetails", L"File") },
                { GLASS_COMMAND(L"file.closeWindow", L"CloseWindow", L"File") },

                // Edit
                { GLASS_COMMAND(L"edit.undo", L"Undo", L"Edit"), .Defaults = { Key('Z', Ctrl) }, .Standard = true },
                { GLASS_COMMAND(L"edit.redo", L"Redo", L"Edit"),
                    .Defaults = { Key('Y', Ctrl), Key('Z', Ctrl | Shift) }, .Standard = true },
                { GLASS_COMMAND(L"edit.cut", L"Cut", L"Edit"), .Defaults = { Key('X', Ctrl) }, .Standard = true, .Scope = SurfaceScope },
                { GLASS_COMMAND(L"edit.copy", L"Copy", L"Edit"), .Defaults = { Key('C', Ctrl) }, .Standard = true, .Scope = SurfaceScope },
                { GLASS_COMMAND(L"edit.paste", L"Paste", L"Edit"), .Defaults = { Key('V', Ctrl) }, .Standard = true, .Scope = SurfaceScope },
                { GLASS_COMMAND(L"edit.duplicate", L"Duplicate", L"Edit"), .Defaults = { Key('D', Ctrl) }, .Scope = SurfaceScope },
                { GLASS_COMMAND(L"edit.delete", L"Delete", L"Edit"), .Defaults = { Key(KeyDelete, None) }, .Scope = SurfaceScope },
                { GLASS_COMMAND(L"edit.rename", L"Rename", L"Edit"), .Defaults = { Key(KeyF2, None) }, .Scope = SurfaceScope },
                { GLASS_COMMAND(L"edit.selectAll", L"SelectAll", L"Edit"), .Defaults = { Key('A', Ctrl) }, .Standard = true, .Scope = SurfaceScope },

                // The app's Settings window, with the key Windows MIDI Patchbay uses.
                { GLASS_COMMAND(L"settings.open", L"Settings", L"Edit"), .Defaults = { Key(KeyOemComma, Ctrl) } },

                // Arrange
                { GLASS_COMMAND(L"arrange.alignLeft", L"AlignLeft", L"Arrange") },
                { GLASS_COMMAND(L"arrange.alignCenter", L"AlignCenter", L"Arrange") },
                { GLASS_COMMAND(L"arrange.alignRight", L"AlignRight", L"Arrange") },
                { GLASS_COMMAND(L"arrange.alignTop", L"AlignTop", L"Arrange") },
                { GLASS_COMMAND(L"arrange.alignMiddle", L"AlignMiddle", L"Arrange") },
                { GLASS_COMMAND(L"arrange.alignBottom", L"AlignBottom", L"Arrange") },
                { GLASS_COMMAND(L"arrange.distributeHorizontally", L"DistributeHorizontally", L"Arrange") },
                { GLASS_COMMAND(L"arrange.distributeVertically", L"DistributeVertically", L"Arrange") },
                { GLASS_COMMAND(L"arrange.bringToFront", L"BringToFront", L"Arrange"),
                    .Defaults = { Key(KeyCloseBracket, Ctrl | Shift) }, .Scope = SurfaceScope },
                { GLASS_COMMAND(L"arrange.bringForward", L"BringForward", L"Arrange"),
                    .Defaults = { Key(KeyCloseBracket, Ctrl) }, .Scope = SurfaceScope },
                { GLASS_COMMAND(L"arrange.sendBackward", L"SendBackward", L"Arrange"),
                    .Defaults = { Key(KeyOpenBracket, Ctrl) }, .Scope = SurfaceScope },
                { GLASS_COMMAND(L"arrange.sendToBack", L"SendToBack", L"Arrange"),
                    .Defaults = { Key(KeyOpenBracket, Ctrl | Shift) }, .Scope = SurfaceScope },
                { GLASS_COMMAND(L"arrange.group", L"Group", L"Arrange"), .Defaults = { Key('G', Ctrl) }, .Scope = SurfaceScope },
                { GLASS_COMMAND(L"arrange.ungroup", L"Ungroup", L"Arrange"), .Defaults = { Key('G', Ctrl | Shift) }, .Scope = SurfaceScope },
                { GLASS_COMMAND(L"arrange.lock", L"Lock", L"Arrange"), .Toggle = true },
                { GLASS_COMMAND(L"arrange.repeat", L"Repeat", L"Arrange") },
                { GLASS_COMMAND(L"arrange.snap", L"SnapToGrid", L"Arrange"), .Toggle = true },

                // Layout
                { GLASS_COMMAND(L"layout.theme", L"Theme", L"Layout") },
                { GLASS_COMMAND(L"layout.pages", L"Pages", L"Layout") },
                { GLASS_COMMAND(L"layout.addPage", L"AddPage", L"Layout") },
                { GLASS_COMMAND(L"layout.pageSize", L"PageSize", L"Layout") },
                { GLASS_COMMAND(L"layout.background", L"Background", L"Layout") },
                { GLASS_COMMAND(L"layout.behavior", L"Behavior", L"Layout") },
                { GLASS_COMMAND(L"layout.tabOrder", L"TabOrder", L"Layout") },
                { GLASS_COMMAND(L"layout.accessibility", L"AccessibilityCheck", L"Layout") },
                { GLASS_COMMAND(L"view.zoomIn", L"ZoomIn", L"Layout"), .Defaults = { Key(KeyOemPlus, Ctrl) } },
                { GLASS_COMMAND(L"view.zoomOut", L"ZoomOut", L"Layout"), .Defaults = { Key(KeyOemMinus, Ctrl) } },
                { GLASS_COMMAND(L"view.zoomToFit", L"ZoomToFit", L"Layout"), .Defaults = { Key('0', Ctrl) } },

                // Devices
                { GLASS_COMMAND(L"devices.outputs", L"Devices", L"Devices") },
                { GLASS_COMMAND(L"devices.remote", L"RemoteControl", L"Devices") },

                // Tools
                { GLASS_COMMAND(L"tools.try", L"Try", L"Tools"), .Defaults = { Key(KeyEnter, Ctrl) }, .Toggle = true },
                { GLASS_COMMAND(L"script.run", L"RunScript", L"Tools") },
                { GLASS_COMMAND(L"script.stop", L"StopScript", L"Tools") },

                // Window
                { GLASS_COMMAND(L"app.commandPalette", L"CommandPalette", L"Window"), .Defaults = { Key('P', Ctrl | Shift) } },
                { GLASS_COMMAND(L"window.library", L"Library", L"Window") },
                { GLASS_COMMAND(L"view.add", L"ShowAdd", L"Window"), .Toggle = true },
                { GLASS_COMMAND(L"view.outline", L"ShowOutline", L"Window"), .Toggle = true },
                { GLASS_COMMAND(L"view.inspector", L"ShowInspector", L"Window"), .Toggle = true },
                { GLASS_COMMAND(L"view.monitor", L"ShowMonitor", L"Window"), .Toggle = true },
                { GLASS_COMMAND(L"window.resetPanes", L"ResetPanes", L"Window") },

                // Help
                { GLASS_COMMAND(L"app.onlineHelp", L"OnlineHelp", L"Help"), .Defaults = { Key(KeyF1, None) }, .Standard = true },
                { GLASS_COMMAND(L"app.about", L"About", L"Help") },
            };
        }
    }

    std::vector<CommandSpec> const& CommandTable()
    {
        static std::vector<CommandSpec> const table = BuildTable();
        return table;
    }

    _Use_decl_annotations_
    CommandSpec const* FindCommandSpec(std::wstring_view id) noexcept
    {
        for (auto const& spec : CommandTable())
        {
            if (id == spec.Id)
            {
                return &spec;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    std::vector<std::wstring> RegisterCommands(
        commandkit::CommandRegistry& registry,
        std::function<std::wstring(std::wstring const&)> const& text,
        std::function<CommandAction(CommandSpec const&)> const& action)
    {
        std::vector<std::wstring> failed{};

        for (auto const& spec : CommandTable())
        {
            commandkit::CommandInfo info{};
            info.id = spec.Id;
            info.lineName = spec.LineName;
            info.name = text(spec.NameKey);
            info.description = text(spec.DescriptionKey);
            info.group = text(spec.GroupKey);
            info.defaults = spec.Defaults;
            info.standard = spec.Standard;
            info.scope = spec.Scope != nullptr ? spec.Scope : L"";

            // Register refuses an id or a line name another command already has.
            auto command = action(spec);
            auto whyNot = std::move(command.WhyNot);
            std::function<bool()> canRun{};

            if (whyNot)
            {
                canRun = [whyNot]() { return whyNot().empty(); };
            }

            if (!registry.Register(std::move(info), std::move(command.Run), std::move(canRun)))
            {
                failed.emplace_back(spec.Id);
            }
        }

        return failed;
    }
}

#undef GLASS_COMMAND
