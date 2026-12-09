// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "DockManager.h"

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    bool MainWindow::IsShellManager(std::weak_ptr<docking::ui::DockManager> const& expected) const noexcept
    {
        return m_dockManager && !expected.owner_before(m_dockManager) && !m_dockManager.owner_before(expected);
    }

    _Use_decl_annotations_
    void MainWindow::CreateShellDockManager(docking::ui::DockOptions options)
    {
        auto const owner = get_strong();
        THROW_HR_IF(RO_E_CLOSED, m_closing || m_shellShutdownRequested);
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, m_dockManager || !m_shellLayoutStore);
        auto pending = std::make_unique<docking::ui::DockManager>(std::move(options));
        THROW_HR_IF(RO_E_CLOSED, m_closing || m_shellShutdownRequested);
        m_dockManager = std::shared_ptr<docking::ui::DockManager>{
            pending.release(),
            [weak = get_weak()](docking::ui::DockManager* manager) noexcept
            {
                auto const owner = weak.get();
                delete manager;
                // Command facilities and stores must outlive the manager's actual destruction.
                if (owner) { owner->FinishShellManagerRelease(); }
            }
        };
    }

    void MainWindow::BeginShellShutdown() noexcept
    {
        if (!m_dockManager || m_shellShutdownRequested) { return; }
        m_shellShutdownRequested = true;
        auto saved = SaveShellLayout(ShellLayoutSaveReason::FinalClose);
        ReportShellDialogResult(saved);
        m_closing = true;
        try
        {
            if (m_sequencerSettingsPages) { m_sequencerSettingsPages->Shutdown(); }
            m_shellSettingsShutdownStarted = true;
            ContinueShellShutdown();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to begin shell Settings shutdown.")
        // Stopping the engine and sending note-offs never waits for the idle callback.
        Shutdown();
    }

    void MainWindow::ContinueShellShutdown() noexcept
    {
        if (!m_shutdownFinished || !m_shellSettingsShutdownStarted || m_shellSettingsLeases ||
            m_shellReleaseRequested || !m_dockManager) { return; }
        try
        {
            auto const manager = m_dockManager.get();
            std::function<void()> done = [weak = get_weak(), expected = manager]() noexcept
            {
                if (auto window = weak.get(); window && window->m_dockManager.get() == expected)
                {
                    window->m_shellLayoutApply.reset();
                    if (!std::exchange(window->m_shellChromeDetached, true))
                    {
                        // Detaching before manager destruction is safe only because the window is closing.
                        window->m_chrome.Shutdown();
                    }
                    if (window->m_dockManager.get() == expected) { window->m_dockManager.reset(); }
                }
            };
            m_shellReleaseRequested = true;
            manager->ReleaseWhenIdle(std::move(done));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to request idle shell release.")
    }

    void MainWindow::FinishShellManagerRelease() noexcept
    {
        if (!m_shellShutdownRequested || m_dockManager || m_shellTeardownReleased) { return; }
        m_shellTeardownReleased = true;
        CloseShellCommandFacilities();
        // Retained view callbacks may still be unwinding. Their owners, the registry and stores
        // remain members until window destruction, after the manager has actually been destroyed.
    }

    void MainWindow::ReleaseShellAtTeardown() noexcept
    {
        if (!m_dockManager) { return; }
        m_shellTerminalTeardown = true;
        m_shellLayoutApply.reset();
        m_dockManager.reset();
    }

    void MainWindow::CloseShellCommandUi() noexcept
    {
        if (m_shellInformationCommands) { m_shellInformationCommands->Close(); }
        if (m_nativeTextCommands) { m_nativeTextCommands->Clear(); }
    }

    void MainWindow::CloseShellCommandFacilities() noexcept
    {
        if (!m_shellTerminalTeardown) { CloseShellCommandUi(); }
        m_shellCommandTargets.Clear();
        CompleteWindowCloseRequest(seq::CommandDone());
        try
        {
            if (m_applicationCommands) { m_applicationCommands->Close(); }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish pending application commands.")
    }
}
