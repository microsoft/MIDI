// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "GlassAutomationTests.h"

#include "GlassAutomation.h"
#include "GlassCommands.h"
#include "GlassMcpTools.h"

#include <set>

using namespace midiglass::assist;

namespace
{
    std::wstring Key(std::wstring_view key) { return std::wstring{ key }; }

    // What a new install lets each requester run.
    Permission Defaults(Requester who)
    {
        return [who](std::wstring_view id) { return AllowedByDefault(who, id); };
    }

    // Every command a layout editor registers, with nothing behind them.
    void RegisterEditorCommands(commandkit::CommandRegistry& registry)
    {
        midiglass::commands::RegisterCommands(
            registry,
            [](std::wstring const& key) { return key; },
            [](midiglass::commands::CommandSpec const&)
            {
                midiglass::commands::CommandAction action{};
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
        L"view.zoomIn", L"view.zoomOut", L"view.zoomToFit", L"edit.selectAll", InspectCommandId };

    std::set<std::wstring> const EditSet{
        L"edit.undo", L"edit.redo", L"edit.duplicate",
        L"arrange.alignLeft", L"arrange.alignCenter", L"arrange.alignRight",
        L"arrange.alignTop", L"arrange.alignMiddle", L"arrange.alignBottom",
        L"arrange.distributeHorizontally", L"arrange.distributeVertically",
        L"arrange.bringToFront", L"arrange.bringForward", L"arrange.sendBackward", L"arrange.sendToBack",
        L"arrange.group", L"arrange.ungroup", L"arrange.lock" };
}

void GlassAutomationTests::OnlyCheckedCommandsCanBeRequested()
{
    commandkit::CommandRegistry registry;
    RegisterEditorCommands(registry);

    for (auto const* command : registry.Commands())
    {
        auto const access = AccessOf(command->id);
        auto const expected = EditSet.contains(command->id) ? CommandAccess::Edit :
            ViewSet.contains(command->id) ? CommandAccess::View : CommandAccess::Never;
        VERIFY_IS_TRUE(access == expected, command->id.c_str());
    }

    // Every command a script or client may be let run is one the editor really has.
    for (auto const id : PermissionCommands())
    {
        std::wstring const text{ id };
        VERIFY_IS_TRUE(text == InspectCommandId || registry.Find(text) != nullptr, text.c_str());
    }
}

void GlassAutomationTests::NothingThatSendsOrRunsCanBeRequested()
{
    // A layout sends MIDI, and SysEx can change or damage a device. None of these is ever
    // available to a script or an MCP client, whatever Settings says.
    for (auto const* id : {
        L"tools.try", L"file.saveAndRun", L"file.syncToDevice", L"file.save", L"file.closeWindow",
        L"file.renameLayout", L"file.layoutDetails", L"devices.outputs", L"devices.remote",
        L"edit.delete", L"edit.cut", L"edit.copy", L"edit.paste", L"edit.rename",
        L"arrange.repeat", L"arrange.snap", L"layout.addPage", L"layout.pages", L"layout.theme",
        L"layout.background", L"layout.behavior", L"layout.pageSize", L"layout.tabOrder",
        L"settings.open", L"settings.set", L"settings.reset", L"script.run", L"script.stop",
        L"window.library", L"app.commandPalette", L"unknown.command" })
    {
        VERIFY_IS_TRUE(AccessOf(id) == CommandAccess::Never, id);
        VERIFY_IS_FALSE(AllowedByDefault(Requester::Script, id), id);
        VERIFY_IS_FALSE(AllowedByDefault(Requester::Mcp, id), id);
    }

    auto const everything = MakeMcpRequestPolicy([] { return std::wstring{ L"layout-1" }; }, [] { return WindowActivity{}; },
        [](std::wstring_view) { return true; }, Key);
    auto const script = MakeRequestPolicy(RequestLevel::Edit, [] { return std::wstring{ L"layout-1" }; },
        [](std::wstring_view) { return true; }, Key);

    for (auto const* id : { L"tools.try", L"file.saveAndRun", L"file.syncToDevice", L"edit.delete" })
    {
        VERIFY_IS_FALSE(everything.allow(Named(id)).empty(), id);
        VERIFY_IS_FALSE(script.allow(Named(id)).empty(), id);
    }
}

void GlassAutomationTests::EachLevelRunsOnlyWhatItMay()
{
    auto const target = [] { return std::wstring{ L"layout-1" }; };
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

    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestNever" }, edit.allow(Named(L"tools.try")));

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

void GlassAutomationTests::SettingsListEveryRequestableCommand()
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

    VERIFY_ARE_EQUAL(std::wstring{ L"scripts.allow.edit.undo" }, PermissionSettingId(Requester::Script, L"edit.undo"));
    VERIFY_ARE_EQUAL(std::wstring{ L"mcp.allow.layout.inspect" }, PermissionSettingId(Requester::Mcp, InspectCommandId));
}

void GlassAutomationTests::McpRunsInspectionAndUndoableEditsOnly()
{
    commandkit::CommandRegistry registry;
    RegisterEditorCommands(registry);
    LayoutInspection snapshot{ .Target = L"layout-1" };
    VERIFY_IS_TRUE(RegisterLayoutInspection(registry, [&] { return snapshot; }, Key));

    auto const policy = MakeMcpRequestPolicy([] { return std::wstring{ L"layout-1" }; }, [] { return WindowActivity{}; },
        Defaults(Requester::Mcp), Key);

    for (auto const* command : registry.Commands())
    {
        auto const allowed = command->id == InspectCommandId || EditSet.contains(command->id);
        VERIFY_ARE_EQUAL(allowed, policy.allow(*command).empty(), command->id.c_str());
    }

    VERIFY_ARE_EQUAL(std::wstring{ L"McpCommandNotPermitted" }, policy.allow(Named(L"view.zoomIn")));
    VERIFY_ARE_EQUAL(std::wstring{ L"McpCommandNotSupported" }, policy.allow(Named(L"unknown.command")));

    // What the customer turns on in Settings, within what may ever be run.
    auto const everything = MakeMcpRequestPolicy([] { return std::wstring{ L"layout-1" }; }, [] { return WindowActivity{}; },
        [](std::wstring_view) { return true; }, Key);
    VERIFY_IS_TRUE(everything.allow(Named(L"view.zoomIn")).empty());
    VERIFY_ARE_EQUAL(std::wstring{ L"McpCommandNotSupported" }, everything.allow(Named(L"edit.delete")));
    VERIFY_ARE_EQUAL(std::wstring{ L"McpCommandNotSupported" }, everything.allow(Named(L"tools.try")));
}

void GlassAutomationTests::McpLeavesTypingAndDialogsAlone()
{
    WindowActivity now{};
    auto const policy = MakeMcpRequestPolicy([] { return std::wstring{ L"layout-1" }; }, [&] { return now; }, Defaults(Requester::Mcp), Key);

    now.Typing = true;
    VERIFY_ARE_EQUAL(std::wstring{ L"McpTypingHasFocus" }, policy.allow(Named(L"edit.undo")));
    VERIFY_IS_TRUE(policy.allow(Named(InspectCommandId)).empty());

    now = WindowActivity{ .DialogOpen = true };
    VERIFY_ARE_EQUAL(std::wstring{ L"McpDialogOpen" }, policy.allow(Named(L"arrange.group")));
    VERIFY_IS_TRUE(policy.allow(Named(InspectCommandId)).empty());

    now = WindowActivity{};
    VERIFY_IS_TRUE(policy.allow(Named(L"arrange.group")).empty());
}

void GlassAutomationTests::ARequestForAnotherLayoutIsRefused()
{
    std::wstring open{ L"layout-1" };
    auto const policy = MakeRequestPolicy(RequestLevel::Edit, [&] { return open; }, Defaults(Requester::Script), Key);

    VERIFY_IS_TRUE(policy.checkTarget(L"layout-1").empty());
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, policy.checkTarget(L"layout-2"));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, policy.checkTarget(L""));

    // Read again each time: the editor may be closing.
    open.clear();
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, policy.checkTarget(L"layout-1"));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, policy.checkTarget(L""));

    auto const mcp = MakeMcpRequestPolicy([&] { return open; }, [] { return WindowActivity{}; }, Defaults(Requester::Mcp), Key);
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, mcp.checkTarget(L""));
}

void GlassAutomationTests::InspectionReadsTheOpenLayout()
{
    commandkit::CommandRegistry registry;
    LayoutInspection snapshot{
        .Target = L"layout-1", .Name = L"Quoted \"layout\" \u266a",
        .PageCount = 2, .ControlCount = 24, .SelectedCount = 3,
        .Devices = { L"Synth A", L"Drum box" },
        .Running = true, .TryMode = false, .CanUndo = true, .CanRedo = false };
    VERIFY_IS_TRUE(RegisterLayoutInspection(registry, [&] { return snapshot; }, Key));

    auto const policy = MakeRequestPolicy(RequestLevel::View, [&] { return snapshot.Target; }, Defaults(Requester::Script), Key);
    commandkit::Request request;
    request.target = L"layout-1";
    request.steps.push_back({ InspectCommandId, {} });

    auto run = commandkit::RequestRun::Start(registry, request, policy, commandkit::Source::Script);
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    VERIFY_ARE_EQUAL(size_t{ 1 }, run->Steps().size());

    auto const& value = run->Steps().front().result;
    VERIFY_ARE_EQUAL(size_t{ 10 }, value.AsRecord().size());
    VERIFY_ARE_EQUAL(std::wstring{ L"layout-1" }, value.Field(L"target").AsText());
    VERIFY_ARE_EQUAL(snapshot.Name, value.Field(L"name").AsText());
    VERIFY_ARE_EQUAL(int64_t{ 2 }, value.Field(L"pageCount").AsInt());
    VERIFY_ARE_EQUAL(int64_t{ 24 }, value.Field(L"controlCount").AsInt());
    VERIFY_ARE_EQUAL(int64_t{ 3 }, value.Field(L"selectedCount").AsInt());
    auto const& devices = value.Field(L"devices").AsList();
    VERIFY_ARE_EQUAL(size_t{ 2 }, devices.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"Drum box" }, devices[1].AsText());
    VERIFY_IS_TRUE(value.Field(L"running").AsBool());
    VERIFY_IS_FALSE(value.Field(L"tryMode").AsBool());
    VERIFY_IS_TRUE(value.Field(L"canUndo").AsBool());
    VERIFY_IS_FALSE(value.Field(L"canRedo").AsBool());

    auto const* info = registry.Find(InspectCommandId);
    VERIFY_IS_NOT_NULL(info);
    VERIFY_IS_FALSE(info->changesProject);
    VERIFY_IS_FALSE(info->hasDialog);
    VERIFY_IS_FALSE(info->recordable);

    // Only scripts and MCP clients use it, so the palette and the Keyboard page leave it out.
    VERIFY_IS_TRUE(info->hidden);

    // The editor closed while the request waited.
    snapshot.Target.clear();
    run = commandkit::RequestRun::Start(registry, request, policy, commandkit::Source::Api);
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandWhyNotNoLayout" }, registry.WhyNot(InspectCommandId));
}

namespace
{
    // One layout editor, "layout-1", whose commands note that they ran.
    struct FakeEditor
    {
        commandkit::CommandRegistry Commands;
        std::vector<std::wstring> Ran;
        WindowActivity Now{};

        FakeEditor()
        {
            midiglass::commands::RegisterCommands(
                Commands,
                [](std::wstring const& key) { return key; },
                [this](midiglass::commands::CommandSpec const& spec)
                {
                    midiglass::commands::CommandAction action{};
                    action.Run = [this, id = std::wstring{ spec.Id }]() { Ran.push_back(id); };
                    return action;
                });
        }
    };

    McpApp MakeApp(FakeEditor& editor, std::vector<std::wstring>& opened, bool& open)
    {
        McpApp app{};
        app.List = [&open]
            {
                return std::vector<LayoutListing>{ { L"layout-1", L"Drums", open, true }, { L"layout-2", L"Mixer", false, false } };
            };
        app.Open = [&opened, &open](std::wstring const& id)
            {
                if (id != L"layout-1" && id != L"layout-2")
                {
                    return false;
                }

                opened.push_back(id);
                open = open || id == L"layout-1";
                return true;
            };
        app.Create = [](std::wstring const& name) -> std::optional<LayoutListing>
            {
                if (name == L"Full")
                {
                    return std::nullopt;
                }

                return LayoutListing{ L"layout-3", name.empty() ? L"New layout" : name, false, false };
            };
        app.Find = [&editor, &open](std::wstring const& id) -> std::optional<McpLayoutEditor>
            {
                if (id != L"layout-1" || !open)
                {
                    return std::nullopt;
                }

                return McpLayoutEditor{ &editor.Commands, [&editor] { return editor.Now; }, nullptr };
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

void GlassAutomationTests::McpToolsNameTheLayoutTheyActOn()
{
    FakeEditor editor;
    std::vector<std::wstring> opened;
    bool open{ true };
    commandkit::CommandRegistry tools;
    VERIFY_IS_TRUE(RegisterMcpTools(tools, MakeApp(editor, opened, open)).empty());

    // Every command a client may be let run takes the layout it acts on.
    for (auto const id : PermissionCommands())
    {
        auto const* info = tools.Find(std::wstring{ id });
        VERIFY_IS_NOT_NULL(info);
        VERIFY_ARE_EQUAL(size_t{ 1 }, info->params.size());
        VERIFY_ARE_EQUAL(std::wstring{ LayoutIdParam }, info->params.front().name);
    }

    // Nothing else from the editor is offered at all.
    for (auto const* id : { L"tools.try", L"file.saveAndRun", L"file.syncToDevice", L"edit.delete", L"settings.open" })
    {
        VERIFY_IS_NULL(tools.Find(id), id);
    }

    auto run = Request(tools, L"edit.undo", { { LayoutIdParam, L"layout-1" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    VERIFY_IS_TRUE(editor.Ran == std::vector<std::wstring>{ L"edit.undo" });

    // A layout with no editor open, and a request that names no layout.
    run = Request(tools, L"edit.undo", { { LayoutIdParam, L"layout-2" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);
    VERIFY_ARE_EQUAL(std::wstring{ L"McpLayoutNotOpen" }, run->Error().message);
    run = Request(tools, L"edit.undo", {});
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);

    // The editor is busy: edits wait.
    editor.Now.DialogOpen = true;
    run = Request(tools, L"arrange.group", { { LayoutIdParam, L"layout-1" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);
    VERIFY_ARE_EQUAL(std::wstring{ L"McpDialogOpen" }, run->Error().message);
    editor.Now = WindowActivity{ .Typing = true };
    run = Request(tools, L"arrange.group", { { LayoutIdParam, L"layout-1" } });
    VERIFY_ARE_EQUAL(std::wstring{ L"McpTypingHasFocus" }, run->Error().message);
    VERIFY_IS_TRUE(editor.Ran.size() == 1);

    // A view command is off for MCP clients until the customer turns it on.
    editor.Now = WindowActivity{};
    run = Request(tools, L"view.zoomIn", { { LayoutIdParam, L"layout-1" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);
    VERIFY_IS_TRUE(editor.Ran.size() == 1);

    // Only the app is a target.
    commandkit::Request other;
    other.target = L"layout-1";
    other.steps.push_back({ L"edit.undo", { { LayoutIdParam, L"layout-1" } } });
    run = commandkit::RequestRun::Start(tools, other, MakeMcpAppPolicy(Defaults(Requester::Mcp), Key), commandkit::Source::Api);
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);
    VERIFY_IS_TRUE(editor.Ran.size() == 1);
}

void GlassAutomationTests::McpToolsListAndOpenLayouts()
{
    FakeEditor editor;
    std::vector<std::wstring> opened;
    bool open{ false };
    commandkit::CommandRegistry tools;
    VERIFY_IS_TRUE(RegisterMcpTools(tools, MakeApp(editor, opened, open)).empty());

    auto run = Request(tools, ListLayoutsCommandId, {});
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    auto const& layouts = run->Steps().front().result.AsList();
    VERIFY_ARE_EQUAL(size_t{ 2 }, layouts.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"layout-1" }, layouts[0].Field(L"layoutId").AsText());
    VERIFY_ARE_EQUAL(std::wstring{ L"Drums" }, layouts[0].Field(L"name").AsText());
    VERIFY_IS_FALSE(layouts[0].Field(L"open").AsBool());
    VERIFY_IS_TRUE(layouts[0].Field(L"running").AsBool());

    // Closed until it's opened.
    run = Request(tools, L"edit.redo", { { LayoutIdParam, L"layout-1" } });
    VERIFY_ARE_EQUAL(std::wstring{ L"McpLayoutNotOpen" }, run->Error().message);

    run = Request(tools, OpenLayoutCommandId, { { LayoutIdParam, L"layout-1" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    VERIFY_IS_TRUE(opened == std::vector<std::wstring>{ L"layout-1" });

    run = Request(tools, L"edit.redo", { { LayoutIdParam, L"layout-1" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    VERIFY_IS_TRUE(editor.Ran == std::vector<std::wstring>{ L"edit.redo" });

    run = Request(tools, OpenLayoutCommandId, { { LayoutIdParam, L"layout-9" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);
    VERIFY_ARE_EQUAL(std::wstring{ L"McpLayoutNotFound" }, run->Error().message);
}

void GlassAutomationTests::McpToolsCreateAnEmptyLayout()
{
    FakeEditor editor;
    std::vector<std::wstring> opened;
    bool open{ false };
    commandkit::CommandRegistry tools;
    VERIFY_IS_TRUE(RegisterMcpTools(tools, MakeApp(editor, opened, open)).empty());

    auto run = Request(tools, CreateLayoutCommandId, { { LayoutNameParam, L"Drum pads" } });
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    auto const& made = run->Steps().front().result;
    VERIFY_ARE_EQUAL(std::wstring{ L"layout-3" }, made.Field(L"layoutId").AsText());
    VERIFY_ARE_EQUAL(std::wstring{ L"Drum pads" }, made.Field(L"name").AsText());
    VERIFY_IS_FALSE(made.Field(L"running").AsBool());
    VERIFY_IS_TRUE(opened.empty());

    // The name is optional.
    run = Request(tools, CreateLayoutCommandId, {});
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    VERIFY_ARE_EQUAL(std::wstring{ L"New layout" }, run->Steps().front().result.Field(L"name").AsText());

    run = Request(tools, CreateLayoutCommandId, { { LayoutNameParam, std::wstring(MaximumMcpLayoutName + 1, L'x') } });
    VERIFY_ARE_EQUAL(std::wstring{ L"McpLayoutNameTooLong" }, run->Error().message);
    run = Request(tools, CreateLayoutCommandId, { { LayoutNameParam, L"Full" } });
    VERIFY_ARE_EQUAL(std::wstring{ L"McpLayoutNotCreated" }, run->Error().message);
}
