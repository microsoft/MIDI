// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "SequenceMerge.h"
#include "StatusHints.h"

namespace winrt::midisequencer::implementation
{
    using seq::status::Gesture;
    using seq::status::Hints;

    namespace
    {
        bool HasArrangementKeys(_In_ seq::status::Context const& context, _In_ xaml::UIElement const& target)
        {
            if (!target || !context.Element) { return false; }
            auto const root = context.Element.XamlRoot();
            return root && target.XamlRoot() == root && input::FocusManager::GetFocusedElement(root) == target;
        }
    }

    void MainWindow::BindArrangementStatusHints()
    {
        for (auto const kind : { ArrangeCanvas::Ruler, ArrangeCanvas::PinnedLanes, ArrangeCanvas::ScrollLanes, ArrangeCanvas::PinnedLauncher, ArrangeCanvas::ScrollLauncher })
        {
            AttachArrangeStatusHints(ArrangeCanvasSlot(kind), kind);
        }
    }

    _Use_decl_annotations_
    void MainWindow::AttachArrangeStatusHints(xaml::UIElement const& element, ArrangeCanvas kind)
    {
        AttachStatusHints(element, [weak = get_weak(), kind](auto const& context)
        {
            auto window = weak.get();
            if (!window) { return Hints{}; }
            if (kind == ArrangeCanvas::Ruler) { return window->RulerStatusHints(context); }
            auto const pinned = kind == ArrangeCanvas::PinnedLanes || kind == ArrangeCanvas::PinnedLauncher;
            if (kind == ArrangeCanvas::PinnedLanes || kind == ArrangeCanvas::ScrollLanes) { return window->LaneStatusHints(pinned, context); }
            return window->LauncherStatusHints(pinned, context);
        });
    }

    _Use_decl_annotations_
    Hints MainWindow::LaneStatusHints(bool pinned, seq::status::Context const& context)
    {
        auto const hit = HitTestLane(pinned, context.Position);
        if (!hit.Row) { return {}; }
        auto const& row = *hit.Row;
        auto const top = static_cast<float>(row.Top - (pinned ? 0.0 : m_scrollY));
        auto const drag = context.Alt ? L"ActionHintAltDrag" : L"ActionHintDrag";
        Hints hints;
        if (row.Kind == seq::ArrangeRowKind::Lane)
        {
            auto const track = seq::FindTrack(m_doc, row.TrackId);
            auto const lane = track ? seq::FindLane(track->Lanes, row.LaneId) : nullptr;
            if (!lane) { return {}; }
            auto const point = HitTestLanePoint(*lane, top, static_cast<float>(row.Height), context.Position);
            hints.push_back(Gesture(context.Control ? L"ActionHintCtrlDrag" : context.Shift ? L"ActionHintShiftDrag" : drag,
                context.Control ? L"ActionHintDrawPoints" : point == SIZE_MAX ? L"ActionHintAddPoint" : context.Shift ? L"ActionHintMovePointInTime" : L"ActionHintMovePoint"));
        }
        else if (row.Kind == seq::ArrangeRowKind::Harmony)
        {
            if (!m_doc.Harmony) { return {}; }
            auto const harmony = HitTestHarmony(row, top, context.Position);
            if (!harmony.KeyBand && (context.Control || context.Shift))
            {
                hints.push_back(Gesture(context.Control ? L"ActionHintCtrlClick" : L"ActionHintShiftClick", L"ActionHintSelectChords"));
            }
            else if (harmony.Index != SIZE_MAX)
            {
                hints.push_back(Gesture(drag, harmony.KeyBand ? L"ActionHintMoveKey" : harmony.OnRightEdge ? L"ActionHintResizeChord" : L"ActionHintMoveChord"));
            }
            else if (!harmony.KeyBand)
            {
                if (harmony.OnAddChord && !context.Alt)
                {
                    hints.push_back(Gesture(L"ActionHintClick", L"MenuAddChord"));
                }
                hints.push_back(Gesture(L"ActionHintDrag", L"ActionHintBoxChords"));
            }
            if (!harmony.OnAddChord)
            {
                hints.push_back(Gesture(L"ActionHintDoubleClick", harmony.KeyBand ? L"ActionHintEditKey" : L"ActionHintEditChord"));
            }
        }
        else if (row.Kind == seq::ArrangeRowKind::Meter)
        {
            auto const meter = HitTestMeter(context.Position);
            if (meter != SIZE_MAX && meter > 0) { hints.push_back(Gesture(L"ActionHintDrag", L"ActionHintMoveMeter")); }
            hints.push_back(Gesture(L"ActionHintDoubleClick", L"ActionHintEditMeter"));
        }
        else if (!hit.OnBackButton && HitTestTag(row, top, context.Position).Valid())
        {
            hints.push_back(Gesture(drag, L"ActionHintMoveTag"));
            hints.push_back(Gesture(L"ActionHintDoubleClick", L"ActionHintRenameTag"));
        }
        else if (row.Kind == seq::ArrangeRowKind::Tempo)
        {
            if (context.Position.Y < top + seq::TempoTagBandHeight) { hints.push_back(Gesture(L"ActionHintDoubleClick", L"ActionHintAddTag")); }
            else
            {
                auto const point = HitTestTempoPoint(top, static_cast<float>(row.Height), context.Position);
                hints.push_back(Gesture(drag, point == SIZE_MAX ? L"ActionHintAddTempoPoint" : L"ActionHintMoveTempoPoint"));
            }
        }
        else if (hit.OnBackButton)
        {
            if (m_engine) { hints.push_back(Gesture(L"ActionHintClick", L"ActionHintReturnToTimeline")); }
        }
        else if (row.Kind == seq::ArrangeRowKind::Lyrics)
        {
            hints.push_back(Gesture(L"ActionHintDoubleClick", L"ActionHintEditLyrics"));
        }
        else if (m_razor)
        {
            auto const track = seq::FindTrack(m_doc, row.TrackId);
            if (track && hit.Placement < track->Timeline.size())
            {
                auto const& placed = track->Timeline[hit.Placement];
                auto const at = seq::SnapTick(hit.Tick, std::max<int64_t>(1, SnapGrid()));
                if (at > placed.Tick && at < placed.Tick + seq::PlacementLength(m_doc, placed))
                {
                    hints.push_back(Gesture(L"ActionHintClick", L"ActionHintSplitClip"));
                }
            }
        }
        else if (hit.Placement != SIZE_MAX)
        {
            auto const press = seq::SelectionForClipPress(context.Control, context.Shift,
                row.Kind == seq::ArrangeRowKind::Track, hit.Placement, m_selectedPlacement);
            if (press.Pick || press.Range)
            {
                hints.push_back(Gesture(context.Control ? L"ActionHintCtrlClick" : L"ActionHintShiftClick", L"ActionHintSelectClips"));
            }
            else { hints.push_back(Gesture(L"ActionHintClick", L"ActionHintOpenClip")); }
            auto const resizing = hit.OnRightEdge && !press.Keep();
            hints.push_back(Gesture(context.Control ? L"ActionHintCtrlDrag" : context.Shift ? L"ActionHintShiftDrag" : drag,
                resizing ? L"ActionHintResizeClip" : context.Control ? L"ActionHintCopyClip" : context.Shift ? L"ActionHintMoveClipInTrack" : L"ActionHintMoveClip"));
        }
        else if (row.Kind == seq::ArrangeRowKind::Track || row.Kind == seq::ArrangeRowKind::Folder)
        {
            hints.push_back(Gesture(L"ActionHintDrag", L"ActionHintBoxClips"));
            auto const track = seq::FindTrack(m_doc, row.TrackId);
            if (track && !track->IsFolder) { hints.push_back(Gesture(L"ActionHintDoubleClick", L"ActionHintCreateClip")); }
        }
        hints.push_back(Gesture(L"ActionHintRightClick", L"ActionHintOpenMenu"));
        if (HasArrangementKeys(context, m_scrollLaneCanvas) && hit.Placement != SIZE_MAX && m_selectedTrackId == row.TrackId && m_selectedPlacement == hit.Placement)
        {
            hints.push_back({ L"edit.copy" });
            hints.push_back({ L"edit.delete" });
        }
        return hints;
    }

    _Use_decl_annotations_
    Hints MainWindow::LauncherStatusHints(bool pinned, seq::status::Context const& context)
    {
        auto const hit = HitTestSlot(pinned, context.Position);
        if (!hit) { return {}; }
        auto const& [trackId, scene] = *hit;
        auto const track = seq::FindTrack(m_doc, trackId);
        if (!track) { return {}; }
        Hints hints;
        if (m_slotTake && m_slotTake->TrackId == trackId && m_slotTake->Scene == scene)
        {
            if (std::chrono::steady_clock::now() - m_slotTake->StartedAt > std::chrono::milliseconds(::GetDoubleClickTime()))
            {
                hints.push_back(Gesture(L"ActionHintClick", L"ActionHintFinishTake"));
            }
        }
        else if (scene >= track->Slots.size() || track->Slots[scene].empty())
        {
            if (!track->IsFolder)
            {
                if (m_armed.contains(trackId)) { hints.push_back(Gesture(L"ActionHintClick", L"ActionHintRecordSlot")); }
                else { hints.push_back(Gesture(L"ActionHintDoubleClick", L"ActionHintCreateClip")); }
            }
        }
        else if (IsSlotLaunchHit(scene, context.Position)) { hints.push_back(Gesture(L"ActionHintClick", L"ActionHintLaunchClip")); }
        else
        {
            hints.push_back(Gesture(L"ActionHintClick", L"ActionHintOpenClip"));
            hints.push_back(Gesture(context.Control ? L"ActionHintCtrlDrag" : L"ActionHintDrag", context.Control ? L"ActionHintCopyClip" : L"ActionHintMoveClip"));
        }
        hints.push_back(Gesture(L"ActionHintRightClick", L"ActionHintOpenMenu"));
        if (HasArrangementKeys(context, m_scrollLauncherCanvas) && m_selectedSlotTrackId == trackId && m_selectedSlot == scene)
        {
            hints.push_back({ L"edit.copy" });
            hints.push_back({ L"edit.delete" });
        }
        return hints;
    }

    _Use_decl_annotations_
    Hints MainWindow::RulerStatusHints(seq::status::Context const& context)
    {
        if (context.Control) { return { Gesture(L"ActionHintCtrlDrag", L"ActionHintPreviewSong") }; }
        auto const loop = HitTestLoop(context.Position);
        if (loop != LoopGrab::None)
        {
            return { Gesture(L"ActionHintDrag", loop == LoopGrab::Whole ? L"ActionHintMoveLoop" : L"ActionHintResizeLoop") };
        }
        if (HitTestPlayheadHandle(context.Position)) { return { Gesture(context.Alt ? L"ActionHintAltDrag" : L"ActionHintDrag", L"ActionHintMovePlayhead") }; }
        return { Gesture(L"ActionHintClick", L"ActionHintMovePlayhead"), Gesture(L"ActionHintDrag", L"ActionHintSetLoop") };
    }
}
