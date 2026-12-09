// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "SequencerLayout.h"
#include "DockManager.h"
#include "LayoutStore.h"

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    docking::Layout MainWindow::PrepareShellLayout(docking::ui::DockOptions& options,
        std::shared_ptr<docking::LayoutStore> store, docking::Layout const& fallback)
    {
        auto const owner = get_strong();
        THROW_HR_IF(RO_E_CLOSED, m_closing);
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, !store || m_shellLayoutStore || m_dockManager ||
            options.layoutChanged || options.mainWindowClosing);

        // Keep the first read's policy for this window's lifetime, even if preparation fails.
        m_shellLayoutStore = std::move(store);
        auto const last = m_shellLayoutStore->ReadLast();
        auto initial = seq::MakeStoredSequencerLayout(fallback);
        if (last.status == docking::LastLayoutStatus::Loaded)
        {
            THROW_HR_IF(E_UNEXPECTED, !last.layout);
            initial = seq::MakeStoredSequencerLayout(*last.layout);
        }
        else if (last.status != docking::LastLayoutStatus::Missing)
        {
            MIDIAPP_LOG_WARNING(std::format(L"Last-layout read status {}: {}. Automatic layout saves are disabled for this run.",
                static_cast<int>(last.status), last.error).c_str());
        }

        auto const save = [weak = get_weak()](ShellLayoutSaveReason reason) noexcept
        {
            try
            {
                if (auto window = weak.get())
                {
                    auto result = window->SaveShellLayout(reason);
                    window->ReportShellDialogResult(result);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report a pane layout save result.")
        };
        options.layoutChanged = [save]() noexcept { save(ShellLayoutSaveReason::Change); };
        options.mainWindowClosing = [weak = get_weak()]() noexcept
        {
            if (auto window = weak.get()) { window->BeginShellShutdown(); }
        };
        m_saveLastShellLayout = last.status == docking::LastLayoutStatus::Missing ||
            last.status == docking::LastLayoutStatus::Loaded;
        return initial;
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::SaveShellLayout(ShellLayoutSaveReason reason) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            auto const store = m_shellLayoutStore;
            auto const final = reason == ShellLayoutSaveReason::FinalClose;
            if (m_shellLayoutFinalized)
            {
                return seq::CommandCanceled(seq::CanceledReason::Closing);
            }
            if (m_closing && !final) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (!manager || !store) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            // Freeze ordinary writes before Snapshot can call back into the app.
            if (final) { m_shellLayoutFinalized = true; }
            if (!m_saveLastShellLayout) { return seq::CommandDone(); }

            auto const snapshot = manager->Snapshot();
            if (!final && (m_closing || m_shellLayoutFinalized)) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (manager != m_dockManager.get() || store != m_shellLayoutStore)
            {
                return seq::CommandCanceled(seq::CanceledReason::Superseded);
            }
            auto const stored = seq::MakeStoredSequencerLayout(snapshot);
            if (!store->SaveLast(stored))
            {
                MIDIAPP_LOG_WARNING(L"The last pane layout could not be saved.");
                return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Saving the pane layout failed.");
            }
            return seq::CommandDone();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return seq::CommandResult{ .Status = seq::CommandStatus::Failed };
        }
    }
}
