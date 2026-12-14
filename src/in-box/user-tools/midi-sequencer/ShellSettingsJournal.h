// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "..\app-components\windowing\src\model\Appearance.h"
#include "EditJournal.h"

#include <functional>
#include <optional>

namespace midisequencer
{
    inline constexpr wchar_t WindowingAppearanceKey[] = L"windowing.appearance";

    struct ShellAppearanceAccess
    {
        // A missing, closing or detached host has no appearance to replay.
        std::function<std::optional<docking::Appearance>()> Read;
        std::function<void(docking::Appearance const&)> Apply;
    };

    // UI-thread only. The callbacks borrow the host; they never own it or run a nested message loop.
    // The journal and ordinary Settings target outlive this composite.
    class ShellSettingsJournal final : public SettingsJournalTarget
    {
    public:
        ShellSettingsJournal(_Inout_ EditJournal& journal, _Inout_ SettingsJournalTarget& settings,
            _In_ ShellAppearanceAccess access);
        ShellSettingsJournal(ShellSettingsJournal const&) = delete;
        ShellSettingsJournal& operator=(ShellSettingsJournal const&) = delete;

        // Apply never records. The provider's later recordUndo signal commits the pending snapshot;
        // neither this object nor the journal accepts the provider's undo/redo closures.
        void ApplyAppearance(_In_ docking::Appearance const& appearance);
        SettingApplyResult RecordAppearance(_In_ std::wstring const& name);
        SettingApplyResult ApplyIfUnchanged(_In_ std::wstring_view key,
            _In_ std::wstring_view expected, _In_ std::wstring_view value) override;

    private:
        struct Change
        {
            docking::Appearance Before;
            docking::Appearance After;
        };
        EditJournal& m_journal;
        SettingsJournalTarget& m_settings;
        ShellAppearanceAccess m_access;
        std::optional<Change> m_pending{};
        bool m_applying{};
    };
}
