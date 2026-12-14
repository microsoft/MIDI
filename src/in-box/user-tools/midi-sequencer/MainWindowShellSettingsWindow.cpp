// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "SequencerShortcuts.h"
#include "SettingsView.h"
#include "ChoiceList.h"
#include "SpinButtons.h"

namespace winrt::midisequencer::implementation
{
    void MainWindow::InitializeShellSettingsWindow()
    {
        THROW_HR_IF(RO_E_CLOSED, m_closing);
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, !m_dockManager || !m_shortcutStore || !m_applicationCommands ||
            m_settingsWindow || m_sequencerSettingsPages);
        auto const weak = get_weak();
        seq::SequencerSettingsPagesHost pages{};
        pages.Adapter = [weak]()
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window);
            return window->AcquireShellSettingsAdapter();
        };
        pages.Outputs = [weak]()
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing);
            auto const directory = window->m_directory;
            THROW_HR_IF(E_UNEXPECTED, !directory);
            auto const synth = directory->SynthEndpointId();
            seq::SettingsOutputSnapshot result{};
            for (auto const& endpoint : directory->Snapshot())
            {
                auto const& live = endpoint.Live;
                if (live.EndpointDeviceId.empty() ||
                    !std::any_of(live.DestinationGroups.begin(), live.DestinationGroups.end(), [](bool output) { return output; }))
                {
                    continue;
                }
                auto reference = seq::EndpointDirectory::MakeRef(live);
                if (!synth.empty() && midiapp::ChoiceEndpointIdsMatch(reference.Id, synth))
                {
                    result.GeneralMidiSynth = reference;
                }
                result.Choices.push_back(std::move(reference));
            }
            return result;
        };
        pages.Report = [weak](seq::CommandResult const& result) noexcept
        {
            try
            {
                if (auto window = weak.get())
                {
                    auto reported = result;
                    window->ReportShellDialogResult(reported);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report a custom Settings page operation.")
        };
        pages.InvalidateCommands = [weak]() noexcept
        {
            if (auto window = weak.get(); window && !window->m_closing) { window->UpdateUndoButtons(); }
        };
        pages.Styles = [weak]()
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing);
            return window->m_styles;
        };
        pages.MakeStylePreview = [weak](themeengine::ThemeDefinition const& definition,
            bool dark, std::optional<themeengine::Color> tint)
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing);
            return window->MakeStylePreview(definition, dark, tint);
        };
        pages.UsualPerformanceFolder = [weak]()
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing);
            return window->UsualPerformanceFolder();
        };
        pages.PickPerformanceFolder = [weak](xaml::XamlRoot const& root, std::wstring const& chosen) -> std::optional<std::wstring>
        {
            auto const window = weak.get();
            if (!window || window->m_closing)
            {
                return std::nullopt;
            }
            return window->PickPerformanceFolder(root, chosen);
        };
        pages.ValueFormatChanged = [weak]() noexcept
        {
            if (auto const window = weak.get(); window && !window->m_closing) { window->RedrawValuesEverywhere(); }
        };
        m_sequencerSettingsPages = std::make_unique<seq::SequencerSettingsPages>(std::move(pages));

        auto const expected = std::make_shared<std::weak_ptr<settingskit::ui::SettingsWindow>>();
        settingskit::ui::SettingsHost host{};
        host.dock = m_dockManager.get();
        host.catalog = &m_settingsCatalog;
        host.store = &m_settingsStore;
        host.commands = &m_commandRegistry;
        host.configureNumberBox = [](controls::NumberBox const& box) { midiapp::UseTouchSpinButtons(box); };
        host.firstArea = seq::settingsids::AppearanceArea;
        host.makeCustomTab = [weak](settingskit::ui::SettingsPage& page) -> std::shared_ptr<settingskit::ui::CustomTab>
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing || !window->m_sequencerSettingsPages);
            if (auto state = window->MakeSettingsStatePage(page)) { return state; }
#ifdef MIDISEQUENCER_SCRIPTS_AND_MCP
            if (auto mcp = window->MakeMcpSettingsPage(page)) { return mcp; }
#endif
            return window->m_sequencerSettingsPages->MakeCustomTab(page);
        };
        host.makePane = [weak](settingskit::Tab const& tab) -> xaml::UIElement
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing);
            return tab.id == seq::settingsids::ShortcutsTab ? window->CreateShellShortcutsPane() : nullptr;
        };
        host.later = [weak, expected](std::function<void()> work) noexcept
        {
            try
            {
                auto const window = weak.get();
                if (!window || window->m_closing || expected->expired()) { return; }
                THROW_HR_IF(E_UNEXPECTED, !window->DispatcherQueue().TryEnqueue(
                    winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                    [weak, expected, work = std::move(work)]() noexcept
                    {
                        try
                        {
                            auto const window = weak.get();
                            auto const settings = expected->lock();
                            if (window && !window->m_closing && settings && settings == window->m_settingsWindow) { work(); }
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to finish a queued Settings view update.")
                    }));
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to queue a Settings view update.")
        };
        host.run = [weak, expected](std::wstring const& id, commandkit::Record args, commandkit::Source source) noexcept
        {
            try
            {
                auto const window = weak.get();
                auto const settings = expected->lock();
                THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing || !settings || settings != window->m_settingsWindow);
                THROW_HR_IF(E_INVALIDARG, id != L"settings.set" && id != L"settings.reset" &&
                    id != L"edit.undo" && id != L"edit.redo");
                seq::ApplicationCommandArguments arguments{};
                for (auto const& [name, value] : args)
                {
                    if (commandkit::SameName(name, L"Path"))
                    {
                        THROW_HR_IF(E_INVALIDARG, arguments.Path || value.GetKind() != commandkit::Value::Kind::Text);
                        arguments.Path = value.AsText();
                    }
                    else if (commandkit::SameName(name, L"Tab"))
                    {
                        THROW_HR_IF(E_INVALIDARG, arguments.Tab || value.GetKind() != commandkit::Value::Kind::Text);
                        arguments.Tab = value.AsText();
                    }
                    else if (commandkit::SameName(name, L"Value"))
                    {
                        THROW_HR_IF(E_INVALIDARG, arguments.Value);
                        arguments.Value = value;
                    }
                    else { winrt::throw_hresult(E_INVALIDARG); }
                }
                if (id == L"settings.set" || id == L"settings.reset")
                {
                    auto result = window->m_sequencerSettingsPages->FinishColorEdit(true);
                    if (!result.IsDone())
                    {
                        window->ReportShellDialogResult(result);
                        return;
                    }
                }
                THROW_HR_IF(RO_E_CLOSED, window->m_closing || settings != window->m_settingsWindow);
                // Settings commands use the shared journal, not the search box's text history.
                window->InvokeApplicationCommandInContext(id, source,
                    window->CaptureApplicationCommandContext(), std::move(arguments));
                window->UpdateUndoButtons();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                try
                {
                    if (auto window = weak.get())
                    {
                        auto result = seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"A Settings window command failed.");
                        window->ReportShellDialogResult(result);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to report a Settings window command failure.")
            }
        };
        m_settingsWindow = std::make_shared<settingskit::ui::SettingsWindow>(std::move(host));
        *expected = m_settingsWindow;
        m_settingsWindowListener = m_settingsStore.AddListener([weak, expected](std::wstring const& id) noexcept
        {
            try
            {
                auto const window = weak.get();
                auto const settings = expected->lock();
                if (window && !window->m_closing && settings && settings == window->m_settingsWindow)
                {
                    settings->SettingChanged(id);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to refresh a changed Settings row.")
        });
        m_settingsWindow->RegisterPanes();
        auto const manager = m_dockManager.get();
        THROW_HR_IF(RO_E_CLOSED, m_closing || !manager);
        for (auto const registered : manager->Panes())
        {
            if (!registered->id.starts_with(L"settings:")) { continue; }
            auto pane = *registered;
            auto create = std::move(pane.create);
            pane.create = [weak, expected, create = std::move(create)]() -> xaml::UIElement
            {
                auto const window = weak.get();
                auto const settings = expected->lock();
                THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing || !settings || settings != window->m_settingsWindow);
                auto const content = create();
                if (!window->m_closing && settings == window->m_settingsWindow) { window->BindNativeStatusHints(content); }
                return content;
            };
            ConfigureShellPaneEscape(pane);
            manager->RegisterPane(std::move(pane));
            THROW_HR_IF(RO_E_CLOSED, m_closing || m_dockManager.get() != manager);
        }
    }

    seq::CommandResult MainWindow::ShowShellSettings() noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager;
            auto const settings = m_settingsWindow;
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (!manager || !settings) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            if (!settings->IsOpen()) { return ToggleShellSettings(); }
            manager->FocusPane(L"settings:tree");
            if (m_closing || manager != m_dockManager || settings != m_settingsWindow)
            {
                return seq::CommandCanceled(seq::CanceledReason::Superseded);
            }
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to bring Settings forward.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"The Settings pane could not be shown.");
    }

    seq::CommandResult MainWindow::ToggleShellSettings() noexcept
    {
        try
        {
            // The Settings tree's pane, as the windowing library's README names it.
            constexpr wchar_t SettingsTreePane[] = L"settings:tree";
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            auto const settings = m_settingsWindow;
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (!manager || !settings) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }

            // SettingsWindow::Open with nothing given closes a floating Settings window that has the
            // keys, and otherwise opens it or brings it forward. Tell which it will do the same way.
            auto const place = manager->Current().Find(SettingsTreePane);
            auto const window = place ? manager->Current().Window(place->window) : nullptr;
            auto const closes = window && !window->isMain && manager->FocusedWindow() == place->window;

            ShellTransitionOperation operation{ *this };
            settings->Open({}, {}, {});
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (manager != m_dockManager.get() || settings != m_settingsWindow)
            {
                return seq::CommandCanceled(seq::CanceledReason::Superseded);
            }
            if (!m_shellTransitionResult.IsDone()) { return m_shellTransitionResult; }
            if (closes)
            {
                return settings->IsOpen() ? seq::CommandNotAvailable(L"ShellHostUnavailable") : seq::CommandDone();
            }
            return settings->IsOpen() && manager->FocusedPane() == SettingsTreePane ?
                seq::CommandDone() : seq::CommandNotAvailable(L"ShellHostUnavailable");
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open or close the Settings window.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"The Settings window could not be opened or closed.");
    }
}
