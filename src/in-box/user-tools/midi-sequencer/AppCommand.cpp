// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppCommand.h"
#include "SequencerAutomation.h"
#include "CommandRegistry.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace midisequencer
{
    DocumentId DocumentIdSource::Next() noexcept
    {
        return m_next++;
    }

    _Use_decl_annotations_
    CommandResult CommandDone(std::wstring stepName)
    {
        CommandResult result{};
        result.Status = CommandStatus::Done;
        result.StepName = std::move(stepName);
        return result;
    }

    _Use_decl_annotations_
    CommandResult CommandCanceled(CanceledReason reason)
    {
        CommandResult result{};
        result.Status = CommandStatus::Canceled;
        result.WhyCanceled = reason;
        result.MessageKey = CanceledMessageKey(reason);
        return result;
    }

    _Use_decl_annotations_
    CommandResult CommandStale(StaleReason reason)
    {
        CommandResult result{};
        result.Status = CommandStatus::Stale;
        result.WhyStale = reason;
        result.MessageKey = StaleMessageKey(reason);
        return result;
    }

    _Use_decl_annotations_
    CommandResult CommandNotAvailable(std::wstring messageKey)
    {
        CommandResult result{};
        result.Status = CommandStatus::NotAvailable;
        result.MessageKey = std::move(messageKey);
        return result;
    }

    _Use_decl_annotations_
    CommandResult CommandFailed(std::wstring messageKey, std::wstring detail)
    {
        CommandResult result{};
        result.Status = CommandStatus::Failed;
        result.MessageKey = messageKey.empty() ? std::wstring{ UnexpectedFailureMessageKey } : std::move(messageKey);
        result.Detail = std::move(detail);
        return result;
    }

    _Use_decl_annotations_
    CommandObjectIds CaptureCommandObjectIds(Sequence const& sequence)
    {
        CommandObjectIds ids{};
        ForEachTrack(sequence, [&](Track const& track, size_t)
        {
            ids.Tracks.insert(track.Id);
            for (auto const& placement : track.Timeline) { ids.Placements.insert(placement.RuntimeId); }
            return true;
        });
        for (auto const& clip : sequence.Clips) { ids.Clips.insert(clip.Id); }
        for (auto const& scene : sequence.Scenes) { ids.Scenes.insert(scene.Id); }
        return ids;
    }

    _Use_decl_annotations_
    CommandResult CommandDoneWithAdditions(std::wstring stepName, CommandObjectIds const& before, Sequence const& sequence)
    {
        auto result = CommandDone(std::move(stepName));
        ForEachTrack(sequence, [&](Track const& track, size_t)
        {
            if (!before.Tracks.contains(track.Id)) { result.CreatedIds.push_back(track.Id); }
            for (auto const& placement : track.Timeline)
            {
                if (!before.Placements.contains(placement.RuntimeId)) { result.CreatedPlacements.push_back(placement.RuntimeId); }
            }
            return true;
        });
        for (auto const& clip : sequence.Clips)
        {
            if (!before.Clips.contains(clip.Id)) { result.CreatedIds.push_back(clip.Id); }
        }
        for (auto const& scene : sequence.Scenes)
        {
            if (!before.Scenes.contains(scene.Id)) { result.CreatedIds.push_back(scene.Id); }
        }
        return result;
    }

    _Use_decl_annotations_
    wchar_t const* StaleMessageKey(StaleReason reason) noexcept
    {
        switch (reason)
        {
        case StaleReason::DocumentChanged: return L"CommandStaleDocumentChanged";
        case StaleReason::ObjectGone: return L"CommandStaleObjectGone";
        case StaleReason::TrackChanged: return L"CommandStaleTrackChanged";
        case StaleReason::SettingChanged: return L"CommandStaleSettingChanged";
        case StaleReason::VersionChanged:
        case StaleReason::None:
        default: return L"CommandStaleVersionChanged";
        }
    }

    _Use_decl_annotations_
    wchar_t const* CanceledMessageKey(CanceledReason reason) noexcept
    {
        switch (reason)
        {
        case CanceledReason::Superseded: return L"CommandCanceledSuperseded";
        case CanceledReason::Closing: return L"CommandCanceledClosing";
        case CanceledReason::Person:
        case CanceledReason::None:
        default: return L"CommandCanceledPerson";
        }
    }

    namespace
    {
        wchar_t const* StatusName(CommandStatus status) noexcept
        {
            switch (status)
            {
            case CommandStatus::Done: return L"Done";
            case CommandStatus::Canceled: return L"Canceled";
            case CommandStatus::Stale: return L"Stale";
            case CommandStatus::NotAvailable: return L"NotAvailable";
            case CommandStatus::Failed: return L"Failed";
            default: return L"Unknown";
            }
        }

        wchar_t const* ReasonName(StaleReason reason) noexcept
        {
            switch (reason)
            {
            case StaleReason::None: return L"None";
            case StaleReason::DocumentChanged: return L"DocumentChanged";
            case StaleReason::ObjectGone: return L"ObjectGone";
            case StaleReason::TrackChanged: return L"TrackChanged";
            case StaleReason::VersionChanged: return L"VersionChanged";
            case StaleReason::SettingChanged: return L"SettingChanged";
            default: return L"Unknown";
            }
        }

        wchar_t const* ReasonName(CanceledReason reason) noexcept
        {
            switch (reason)
            {
            case CanceledReason::None: return L"None";
            case CanceledReason::Person: return L"Person";
            case CanceledReason::Superseded: return L"Superseded";
            case CanceledReason::Closing: return L"Closing";
            default: return L"Unknown";
            }
        }
    }

    _Use_decl_annotations_
    std::wstring DescribeForLog(std::wstring_view commandId, CommandResult const& result)
    {
        std::wstring text{ commandId };
        text += L": ";
        text += StatusName(result.Status);

        switch (result.Status)
        {
        case CommandStatus::Canceled:
            text += L" (";
            text += ReasonName(result.WhyCanceled);
            text += L")";
            break;

        case CommandStatus::Stale:
            text += L" (";
            text += ReasonName(result.WhyStale);
            text += L")";
            break;

        case CommandStatus::NotAvailable:
            text += L" (";
            text += result.MessageKey;
            text += L")";
            break;

        case CommandStatus::Failed:
            text += L" (";
            text += result.MessageKey;
            text += L")";
            if (!result.Detail.empty())
            {
                text += L" ";
                text += result.Detail;
            }
            break;

        case CommandStatus::Done:
        default:
            if (!result.StepName.empty())
            {
                text += L" [";
                text += result.StepName;
                text += L"]";
            }
            break;
        }

        return text;
    }

    namespace
    {
        // The ids here are permanent (contracts.md section 3.1). Add to the end; never reuse one.
        constexpr std::array MappedCommandList
        {
            CommandInfo{ .Id = L"edit.undo", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::Undo, .NameKey = L"CommandNameUndo", .GroupKey = L"CommandGroupEdit",
                .Standard = true, .DefaultKey = { 'Z', commandkit::Ctrl } },
            CommandInfo{ .Id = L"edit.redo", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::Redo, .NameKey = L"CommandNameRedo", .GroupKey = L"CommandGroupEdit",
                .Standard = true, .DefaultKey = { 'Y', commandkit::Ctrl },
                .AlternateDefaultKey = { 'Z', commandkit::Ctrl | commandkit::Shift } },
            CommandInfo{ .Id = L"file.new", .Scope = CommandScope::Window, .ReplacesSong = true,
                .Operation = ApplicationCommand::New, .NameKey = L"CommandNameNew", .GroupKey = L"CommandGroupFile",
                .DefaultKey = { 'N', commandkit::Ctrl } },
            CommandInfo{ .Id = L"file.open", .Scope = CommandScope::Window, .ReplacesSong = true,
                .Operation = ApplicationCommand::Open, .NameKey = L"CommandNameOpen", .GroupKey = L"CommandGroupFile", .AcceptsPath = true, .HasDialog = true,
                .DefaultKey = { 'O', commandkit::Ctrl } },
            CommandInfo{ .Id = L"file.openRecent", .Scope = CommandScope::Window, .ReplacesSong = true,
                .Operation = ApplicationCommand::OpenRecent, .NameKey = L"CommandNameOpenRecent", .GroupKey = L"CommandGroupFile", .AcceptsPath = true, .HasDialog = true,
                .DefaultKey = { 'O', commandkit::Ctrl | commandkit::Shift } },
            CommandInfo{ .Id = L"file.openSample", .Scope = CommandScope::Window, .ReplacesSong = true,
                .Operation = ApplicationCommand::OpenSample, .NameKey = L"CommandNameOpenSample", .FullNameKey = L"CommandFullNameOpenSample", .GroupKey = L"CommandGroupFile" },
            CommandInfo{ .Id = L"file.save", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::Save, .NameKey = L"CommandNameSave", .GroupKey = L"CommandGroupFile", .HasDialog = true,
                .DefaultKey = { 'S', commandkit::Ctrl } },
            CommandInfo{ .Id = L"file.saveAs", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::SaveAs, .NameKey = L"CommandNameSaveAs", .GroupKey = L"CommandGroupFile", .HasDialog = true,
                .DefaultKey = { 'S', commandkit::Ctrl | commandkit::Shift } },
            CommandInfo{ .Id = L"transport.playStop", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::PlayStop, .NameKey = L"CommandNamePlayStop", .GroupKey = L"CommandGroupTransport", .AcceptsOn = true,
                .DefaultKey = { ' ', commandkit::None } },
            CommandInfo{ .Id = L"transport.stop", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::Stop, .NameKey = L"CommandNameStop", .GroupKey = L"CommandGroupTransport",
                .DefaultKey = { 0x60, commandkit::None } },
            CommandInfo{ .Id = L"record.record", .Scope = CommandScope::Document, .EditsSong = true,
                .Operation = ApplicationCommand::Record, .NameKey = L"CommandNameRecord", .GroupKey = L"CommandGroupTransport", .AcceptsOn = true,
                .DefaultKey = { 0x6a, commandkit::None } },
            CommandInfo{ .Id = L"record.capture", .Scope = CommandScope::Document, .EditsSong = true,
                .Operation = ApplicationCommand::Capture, .NameKey = L"CommandNameCapture", .GroupKey = L"CommandGroupTransport" },
            CommandInfo{ .Id = L"file.importStandardMidiFile", .Scope = CommandScope::Document, .EditsSong = true,
                .Operation = ApplicationCommand::ImportStandardMidiFile, .NameKey = L"CommandNameImportStandardMidiFile", .FullNameKey = L"CommandFullNameImportStandardMidiFile", .GroupKey = L"CommandGroupFile", .AcceptsPath = true, .HasDialog = true },
            CommandInfo{ .Id = L"file.importClipFile", .Scope = CommandScope::Document, .EditsSong = true,
                .Operation = ApplicationCommand::ImportClipFile, .NameKey = L"CommandNameImportClipFile", .FullNameKey = L"CommandFullNameImportClipFile", .GroupKey = L"CommandGroupFile", .AcceptsPath = true, .HasDialog = true },
            CommandInfo{ .Id = L"file.importDawProject", .Scope = CommandScope::Document, .EditsSong = true,
                .Operation = ApplicationCommand::ImportDawProject, .NameKey = L"CommandNameImportDawProject", .FullNameKey = L"CommandFullNameImportDawProject", .GroupKey = L"CommandGroupFile", .AcceptsPath = true, .HasDialog = true },
            CommandInfo{ .Id = L"file.importMusicXml", .Scope = CommandScope::Document, .EditsSong = true,
                .Operation = ApplicationCommand::ImportMusicXml, .NameKey = L"CommandNameImportMusicXml", .FullNameKey = L"CommandFullNameImportMusicXml", .GroupKey = L"CommandGroupFile", .AcceptsPath = true, .HasDialog = true },
            CommandInfo{ .Id = L"file.importCapture", .Scope = CommandScope::Document, .EditsSong = true,
                .Operation = ApplicationCommand::ImportCapture, .NameKey = L"CommandNameImportCapture", .FullNameKey = L"CommandFullNameImportCapture", .GroupKey = L"CommandGroupFile", .AcceptsPath = true, .HasDialog = true },
            CommandInfo{ .Id = L"file.importPaste", .Scope = CommandScope::Document, .EditsSong = true,
                .Operation = ApplicationCommand::ImportPaste, .NameKey = L"CommandNameImportPaste", .FullNameKey = L"CommandFullNameImportPaste", .GroupKey = L"CommandGroupFile", .HasDialog = true },
            CommandInfo{ .Id = L"file.exportStandardMidiFile", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::ExportStandardMidiFile, .NameKey = L"CommandNameExportStandardMidiFile", .FullNameKey = L"CommandFullNameExportStandardMidiFile", .GroupKey = L"CommandGroupFile", .AcceptsPath = true, .HasDialog = true },
            CommandInfo{ .Id = L"file.exportClipFiles", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::ExportClipFiles, .NameKey = L"CommandNameExportClipFiles", .FullNameKey = L"CommandFullNameExportClipFiles", .GroupKey = L"CommandGroupFile", .AcceptsPath = true, .HasDialog = true },
            CommandInfo{ .Id = L"file.exportDawProject", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::ExportDawProject, .NameKey = L"CommandNameExportDawProject", .FullNameKey = L"CommandFullNameExportDawProject", .GroupKey = L"CommandGroupFile", .AcceptsPath = true, .HasDialog = true },
            CommandInfo{ .Id = L"file.exportMusicXml", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::ExportMusicXml, .NameKey = L"CommandNameExportMusicXml", .FullNameKey = L"CommandFullNameExportMusicXml", .GroupKey = L"CommandGroupFile", .AcceptsPath = true, .HasDialog = true },
            CommandInfo{ .Id = L"file.exportLyrics", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::ExportLyrics, .NameKey = L"CommandNameExportLyrics", .FullNameKey = L"CommandFullNameExportLyrics", .GroupKey = L"CommandGroupFile", .AcceptsPath = true, .HasDialog = true },
            CommandInfo{ .Id = L"file.closeWindow", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::CloseWindow, .NameKey = L"CommandNameCloseWindow", .GroupKey = L"CommandGroupFile", .HasDialog = true },
            CommandInfo{ .Id = L"edit.cut", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::Cut, .NameKey = L"CommandNameCut", .GroupKey = L"CommandGroupEdit",
                .Standard = true, .DefaultKey = { 'X', commandkit::Ctrl } },
            CommandInfo{ .Id = L"edit.copy", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::Copy, .NameKey = L"CommandNameCopy", .GroupKey = L"CommandGroupEdit",
                .Standard = true, .DefaultKey = { 'C', commandkit::Ctrl } },
            CommandInfo{ .Id = L"edit.paste", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::Paste, .NameKey = L"CommandNamePaste", .GroupKey = L"CommandGroupEdit",
                .Standard = true, .DefaultKey = { 'V', commandkit::Ctrl } },
            CommandInfo{ .Id = L"clipboard.pasteClipFile", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::PasteClipFile, .NameKey = L"CommandNamePasteClipFile", .FullNameKey = L"CommandFullNamePasteClipFile", .GroupKey = L"CommandGroupEdit" },
            CommandInfo{ .Id = L"clipboard.pasteStandardMidiFile", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::PasteStandardMidiFile, .NameKey = L"CommandNamePasteStandardMidiFile", .FullNameKey = L"CommandFullNamePasteStandardMidiFile", .GroupKey = L"CommandGroupEdit" },
            CommandInfo{ .Id = L"clipboard.pasteMessages", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::PasteMessages, .NameKey = L"CommandNamePasteMessages", .FullNameKey = L"CommandFullNamePasteMessages", .GroupKey = L"CommandGroupEdit", .HasDialog = true },
            CommandInfo{ .Id = L"clipboard.pasteHooktheory", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::PasteHooktheory, .NameKey = L"CommandNamePasteHooktheory", .FullNameKey = L"CommandFullNamePasteHooktheory", .GroupKey = L"CommandGroupEdit" },
            CommandInfo{ .Id = L"clipboard.pasteChords", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::PasteChords, .NameKey = L"CommandNamePasteChords", .FullNameKey = L"CommandFullNamePasteChords", .GroupKey = L"CommandGroupEdit" },
            CommandInfo{ .Id = L"clipboard.pastePatternSteps", .Scope = CommandScope::Editor, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::PastePatternSteps, .NameKey = L"CommandNamePastePatternSteps", .FullNameKey = L"CommandFullNamePastePatternSteps", .GroupKey = L"CommandGroupEdit" },
            CommandInfo{ .Id = L"clipboard.pasteAsNewPatternLane", .Scope = CommandScope::Editor, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::PasteAsNewPatternLane, .NameKey = L"CommandNamePasteAsNewPatternLane", .GroupKey = L"CommandGroupEdit",
                .DefaultKey = { 'V', commandkit::Ctrl | commandkit::Shift } },
            CommandInfo{ .Id = L"edit.duplicate", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::Duplicate, .NameKey = L"CommandNameDuplicate", .GroupKey = L"CommandGroupEdit",
                .DefaultKey = { 'D', commandkit::Ctrl } },
            CommandInfo{ .Id = L"edit.delete", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::Delete, .NameKey = L"CommandNameDelete", .GroupKey = L"CommandGroupEdit" },
            CommandInfo{ .Id = L"edit.selectAll", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::SelectAll, .NameKey = L"CommandNameSelectAll", .GroupKey = L"CommandGroupEdit",
                .Standard = true, .DefaultKey = { 'A', commandkit::Ctrl } },
            CommandInfo{ .Id = L"harmony.keyAndChords", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::SetKeyAndChordsShown, .NameKey = L"CommandNameKeyAndChords", .FullNameKey = L"CommandFullNameKeyAndChords", .GroupKey = L"CommandGroupSequence",
                .AcceptsOn = true },
            CommandInfo{ .Id = L"remote.remoteControl", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::ShowRemoteControl, .NameKey = L"CommandNameRemoteControl", .GroupKey = L"CommandGroupSequence", .HasDialog = true },
            CommandInfo{ .Id = L"record.recordPerformance", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::RecordPerformance, .NameKey = L"CommandNameRecordPerformance", .GroupKey = L"CommandGroupSequence", .AcceptsOn = true },
            CommandInfo{ .Id = L"provenance.sequenceInfo", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::ShowSequenceInfo, .NameKey = L"CommandNameSequenceInfo", .GroupKey = L"CommandGroupSequence", .HasDialog = true },
            // Settings pages, not dialog boxes.
            CommandInfo{ .Id = L"clock.clock", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::ShowClock, .NameKey = L"CommandNameClock", .GroupKey = L"CommandGroupStudio" },
            CommandInfo{ .Id = L"studio.setup", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::ShowStudioSetup, .NameKey = L"CommandNameStudioSetup", .GroupKey = L"CommandGroupStudio" },
            CommandInfo{ .Id = L"app.onlineHelp", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::OnlineHelp, .NameKey = L"CommandNameOnlineHelp", .GroupKey = L"CommandGroupHelp",
                .Standard = true, .DefaultKey = { 0x70, commandkit::None } },
            CommandInfo{ .Id = L"app.about", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::About, .NameKey = L"CommandNameAbout", .GroupKey = L"CommandGroupHelp", .HasDialog = true },
            CommandInfo{ .Id = L"settings.set", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::SetSetting, .NameKey = L"CommandNameSetSetting", .GroupKey = L"CommandGroupSettings", .AcceptsPath = true },
            CommandInfo{ .Id = L"settings.reset", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::ResetSetting, .NameKey = L"CommandNameResetSetting", .GroupKey = L"CommandGroupSettings", .AcceptsPath = true },
            CommandInfo{ .Id = L"settings.alwaysOnTop", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::SetAlwaysOnTop, .NameKey = L"AlwaysOnTopName", .FullNameKey = L"CommandFullNameAlwaysOnTopSetting", .GroupKey = L"CommandGroupSettings", .AcceptsOn = true },
            CommandInfo{ .Id = L"app.alwaysOnTop", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::SetAlwaysOnTop, .NameKey = L"AlwaysOnTopName", .GroupKey = L"CommandGroupView", .AcceptsOn = true },
            CommandInfo{ .Id = L"harmony.romanNumerals", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::SetRomanNumerals, .NameKey = L"RomanNumeralsHeader", .FullNameKey = L"CommandFullNameRomanNumerals", .GroupKey = L"CommandGroupSequence", .AcceptsOn = true },
            CommandInfo{ .Id = L"settings.open", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::ShowSettings, .NameKey = L"CommandNameSettings", .GroupKey = L"CommandGroupSettings", .HasDialog = true,
                .DefaultKey = { 0xbc, commandkit::Ctrl } },
            CommandInfo{ .Id = L"transport.goToStart", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::GoToStart, .NameKey = L"CommandNameGoToStart", .GroupKey = L"CommandGroupTransport",
                .DefaultKey = { 0x24, commandkit::None }, .AlternateDefaultKey = { 0x24, commandkit::Ctrl } },
            CommandInfo{ .Id = L"transport.goToSongEnd", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::GoToSongEnd, .NameKey = L"CommandNameGoToSongEnd", .GroupKey = L"CommandGroupTransport",
                .DefaultKey = { 0x23, commandkit::None }, .AlternateDefaultKey = { 0x23, commandkit::Ctrl } },
            CommandInfo{ .Id = L"transport.stepBarBack", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::StepBarBack, .NameKey = L"CommandNameStepBarBack", .GroupKey = L"CommandGroupTransport",
                .DefaultKey = { 0x6d, commandkit::None } },
            CommandInfo{ .Id = L"transport.stepBarForward", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::StepBarForward, .NameKey = L"CommandNameStepBarForward", .GroupKey = L"CommandGroupTransport",
                .DefaultKey = { 0x6b, commandkit::None } },
            // The playback speed (a percent of the song's tempo). No default key: the keys that suit it are taken.
            CommandInfo{ .Id = L"transport.speedSlower", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::SpeedSlower, .NameKey = L"CommandNameSpeedSlower", .GroupKey = L"CommandGroupTransport" },
            CommandInfo{ .Id = L"transport.speedFaster", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::SpeedFaster, .NameKey = L"CommandNameSpeedFaster", .GroupKey = L"CommandGroupTransport" },
            CommandInfo{ .Id = L"transport.speedNormal", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::SpeedNormal, .NameKey = L"CommandNameSpeedNormal", .GroupKey = L"CommandGroupTransport" },
            CommandInfo{ .Id = L"tempo.loop", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::SetLoop, .NameKey = L"CommandNameLoop", .GroupKey = L"CommandGroupTransport", .AcceptsOn = true,
                .DefaultKey = { 0x6f, commandkit::None } },
            CommandInfo{ .Id = L"tempo.tapTempo", .Scope = CommandScope::Document, .EditsSong = true,
                .Operation = ApplicationCommand::TapTempo, .NameKey = L"CommandNameTapTempo", .GroupKey = L"CommandGroupTransport",
                .DefaultKey = { 'T', commandkit::None } },
            CommandInfo{ .Id = L"transport.positionDisplay", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::ShowPositionEntry, .NameKey = L"CommandNamePositionDisplay", .GroupKey = L"CommandGroupTransport", .HasDialog = true,
                .DefaultKey = { 'G', commandkit::Ctrl } },
            CommandInfo{ .Id = L"track.addTrack", .Scope = CommandScope::Document, .EditsSong = true,
                .Operation = ApplicationCommand::AddTrack, .NameKey = L"CommandNameAddTrack", .GroupKey = L"CommandGroupSequence",
                .DefaultKey = { 'T', commandkit::Ctrl } },
            CommandInfo{ .Id = L"arrange.deleteSelection", .Scope = CommandScope::Document, .EditsSong = true,
                .Operation = ApplicationCommand::DeleteArrangementSelection, .NameKey = L"CommandNameDelete", .FullNameKey = L"CommandFullNameDeleteArrangementSelection", .GroupKey = L"CommandGroupEdit",
                .DefaultKey = { 0x2e, commandkit::None } },
            CommandInfo{ .Id = L"eventlist.eventList", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::ShowEventList, .NameKey = L"EventListTitle", .GroupKey = L"CommandGroupView",
                .DefaultKey = { 'E', commandkit::Ctrl } },
            // Ctrl+K is kept free for this (chord-editor-proposal.md, decision 8), but isn't
            // assigned yet.
            CommandInfo{ .Id = L"harmony.chords", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::ShowChords, .NameKey = L"ChordsPaneTitle", .GroupKey = L"CommandGroupView" },
            CommandInfo{ .Id = L"harmony.key", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::ShowKey, .NameKey = L"KeyPaneTitle", .GroupKey = L"CommandGroupView" },
            CommandInfo{ .Id = L"stage.stageView", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::ShowStageView, .NameKey = L"StageViewName", .GroupKey = L"CommandGroupView",
                .DefaultKey = { 0x7a, commandkit::None } },
            CommandInfo{ .Id = L"layout.load", .Scope = CommandScope::Window, .WaitsForGesture = true,
                .Operation = ApplicationCommand::LoadLayout, .NameKey = L"ShellLoadLayout", .GroupKey = L"ShellLayouts" },
            CommandInfo{ .Id = L"layout.reset", .Scope = CommandScope::Window, .WaitsForGesture = true,
                .Operation = ApplicationCommand::ResetLayout, .NameKey = L"ShellResetLayout", .GroupKey = L"ShellLayouts" },
            CommandInfo{ .Id = L"stage.editSetlist", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::ShowSetlist, .NameKey = L"CommandNameSetlist", .GroupKey = L"CommandGroupFile", .HasDialog = true },
            CommandInfo{ .Id = L"lyrics.editLyrics", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::ShowLyrics, .NameKey = L"CommandNameLyrics", .GroupKey = L"CommandGroupSequence", .HasDialog = true },
            // A Settings page, not a dialog box.
            CommandInfo{ .Id = L"perform.performanceSettings", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::ShowPerformanceSettings, .NameKey = L"CommandNamePerformanceSettings", .GroupKey = L"CommandGroupSequence" },
            CommandInfo{ .Id = L"studio.setTransposeSource", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::ShowTransposeSource, .NameKey = L"CommandNameTransposeSource", .GroupKey = L"CommandGroupStudio", .HasDialog = true },
            CommandInfo{ .Id = L"harmony.askAssistant", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::AskAssistant, .NameKey = L"CommandNameAskAssistant", .GroupKey = L"CommandGroupSequence", .HasDialog = true },
            CommandInfo{ .Id = L"arrange.launcher", .Scope = CommandScope::Window, .WaitsForGesture = true,
                .Operation = ApplicationCommand::SetLauncherShown, .NameKey = L"CommandNameLauncher", .FullNameKey = L"CommandFullNameLauncher", .GroupKey = L"CommandGroupView",
                .AcceptsOn = true },
            CommandInfo{ .Id = L"app.commandPalette", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::ShowCommandPalette, .NameKey = L"CommandNameCommandPalette", .FullNameKey = L"CommandFullNameCommandPalette", .GroupKey = L"CommandGroupView",
                .HasDialog = true, .DefaultKey = { 'P', commandkit::Ctrl | commandkit::Shift } },
            CommandInfo{ .Id = L"script.run", .Scope = CommandScope::Document,
                .Operation = ApplicationCommand::RunCommandScript, .NameKey = L"ScriptRunTitle", .GroupKey = L"CommandGroupEdit", .HasDialog = true },
            CommandInfo{ .Id = L"script.stop", .Scope = CommandScope::Window,
                .Operation = ApplicationCommand::StopCommandScript, .NameKey = L"ScriptStopTitle", .GroupKey = L"CommandGroupEdit" },
            CommandInfo{ .Id = L"automation.drawLine", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::DrawLaneLine, .NameKey = L"CommandNameDrawLaneLine", .GroupKey = L"CommandGroupSequence", .HasDialog = true },
            CommandInfo{ .Id = L"automation.fillWithShape", .Scope = CommandScope::Document, .EditsSong = true, .WaitsForGesture = true,
                .Operation = ApplicationCommand::FillLaneWithShape, .NameKey = L"CommandNameFillLaneWithShape", .GroupKey = L"CommandGroupSequence", .HasDialog = true },
        };
    }

    _Use_decl_annotations_
    bool IsNativeTextCommand(ApplicationCommand operation) noexcept
    {
        switch (operation)
        {
        case ApplicationCommand::Undo:
        case ApplicationCommand::Redo:
        case ApplicationCommand::Cut:
        case ApplicationCommand::Copy:
        case ApplicationCommand::Paste:
        case ApplicationCommand::Delete:
        case ApplicationCommand::SelectAll:
            return true;
        default:
            return false;
        }
    }

    _Use_decl_annotations_
    bool IsSettingsCommand(ApplicationCommand operation) noexcept
    {
        return operation == ApplicationCommand::SetSetting || operation == ApplicationCommand::ResetSetting ||
            operation == ApplicationCommand::SetAlwaysOnTop || operation == ApplicationCommand::SetRomanNumerals;
    }

    _Use_decl_annotations_
    bool UsesShellCommand(ApplicationCommand operation, CommandContext const& context) noexcept
    {
        switch (operation)
        {
        case ApplicationCommand::CloseWindow:
        case ApplicationCommand::ShowRemoteControl:
        case ApplicationCommand::ShowSequenceInfo:
        case ApplicationCommand::ShowClock:
        case ApplicationCommand::ShowStudioSetup:
        case ApplicationCommand::OnlineHelp:
        case ApplicationCommand::About:
        case ApplicationCommand::ShowSettings:
        case ApplicationCommand::ShowPositionEntry:
        case ApplicationCommand::ShowEventList:
        case ApplicationCommand::ShowChords:
        case ApplicationCommand::ShowKey:
        case ApplicationCommand::ShowStageView:
        case ApplicationCommand::LoadLayout:
        case ApplicationCommand::ResetLayout:
        case ApplicationCommand::ShowSetlist:
        case ApplicationCommand::ShowLyrics:
        case ApplicationCommand::ShowPerformanceSettings:
        case ApplicationCommand::ShowTransposeSource:
        case ApplicationCommand::AskAssistant:
        case ApplicationCommand::DrawLaneLine:
        case ApplicationCommand::FillLaneWithShape:
            return true;
        default:
            return context.Focus == FocusedPart::Text && IsNativeTextCommand(operation);
        }
    }

    _Use_decl_annotations_
    ShellCommandHandler ShellHandlerFor(ApplicationCommand operation) noexcept
    {
        switch (operation)
        {
        case ApplicationCommand::CloseWindow:
            return ShellCommandHandler::CloseWindow;
        case ApplicationCommand::ShowEventList:
            return ShellCommandHandler::EventList;
        case ApplicationCommand::ShowChords:
        case ApplicationCommand::ShowKey:
            return ShellCommandHandler::Chords;
        case ApplicationCommand::ShowStageView:
            return ShellCommandHandler::StageView;
        case ApplicationCommand::LoadLayout:
        case ApplicationCommand::ResetLayout:
            return ShellCommandHandler::Layout;
        case ApplicationCommand::ShowRemoteControl:
        case ApplicationCommand::ShowSequenceInfo:
        case ApplicationCommand::ShowPositionEntry:
        case ApplicationCommand::ShowSetlist:
        case ApplicationCommand::ShowLyrics:
        case ApplicationCommand::ShowTransposeSource:
        case ApplicationCommand::AskAssistant:
        case ApplicationCommand::DrawLaneLine:
        case ApplicationCommand::FillLaneWithShape:
            return ShellCommandHandler::Dialog;
        case ApplicationCommand::ShowClock:
        case ApplicationCommand::ShowStudioSetup:
        case ApplicationCommand::ShowPerformanceSettings:
            return ShellCommandHandler::SettingsTab;
        case ApplicationCommand::OnlineHelp:
        case ApplicationCommand::About:
            return ShellCommandHandler::Information;
        case ApplicationCommand::ShowSettings:
            return ShellCommandHandler::Settings;
        default:
            return ShellCommandHandler::None;
        }
    }

    std::span<CommandInfo const> MappedCommands() noexcept
    {
        return MappedCommandList;
    }

    _Use_decl_annotations_
    CommandInfo const* FindCommand(std::wstring_view id) noexcept
    {
        auto found = std::find_if(MappedCommandList.begin(), MappedCommandList.end(),
            [id](CommandInfo const& command) { return command.Id == id; });

        return found == MappedCommandList.end() ? nullptr : &*found;
    }

    _Use_decl_annotations_
    std::wstring_view FullNameKeyOf(CommandInfo const& command) noexcept
    {
        return command.FullNameKey.empty() ? command.NameKey : command.FullNameKey;
    }

    namespace
    {
        // Reaches outside the window without a path or a dialog box: the clipboard, the web
        // browser, or a MIDI file written when the performance stops.
        bool ReachesOutside(_In_ ApplicationCommand operation) noexcept
        {
            switch (operation)
            {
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
            case ApplicationCommand::ImportPaste:
            case ApplicationCommand::OnlineHelp:
            case ApplicationCommand::RecordPerformance:
                return true;
            default:
                return false;
            }
        }
    }

    _Use_decl_annotations_
    std::wstring_view RequestRefusalKey(CommandInfo const& command, RequestLevel level) noexcept
    {
        if (level == RequestLevel::List)
        {
            return L"CommandRequestListOnly";
        }

        // AcceptsPath covers files and settings.set and settings.reset, which take a setting's path.
        if (command.Operation == ApplicationCommand::None || command.Operation == ApplicationCommand::StopCommandScript ||
            command.HasDialog || command.ReplacesSong ||
            command.AcceptsPath || ReachesOutside(command.Operation))
        {
            return L"CommandRequestNever";
        }

        if (command.EditsSong && level != RequestLevel::Edit)
        {
            return L"CommandRequestEdits";
        }

        return {};
    }

    _Use_decl_annotations_
    commandkit::RequestPolicy MakeRequestPolicy(RequestLevel level, std::function<std::wstring()> currentTarget, std::function<std::wstring(std::wstring_view)> text)
    {
        if (!currentTarget || !text)
        {
            throw std::invalid_argument("A request policy needs the current target and a way to read its text.");
        }

        commandkit::RequestPolicy policy;
        // Read each time: a request checks its target again before each later step, and the song
        // may have changed while an earlier step waited.
        policy.checkTarget = [currentTarget, text](std::wstring const& named)
        {
            auto const target = currentTarget();
            return !target.empty() && named == target ? std::wstring{} : text(L"CommandRequestTarget");
        };
        policy.allow = [level, text](commandkit::CommandInfo const& info)
        {
            if (info.id == SequenceInspectionCommandId)
            {
                if (info.hasDialog || info.changesProject) { return text(L"CommandRequestNever"); }
                return level == RequestLevel::List ? text(L"CommandRequestListOnly") : std::wstring{};
            }
            auto const command = FindCommand(info.id);
            auto const key = command ? RequestRefusalKey(*command, level) : std::wstring_view{ L"CommandRequestNever" };
            return key.empty() ? std::wstring{} : text(key);
        };
        return policy;
    }

    _Use_decl_annotations_
    CommandEnablement CanRun(CommandInfo const& command, CommandContext const& context)
    {
        auto notEnabled = [](wchar_t const* key) { return CommandEnablement{ false, key }; };

        if ((command.Scope != CommandScope::Window || command.EditsSong) && context.Document == NoDocument)
        {
            return notEnabled(NoSongMessageKey);
        }

        if (command.Scope == CommandScope::Pane && context.FocusedPane != command.Pane)
        {
            return notEnabled(OtherPaneMessageKey);
        }

        if (command.Scope == CommandScope::Editor && !context.Editor)
        {
            return notEnabled(NoClipEditorMessageKey);
        }

        if (command.WaitsForGesture && context.GestureActive)
        {
            return notEnabled(GestureMessageKey);
        }

        return {};
    }

    _Use_decl_annotations_
    CommandEnablement AskAssistantEnablement(bool assistantShown)
    {
        return assistantShown ? CommandEnablement{} : CommandEnablement{ false, AssistantOffMessageKey };
    }

    _Use_decl_annotations_
    PlacementResolution ResolvePlacement(
        Sequence const& sequence,
        DocumentId openDocument,
        PlacementRef const& reference,
        std::wstring_view expectedTrackId)
    {
        PlacementResolution resolution{};

        if (reference.Document != openDocument || openDocument == NoDocument)
        {
            resolution.Problem = StaleReason::DocumentChanged;
            return resolution;
        }

        auto where = reference.IsEmpty() ? std::nullopt : FindPlacementById(sequence.Tracks, reference.Placement);
        if (!where)
        {
            resolution.Problem = StaleReason::ObjectGone;
            return resolution;
        }

        if (!expectedTrackId.empty() && where->TrackId != expectedTrackId)
        {
            resolution.Problem = StaleReason::TrackChanged;
        }

        resolution.Where = std::move(*where);
        return resolution;
    }

    _Use_decl_annotations_
    StaleReason CheckPreconditions(
        Sequence const& sequence,
        DocumentId openDocument,
        uint64_t openVersion,
        EditPreconditions const& preconditions)
    {
        if (preconditions.Document != openDocument || openDocument == NoDocument)
        {
            return StaleReason::DocumentChanged;
        }

        if (preconditions.Version && *preconditions.Version != openVersion)
        {
            return StaleReason::VersionChanged;
        }

        for (auto const& reference : preconditions.Placements)
        {
            auto resolution = ResolvePlacement(sequence, openDocument, reference, preconditions.ExpectedTrackId);
            if (!resolution.Resolved())
            {
                return resolution.Problem;
            }
        }

        for (auto const& id : preconditions.Tracks)
        {
            if (FindTrack(sequence, id) == nullptr)
            {
                return StaleReason::ObjectGone;
            }
        }

        if ((preconditions.Tempo && *preconditions.Tempo != sequence.Tempo) ||
            (preconditions.Meter && *preconditions.Meter != sequence.Meter))
        {
            return StaleReason::VersionChanged;
        }

        return StaleReason::None;
    }

    _Use_decl_annotations_
    StaleReason CheckDialogDocumentContext(
        Sequence const& sequence, DocumentId openDocument, uint64_t openVersion,
        CommandContext const& context, DialogContextScope scope)
    {
        if (scope == DialogContextScope::Host) { return StaleReason::None; }
        return CheckPreconditions(sequence, openDocument, openVersion, {
            .Document = context.Document,
            .Version = scope == DialogContextScope::Document ? std::nullopt : std::optional{ context.DocumentVersion },
        });
    }

    _Use_decl_annotations_
    StaleReason RevertPlacementLengthPreview(
        Sequence& sequence,
        DocumentId openDocument,
        PlacementRef const& reference,
        int64_t originalLength,
        int64_t previewLength)
    {
        auto const resolved = ResolvePlacement(sequence, openDocument, reference);

        if (!resolved.Resolved())
        {
            return resolved.Problem;
        }

        auto& placement = FindTrack(sequence, resolved.Where.TrackId)->Timeline[resolved.Where.Index];

        if (placement.Length != previewLength)
        {
            return StaleReason::VersionChanged;
        }

        placement.Length = originalLength;
        return StaleReason::None;
    }
}
