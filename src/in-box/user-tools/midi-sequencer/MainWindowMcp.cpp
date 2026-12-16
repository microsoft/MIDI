// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "DockManager.h"
#include "McpPipe.h"
#include "McpControl.h"
#include "McpProtocol.h"
#include "McpSettingsView.h"
#include "SequencerAutomation.h"
#include "StringResources.h"
#include <deque>

namespace midisequencer
{
    struct McpState
    {
        struct Connection
        {
            std::shared_ptr<commandkit::mcp::PipePeer> Peer;
            std::shared_ptr<commandkit::mcp::Session> Session;
        };
        std::shared_ptr<commandkit::mcp::ConsentStore> Consent;
        commandkit::mcp::ControlOwner Control;
        // This belongs to the window, not a peer or a listener generation.
        std::shared_ptr<commandkit::mcp::ExecutionBudget> Executions{ std::make_shared<commandkit::mcp::ExecutionBudget>() };
        commandkit::mcp::PipeServer Pipe;
        std::map<uint64_t, Connection> Connections;
        std::deque<std::pair<uint64_t, commandkit::mcp::ClientIdentity>> Prompts;
        std::vector<std::weak_ptr<settingskit::ui::McpSettingsTab>> Views;
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer Timer{ nullptr };
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer::Tick_revoker Tick;
        winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog{ nullptr };
        uint64_t DialogToken{}, Generation{};
        bool Closed{}, Ready{}, Wanted{}, NeedsReset{};
        std::wstring Error;
    };
}

namespace
{
    void SaveMcpEnabled(_In_ std::shared_ptr<midisequencer::McpState> const& state, _In_ bool enabled)
    {
        state->Control.Run([&] { midisequencer::AppSettings::Current().McpEnabled(enabled); });
    }

    void RefreshMcpViews(_In_ std::shared_ptr<midisequencer::McpState> const& state) noexcept
    {
        try
        {
            std::erase_if(state->Views, [](auto const& view) { return view.expired(); });
            auto const views = state->Views;
            for (auto const& weak : views)
            {
                if (auto const view = weak.lock()) { view->Refresh(); }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh MCP permission views.")
    }

    void CloseMcpConnections(_In_ std::shared_ptr<midisequencer::McpState> const& state) noexcept
    {
        auto connections = std::move(state->Connections);
        state->Connections.clear();
        for (auto const& [id, connection] : connections)
        {
            connection.Session->Close();
            connection.Peer->Close();
        }
    }

    void DismissMcpPrompt(_In_ std::shared_ptr<midisequencer::McpState> const& state) noexcept
    {
        try { if (state->Dialog) { state->Dialog.Hide(); } }
        MIDIAPP_CATCH_AND_LOG(L"Unable to dismiss an MCP permission prompt.")
    }
}

namespace winrt::midisequencer::implementation
{
    namespace res = ::midisequencer::resources;

    void MainWindow::InitializeMcp()
    {
        auto const weak = get_weak();
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, m_mcp);
        THROW_HR_IF(E_UNEXPECTED, !seq::RegisterSequenceInspection(m_commandRegistry, [weak]
        {
            seq::SequenceInspection result;
            auto const window = weak.get();
            if (!window || window->m_closing) { return result; }
            result.Document = window->m_document.Id();
            result.Version = window->m_version;
            result.Name = window->m_doc.Name;
            result.Tracks = static_cast<int64_t>(seq::CountTracks(window->m_doc));
            result.Clips = static_cast<int64_t>(window->m_doc.Clips.size());
            result.Scenes = static_cast<int64_t>(window->m_doc.Scenes.size());
            result.SelectedPlacements = static_cast<int64_t>(window->m_selection.Clips(window->m_doc).size());
            result.SelectedTrack = window->m_selection.TrackId;
            result.ReadOnly = window->m_readOnly;
            result.CanUndo = window->m_document.Journal.CanUndo();
            result.CanRedo = window->m_document.Journal.CanRedo();
            return result;
        }, [](std::wstring_view key) { return std::wstring{ res::GetString(key) }; }));

        m_mcp = std::make_shared<seq::McpState>();
        auto const state = m_mcp;
        state->Consent = std::make_shared<commandkit::mcp::ConsentStore>(
            [weak](uint64_t token, commandkit::mcp::ClientIdentity const& client)
            {
                auto const window = weak.get();
                THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing || !window->m_mcp ||
                    window->m_mcp->Closed || !window->m_mcp->Control.Owns());
                auto const state = window->m_mcp;
                std::erase_if(state->Prompts, [&](auto const& item) { return !state->Consent->Pending(item.first); });
                state->Prompts.emplace_back(token, client);
                window->ShowNextMcpPrompt();
            },
            [weak](std::wstring const& value)
            {
                auto const window = weak.get();
                THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing || !window->m_mcp || window->m_mcp->Closed);
                try { window->m_mcp->Control.Run([&] { seq::AppSettings::Current().McpApprovals(value); }); }
                catch (...)
                {
                    window->ReportMcpProblem(L"McpApprovalSaveFailed");
                    throw;
                }
            });
        state->Timer = DispatcherQueue().CreateTimer();
        state->Timer.Interval(std::chrono::seconds(1));
        state->Timer.IsRepeating(true);
        state->Tick = state->Timer.Tick(winrt::auto_revoke, [weak](auto const&, auto const&) noexcept
        {
            if (auto window = weak.get()) { window->TickMcp(); }
        });
        try
        {
            if (!state->Control.Start([] { return commandkit::mcp::TryAcquireControlLease(L"midi-sequencer"); }, [&]
            {
                state->Consent->Load(seq::AppSettings::Current().McpApprovals());
                state->Wanted = seq::AppSettings::Current().McpEnabled();
            }))
            {
                state->Error = res::GetString(L"McpControlUnavailable");
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            state->NeedsReset = state->Control.Owns();
            state->Wanted = false;
            ReportMcpProblem(state->Control.Owns() ? L"McpSettingsInvalid" : L"McpControlFailed");
        }
    }

    void MainWindow::StartMcp() noexcept
    {
        if (!m_mcp || m_mcp->Closed || m_closing) { return; }
        m_mcp->Ready = true;
        if (!m_mcp->Control.Owns() || !m_mcp->Wanted || m_mcp->NeedsReset) { return; }
        try { SetMcpEnabled(true, false); }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start the saved MCP listener.")
    }

    _Use_decl_annotations_
    void MainWindow::ReportMcpProblem(std::wstring_view key) noexcept
    {
        try
        {
            if (m_mcp)
            {
                m_mcp->Error = res::GetString(key);
                RefreshMcpViews(m_mcp);
            }
            if (!m_closing) { ShowMessage(res::GetString(key)); }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to report an MCP access problem.")
    }

    _Use_decl_annotations_
    void MainWindow::SetMcpEnabled(bool enabled, bool persist)
    {
        auto const state = m_mcp;
        THROW_HR_IF(RO_E_CLOSED, !state || state->Closed || m_closing);
        THROW_HR_IF(E_ACCESSDENIED, !state->Control.Owns());
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, enabled && (!state->Ready || state->NeedsReset));
        bool savedEnable{};
        try
        {
            ++state->Generation;
            state->Consent->SetEnabled(false);
            state->Timer.Stop();
            state->Pipe.Stop();
            CloseMcpConnections(state);
            state->Prompts.clear();
            DismissMcpPrompt(state);
            state->Wanted = false;
            if (enabled)
            {
                auto const weak = get_weak();
                auto const generation = state->Generation;
                auto const queue = DispatcherQueue();
                commandkit::mcp::PipeCallbacks callbacks;
                callbacks.dispatch = [queue](std::function<void()> action)
                {
                    return queue.TryEnqueue([action = std::move(action)]() noexcept
                    {
                        try { action(); }
                        MIDIAPP_CATCH_AND_LOG(L"An MCP dispatch callback failed.")
                    });
                };
                callbacks.connected = [weak, generation](std::shared_ptr<commandkit::mcp::PipePeer> peer, std::wstring identity)
                {
                    auto const window = weak.get();
                    if (!window || window->m_closing || !window->m_mcp || window->m_mcp->Closed ||
                        window->m_mcp->Generation != generation || !window->m_mcp->Control.Owns() ||
                        !window->m_mcp->Consent->Enabled())
                    {
                        peer->Close();
                        return;
                    }
                    auto const current = window->m_mcp;
                    try
                    {
                        auto target = [weak]
                        {
                            auto const owner = weak.get();
                            return owner && !owner->m_closing ? std::to_wstring(owner->m_document.Id()) : std::wstring{};
                        };
                        commandkit::mcp::ServerOptions options;
                        options.name = L"windows-midi-sequencer";
                        options.version = L"1";
                        options.target = target;
                        options.executions = current->Executions;
                        options.policy = [weak, target]
                        {
                            return seq::MakeMcpRequestPolicy(target, [weak]
                            {
                                auto const owner = weak.get();
                                return owner && !owner->m_closing ? owner->ReadApplicationCommandContext() : seq::CommandContext{};
                            }, [](std::wstring_view key) { return std::wstring{ res::GetString(key) }; });
                        };
                        auto session = std::make_shared<commandkit::mcp::Session>(
                            window->m_commandRegistry, current->Consent, std::move(options), std::move(identity),
                            [peer](std::wstring message)
                            {
                                if (!peer->Send(message)) { peer->Close(); }
                            });
                        current->Connections.emplace(peer->Id(), seq::McpState::Connection{ peer, std::move(session) });
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                        peer->Close();
                        window->ReportMcpProblem(L"McpConnectionFailed");
                    }
                };
                callbacks.message = [weak, generation](std::shared_ptr<commandkit::mcp::PipePeer> peer, std::wstring message)
                {
                    auto const window = weak.get();
                    if (!window || window->m_closing || !window->m_mcp || window->m_mcp->Closed ||
                        window->m_mcp->Generation != generation || !window->m_mcp->Control.Owns() ||
                        !window->m_mcp->Consent->Enabled())
                    {
                        peer->Close();
                        return;
                    }
                    auto const found = window->m_mcp->Connections.find(peer->Id());
                    if (found == window->m_mcp->Connections.end()) { peer->Close(); return; }
                    auto const session = found->second.Session;
                    session->Receive(message);
                };
                callbacks.closed = [weak, generation](uint64_t id)
                {
                    auto const window = weak.get();
                    if (!window || !window->m_mcp || window->m_mcp->Generation != generation) { return; }
                    auto entry = window->m_mcp->Connections.extract(id);
                    if (!entry.empty()) { entry.mapped().Session->Close(); }
                };
                state->Pipe.Start(L"midi-sequencer", std::move(callbacks));
                if (persist) { SaveMcpEnabled(state, true); savedEnable = true; }
                state->Consent->SetEnabled(true);
                state->Timer.Start();
                state->Wanted = true;
            }
            else if (persist) { SaveMcpEnabled(state, false); }
            state->Error.clear();
            RefreshMcpViews(state);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ++state->Generation;
            state->Pipe.Stop();
            CloseMcpConnections(state);
            state->Wanted = false;
            auto unsavedDisable = !enabled && persist;
            if (savedEnable)
            {
                try { SaveMcpEnabled(state, false); }
                catch (...) { LOG_CAUGHT_EXCEPTION(); unsavedDisable = true; }
            }
            if (unsavedDisable) { state->NeedsReset = true; }
            try { state->Consent->SetEnabled(false); state->Timer.Stop(); }
            MIDIAPP_CATCH_AND_LOG(L"Unable to finish disabling MCP after a failure.")
            ReportMcpProblem(unsavedDisable ? L"McpDisableSaveFailed" : L"McpEnableFailed");
            throw;
        }
    }

    void MainWindow::TickMcp() noexcept
    {
        auto const state = m_mcp;
        if (!state || state->Closed || m_closing || !state->Control.Owns()) { return; }
        try
        {
            state->Consent->Expire(commandkit::mcp::ConsentStore::Clock::now());
            if (state->DialogToken && !state->Consent->Pending(state->DialogToken)) { DismissMcpPrompt(state); }
            ShowNextMcpPrompt();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ReportMcpProblem(L"McpConnectionFailed");
        }
    }

    void MainWindow::ShowNextMcpPrompt() noexcept
    {
        auto const state = m_mcp;
        if (!state || state->Closed || m_closing || !state->Control.Owns() || state->DialogToken) { return; }
        uint64_t startingToken{};
        try
        {
            std::erase_if(state->Prompts, [&](auto const& item) { return !state->Consent->Pending(item.first); });
            if (state->Prompts.empty()) { return; }
            auto item = std::move(state->Prompts.front());
            state->Prompts.pop_front();
            state->DialogToken = item.first;
            startingToken = item.first;
            [](winrt::weak_ref<MainWindow> weak, std::shared_ptr<seq::McpState> state,
                uint64_t token, commandkit::mcp::ClientIdentity client) -> winrt::fire_and_forget
            {
                try
                {
                    auto const window = weak.get();
                    THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing || state->Closed ||
                        !state->Control.Owns() || window->m_mcp != state);
                    auto const main = window->m_dockManager ? window->m_dockManager->Current().MainWindow() : nullptr;
                    auto const root = main ? window->ShellWindowRoot(main->id) : xaml::XamlRoot{ nullptr };
                    THROW_HR_IF(E_UNEXPECTED, !root || !state->Consent->Pending(token));
                    auto dialog = settingskit::ui::MakeMcpConsentDialog(client, res::GetString(L"McpConsentIntro"));
                    dialog.XamlRoot(root);
                    auto const host = root.Content().as<xaml::FrameworkElement>();
                    dialog.RequestedTheme(host.ActualTheme());
                    state->Dialog = dialog;
                    auto unloaded = host.Unloaded(winrt::auto_revoke, [weakDialog = winrt::make_weak(dialog)](auto const&, auto const&) noexcept
                    {
                        try { if (auto const shown = weakDialog.get()) { shown.Hide(); } }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to dismiss MCP consent after its host unloaded.")
                    });
                    auto const result = co_await dialog.ShowAsync();
                    unloaded.revoke();
                    state->Consent->Expire(commandkit::mcp::ConsentStore::Clock::now());
                    if (!window->m_closing && !state->Closed && state->Control.Owns() && state->Consent->Pending(token))
                    {
                        state->Consent->Resolve(token, result == controls::ContentDialogResult::Primary);
                    }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                    try { state->Consent->Resolve(token, false); }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to deny an MCP prompt after a display failure.")
                    if (auto const window = weak.get(); window && !state->Closed && !window->m_closing)
                    {
                        window->ReportMcpProblem(L"McpPromptFailed");
                    }
                }
                if (state->DialogToken == token)
                {
                    state->Dialog = nullptr;
                    state->DialogToken = 0;
                }
                RefreshMcpViews(state);
                if (auto const window = weak.get()) { window->ShowNextMcpPrompt(); }
            }(get_weak(), state, item.first, std::move(item.second));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            if (startingToken && state->DialogToken == startingToken)
            {
                state->DialogToken = 0;
                try { state->Consent->Resolve(startingToken, false); }
                MIDIAPP_CATCH_AND_LOG(L"Unable to retire an MCP prompt that could not start.")
            }
            ReportMcpProblem(L"McpPromptFailed");
        }
    }

    _Use_decl_annotations_
    std::shared_ptr<settingskit::ui::CustomTab> MainWindow::MakeMcpSettingsPage(settingskit::ui::SettingsPage& page)
    {
        if (page.GetTab().id != seq::settingsids::McpTab) { return {}; }
        THROW_HR_IF(RO_E_CLOSED, m_closing || !m_mcp || m_mcp->Closed);
        auto const weak = get_weak();
        settingskit::ui::McpSettingsHost host;
        host.read = [weak]
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing || !window->m_mcp || window->m_mcp->Closed);
            auto const state = window->m_mcp;
            return settingskit::ui::McpSettingsSnapshot{
                .enabled = state->Consent->Enabled(),
                .canEnable = state->Control.Owns() && state->Ready && !state->NeedsReset,
                .needsReset = state->NeedsReset,
                .readOnly = !state->Control.Owns(),
                .approvals = state->Consent->Approvals(),
                .error = state->Error };
        };
        host.enable = [weak](bool enabled)
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window);
            window->SetMcpEnabled(enabled);
        };
        host.revoke = [weak](commandkit::mcp::ClientIdentity const& client)
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing || !window->m_mcp || window->m_mcp->Closed);
            auto const state = window->m_mcp;
            THROW_HR_IF(E_ACCESSDENIED, !state->Control.Owns());
            CloseMcpConnections(state);
            try
            {
                state->Consent->Revoke(client);
                state->Error.clear();
            }
            catch (...)
            {
                state->NeedsReset = true;
                try { window->SetMcpEnabled(false, false); }
                MIDIAPP_CATCH_AND_LOG(L"Unable to disable MCP after an unsaved revocation.")
                window->ReportMcpProblem(L"McpRevokeSaveFailed");
                throw;
            }
            if (state->DialogToken && !state->Consent->Pending(state->DialogToken)) { DismissMcpPrompt(state); }
            RefreshMcpViews(state);
        };
        host.revokeAll = [weak]
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing || !window->m_mcp || window->m_mcp->Closed);
            auto const state = window->m_mcp;
            THROW_HR_IF(E_ACCESSDENIED, !state->Control.Owns());
            CloseMcpConnections(state);
            try
            {
                state->Consent->RevokeAll();
                if (state->NeedsReset) { SaveMcpEnabled(state, false); }
                state->NeedsReset = false;
                state->Error.clear();
            }
            catch (...)
            {
                state->NeedsReset = true;
                try { window->SetMcpEnabled(false, false); }
                MIDIAPP_CATCH_AND_LOG(L"Unable to disable MCP after approvals could not be cleared.")
                window->ReportMcpProblem(L"McpRevokeSaveFailed");
                throw;
            }
            DismissMcpPrompt(state);
            RefreshMcpViews(state);
        };
        std::wstring executable(32768, L'\0');
        auto const length = ::GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
        THROW_LAST_ERROR_IF(!length || length >= executable.size());
        executable.resize(length);
        host.bridgeCommand = L"\"" + (std::filesystem::path{ executable }.parent_path() / L"MidiAppMcpBridge.exe").wstring() +
            L"\" --app midi-sequencer";
        auto tab = std::make_shared<settingskit::ui::McpSettingsTab>(page, std::move(host));
        std::erase_if(m_mcp->Views, [](auto const& view) { return view.expired(); });
        m_mcp->Views.push_back(tab);
        return tab;
    }

    void MainWindow::CloseMcp() noexcept
    {
        auto const state = m_mcp;
        if (!state || std::exchange(state->Closed, true)) { return; }
        ++state->Generation;
        try { if (state->Consent) { state->Consent->SetEnabled(false); } }
        MIDIAPP_CATCH_AND_LOG(L"Unable to retire pending MCP consent.")
        try { if (state->Timer) { state->Timer.Stop(); } state->Tick.revoke(); }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the MCP consent timer.")
        state->Pipe.Stop();
        CloseMcpConnections(state);
        state->Prompts.clear();
        DismissMcpPrompt(state);
        for (auto const& weak : state->Views) { if (auto view = weak.lock()) { view->Close(); } }
        state->Views.clear();
        state->Control.Close();
    }
}
