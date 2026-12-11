// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "AppEditCommand.h"
#include "AppSettingsCommand.h"
#include "StringResources.h"
#include "MixerSlots.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    void MainWindow::InitializeApplicationCommands(
        commandkit::CommandRegistry& registry, std::function<seq::CommandContext()> readContext)
    {
        auto const weak = get_weak();
        seq::ApplicationCommandHost host{};
        host.ReadContext = std::move(readContext);
        host.Capture = [weak](seq::ApplicationCommand operation, seq::CommandContext context)
        {
            if (seq::IsEditCommand(operation) && !seq::UsesShellCommand(operation, context))
            {
                if (auto strong = weak.get()) { return strong->CaptureEditCommandContext(std::move(context)); }
            }
            return context;
        };
        host.Enablement = [weak](seq::ApplicationCommand operation, seq::CommandContext const& context)
        {
            if (auto strong = weak.get())
            {
                return strong->ApplicationCommandEnablement(operation, context);
            }
            return seq::CommandEnablement{ false, seq::CanceledMessageKey(seq::CanceledReason::Closing) };
        };
        host.Run = [weak](seq::ApplicationCommandRequest request, seq::CommandCompletion complete)
        {
            if (auto strong = weak.get())
            {
                strong->RunApplicationCommand(std::move(request), complete);
            }
            else
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Closing));
            }
        };
        host.Text = [](std::wstring_view key) { return std::wstring{ res::GetString(key) }; };
        host.Report = [](std::wstring_view id, seq::CommandResult const& result) noexcept
        {
            try
            {
                auto const text = seq::DescribeForLog(id, result);
                if (result.Status == seq::CommandStatus::Failed)
                {
                    MIDIAPP_LOG_WARNING(text.c_str());
                }
                else if (!result.IsDone())
                {
                    MIDIAPP_LOG_INFO(text.c_str());
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report an application command result.")
        };
        host.Name = [weak](seq::ApplicationCommand operation, seq::CommandContext const&) -> std::wstring
        {
            if (auto strong = weak.get())
            {
                if (operation == seq::ApplicationCommand::Undo)
                {
                    auto name = strong->m_document.Journal.UndoName();
                    if (strong->m_mixerEdit.What != MixerEdit::Kind::None)
                    {
                        auto const& edit = strong->m_mixerEdit;
                        auto const key = edit.What == MixerEdit::Kind::Write ? L"UndoRecordAutomation" :
                            edit.What == MixerEdit::Kind::Point ? L"UndoEditAutomation" : nullptr;
                        name = key ? std::wstring{ res::GetString(key) } :
                            std::wstring{ res::FormatString(L"UndoMixerFormat", res::GetString(mixer::SlotFor(edit.Controller).NameKey)) };
                    }
                    else if (strong->ClipEditorHasPendingWords(true))
                    {
                        name = std::wstring{ res::GetString(L"UndoGeneratorSettings") };
                    }
                    else if (strong->m_generatorTextPending && strong->m_generatorTextTimer != nullptr &&
                        strong->m_generatorTextTimer.IsEnabled() && strong->m_generatorTextClip == strong->m_editorClipId)
                    {
                        auto const clip = seq::FindClip(strong->m_doc, strong->m_generatorTextClip);
                        if (clip && clip->Generator && clip->Generator->Text != *strong->m_generatorTextPending)
                        {
                            name = std::wstring{ res::GetString(L"UndoGeneratorSettings") };
                        }
                    }
                    if (!name.empty()) { return std::wstring{ res::FormatString(L"UndoFormat", name) }; }
                }
                else if (operation == seq::ApplicationCommand::Redo)
                {
                    auto const name = strong->m_document.Journal.RedoName();
                    if (!name.empty()) { return std::wstring{ res::FormatString(L"RedoFormat", name) }; }
                }
            }
            return {};
        };

        auto bindings = std::make_unique<seq::AppCommandBindings>(registry, std::move(host));
        auto const result = bindings->Register();
        if (!result.IsDone())
        {
            MIDIAPP_LOG_WARNING(seq::DescribeForLog(L"application.registerCommands", result).c_str());
            ShowMessage(res::GetString(result.MessageKey));
            return;
        }
        m_applicationCommands = std::move(bindings);
    }

    seq::CommandContext MainWindow::CaptureApplicationCommandContext() const
    {
        seq::CommandContext context{
            .Document = m_document.Id(),
            .DocumentVersion = m_version,
            .ReadOnly = m_readOnly,
            .GestureActive = GestureActive() || (m_appearanceSettings && m_appearanceSettings->ColorEditActive()),
            .Selection = m_selection.Snapshot(m_document.Id(), m_doc) };

        context.Editing = CaptureEditing();
        context.Editor = context.Editing->SelectedNotesEditor;
        return context;
    }

    _Use_decl_annotations_
    seq::CommandEnablement MainWindow::ApplicationCommandEnablement(
        seq::ApplicationCommand operation, seq::CommandContext const& context)
    {
        if (m_closing)
        {
            return { false, seq::CanceledMessageKey(seq::CanceledReason::Closing) };
        }
        if (seq::IsSettingsCommand(operation))
        {
            if (!m_appearanceSettings) { return { false, seq::SettingsUnavailableMessageKey }; }
            return m_appearanceSettings->ColorEditActive() ?
                seq::CommandEnablement{ false, seq::GestureMessageKey } : seq::CommandEnablement{};
        }
        if (context.Document != m_document.Id())
        {
            return { false, seq::StaleMessageKey(seq::StaleReason::DocumentChanged) };
        }
        if (seq::IsEditCommand(operation))
        {
            if (context.DocumentVersion != m_version)
            {
                return { false, seq::StaleMessageKey(seq::StaleReason::VersionChanged) };
            }
            return seq::EditCommandEnablement(operation, context);
        }

        // Only Undo and Redo ask, because a Settings page's check looks through its controls.
        auto const pending = [this]()
        {
            return m_mixerEdit.What != MixerEdit::Kind::None || ClipEditorHasPendingWords() ||
                (m_generatorTextPending && m_generatorTextTimer != nullptr && m_generatorTextTimer.IsEnabled()) ||
                SettingsStatePagesHaveUnkept();
        };
        switch (operation)
        {
        case seq::ApplicationCommand::RunCommandScript:
            return m_scriptDialog || m_scriptRun ? seq::CommandEnablement{ false, L"ScriptAlreadyOpen" } :
                seq::CommandEnablement{};
        case seq::ApplicationCommand::StopCommandScript:
            return m_scriptRun ? seq::CommandEnablement{} : seq::CommandEnablement{ false, L"ScriptNotRunning" };
        case seq::ApplicationCommand::Undo:
            return m_document.Journal.HistoryEnablement(true, pending());
        case seq::ApplicationCommand::Redo:
            return m_document.Journal.HistoryEnablement(false, pending());
        case seq::ApplicationCommand::Record:
            if (!m_recording && m_engine == nullptr) { return { false, L"MidiNotReady" }; }
            if (!m_recording && m_armed.empty()) { return { false, L"RecordNothingArmed" }; }
            break;
        case seq::ApplicationCommand::Capture:
        {
            std::scoped_lock guard{ m_inputLock };
            if (std::none_of(m_heard.begin(), m_heard.end(), [](auto const& entry) { return !entry.second.empty(); }))
            {
                return { false, L"CaptureNothing" };
            }
            break;
        }
        case seq::ApplicationCommand::ExportLyrics:
            if (!m_doc.Lyrics || m_doc.Lyrics->Syllables.empty()) { return { false, L"LyricsNothingToExport" }; }
            break;
        case seq::ApplicationCommand::SpeedSlower:
        case seq::ApplicationCommand::SpeedFaster:
        case seq::ApplicationCommand::SpeedNormal:
            if (m_engine == nullptr) { return { false, L"MidiNotReady" }; }
            if (m_engine->IsFollowing()) { return { false, L"LiveTempoFollowing" }; }
            break;
        case seq::ApplicationCommand::AddTrack:
            if (context.DocumentVersion != m_version)
            {
                return { false, seq::StaleMessageKey(seq::StaleReason::VersionChanged) };
            }
            if (!context.Editing) { return { false, seq::EditTargetMessageKey }; }
            if (!context.Editing->Arrangement.TrackId.empty() &&
                !seq::FindTrack(m_doc, context.Editing->Arrangement.TrackId))
            {
                return { false, seq::StaleMessageKey(seq::StaleReason::ObjectGone) };
            }
            break;
        default:
            break;
        }
        return {};
    }

    _Use_decl_annotations_
    void MainWindow::RunApplicationCommand(seq::ApplicationCommandRequest request, seq::CommandCompletion complete) noexcept
    {
        try
        {
            if (m_closing)
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                return;
            }
            if (seq::IsSettingsCommand(request.Operation))
            {
                auto const adapter = m_appearanceSettings;
                auto result = adapter ? seq::RunSettingsCommand(*adapter, m_settingsStore, request) :
                    seq::CommandNotAvailable(seq::SettingsUnavailableMessageKey);
                if (!result.IsDone() && !m_closing) { ShowMessage(res::GetString(result.MessageKey)); }
                complete(std::move(result));
                return;
            }
            if (request.Context.Document != m_document.Id())
            {
                complete(seq::CommandStale(seq::StaleReason::DocumentChanged));
                return;
            }
            if (seq::IsEditCommand(request.Operation))
            {
                RunEditCommand(std::move(request), complete);
                return;
            }

            switch (request.Operation)
            {
            case seq::ApplicationCommand::Undo:
                complete(Undo());
                return;
            case seq::ApplicationCommand::Redo:
                complete(Redo());
                return;
            case seq::ApplicationCommand::New:
            case seq::ApplicationCommand::OpenSample:
            {
                auto prepared = PrepareSongTransition();
                if (!prepared.IsDone())
                {
                    complete(std::move(prepared));
                    return;
                }
                if (request.Operation == seq::ApplicationCommand::New)
                {
                    complete(CanReplaceDocument() ? NewDocument() : OpenInNewWindow(std::wstring{}));
                }
                else
                {
                    complete(CanReplaceDocument() ? OpenSample() : OpenInNewWindow(std::wstring{}, true));
                }
                return;
            }
            case seq::ApplicationCommand::Open:
            {
                auto path = request.Arguments.Path.value_or(std::wstring{});
                if (!request.Arguments.Path)
                {
                    path = ShowFileDialog(false, std::wstring{}, {
                        { std::wstring{ res::GetString(L"FileTypeSequence") }, L"*.midisequence" },
                        { std::wstring{ res::GetString(L"FileTypeAllMidi") }, L"*.midisequence;*.mid;*.midi;*.kar;*.rmi;*.smf;*.midi2" },
                        { std::wstring{ res::GetString(L"FileTypeDawProject") }, L"*.dawproject" },
                        { std::wstring{ res::GetString(L"FileTypeMusicXml") }, L"*.musicxml;*.mxl;*.xml" },
                        { std::wstring{ res::GetString(L"FileTypeCapture") }, L"*.csv" } });
                }
                if (path.empty())
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Person));
                    return;
                }
                if (m_closing || request.Context.Document != m_document.Id())
                {
                    complete(m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                        seq::CommandStale(seq::StaleReason::DocumentChanged));
                    return;
                }

                auto prepared = PrepareSongTransition();
                if (!prepared.IsDone())
                {
                    complete(std::move(prepared));
                    return;
                }

                auto const extension = std::filesystem::path{ path }.extension().wstring();
                if (_wcsicmp(extension.c_str(), L".midisequence") != 0)
                {
                    ImportFile(path, complete);
                }
                else if (CanReplaceDocument())
                {
                    OpenFileAsync(std::move(path), complete);
                }
                else
                {
                    complete(OpenInNewWindow(path));
                }
                return;
            }
            case seq::ApplicationCommand::OpenRecent:
                if (request.Arguments.Path) { OpenRecentSequence(*request.Arguments.Path, complete); }
                else { ShowRecentSequences(complete); }
                return;
            case seq::ApplicationCommand::Save:
            case seq::ApplicationCommand::SaveAs:
                SaveAsync(request.Operation == seq::ApplicationCommand::SaveAs, complete, request.Context.Document);
                return;
            case seq::ApplicationCommand::PlayStop:
                if (request.Arguments.On.value_or(m_engine == nullptr || !m_engine->IsPlaying()))
                {
                    PlayFromPlayhead(complete);
                }
                else
                {
                    complete(Stop());
                }
                return;
            case seq::ApplicationCommand::Stop:
                complete(Stop());
                return;
            case seq::ApplicationCommand::Record:
                complete(request.Arguments.On.value_or(!m_recording.load()) ? StartRecording() : StopRecording());
                return;
            case seq::ApplicationCommand::Capture:
                complete(CapturePlayed());
                return;
            case seq::ApplicationCommand::GoToStart:
                complete(GoToTick(0));
                return;
            case seq::ApplicationCommand::GoToSongEnd:
                complete(GoToSongEnd());
                return;
            case seq::ApplicationCommand::StepBarBack:
            case seq::ApplicationCommand::StepBarForward:
                complete(StepBar(request.Operation == seq::ApplicationCommand::StepBarForward));
                return;
            case seq::ApplicationCommand::SpeedSlower:
            case seq::ApplicationCommand::SpeedFaster:
                complete(StepPlaybackSpeed(request.Operation == seq::ApplicationCommand::SpeedFaster ? 1 : -1));
                return;
            case seq::ApplicationCommand::SpeedNormal:
                complete(SetPlaybackSpeed(seq::TempoScale::Normal));
                return;
            case seq::ApplicationCommand::SetLoop:
                complete(SetLoop(request.Arguments.On.value_or(!LoopToggle().IsChecked().Value())));
                return;
            case seq::ApplicationCommand::TapTempo:
                complete(TapTempoNow());
                return;
            case seq::ApplicationCommand::AddTrack:
                complete(AddTrack(false, request.Context));
                return;
            case seq::ApplicationCommand::ImportStandardMidiFile:
            case seq::ApplicationCommand::ImportClipFile:
            case seq::ApplicationCommand::ImportDawProject:
            case seq::ApplicationCommand::ImportMusicXml:
            case seq::ApplicationCommand::ImportCapture:
            case seq::ApplicationCommand::ExportStandardMidiFile:
            case seq::ApplicationCommand::ExportClipFiles:
            case seq::ApplicationCommand::ExportDawProject:
            case seq::ApplicationCommand::ExportMusicXml:
            case seq::ApplicationCommand::ExportLyrics:
                RunFileCommand(std::move(request), complete);
                return;
            case seq::ApplicationCommand::SetKeyAndChordsShown:
                // Like the row's own Hide: the row's keys and chords stay in the song while it's hidden.
                complete(request.Arguments.On.value_or(!KeyAndChordsShown()) ? ShowHarmonyRow() : HideHarmonyRow());
                return;
            case seq::ApplicationCommand::SetLauncherShown:
                complete(SetLauncherVisible(request.Arguments.On.value_or(!LauncherShown())));
                return;
            case seq::ApplicationCommand::ShowCommandPalette:
                complete(ShowCommandPalette(request.Context));
                return;
            case seq::ApplicationCommand::RunCommandScript:
                ShowScriptEditor(std::move(request.Context), complete);
                return;
            case seq::ApplicationCommand::StopCommandScript:
                if (!m_scriptRun) { complete(seq::CommandNotAvailable(L"ScriptNotRunning")); return; }
                m_scriptRun->Cancel();
                complete(seq::CommandDone());
                return;
            case seq::ApplicationCommand::RecordPerformance:
                complete(SetRecordPerformance(request.Arguments.On.value_or(!m_performanceOn)));
                return;
            default:
                complete(seq::CommandNotAvailable(seq::CommandUnknownMessageKey));
                return;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to run an application command.")

        complete(seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Running the application command threw."));
    }

    _Use_decl_annotations_
    std::shared_ptr<seq::ApplicationCommandInvocation> MainWindow::InvokeApplicationCommand(
        std::wstring_view id, commandkit::Source source, seq::ApplicationCommandArguments arguments)
    {
        if (m_applicationCommands)
        {
            auto invocation = m_applicationCommands->Invoke(id, source, std::move(arguments));
            if (!m_closing && !invocation->HandlerStarted && invocation->Result && !invocation->Result->IsDone())
            {
                ShowMessage(res::GetString(invocation->Result->MessageKey));
            }
            return invocation;
        }

        auto invocation = std::make_shared<seq::ApplicationCommandInvocation>();
        invocation->Id = id;
        invocation->Result = seq::CommandNotAvailable(seq::CommandUnknownMessageKey);
        MIDIAPP_LOG_WARNING(seq::DescribeForLog(id, *invocation->Result).c_str());
        ShowMessage(res::GetString(invocation->Result->MessageKey));
        return invocation;
    }

    _Use_decl_annotations_
    std::shared_ptr<seq::ApplicationCommandInvocation> MainWindow::InvokeApplicationCommandInContext(
        std::wstring_view id, commandkit::Source source, seq::CommandContext context, seq::ApplicationCommandArguments arguments)
    {
        if (!m_applicationCommands)
        {
            return InvokeApplicationCommand(id, source, std::move(arguments));
        }

        auto invocation = m_applicationCommands->InvokeInContext(id, source, std::move(context), std::move(arguments));
        if (!m_closing && !invocation->HandlerStarted && invocation->Result && !invocation->Result->IsDone())
        {
            ShowMessage(res::GetString(invocation->Result->MessageKey));
        }
        return invocation;
    }
}
