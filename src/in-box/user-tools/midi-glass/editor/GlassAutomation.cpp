// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Pure: no precompiled header, so the unit tests compile this file exactly as it ships.

#include "GlassAutomation.h"

#include <array>
#include <stdexcept>
#include <utility>

namespace midiglass::assist
{
    namespace
    {
        // Each of these only changes what the editor shows or selects.
        constexpr std::array<std::wstring_view, 5> ViewCommands{
            L"view.zoomIn",
            L"view.zoomOut",
            L"view.zoomToFit",
            L"edit.selectAll",
            InspectCommandId,
        };

        // Each of these was checked by hand: it opens no dialog, doesn't touch the clipboard, a
        // file or a device, sends no MIDI, and commits one change that Undo takes back. A new
        // command isn't added here until someone has checked it the same way.
        //
        // Never here: Try, Save and run, Sync to device, testing a sequence, importing, deleting,
        // the layout settings, Settings, and anything that opens a window or a file.
        constexpr std::array<std::wstring_view, 18> EditCommands{
            L"edit.undo",
            L"edit.redo",
            L"edit.duplicate",
            L"arrange.alignLeft",
            L"arrange.alignCenter",
            L"arrange.alignRight",
            L"arrange.alignTop",
            L"arrange.alignMiddle",
            L"arrange.alignBottom",
            L"arrange.distributeHorizontally",
            L"arrange.distributeVertically",
            L"arrange.bringToFront",
            L"arrange.bringForward",
            L"arrange.sendBackward",
            L"arrange.sendToBack",
            L"arrange.group",
            L"arrange.ungroup",
            L"arrange.lock",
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

    std::vector<std::wstring_view> PermissionCommands()
    {
        std::vector<std::wstring_view> ids{ InspectCommandId };

        for (auto const& id : ViewCommands)
        {
            if (id != InspectCommandId)
            {
                ids.push_back(id);
            }
        }

        ids.insert(ids.end(), EditCommands.begin(), EditCommands.end());
        return ids;
    }

    _Use_decl_annotations_
    bool AllowedByDefault(Requester who, std::wstring_view id) noexcept
    {
        if (AccessOf(id) == CommandAccess::Never)
        {
            return false;
        }

        return who == Requester::Script || id == InspectCommandId || Contains(EditCommands, id);
    }

    _Use_decl_annotations_
    std::wstring PermissionSettingId(Requester who, std::wstring_view id)
    {
        return std::wstring{ who == Requester::Script ? L"scripts.allow." : L"mcp.allow." } + std::wstring{ id };
    }

    _Use_decl_annotations_
    bool RegisterLayoutInspection(
        commandkit::CommandRegistry& registry,
        std::function<LayoutInspection()> snapshot,
        TextLookup text)
    {
        if (!snapshot || !text)
        {
            throw std::invalid_argument("Incomplete layout inspection callbacks.");
        }

        commandkit::CommandInfo info;
        info.id = InspectCommandId;
        info.name = text(L"CommandNameInspectLayout");
        info.group = text(L"CommandGroupLayout");
        info.description = text(L"CommandDescriptionInspectLayout");
        info.lineName = L"InspectLayout";
        info.insideOther = true;
        info.recordable = false;
        info.hidden = true;

        return registry.Register(std::move(info),
            [snapshot, text](commandkit::Context& context) -> commandkit::Task
            {
                auto const value = snapshot();

                if (value.Target.empty())
                {
                    context.Withdraw(text(L"CommandWhyNotNoLayout"));
                }

                commandkit::List devices{};

                for (auto const& device : value.Devices)
                {
                    devices.emplace_back(device);
                }

                co_return commandkit::Record{
                    { L"target", value.Target },
                    { L"name", value.Name },
                    { L"pageCount", value.PageCount },
                    { L"controlCount", value.ControlCount },
                    { L"selectedCount", value.SelectedCount },
                    { L"devices", std::move(devices) },
                    { L"running", value.Running },
                    { L"tryMode", value.TryMode },
                    { L"canUndo", value.CanUndo },
                    { L"canRedo", value.CanRedo } };
            },
            [snapshot, text] { return snapshot().Target.empty() ? text(L"CommandWhyNotNoLayout") : std::wstring{}; });
    }

    _Use_decl_annotations_
    commandkit::RequestPolicy MakeRequestPolicy(
        RequestLevel level,
        std::function<std::wstring()> currentTarget,
        Permission permitted,
        TextLookup text)
    {
        if (!currentTarget || !permitted || !text)
        {
            throw std::invalid_argument("A request policy needs the current target, the customer's permissions and a way to read its text.");
        }

        commandkit::RequestPolicy policy;
        policy.checkTarget = TargetCheck(std::move(currentTarget), text);
        policy.allow = [level, permitted = std::move(permitted), text](commandkit::CommandInfo const& info)
        {
            auto const access = AccessOf(info.id);

            if (info.hasDialog || access == CommandAccess::Never ||
                (info.id == InspectCommandId && info.changesProject))
            {
                return text(L"CommandRequestNever");
            }

            if (!permitted(info.id))
            {
                return text(L"ScriptCommandNotPermitted");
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
        Permission permitted,
        TextLookup text)
    {
        if (!currentTarget || !activity || !permitted || !text)
        {
            throw std::invalid_argument("An MCP request policy needs the current target, the editor's activity, the customer's permissions and a way to read its text.");
        }

        commandkit::RequestPolicy policy;
        policy.checkTarget = TargetCheck(std::move(currentTarget), text);
        policy.allow = [activity = std::move(activity), permitted = std::move(permitted), text](commandkit::CommandInfo const& info)
        {
            if (info.hasDialog || (info.id == InspectCommandId && info.changesProject))
            {
                return text(L"CommandRequestNever");
            }

            if (AccessOf(info.id) == CommandAccess::Never)
            {
                return text(L"McpCommandNotSupported");
            }

            if (!permitted(info.id))
            {
                return text(L"McpCommandNotPermitted");
            }

            // Reading the layout never gets in the way of what the customer is doing.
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
