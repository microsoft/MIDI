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
            options.layoutChanged || options.mainWindowClosing || options.windowPlacesReset);

        // Keep the first read's policy for this window's lifetime, even if preparation fails.
        m_shellLayoutStore = std::move(store);
        m_defaultShellLayout = std::make_shared<docking::Layout const>(fallback);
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
        // Reset window positions and sizes: the main window's place from the last run goes too, so
        // the next start doesn't bring back the place that was lost. The layout was saved just before.
        options.windowPlacesReset = [weak = get_weak()]() noexcept
        {
            try
            {
                if (auto window = weak.get(); window && !window->m_closing && !window->m_shellChromeDetached)
                {
                    window->m_chrome.SavePlacement();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to save the main window's place after resetting window positions.")
        };
        options.mainWindowClosing = [weak = get_weak()]() noexcept
        {
            if (auto window = weak.get()) { window->BeginShellShutdown(); }
        };
        m_saveLastShellLayout = last.status == docking::LastLayoutStatus::Missing ||
            last.status == docking::LastLayoutStatus::Loaded;
        return initial;
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::RunShellLayoutCommand(seq::ApplicationCommandRequest const& request) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            auto const store = m_shellLayoutStore;
            auto const fallback = m_defaultShellLayout;
            if (m_closing || m_shellLayoutFinalized) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (!manager || !store || !fallback) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            std::optional<docking::Layout> layout{};
            if (request.Operation == seq::ApplicationCommand::ResetLayout)
            {
                layout = *fallback;
            }
            else if (request.Operation == seq::ApplicationCommand::LoadLayout && request.Arguments.LayoutName &&
                !request.Arguments.LayoutName->empty() && request.Arguments.LayoutName->find(L'\0') == std::wstring::npos)
            {
                auto const entry = store->FindByName(*request.Arguments.LayoutName);
                if (!entry)
                {
                    return seq::CommandFailed(L"ShellLayoutLoadFailed", L"The named pane layout was not found or could not be read.");
                }
                std::wstring error{};
                layout = store->Load(*entry, &error);
                if (!layout) { return seq::CommandFailed(L"ShellLayoutLoadFailed", std::move(error)); }
            }
            else
            {
                return seq::CommandFailed(seq::CommandArgumentsMessageKey, L"The pane layout command arguments are invalid.");
            }
            if (m_closing || m_shellLayoutFinalized) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (manager != m_dockManager.get() || store != m_shellLayoutStore)
            {
                return seq::CommandCanceled(seq::CanceledReason::Superseded);
            }
            auto const root = m_shellCommandTargets.Resolve(request.Context.ShellTarget);
            if (!IsShellCommandTargetCurrent(request.Context, root)) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
            std::vector<std::wstring> warnings{};
            auto result = ApplyShellLayout(*layout, warnings);
            for (auto const& warning : warnings) { MIDIAPP_LOG_WARNING(warning.c_str()); }
            return result;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return seq::CommandResult{ .Status = seq::CommandStatus::Failed };
        }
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
            // Startup callbacks, including failure cleanup, must not persist a partial shell.
            if (!m_shellStarted) { return seq::CommandDone(); }

            auto snapshot = manager->Snapshot();
            if (!final && (m_closing || m_shellLayoutFinalized)) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (manager != m_dockManager.get() || store != m_shellLayoutStore)
            {
                return seq::CommandCanceled(seq::CanceledReason::Superseded);
            }
            auto const main = snapshot.MainWindow();
            THROW_HR_IF(E_UNEXPECTED, !main);
            auto& settings = seq::AppSettings::Current();
            auto const pinChanged = settings.AlwaysOnTop() != main->pinned;
            if (pinChanged)
            {
                auto const wasSyncing = std::exchange(m_syncingAlwaysOnTop, true);
                auto restore = wil::scope_exit([this, wasSyncing]() noexcept { m_syncingAlwaysOnTop = wasSyncing; });
                // A layout pin change stays in layout history; Settings reflects the same value.
                settings.AlwaysOnTop(main->pinned);
                if (!m_shellShutdownRequested)
                {
                    AlwaysOnTopToggle().IsChecked(main->pinned);
                    m_settingsStore.NotifyChanged(L"settings.alwaysOnTop");
                }
            }
            if (!final && (m_closing || m_shellLayoutFinalized)) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (manager != m_dockManager.get() || store != m_shellLayoutStore)
            {
                return seq::CommandCanceled(seq::CanceledReason::Superseded);
            }
            if (!m_saveLastShellLayout) { return seq::CommandDone(); }
            if (pinChanged)
            {
                // Settings refresh can call back into the shell; do not save its older snapshot.
                snapshot = manager->Snapshot();
                if (!final && (m_closing || m_shellLayoutFinalized)) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
                if (manager != m_dockManager.get() || store != m_shellLayoutStore)
                {
                    return seq::CommandCanceled(seq::CanceledReason::Superseded);
                }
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
