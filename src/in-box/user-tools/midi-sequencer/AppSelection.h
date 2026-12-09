// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// What's selected in the open song, and which clip the editor shows and on which track
// (contracts.md sections 4.1 and 4.3). The window owns one of these, not a pane, so the selection
// is still there when a pane is hidden, moved or made again.
//
// The selected placements are still kept by their index on a track, because that's how the
// timeline, the keyboard and the inspector find them today. Placement ids carry the selection over
// the times an index can't: undo and redo (Remember, then Resolve), and a move to another track
// while the clip is open in the editor (FollowEditor). Free of pch.h and XAML, so the unit tests use
// the same code.

#include <sal.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "AppCommand.h"
#include "ClipSelection.h"
#include "PlacementIdentity.h"
#include "SequenceModel.h"

namespace midisequencer
{
    // The selected placements by id, the main one first, and the song they're in.
    struct RememberedSelection
    {
        DocumentId Document{ NoDocument };
        std::vector<PlacementId> Placements{};

        bool IsEmpty() const noexcept { return Placements.empty(); }
    };

    // Where remembered placements are now.
    struct RestoredSelection
    {
        // The main one: the one remembered first that's still there.
        std::optional<ClipRef> Main{};

        // All that are still there, the main one first.
        std::vector<ClipRef> Clips{};

        // How many aren't there any more.
        size_t Dropped{ 0 };
    };

    struct SelectionBeforeEdit;

    class AppSelection
    {
    public:
        // The selected track, and the selected placement on it (SIZE_MAX for none). The inspector
        // and the editor follow this one.
        std::wstring TrackId{};
        size_t Placement{ SIZE_MAX };

        // Every selected track, TrackId among them, and where Shift+click runs from.
        std::vector<std::wstring> TrackIds{};
        std::wstring AnchorTrackId{};

        // The other placements picked with Ctrl or Shift, while the one they were picked with
        // (MoreTrackId, MoreAnchor) is still the selected one.
        std::vector<ClipRef> More{};
        size_t MoreAnchor{ SIZE_MAX };
        std::wstring MoreTrackId{};

        // The selected slot in the launcher.
        std::wstring SlotTrackId{};
        size_t Slot{ SIZE_MAX };

        // The clip open in the editor, and the track it plays on. CloseEditor clears these.
        std::wstring EditorClipId{};
        std::wstring EditorTrackId{};

        // For a song switch: nothing from the old song stays selected. The editor is left to
        // CloseEditor and OpenFirstClipInEditor.
        void Clear() noexcept;

        // The selected placements, the main one first. Nothing when the main one isn't there; the
        // others only while they were picked with it.
        std::vector<ClipRef> Clips(_In_ Sequence const& sequence) const;

        // The selection as a command reads it (contracts.md section 4.1).
        SelectionSnapshot Snapshot(_In_ DocumentId document, _In_ Sequence const& sequence) const;

        // The selected placements by id, to find them again after the song changes under them.
        RememberedSelection Remember(_In_ DocumentId document, _In_ Sequence const& sequence) const;

        // Where remembered placements are now. A different song keeps none of them.
        static RestoredSelection Resolve(_In_ RememberedSelection const& remembered, _In_ DocumentId document, _In_ Sequence const& sequence);

        // The ids of the editor's clip's placements on the editor's track.
        std::vector<PlacementId> EditorPlacementIds(_In_ std::vector<Track> const& tracks) const;

        // After an edit: when none of the editor's clip's placements is on its track any more, but
        // one that was there (was, from EditorPlacementIds before the edit) is on another track,
        // the editor follows it there. Returns whether it did.
        bool FollowEditor(_In_ std::vector<Track> const& tracks, _In_ std::vector<PlacementId> const& was);

        SelectionBeforeEdit CaptureBeforeEdit(_In_ DocumentId document, _In_ std::vector<Track> const& tracks) const;
        void RestoreBeforeEdit(_In_ SelectionBeforeEdit const& before, _In_ DocumentId document, _In_ Sequence const& sequence);
    };

    struct SelectionBeforeEdit
    {
        DocumentId Document{ NoDocument };
        AppSelection Values{};
        PlacementId Primary{ NoPlacementId };
        std::vector<PlacementId> Additional{};
        PlacementId EditorPlacement{ NoPlacementId };
        std::vector<Note> EditorNotes{};
    };
}
