// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppDocument.h"

#include <utility>

namespace midisequencer
{
    AppDocument::AppDocument()
    {
        Undo.SetCommitCheck([this](std::vector<std::unique_ptr<SequenceChange>> const& changes) { return CheckCommit(changes); });
    }

    _Use_decl_annotations_
    bool AppDocument::CheckCommit(std::vector<std::unique_ptr<SequenceChange>> const& changes)
    {
        auto check = CheckPlacementIds(Song.Tracks);

        if (check.Passed())
        {
            return true;
        }

        // Refused, so the song goes back to how it was before the edit, the last change first. Ids
        // are never renumbered to let it through (section 4.2).
        m_refusal = std::move(check);

        for (auto change = changes.rbegin(); change != changes.rend(); ++change)
        {
            (*change)->Revert(Song);
        }

        return false;
    }

    _Use_decl_annotations_
    void AppDocument::Replace(Sequence song, std::wstring path, bool readOnly)
    {
        // Ids first, before anything can select a placement or keep it for undo.
        AssignAllPlacementIds(song, m_placementIds);

        m_id = m_documentIds.Next();
        Song = std::move(song);
        Path = std::move(path);
        Dirty = false;
        ReadOnly = readOnly;
        SavedAt.reset();
        Autosaved = false;
        Journal.ForgetSong();
        m_refusal.reset();
        ++Version;
    }

    size_t AppDocument::AssignNewPlacementIds() noexcept
    {
        return midisequencer::AssignNewPlacementIds(Song.Tracks, m_placementIds);
    }

    std::optional<PlacementIdCheck> AppDocument::TakeRefusal() noexcept
    {
        return std::exchange(m_refusal, std::nullopt);
    }

    _Use_decl_annotations_
    CommandResult AppDocument::RefusalResult(PlacementIdCheck const& check)
    {
        std::wstring detail{};

        switch (check.Problem)
        {
        case PlacementIdProblem::Missing:
            detail = L"A placement on track '" + check.TrackId + L"' has no id.";
            break;

        case PlacementIdProblem::Duplicate:
            detail = L"Placement id " + std::to_wstring(check.Id) + L" is used twice, again on track '" + check.TrackId + L"'.";
            break;

        case PlacementIdProblem::None:
        default:
            detail = L"The placement ids were refused.";
            break;
        }

        return CommandFailed(PlacementIdsFailedMessageKey, std::move(detail));
    }

    _Use_decl_annotations_
    bool AppDocument::SaveAsksForName(bool chooseName) const noexcept
    {
        return chooseName || ReadOnly || Path.empty();
    }

    _Use_decl_annotations_
    bool AppDocument::SavesByItself(bool closing, bool autoSaveOn) const noexcept
    {
        return !Path.empty() && Dirty && !ReadOnly && !closing && autoSaveOn;
    }

    bool AppDocument::AutosaveWaits() const noexcept
    {
        return !Path.empty() && !ReadOnly;
    }

    _Use_decl_annotations_
    std::optional<CommandResult> AppDocument::PendingSaveResult(
        DocumentId pendingDocument, DocumentId writtenDocument, bool saved, bool chooseName, bool closing, bool closeRequested) const
    {
        if (closing)
        {
            return CommandCanceled(CanceledReason::Closing);
        }
        if (pendingDocument != Id())
        {
            return CommandStale(StaleReason::DocumentChanged);
        }
        if (saved && writtenDocument == Id() && !Dirty && !chooseName)
        {
            return CommandDone();
        }
        if (closeRequested)
        {
            return CommandCanceled(CanceledReason::Closing);
        }
        return std::nullopt;
    }
}
