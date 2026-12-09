// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "StringResources.h"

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
            .GestureActive = GestureActive(),
            .Selection = m_selection.Snapshot(m_document.Id(), m_doc) };

        if (!m_editorClipId.empty())
        {
            context.Editor = seq::EditorContext{ m_document.Id(), m_editorClipId, m_editorTrackId };
            for (auto const& selected : context.Selection.Placements)
            {
                auto const resolved = seq::ResolvePlacement(m_doc, m_document.Id(), selected, m_editorTrackId);
                if (resolved.Resolved())
                {
                    auto const track = seq::FindTrack(m_doc, resolved.Where.TrackId);
                    if (track && track->Timeline[resolved.Where.Index].ClipId == m_editorClipId)
                    {
                        context.Editor->Placement = selected.Placement;
                        break;
                    }
                }
            }
        }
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
        if (context.Document != m_document.Id())
        {
            return { false, seq::StaleMessageKey(seq::StaleReason::DocumentChanged) };
        }

        auto const pending = m_mixerEdit.What != MixerEdit::Kind::None ||
            (m_generatorTextPending && m_generatorTextTimer != nullptr && m_generatorTextTimer.IsEnabled());
        switch (operation)
        {
        case seq::ApplicationCommand::Undo:
            return m_document.Journal.CanUndo() || pending ? seq::CommandEnablement{} : seq::CommandEnablement{ false, L"UndoNothing" };
        case seq::ApplicationCommand::Redo:
            return m_document.Journal.CanRedo() && !pending ? seq::CommandEnablement{} : seq::CommandEnablement{ false, L"RedoNothing" };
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
            if (request.Context.Document != m_document.Id())
            {
                complete(seq::CommandStale(seq::StaleReason::DocumentChanged));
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
                complete(CanReplaceDocument() ? NewDocument() : OpenInNewWindow(std::wstring{}));
                return;
            case seq::ApplicationCommand::OpenSample:
                complete(CanReplaceDocument() ? OpenSample() : OpenInNewWindow(std::wstring{}, true));
                return;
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
                    Play(m_position, complete);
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
}
