// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"
#include "StringResources.h"

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    void ClipEditorController::SaveClipEditorView(bool afterReconcile)
    {
        auto const& tabs = App().m_clipEditors;
        if (m_owner && (m_retired || !(afterReconcile ? tabs.FindInstance(m_target) : tabs.FindTarget(m_target)))) { return; }
        if (!m_owner && std::any_of(App().m_editorPanes.begin(), App().m_editorPanes.end(), [&](auto const& pane)
        {
            return pane->ClipId() == ClipId() && !pane->m_retired && App().m_clipEditors.FindTarget(pane->m_target);
        })) { return; }
        if (!m_owner && std::any_of(App().m_replacingClipEditorPanes.begin(), App().m_replacingClipEditorPanes.end(), [&](auto const& next)
        {
            return next.Context.ClipId == ClipId() && tabs.FindInstance(next);
        })) { return; }
        auto tab = App().m_clipEditors.Find(App().m_document.Id(), ClipId());
        auto clip = seq::FindClip(App().m_doc, ClipId());
        if (!tab || !clip) { return; }
        if (afterReconcile)
        {
            // The edit may have moved the clip in memory. Scroll and lane getters use these pointers.
            m_pattern.SetClip(clip, {});
            m_clipLanes.SetClip(clip->Kind == seq::ClipKind::Notes ? clip : nullptr, {});
        }
        auto& view = tab->View;

        if (clip->Kind == seq::ClipKind::Notes)
        {
            view.NotesTool = m_roll.Tool();
            view.Notes = m_roll.Selection();
            if (m_editorCanvas && m_editorCanvas.ActualHeight() > 1)
            {
                view.Span = m_roll.Span();
                view.Rows = m_roll.Rows();
            }
            auto const lane = m_clipLanes.HasSelection() ? m_clipLanes.SelectedLane() : m_clipLanes.CurrentLane();
            view.Point.reset();
            view.AutomationLaneId.clear();
            view.LaneKeyboardFocus = m_clipLanes.HasKeyboardFocus();
            if (lane < clip->Lanes.size())
            {
                auto const& selected = clip->Lanes[lane];
                view.AutomationLaneId = selected.Id;
                if (m_clipLanes.HasSelection() && m_clipLanes.SelectedPoint() < selected.Points.size())
                {
                    view.Point = selected.Points[m_clipLanes.SelectedPoint()];
                }
            }
        }
        else if (clip->Pattern)
        {
            view.StepsTool = m_pattern.Tool();
            view.NextNote = m_pattern.NextNote();
            view.PatternX = m_pattern.Across().Value;
            view.PatternY = m_pattern.Down().Value;
            view.PatternPicked = seq::PatternPick::None;
            view.PatternLaneId.clear();

            // Only one kind of lane has a selection at a time. The indexes are read without the
            // editor's clip pointer, which a song edit can leave behind.
            auto const lane = m_pattern.SelectedLane();
            auto const eventLane = m_pattern.SelectedEventLane();
            if (lane < clip->Pattern->Lanes.size())
            {
                view.PatternPicked = seq::PatternPick::NoteLane;
                view.PatternLaneId = clip->Pattern->Lanes[lane].Id;
                view.Step = m_pattern.SelectedStep();
            }
            else if (eventLane < clip->Pattern->EventLanes.size())
            {
                view.PatternPicked = seq::PatternPick::EventLane;
                view.PatternLaneId = clip->Pattern->EventLanes[eventLane].Id;
                view.Step = m_pattern.SelectedEventStep();
            }
            view.StepPickedByKeys = m_patternStepByKeys;
        }
        else if (clip->Generator)
        {
            view.Ring = m_selectedRing;
            view.GeneratorPass = m_pickedPass;
            view.Strum = { m_strumPanel.LaneStep, m_strumPanel.Paint, m_strumPanel.PatternAsText };
            view.Block = { m_blockPanel.LaneStep, m_blockPanel.Paint, m_blockPanel.PatternAsText };
        }
    }

    void ClipEditorController::RestoreClipEditorView()
    {
        auto tab = App().m_clipEditors.Find(App().m_document.Id(), ClipId());
        if (!tab) { return; }

        // RefreshEditor builds the generator's cards, so restore their choices before it runs.
        auto view = tab->View;
        m_selectedRing = view.Ring;
        m_pickedPassClip = ClipId();
        m_pickedPass = view.GeneratorPass;
        m_strumPanel = { view.Strum.Step, view.Strum.Paint, view.Strum.AsText };
        m_blockPanel = { view.Block.Step, view.Block.Paint, view.Block.AsText };
        m_patternStepByKeys = false;
        RefreshEditor();

        auto clip = seq::FindClip(App().m_doc, ClipId());
        if (!clip) { return; }
        if (clip->Kind == seq::ClipKind::Notes)
        {
            UseRollTool(view.NotesTool);
            seq::KeepExistingEditorNotes(view.Notes, clip->Notes);
            m_roll.SetSelection(std::move(view.Notes));
            m_clipLanes.ClearSelection();
            auto const lane = std::find_if(clip->Lanes.begin(), clip->Lanes.end(),
                [&](auto const& item) { return item.Id == view.AutomationLaneId; });
            if (lane != clip->Lanes.end())
            {
                auto const index = static_cast<size_t>(lane - clip->Lanes.begin());
                m_clipLanes.SetCurrentLane(index);
                if (view.Point)
                {
                    auto const point = std::find(lane->Points.begin(), lane->Points.end(), *view.Point);
                    if (point != lane->Points.end()) { m_clipLanes.Select(index, static_cast<size_t>(point - lane->Points.begin())); }
                }
            }
            if (!view.LaneKeyboardFocus) { m_clipLanes.HideKeyboardFocus(); }

            if (view.Span && m_editorCanvas && m_editorCanvas.ActualHeight() > 1)
            {
                auto const width = static_cast<float>(m_editorCanvas.ActualWidth());
                auto const height = NotesEditorRollHeight();
                m_roll.SetSpan(*view.Span, width, height);
                m_roll.SetRows(view.Rows, width, height);
            }
            else
            {
                OpenRollView();
            }
            UpdateNoteInspector();
        }
        else if (clip->Pattern)
        {
            UsePatternTool(view.StepsTool);
            m_pattern.ClearSelection();

            // A note lane's step or an event lane's, found again by its lane's id, with the arrow
            // keys' hold on Space that went with it.
            auto const picked = seq::FindSavedPatternPick(*clip->Pattern, view);
            if (picked.Kind == seq::PatternPick::NoteLane)
            {
                m_pattern.Select(picked.Lane, picked.Step);
                m_patternStepByKeys = view.StepPickedByKeys;
            }
            else if (picked.Kind == seq::PatternPick::EventLane)
            {
                m_pattern.SelectEvent(picked.Lane, picked.Step);
                m_patternStepByKeys = view.StepPickedByKeys;
            }
            m_pattern.SetNextNote(view.NextNote);
            m_pattern.ScrollTo(view.PatternX, view.PatternY);
            UpdatePatternInspector();
        }
        InvalidateEditor();
    }

    _Use_decl_annotations_
    void MainWindow::ActivateClipEditor(std::wstring const& clipId)
    {
        auto const tab = m_clipEditors.Find(m_document.Id(), clipId);
        if (tab)
        {
            auto const context = tab->Context;
            OpenClipInEditor(context.ClipId, context.TrackId, context.Placement);
        }
    }

    void MainWindow::ReconcileClipEditors()
    {
        auto const changes = m_clipEditors.Reconcile(m_document.Id(), m_doc);
        if (auto tab = m_clipEditors.Find(m_document.Id(), m_editorClipId))
        {
            m_editorTrackId = tab->Context.TrackId;
        }
        ReconcileClipEditorPanes();
        if (!changes.LostPlacement.empty())
        {
            ShowMessage(::midisequencer::resources::GetString(L"ClipEditorPlaybackContextLost"));
        }
    }

    void MainWindow::ReconcileClipEditorPanes()
    {
        // The tab has already changed. Never finish an old gesture or draft on its replacement.
        auto const panes = m_editorPanes;
        for (auto const& pane : panes)
        {
            if (pane->m_retired) { continue; }
            auto const update = m_clipEditors.ReconciledPane(pane->m_target);
            if (!update.Retire) { continue; }
            if (update.Replacement)
            {
                try { pane->SaveClipEditorView(true); }
                MIDIAPP_CATCH_AND_LOG(L"Unable to save the view of a moved clip editor.")
            }
            auto const content = pane->Root();
            RetireClipEditorPane(content);

            // Until the shell installs the replacement, the view saved above belongs to it. A nested
            // navigation must not save the legacy widgets over it.
            auto guarded = false;
            if (update.Replacement)
            {
                try { m_replacingClipEditorPanes.push_back(*update.Replacement); guarded = true; }
                MIDIAPP_CATCH_AND_LOG(L"Unable to keep the view of a moved clip editor for its replacement.")
            }
            auto const unguard = wil::scope_exit([&]() noexcept { if (guarded) { m_replacingClipEditorPanes.pop_back(); } });
            try
            {
                auto const notify = m_reconcileClipEditorPane;
                if (!notify) { winrt::throw_hresult(E_UNEXPECTED); }
                notify(content, pane->m_target, update.Replacement);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to update the shell after a clip editor target changed.")
        }
    }

    void MainWindow::ResetClipEditors()
    {
        auto panes = std::move(m_editorPanes);
        m_editorPanes.clear();
        for (auto const& pane : panes) { pane->Retire(); }
        if (m_generatorTextTimer) { m_generatorTextTimer.Stop(); }
        m_generatorTextTimer = nullptr;
        m_generatorTextPending.reset();
        m_generatorTextClip.clear();
        m_clipEditors.Reset(seq::NoDocument);
    }

    std::function<void(std::function<void(ClipEditorController&)>)> ClipEditorController::DeferClipEditorAction()
    {
        auto target = App().m_clipEditors.Capture(App().m_document.Id(), ClipId());
        return [weak = WeakEditor(), target = std::move(target), batch = std::make_shared<seq::ClipEditorEditBatch>()](std::function<void(ClipEditorController&)> action)
        {
            auto window = weak.get();
            if (!window || window->App().m_closing) { return; }
            auto const queued = window->QueueEditorEdit(
                [weak, target, batch, version = window->App().m_version, action = std::move(action)]()
                {
                    try
                    {
                        auto current = weak.get();
                        if (!current || current->App().m_closing) { return; }
                        auto why = current->App().m_clipEditors.Check(target, current->App().m_document.Id(), current->ClipId());
                        if (why == seq::StaleReason::None && !batch->CanApply(version, current->App().m_version)) { why = seq::StaleReason::VersionChanged; }
                        if (why != seq::StaleReason::None)
                        {
                            MIDIAPP_LOG_INFO(seq::DescribeForLog(L"clip.edit", seq::CommandStale(why)).c_str());
                            return;
                        }
                        action(*current);
                        *batch = { version, current->App().m_version };
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to apply a queued clip edit.")
                });
            if (!queued) { MIDIAPP_LOG_WARNING(L"The dispatcher refused a queued clip edit."); }
        };
    }

    _Use_decl_annotations_
    std::function<void(std::function<void(seq::PatternSettings&)>)> ClipEditorController::DeferredPatternChange(std::wstring name)
    {
        return [defer = DeferClipEditorAction(), name = std::move(name)](std::function<void(seq::PatternSettings&)> change)
        {
            defer([name, change = std::move(change)](ClipEditorController& window) { window.EditPattern(name, change); });
        };
    }

    _Use_decl_annotations_
    std::function<bool()> ClipEditorController::CheckClipEditorDialog(bool checkNotes, std::shared_ptr<seq::ClipEditorInteraction> interaction)
    {
        auto const root = Widgets().EditorPanel.XamlRoot();
        seq::CommandContext host{};
        host.ShellTarget = App().m_shellCommandTargets.Capture(root);
        if (!interaction) { interaction = std::make_shared<seq::ClipEditorInteraction>(App().m_version); }
        return [weak = WeakEditor(), root = winrt::make_weak(root), host = std::move(host),
            target = App().m_clipEditors.Capture(App().m_document.Id(), ClipId()), interaction = std::move(interaction), checkNotes,
            notes = checkNotes ? m_roll.Selection() : std::vector<seq::Note>{}]()
        {
            auto window = weak.get();
            if (!window || window->App().m_closing) { return false; }
            auto why = window->App().m_clipEditors.Check(target, window->App().m_document.Id(), window->ClipId());
            if (why == seq::StaleReason::None && !window->App().IsShellCommandTargetCurrent(host, root.get())) { why = seq::StaleReason::ObjectGone; }
            why = interaction->Check(why, window->App().m_version);
            if (why == seq::StaleReason::None && checkNotes && notes != window->m_roll.Selection())
            {
                why = seq::StaleReason::VersionChanged;
            }
            if (why == seq::StaleReason::None) { return true; }
            auto const result = seq::CommandStale(why);
            MIDIAPP_LOG_INFO(seq::DescribeForLog(L"clip.edit", result).c_str());
            window->App().ShowMessage(::midisequencer::resources::GetString(result.MessageKey));
            return false;
        };
    }
}
