// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "GlassCommandTests.h"

#include "GlassCommands.h"

#include <set>

using namespace midiglass::commands;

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

    constexpr uint16_t KeyEnter = 0x0D;
    constexpr uint16_t KeyDelete = 0x2E;
    constexpr uint16_t KeyF2 = 0x71;
    constexpr uint16_t KeyOpenBracket = 0xDB;
    constexpr uint16_t KeyCloseBracket = 0xDD;
}

void GlassCommandTests::EveryCommandRegistersWithItsOwnIdAndLineName()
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

void GlassCommandTests::DefaultKeysDontConflict()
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

void GlassCommandTests::TheEditorsKeysRunTheSameJobsAsBefore()
{
    struct Binding
    {
        commandkit::KeyChord Key;
        wchar_t const* Id;
    };

    // The keys the editor window had before it had commands.
    Binding const keys[]{
        { { 'Z', commandkit::Ctrl }, L"edit.undo" },
        { { 'Y', commandkit::Ctrl }, L"edit.redo" },
        { { 'S', commandkit::Ctrl }, L"file.save" },
        { { 'D', commandkit::Ctrl }, L"edit.duplicate" },
        { { 'X', commandkit::Ctrl }, L"edit.cut" },
        { { 'C', commandkit::Ctrl }, L"edit.copy" },
        { { 'V', commandkit::Ctrl }, L"edit.paste" },
        { { 'G', commandkit::Ctrl }, L"arrange.group" },
        { { 'G', commandkit::Ctrl | commandkit::Shift }, L"arrange.ungroup" },
        { { KeyF2, commandkit::None }, L"edit.rename" },
        { { 'A', commandkit::Ctrl }, L"edit.selectAll" },
        { { KeyDelete, commandkit::None }, L"edit.delete" },
        { { KeyEnter, commandkit::Ctrl }, L"tools.try" },
        { { KeyCloseBracket, commandkit::Ctrl }, L"arrange.bringForward" },
        { { KeyOpenBracket, commandkit::Ctrl }, L"arrange.sendBackward" },
        { { KeyCloseBracket, commandkit::Ctrl | commandkit::Shift }, L"arrange.bringToFront" },
        { { KeyOpenBracket, commandkit::Ctrl | commandkit::Shift }, L"arrange.sendToBack" },
    };

    Host host{};
    commandkit::CommandRegistry registry{};
    VERIFY_IS_TRUE(host.Register(registry).empty());

    for (auto const& binding : keys)
    {
        VERIFY_IS_TRUE(registry.HandleKey(binding.Key, { SurfaceScope }) == commandkit::KeyResult::Handled);
        VERIFY_IS_FALSE(host.Ran.empty());
        VERIFY_ARE_EQUAL(std::wstring{ binding.Id }, host.Ran.back());
    }

    VERIFY_ARE_EQUAL(std::size(keys), host.Ran.size());
}

void GlassCommandTests::TheSelectionKeysAreLeftForATextBox()
{
    Host host{};
    commandkit::CommandRegistry registry{};
    VERIFY_IS_TRUE(host.Register(registry).empty());

    commandkit::KeyChord const selectionKeys[]{
        { KeyDelete, commandkit::None },
        { KeyF2, commandkit::None },
        { 'X', commandkit::Ctrl },
        { 'C', commandkit::Ctrl },
        { 'V', commandkit::Ctrl },
        { 'D', commandkit::Ctrl },
        { 'A', commandkit::Ctrl },
        { 'G', commandkit::Ctrl },
        { KeyCloseBracket, commandkit::Ctrl },
    };

    // While a text box has focus, the window leaves the page's scope out.
    for (auto const& key : selectionKeys)
    {
        VERIFY_IS_TRUE(registry.HandleKey(key, {}) == commandkit::KeyResult::NotHandled);
    }
    VERIFY_IS_TRUE(host.Ran.empty());

    // Saving and trying the layout still work while typing.
    VERIFY_IS_TRUE(registry.HandleKey({ 'S', commandkit::Ctrl }, {}) == commandkit::KeyResult::Handled);
    VERIFY_IS_TRUE(registry.HandleKey({ KeyEnter, commandkit::Ctrl }, {}) == commandkit::KeyResult::Handled);
    VERIFY_ARE_EQUAL(size_t{ 2 }, host.Ran.size());
}

void GlassCommandTests::AKeyThatCantRunNowIsLeftForTheFocusedControl()
{
    Host host{};
    commandkit::CommandRegistry registry{};
    VERIFY_IS_TRUE(host.Register(registry).empty());

    host.WhyNot = L"Nothing is selected.";
    VERIFY_IS_TRUE(registry.HandleKey({ 'C', commandkit::Ctrl }, { SurfaceScope }) == commandkit::KeyResult::NotHandled);
    VERIFY_IS_TRUE(host.Ran.empty());
}
