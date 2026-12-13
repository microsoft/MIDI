// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppEditCommand.h"
#include "AppSelection.h"

namespace midisequencer
{
    _Use_decl_annotations_
    CommandResult ClipboardPublicationFailed(bool cut)
    {
        return CommandFailed(cut ? ClipboardCutFailedMessageKey : ClipboardCopyFailedMessageKey,
            L"Clipboard publication did not complete.");
    }

    _Use_decl_annotations_
    CommandResult ClipboardCommandFailed(bool published, bool cut)
    {
        return published ? CommandFailed(UnexpectedFailureMessageKey, L"The clipboard command failed after publishing its content.") :
            ClipboardPublicationFailed(cut);
    }

    _Use_decl_annotations_
    CommandResult FinishClipboardCommand(bool published, bool cut,
        std::function<CommandResult()> const& validate, std::function<CommandResult()> const& apply)
    {
        if (!published) { return ClipboardPublicationFailed(cut); }
        auto current = validate();
        if (!current.IsDone()) { return current; }
        return apply();
    }

    _Use_decl_annotations_
    bool IsEditCommand(ApplicationCommand operation) noexcept
    {
        switch (operation)
        {
        case ApplicationCommand::ImportPaste:
        case ApplicationCommand::Cut:
        case ApplicationCommand::Copy:
        case ApplicationCommand::Paste:
        case ApplicationCommand::PasteClipFile:
        case ApplicationCommand::PasteStandardMidiFile:
        case ApplicationCommand::PasteMessages:
        case ApplicationCommand::PasteHooktheory:
        case ApplicationCommand::PasteChords:
        case ApplicationCommand::PastePatternSteps:
        case ApplicationCommand::PasteAsNewPatternLane:
        case ApplicationCommand::Duplicate:
        case ApplicationCommand::Delete:
        case ApplicationCommand::DeleteArrangementSelection:
        case ApplicationCommand::SelectAll:
            return true;
        default:
            return false;
        }
    }

    _Use_decl_annotations_
    EditCommandTarget EditTargetOf(CommandContext const& context) noexcept
    {
        if (!context.Editing) { return EditCommandTarget::None; }
        if (context.Focus == FocusedPart::ClipEditor && context.Editor) { return EditCommandTarget::Notes; }
        if (context.Focus == FocusedPart::PatternEditor && context.Editor) { return EditCommandTarget::Pattern; }
        if (context.Focus == FocusedPart::Timeline)
        {
            return context.Editing->HarmonyActive ? EditCommandTarget::Chords : EditCommandTarget::Arrangement;
        }
        return EditCommandTarget::None;
    }

    _Use_decl_annotations_
    EditorContext const* SelectedNotesEditorOf(CommandContext const& context) noexcept
    {
        if (!context.Editing) { return nullptr; }
        auto const& selected = context.Editing->SelectedNotesEditor;
        if (context.Editor)
        {
            return selected && selected != context.Editor ? nullptr : &*context.Editor;
        }
        return selected ? &*selected : nullptr;
    }

    _Use_decl_annotations_
    ArrangementDeleteTarget ArrangementDeleteTargetOf(CommandContext const& context) noexcept
    {
        if (!context.Editing || context.Focus == FocusedPart::Text) { return ArrangementDeleteTarget::None; }
        auto const& edit = *context.Editing;
        auto const& selected = edit.Arrangement;
        if (selected.TempoPoint != SIZE_MAX) { return ArrangementDeleteTarget::Tempo; }
        if (selected.LanePoint != SIZE_MAX) { return ArrangementDeleteTarget::Automation; }
        if (selected.Chord != SIZE_MAX || selected.Key != SIZE_MAX) { return ArrangementDeleteTarget::Harmony; }
        if (selected.Meter != SIZE_MAX) { return ArrangementDeleteTarget::Meter; }
        if (edit.SelectedNoteCount > 0) { return ArrangementDeleteTarget::Notes; }
        return context.Selection.Placements.empty() ? ArrangementDeleteTarget::None : ArrangementDeleteTarget::Placements;
    }

    _Use_decl_annotations_
    PasteFormat PasteFormatOf(ApplicationCommand operation) noexcept
    {
        switch (operation)
        {
        case ApplicationCommand::PasteClipFile: return PasteFormat::ClipFile;
        case ApplicationCommand::PasteStandardMidiFile: return PasteFormat::StandardMidiFile;
        case ApplicationCommand::ImportPaste:
        case ApplicationCommand::PasteMessages: return PasteFormat::Messages;
        case ApplicationCommand::PasteHooktheory: return PasteFormat::Hooktheory;
        case ApplicationCommand::PasteChords: return PasteFormat::Chords;
        default: return PasteFormat::Automatic;
        }
    }

    _Use_decl_annotations_
    CommandEnablement EditCommandEnablement(ApplicationCommand operation, CommandContext const& context)
    {
        auto const allow = [](bool enabled, wchar_t const* reason)
        {
            return enabled ? CommandEnablement{} : CommandEnablement{ false, reason };
        };
        if (!context.Editing) { return allow(false, EditTargetMessageKey); }
        auto const& edit = *context.Editing;
        auto const target = EditTargetOf(context);
        auto const notes = target == EditCommandTarget::Notes;
        auto const pattern = target == EditCommandTarget::Pattern;
        auto const chords = target == EditCommandTarget::Chords;
        auto const arrangement = target == EditCommandTarget::Arrangement;
        auto const noteLane = pattern && !edit.PatternLaneId.empty();
        auto const eventLane = pattern && !edit.PatternEventLaneId.empty();
        auto const noteDestination = (notes && edit.NotesEditable) || edit.HasTrack;
        if (operation == ApplicationCommand::Delete && (arrangement || chords) && edit.TimelinePointSelected)
        {
            return allow(false, EditTargetMessageKey);
        }

        switch (operation)
        {
        case ApplicationCommand::Copy:
            return allow((notes && edit.SelectedNoteCount > 0) ||
                noteLane || eventLane || (chords && edit.SelectedChordCount > 0) ||
                (arrangement && !context.Selection.Placements.empty()), EditSelectionMessageKey);
        case ApplicationCommand::Cut:
            return allow((notes && edit.NotesEditable && edit.SelectedNoteCount > 0) ||
                (chords && edit.SelectedChordCount > 0) || (arrangement && !context.Selection.Placements.empty()), EditSelectionMessageKey);
        case ApplicationCommand::Delete:
            return allow((notes && !edit.NoteLaneSelected && edit.NotesEditable && edit.SelectedNoteCount > 0) ||
                (pattern && edit.PatternStepOn) || (chords && edit.SelectedChordCount > 0) ||
                (arrangement && !context.Selection.Placements.empty()), EditSelectionMessageKey);
        case ApplicationCommand::Duplicate:
            return allow(context.Focus != FocusedPart::Text && !context.Selection.Placements.empty(), EditSelectionMessageKey);
        case ApplicationCommand::DeleteArrangementSelection:
            switch (ArrangementDeleteTargetOf(context))
            {
            case ArrangementDeleteTarget::Tempo:
                return allow(edit.Arrangement.TempoPoint != 0, FirstMapPointMessageKey);
            case ArrangementDeleteTarget::Meter:
                return allow(edit.Arrangement.Meter != 0, FirstMapPointMessageKey);
            case ArrangementDeleteTarget::Notes:
                return allow(edit.NotesEditable && SelectedNotesEditorOf(context) != nullptr, EditTargetMessageKey);
            case ArrangementDeleteTarget::None:
                return allow(false, EditSelectionMessageKey);
            default:
                return {};
            }
        case ApplicationCommand::SelectAll:
            return allow((notes && edit.HasNotes) || (chords && edit.HasChords) || (arrangement && edit.HasClips), EditTargetMessageKey);
        case ApplicationCommand::PastePatternSteps:
            if (eventLane) { return allow(edit.HasPatternEventCopy, PasteFormatMessageKey); }
            return allow(noteLane && edit.HasPatternCopy, PasteFormatMessageKey);
        case ApplicationCommand::PasteAsNewPatternLane:
            if (eventLane) { return allow(edit.HasPatternEventCopy && edit.PatternCanAddEventLane, PasteFormatMessageKey); }
            return allow(noteLane && edit.HasPatternCopy &&
                (edit.PatternCanAddLane || edit.PatternIsMelodic), PasteFormatMessageKey);
        case ApplicationCommand::Paste:
            // An event lane with nothing of its own copied falls through to the Windows clipboard,
            // the same as a pattern with no lane copy.
            if (eventLane)
            {
                if (edit.HasPatternEventCopy) { return {}; }
            }
            else if (pattern && edit.HasPatternCopy) { return allow(noteLane, EditSelectionMessageKey); }
            if (arrangement && edit.HasClipCopy) { return {}; }
            break;
        default:
            break;
        }

        if (context.Focus == FocusedPart::Text && operation != ApplicationCommand::ImportPaste)
        {
            return allow(false, EditTargetMessageKey);
        }
        if (!edit.Clipboard) { return allow(false, ClipboardReadingMessageKey); }
        auto const& clipboard = *edit.Clipboard;
        if (clipboard.Changed) { return allow(false, ClipboardChangedMessageKey); }
        if (!clipboard.Ready)
        {
            // A shortcut may start the existing async reader. Menus prepare the contents first,
            // so their format-specific choices never guess from a format name alone.
            return allow((operation == ApplicationCommand::Paste &&
                (chords ? edit.HarmonyShown : noteDestination) &&
                (clipboard.ClipOffered || clipboard.StandardMidiOffered || clipboard.TextOffered)) ||
                (operation == ApplicationCommand::ImportPaste && edit.HasTrack && clipboard.TextOffered), ClipboardReadingMessageKey);
        }
        auto const hooktheory = clipboard.Hooktheory &&
            ((noteDestination && clipboard.HooktheoryNotes) || clipboard.HooktheoryHarmony);
        auto const textDestination = (notes && edit.NotesEditable && clipboard.TextNotes) || edit.HasTrack;

        switch (operation)
        {
        case ApplicationCommand::ImportPaste:
            return allow(edit.HasTrack && clipboard.TextMessages, PasteFormatMessageKey);
        case ApplicationCommand::PasteClipFile:
            return allow(chords ? edit.HarmonyShown && clipboard.ClipChords :
                !pattern && noteDestination && clipboard.ClipNotes, PasteFormatMessageKey);
        case ApplicationCommand::PasteStandardMidiFile:
            return allow(!chords && !pattern && noteDestination && clipboard.StandardMidiNotes, PasteFormatMessageKey);
        case ApplicationCommand::PasteMessages:
            return allow(!chords && !pattern && textDestination && clipboard.TextMessages, PasteFormatMessageKey);
        case ApplicationCommand::PasteHooktheory:
            return allow(!pattern && hooktheory, PasteFormatMessageKey);
        case ApplicationCommand::PasteChords:
            return allow(chords && edit.HarmonyShown && !clipboard.ClipFailed &&
                (clipboard.ClipChords || (!clipboard.ClipTooLarge && !clipboard.TextFailed && clipboard.TextChords)), PasteFormatMessageKey);
        case ApplicationCommand::Paste:
            if (chords)
            {
                return allow(edit.HarmonyShown && !clipboard.ClipFailed && (clipboard.ClipChords ||
                    (!clipboard.ClipTooLarge && !clipboard.TextFailed && (hooktheory || clipboard.TextChords))), PasteFormatMessageKey);
            }
            if (clipboard.ClipFailed || (!clipboard.ClipNotes && clipboard.ClipChords))
            {
                return allow(false, clipboard.ClipFailed ? ClipboardFailedMessageKey : L"PasteChordsNotNotes");
            }
            if (clipboard.ClipNotes) { return allow(noteDestination, L"PasteNoTrack"); }
            if (clipboard.StandardMidiFailed) { return allow(false, ClipboardFailedMessageKey); }
            if (clipboard.StandardMidiNotes) { return allow(noteDestination, L"PasteNoTrack"); }
            return allow(!clipboard.ClipTooLarge && !clipboard.StandardMidiTooLarge && !clipboard.TextFailed &&
                (hooktheory || (textDestination && clipboard.TextMessages)), PasteFormatMessageKey);
        default:
            return allow(false, EditTargetMessageKey);
        }
    }

    _Use_decl_annotations_
    StaleReason CheckEditCommandTarget(Sequence const& sequence, DocumentId document, uint64_t version,
        CommandContext const& context, bool needsEditor)
    {
        auto const stale = CheckPreconditions(sequence, document, version,
            { .Document = context.Document, .Version = context.DocumentVersion });
        if (stale != StaleReason::None) { return stale; }
        if (!context.Editing) { return StaleReason::ObjectGone; }
        if (context.Editing->HasTrack)
        {
            auto const track = FindTrack(sequence, context.Editing->TrackId);
            if (!track || track->IsFolder) { return StaleReason::ObjectGone; }
        }

        if (needsEditor)
        {
            if (context.Editing->EditorTargetIsCurrent && !context.Editing->EditorTargetIsCurrent()) { return StaleReason::ObjectGone; }
            if (!context.Editor || context.Editor->Document != document) { return StaleReason::DocumentChanged; }
            auto const clip = FindClip(sequence, context.Editor->ClipId);
            if (!clip || (!context.Editor->TrackId.empty() && !FindTrack(sequence, context.Editor->TrackId)))
            {
                return StaleReason::ObjectGone;
            }
            if (context.Focus == FocusedPart::PatternEditor && (clip->Kind != ClipKind::Pattern || !clip->Pattern))
            {
                return StaleReason::ObjectGone;
            }
            if (context.Editing->NotesEditable && clip->Kind != ClipKind::Notes)
            {
                return StaleReason::ObjectGone;
            }
            if (context.Editor->Placement != NoPlacementId)
            {
                auto const resolved = ResolvePlacement(sequence, document,
                    { document, context.Editor->Placement }, context.Editor->TrackId);
                if (!resolved.Resolved()) { return resolved.Problem; }
                auto const track = FindTrack(sequence, resolved.Where.TrackId);
                if (track->Timeline[resolved.Where.Index].ClipId != context.Editor->ClipId) { return StaleReason::ObjectGone; }
            }
        }
        return StaleReason::None;
    }

    _Use_decl_annotations_
    StaleReason ResolveEditPlacements(Sequence const& sequence, DocumentId document,
        CommandContext const& context, std::vector<ClipRef>& selected)
    {
        selected.clear();
        if (context.Document != document) { return StaleReason::DocumentChanged; }
        RememberedSelection remembered{ document };
        for (auto const& placement : context.Selection.Placements)
        {
            if (placement.Document != document) { return StaleReason::DocumentChanged; }
            remembered.Placements.push_back(placement.Placement);
        }
        auto resolved = AppSelection::Resolve(remembered, document, sequence);
        if (resolved.Dropped != 0) { return StaleReason::ObjectGone; }
        selected = std::move(resolved.Clips);
        return StaleReason::None;
    }
}
