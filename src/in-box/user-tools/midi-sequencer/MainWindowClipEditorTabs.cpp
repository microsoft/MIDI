// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "StringResources.h"

namespace winrt::midisequencer::implementation
{
    void MainWindow::SaveClipEditorView()
    {
        auto tab = m_clipEditors.Find(m_document.Id(), m_editorClipId);
        auto clip = seq::FindClip(m_doc, m_editorClipId);
        if (!tab || !clip) { return; }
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
            view.PatternLaneId.clear();
            auto const lane = m_pattern.SelectedLane();
            if (lane < clip->Pattern->Lanes.size())
            {
                view.PatternLaneId = clip->Pattern->Lanes[lane].Id;
                view.Step = m_pattern.SelectedStep();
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

    void MainWindow::RestoreClipEditorView()
    {
        auto tab = m_clipEditors.Find(m_document.Id(), m_editorClipId);
        if (!tab) { return; }

        // RefreshEditor builds the generator's cards, so restore their choices before it runs.
        auto view = tab->View;
        m_selectedRing = view.Ring;
        m_pickedPassClip = m_editorClipId;
        m_pickedPass = view.GeneratorPass;
        m_strumPanel = { view.Strum.Step, view.Strum.Paint, view.Strum.AsText };
        m_blockPanel = { view.Block.Step, view.Block.Paint, view.Block.AsText };
        m_patternStepByKeys = false;
        RefreshEditor();

        auto clip = seq::FindClip(m_doc, m_editorClipId);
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
            auto const& lanes = clip->Pattern->Lanes;
            auto const lane = std::find_if(lanes.begin(), lanes.end(), [&](auto const& item) { return item.Id == view.PatternLaneId; });
            if (lane != lanes.end() && view.Step < seq::LaneStepCount(*clip->Pattern, *lane))
            {
                m_pattern.Select(static_cast<size_t>(lane - lanes.begin()), view.Step);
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
        if (!changes.LostPlacement.empty())
        {
            ShowMessage(::midisequencer::resources::GetString(L"ClipEditorPlaybackContextLost"));
        }
    }

    void MainWindow::ResetClipEditors()
    {
        if (m_generatorTextTimer) { m_generatorTextTimer.Stop(); }
        m_generatorTextTimer = nullptr;
        m_generatorTextPending.reset();
        m_generatorTextClip.clear();
        m_clipEditors.Reset(seq::NoDocument);
    }

    std::function<void(std::function<void(MainWindow&)>)> MainWindow::DeferClipEditorAction()
    {
        auto target = m_clipEditors.Capture(m_document.Id(), m_editorClipId);
        return [weak = get_weak(), target = std::move(target), batch = std::make_shared<seq::ClipEditorEditBatch>()](std::function<void(MainWindow&)> action)
        {
            auto window = weak.get();
            if (!window || window->m_closing) { return; }
            auto const queued = window->DispatcherQueue().TryEnqueue(
                [weak, target, batch, version = window->m_version, action = std::move(action)]()
                {
                    try
                    {
                        auto current = weak.get();
                        if (!current || current->m_closing) { return; }
                        auto why = current->m_clipEditors.Check(target, current->m_document.Id(), current->m_editorClipId);
                        if (why == seq::StaleReason::None && !batch->CanApply(version, current->m_version)) { why = seq::StaleReason::VersionChanged; }
                        if (why != seq::StaleReason::None)
                        {
                            MIDIAPP_LOG_INFO(seq::DescribeForLog(L"clip.edit", seq::CommandStale(why)).c_str());
                            return;
                        }
                        action(*current);
                        *batch = { version, current->m_version };
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to apply a queued clip edit.")
                });
            if (!queued) { MIDIAPP_LOG_WARNING(L"The dispatcher refused a queued clip edit."); }
        };
    }

    _Use_decl_annotations_
    std::function<void(std::function<void(seq::PatternSettings&)>)> MainWindow::DeferredPatternChange(std::wstring name)
    {
        return [defer = DeferClipEditorAction(), name = std::move(name)](std::function<void(seq::PatternSettings&)> change)
        {
            defer([name, change = std::move(change)](MainWindow& window) { window.EditPattern(name, change); });
        };
    }

    _Use_decl_annotations_
    std::function<bool()> MainWindow::CheckClipEditorDialog(bool checkNotes, std::shared_ptr<seq::ClipEditorInteraction> interaction)
    {
        auto const root = EditorPanel().XamlRoot();
        seq::CommandContext host{};
        host.ShellTarget = m_shellCommandTargets.Capture(root);
        if (!interaction) { interaction = std::make_shared<seq::ClipEditorInteraction>(m_version); }
        return [weak = get_weak(), root = winrt::make_weak(root), host = std::move(host),
            target = m_clipEditors.Capture(m_document.Id(), m_editorClipId), interaction = std::move(interaction), checkNotes,
            notes = checkNotes ? m_roll.Selection() : std::vector<seq::Note>{}]()
        {
            auto window = weak.get();
            if (!window || window->m_closing) { return false; }
            auto why = window->m_clipEditors.Check(target, window->m_document.Id(), window->m_editorClipId);
            if (why == seq::StaleReason::None && !window->IsShellCommandTargetCurrent(host, root.get())) { why = seq::StaleReason::ObjectGone; }
            why = interaction->Check(why, window->m_version);
            if (why == seq::StaleReason::None && checkNotes && notes != window->m_roll.Selection())
            {
                why = seq::StaleReason::VersionChanged;
            }
            if (why == seq::StaleReason::None) { return true; }
            auto const result = seq::CommandStale(why);
            MIDIAPP_LOG_INFO(seq::DescribeForLog(L"clip.edit", result).c_str());
            window->ShowMessage(::midisequencer::resources::GetString(result.MessageKey));
            return false;
        };
    }
}
