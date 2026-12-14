// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The song a window has open, and what goes with it: its file, whether it has unsaved changes,
// its undo history and edit journal, and the numbers that name it and its placements
// (design/migration/contracts.md, sections 4.2, 5 and 6). The window keeps one of these for as
// long as it's open, and the song inside it is replaced on a song switch. A pane never owns it.
// Free of pch.h and XAML like the rest of the model, so the unit tests use the same code.

#include <sal.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "AppCommand.h"
#include "EditJournal.h"
#include "PlacementIdentity.h"
#include "SequenceModel.h"
#include "SequenceUndo.h"

namespace midisequencer
{
    class AppDocument
    {
    public:
        // Every step the undo history records is checked first (CheckCommit).
        AppDocument();

        // The journal and the check both point back at this object, so it can't be copied or
        // moved.
        AppDocument(AppDocument const&) = delete;
        AppDocument& operator=(AppDocument const&) = delete;

        Sequence Song{};

        // The file it was read from or last saved to. Empty for a song never saved.
        std::wstring Path{};

        // It has changes that aren't in the file.
        bool Dirty{ false };

        // It was saved by a newer version of the app (contracts.md section 6.8). This protects the
        // file, not the song: Save asks for a new name and it never saves by itself. Edits work as
        // they do today. The few gestures that already do nothing for such a song check it
        // themselves.
        bool ReadOnly{ false };

        // When it was last written, and whether that was AutoSave, for the saved state.
        std::optional<std::chrono::system_clock::time_point> SavedAt{};
        bool Autosaved{ false };

        UndoStack Undo{};
        EditJournal Journal{ Undo };

        // Goes up on every edit and on every song switch. A save compares it to tell whether there
        // were edits while it wrote.
        uint64_t Version{ 0 };

        // Which song is open. A new number each time the song is replaced.
        DocumentId Id() const noexcept { return m_id; }

        // Puts another song in: a new DocumentId, new ids for every placement, a clean history and
        // a clean saved state, and a new Version. The old song's journal entries go; Settings
        // entries stay (section 5).
        void Replace(_In_ Sequence song, _In_ std::wstring path, _In_ bool readOnly);

        // Gives an id to each placement in the song that doesn't have one, and returns how many
        // did. An edit that adds placements calls this before it keeps the tracks' after-state for
        // undo (MainWindow::TracksChange).
        size_t AssignNewPlacementIds() noexcept;

        PlacementIdSource& PlacementIds() noexcept { return m_placementIds; }

        // Why the last edit was refused, once: it's cleared when it's taken. An edit is refused
        // when it would leave a placement without an id, or two with the same one (section 4.2).
        // The song was already put back as it was, and nothing was recorded for undo.
        std::optional<PlacementIdCheck> TakeRefusal() noexcept;

        // What a refused edit reports, with the details for the log.
        static CommandResult RefusalResult(_In_ PlacementIdCheck const& check);

        // ---------------------------------------------------------------- saving (section 6.8)

        // Whether a save has to ask where to write. A song from a newer version always asks, so
        // the file it came from isn't overwritten without the person choosing to.
        bool SaveAsksForName(_In_ bool chooseName) const noexcept;

        // Whether AutoSave may write the song now. Only a song that already has a file, has
        // changes, and isn't from a newer version, while the window isn't closing.
        bool SavesByItself(_In_ bool closing, _In_ bool autoSaveOn) const noexcept;

        // Whether an edit starts the AutoSave countdown again.
        bool AutosaveWaits() const noexcept;

        // No result means the queued request still needs its own write. Save As is never
        // satisfied by another write; a plain save is only satisfied for this unchanged song.
        std::optional<CommandResult> PendingSaveResult(
            _In_ DocumentId pendingDocument,
            _In_ DocumentId writtenDocument,
            _In_ bool saved,
            _In_ bool chooseName,
            _In_ bool closing,
            _In_ bool closeRequested) const;

    private:
        bool CheckCommit(_In_ std::vector<std::unique_ptr<SequenceChange>> const& changes);

        DocumentIdSource m_documentIds{};
        DocumentId m_id{ NoDocument };
        PlacementIdSource m_placementIds{};
        std::optional<PlacementIdCheck> m_refusal{};
    };
}
