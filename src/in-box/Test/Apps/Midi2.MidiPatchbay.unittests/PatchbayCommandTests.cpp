// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PatchbayCommandTests.h"

#include "PatchbayCommands.h"

#include <set>

using namespace midipatchbay::commands;

namespace
{
    struct Host
    {
        std::vector<std::wstring> Ran{};
        std::wstring WhyNot{};

        std::vector<std::wstring> Register(commandkit::CommandRegistry& registry)
        {
            return RegisterCommands(
                registry,
                [](std::wstring const& key) { return key; },
                [this](CommandSpec const& spec)
                {
                    CommandAction action{};
                    action.Run = [this, id = std::wstring{ spec.Id }]() { Ran.push_back(id); };
                    action.WhyNot = [this]() { return WhyNot; };
                    return action;
                });
        }
    };

    constexpr uint16_t KeyDelete = 0x2E;
}

void PatchbayCommandTests::EveryCommandRegistersWithItsOwnIdAndLineName()
{
    Host host{};
    commandkit::CommandRegistry registry{};

    VERIFY_IS_TRUE(host.Register(registry).empty());
    VERIFY_ARE_EQUAL(CommandTable().size(), registry.Commands().size());

    std::set<std::wstring> lineNames{};

    for (auto const& spec : CommandTable())
    {
        VERIFY_IS_TRUE(FindCommandSpec(spec.Id) == &spec);
        VERIFY_IS_TRUE(lineNames.insert(spec.LineName).second);
        VERIFY_IS_NOT_NULL(spec.NameKey);
        VERIFY_IS_NOT_NULL(spec.DescriptionKey);
        VERIFY_IS_NOT_NULL(spec.GroupKey);
    }

    VERIFY_IS_NULL(FindCommandSpec(L"no.suchCommand"));

    // A second set of the same commands is refused, id by id.
    VERIFY_ARE_EQUAL(CommandTable().size(), host.Register(registry).size());
}

void PatchbayCommandTests::DefaultKeysDontConflict()
{
    Host host{};
    commandkit::CommandRegistry registry{};
    VERIFY_IS_TRUE(host.Register(registry).empty());

    for (auto const& conflict : registry.FindConflicts())
    {
        WEX::Logging::Log::Comment(WEX::Common::String().Format(L"%s: %s", conflict.commandId.c_str(), conflict.reason.c_str()));
        VERIFY_IS_TRUE(conflict.kind != commandkit::Conflict::Kind::App);
        VERIFY_IS_TRUE(conflict.kind != commandkit::Conflict::Kind::Windows);
    }
}

void PatchbayCommandTests::TheEditorsKeysRunTheSameJobsAsBefore()
{
    struct Binding
    {
        commandkit::KeyChord Key;
        wchar_t const* Id;
    };

    // The keys the editor window had before it had commands.
    Binding const keys[]{
        { { KeyDelete, commandkit::None }, L"edit.delete" },
        { { 'Z', commandkit::Ctrl }, L"edit.undo" },
        { { 'Y', commandkit::Ctrl }, L"edit.redo" },
        { { 'Z', commandkit::Ctrl | commandkit::Shift }, L"edit.redo" },
        { { 'C', commandkit::Ctrl }, L"edit.copy" },
        { { 'X', commandkit::Ctrl }, L"edit.cut" },
        { { 'V', commandkit::Ctrl }, L"edit.paste" },
        { { 'D', commandkit::Ctrl }, L"edit.duplicate" },
        { { 'M', commandkit::Ctrl }, L"patch.watch" },
        { { 'A', commandkit::Ctrl }, L"edit.selectAll" },
    };

    Host host{};
    commandkit::CommandRegistry registry{};
    VERIFY_IS_TRUE(host.Register(registry).empty());

    for (auto const& binding : keys)
    {
        VERIFY_IS_TRUE(registry.HandleKey(binding.Key, { PatchPaneScope }) == commandkit::KeyResult::Handled);
        VERIFY_IS_FALSE(host.Ran.empty());
        VERIFY_ARE_EQUAL(std::wstring{ binding.Id }, host.Ran.back());
    }

    VERIFY_ARE_EQUAL(std::size(keys), host.Ran.size());
}

void PatchbayCommandTests::TheSelectionKeysWorkOnlyInThePatchPane()
{
    Host host{};
    commandkit::CommandRegistry registry{};
    VERIFY_IS_TRUE(host.Register(registry).empty());

    commandkit::KeyChord const selectionKeys[]{
        { KeyDelete, commandkit::None },
        { 'X', commandkit::Ctrl },
        { 'C', commandkit::Ctrl },
        { 'V', commandkit::Ctrl },
        { 'D', commandkit::Ctrl },
        { 'A', commandkit::Ctrl },
    };

    // In another pane, or with no pane focused, the focused control keeps these keys.
    for (auto const& key : selectionKeys)
    {
        VERIFY_IS_TRUE(registry.HandleKey(key, { L"pane:pane.endpoints" }) == commandkit::KeyResult::NotHandled);
        VERIFY_IS_TRUE(registry.HandleKey(key, {}) == commandkit::KeyResult::NotHandled);
    }
    VERIFY_IS_TRUE(host.Ran.empty());

    // Undo, and keys for the whole patch, work anywhere.
    VERIFY_IS_TRUE(registry.HandleKey({ 'Z', commandkit::Ctrl }, { L"pane:pane.endpoints" }) == commandkit::KeyResult::Handled);
    VERIFY_IS_TRUE(registry.HandleKey({ 'M', commandkit::Ctrl }, {}) == commandkit::KeyResult::Handled);
    VERIFY_ARE_EQUAL(size_t{ 2 }, host.Ran.size());
}

void PatchbayCommandTests::AKeyThatCantRunNowIsLeftForTheFocusedControl()
{
    Host host{};
    commandkit::CommandRegistry registry{};
    VERIFY_IS_TRUE(host.Register(registry).empty());

    host.WhyNot = L"Nothing is selected.";
    VERIFY_IS_TRUE(registry.HandleKey({ 'C', commandkit::Ctrl }, { PatchPaneScope }) == commandkit::KeyResult::NotHandled);
    VERIFY_IS_TRUE(host.Ran.empty());
}

void PatchbayCommandTests::ACustomerKeyReplacesTheDefault()
{
    Host host{};
    commandkit::CommandRegistry registry{};
    VERIFY_IS_TRUE(host.Register(registry).empty());

    commandkit::KeyChord const replacement{ 'J', commandkit::Ctrl | commandkit::Alt };
    registry.SetOverride(L"patch.watch", { commandkit::Shortcut{ { replacement } } });

    VERIFY_IS_TRUE(registry.HandleKey({ 'M', commandkit::Ctrl }, {}) == commandkit::KeyResult::NotHandled);
    VERIFY_IS_TRUE(registry.HandleKey(replacement, {}) == commandkit::KeyResult::Handled);
    VERIFY_ARE_EQUAL(size_t{ 1 }, host.Ran.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"patch.watch" }, host.Ran.back());

    // The other commands keep their keys.
    VERIFY_IS_TRUE(registry.HandleKey({ 'C', commandkit::Ctrl }, { PatchPaneScope }) == commandkit::KeyResult::Handled);
    VERIFY_ARE_EQUAL(std::wstring{ L"edit.copy" }, host.Ran.back());
}
