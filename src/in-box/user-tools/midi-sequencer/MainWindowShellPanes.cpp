// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "SequencerLayout.h"
#include "SequencerHostAppearance.h"

#include "DockManager.h"
#include "DockText.h"

namespace winrt::midisequencer::implementation
{
    namespace
    {
        seq::CommandResult PaneOperationFailed() noexcept
        {
            try { return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"A shell pane operation failed."); }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return seq::CommandResult{ .Status = seq::CommandStatus::Failed };
            }
        }
    }

    bool MainWindow::ShellPanesReady() const noexcept
    {
        return !m_closing && m_dockManager != nullptr;
    }

    _Use_decl_annotations_
    docking::ui::HostAppearanceCleanup MainWindow::AttachShellHostAppearance(docking::ui::HostAppearanceTarget const& target)
    {
        if (m_closing || m_shellChromeDetached) { return {}; }
        auto release = seq::AttachSequencerAppearance(
            { RootGrid(), WindowFill(), WindowSurface(), AppTitleBar() },
            target.isMain, target.window, target.root, target.titleBar, target.backdropLayer);
        auto rollback = wil::scope_exit([&]() noexcept
        {
            try { if (release) { release(); } }
            MIDIAPP_CATCH_AND_LOG(L"Unable to unwind a shell host's appearance.")
        });
        auto const host = winrt::make_weak(target.window);
        auto const root = winrt::make_weak(target.root);
        auto const inserted = m_shellHostWindows.emplace(target.id, host).second;
        THROW_HR_IF(E_UNEXPECTED, !inserted);
        auto remove = wil::scope_exit([&]() noexcept { m_shellHostWindows.erase(target.id); });
        auto inputCleanup = AttachShellHostInput(target.root, target.window);
        auto removeInput = wil::scope_exit([&]() noexcept { if (inputCleanup) { inputCleanup(); } });
        docking::ui::HostAppearanceCleanup cleanup = [weak = get_weak(), host, root, id = target.id, release, inputCleanup]() mutable noexcept
        {
            try
            {
                if (auto window = weak.get())
                {
                    if (window->m_shellTerminalTeardown)
                    {
                        release = {};
                        inputCleanup = {};
                        return;
                    }
                    if (auto detach = std::exchange(inputCleanup, {})) { detach(); }
                    if (auto content = root.get())
                    {
                        auto const xamlRoot = content.XamlRoot();
                        window->m_shellCommandTargets.ReleaseRoot(xamlRoot);
                        if (window->m_nativeTextCommands) { window->m_nativeTextCommands->ReleaseRoot(xamlRoot); }
                    }
                    auto const found = window->m_shellHostWindows.find(id);
                    if (found != window->m_shellHostWindows.end() && found->second.get() == host.get())
                    {
                        window->m_shellHostWindows.erase(found);
                    }
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to retire a shell host.")
            try { if (auto finish = std::exchange(release, {})) { finish(); } }
            MIDIAPP_CATCH_AND_LOG(L"Unable to release a shell host's appearance.")
        };
        remove.release();
        removeInput.release();
        rollback.release();
        return cleanup;
    }

    _Use_decl_annotations_
    bool MainWindow::IsShellPaneOpen(std::wstring const& id) const noexcept
    {
        try { return ShellPanesReady() && m_dockManager->Current().Contains(id); }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read a shell pane's open state.")
        return false;
    }

    _Use_decl_annotations_
    xaml::Window MainWindow::ShellPaneWindow(std::wstring const& id) const noexcept
    {
        try
        {
            auto const manager = m_dockManager.get();
            if (!manager || m_closing) { return nullptr; }
            auto const place = manager->Current().Find(id);
            auto const host = place ? m_shellHostWindows.find(place->window) : m_shellHostWindows.end();
            return host != m_shellHostWindows.end() ? host->second.get() : nullptr;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to find a shell pane's window.")
        return nullptr;
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::OpenShellPane(std::wstring const& id) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (!manager || !manager->Pane(id)) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            ShellTransitionOperation operation{ *this };
            auto const opened = manager->OpenPane(id);
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (manager != m_dockManager.get()) { return seq::CommandCanceled(seq::CanceledReason::Superseded); }
            if (!m_shellTransitionResult.IsDone()) { return m_shellTransitionResult; }
            if (!opened || !docking::IsPaneShown(manager->Current(), manager->SlidOutPane(), id))
            {
                return seq::CommandNotAvailable(L"ShellHostUnavailable");
            }
            if (id == L"pane.stage")
            {
                // The manager queues its tab focus first. Stage's selected pad gets focus after it.
                auto const queued = DispatcherQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                    [weak = get_weak(), expected = std::weak_ptr{ m_dockManager }]() noexcept
                    {
                        try
                        {
                            if (auto window = weak.get(); window && !window->m_closing && window->IsShellManager(expected))
                            {
                                window->FocusStagePane();
                            }
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to reconcile Stage focus.")
                    });
                if (!queued)
                {
                    MIDIAPP_LOG_WARNING(L"The dispatcher refused Stage focus reconciliation.");
                    return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Stage focus could not be queued.");
                }
            }
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open a shell pane.")
        return PaneOperationFailed();
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::OpenShellPanesTogether(std::wstring const& first, std::wstring const& second, std::wstring const& active) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            auto const firstSpec = manager ? manager->Pane(first) : nullptr;
            auto const secondSpec = manager ? manager->Pane(second) : nullptr;
            if (!firstSpec || !secondSpec || (active != first && active != second)) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            ShellTransitionOperation operation{ *this };
            // Each opens where it would on its own, so the second can go beside the first.
            auto const opened = manager->ChangeLayout([&](docking::Layout& layout)
            {
                return layout.Open(first, firstSpec->defaultPlace, firstSpec->preferDefaultPlace) &&
                    layout.Open(second, secondSpec->defaultPlace, secondSpec->preferDefaultPlace) && layout.Activate(active);
            }, docking::ui::text::Format(L"PaneOpened", { manager->PaneTitle(active) }), active);
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (manager != m_dockManager.get()) { return seq::CommandCanceled(seq::CanceledReason::Superseded); }
            if (!m_shellTransitionResult.IsDone()) { return m_shellTransitionResult; }
            if (!opened || !docking::IsPaneShown(manager->Current(), manager->SlidOutPane(), active))
            {
                return seq::CommandNotAvailable(L"ShellHostUnavailable");
            }
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open two shell panes.")
        return PaneOperationFailed();
    }

    _Use_decl_annotations_
    void MainWindow::BringShellTabForward(std::wstring const& pane, std::wstring const& partner) noexcept
    {
        try
        {
            auto const manager = m_dockManager.get();
            if (!manager || m_closing || !ShellPanesReady()) { return; }
            auto const& layout = manager->Current();
            auto const wanted = layout.Find(pane);
            auto const other = layout.Find(partner);
            if (!wanted || !other || wanted->group != other->group) { return; }
            // Activating the tab in front already would take its content out and put it back.
            auto const group = layout.FindNode(wanted->group);
            if (group && group->active != wanted->index) { manager->ActivatePane(pane); }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to bring a shell tab to the front.")
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::HideShellPane(std::wstring const& id) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (!manager || !manager->Pane(id)) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            if (!manager->Current().Contains(id)) { return seq::CommandDone(); }
            ShellTransitionOperation operation{ *this };
            auto const closed = manager->ClosePane(id);
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (manager != m_dockManager.get()) { return seq::CommandCanceled(seq::CanceledReason::Superseded); }
            if (!m_shellTransitionResult.IsDone()) { return m_shellTransitionResult; }
            return closed ? seq::CommandDone() : seq::CommandNotAvailable(L"ShellHostUnavailable");
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to hide a shell pane.")
        return PaneOperationFailed();
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::FloatShellPane(std::wstring const& id) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (!manager || !manager->Pane(id)) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            auto const place = manager->Current().Find(id);
            if (!place) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            auto const host = manager->Current().Window(place->window);
            if (host && !host->isMain && !place->collapsed && manager->Current().Panes(host->id).size() == 1)
            {
                return seq::CommandDone();
            }
            ShellTransitionOperation operation{ *this };
            auto const floated = manager->ChangeLayout([&id](docking::Layout& layout)
            {
                return seq::FloatPaneSeparately(layout, id) != docking::NoWindow;
            }, docking::ui::text::Format(L"PaneInOwnWindow", { manager->PaneTitle(id) }), id);
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (manager != m_dockManager.get()) { return seq::CommandCanceled(seq::CanceledReason::Superseded); }
            if (!m_shellTransitionResult.IsDone()) { return m_shellTransitionResult; }
            return floated ? seq::CommandDone() : seq::CommandNotAvailable(L"ShellHostUnavailable");
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to float a shell pane.")
        return PaneOperationFailed();
    }

    // The toolbar and the arrangement can't be closed, but closing a floating window takes every pane
    // in it. The layout can't change while a transition finishes, so they come back just after, in
    // the main window. Each transition checks again, so one that was refused is tried after the next.
    void MainWindow::QueueRequiredShellPanes() noexcept
    {
        try
        {
            auto const manager = m_dockManager.get();
            if (m_closing || !manager || m_requiredShellPanesQueued) { return; }
            auto const& layout = manager->Current();
            if (layout.Contains(L"bar.toolbar") && layout.Contains(L"pane.arrangement")) { return; }
            m_requiredShellPanesQueued = true;
            auto const queued = DispatcherQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                [weak = get_weak(), expected = std::weak_ptr{ m_dockManager }]() noexcept
                {
                    auto const window = weak.get();
                    if (!window) { return; }
                    window->m_requiredShellPanesQueued = false;
                    if (!window->m_closing && window->IsShellManager(expected)) { window->RestoreRequiredShellPanes(); }
                });
            if (!queued)
            {
                m_requiredShellPanesQueued = false;
                MIDIAPP_LOG_WARNING(L"The dispatcher refused to queue the return of the toolbar or the arrangement.");
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to queue the return of the toolbar or the arrangement.")
    }

    void MainWindow::RestoreRequiredShellPanes() noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            if (m_closing || !manager) { return; }
            std::wstring missing{};
            for (std::wstring const pane : { L"bar.toolbar", L"pane.arrangement" })
            {
                if (!manager->Current().Contains(pane)) { missing = pane; }
            }
            if (missing.empty()) { return; }
            ShellTransitionOperation operation{ *this };
            auto const restored = manager->ChangeLayout([](docking::Layout& layout)
            {
                return !seq::RestoreRequiredSequencerPanes(layout).empty();
            }, docking::ui::text::Format(L"PaneOpened", { manager->PaneTitle(missing) }));
            if (m_closing || manager != m_dockManager.get()) { return; }
            if (!restored || !m_shellTransitionResult.IsDone())
            {
                MIDIAPP_LOG_WARNING(L"The toolbar or the arrangement could not come back yet. The next pane change tries again.");
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to put the toolbar or the arrangement back in the main window.")
    }
}
