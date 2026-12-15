// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PatchbayAutomationTests.h"

#include "PatchbayAutomation.h"
#include "PatchbayCommands.h"

#include <set>

using namespace midipatchbay::automation;

namespace
{
    std::wstring Key(std::wstring_view key) { return std::wstring{ key }; }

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
    auto const list = MakeRequestPolicy(RequestLevel::List, target, Key);
    auto const view = MakeRequestPolicy(RequestLevel::View, target, Key);
    auto const edit = MakeRequestPolicy(RequestLevel::Edit, target, Key);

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
}

void PatchbayAutomationTests::McpRunsInspectionAndUndoableEditsOnly()
{
    commandkit::CommandRegistry registry;
    RegisterWindowCommands(registry);
    PatchInspection snapshot{ .Target = L"patch-1" };
    VERIFY_IS_TRUE(RegisterPatchInspection(registry, [&] { return snapshot; }, Key));

    auto const policy = MakeMcpRequestPolicy([] { return std::wstring{ L"patch-1" }; }, [] { return WindowActivity{}; }, Key);

    for (auto const* command : registry.Commands())
    {
        auto const allowed = command->id == InspectCommandId || EditSet.contains(command->id);
        VERIFY_ARE_EQUAL(allowed, policy.allow(*command).empty(), command->id.c_str());
    }

    VERIFY_ARE_EQUAL(std::wstring{ L"McpCommandNotSupported" }, policy.allow(Named(L"view.zoomIn")));
    VERIFY_ARE_EQUAL(std::wstring{ L"McpCommandNotSupported" }, policy.allow(Named(L"unknown.command")));
}

void PatchbayAutomationTests::McpLeavesTypingAndDialogsAlone()
{
    WindowActivity now{};
    auto const policy = MakeMcpRequestPolicy([] { return std::wstring{ L"patch-1" }; }, [&] { return now; }, Key);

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
    auto const policy = MakeRequestPolicy(RequestLevel::Edit, [&] { return open; }, Key);

    VERIFY_IS_TRUE(policy.checkTarget(L"patch-1").empty());
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, policy.checkTarget(L"patch-2"));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, policy.checkTarget(L""));

    // Read again each time: the window may have opened another patch, or closed.
    open = L"patch-2";
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, policy.checkTarget(L"patch-1"));
    open.clear();
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandRequestTarget" }, policy.checkTarget(L""));

    auto const mcp = MakeMcpRequestPolicy([&] { return open; }, [] { return WindowActivity{}; }, Key);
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

    auto const policy = MakeRequestPolicy(RequestLevel::View, [&] { return snapshot.Target; }, Key);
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

    // The window opened another patch while the request waited.
    snapshot.Target = L"patch-2";
    run = commandkit::RequestRun::Start(registry, request, policy, commandkit::Source::Api);
    VERIFY_IS_TRUE(run->Error().code == commandkit::RequestErrorCode::WrongTarget);

    snapshot.Target.clear();
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandWhyNotNoPatch" }, registry.WhyNot(InspectCommandId));
}
