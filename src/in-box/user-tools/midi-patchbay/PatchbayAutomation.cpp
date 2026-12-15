// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PatchbayAutomation.h"

#include <array>
#include <stdexcept>
#include <utility>

namespace midipatchbay::automation
{
    namespace
    {
        // Each of these only changes what the window shows or selects.
        constexpr std::array<std::wstring_view, 6> ViewCommands{
            L"view.zoomIn",
            L"view.zoomOut",
            L"view.zoomToFit",
            L"edit.selectAll",
            L"patch.showLoop",
            InspectCommandId,
        };

        // Each of these was checked by hand: it opens no dialog, doesn't touch the clipboard, a
        // file or live routing on its own, and commits one change that Undo takes back. A new
        // command isn't added here until someone has checked it the same way.
        constexpr std::array<std::wstring_view, 5> EditCommands{
            L"edit.undo",
            L"edit.redo",
            L"edit.duplicate",
            L"patch.autoArrange",
            L"patch.waitForSendComplete",
        };

        template <size_t Count>
        bool Contains(_In_ std::array<std::wstring_view, Count> const& list, _In_ std::wstring_view id) noexcept
        {
            for (auto const& item : list)
            {
                if (item == id)
                {
                    return true;
                }
            }

            return false;
        }

        std::function<std::wstring(std::wstring const&)> TargetCheck(
            _In_ std::function<std::wstring()> currentTarget,
            _In_ TextLookup text)
        {
            return [currentTarget = std::move(currentTarget), text = std::move(text)](std::wstring const& named)
            {
                auto const target = currentTarget();
                return !target.empty() && named == target ? std::wstring{} : text(L"CommandRequestTarget");
            };
        }
    }

    _Use_decl_annotations_
    CommandAccess AccessOf(std::wstring_view id) noexcept
    {
        if (Contains(ViewCommands, id))
        {
            return CommandAccess::View;
        }

        if (Contains(EditCommands, id))
        {
            return CommandAccess::Edit;
        }

        return CommandAccess::Never;
    }

    _Use_decl_annotations_
    bool McpMayRun(std::wstring_view id) noexcept
    {
        return id == InspectCommandId || Contains(EditCommands, id);
    }

    _Use_decl_annotations_
    bool RegisterPatchInspection(
        commandkit::CommandRegistry& registry,
        std::function<PatchInspection()> snapshot,
        TextLookup text)
    {
        if (!snapshot || !text)
        {
            throw std::invalid_argument("Incomplete patch inspection callbacks.");
        }

        commandkit::CommandInfo info;
        info.id = InspectCommandId;
        info.name = text(L"CommandNameInspectPatch");
        info.group = text(L"CommandGroupPatch");
        info.description = text(L"CommandDescriptionInspectPatch");
        info.lineName = L"InspectPatch";
        info.insideOther = true;
        info.recordable = false;

        return registry.Register(std::move(info),
            [snapshot, text](commandkit::Context& context) -> commandkit::Task
            {
                auto const value = snapshot();

                if (value.Target.empty())
                {
                    context.Withdraw(text(L"CommandWhyNotNoPatch"));
                }

                co_return commandkit::Record{
                    { L"target", value.Target },
                    { L"name", value.Name },
                    { L"endpointCount", value.EndpointCount },
                    { L"stepCount", value.StepCount },
                    { L"linkCount", value.LinkCount },
                    { L"loopCount", value.LoopCount },
                    { L"selectedCount", value.SelectedCount },
                    { L"routing", value.Routing },
                    { L"startAutomatically", value.StartAutomatically },
                    { L"waitForSendComplete", value.WaitForSendComplete },
                    { L"canUndo", value.CanUndo },
                    { L"canRedo", value.CanRedo } };
            },
            [snapshot, text] { return snapshot().Target.empty() ? text(L"CommandWhyNotNoPatch") : std::wstring{}; });
    }

    _Use_decl_annotations_
    commandkit::RequestPolicy MakeRequestPolicy(
        RequestLevel level,
        std::function<std::wstring()> currentTarget,
        TextLookup text)
    {
        if (!currentTarget || !text)
        {
            throw std::invalid_argument("A request policy needs the current target and a way to read its text.");
        }

        commandkit::RequestPolicy policy;
        policy.checkTarget = TargetCheck(std::move(currentTarget), text);
        policy.allow = [level, text](commandkit::CommandInfo const& info)
        {
            auto const access = AccessOf(info.id);

            if (info.hasDialog || access == CommandAccess::Never ||
                (info.id == InspectCommandId && info.changesProject))
            {
                return text(L"CommandRequestNever");
            }

            if (level == RequestLevel::List)
            {
                return text(L"CommandRequestListOnly");
            }

            if (access == CommandAccess::Edit && level != RequestLevel::Edit)
            {
                return text(L"CommandRequestEdits");
            }

            return std::wstring{};
        };

        return policy;
    }

    _Use_decl_annotations_
    commandkit::RequestPolicy MakeMcpRequestPolicy(
        std::function<std::wstring()> currentTarget,
        std::function<WindowActivity()> activity,
        TextLookup text)
    {
        if (!currentTarget || !activity || !text)
        {
            throw std::invalid_argument("An MCP request policy needs the current target, the window's activity and a way to read its text.");
        }

        commandkit::RequestPolicy policy;
        policy.checkTarget = TargetCheck(std::move(currentTarget), text);
        policy.allow = [activity = std::move(activity), text](commandkit::CommandInfo const& info)
        {
            if (info.hasDialog || (info.id == InspectCommandId && info.changesProject))
            {
                return text(L"CommandRequestNever");
            }

            if (!McpMayRun(info.id))
            {
                return text(L"McpCommandNotSupported");
            }

            if (info.id == InspectCommandId)
            {
                return std::wstring{};
            }

            auto const now = activity();

            if (now.DialogOpen)
            {
                return text(L"McpDialogOpen");
            }

            if (now.Typing)
            {
                return text(L"McpTypingHasFocus");
            }

            return std::wstring{};
        };

        return policy;
    }
}
