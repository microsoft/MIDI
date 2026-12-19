// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "StringResources.h"

namespace winrt::midisequencer::implementation
{
    namespace
    {
        std::optional<seq::NativeTextCommand> NativeOperation(_In_ seq::ApplicationCommand operation) noexcept
        {
            switch (operation)
            {
            case seq::ApplicationCommand::Undo: return seq::NativeTextCommand::Undo;
            case seq::ApplicationCommand::Redo: return seq::NativeTextCommand::Redo;
            case seq::ApplicationCommand::Cut: return seq::NativeTextCommand::Cut;
            case seq::ApplicationCommand::Copy: return seq::NativeTextCommand::Copy;
            case seq::ApplicationCommand::Paste: return seq::NativeTextCommand::Paste;
            case seq::ApplicationCommand::Delete: return seq::NativeTextCommand::Delete;
            case seq::ApplicationCommand::SelectAll: return seq::NativeTextCommand::SelectAll;
            default: return std::nullopt;
            }
        }
    }

    void MainWindow::InitializeShellCommands()
    {
        if (!m_applicationCommands) { return; }
        m_shellInformationCommands = std::make_unique<seq::ShellInformationCommands>();
        auto const weak = get_weak();
        seq::ApplicationCommandShell callbacks{};
        callbacks.Enablement = [weak](seq::ApplicationCommand operation, seq::CommandContext const& context)
        {
            if (auto window = weak.get()) { return window->ShellCommandEnablement(operation, context); }
            return seq::CommandEnablement{ false, seq::CanceledMessageKey(seq::CanceledReason::Closing) };
        };
        callbacks.Run = [weak](seq::ApplicationCommandRequest request, seq::CommandCompletion complete)
        {
            if (auto window = weak.get()) { window->RunShellCommand(std::move(request), complete); }
            else { complete(seq::CommandCanceled(seq::CanceledReason::Closing)); }
        };
        callbacks.Name = [](seq::ApplicationCommand operation, seq::CommandContext const&) -> std::wstring
        {
            // Text history names belong to the control, never the song's retained selection.
            for (auto const& info : seq::MappedCommands())
            {
                if (info.Operation == operation) { return std::wstring{ ::midisequencer::resources::GetString(info.NameKey) }; }
            }
            return {};
        };
        m_applicationCommands->SetShellCallbacks(std::move(callbacks));
    }

    _Use_decl_annotations_
    seq::CommandEnablement MainWindow::ShellCommandEnablement(
        seq::ApplicationCommand operation, seq::CommandContext const& context)
    {
        if (m_closing) { return { false, seq::CanceledMessageKey(seq::CanceledReason::Closing) }; }
        if (context.Focus == seq::FocusedPart::Text)
        {
            if (auto const native = NativeOperation(operation))
            {
                return m_nativeTextCommands ? m_nativeTextCommands->Enablement(*native, context.NativeTextTarget) :
                    seq::CommandEnablement{ false, L"ShellTextTargetUnavailable" };
            }
        }
        auto const root = m_shellCommandTargets.Resolve(context.ShellTarget);
        if (!IsShellCommandTargetCurrent(context, root)) { return { false, L"ShellHostUnavailable" }; }
        switch (seq::ShellHandlerFor(operation))
        {
        case seq::ShellCommandHandler::Layout:
            return ShellPanesReady() && m_shellLayoutStore && m_defaultShellLayout && !m_shellLayoutFinalized ?
                seq::CommandEnablement{} : seq::CommandEnablement{ false, L"ShellHostUnavailable" };
        case seq::ShellCommandHandler::EventList:
        case seq::ShellCommandHandler::Chords:
        case seq::ShellCommandHandler::StageView:
            return ShellPanesReady() ? seq::CommandEnablement{} : seq::CommandEnablement{ false, L"ShellHostUnavailable" };
        case seq::ShellCommandHandler::Settings:
        case seq::ShellCommandHandler::SettingsTab:
            return ShellPanesReady() && m_settingsWindow ? seq::CommandEnablement{} :
                seq::CommandEnablement{ false, L"ShellHostUnavailable" };
        case seq::ShellCommandHandler::CloseWindow:
            return {};
        case seq::ShellCommandHandler::Dialog:
            if (operation == seq::ApplicationCommand::DrawLaneLine || operation == seq::ApplicationCommand::FillLaneWithShape)
            {
                return ShapeCommandLane(root).has_value() ? seq::CommandEnablement{} : seq::CommandEnablement{ false, L"LaneShapeNoLane" };
            }
            return operation == seq::ApplicationCommand::AskAssistant ?
                seq::AskAssistantEnablement(seq::AppSettings::Current().ShowAssistant()) : seq::CommandEnablement{};
        case seq::ShellCommandHandler::Information:
            return m_shellInformationCommands ? seq::CommandEnablement{} :
                seq::CommandEnablement{ false, seq::CommandShellMessageKey };
        case seq::ShellCommandHandler::None:
        default:
            return { false, seq::CommandShellMessageKey };
        }
    }

    _Use_decl_annotations_
    void MainWindow::RunShellCommand(seq::ApplicationCommandRequest request, seq::CommandCompletion complete) noexcept
    {
        seq::CommandCompletion finished{};
        try
        {
            if (m_closing)
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                return;
            }
            if (request.Context.Focus == seq::FocusedPart::Text)
            {
                if (auto const native = NativeOperation(request.Operation))
                {
                    if (m_nativeTextCommands) { m_nativeTextCommands->Run(*native, request.Context.NativeTextTarget, complete); }
                    else { complete(seq::CommandNotAvailable(L"ShellTextTargetUnavailable")); }
                    return;
                }
            }
            auto const root = m_shellCommandTargets.Resolve(request.Context.ShellTarget);
            if (!IsShellCommandTargetCurrent(request.Context, root))
            {
                complete(request.Context.ShellTarget && request.Context.ShellTarget->Id ?
                    seq::CommandStale(seq::StaleReason::ObjectGone) : seq::CommandNotAvailable(L"ShellHostUnavailable"));
                return;
            }
            switch (seq::ShellHandlerFor(request.Operation))
            {
            case seq::ShellCommandHandler::CloseWindow:
                // A successful close deliberately invalidates its originating root.
                RequestWindowClose(complete);
                return;
            case seq::ShellCommandHandler::EventList:
                complete(OpenShellPane(L"pane.eventList"));
                return;
            case seq::ShellCommandHandler::Chords:
                complete(request.Operation == seq::ApplicationCommand::ShowKey ? OpenKeyPane() : OpenChordsPane());
                return;
            case seq::ShellCommandHandler::StageView:
                complete(RunStageF11(request.Context.FocusedPane == L"pane.stage"));
                return;
            case seq::ShellCommandHandler::Layout:
            {
                auto result = RunShellLayoutCommand(request);
                ReportShellDialogResult(result);
                // A completed Apply may intentionally remove the requesting host.
                complete(std::move(result));
                return;
            }
            case seq::ShellCommandHandler::Settings:
            {
                auto result = ToggleShellSettings();
                ReportShellDialogResult(result);
                // Closing the Settings window from its own keys removes the requesting host.
                complete(std::move(result));
                return;
            }
            case seq::ShellCommandHandler::SettingsTab:
            {
                auto const tab = seq::SettingsTabForCommand(request.Operation);
                auto result = tab ? OpenShellSettingsTab(tab) : seq::CommandNotAvailable(seq::CommandShellMessageKey);
                ReportShellDialogResult(result);
                complete(std::move(result));
                return;
            }
            case seq::ShellCommandHandler::Dialog:
                break;
            case seq::ShellCommandHandler::Information:
                if (m_shellInformationCommands) { break; }
                complete(seq::CommandNotAvailable(seq::CommandShellMessageKey));
                return;
            case seq::ShellCommandHandler::None:
            default:
                complete(seq::CommandNotAvailable(seq::CommandShellMessageKey));
                return;
            }
            finished = seq::CommandCompletion{ [weak = get_weak(), context = request.Context, complete](seq::CommandResult result) noexcept
            {
                try
                {
                    auto const window = weak.get();
                    if (result.IsDone())
                    {
                        if (!window || window->m_closing) { result = seq::CommandCanceled(seq::CanceledReason::Closing); }
                        else if (!window->IsShellCommandTargetCurrent(context, window->m_shellCommandTargets.Resolve(context.ShellTarget)))
                        {
                            result = seq::CommandStale(seq::StaleReason::ObjectGone);
                        }
                    }
                    if (window) { window->ReportShellDialogResult(result); }
                    complete(std::move(result));
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                    try { complete(seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Finishing a shell command failed.")); }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to report a shell command completion failure.")
                }
            } };
            if (request.Operation == seq::ApplicationCommand::ShowRemoteControl) { ShowRemoteControlDialog(root, request.Context, finished); }
            else if (request.Operation == seq::ApplicationCommand::ShowSequenceInfo) { ShowSequenceInfo(root, request.Context, finished); }
            else if (request.Operation == seq::ApplicationCommand::ShowPositionEntry) { ShowPositionEntry(root, request.Context, finished); }
            else if (request.Operation == seq::ApplicationCommand::ShowSetlist) { ShowSetlist(root, request.Context, finished); }
            else if (request.Operation == seq::ApplicationCommand::ShowLyrics) { ShowLyricsEditor(root, request.Context, finished); }
            else if (request.Operation == seq::ApplicationCommand::ShowTransposeSource) { ShowSetTransposeSource(root, request.Context, false, finished); }
            else if (request.Operation == seq::ApplicationCommand::AskAssistant) { ShowSongAssistant(root, request.Context, finished); }
            else if (request.Operation == seq::ApplicationCommand::DrawLaneLine) { RunLaneShapeCommand(false, root, request.Context, finished); }
            else if (request.Operation == seq::ApplicationCommand::FillLaneWithShape) { RunLaneShapeCommand(true, root, request.Context, finished); }
            else if (request.Operation == seq::ApplicationCommand::OnlineHelp) { m_shellInformationCommands->OpenHelp(finished); }
            else { m_shellInformationCommands->ShowAbout(root, finished); }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            try
            {
                auto result = seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Running a shell command failed.");
                if (finished) { finished(std::move(result)); }
                else
                {
                    ReportShellDialogResult(result);
                    complete(std::move(result));
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report a shell command failure.")
        }
    }
}
