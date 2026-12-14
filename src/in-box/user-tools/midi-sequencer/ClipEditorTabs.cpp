// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "ClipEditorTabs.h"
#include "SequencePattern.h"
#include "SequencePatternEvents.h"

#include <algorithm>
#include <tuple>
#include <utility>

namespace midisequencer
{
    _Use_decl_annotations_
    Placement const* ClipEditorTab::PlaybackPlacement(Sequence const& song) const noexcept
    {
        if (Context.Placement == NoPlacementId)
        {
            return nullptr;
        }
        auto const track = FindTrack(song, Context.TrackId);
        if (!track || m_placementIndex >= track->Timeline.size())
        {
            return nullptr;
        }
        auto const& placement = track->Timeline[m_placementIndex];
        return placement.RuntimeId == Context.Placement && placement.ClipId == Context.ClipId ? &placement : nullptr;
    }

    _Use_decl_annotations_
    void ClipEditorTabs::Reset(DocumentId document) noexcept
    {
        m_tabs.clear();
        m_document = document;
    }

    _Use_decl_annotations_
    ClipEditorTab* ClipEditorTabs::Find(DocumentId document, std::wstring_view clipId) noexcept
    {
        auto const found = m_tabs.find(clipId);
        return document == m_document && found != m_tabs.end() ? &found->second : nullptr;
    }

    _Use_decl_annotations_
    ClipEditorTab const* ClipEditorTabs::Find(DocumentId document, std::wstring_view clipId) const noexcept
    {
        auto const found = m_tabs.find(clipId);
        return document == m_document && found != m_tabs.end() ? &found->second : nullptr;
    }

    _Use_decl_annotations_
    StaleReason ClipEditorTabs::Open(Sequence const& song, EditorContext requested)
    {
        if (requested.Document != m_document || m_document == NoDocument)
        {
            return StaleReason::DocumentChanged;
        }
        if (requested.ClipId.empty() || !FindClip(song, requested.ClipId))
        {
            return StaleReason::ObjectGone;
        }

        size_t index{ SIZE_MAX };
        if (requested.Placement != NoPlacementId)
        {
            auto const resolved = ResolvePlacement(song, m_document, { m_document, requested.Placement }, requested.TrackId);
            if (!resolved.Resolved())
            {
                return resolved.Problem;
            }
            auto const track = FindTrack(song, resolved.Where.TrackId);
            if (!track || track->Timeline[resolved.Where.Index].ClipId != requested.ClipId)
            {
                return StaleReason::ObjectGone;
            }
            index = resolved.Where.Index;
            requested.TrackId = track->Id;
        }
        else
        {
            // Activating a tab is not a request to change its playback context, even after loss.
            if (auto tab = Find(m_document, requested.ClipId); tab && tab->Context.TrackId == requested.TrackId)
            {
                return StaleReason::None;
            }
            if (auto track = FindTrack(song, requested.TrackId))
            {
                auto const first = std::find_if(track->Timeline.begin(), track->Timeline.end(),
                    [&](auto const& placement) { return placement.ClipId == requested.ClipId; });
                if (first != track->Timeline.end())
                {
                    index = static_cast<size_t>(first - track->Timeline.begin());
                    requested.Placement = first->RuntimeId;
                }
            }
            else if (!requested.TrackId.empty())
            {
                return StaleReason::ObjectGone;
            }
        }

        auto [it, opened] = m_tabs.try_emplace(requested.ClipId);
        auto& tab = it->second;
        if (opened) { tab.m_instance = ++m_lastInstance; }
        tab.Context = std::move(requested);
        tab.m_placementIndex = index;
        tab.PlaybackContextLost = false;
        return StaleReason::None;
    }

    _Use_decl_annotations_
    ClipEditorTarget ClipEditorTabs::Capture(DocumentId document, std::wstring_view clipId) const
    {
        auto tab = Find(document, clipId);
        return tab ? ClipEditorTarget{ tab->Context, tab->m_instance } : ClipEditorTarget{};
    }

    _Use_decl_annotations_
    ClipEditorTab const* ClipEditorTabs::FindInstance(ClipEditorTarget const& target) const noexcept
    {
        auto const tab = Find(target.Context.Document, target.Context.ClipId);
        return tab && tab->m_instance == target.Instance ? tab : nullptr;
    }

    _Use_decl_annotations_
    ClipEditorTab const* ClipEditorTabs::FindTarget(ClipEditorTarget const& target) const noexcept
    {
        auto tab = FindInstance(target);
        return tab && tab->Context == target.Context ? tab : nullptr;
    }

    _Use_decl_annotations_
    ClipEditorPaneUpdate ClipEditorTabs::ReconciledPane(ClipEditorTarget const& oldTarget) const
    {
        auto const tab = FindInstance(oldTarget);
        if (!tab) { return { true, std::nullopt }; }
        if (tab->Context == oldTarget.Context) { return {}; }
        return { true, ClipEditorTarget{ tab->Context, oldTarget.Instance } };
    }

    _Use_decl_annotations_
    StaleReason ClipEditorTabs::Check(ClipEditorTarget const& target, DocumentId document, std::wstring_view activeClip) const noexcept
    {
        if (document != m_document || target.Context.Document != document) { return StaleReason::DocumentChanged; }
        auto tab = FindInstance(target);
        if (!tab || activeClip != target.Context.ClipId) { return StaleReason::ObjectGone; }
        if (tab->Context.Placement != target.Context.Placement)
        {
            return tab->PlaybackContextLost ? StaleReason::ObjectGone : StaleReason::VersionChanged;
        }
        return tab->Context.TrackId == target.Context.TrackId ? StaleReason::None : StaleReason::TrackChanged;
    }

    _Use_decl_annotations_
    bool ClipEditorTabs::Close(DocumentId document, std::wstring_view clipId)
    {
        auto const found = m_tabs.find(clipId);
        if (m_document != document || found == m_tabs.end())
        {
            return false;
        }
        m_tabs.erase(found);
        return true;
    }

    _Use_decl_annotations_
    ClipEditorChanges ClipEditorTabs::Reconcile(DocumentId document, Sequence const& song)
    {
        ClipEditorChanges changes{};
        if (m_document != document)
        {
            return changes;
        }
        for (auto it = m_tabs.begin(); it != m_tabs.end();)
        {
            auto& tab = it->second;
            if (!FindClip(song, tab.Context.ClipId))
            {
                changes.Closed.push_back(it->first);
                it = m_tabs.erase(it);
                continue;
            }
            if (tab.Context.Placement != NoPlacementId && !tab.PlaybackPlacement(song))
            {
                auto const where = ResolvePlacement(song, document, { document, tab.Context.Placement });
                auto const track = where.Resolved() ? FindTrack(song, where.Where.TrackId) : nullptr;
                if (track && track->Timeline[where.Where.Index].ClipId == tab.Context.ClipId)
                {
                    tab.Context.TrackId = track->Id;
                    tab.m_placementIndex = where.Where.Index;
                }
                else
                {
                    changes.LostPlacement.push_back(it->first);
                    tab.PlaybackContextLost = true;
                    tab.Context.Placement = NoPlacementId;
                    tab.m_placementIndex = SIZE_MAX;
                }
            }
            if (!tab.Context.TrackId.empty() && !FindTrack(song, tab.Context.TrackId))
            {
                tab.Context.TrackId.clear();
            }
            ++it;
        }
        return changes;
    }

    _Use_decl_annotations_
    int64_t FirstClipPlacementTick(Sequence const& song, std::wstring_view clipId)
    {
        std::optional<int64_t> first;
        ForEachTrack(song, [&](Track const& track, size_t)
        {
            for (auto const& placement : track.Timeline)
            {
                if (placement.ClipId == clipId && (!first || placement.Tick < *first)) { first = placement.Tick; }
            }
            return true;
        });
        return first.value_or(0);
    }

    _Use_decl_annotations_
    void KeepExistingEditorNotes(std::vector<Note>& selection, std::vector<Note> const& notes)
    {
        if (selection.empty()) { return; }
        auto const key = [](Note const& n)
        {
            return std::tie(n.Tick, n.Length, n.Channel, n.Number, n.Velocity, n.ReleaseVelocity,
                n.AttributeType, n.AttributeData, n.Chance, n.StrumOffset);
        };
        auto const less = [&](Note const& a, Note const& b) { return key(a) < key(b); };
        std::map<Note, size_t, decltype(less)> remaining(less);
        for (auto const& note : selection) { remaining.try_emplace(note, 0); }
        for (auto const& note : notes)
        {
            auto it = remaining.find(note);
            if (it != remaining.end()) { ++it->second; }
        }
        std::erase_if(selection, [&](auto const& note)
        {
            auto& count = remaining.at(note);
            if (!count) { return true; }
            --count;
            return false;
        });
    }

    _Use_decl_annotations_
    PatternViewPick FindSavedPatternPick(PatternSettings const& pattern, ClipEditorView const& view) noexcept
    {
        if (view.PatternLaneId.empty()) { return {}; }
        auto const find = [&view, &pattern](auto const& lanes, PatternPick kind) -> PatternViewPick
        {
            for (size_t index = 0; index < lanes.size(); ++index)
            {
                if (lanes[index].Id == view.PatternLaneId)
                {
                    return view.Step < LaneStepCount(pattern, lanes[index]) ?
                        PatternViewPick{ kind, index, view.Step, view.StepPickedByKeys } : PatternViewPick{};
                }
            }

            return {};
        };

        switch (view.PatternPicked)
        {
        case PatternPick::NoteLane:
            return find(pattern.Lanes, PatternPick::NoteLane);

        case PatternPick::EventLane:
            return find(pattern.EventLanes, PatternPick::EventLane);

        default:
            return {};
        }
    }
}
