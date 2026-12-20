// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "SequencerShortcuts.h"
#include "StringResources.h"
#include "DockManager.h"

#include <utility>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    void MainWindow::InitializeShellSettings()
    {
        auto const localize = [](std::wstring_view key) { return std::wstring{ res::GetString(key) }; };
        THROW_HR_IF(E_UNEXPECTED, !seq::AddSequencerSettings(m_settingsCatalog, localize));
        THROW_HR_IF(E_UNEXPECTED, !seq::AddSequencerShortcutsTab(m_settingsCatalog, localize));

        auto const weak = get_weak();
        m_appearanceSettings = std::make_shared<seq::AppearanceSettingsAdapter>(
            m_document.Journal,
            seq::MakeAppAppearanceSettingsAccess(seq::AppSettings::Current(),
                [weak](seq::AppearanceSetting setting)
                {
                    auto const window = weak.get();
                    THROW_HR_IF(RO_E_CLOSED, !window || window->m_shellTeardownReleased ||
                        ((window->m_closing || window->m_shellChromeDetached) && !(window->m_closing && window->m_shellShutdownRequested &&
                            setting == seq::AppearanceSetting::BackgroundColorArgb)));
                    // Deferred color cancellation still restores the setting after Chrome is gone.
                    if (!window->m_shellChromeDetached) { window->RefreshShellSetting(setting); }
                }, localize));

        InitializePageSettings();

        seq::BindSequencerSettings(m_settingsStore, [weak]() -> std::shared_ptr<seq::AppearanceSettingsAdapter>
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window);
            return window->AcquireShellSettingsAdapter();
        });
    }

    std::shared_ptr<seq::AppearanceSettingsAdapter> MainWindow::AcquireShellSettingsAdapter()
    {
        THROW_HR_IF(RO_E_CLOSED, m_closing || m_shellShutdownRequested || !m_appearanceSettings);
        auto adapter = m_appearanceSettings;
        struct Lease
        {
            Lease(_In_ winrt::com_ptr<MainWindow> owner, _In_ std::shared_ptr<seq::AppearanceSettingsAdapter> adapter) :
                Owner(std::move(owner)), Adapter(std::move(adapter))
            {
                ++Owner->m_shellSettingsLeases;
            }
            ~Lease() noexcept
            {
                Adapter.reset();
                --Owner->m_shellSettingsLeases;
                Owner->ContinueShellShutdown();
            }
            winrt::com_ptr<MainWindow> Owner;
            std::shared_ptr<seq::AppearanceSettingsAdapter> Adapter;
        };
        // A color gesture keeps this lease until its commit or deferred cancellation finishes.
        auto owners = std::make_shared<Lease>(get_strong(), adapter);
        return { std::move(owners), adapter.get() };
    }

    _Use_decl_annotations_
    void MainWindow::RefreshShellSetting(seq::AppearanceSetting setting)
    {
        auto const& settings = seq::AppSettings::Current();
        switch (setting)
        {
        case seq::AppearanceSetting::Style:
        case seq::AppearanceSetting::Theme:
        case seq::AppearanceSetting::Backdrop:
        case seq::AppearanceSetting::UseCustomBackgroundColor:
        case seq::AppearanceSetting::BackgroundColorArgb:
            RefreshStyleChecked();
            // Studio setup and Clock and sync draw with the window's colors.
            CheckSettingsStatePages();
            break;
        case seq::AppearanceSetting::TimelineScrollBar:
        case seq::AppearanceSetting::TimelineScrollBarPlace:
            PlaceTimelineBar();
            break;
        case seq::AppearanceSetting::AutoSave:
            if (m_autosaveTimer != nullptr)
            {
                m_autosaveTimer.Stop();
                if (settings.AutoSave() && m_dirty && !m_path.empty() && !m_readOnly)
                {
                    m_autosaveTimer.Start();
                }
            }
            break;
        case seq::AppearanceSetting::ShowRomanNumerals:
            InvalidateArrange();
            break;
        case seq::AppearanceSetting::NoteNames:
        case seq::AppearanceSetting::NoteNamesCustomFlats:
        case seq::AppearanceSetting::MiddleCOverride:
        case seq::AppearanceSetting::MiddleCDefault:
            RefreshNoteNames();
            CheckSettingsStatePages();
            break;
        case seq::AppearanceSetting::DefaultOutput:
            Publish();
            break;
        case seq::AppearanceSetting::ShowAssistant:
            break;
        // The Chords window shows the words and the On hover toggle; File > New reads the last.
        case seq::AppearanceSetting::ChordTheoryTerms:
        case seq::AppearanceSetting::PlayChordsOnHover:
            QueueChordsPaneUpdate(true);
            break;
        case seq::AppearanceSetting::KeyAndChordsInNewSequences:
            break;
        // The kind of file is read when a recording starts, and the folder when it's saved.
        case seq::AppearanceSetting::PerformanceFolder:
        case seq::AppearanceSetting::PerformanceFormat:
            break;
        case seq::AppearanceSetting::AlwaysOnTop:
        {
            auto const wasSyncing = std::exchange(m_syncingAlwaysOnTop, true);
            auto restore = wil::scope_exit([this, wasSyncing]() noexcept { m_syncingAlwaysOnTop = wasSyncing; });
            if (m_shellStarted && m_dockManager)
            {
                auto const manager = m_dockManager.get();
                auto const main = manager->Current().MainWindow();
                THROW_HR_IF(E_UNEXPECTED, !main);
                ShellTransitionOperation operation{ *this };
                THROW_HR_IF(E_FAIL, !manager->SetPinned(main->id, settings.AlwaysOnTop()));
                THROW_HR_IF(RO_E_CLOSED, m_closing || manager != m_dockManager.get());
                THROW_HR_IF(E_FAIL, !m_shellTransitionResult.IsDone());
            }
            else { m_chrome.ApplyAlwaysOnTop(); }
            AlwaysOnTopToggle().IsChecked(settings.AlwaysOnTop());
            break;
        }
        default:
            winrt::throw_hresult(E_INVALIDARG);
        }

        if (seq::HasSequencerSettingRow(setting))
        {
            for (auto const& definition : seq::AppearanceSettingsCatalog())
            {
                if (definition.Setting == setting)
                {
                    m_settingsStore.NotifyChanged(std::wstring{ definition.Key });
                    break;
                }
            }
        }
    }

    _Use_decl_annotations_
    bool MainWindow::ChangeShellSetting(std::wstring_view key, std::wstring_view value) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const adapter = !owner->m_closing && owner->m_appearanceSettings ? owner->AcquireShellSettingsAdapter() : nullptr;
            auto const result = owner->m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                adapter ? adapter->Change(key, value) : seq::CommandNotAvailable(seq::CommandShellMessageKey);
            if (result.IsDone()) { return true; }
            MIDIAPP_LOG_WARNING(seq::DescribeForLog(L"settings.set", result).c_str());
            if (!m_closing) { ShowMessage(res::GetString(result.MessageKey)); }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            try
            {
                if (!m_closing) { ShowMessage(res::GetString(seq::UnexpectedFailureMessageKey)); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report a setting change failure.")
        }
        return false;
    }
}
