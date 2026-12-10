// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// One list of what was done in a window, in order, for Edit > Undo and Edit > Redo
// (design/migration/contracts.md, section 6.2). Song steps stay in the UndoStack, which keeps them
// small; the journal only points at them by handle. Settings changes a person can take back are in
// the same list, but never mark the song as changed. Free of pch.h and XAML like the rest of the
// model, so the unit tests use the same code.

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "AppCommand.h"
#include "SequenceUndo.h"

namespace midisequencer
{
    // A Settings change, kept as text so the journal doesn't need each setting's type.
    struct SettingsEdit
    {
        // The setting's id.
        std::wstring Key{};

        // What the Edit menu calls it, already localized.
        std::wstring Name{};

        std::wstring Before{};
        std::wstring After{};
    };

    enum class SettingApplyResult : uint8_t
    {
        Done,

        // The setting doesn't hold the value it was expected to, so nothing was changed.
        Changed,

        // There's no such setting now.
        Gone,

        Failed,
    };

    // The one path that changes a setting, the same one Settings uses (section 6.4). Session D
    // provides it.
    class SettingsJournalTarget
    {
    public:
        virtual ~SettingsJournalTarget() = default;

        // Sets the value only when the setting holds expected now. Anything that depends on the
        // setting, such as a MIDI connection, is prepared or closed as it is in Settings. It
        // mustn't record a settings entry of its own, and a nested settings change is refused
        // while it runs. Applying a setting may still commit song steps indirectly, such as
        // when turning off a group that's playing stops playback and keeps a recording's take.
        // The entry being moved is off both lists by then, so Move keeps everything in the
        // order it happened: the song step, then this entry. A song step clears what could be
        // redone, as any new step does.
        virtual SettingApplyResult ApplyIfUnchanged(
            _In_ std::wstring_view key,
            _In_ std::wstring_view expected,
            _In_ std::wstring_view value) = 0;
    };

    enum class JournalEntryKind : uint8_t
    {
        Song,
        Settings,
    };

    // What an Undo or a Redo through the journal did.
    struct JournalStepResult
    {
        CommandResult Result{};

        // Which kind of entry it was, when there was one.
        bool HadEntry{ false };
        JournalEntryKind Kind{ JournalEntryKind::Song };

        // The song changed, so it has unsaved changes and its views need rebuilding.
        bool ChangedSong() const noexcept { return Result.IsDone() && HadEntry && Kind == JournalEntryKind::Song; }
    };

    class EditJournal
    {
    public:
        // Watches every step the stack records. Both have to live as long as each other, so the
        // journal can't be copied or moved.
        explicit EditJournal(_Inout_ UndoStack& undo, _In_ size_t maximumSettingsEntries = 256);
        ~EditJournal();

        EditJournal(EditJournal const&) = delete;
        EditJournal& operator=(EditJournal const&) = delete;

        // Records a Settings change that was already applied. Anything that could be redone, song
        // steps included, is forgotten: a new entry starts a new future.
        void RecordSetting(_In_ SettingsEdit edit);

        // Finishes anything waiting first (UndoStack::FlushPending), then takes back the newest
        // entry. A Settings entry is taken back only if the setting still holds its new value;
        // otherwise the entry is removed and the result is Stale (SettingChanged).
        JournalStepResult Undo(_Inout_ Sequence& sequence, _In_opt_ SettingsJournalTarget* settings);
        JournalStepResult Redo(_Inout_ Sequence& sequence, _In_opt_ SettingsJournalTarget* settings);

        bool CanUndo() const noexcept;
        bool CanRedo() const noexcept;

        // What the Edit menu shows, or empty.
        std::wstring UndoName() const;
        std::wstring RedoName() const;

        // Whether Edit > Undo or Redo can run. Pending is something that becomes a step of its
        // own first, such as words still being typed or a Settings page choice waiting to be
        // kept. Undo then has that step to take back, and Redo has nothing left, because a new
        // step starts a new future.
        CommandEnablement HistoryEnablement(_In_ bool undo, _In_ bool pending) const;

        // A song switch: the old song's entries go, and its undo history with them. Settings
        // entries stay, because Settings belong to the app.
        void ForgetSong() noexcept;

        void Clear() noexcept;

        // For tests and the log.
        size_t UndoEntryCount() const noexcept;
        size_t RedoEntryCount() const noexcept;

    private:
        struct Entry
        {
            JournalEntryKind Kind{ JournalEntryKind::Song };
            UndoStepHandle Step{ NoUndoStep };
            SettingsEdit Setting{};
        };

        void OnSongStep(_In_ UndoStepHandle step);
        bool Live(_In_ Entry const& entry) const noexcept;
        void Prune() noexcept;
        void TrimSettings() noexcept;

        // The newest live entry on a side, or nullptr.
        Entry const* Newest(_In_ std::vector<Entry> const& side) const noexcept;

        JournalStepResult Move(
            _Inout_ Sequence& sequence,
            _In_opt_ SettingsJournalTarget* settings,
            _In_ bool undo);

        UndoStack& m_undo;
        size_t m_maximumSettingsEntries{ 0 };

        // Oldest first. m_undone holds what Redo would do, the next one last.
        std::vector<Entry> m_done{};
        std::vector<Entry> m_undone{};
    };
}
