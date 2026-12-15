// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// MCP access for Windows MIDI Patchbay. Follows MIDI Sequencer's MainWindowMcp.cpp, with one
// difference: Sequencer has one window per process, and Patchbay has one window per patch. So a
// connection is tied to a patch window when it connects, keeps that window alive while a command
// may still be running, and is closed when that window closes.
//
// Everything here runs on the UI thread. The pipe's own threads only queue work to it.

#include "pch.h"
#include "PatchbayMcpHost.h"

#include "AppSettings.h"
#include "MainWindow.xaml.h"
#include "McpControl.h"
#include "McpPipe.h"
#include "McpProtocol.h"
#include "McpSettingsView.h"
#include "PatchbayAutomation.h"
#include "PatchbaySettingsCatalog.h"
#include "StringResources.h"

namespace resources = ::midipatchbay::resources;
using EditorImpl = winrt::midipatchbay::implementation::MainWindow;

namespace midipatchbay
{
    namespace
    {
        constexpr wchar_t AppId[] = L"midi-patchbay";
        constexpr wchar_t ServerName[] = L"windows-midi-patchbay";

        std::wstring Text(_In_ std::wstring_view key)
        {
            return std::wstring{ resources::GetString(key) };
        }
    }

    struct McpHostState
    {
        struct Connection
        {
            // Null when no patch window was open. Kept so the window's commands outlive the session.
            PatchbayMcpHost::EditorPtr Editor;
            std::shared_ptr<commandkit::mcp::PipePeer> Peer;
            std::shared_ptr<commandkit::mcp::Session> Session;
        };

        std::shared_ptr<commandkit::mcp::ConsentStore> Consent;
        commandkit::mcp::ControlOwner Control;
        std::shared_ptr<commandkit::mcp::ExecutionBudget> Executions{ std::make_shared<commandkit::mcp::ExecutionBudget>() };
        commandkit::mcp::PipeServer Pipe;
        std::map<uint64_t, Connection> Connections;
        std::deque<std::pair<uint64_t, commandkit::mcp::ClientIdentity>> Prompts;
        std::vector<std::weak_ptr<settingskit::ui::McpSettingsTab>> Views;

        // What a connection gets while no patch window is open: only patch.inspect, which says
        // there's no patch. Never destroyed before the host, which the app never destroys.
        commandkit::CommandRegistry NoPatchCommands;

        winrt::Microsoft::UI::Dispatching::DispatcherQueue Queue{ nullptr };
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer Timer{ nullptr };
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer::Tick_revoker Tick;
        controls::ContentDialog Dialog{ nullptr };
        uint64_t DialogToken{};
        uint64_t Generation{};
        bool Started{};
        bool Closed{};
        bool Ready{};
        bool Wanted{};
        bool NeedsReset{};
        std::wstring Error;
    };

    namespace
    {
        void SaveEnabled(_In_ McpHostState& state, _In_ bool enabled)
        {
            state.Control.Run([&] { AppSettings::Current().McpEnabled(enabled); });
        }

        void RefreshViews(_In_ McpHostState& state) noexcept
        {
            try
            {
                std::erase_if(state.Views, [](auto const& view) { return view.expired(); });
                auto const views = state.Views;

                for (auto const& weak : views)
                {
                    if (auto const view = weak.lock())
                    {
                        view->Refresh();
                    }
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the MCP permission views.")
        }

        void CloseConnections(_In_ McpHostState& state) noexcept
        {
            auto connections = std::move(state.Connections);
            state.Connections.clear();

            for (auto const& [id, connection] : connections)
            {
                connection.Session->Close();
                connection.Peer->Close();
            }
        }

        void DismissPrompt(_In_ McpHostState& state) noexcept
        {
            try
            {
                if (state.Dialog != nullptr)
                {
                    state.Dialog.Hide();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to dismiss an MCP permission prompt.")
        }
    }

    _Use_decl_annotations_
    PatchbayMcpHost::PatchbayMcpHost(Callbacks callbacks) :
        m_callbacks(std::move(callbacks)),
        m_state(std::make_unique<McpHostState>())
    {
    }

    PatchbayMcpHost::~PatchbayMcpHost() = default;

    void PatchbayMcpHost::Start() noexcept
    {
        auto& state = *m_state;

        if (state.Started || state.Closed)
        {
            return;
        }

        state.Started = true;

        try
        {
            state.Queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            THROW_HR_IF_NULL(E_UNEXPECTED, state.Queue);

            THROW_HR_IF(E_UNEXPECTED, !automation::RegisterPatchInspection(state.NoPatchCommands,
                [] { return automation::PatchInspection{}; }, Text));

            auto const weak = weak_from_this();

            state.Consent = std::make_shared<commandkit::mcp::ConsentStore>(
                [weak](uint64_t token, commandkit::mcp::ClientIdentity const& client)
                {
                    auto const self = weak.lock();
                    THROW_HR_IF(RO_E_CLOSED, self == nullptr || self->m_state->Closed || !self->m_state->Control.Owns());
                    auto& current = *self->m_state;
                    std::erase_if(current.Prompts, [&](auto const& item) { return !current.Consent->Pending(item.first); });
                    current.Prompts.emplace_back(token, client);
                    self->ShowNextPrompt();
                },
                [weak](std::wstring const& value)
                {
                    auto const self = weak.lock();
                    THROW_HR_IF(RO_E_CLOSED, self == nullptr || self->m_state->Closed);

                    try
                    {
                        self->m_state->Control.Run([&] { AppSettings::Current().McpApprovals(value); });
                    }
                    catch (...)
                    {
                        self->ReportProblem(L"McpApprovalSaveFailed");
                        throw;
                    }
                });

            state.Timer = state.Queue.CreateTimer();
            state.Timer.Interval(std::chrono::seconds(1));
            state.Timer.IsRepeating(true);
            state.Tick = state.Timer.Tick(winrt::auto_revoke, [weak](auto const&, auto const&) noexcept
                {
                    if (auto const self = weak.lock())
                    {
                        self->Tick();
                    }
                });

            try
            {
                if (!state.Control.Start([] { return commandkit::mcp::TryAcquireControlLease(AppId); }, [&]
                    {
                        state.Consent->Load(AppSettings::Current().McpApprovals());
                        state.Wanted = AppSettings::Current().McpEnabled();
                    }))
                {
                    state.Error = Text(L"McpControlUnavailable");
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                state.NeedsReset = state.Control.Owns();
                state.Wanted = false;
                ReportProblem(state.Control.Owns() ? L"McpSettingsInvalid" : L"McpControlFailed");
            }

            state.Ready = true;

            if (state.Control.Owns() && state.Wanted && !state.NeedsReset)
            {
                SetEnabled(true, false);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start MCP access.")
    }

    _Use_decl_annotations_
    void PatchbayMcpHost::ReportProblem(std::wstring_view key) noexcept
    {
        try
        {
            // Shown in Settings only. A patch window isn't interrupted for it.
            m_state->Error = Text(key);
            RefreshViews(*m_state);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to report an MCP access problem.")
    }

    _Use_decl_annotations_
    void PatchbayMcpHost::Connected(uint64_t generation, std::shared_ptr<commandkit::mcp::PipePeer> const& peer, std::wstring identity)
    {
        auto& state = *m_state;

        if (state.Closed || state.Generation != generation || !state.Control.Owns() ||
            state.Consent == nullptr || !state.Consent->Enabled())
        {
            peer->Close();
            return;
        }

        try
        {
            auto editor = m_callbacks.editorForConnection ? m_callbacks.editorForConnection() : nullptr;

            if (editor != nullptr && editor->IsClosing())
            {
                editor = nullptr;
            }

            winrt::weak_ref<EditorImpl> weakEditor{ nullptr };

            if (editor != nullptr)
            {
                weakEditor = winrt::make_weak(editor);
            }

            // Read fresh each time, so a closed window or a lost patch is refused.
            auto target = [weakEditor]() -> std::wstring
                {
                    auto const window = weakEditor ? weakEditor.get() : nullptr;
                    return window != nullptr ? window->AutomationTarget() : std::wstring{};
                };

            commandkit::mcp::ServerOptions options;
            options.name = ServerName;
            options.version = L"1";
            options.target = target;
            options.executions = state.Executions;
            options.policy = [editor, target]
                {
                    // The policy goes with each request, and holds the window, so its commands can
                    // finish even if the window closes while they run.
                    return automation::MakeMcpRequestPolicy(target, [editor]
                        {
                            return editor != nullptr && !editor->IsClosing() ?
                                editor->AutomationActivity() : automation::WindowActivity{ .Typing = true, .DialogOpen = true };
                        },
                        [](std::wstring_view id) { return AppSettings::Current().CommandPermitted(automation::Requester::Mcp, id); },
                        Text);
                };

            auto& registry = editor != nullptr ? editor->Commands() : state.NoPatchCommands;

            auto session = std::make_shared<commandkit::mcp::Session>(registry, state.Consent, std::move(options), std::move(identity),
                [peer](std::wstring message)
                {
                    if (!peer->Send(message))
                    {
                        peer->Close();
                    }
                });

            state.Connections.emplace(peer->Id(), McpHostState::Connection{ std::move(editor), peer, std::move(session) });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            peer->Close();
            ReportProblem(L"McpConnectionFailed");
        }
    }

    _Use_decl_annotations_
    void PatchbayMcpHost::SetEnabled(bool enabled, bool persist)
    {
        auto& state = *m_state;
        THROW_HR_IF(RO_E_CLOSED, state.Closed || state.Consent == nullptr);
        THROW_HR_IF(E_ACCESSDENIED, !state.Control.Owns());
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, enabled && (!state.Ready || state.NeedsReset));

        bool savedEnable{};

        try
        {
            // Stop accepting, then close what's open, before anything new starts.
            ++state.Generation;
            state.Consent->SetEnabled(false);
            state.Timer.Stop();
            state.Pipe.Stop();
            CloseConnections(state);
            state.Prompts.clear();
            DismissPrompt(state);
            state.Wanted = false;

            if (enabled)
            {
                auto const weak = weak_from_this();
                auto const generation = state.Generation;
                auto const queue = state.Queue;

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
                        auto const self = weak.lock();

                        if (self == nullptr)
                        {
                            peer->Close();
                            return;
                        }

                        self->Connected(generation, peer, std::move(identity));
                    };

                callbacks.message = [weak, generation](std::shared_ptr<commandkit::mcp::PipePeer> peer, std::wstring message)
                    {
                        auto const self = weak.lock();

                        if (self == nullptr || self->m_state->Closed || self->m_state->Generation != generation ||
                            !self->m_state->Control.Owns() || !self->m_state->Consent->Enabled())
                        {
                            peer->Close();
                            return;
                        }

                        auto const found = self->m_state->Connections.find(peer->Id());

                        if (found == self->m_state->Connections.end())
                        {
                            peer->Close();
                            return;
                        }

                        // A copy: Receive can close this connection.
                        auto const session = found->second.Session;
                        session->Receive(message);
                    };

                callbacks.closed = [weak, generation](uint64_t id)
                    {
                        auto const self = weak.lock();

                        if (self == nullptr || self->m_state->Generation != generation)
                        {
                            return;
                        }

                        auto entry = self->m_state->Connections.extract(id);

                        if (!entry.empty())
                        {
                            entry.mapped().Session->Close();
                        }
                    };

                state.Pipe.Start(AppId, std::move(callbacks));

                if (persist)
                {
                    SaveEnabled(state, true);
                    savedEnable = true;
                }

                state.Consent->SetEnabled(true);
                state.Timer.Start();
                state.Wanted = true;
            }
            else if (persist)
            {
                SaveEnabled(state, false);
            }

            state.Error.clear();
            RefreshViews(state);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ++state.Generation;
            state.Pipe.Stop();
            CloseConnections(state);
            state.Wanted = false;

            auto unsavedDisable = !enabled && persist;

            if (savedEnable)
            {
                try
                {
                    SaveEnabled(state, false);
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                    unsavedDisable = true;
                }
            }

            if (unsavedDisable)
            {
                state.NeedsReset = true;
            }

            try
            {
                state.Consent->SetEnabled(false);
                state.Timer.Stop();
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to finish turning off MCP access after a failure.")

            ReportProblem(unsavedDisable ? L"McpDisableSaveFailed" : L"McpEnableFailed");
            throw;
        }
    }

    void PatchbayMcpHost::Tick() noexcept
    {
        auto& state = *m_state;

        if (state.Closed || !state.Control.Owns() || state.Consent == nullptr)
        {
            return;
        }

        try
        {
            state.Consent->Expire(commandkit::mcp::ConsentStore::Clock::now());

            if (state.DialogToken != 0 && !state.Consent->Pending(state.DialogToken))
            {
                DismissPrompt(state);
            }

            ShowNextPrompt();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ReportProblem(L"McpConnectionFailed");
        }
    }

    void PatchbayMcpHost::ShowNextPrompt() noexcept
    {
        auto& state = *m_state;

        if (state.Closed || !state.Control.Owns() || state.DialogToken != 0 || state.Consent == nullptr)
        {
            return;
        }

        uint64_t startingToken{};

        try
        {
            std::erase_if(state.Prompts, [&](auto const& item) { return !state.Consent->Pending(item.first); });

            if (state.Prompts.empty())
            {
                return;
            }

            auto item = std::move(state.Prompts.front());
            state.Prompts.pop_front();
            state.DialogToken = item.first;
            startingToken = item.first;

            [](std::weak_ptr<PatchbayMcpHost> weak, uint64_t token, commandkit::mcp::ClientIdentity client) -> winrt::fire_and_forget
                {
                    try
                    {
                        auto self = weak.lock();
                        THROW_HR_IF(RO_E_CLOSED, self == nullptr || self->m_state->Closed || !self->m_state->Control.Owns());

                        auto const root = self->m_callbacks.promptRoot ? self->m_callbacks.promptRoot() : xaml::XamlRoot{ nullptr };
                        THROW_HR_IF(E_UNEXPECTED, root == nullptr || !self->m_state->Consent->Pending(token));

                        auto dialog = settingskit::ui::MakeMcpConsentDialog(client, Text(L"AppDisplayName"));
                        dialog.XamlRoot(root);

                        if (self->m_callbacks.promptTheme)
                        {
                            dialog.RequestedTheme(self->m_callbacks.promptTheme());
                        }

                        self->m_state->Dialog = dialog;

                        xaml::FrameworkElement::Unloaded_revoker unloaded{};

                        if (auto const host = root.Content().try_as<xaml::FrameworkElement>())
                        {
                            unloaded = host.Unloaded(winrt::auto_revoke, [weakDialog = winrt::make_weak(dialog)](auto const&, auto const&) noexcept
                                {
                                    try
                                    {
                                        if (auto const shown = weakDialog.get())
                                        {
                                            shown.Hide();
                                        }
                                    }
                                    MIDIAPP_CATCH_AND_LOG(L"Unable to dismiss MCP consent after its window closed.")
                                });
                        }

                        // Not held across the wait, so the host isn't kept by a prompt.
                        self = nullptr;

                        auto const result = co_await dialog.ShowAsync();
                        unloaded.revoke();

                        self = weak.lock();

                        if (self != nullptr && !self->m_state->Closed && self->m_state->Control.Owns())
                        {
                            auto& state = *self->m_state;
                            state.Consent->Expire(commandkit::mcp::ConsentStore::Clock::now());

                            if (state.Consent->Pending(token))
                            {
                                state.Consent->Resolve(token, result == controls::ContentDialogResult::Primary);
                            }
                        }
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();

                        if (auto const self = weak.lock(); self != nullptr && !self->m_state->Closed)
                        {
                            try { self->m_state->Consent->Resolve(token, false); }
                            MIDIAPP_CATCH_AND_LOG(L"Unable to deny an MCP prompt after it couldn't be shown.")

                            self->ReportProblem(L"McpPromptFailed");
                        }
                    }

                    if (auto const self = weak.lock())
                    {
                        if (self->m_state->DialogToken == token)
                        {
                            self->m_state->Dialog = nullptr;
                            self->m_state->DialogToken = 0;
                        }

                        RefreshViews(*self->m_state);
                        self->ShowNextPrompt();
                    }
                }(weak_from_this(), item.first, std::move(item.second));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            if (startingToken != 0 && state.DialogToken == startingToken)
            {
                state.DialogToken = 0;

                try { state.Consent->Resolve(startingToken, false); }
                MIDIAPP_CATCH_AND_LOG(L"Unable to retire an MCP prompt that couldn't start.")
            }

            ReportProblem(L"McpPromptFailed");
        }
    }

    _Use_decl_annotations_
    void PatchbayMcpHost::EditorClosing(EditorImpl const* editor) noexcept
    {
        try
        {
            if (editor == nullptr)
            {
                return;
            }

            auto& state = *m_state;
            std::vector<McpHostState::Connection> closing{};

            for (auto it = state.Connections.begin(); it != state.Connections.end();)
            {
                if (it->second.Editor.get() == editor)
                {
                    closing.push_back(std::move(it->second));
                    it = state.Connections.erase(it);
                }
                else
                {
                    ++it;
                }
            }

            for (auto const& connection : closing)
            {
                connection.Session->Close();
                connection.Peer->Close();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the MCP connections for a closing patch window.")
    }

    _Use_decl_annotations_
    std::shared_ptr<settingskit::ui::CustomTab> PatchbayMcpHost::MakeSettingsTab(settingskit::ui::SettingsPage& page)
    {
        if (page.GetTab().custom != settingsids::McpPage)
        {
            return {};
        }

        THROW_HR_IF(RO_E_CLOSED, m_state->Closed || m_state->Consent == nullptr);

        auto const weak = weak_from_this();
        settingskit::ui::McpSettingsHost host;

        host.read = [weak]
            {
                auto const self = weak.lock();
                THROW_HR_IF(RO_E_CLOSED, self == nullptr || self->m_state->Closed);
                auto const& state = *self->m_state;

                return settingskit::ui::McpSettingsSnapshot{
                    .enabled = state.Consent->Enabled(),
                    .canEnable = state.Control.Owns() && state.Ready && !state.NeedsReset,
                    .needsReset = state.NeedsReset,
                    .readOnly = !state.Control.Owns(),
                    .approvals = state.Consent->Approvals(),
                    .error = state.Error };
            };

        host.enable = [weak](bool enabled)
            {
                auto const self = weak.lock();
                THROW_HR_IF(RO_E_CLOSED, self == nullptr);
                self->SetEnabled(enabled);
            };

        host.revoke = [weak](commandkit::mcp::ClientIdentity const& client)
            {
                auto const self = weak.lock();
                THROW_HR_IF(RO_E_CLOSED, self == nullptr || self->m_state->Closed);
                auto& state = *self->m_state;
                THROW_HR_IF(E_ACCESSDENIED, !state.Control.Owns());

                CloseConnections(state);

                try
                {
                    state.Consent->Revoke(client);
                    state.Error.clear();
                }
                catch (...)
                {
                    state.NeedsReset = true;

                    try { self->SetEnabled(false, false); }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to turn off MCP access after a revocation wasn't saved.")

                    self->ReportProblem(L"McpRevokeSaveFailed");
                    throw;
                }

                if (state.DialogToken != 0 && !state.Consent->Pending(state.DialogToken))
                {
                    DismissPrompt(state);
                }

                RefreshViews(state);
            };

        host.revokeAll = [weak]
            {
                auto const self = weak.lock();
                THROW_HR_IF(RO_E_CLOSED, self == nullptr || self->m_state->Closed);
                auto& state = *self->m_state;
                THROW_HR_IF(E_ACCESSDENIED, !state.Control.Owns());

                CloseConnections(state);

                try
                {
                    state.Consent->RevokeAll();

                    if (state.NeedsReset)
                    {
                        SaveEnabled(state, false);
                    }

                    state.NeedsReset = false;
                    state.Error.clear();
                }
                catch (...)
                {
                    state.NeedsReset = true;

                    try { self->SetEnabled(false, false); }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to turn off MCP access after approvals couldn't be cleared.")

                    self->ReportProblem(L"McpRevokeSaveFailed");
                    throw;
                }

                DismissPrompt(state);
                RefreshViews(state);
            };

        std::wstring executable(32768, L'\0');
        auto const length = ::GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
        THROW_LAST_ERROR_IF(length == 0 || length >= executable.size());
        executable.resize(length);

        host.bridgeCommand = L"\"" + (std::filesystem::path{ executable }.parent_path() / L"MidiAppMcpBridge.exe").wstring() +
            L"\" --app " + AppId;

        auto tab = std::make_shared<settingskit::ui::McpSettingsTab>(page, std::move(host));
        std::erase_if(m_state->Views, [](auto const& view) { return view.expired(); });
        m_state->Views.push_back(tab);
        return tab;
    }

    void PatchbayMcpHost::Close() noexcept
    {
        auto& state = *m_state;

        if (std::exchange(state.Closed, true))
        {
            return;
        }

        ++state.Generation;

        try
        {
            if (state.Consent != nullptr)
            {
                state.Consent->SetEnabled(false);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to retire pending MCP approvals.")

        try
        {
            if (state.Timer != nullptr)
            {
                state.Timer.Stop();
            }

            state.Tick.revoke();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the MCP approval timer.")

        // Stop accepting first, then close what's open.
        state.Pipe.Stop();
        CloseConnections(state);
        state.Prompts.clear();
        DismissPrompt(state);

        for (auto const& weak : state.Views)
        {
            if (auto const view = weak.lock())
            {
                view->Close();
            }
        }

        state.Views.clear();
        state.Control.Close();
    }
}
