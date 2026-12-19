// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Pure: no precompiled header, so the unit tests compile this file exactly as it ships.

#include "PatchbayCommands.h"

#include <utility>

namespace midipatchbay::commands
{
    namespace
    {
        // Virtual key codes, here so this file needs no Windows headers.
        constexpr uint16_t KeyDelete = 0x2E;
        constexpr uint16_t KeyF1 = 0x70;
        constexpr uint16_t KeyOemPlus = 0xBB;
        constexpr uint16_t KeyOemMinus = 0xBD;
        constexpr uint16_t KeyOemComma = 0xBC;

        commandkit::Shortcut Key(_In_ uint16_t key, _In_ int modifiers)
        {
            return commandkit::Shortcut{ { commandkit::KeyChord{ key, static_cast<uint8_t>(modifiers) } } };
        }

        std::vector<CommandSpec> BuildTable()
        {
            using commandkit::Ctrl;
            using commandkit::None;
            using commandkit::Shift;

            // The keys before the menu bar came are kept as they were. Save, zoom and Help take the
            // keys the other Windows MIDI Services apps use.
            return {
                // File
                { .Id = L"file.save", .LineName = L"SavePatch", .NameKey = L"CommandNameSave",
                    .DescriptionKey = L"CommandDescriptionSave", .GroupKey = L"CommandGroupFile",
                    .Defaults = { Key('S', Ctrl) } },
                { .Id = L"file.deletePatch", .LineName = L"DeletePatch", .NameKey = L"CommandNameDeletePatch",
                    .DescriptionKey = L"CommandDescriptionDeletePatch", .GroupKey = L"CommandGroupFile" },
                { .Id = L"file.closeWindow", .LineName = L"CloseWindow", .NameKey = L"CommandNameCloseWindow",
                    .DescriptionKey = L"CommandDescriptionCloseWindow", .GroupKey = L"CommandGroupFile" },

                // Edit
                { .Id = L"edit.undo", .LineName = L"Undo", .NameKey = L"CommandNameUndo",
                    .DescriptionKey = L"CommandDescriptionUndo", .GroupKey = L"CommandGroupEdit",
                    .Defaults = { Key('Z', Ctrl) }, .Standard = true },
                { .Id = L"edit.redo", .LineName = L"Redo", .NameKey = L"CommandNameRedo",
                    .DescriptionKey = L"CommandDescriptionRedo", .GroupKey = L"CommandGroupEdit",
                    .Defaults = { Key('Y', Ctrl), Key('Z', Ctrl | Shift) }, .Standard = true },
                { .Id = L"edit.cut", .LineName = L"Cut", .NameKey = L"CommandNameCut",
                    .DescriptionKey = L"CommandDescriptionCut", .GroupKey = L"CommandGroupEdit",
                    .Defaults = { Key('X', Ctrl) }, .Standard = true, .Scope = PatchPaneScope },
                { .Id = L"edit.copy", .LineName = L"Copy", .NameKey = L"CommandNameCopy",
                    .DescriptionKey = L"CommandDescriptionCopy", .GroupKey = L"CommandGroupEdit",
                    .Defaults = { Key('C', Ctrl) }, .Standard = true, .Scope = PatchPaneScope },
                { .Id = L"edit.paste", .LineName = L"Paste", .NameKey = L"CommandNamePaste",
                    .DescriptionKey = L"CommandDescriptionPaste", .GroupKey = L"CommandGroupEdit",
                    .Defaults = { Key('V', Ctrl) }, .Standard = true, .Scope = PatchPaneScope },
                { .Id = L"edit.duplicate", .LineName = L"Duplicate", .NameKey = L"CommandNameDuplicate",
                    .DescriptionKey = L"CommandDescriptionDuplicate", .GroupKey = L"CommandGroupEdit",
                    .Defaults = { Key('D', Ctrl) }, .Scope = PatchPaneScope },
                { .Id = L"edit.delete", .LineName = L"Remove", .NameKey = L"CommandNameDelete",
                    .DescriptionKey = L"CommandDescriptionDelete", .GroupKey = L"CommandGroupEdit",
                    .Defaults = { Key(KeyDelete, None) }, .Scope = PatchPaneScope },
                { .Id = L"edit.stepSettings", .LineName = L"EditStep", .NameKey = L"CommandNameEditStep",
                    .DescriptionKey = L"CommandDescriptionEditStep", .GroupKey = L"CommandGroupEdit" },
                { .Id = L"edit.selectAll", .LineName = L"SelectAll", .NameKey = L"CommandNameSelectAll",
                    .DescriptionKey = L"CommandDescriptionSelectAll", .GroupKey = L"CommandGroupEdit",
                    .Defaults = { Key('A', Ctrl) }, .Standard = true, .Scope = PatchPaneScope },

                // View
                { .Id = L"app.commandPalette", .LineName = L"CommandPalette", .NameKey = L"CommandNameCommandPalette",
                    .DescriptionKey = L"CommandDescriptionCommandPalette", .GroupKey = L"CommandGroupWindow",
                    .Defaults = { Key('P', Ctrl | Shift) } },
                { .Id = L"view.zoomIn", .LineName = L"ZoomIn", .NameKey = L"CommandNameZoomIn",
                    .DescriptionKey = L"CommandDescriptionZoomIn", .GroupKey = L"CommandGroupPatch",
                    .Defaults = { Key(KeyOemPlus, Ctrl) } },
                { .Id = L"view.zoomOut", .LineName = L"ZoomOut", .NameKey = L"CommandNameZoomOut",
                    .DescriptionKey = L"CommandDescriptionZoomOut", .GroupKey = L"CommandGroupPatch",
                    .Defaults = { Key(KeyOemMinus, Ctrl) } },
                { .Id = L"view.zoomToFit", .LineName = L"ZoomToFit", .NameKey = L"CommandNameZoomToFit",
                    .DescriptionKey = L"CommandDescriptionZoomToFit", .GroupKey = L"CommandGroupPatch",
                    .Defaults = { Key('0', Ctrl) } },
                { .Id = L"view.steps", .LineName = L"ShowSteps", .NameKey = L"CommandNameShowSteps",
                    .DescriptionKey = L"CommandDescriptionShowSteps", .GroupKey = L"CommandGroupWindow",
                    .Toggle = true },
                { .Id = L"view.endpoints", .LineName = L"ShowEndpoints", .NameKey = L"CommandNameShowEndpoints",
                    .DescriptionKey = L"CommandDescriptionShowEndpoints", .GroupKey = L"CommandGroupWindow",
                    .Toggle = true },
                { .Id = L"view.inspector", .LineName = L"ShowDetails", .NameKey = L"CommandNameShowDetails",
                    .DescriptionKey = L"CommandDescriptionShowDetails", .GroupKey = L"CommandGroupWindow",
                    .Toggle = true },
                { .Id = L"view.memoriesAndTags", .LineName = L"MemoriesAndTags", .NameKey = L"CommandNameMemoriesAndTags",
                    .DescriptionKey = L"CommandDescriptionMemoriesAndTags", .GroupKey = L"CommandGroupWindow",
                    .Toggle = true },
                { .Id = L"view.liveRouting", .LineName = L"LiveRouting", .NameKey = L"CommandNameLiveRouting",
                    .DescriptionKey = L"CommandDescriptionLiveRouting", .GroupKey = L"CommandGroupTools",
                    .Toggle = true },
                { .Id = L"layout.reset", .LineName = L"ResetLayout", .NameKey = L"CommandNameResetLayout",
                    .DescriptionKey = L"CommandDescriptionResetLayout", .GroupKey = L"CommandGroupWindow" },

                // Patch
                { .Id = L"patch.routing", .LineName = L"RouteThisPatch", .NameKey = L"CommandNameRouting",
                    .DescriptionKey = L"CommandDescriptionRouting", .GroupKey = L"CommandGroupPatch",
                    .Toggle = true },
                { .Id = L"patch.startAutomatically", .LineName = L"StartAutomatically", .NameKey = L"CommandNameStartAutomatically",
                    .DescriptionKey = L"CommandDescriptionStartAutomatically", .GroupKey = L"CommandGroupPatch",
                    .Toggle = true },
                { .Id = L"patch.waitForSendComplete", .LineName = L"WaitForSendComplete", .NameKey = L"CommandNameWaitForSendComplete",
                    .DescriptionKey = L"CommandDescriptionWaitForSendComplete", .GroupKey = L"CommandGroupPatch",
                    .Toggle = true },
                { .Id = L"patch.autoArrange", .LineName = L"AutoArrange", .NameKey = L"CommandNameAutoArrange",
                    .DescriptionKey = L"CommandDescriptionAutoArrange", .GroupKey = L"CommandGroupPatch" },
                { .Id = L"patch.watch", .LineName = L"WatchMessages", .NameKey = L"CommandNameWatch",
                    .DescriptionKey = L"CommandDescriptionWatch", .GroupKey = L"CommandGroupPatch",
                    .Defaults = { Key('M', Ctrl) } },
                { .Id = L"patch.showLoop", .LineName = L"ShowLoop", .NameKey = L"CommandNameShowLoop",
                    .DescriptionKey = L"CommandDescriptionShowLoop", .GroupKey = L"CommandGroupPatch" },

                // Insert
                { .Id = L"insert.endpoint", .LineName = L"AddEndpoint", .NameKey = L"CommandNameAddEndpoint",
                    .DescriptionKey = L"CommandDescriptionAddEndpoint", .GroupKey = L"CommandGroupPatch" },
                { .Id = L"insert.loopback", .LineName = L"CreateLoopback", .NameKey = L"CommandNameCreateLoopback",
                    .DescriptionKey = L"CommandDescriptionCreateLoopback", .GroupKey = L"CommandGroupPatch" },

                // Tools
                { .Id = L"tools.test", .LineName = L"Test", .NameKey = L"CommandNameTest",
                    .DescriptionKey = L"CommandDescriptionTest", .GroupKey = L"CommandGroupTools" },
                { .Id = L"tools.traceMessages", .LineName = L"TraceMessages", .NameKey = L"CommandNameTraceMessages",
                    .DescriptionKey = L"CommandDescriptionTraceMessages", .GroupKey = L"CommandGroupTools" },
                { .Id = L"tools.profileBuilder", .LineName = L"ProfileBuilder", .NameKey = L"CommandNameProfileBuilder",
                    .DescriptionKey = L"CommandDescriptionProfileBuilder", .GroupKey = L"CommandGroupTools" },
                { .Id = L"script.run", .LineName = L"RunScript", .NameKey = L"CommandNameRunScript",
                    .DescriptionKey = L"CommandDescriptionRunScript", .GroupKey = L"CommandGroupTools" },
                { .Id = L"script.stop", .LineName = L"StopScript", .NameKey = L"CommandNameStopScript",
                    .DescriptionKey = L"CommandDescriptionStopScript", .GroupKey = L"CommandGroupTools" },
                { .Id = L"settings.open", .LineName = L"Settings", .NameKey = L"CommandNameSettings",
                    .DescriptionKey = L"CommandDescriptionSettings", .GroupKey = L"CommandGroupEdit",
                    .Defaults = { Key(KeyOemComma, Ctrl) } },

                // Window
                { .Id = L"window.library", .LineName = L"ShowAllPatches", .NameKey = L"CommandNameLibrary",
                    .DescriptionKey = L"CommandDescriptionLibrary", .GroupKey = L"CommandGroupWindow" },

                // Help
                { .Id = L"app.onlineHelp", .LineName = L"OnlineHelp", .NameKey = L"CommandNameOnlineHelp",
                    .DescriptionKey = L"CommandDescriptionOnlineHelp", .GroupKey = L"CommandGroupHelp",
                    .Defaults = { Key(KeyF1, None) }, .Standard = true },
                { .Id = L"app.about", .LineName = L"About", .NameKey = L"CommandNameAbout",
                    .DescriptionKey = L"CommandDescriptionAbout", .GroupKey = L"CommandGroupHelp" },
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
