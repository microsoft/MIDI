// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "..\shortcuts\ShortcutsPolicy.h"

using namespace commandkit;
using namespace commandkit::ui;

namespace
{
    Shortcut Keys(_In_ wchar_t const* text)
    {
        auto parsed = ParseShortcut(text);
        VERIFY_IS_TRUE(parsed.has_value());
        return parsed.value_or(Shortcut{});
    }

    void Add(_Inout_ CommandRegistry& registry, _In_ wchar_t const* id, _In_ wchar_t const* keys)
    {
        CommandInfo info;
        info.id = id;
        info.name = id;
        info.group = L"Test";

        if (keys && *keys)
        {
            info.defaults.push_back(Keys(keys));
        }

        VERIFY_IS_TRUE(registry.Register(std::move(info)));
    }

    bool Has(_In_ CommandRegistry const& registry, _In_ wchar_t const* id, _In_ wchar_t const* keys)
    {
        auto effective = registry.Effective(id);
        return std::find(effective.begin(), effective.end(), Keys(keys)) != effective.end();
    }

    ShortcutsPolicy FixedPolicy(_In_ std::wstring fixedId)
    {
        ShortcutsPolicy policy;
        policy.canChange = [fixedId](CommandInfo const& info) { return info.id != fixedId; };
        return policy;
    }
}

class ShortcutsPolicyTests : public WEX::TestClass<ShortcutsPolicyTests>
{
public:
    TEST_CLASS(ShortcutsPolicyTests);

    TEST_METHOD(UnsetPolicyStillTakesKeysFromOtherCommands)
    {
        CommandRegistry registry;
        Add(registry, L"test.owner", L"Ctrl+K");
        Add(registry, L"test.taker", L"");
        ShortcutsPolicy policy;

        VERIFY_IS_TRUE(CanChangeShortcuts(policy, registry, L"test.owner"));
        VERIFY_IS_TRUE(CanChangeShortcuts(policy, registry, L"test.notRegistered"));
        VERIFY_IS_TRUE(AddShortcut(policy, registry, L"test.taker", Keys(L"Ctrl+K")).kind == ShortcutRefusal::Kind::None);
        VERIFY_IS_TRUE(Has(registry, L"test.taker", L"Ctrl+K"));
        VERIFY_IS_FALSE(Has(registry, L"test.owner", L"Ctrl+K"));
        VERIFY_IS_TRUE(registry.IsOverridden(L"test.owner"));

        VERIFY_IS_TRUE(RemoveShortcut(policy, registry, L"test.taker", Keys(L"Ctrl+K")));
        VERIFY_IS_TRUE(registry.Effective(L"test.taker").empty());
    }

    TEST_METHOD(FixedCommandRefusesAddAndRemove)
    {
        CommandRegistry registry;
        Add(registry, L"test.fixed", L"F8");
        auto policy = FixedPolicy(L"test.fixed");
        bool asked = false;
        policy.whyNotShortcut = [&asked](CommandInfo const&, Shortcut const&)
        {
            asked = true;
            return std::wstring{};
        };

        VERIFY_IS_FALSE(CanChangeShortcuts(policy, registry, L"test.fixed"));
        VERIFY_IS_TRUE(AddShortcut(policy, registry, L"test.fixed", Keys(L"Ctrl+J")).kind == ShortcutRefusal::Kind::Fixed);
        VERIFY_IS_FALSE(asked);
        VERIFY_IS_FALSE(RemoveShortcut(policy, registry, L"test.fixed", Keys(L"F8")));
        VERIFY_IS_FALSE(registry.IsOverridden(L"test.fixed"));
        VERIFY_IS_TRUE(Has(registry, L"test.fixed", L"F8"));
    }

    TEST_METHOD(KeysOfAFixedCommandCantBeTaken)
    {
        CommandRegistry registry;
        Add(registry, L"test.fixed", L"F8");
        Add(registry, L"test.loose", L"Ctrl+L");
        Add(registry, L"test.taker", L"");
        auto policy = FixedPolicy(L"test.fixed");

        auto refusal = AddShortcut(policy, registry, L"test.taker", Keys(L"F8"));
        VERIFY_IS_TRUE(refusal.kind == ShortcutRefusal::Kind::TakesFixed);
        VERIFY_ARE_EQUAL(std::wstring{ L"test.fixed" }, refusal.otherCommandId);
        VERIFY_IS_TRUE(Has(registry, L"test.fixed", L"F8"));
        VERIFY_IS_FALSE(registry.IsOverridden(L"test.fixed"));
        VERIFY_IS_FALSE(registry.IsOverridden(L"test.taker"));

        // A command that can change still gives its keys up.
        VERIFY_IS_TRUE(AddShortcut(policy, registry, L"test.taker", Keys(L"Ctrl+L")).kind == ShortcutRefusal::Kind::None);
        VERIFY_IS_TRUE(Has(registry, L"test.taker", L"Ctrl+L"));
        VERIFY_IS_FALSE(Has(registry, L"test.loose", L"Ctrl+L"));
    }

    TEST_METHOD(AppReasonRefusesAKeyAndChangesNothing)
    {
        CommandRegistry registry;
        Add(registry, L"test.owner", L"Ctrl+M");
        Add(registry, L"test.taker", L"");
        ShortcutsPolicy policy;
        auto refused = Keys(L"Ctrl+M");
        policy.whyNotShortcut = [refused](CommandInfo const&, Shortcut const& shortcut)
        {
            return shortcut == refused ? std::wstring{ L"Not that one." } : std::wstring{};
        };

        auto refusal = AddShortcut(policy, registry, L"test.taker", refused);
        VERIFY_IS_TRUE(refusal.kind == ShortcutRefusal::Kind::Reason);
        VERIFY_ARE_EQUAL(std::wstring{ L"Not that one." }, refusal.reason);
        VERIFY_IS_TRUE(Has(registry, L"test.owner", L"Ctrl+M"));
        VERIFY_IS_FALSE(registry.IsOverridden(L"test.owner"));
        VERIFY_IS_FALSE(registry.IsOverridden(L"test.taker"));

        VERIFY_IS_TRUE(AddShortcut(policy, registry, L"test.taker", Keys(L"Ctrl+N")).kind == ShortcutRefusal::Kind::None);
        VERIFY_IS_TRUE(Has(registry, L"test.taker", L"Ctrl+N"));
    }

    // Only a clash with another command is a Conflict; keys Windows keeps or every app uses for a
    // job are a Windows key note, and either one outranks Changed.
    TEST_METHOD(RowMarkSeparatesClashesFromWindowsKeys)
    {
        CommandRegistry registry;
        Add(registry, L"test.play", L"Space");
        Add(registry, L"test.menu", L"Alt+Space");
        Add(registry, L"test.first", L"Ctrl+K");
        Add(registry, L"test.second", L"Ctrl+K");
        Add(registry, L"test.plain", L"Ctrl+P");
        Add(registry, L"test.changedToEnter", L"Ctrl+E");
        registry.SetOverride(L"test.changedToEnter", { Keys(L"Enter") });
        registry.SetOverride(L"test.plain", { Keys(L"Ctrl+Shift+P") });

        CommandInfo help;
        help.id = L"test.help";
        help.name = L"test.help";
        help.group = L"Test";
        help.standard = true;
        help.defaults.push_back(Keys(L"F1"));
        VERIFY_IS_TRUE(registry.Register(std::move(help)));

        auto all = registry.FindConflicts();
        auto mark = [&](wchar_t const* id) { return MarkFor(ConflictsOfCommand(all, id), registry.IsOverridden(id)); };

        VERIFY_IS_TRUE(mark(L"test.play") == ShortcutMark::WindowsKey);
        VERIFY_IS_TRUE(mark(L"test.menu") == ShortcutMark::WindowsKey);
        VERIFY_IS_TRUE(mark(L"test.changedToEnter") == ShortcutMark::WindowsKey);
        VERIFY_IS_TRUE(mark(L"test.first") == ShortcutMark::Conflict);
        VERIFY_IS_TRUE(mark(L"test.second") == ShortcutMark::Conflict);
        VERIFY_IS_TRUE(mark(L"test.plain") == ShortcutMark::Changed);
        VERIFY_IS_TRUE(mark(L"test.help") == ShortcutMark::None);

        // A second command on Space makes it a clash, though Space is still a Windows key too.
        Add(registry, L"test.alsoPlay", L"Space");
        all = registry.FindConflicts();
        VERIFY_IS_TRUE(mark(L"test.play") == ShortcutMark::Conflict);
        VERIFY_IS_TRUE(mark(L"test.alsoPlay") == ShortcutMark::Conflict);
    }
};
