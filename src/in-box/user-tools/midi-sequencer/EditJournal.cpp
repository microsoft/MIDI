// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "EditJournal.h"

#include <algorithm>
#include <utility>

namespace midisequencer
{
    namespace
    {
        constexpr wchar_t UndoNothingMessageKey[]{ L"UndoNothing" };
        constexpr wchar_t RedoNothingMessageKey[]{ L"RedoNothing" };
    }

    _Use_decl_annotations_
    EditJournal::EditJournal(UndoStack& undo, size_t maximumSettingsEntries) :
        m_undo(undo), m_maximumSettingsEntries(maximumSettingsEntries)
    {
        m_undo.SetCommitObserver([this](UndoStepHandle step) { OnSongStep(step); });
    }

    EditJournal::~EditJournal()
    {
        m_undo.SetCommitObserver({});
    }

    _Use_decl_annotations_
    void EditJournal::OnSongStep(UndoStepHandle step)
    {
        // Steps the stack forgot since the last one go first, so the list stays as small as the
        // stack's own history.
        Prune();

        m_done.push_back(Entry{ JournalEntryKind::Song, step, {} });
        m_undone.clear();
    }

    _Use_decl_annotations_
    void EditJournal::RecordSetting(SettingsEdit edit)
    {
        // Whatever was waiting happened first, so it goes on first.
        m_undo.FlushPending();
        Prune();

        m_done.push_back(Entry{ JournalEntryKind::Settings, NoUndoStep, std::move(edit) });
        m_undone.clear();
        m_undo.ClearRedo();

        TrimSettings();
    }

    _Use_decl_annotations_
    bool EditJournal::Live(Entry const& entry) const noexcept
    {
        return entry.Kind == JournalEntryKind::Settings || m_undo.Holds(entry.Step);
    }

    void EditJournal::Prune() noexcept
    {
        auto const dead = [this](Entry const& entry) noexcept { return !Live(entry); };

        std::erase_if(m_done, dead);
        std::erase_if(m_undone, dead);
    }

    void EditJournal::TrimSettings() noexcept
    {
        auto const isSetting = [](Entry const& entry) noexcept { return entry.Kind == JournalEntryKind::Settings; };

        auto count = static_cast<size_t>(std::count_if(m_done.begin(), m_done.end(), isSetting));

        while (count > m_maximumSettingsEntries)
        {
            m_done.erase(std::find_if(m_done.begin(), m_done.end(), isSetting));
            --count;
        }
    }

    _Use_decl_annotations_
    EditJournal::Entry const* EditJournal::Newest(std::vector<Entry> const& side) const noexcept
    {
        for (auto entry = side.rbegin(); entry != side.rend(); ++entry)
        {
            if (Live(*entry))
            {
                return &*entry;
            }
        }

        return nullptr;
    }

    bool EditJournal::CanUndo() const noexcept
    {
        return Newest(m_done) != nullptr;
    }

    bool EditJournal::CanRedo() const noexcept
    {
        return Newest(m_undone) != nullptr;
    }

    std::wstring EditJournal::UndoName() const
    {
        auto const entry = Newest(m_done);

        if (entry == nullptr)
        {
            return {};
        }

        return entry->Kind == JournalEntryKind::Song ? m_undo.UndoName() : entry->Setting.Name;
    }

    std::wstring EditJournal::RedoName() const
    {
        auto const entry = Newest(m_undone);

        if (entry == nullptr)
        {
            return {};
        }

        return entry->Kind == JournalEntryKind::Song ? m_undo.RedoName() : entry->Setting.Name;
    }

    _Use_decl_annotations_
    CommandEnablement EditJournal::HistoryEnablement(bool undo, bool pending) const
    {
        if (undo)
        {
            return CanUndo() || pending ? CommandEnablement{} : CommandEnablement{ false, UndoNothingMessageKey };
        }

        return CanRedo() && !pending ? CommandEnablement{} : CommandEnablement{ false, RedoNothingMessageKey };
    }

    _Use_decl_annotations_
    JournalStepResult EditJournal::Undo(Sequence& sequence, SettingsJournalTarget* settings)
    {
        return Move(sequence, settings, true);
    }

    _Use_decl_annotations_
    JournalStepResult EditJournal::Redo(Sequence& sequence, SettingsJournalTarget* settings)
    {
        return Move(sequence, settings, false);
    }

    _Use_decl_annotations_
    JournalStepResult EditJournal::Move(Sequence& sequence, SettingsJournalTarget* settings, bool undo)
    {
        // Controller moves still waiting become a step of their own first, as they do today, so
        // they're the first thing undone. Committing one starts a new future, so after it there's
        // nothing to redo.
        m_undo.FlushPending();
        Prune();

        auto& from = undo ? m_done : m_undone;
        auto& to = undo ? m_undone : m_done;

        JournalStepResult step{};

        if (from.empty())
        {
            step.Result = CommandNotAvailable(undo ? UndoNothingMessageKey : RedoNothingMessageKey);
            return step;
        }

        step.HadEntry = true;
        step.Kind = from.back().Kind;

        // Room first, so moving the entry across can't fail once the song or setting has changed.
        to.reserve(to.size() + 1);

        // Taken off its side while it runs, so a step recorded meanwhile can't move it.
        auto entry = std::move(from.back());
        from.pop_back();

        bool placed{ false };

        auto putBack = [&from, &entry, &placed]()
        {
            // There's room: the entry was just taken from here.
            if (!placed)
            {
                from.push_back(std::move(entry));
                placed = true;
            }
        };

        auto moveAcross = [&to, &entry, &placed]()
        {
            to.push_back(std::move(entry));
            placed = true;
        };

        try
        {
            if (entry.Kind == JournalEntryKind::Song)
            {
                if ((undo ? m_undo.UndoHandle() : m_undo.RedoHandle()) != entry.Step)
                {
                    putBack();
                    step.Result = CommandFailed(UnexpectedFailureMessageKey, L"The edit journal and the undo history disagree.");
                    return step;
                }

                // Made before the step is taken, so nothing after it can fail.
                auto done = CommandDone(undo ? m_undo.UndoName() : m_undo.RedoName());

                if (!(undo ? m_undo.Undo(sequence) : m_undo.Redo(sequence)))
                {
                    putBack();
                    step.Result = CommandFailed(UnexpectedFailureMessageKey, L"The undo history had no step to take.");
                    return step;
                }

                moveAcross();
                step.Result = std::move(done);
                return step;
            }

            if (settings == nullptr)
            {
                putBack();
                step.Result = CommandFailed(UnexpectedFailureMessageKey, L"There's no way to change settings here.");
                return step;
            }

            auto done = CommandDone(entry.Setting.Name);
            auto stale = CommandStale(StaleReason::SettingChanged);

            auto const& edit = entry.Setting;
            auto const applied = undo ?
                settings->ApplyIfUnchanged(edit.Key, edit.After, edit.Before) :
                settings->ApplyIfUnchanged(edit.Key, edit.Before, edit.After);

            switch (applied)
            {
            case SettingApplyResult::Done:
                moveAcross();
                step.Result = std::move(done);
                return step;

            case SettingApplyResult::Changed:
            case SettingApplyResult::Gone:
                // Something else changed it. The entry can't be trusted any more, so it goes, and
                // nothing is overwritten (section 6.4).
                placed = true;
                step.Result = std::move(stale);
                return step;

            case SettingApplyResult::Failed:
            default:
                putBack();
                step.Result = CommandFailed(UnexpectedFailureMessageKey, L"The setting couldn't be changed.");
                return step;
            }
        }
        catch (...)
        {
            putBack();
            throw;
        }
    }

    void EditJournal::ForgetSong() noexcept
    {
        m_undo.Clear();

        auto const isSong = [](Entry const& entry) noexcept { return entry.Kind == JournalEntryKind::Song; };

        std::erase_if(m_done, isSong);
        std::erase_if(m_undone, isSong);
    }

    void EditJournal::Clear() noexcept
    {
        m_undo.Clear();
        m_done.clear();
        m_undone.clear();
    }

    size_t EditJournal::UndoEntryCount() const noexcept
    {
        return static_cast<size_t>(std::count_if(m_done.begin(), m_done.end(), [this](Entry const& entry) noexcept { return Live(entry); }));
    }

    size_t EditJournal::RedoEntryCount() const noexcept
    {
        return static_cast<size_t>(std::count_if(m_undone.begin(), m_undone.end(), [this](Entry const& entry) noexcept { return Live(entry); }));
    }
}
