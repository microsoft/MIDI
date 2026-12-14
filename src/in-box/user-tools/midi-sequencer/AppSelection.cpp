// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppSelection.h"

#include <algorithm>

namespace midisequencer
{
    namespace
    {
        Track const* FindTrackIn(_In_ std::vector<Track> const& tracks, _In_ std::wstring_view id) noexcept
        {
            for (auto const& track : tracks)
            {
                if (track.Id == id)
                {
                    return &track;
                }

                if (auto const* child = FindTrackIn(track.Children, id); child != nullptr)
                {
                    return child;
                }
            }

            return nullptr;
        }

        bool HasPlacementOf(_In_ std::vector<Track> const& tracks, _In_ std::wstring_view trackId, _In_ std::wstring_view clipId) noexcept
        {
            auto const* track = FindTrackIn(tracks, trackId);

            return track != nullptr && std::any_of(track->Timeline.begin(), track->Timeline.end(),
                [clipId](Placement const& placement) { return placement.ClipId == clipId; });
        }
    }

    void AppSelection::Clear() noexcept
    {
        TrackId.clear();
        Placement = SIZE_MAX;
        TrackIds.clear();
        AnchorTrackId.clear();
        More.clear();
        MoreAnchor = SIZE_MAX;
        MoreTrackId.clear();
        SlotTrackId.clear();
        Slot = SIZE_MAX;
    }

    _Use_decl_annotations_
    std::vector<ClipRef> AppSelection::Clips(Sequence const& sequence) const
    {
        std::vector<ClipRef> selected{};
        ClipRef const primary{ TrackId, Placement };

        if (Placement == SIZE_MAX || !IsValidClipRef(sequence, primary))
        {
            return selected;
        }

        selected.push_back(primary);

        // Only while the clip they were picked with is still the selected one.
        if (MoreAnchor != Placement || MoreTrackId != TrackId)
        {
            return selected;
        }

        for (auto const& more : More)
        {
            if (IsValidClipRef(sequence, more) && std::find(selected.begin(), selected.end(), more) == selected.end())
            {
                selected.push_back(more);
            }
        }

        return selected;
    }

    _Use_decl_annotations_
    SelectionSnapshot AppSelection::Snapshot(DocumentId document, Sequence const& sequence) const
    {
        SelectionSnapshot snapshot{};
        snapshot.TrackIds = TrackIds;
        snapshot.AnchorTrackId = AnchorTrackId;

        for (auto const id : Remember(document, sequence).Placements)
        {
            snapshot.Placements.push_back(PlacementRef{ document, id });
        }

        return snapshot;
    }

    _Use_decl_annotations_
    RememberedSelection AppSelection::Remember(DocumentId document, Sequence const& sequence) const
    {
        RememberedSelection remembered{};
        remembered.Document = document;

        for (auto const& clip : Clips(sequence))
        {
            if (auto const id = PlacementIdAt(sequence, clip.TrackId, clip.Placement); id != NoPlacementId)
            {
                remembered.Placements.push_back(id);
            }
        }

        return remembered;
    }

    _Use_decl_annotations_
    RestoredSelection AppSelection::Resolve(RememberedSelection const& remembered, DocumentId document, Sequence const& sequence)
    {
        RestoredSelection restored{};

        if (remembered.Document != document || document == NoDocument)
        {
            restored.Dropped = remembered.Placements.size();
            return restored;
        }

        for (auto const id : remembered.Placements)
        {
            auto const where = id == NoPlacementId ? std::nullopt : FindPlacementById(sequence.Tracks, id);

            if (!where)
            {
                ++restored.Dropped;
                continue;
            }

            ClipRef ref{ where->TrackId, where->Index };

            if (std::find(restored.Clips.begin(), restored.Clips.end(), ref) == restored.Clips.end())
            {
                restored.Clips.push_back(std::move(ref));
            }
        }

        if (!restored.Clips.empty())
        {
            restored.Main = restored.Clips.front();
        }

        return restored;
    }

    _Use_decl_annotations_
    std::vector<PlacementId> AppSelection::EditorPlacementIds(std::vector<Track> const& tracks) const
    {
        std::vector<PlacementId> ids{};

        if (EditorClipId.empty() || EditorTrackId.empty())
        {
            return ids;
        }

        if (auto const* track = FindTrackIn(tracks, EditorTrackId); track != nullptr)
        {
            for (auto const& placement : track->Timeline)
            {
                if (placement.ClipId == EditorClipId && placement.RuntimeId != NoPlacementId)
                {
                    ids.push_back(placement.RuntimeId);
                }
            }
        }

        return ids;
    }

    _Use_decl_annotations_
    bool AppSelection::FollowEditor(std::vector<Track> const& tracks, std::vector<PlacementId> const& was)
    {
        // While the clip still plays on the editor's track, the editor stays there, as it always has.
        if (EditorClipId.empty() || was.empty() || HasPlacementOf(tracks, EditorTrackId, EditorClipId))
        {
            return false;
        }

        for (auto const id : was)
        {
            auto const where = FindPlacementById(tracks, id);

            if (!where || where->TrackId == EditorTrackId)
            {
                continue;
            }

            auto const* track = FindTrackIn(tracks, where->TrackId);

            if (track != nullptr && where->Index < track->Timeline.size() && track->Timeline[where->Index].ClipId == EditorClipId)
            {
                EditorTrackId = where->TrackId;
                return true;
            }
        }

        return false;
    }

    _Use_decl_annotations_
    SelectionBeforeEdit AppSelection::CaptureBeforeEdit(DocumentId document, std::vector<Track> const& tracks) const
    {
        SelectionBeforeEdit before{ .Document = document, .Values = *this };
        auto const idAt = [&tracks](std::wstring_view trackId, size_t index)
        {
            auto const track = FindTrackIn(tracks, trackId);
            return track != nullptr && index < track->Timeline.size() ? track->Timeline[index].RuntimeId : NoPlacementId;
        };

        before.Primary = idAt(TrackId, Placement);

        if (MoreAnchor == Placement && MoreTrackId == TrackId)
        {
            for (auto const& ref : More)
            {
                if (auto const id = idAt(ref.TrackId, ref.Placement); id != NoPlacementId)
                {
                    before.Additional.push_back(id);
                }
            }
        }

        if (auto const track = FindTrackIn(tracks, EditorTrackId); track != nullptr)
        {
            for (auto const& placement : track->Timeline)
            {
                if (placement.ClipId == EditorClipId &&
                    (before.EditorPlacement == NoPlacementId || placement.RuntimeId == before.Primary))
                {
                    before.EditorPlacement = placement.RuntimeId;
                }
            }
        }

        return before;
    }

    _Use_decl_annotations_
    void AppSelection::RestoreBeforeEdit(SelectionBeforeEdit const& before, DocumentId document, Sequence const& sequence)
    {
        if (before.Document != document || document == NoDocument)
        {
            return;
        }

        auto restored = before.Values;
        restored.Placement = SIZE_MAX;
        restored.More.clear();
        restored.MoreAnchor = SIZE_MAX;
        restored.MoreTrackId.clear();

        if (auto const main = FindPlacementById(sequence.Tracks, before.Primary); main.has_value())
        {
            restored.TrackId = main->TrackId;
            restored.Placement = main->Index;
            restored.MoreAnchor = main->Index;
            restored.MoreTrackId = main->TrackId;

            for (auto const id : before.Additional)
            {
                if (auto const where = FindPlacementById(sequence.Tracks, id); where.has_value())
                {
                    restored.More.push_back(ClipRef{ where->TrackId, where->Index });
                }
            }
        }

        if (before.EditorPlacement != NoPlacementId)
        {
            auto const where = FindPlacementById(sequence.Tracks, before.EditorPlacement);
            restored.EditorTrackId = where.has_value() ? where->TrackId : std::wstring{};
        }

        if (FindClip(sequence, restored.EditorClipId) == nullptr)
        {
            restored.EditorClipId.clear();
            restored.EditorTrackId.clear();
        }

        *this = std::move(restored);
    }
}
