// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What an app lets people change in the shortcuts view (ShortcutsHost::policy), and the changes
// the view makes with it. With nothing set, every command's shortcuts can change, and a new
// shortcut takes its keys from any other command that has them, as the view always did.
//
// Plain C++ with no WinUI in it, so an app's tests can check its own rules with these functions.

#pragma once

#include <sal.h>

#include <algorithm>
#include <functional>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "CommandRegistry.h"

namespace commandkit::ui
{
    struct ShortcutsPolicy
    {
        // False: the command's shortcuts can't change in the view. It has no Add shortcut or
        // remove buttons, and no other command can take its keys. Reset still puts back its
        // defaults, if they were changed some other way. Empty: every command's can change.
        std::function<bool(commandkit::CommandInfo const& info)> canChange;

        // Why a command can't have a shortcut, in plain words for the screen and screen readers,
        // or empty when it can. Asked as the keys are pressed, and again before they're kept.
        // Optional.
        std::function<std::wstring(commandkit::CommandInfo const& info, commandkit::Shortcut const& shortcut)> whyNotShortcut;
    };

    // Why the view won't keep a new shortcut.
    struct ShortcutRefusal
    {
        enum class Kind
        {
            None,       // it can be kept
            Fixed,      // the command's own shortcuts can't change
            Reason,     // whyNotShortcut said no; reason says why
            TakesFixed, // another command has the keys, and its shortcuts can't change
        } kind = Kind::None;

        std::wstring otherCommandId; // for TakesFixed
        std::wstring reason;         // for Reason
    };

    // What a command's row in the tree is marked with, from the most important down.
    enum class ShortcutMark
    {
        None,
        Changed,    // its shortcuts were changed from their defaults
        WindowsKey, // a shortcut is one Windows keeps, or one every Windows app uses for a job
        Conflict,   // another command in the app uses the same keys where both apply
    };

    // The conflicts FindConflicts() found for one command, in the order it found them.
    inline std::vector<commandkit::Conflict> ConflictsOfCommand(
        _In_ std::vector<commandkit::Conflict> const& all,
        _In_ std::wstring const& commandId)
    {
        std::vector<commandkit::Conflict> out;
        std::copy_if(all.begin(), all.end(), std::back_inserter(out), [&commandId](auto const& c) { return c.commandId == commandId; });
        return out;
    }

    // Only a clash with another command is a Conflict. A key Windows keeps, or one every Windows
    // app uses for a job, is a Windows key note: the shortcut may still be what the app wants.
    inline ShortcutMark MarkFor(
        _In_ std::vector<commandkit::Conflict> const& commandConflicts,
        _In_ bool changed)
    {
        bool windowsKey = false;

        for (auto const& c : commandConflicts)
        {
            if (c.kind == commandkit::Conflict::Kind::App)
            {
                return ShortcutMark::Conflict;
            }

            windowsKey = true;
        }

        return windowsKey ? ShortcutMark::WindowsKey : changed ? ShortcutMark::Changed : ShortcutMark::None;
    }

    // True if the view may change the command's shortcuts. A command that isn't registered
    // counts as one that can, as every command did before there was a policy.
    inline bool CanChangeShortcuts(
        _In_ ShortcutsPolicy const& policy,
        _In_ commandkit::CommandRegistry const& registry,
        _In_ std::wstring const& commandId)
    {
        auto info = registry.Find(commandId);
        return !info || !policy.canChange || policy.canChange(*info);
    }

    // Whether the command can have the new shortcut. The command's own rules come first, then the
    // app's reason, then each command it would take the keys from.
    inline ShortcutRefusal CheckNewShortcut(
        _In_ ShortcutsPolicy const& policy,
        _In_ commandkit::CommandRegistry const& registry,
        _In_ std::wstring const& commandId,
        _In_ commandkit::Shortcut const& shortcut)
    {
        ShortcutRefusal refusal;
        auto info = registry.Find(commandId);

        if (info && policy.canChange && !policy.canChange(*info))
        {
            refusal.kind = ShortcutRefusal::Kind::Fixed;
            return refusal;
        }

        if (info && policy.whyNotShortcut)
        {
            refusal.reason = policy.whyNotShortcut(*info, shortcut);

            if (!refusal.reason.empty())
            {
                refusal.kind = ShortcutRefusal::Kind::Reason;
                return refusal;
            }
        }

        if (policy.canChange)
        {
            for (auto const& c : registry.ConflictsFor(shortcut, info ? info->scope : std::wstring{}, commandId))
            {
                if (c.kind == commandkit::Conflict::Kind::App && !c.otherCommandId.empty() &&
                    !CanChangeShortcuts(policy, registry, c.otherCommandId))
                {
                    refusal.kind = ShortcutRefusal::Kind::TakesFixed;
                    refusal.otherCommandId = c.otherCommandId;
                    return refusal;
                }
            }
        }

        return refusal;
    }

    // Gives the command the new shortcut, and takes it off every other command that has it
    // where both apply. Changes nothing, and says why, if CheckNewShortcut refuses it. The
    // registry's overrides listeners hear each change; the app saves once it returns.
    inline ShortcutRefusal AddShortcut(
        _In_ ShortcutsPolicy const& policy,
        _Inout_ commandkit::CommandRegistry& registry,
        _In_ std::wstring const& commandId,
        _In_ commandkit::Shortcut const& shortcut)
    {
        auto refusal = CheckNewShortcut(policy, registry, commandId, shortcut);

        if (refusal.kind != ShortcutRefusal::Kind::None)
        {
            return refusal;
        }

        auto info = registry.Find(commandId);

        for (auto const& c : registry.ConflictsFor(shortcut, info ? info->scope : std::wstring{}, commandId))
        {
            if (c.kind == commandkit::Conflict::Kind::App && !c.otherCommandId.empty())
            {
                auto theirs = registry.Effective(c.otherCommandId);
                std::erase(theirs, shortcut);
                registry.SetOverride(c.otherCommandId, theirs);
            }
        }

        auto mine = registry.Effective(commandId);

        if (std::find(mine.begin(), mine.end(), shortcut) == mine.end())
        {
            mine.push_back(shortcut);
        }

        registry.SetOverride(commandId, std::move(mine));
        return refusal;
    }

    // Takes a shortcut off the command. False, having changed nothing, if its shortcuts can't
    // change.
    inline bool RemoveShortcut(
        _In_ ShortcutsPolicy const& policy,
        _Inout_ commandkit::CommandRegistry& registry,
        _In_ std::wstring const& commandId,
        _In_ commandkit::Shortcut const& shortcut)
    {
        if (!CanChangeShortcuts(policy, registry, commandId))
        {
            return false;
        }

        auto keys = registry.Effective(commandId);
        std::erase(keys, shortcut);
        registry.SetOverride(commandId, std::move(keys));
        return true;
    }
}
