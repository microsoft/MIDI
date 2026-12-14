// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "AppEditCommand.h"
#include "NoteClipboard.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    std::shared_ptr<seq::EditCommandContext const> MainWindow::CaptureEditing() const
    {
        auto edit = std::make_shared<seq::EditCommandContext>();
        edit->TrackId = m_selectedTrackId;
        auto const track = seq::FindTrack(m_doc, edit->TrackId);
        edit->HasTrack = track != nullptr && !track->IsFolder;
        edit->SongTick = m_position;
        edit->ClipTick = RollPasteTick();
        edit->ClipSongTick = EditorClipSongTick();
        edit->GridTicks = SnapGrid();
        edit->ChordTicks = seq::TicksPerBar(m_doc.Meter.empty() ? seq::MeterChange{} : seq::MeterAtTick(m_doc.Meter, edit->SongTick));
        edit->NotesEditable = RollTakesPaste();
        edit->NoteLaneSelected = m_clipLanes.HasSelection();
        edit->TimelinePointSelected = m_selectedLanePoint != SIZE_MAX || m_selectedTempoPoint != SIZE_MAX ||
            m_selectedMeter != SIZE_MAX || m_selectedKey != SIZE_MAX;
        edit->Arrangement = {
            .TrackId = m_selectedTrackId,
            .LaneOwnerId = m_selectedLaneTrackId,
            .LaneId = m_selectedLaneId,
            .LanePoint = m_selectedLanePoint,
            .TempoPoint = m_selectedTempoPoint,
            .Chord = m_selectedChord,
            .Key = m_selectedKey,
            .Meter = m_selectedMeter };
        edit->SelectedNoteCount = m_roll.Selection().size();
        if (auto const tab = m_clipEditors.Find(m_document.Id(), m_editorClipId))
        {
            edit->SelectedNotesEditor = tab->Context;
        }
        edit->HarmonyShown = m_doc.Harmony && !m_doc.Harmony->Hidden;
        edit->HarmonyActive = m_harmonyRowActive && edit->HarmonyShown;
        edit->HasChords = m_doc.Harmony && !m_doc.Harmony->Chords.empty();
        edit->SelectedChordCount = SelectedChordIndices().size();
        edit->HasPatternCopy = m_patternLaneClipboard.has_value();
        edit->HasPatternEventCopy = m_patternEventLaneClipboard.has_value();
        edit->ClipboardSequence = ::GetClipboardSequenceNumber();
        edit->HasClipCopy = !m_copiedClips.empty() && edit->ClipboardSequence == m_copiedClipsSequence;
        edit->ClipCopyRevision = m_copiedClipsRevision;

        if (auto const clip = seq::FindClip(m_doc, m_editorClipId))
        {
            edit->HasNotes = !clip->Notes.empty();
            if (clip->Kind == seq::ClipKind::Pattern && clip->Pattern && m_pattern.HasSelection() &&
                m_pattern.SelectedLane() < clip->Pattern->Lanes.size())
            {
                auto const& lane = clip->Pattern->Lanes[m_pattern.SelectedLane()];
                edit->PatternLaneId = lane.Id;
                edit->PatternStep = m_pattern.SelectedStep();
                edit->PatternStepOn = seq::FindStep(lane, edit->PatternStep) != nullptr;
                edit->PatternCanAddLane = clip->Pattern->Mode == seq::PatternMode::Drums &&
                    clip->Pattern->Lanes.size() < seq::MaximumPatternLanes;
                edit->PatternIsMelodic = clip->Pattern->Mode == seq::PatternMode::Melodic;
            }
            else if (clip->Kind == seq::ClipKind::Pattern && clip->Pattern && m_pattern.HasEventSelection() &&
                m_pattern.SelectedEventLane() < clip->Pattern->EventLanes.size())
            {
                auto const& lane = clip->Pattern->EventLanes[m_pattern.SelectedEventLane()];
                edit->PatternEventLaneId = lane.Id;
                edit->PatternStep = m_pattern.SelectedEventStep();
                edit->PatternStepOn = seq::FindEventStep(lane, edit->PatternStep) != nullptr;
                edit->PatternCanAddEventLane = clip->Pattern->EventLanes.size() < seq::MaximumPatternEventLanes;
            }
        }
        for (auto const& row : ClipRows())
        {
            if (auto const rowTrack = seq::FindTrack(m_doc, row.TrackId); rowTrack && !rowTrack->Timeline.empty())
            {
                edit->HasClips = true;
                break;
            }
        }

        auto clipboard = std::make_shared<seq::ClipboardAvailability>();
        clipboard->Sequence = edit->ClipboardSequence;
        try
        {
            namespace transfer = winrt::Windows::ApplicationModel::DataTransfer;
            auto const content = transfer::Clipboard::GetContent();
            if (content != nullptr)
            {
                clipboard->ClipOffered = content.Contains(seq::NoteClipboardFormat::ClipFile);
                clipboard->StandardMidiOffered = content.Contains(seq::NoteClipboardFormat::StandardMidiFile);
                clipboard->TextOffered = content.Contains(transfer::StandardDataFormats::Text());
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            clipboard->Ready = true;
            clipboard->ClipFailed = clipboard->StandardMidiFailed = clipboard->TextFailed = true;
        }
        edit->Clipboard = std::move(clipboard);
        return edit;
    }

    _Use_decl_annotations_
    seq::CommandContext MainWindow::CaptureEditCommandContext(seq::CommandContext context) const
    {
        if (!context.Editing || context.Editing->HasSelections ||
            context.Document != m_document.Id() || context.DocumentVersion != m_version)
        {
            return context;
        }
        auto edit = std::make_shared<seq::EditCommandContext>(*context.Editing);
        if (auto const editor = seq::SelectedNotesEditorOf(context); editor && editor->ClipId == m_editorClipId)
        {
            edit->Notes = m_roll.Selection();
        }
        edit->Chords = SelectedChordIndices();
        edit->PatternCopy = m_patternLaneClipboard;
        edit->PatternEventCopy = m_patternEventLaneClipboard;
        edit->Rows = ClipRows();
        edit->HasSelections = true;
        context.Editing = std::move(edit);
        return context;
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::CheckEditCommandContext(
        seq::CommandContext const& context, bool needsEditor, bool checkClipboard) noexcept
    {
        try
        {
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            auto const stale = seq::CheckEditCommandTarget(m_doc, m_document.Id(), m_version, context, needsEditor);
            if (stale != seq::StaleReason::None)
            {
                ShowMessage(res::GetString(seq::StaleMessageKey(stale)));
                return seq::CommandStale(stale);
            }
            if (checkClipboard && context.Editing->ClipboardSequence != ::GetClipboardSequenceNumber())
            {
                ShowMessage(res::GetString(seq::ClipboardChangedMessageKey));
                return seq::CommandNotAvailable(seq::ClipboardChangedMessageKey);
            }
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to validate the captured edit target.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Checking the edit target threw.");
    }

    _Use_decl_annotations_
    void MainWindow::RunEditCommand(seq::ApplicationCommandRequest request, seq::CommandCompletion complete) noexcept
    {
        try
        {
            auto& context = request.Context;
            auto const target = seq::EditTargetOf(context);
            auto const notes = target == seq::EditCommandTarget::Notes;
            auto const pattern = target == seq::EditCommandTarget::Pattern;
            auto const chords = target == seq::EditCommandTarget::Chords;
            auto const arrangementDelete = request.Operation == seq::ApplicationCommand::DeleteArrangementSelection;
            auto const deletion = arrangementDelete ? seq::ArrangementDeleteTargetOf(context) : seq::ArrangementDeleteTarget::None;
            if (deletion == seq::ArrangementDeleteTarget::Notes && !context.Editor)
            {
                if (auto const editor = seq::SelectedNotesEditorOf(context)) { context.Editor = *editor; }
            }
            auto applicable = CheckEditCommandContext(context,
                arrangementDelete ? deletion == seq::ArrangementDeleteTarget::Notes : notes || pattern, false);
            if (!applicable.IsDone()) { complete(std::move(applicable)); return; }
            auto const enabled = seq::EditCommandEnablement(request.Operation, context);
            if (!enabled.Enabled)
            {
                complete(seq::CommandNotAvailable(enabled.ReasonKey));
                return;
            }
            if (!context.Editing->HasSelections)
            {
                complete(seq::CommandNotAvailable(seq::EditSelectionMessageKey));
                return;
            }
            auto const& editing = *context.Editing;
            auto const operation = request.Operation;
            auto const clipTick = notes && editing.NotesEditable ? std::optional<int64_t>{ editing.ClipTick } : std::nullopt;
            auto const eventLane = pattern && !editing.PatternEventLaneId.empty();

            switch (operation)
            {
            case seq::ApplicationCommand::Cut:
            case seq::ApplicationCommand::Copy:
                if (notes) { CopySelectedNotesAsync(operation == seq::ApplicationCommand::Cut, complete, context); }
                else if (chords) { CopySelectedChordsAsync(operation == seq::ApplicationCommand::Cut, complete, context); }
                else if (eventLane) { complete(CopyPatternEventLaneSteps(context)); }
                else if (pattern) { CopyPatternLaneSteps(0, context, complete); }
                else { complete(CopySelectedClips(operation == seq::ApplicationCommand::Cut, context)); }
                return;
            case seq::ApplicationCommand::Paste:
                if (eventLane && editing.HasPatternEventCopy) { complete(PastePatternEventLaneSteps(false, context)); }
                else if (!eventLane && pattern && editing.HasPatternCopy) { complete(PastePatternLaneSteps(0, false, context)); }
                else if (chords) { PasteChordsAsync(editing.SongTick, complete, context); }
                else if (target == seq::EditCommandTarget::Arrangement && editing.HasClipCopy)
                {
                    complete(PasteCopiedClips(context));
                }
                else { PasteNotesAsync(clipTick, complete, context); }
                return;
            case seq::ApplicationCommand::PasteClipFile:
                if (chords) { PasteChordsAsync(editing.SongTick, complete, context, seq::PasteFormat::ClipFile); }
                else { PasteNotesAsync(clipTick, complete, context, seq::PasteFormat::ClipFile); }
                return;
            case seq::ApplicationCommand::PasteStandardMidiFile:
            case seq::ApplicationCommand::PasteMessages:
            case seq::ApplicationCommand::PasteHooktheory:
                PasteNotesAsync(clipTick, complete, context, seq::PasteFormatOf(operation));
                return;
            case seq::ApplicationCommand::ImportPaste:
                PasteMessagesAsync(complete, context);
                return;
            case seq::ApplicationCommand::PasteChords:
                PasteChordsAsync(editing.SongTick, complete, context, seq::PasteFormat::Chords);
                return;
            case seq::ApplicationCommand::PastePatternSteps:
            case seq::ApplicationCommand::PasteAsNewPatternLane:
                if (eventLane)
                {
                    complete(PastePatternEventLaneSteps(operation == seq::ApplicationCommand::PasteAsNewPatternLane, context));
                    return;
                }
                complete(PastePatternLaneSteps(0,
                    operation == seq::ApplicationCommand::PasteAsNewPatternLane && !editing.PatternIsMelodic, context));
                return;
            case seq::ApplicationCommand::Duplicate:
                complete(DuplicateSelectedClips(context));
                return;
            case seq::ApplicationCommand::DeleteArrangementSelection:
                switch (deletion)
                {
                case seq::ArrangementDeleteTarget::Tempo:
                case seq::ArrangementDeleteTarget::Automation:
                    complete(DeleteSelectedAutomationPoint(context));
                    break;
                case seq::ArrangementDeleteTarget::Harmony:
                    complete(DeleteSelectedHarmony(context));
                    break;
                case seq::ArrangementDeleteTarget::Meter:
                    complete(DeleteSelectedMeter(context));
                    break;
                case seq::ArrangementDeleteTarget::Notes:
                    complete(ApplyRollEdit(seq::RollEdit{ std::wstring{ res::GetString(L"UndoDeleteNotes") }, editing.Notes, {} }, context));
                    break;
                case seq::ArrangementDeleteTarget::Placements:
                    complete(DeleteSelectedClips(std::wstring{ res::GetString(
                        context.Selection.Placements.size() > 1 ? L"UndoDeleteClips" : L"UndoDeleteClip") }, context));
                    break;
                default:
                    complete(seq::CommandNotAvailable(seq::EditSelectionMessageKey));
                    break;
                }
                return;
            case seq::ApplicationCommand::Delete:
                if (notes)
                {
                    complete(ApplyRollEdit(seq::RollEdit{ std::wstring{ res::GetString(L"UndoDeleteNotes") }, editing.Notes, {} }, context));
                }
                else if (eventLane)
                {
                    complete(EditPattern(std::wstring{ res::GetString(L"UndoEditEventSteps") },
                        [laneId = editing.PatternEventLaneId, step = editing.PatternStep](seq::PatternSettings& value)
                        {
                            auto const lane = std::find_if(value.EventLanes.begin(), value.EventLanes.end(),
                                [&](seq::PatternEventLane const& candidate) { return candidate.Id == laneId; });
                            if (lane != value.EventLanes.end()) { seq::SetEventStepOn(*lane, step, false, 0); }
                        }, context));
                }
                else if (pattern)
                {
                    complete(EditPattern(std::wstring{ res::GetString(L"UndoEditSteps") },
                        [laneId = editing.PatternLaneId, step = editing.PatternStep](seq::PatternSettings& value)
                        {
                            auto const lane = std::find_if(value.Lanes.begin(), value.Lanes.end(),
                                [&](seq::PatternLane const& candidate) { return candidate.Id == laneId; });
                            if (lane != value.Lanes.end()) { seq::SetStepOn(*lane, step, false, 0); }
                        }, context));
                }
                else if (chords) { complete(DeleteSelectedChords(context)); }
                else
                {
                    complete(DeleteSelectedClips(std::wstring{ res::GetString(
                        context.Selection.Placements.size() > 1 ? L"UndoDeleteClips" : L"UndoDeleteClip") }, context));
                }
                return;
            case seq::ApplicationCommand::SelectAll:
                if (notes)
                {
                    auto const clip = seq::FindClip(m_doc, context.Editor->ClipId);
                    if (!clip || !SelectEditedNotes(clip->Id, clip->Notes, &editing))
                    {
                        complete(seq::CommandStale(seq::StaleReason::ObjectGone));
                        return;
                    }
                    complete(seq::CommandDone());
                }
                else if (chords) { complete(SelectAllChords(context)); }
                else { complete(SelectAllClips(context)); }
                return;
            default:
                complete(seq::CommandNotAvailable(seq::CommandUnknownMessageKey));
                return;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to run the captured edit command.")
        complete(seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Running the edit command threw."));
    }
}
