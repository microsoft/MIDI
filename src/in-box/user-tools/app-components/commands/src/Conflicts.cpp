// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Conflict checks: shortcuts used twice in the app, keys Windows keeps for itself, and keys every
// Windows app is expected to keep for their usual job. See CommandRegistry.h.

#include "pch.h"
#include "CommandRegistry.h"
#include "CommandKitText.h"

namespace commandkit
{
    namespace
    {
        struct KnownKey
        {
            KeyChord chord;
            wchar_t const* reason; // the key for the reason in CommandKit.resw; {0} is the shortcut
        };

        // Windows takes these before the app sees them, or people rely on them working everywhere.
        // Shortcuts with the Windows key, Print Screen and Caps Lock are checked separately.
        constexpr KnownKey WindowsKeys[] = {
            { { VK_TAB, Alt }, L"WindowsSwitchApps" },
            { { VK_TAB, Shift | Alt }, L"WindowsSwitchApps" },
            { { VK_TAB, Ctrl | Alt }, L"WindowsShowOpenApps" },
            { { VK_ESCAPE, Alt }, L"WindowsNextApp" },
            { { VK_F4, Alt }, L"WindowsCloseWindow" },
            { { VK_SPACE, Alt }, L"WindowsWindowMenu" },
            { { VK_ESCAPE, Ctrl }, L"WindowsStart" },
            { { VK_ESCAPE, Ctrl | Shift }, L"WindowsTaskManager" },
            { { VK_DELETE, Ctrl | Alt }, L"WindowsSecurityScreen" },
        };

        constexpr KnownKey ExpectedKeys[] = {
            { { 'C', Ctrl }, L"ExpectedCopy" },
            { { 'X', Ctrl }, L"ExpectedCut" },
            { { 'V', Ctrl }, L"ExpectedPaste" },
            { { 'Z', Ctrl }, L"ExpectedUndo" },
            { { 'Y', Ctrl }, L"ExpectedRedo" },
            { { 'A', Ctrl }, L"ExpectedSelectAll" },
            { { VK_TAB, None }, L"ExpectedNextControl" },
            { { VK_TAB, Shift }, L"ExpectedPreviousControl" },
            { { VK_ESCAPE, None }, L"ExpectedCancel" },
            { { VK_RETURN, None }, L"ExpectedDefaultButton" },
            { { VK_SPACE, None }, L"ExpectedPressButton" },
            { { VK_F1, None }, L"ExpectedHelp" },
            { { VK_F6, None }, L"ExpectedNextPane" },
            { { VK_F6, Shift }, L"ExpectedPreviousPane" },
            { { VK_F10, None }, L"ExpectedMenuBar" },
            { { VK_F10, Shift }, L"ExpectedShortcutMenu" },
            { { VK_APPS, None }, L"ExpectedShortcutMenu" },
            { { VK_F4, Ctrl }, L"ExpectedCloseDocument" },
        };

        bool ScopesOverlap(_In_ std::wstring const& a, _In_ std::wstring const& b)
        {
            return a.empty() || b.empty() || a == b;
        }

        std::optional<std::wstring> WindowsReason(_In_ KeyChord chord)
        {
            auto keys = DisplayText(chord);

            if (chord.modifiers & Win)
            {
                return text::Format(L"WindowsKeepsWinKey", { keys });
            }

            if (chord.key == VK_SNAPSHOT)
            {
                return text::Format(L"WindowsScreenshots", { keys });
            }

            if (chord.key == VK_CAPITAL)
            {
                return text::Format(L"ScreenReaderKeys", { keys });
            }

            for (auto const& known : WindowsKeys)
            {
                if (known.chord == chord)
                {
                    return text::Format(known.reason, { keys });
                }
            }

            return std::nullopt;
        }

        std::optional<std::wstring> ExpectedReason(_In_ KeyChord chord)
        {
            for (auto const& known : ExpectedKeys)
            {
                if (known.chord == chord)
                {
                    return text::Format(known.reason, { DisplayText(chord) });
                }
            }

            return std::nullopt;
        }
    }

    _Use_decl_annotations_
    void CommandRegistry::AddScopeAlias(std::wstring const& scope, std::wstring const& alias)
    {
        if (scope.empty() || alias.empty() || std::find(m_scopeAliases.begin(), m_scopeAliases.end(), std::make_pair(scope, alias)) != m_scopeAliases.end())
        {
            return;
        }

        m_scopeAliases.emplace_back(scope, alias);
    }

    _Use_decl_annotations_
    void CommandRegistry::RemoveScopeAlias(std::wstring const& scope, std::wstring const& alias)
    {
        std::erase(m_scopeAliases, std::make_pair(scope, alias));
    }

    _Use_decl_annotations_
    bool CommandRegistry::ScopesMeet(std::wstring const& a, std::wstring const& b) const
    {
        if (ScopesOverlap(a, b))
        {
            return true;
        }

        return std::any_of(m_scopeAliases.begin(), m_scopeAliases.end(), [&](auto const& pair) { return (pair.first == a && pair.second == b) || (pair.first == b && pair.second == a); });
    }

    _Use_decl_annotations_
    void CommandRegistry::Check(Shortcut const& shortcut, std::wstring const& scope, std::wstring const& commandId, bool standard, std::vector<Conflict>& out) const
    {
        if (shortcut.chords.empty())
        {
            return;
        }

        // Only the first chord matters here: once it gets through, the second goes to us.
        auto first = shortcut.chords[0];

        if (auto reason = WindowsReason(first))
        {
            out.push_back({ Conflict::Kind::Windows, commandId, shortcut, {}, std::move(*reason) });
        }

        if (!standard)
        {
            if (auto reason = ExpectedReason(first))
            {
                out.push_back({ Conflict::Kind::Expected, commandId, shortcut, {}, std::move(*reason) });
            }
        }

        auto keys = DisplayText(shortcut);

        for (auto const& entry : m_entries)
        {
            auto const& other = entry->info;

            if (other.id == commandId || !ScopesMeet(scope, other.scope))
            {
                continue;
            }

            for (auto const& theirs : EffectiveOf(*entry))
            {
                std::wstring reason;

                if (theirs == shortcut)
                {
                    reason = text::Format(L"AlsoUses", { other.name, keys });
                }
                else if (shortcut.chords.size() == 1 && theirs.chords.size() == 2 && theirs.chords[0] == first)
                {
                    reason = text::Format(L"UsesStartingWith", { other.name, DisplayText(theirs), keys });
                }
                else if (shortcut.chords.size() == 2 && theirs.chords.size() == 1 && theirs.chords[0] == first)
                {
                    reason = text::Format(L"UsesSoCantBeUsed", { other.name, DisplayText(theirs), keys });
                }
                else
                {
                    continue;
                }

                out.push_back({ Conflict::Kind::App, commandId, shortcut, other.id, std::move(reason) });
            }
        }
    }

    std::vector<Conflict> CommandRegistry::FindConflicts() const
    {
        std::vector<Conflict> out;

        for (auto const& entry : m_entries)
        {
            for (auto const& shortcut : EffectiveOf(*entry))
            {
                Check(shortcut, entry->info.scope, entry->info.id, entry->info.standard, out);
            }
        }

        return out;
    }

    _Use_decl_annotations_
    std::vector<Conflict> CommandRegistry::ConflictsFor(Shortcut const& shortcut, std::wstring const& scope, std::wstring const& ignoreCommandId) const
    {
        std::vector<Conflict> out;
        auto self = ignoreCommandId.empty() ? nullptr : FindEntry(ignoreCommandId);
        Check(shortcut, scope, ignoreCommandId, self && self->info.standard, out);
        return out;
    }
}
