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
    void MainWindow::ConfigureShellAppearanceHistory(docking::ui::DockOptions& options)
    {
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, options.recordUndo);
        options.recordUndo = [weak = get_weak()](std::wstring const& name, std::function<void()>, std::function<void()>)
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing || !window->m_shellSettingsJournal);
            auto const result = window->m_shellSettingsJournal->RecordAppearance(name);
            if (result != seq::SettingApplyResult::Done)
            {
                MIDIAPP_LOG_WARNING(std::format(L"Shell appearance history could not be recorded: {}.", static_cast<int>(result)).c_str());
                winrt::throw_hresult(E_FAIL);
            }
            window->UpdateUndoButtons();
        };
    }

    void MainWindow::InitializeShellAppearance()
    {
        auto const owner = get_strong();
        auto const manager = m_dockManager.get();
        THROW_HR_IF(RO_E_CLOSED, m_closing || !manager);
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, !m_appearanceSettings || !m_pageSettings || m_shellSettingsJournal);
        try
        {
            auto const text = seq::AppSettings::Current().WindowingAppearance();
            if (!text.empty())
            {
                std::wstring error{};
                auto const appearance = docking::AppearanceFromJson(text, &error);
                if (appearance) { manager->SetAppearance(*appearance); }
                else { MIDIAPP_LOG_WARNING(error.c_str()); }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to load the shell appearance; using the current appearance.")
        THROW_HR_IF(RO_E_CLOSED, m_closing || m_shellChromeDetached || manager != m_dockManager.get());

        auto const current = [weak = get_weak(), expected = std::weak_ptr{ m_dockManager }]()
        {
            auto window = weak.get();
            if (!window || window->m_closing || window->m_shellChromeDetached || window->m_shellTeardownReleased ||
                !window->IsShellManager(expected)) { return winrt::com_ptr<MainWindow>{}; }
            return window;
        };
        seq::ShellAppearanceAccess access{};
        access.Read = [current]() -> std::optional<docking::Appearance>
        {
            if (auto window = current()) { return window->m_dockManager->GetAppearance(); }
            return std::nullopt;
        };
        access.Apply = [current](docking::Appearance const& appearance)
        {
            auto const window = current();
            THROW_HR_IF(RO_E_CLOSED, !window);
            auto const host = window->m_dockManager.get();
            auto const before = host->GetAppearance();
            ShellTransitionOperation operation{ *window };
            try
            {
                host->SetAppearance(appearance);
                THROW_HR_IF(RO_E_CLOSED, !current());
                // SetAppearance keeps its new value even when the consumer refuses the rebuild.
                THROW_HR_IF(E_FAIL, !window->m_shellTransitionResult.IsDone());
                seq::AppSettings::Current().WindowingAppearance(docking::AppearanceToJson(host->GetAppearance()));
            }
            catch (...)
            {
                auto const failure = std::current_exception();
                try
                {
                    if (current())
                    {
                        ShellTransitionOperation rollback{ *window };
                        host->SetAppearance(before);
                        THROW_HR_IF(E_FAIL, !window->m_shellTransitionResult.IsDone());
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to restore the shell appearance after an apply failure.")
                std::rethrow_exception(failure);
            }
        };
        m_shellSettingsJournal = std::make_unique<seq::ShellSettingsJournal>(
            m_document.Journal, *m_pageSettings, std::move(access));
        // Only MainWindow owns the manager. These callbacks borrow it without locking a weak_ptr.
        manager->SetAppearanceApplier([current](docking::Appearance const& appearance)
        {
            auto const window = current();
            THROW_HR_IF(RO_E_CLOSED, !window || !window->m_shellSettingsJournal);
            window->m_shellSettingsJournal->ApplyAppearance(appearance);
        });
    }
}
