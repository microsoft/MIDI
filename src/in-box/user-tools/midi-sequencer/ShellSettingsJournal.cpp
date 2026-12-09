// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ShellSettingsJournal.h"

#include <stdexcept>
#include <utility>

namespace midisequencer
{
    _Use_decl_annotations_
    ShellSettingsJournal::ShellSettingsJournal(EditJournal& journal, SettingsJournalTarget& settings,
        ShellAppearanceAccess access) :
        m_journal(journal), m_settings(settings), m_access(std::move(access))
    {
        if (!m_access.Read || !m_access.Apply)
        {
            throw std::invalid_argument("Shell appearance requires read and apply callbacks.");
        }
    }

    _Use_decl_annotations_
    void ShellSettingsJournal::ApplyAppearance(docking::Appearance const& appearance)
    {
        if (m_applying) { throw std::logic_error("A shell appearance change is already being applied."); }
        m_pending.reset();
        m_applying = true;
        try
        {
            auto before = m_access.Read();
            if (!before) { throw std::runtime_error("The shell appearance host is unavailable."); }
            m_access.Apply(appearance);
            auto after = m_access.Read();
            if (!after) { throw std::runtime_error("The shell appearance host became unavailable."); }
            m_pending = Change{ std::move(*before), std::move(*after) };
        }
        catch (...)
        {
            m_applying = false;
            throw;
        }
        m_applying = false;
    }

    _Use_decl_annotations_
    SettingApplyResult ShellSettingsJournal::RecordAppearance(std::wstring const& name)
    {
        if (m_applying) { return SettingApplyResult::Failed; }
        auto pending = std::exchange(m_pending, std::nullopt);
        auto const current = m_access.Read();
        if (!current) { return SettingApplyResult::Gone; }
        if (!pending || name.empty()) { return SettingApplyResult::Failed; }
        if (!current->SameAs(pending->After)) { return SettingApplyResult::Changed; }
        if (!current->SameAs(pending->Before))
        {
            m_journal.RecordSetting({ WindowingAppearanceKey, name,
                docking::AppearanceToJson(pending->Before), docking::AppearanceToJson(*current) });
        }
        return SettingApplyResult::Done;
    }

    _Use_decl_annotations_
    SettingApplyResult ShellSettingsJournal::ApplyIfUnchanged(std::wstring_view key,
        std::wstring_view expected, std::wstring_view value)
    {
        if (key != WindowingAppearanceKey) { return m_settings.ApplyIfUnchanged(key, expected, value); }
        if (m_applying) { return SettingApplyResult::Failed; }
        auto const current = m_access.Read();
        if (!current) { return SettingApplyResult::Gone; }
        auto const before = docking::AppearanceFromJson(expected);
        auto const after = docking::AppearanceFromJson(value);
        if (!before || !after) { return SettingApplyResult::Failed; }
        if (!current->SameAs(*before)) { return SettingApplyResult::Changed; }
        ApplyAppearance(*after);
        auto const applied = std::exchange(m_pending, std::nullopt);
        return applied && applied->After.SameAs(*after) ? SettingApplyResult::Done : SettingApplyResult::Failed;
    }
}
