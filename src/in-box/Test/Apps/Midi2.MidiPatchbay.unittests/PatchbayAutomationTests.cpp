// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PatchbayAutomationTests.h"

#include "PatchbayAutomation.h"
#include "PatchbayCommands.h"
#include "PatchbayMcpTools.h"

#include <set>

using namespace midipatchbay::automation;

namespace
{
    std::wstring Key(std::wstring_view key) { return std::wstring{ key }; }

    // What a new install lets each requester run.
    Permission Defaults(Requester who)
    {
        return [who](std::wstring_view id) { return AllowedByDefault(who, id); };
    }

    // Every command a patch window registers, with nothing behind them.
    void RegisterWindowCommands(commandkit::CommandRegistry& registry)
    {
        midipatchbay::commands::RegisterCommands(
            registry,
            [](std::wstring const& key) { return key; },
            [](midipatchbay::commands::CommandSpec const&)
            {
                midipatchbay::commands::CommandAction action{};
                action.Run = []() {};
                return action;
            });
    }

    commandkit::CommandInfo Named(std::wstring const& id)
    {
        commandkit::CommandInfo info{};
        info.id = id;
        return info;
    }

    std::set<std::wstring> const ViewSet{
        L"view.zoomIn", L"view.zoomOut", L"view.zoomToFit", L"edit.selectAll", L"patch.showLoop", InspectCommandId };

    std::set<std::wstring> const EditSet{
        L"edit.undo", L"edit.redo", L"edit.duplicate", L"patch.autoArrange", L"patch.waitForSendComplete" };
}

void PatchbayAutomationTests::OnlyCheckedCommandsCanBeRequested()
{
    commandkit::CommandRegistry registry;
    RegisterWindowCommands(registry);

    for (auto const* command : registry.Commands())
    {
        auto const access = AccessOf(command->id);
        auto const expected = EditSet.contains(command->id) ? CommandAccess::Edit :
            ViewSet.contains(command->id) ? CommandAccess::View : CommandAccess::Never;
        VERIFY_IS_TRUE(access == expected, command->id.c_str());
    }

    // The ones a person has to be there for.
    for (auto const* id : { L"edit.delete", L"edit.cut", L"edit.copy", L"edit.paste", L"patch.routing",
        L"patch.startAutomatically", L"file.save", L"file.deletePatch", L"settings.open", L"script.run", L"unknown.command" })
    {
        VERIFY_IS_TRUE(AccessOf(id) == CommandAccess::Never, id);
    }
}

void PatchbayAutomationTests::EachLevelRunsOnlyWhatItMay()
{
    auto const target = [] { return std::wstring{ L"patch-1" }; };
    auto const list = MakeRequestPolicy(RequestLevel::List, target, Defaults(Requester::Script), Key);
    auto const view = MakeRequestPolicy(RequestLevel::View, target, Defaults(Requester::Script), Key);
    auto const edit = MakeRequestPolicy(RequestLevel::Edit, target, Defaults(Requester::Script), Key);

    for (auto const& id : ViewSet)
    {
        VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestListOnly" }, list.allow(Named(id)));
        VERIFY_IS_TRUE(view.allow(Named(id)).empty(), id.c_str());
        VERIFY_IS_TRUE(edit.allow(Named(id)).empty(), id.c_str());
    }

    for (auto const& id : EditSet)
    {
        VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestListOnly" }, list.allow(Named(id)));
        VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestEdits" }, view.allow(Named(id)));
        VERIFY_IS_TRUE(edit.allow(Named(id)).empty(), id.c_str());
    }

    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestNever" }, edit.allow(Named(L"edit.delete")));

    // Even a checked command is refused once it opens a dialog box.
    auto undo = Named(L"edit.undo");
    undo.hasDialog = true;
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestNever" }, edit.allow(undo));

    auto inspect = Named(InspectCommandId);
    inspect.changesProject = true;
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestNever" }, edit.allow(inspect));

    // A command the customer turned off for scripts in Settings.
    auto const noUndo = MakeRequestPolicy(RequestLevel::Edit, target,
        [](std::wstring_view id) { return id != L"edit.undo"; }, Key);
    VERIFY_ARE_EQUAL(std::wstring{ L"ScriptCommandNotPermitted" }, noUndo.allow(Named(L"edit.undo")));
    VERIFY_IS_TRUE(noUndo.allow(Named(L"edit.redo")).empty());
}

void PatchbayAutomationTests::SettingsListEveryRequestableCommand()
{
    auto const ids = PermissionCommands();
    VERIFY_ARE_EQUAL(ViewSet.size() + EditSet.size(), ids.size());
    VERIFY_ARE_EQUAL(std::wstring{ InspectCommandId }, std::wstring{ ids.front() });

    for (auto const id : ids)
    {
        std::wstring const text{ id };
        VERIFY_IS_TRUE(ViewSet.contains(text) || EditSet.contains(text), text.c_str());

        // Scripts may run all of them at first; MCP clients the inspection and the edits.
        VERIFY_IS_TRUE(AllowedByDefault(Requester::Script, id), text.c_str());
        VERIFY_ARE_EQUAL(text == InspectCommandId || EditSet.contains(text), AllowedByDefault(Requester::Mcp, id), text.c_str());
    }

    VERIFY_IS_FALSE(AllowedByDefault(Requester::Script, L"edit.delete"));
    VERIFY_IS_FALSE(AllowedByDefault(Requester::Mcp, L"edit.delete"));
    VERIFY_ARE_EQUAL(std::wstring{ L"scripts.allow.edit.undo" }, PermissionSettingId(Requester::Script, L"edit.undo"));
    VERIFY_ARE_EQUAL(std::wstring{ L"mcp.allow.patch.inspect" }, PermissionSettingId(Requester::Mcp, InspectCommandId));
}

void PatchbayAutomationTests::McpRunsInspectionAndUndoableEditsOnly()
{
    commandkit::CommandRegistry registry;
    RegisterWindowCommands(registry);
    PatchInspection snapshot{ .Target = L"patch-1" };
    VERIFY_IS_TRUE(RegisterPatchInspection(registry, [&] { return snapshot; }, Key));

    auto const policy = MakeMcpRequestPolicy([] { return std::wstring{ L"patch-1" }; }, [] { return WindowActivity{}; },
        Defaults(Requester::Mcp), Key);

    for (auto const* command : registry.Commands())
    {
        auto const allowed = command->id == InspectCommandId || EditSet.contains(command->id);
        VERIFY_ARE_EQUAL(allowed, policy.allow(*command).empty(), command->id.c_str());
    }

    VERIFY_ARE_EQUAL(std::wstring{ L"McpCommandNotPermitted" }, policy.allow(Named(L"view.zoomIn")));
    VERIFY_ARE_EQUAL(std::wstring{ L"McpCommandNotSupported" }, policy.allow(Named(L"unknown.command")));

    // What the customer turns on in Settings, within what may ever be run.
    auto const everything = MakeMcpRequestPolicy([] { return std::wstring{ L"patch-1" }; }, [] { return WindowActivity{}; },
        [](std::wstring_view) { return true; }, Key);
    VERIFY_IS_TRUE(everything.allow(Named(L"view.zoomIn")).empty());
    VERIFY_ARE_EQUAL(std::wstring{ L"McpCommandNotSupported" }, everything.allow(Named(L"edit.delete")));
}

void PatchbayAutomationTests::McpLeavesTypingAndDialogsAlone()
{
    WindowActivity now{};
    auto const policy = MakeMcpRequestPolicy([] { return std::wstring{ L"patch-1" }; }, [&] { return now; }, Defaults(Requester::Mcp), Key);

    now.Typing = true;
    VERIFY_ARE_EQUAL(std::wstring{ L"McpTypingHasFocus" }, policy.allow(Named(L"edit.undo")));
    VERIFY_IS_TRUE(policy.allow(Named(InspectCommandId)).empty());

    now = WindowActivity{ .DialogOpen = true };
    VERIFY_ARE_EQUAL(std::wstring{ L"McpDialogOpen" }, policy.allow(Named(L"patch.autoArrange")));
    VERIFY_IS_TRUE(policy.allow(Named(InspectCommandId)).empty());

    now = WindowActivity{};
    VERIFY_IS_TRUE(policy.allow(Named(L"patch.autoArrange")).empty());
}

void PatchbayAutomationTests::ARequestForAnotherPatchIsRefused()
{
    std::wstring open{ L"patch-1" };
    auto const policy = MakeRequestPolicy(RequestLevel::Edit, [&] { return open; }, Defaults(Requester::Script), Key);

    VERIFY_IS_TRUE(policy.checkTarget(L"patch-1").empty());
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, policy.checkTarget(L"patch-2"));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, policy.checkTarget(L""));

    // Read again each time: the window may have opened another patch, or closed.
    open = L"patch-2";
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, policy.checkTarget(L"patch-1"));
    open.clear();
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, policy.checkTarget(L""));

    auto const mcp = MakeMcpRequestPolicy([&] { return open; }, [] { return WindowActivity{}; }, Defaults(Requester::Mcp), Key);
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, mcp.checkTarget(L""));
}

void PatchbayAutomationTests::InspectionReadsTheOpenPatch()
{
    commandkit::CommandRegistry registry;
    PatchInspection snapshot{
        .Target = L"patch-1", .Name = L"Quoted \"patch\" \u266a",
        .EndpointCount = 3, .StepCount = 5, .LinkCount = 7, .LoopCount = 1, .SelectedCount = 2,
        .Routing = true, .StartAutomatically = false, .WaitForSendComplete = true,
        .CanUndo = true, .CanRedo = false };
    VERIFY_IS_TRUE(RegisterPatchInspection(registry, [&] { return snapshot; }, Key));

    auto const policy = MakeRequestPolicy(RequestLevel::View, [&] { return snapshot.Target; }, Defaults(Requester::Script), Key);
    commandkit::Request request;
    request.target = L"patch-1";
    request.steps.push_back({ InspectCommandId, {} });

    auto run = commandkit::RequestRun::Start(registry, request, policy, commandkit::Source::Script);
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    VERIFY_ARE_EQUAL(size_t{ 1 }, run->Steps().size());

    auto const& value = run->Steps().front().result;
    VERIFY_ARE_EQUAL(size_t{ 12 }, value.AsRecord().size());
    VERIFY_ARE_EQUAL(std::wstring{ L"patch-1" }, value.Field(L"target").AsText());
    VERIFY_ARE_EQUAL(snapshot.Name, value.Field(L"name").AsText());
    VERIFY_ARE_EQUAL(int64_t{ 3 }, value.Field(L"endpointCount").AsInt());
    VERIFY_ARE_EQUAL(int64_t{ 5 }, value.Field(L"stepCount").AsInt());
    VERIFY_ARE_EQUAL(int64_t{ 7 }, value.Field(L"linkCount").AsInt());
    VERIFY_ARE_EQUAL(int64_t{ 1 }, value.Field(L"loopCount").AsInt());
    VERIFY_ARE_EQUAL(int64_t{ 2 }, value.Field(L"selectedCount").AsInt());
    VERIFY_IS_TRUE(value.Field(L"routing").AsBool());
    VERIFY_IS_FALSE(value.Field(L"startAutomatically").AsBool());
    VERIFY_IS_TRUE(value.Field(L"waitForSendComplete").AsBool());
    VERIFY_IS_TRUE(value.Field(L"canUndo").AsBool());
    VERIFY_IS_FALSE(value.Field(L"canRedo").AsBool());

    auto const* info = registry.Find(InspectCommandId);
    VERIFY_IS_NOT_NULL(info);
    VERIFY_IS_FALSE(info->changesProject);
    VERIFY_IS_FALSE(info->hasDialog);
    VERIFY_IS_FALSE(info->recordable);

    // Only scripts and MCP clients use it, so the palette and the Keyboard page leave it out.
    VERIFY_IS_TRUE(info->hidden);

    // The window opened another patch while the request waited.
    snapshot.Target = L"patch-2";
    run = commandkit::RequestRun::Start(registry, request, policy, commandkit::Source::Api);
    VERIFY_IS_TRUE(run->Error().code == commandkit::RequestErrorCode::WrongTarget);

    snapshot.Target.clear();
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandWhyNotNoPatch" }, registry.WhyNot(InspectCommandId));
}

namespace
{
    // One patch window, "patch-1", whose commands note that they ran.
    struct FakeWindow
    {
        commandkit::CommandRegistry Commands;
        std::vector<std::wstring> Ran;
        WindowActivity Now{};

        FakeWindow()
        {
            midipatchbay::commands::RegisterCommands(
                Commands,
                [](std::wstring const& key) { return key; },
                [this](midipatchbay::commands::CommandSpec const& spec)
                {
                    midipatchbay::commands::CommandAction action{};
                    action.Run = [this, id = std::wstring{ spec.Id }]() { Ran.push_back(id); };
                    return action;
                });
        }
    };

    McpApp MakeApp(FakeWindow& window, std::vector<std::wstring>& opened, bool& open)
    {
        McpApp app{};
        app.List = [&open]
            {
                return std::vector<PatchListing>{ { L"patch-1", L"Drums", open, true }, { L"patch-2", L"Keys", false, false } };
            };
        app.Open = [&opened, &open](std::wstring const& id)
            {
                if (id != L"patch-1" && id != L"patch-2")
                {
                    return false;
                }

                opened.push_back(id);
                open = open || id == L"patch-1";
                return true;
            };
        app.Create = [](std::wstring const& name) -> std::optional<PatchListing>
            {
                if (name == L"Full")
                {
                    return std::nullopt;
                }

                return PatchListing{ L"patch-3", name.empty() ? L"New patch" : name, false, false };
            };
        app.Find = [&window, &open](std::wstring const& id) -> std::optional<McpPatchWindow>
            {
                if (id != L"patch-1" || !open)
                {
                    return std::nullopt;
                }

                return McpPatchWindow{ &window.Commands, [&window] { return window.Now; }, nullptr };
            };
        app.Permitted = Defaults(Requester::Mcp);
        app.Text = Key;
        return app;
    }

    std::shared_ptr<commandkit::RequestRun> Request(
        commandkit::CommandRegistry& tools,
        std::wstring const& command,
        commandkit::Record args)
    {
        commandkit::Request request;
        request.target = McpAppTarget;
        request.steps.push_back({ command, std::move(args) });
        return commandkit::RequestRun::Start(tools, request, MakeMcpAppPolicy(Defaults(Requester::Mcp), Key), commandkit::Source::Api);
    }
}

void PatchbayAutomationTests::McpToolsNameThePatchTheyActOn()
{
    FakeWindow window;
    std::vector<std::wstring> opened;
    bool open{ true };
    commandkit::CommandRegistry tools;
    VERIFY_IS_TRUE(RegisterMcpTools(tools, MakeApp(window, opened, open)).empty());

    // Every command a client may be let run takes the patch it acts on.
    for (auto const id : PermissionCommands())
    {
        auto const* info = tools.Find(std::wstring{ id });
        VERIFY_IS_NOT_NULL(info);
        VERIFY_ARE_EQUAL(size_t{ 1 }, info->params.size());
        VERIFY_ARE_EQUAL(std::wstring{ PatchIdParam }, info->params.front().name);
    }

    auto run = Request(tools, L"edit.undo", { { PatchIdParam, L"patch-1" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    VERIFY_IS_TRUE(window.Ran == std::vector<std::wstring>{ L"edit.undo" });

    // A patch with no window open, and a patch that isn't there.
    run = Request(tools, L"edit.undo", { { PatchIdParam, L"patch-2" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);
    VERIFY_ARE_EQUAL(std::wstring{ L"McpPatchNotOpen" }, run->Error().message);
    run = Request(tools, L"edit.undo", {});
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);

    // The window is busy: edits wait, reading doesn't.
    window.Now.DialogOpen = true;
    run = Request(tools, L"patch.autoArrange", { { PatchIdParam, L"patch-1" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);
    VERIFY_ARE_EQUAL(std::wstring{ L"McpDialogOpen" }, run->Error().message);
    window.Now = WindowActivity{ .Typing = true };
    run = Request(tools, L"patch.autoArrange", { { PatchIdParam, L"patch-1" } });
    VERIFY_ARE_EQUAL(std::wstring{ L"McpTypingHasFocus" }, run->Error().message);
    VERIFY_IS_TRUE(window.Ran.size() == 1);

    // A view command is off for MCP clients until the customer turns it on.
    window.Now = WindowActivity{};
    run = Request(tools, L"view.zoomIn", { { PatchIdParam, L"patch-1" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);
    VERIFY_IS_TRUE(window.Ran.size() == 1);

    // Only the app is a target now.
    commandkit::Request other;
    other.target = L"patch-1";
    other.steps.push_back({ L"edit.undo", { { PatchIdParam, L"patch-1" } } });
    run = commandkit::RequestRun::Start(tools, other, MakeMcpAppPolicy(Defaults(Requester::Mcp), Key), commandkit::Source::Api);
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);
    VERIFY_IS_TRUE(window.Ran.size() == 1);
}

void PatchbayAutomationTests::McpToolsListAndOpenPatches()
{
    FakeWindow window;
    std::vector<std::wstring> opened;
    bool open{ false };
    commandkit::CommandRegistry tools;
    VERIFY_IS_TRUE(RegisterMcpTools(tools, MakeApp(window, opened, open)).empty());

    auto run = Request(tools, ListPatchesCommandId, {});
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    auto const& patches = run->Steps().front().result.AsList();
    VERIFY_ARE_EQUAL(size_t{ 2 }, patches.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"patch-1" }, patches[0].Field(L"patchId").AsText());
    VERIFY_ARE_EQUAL(std::wstring{ L"Drums" }, patches[0].Field(L"name").AsText());
    VERIFY_IS_FALSE(patches[0].Field(L"open").AsBool());
    VERIFY_IS_TRUE(patches[0].Field(L"routing").AsBool());

    // Closed until it's opened.
    run = Request(tools, L"edit.redo", { { PatchIdParam, L"patch-1" } });
    VERIFY_ARE_EQUAL(std::wstring{ L"McpPatchNotOpen" }, run->Error().message);

    run = Request(tools, OpenPatchCommandId, { { PatchIdParam, L"patch-1" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    VERIFY_IS_TRUE(opened == std::vector<std::wstring>{ L"patch-1" });

    run = Request(tools, L"edit.redo", { { PatchIdParam, L"patch-1" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    VERIFY_IS_TRUE(window.Ran == std::vector<std::wstring>{ L"edit.redo" });

    run = Request(tools, OpenPatchCommandId, { { PatchIdParam, L"patch-9" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);
    VERIFY_ARE_EQUAL(std::wstring{ L"McpPatchNotFound" }, run->Error().message);
}

void PatchbayAutomationTests::McpToolsCreateAPatchThatDoesNotRoute()
{
    FakeWindow window;
    std::vector<std::wstring> opened;
    bool open{ false };
    commandkit::CommandRegistry tools;
    VERIFY_IS_TRUE(RegisterMcpTools(tools, MakeApp(window, opened, open)).empty());

    auto run = Request(tools, CreatePatchCommandId, { { PatchNameParam, L"Drum split" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    auto const& made = run->Steps().front().result;
    VERIFY_ARE_EQUAL(std::wstring{ L"patch-3" }, made.Field(L"patchId").AsText());
    VERIFY_ARE_EQUAL(std::wstring{ L"Drum split" }, made.Field(L"name").AsText());
    VERIFY_IS_FALSE(made.Field(L"routing").AsBool());

    // The name is optional.
    run = Request(tools, CreatePatchCommandId, {});
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    VERIFY_ARE_EQUAL(std::wstring{ L"New patch" }, run->Steps().front().result.Field(L"name").AsText());

    run = Request(tools, CreatePatchCommandId, { { PatchNameParam, std::wstring(MaximumMcpPatchName + 1, L'x') } });
    VERIFY_ARE_EQUAL(std::wstring{ L"McpPatchNameTooLong" }, run->Error().message);
    run = Request(tools, CreatePatchCommandId, { { PatchNameParam, L"Full" } });
    VERIFY_ARE_EQUAL(std::wstring{ L"McpPatchNotCreated" }, run->Error().message);
}
