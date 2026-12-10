// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "SequencerShortcuts.h"
#include "ShortcutsView.h"
#include "StringResources.h"

namespace winrt::midisequencer::implementation
{
    namespace
    {
        namespace res = ::midisequencer::resources;

        std::wstring ShortcutNoteText(_In_ seq::ShortcutNote const& note)
        {
            auto const key = seq::ShortcutNoteResourceKey(note.Kind);
            if (note.Kind == seq::ShortcutNoteKind::TakesDocumentedKey)
            {
                return std::wstring{ res::FormatString(key, res::GetString(seq::ShortcutPlaceResourceKey(note.Place)), note.Keys) };
            }
            if (note.Kind == seq::ShortcutNoteKind::PartKeepsKey)
            {
                return std::wstring{ res::FormatString(key, res::GetString(seq::FocusedPartResourceKey(note.Part))) };
            }
            return std::wstring{ res::GetString(key) };
        }
    }

    void MainWindow::InitializeShellShortcuts()
    {
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, m_shortcutStore || !m_applicationCommands || !m_dockManager);
        wil::unique_cotaskmem_string local{};
        THROW_IF_FAILED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &local));
        m_shortcutStore = std::make_shared<seq::SequencerShortcutStore>(
            m_commandRegistry, seq::ShortcutsFileIn(std::filesystem::path{ local.get() }));
        if (!m_shortcutStore->Load()) { ReportShellShortcutProblem(); }
        for (auto const& finding : m_shortcutStore->OverrideFindings())
        {
            if (finding.Kind == seq::ShortcutOverrideFindingKind::DefaultRemoved)
            {
                MIDIAPP_LOG_WARNING(std::format(L"Removed default shortcut {} from {} because it is assigned to {}.",
                    commandkit::ToText(finding.Shortcut), finding.OtherCommandId, finding.CommandId).c_str());
                continue;
            }
            auto const action = finding.Kind == seq::ShortcutOverrideFindingKind::UserConflict ?
                L"Kept conflicting user shortcuts" : L"Kept shortcut prefix conflict";
            MIDIAPP_LOG_WARNING(std::format(L"{}: {} [{}], {} [{}].", action,
                finding.CommandId, commandkit::ToText(finding.Shortcut),
                finding.OtherCommandId, commandkit::ToText(finding.OtherShortcut)).c_str());
        }
    }

    void MainWindow::ReportShellShortcutProblem() noexcept
    {
        try
        {
            auto const store = m_shortcutStore;
            if (!store || store->Problem() == seq::ShortcutFileProblem::None) { return; }
            auto const message = res::FormatString(seq::ShortcutFileProblemResourceKey(store->Problem()),
                store->Detail(), store->UnreadableCopy().filename().wstring());
            MIDIAPP_LOG_WARNING(message.c_str());
            if (store->Error())
            {
                MIDIAPP_LOG_WARNING(std::format(L"Keyboard shortcut file error: {}.", store->Error().value()).c_str());
            }
            if (!m_closing) { ShowMessage(message); }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to report a keyboard shortcut file problem.")
    }

    xaml::UIElement MainWindow::CreateShellShortcutsPane()
    {
        THROW_HR_IF(RO_E_CLOSED, m_closing);
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, !m_shortcutStore);
        auto const weak = get_weak();
        auto const root = std::make_shared<winrt::weak_ref<xaml::FrameworkElement>>();
        commandkit::ui::ShortcutsHost host{};
        host.registry = &m_commandRegistry;
        host.name = res::GetString(L"SettingsTabShortcuts");
        host.policy.canChange = [](commandkit::CommandInfo const& info)
        {
            return seq::CanChangeSequencerShortcut(info.id);
        };
        host.policy.whyNotShortcut = [registry = &m_commandRegistry](commandkit::CommandInfo const& info, commandkit::Shortcut const& shortcut)
        {
            auto const note = seq::ShortcutRefusalNote(*registry, info.id, shortcut);
            return note ? ShortcutNoteText(*note) : std::wstring{};
        };
        host.shortcutsChanged = [weak]() noexcept
        {
            try
            {
                if (auto window = weak.get(); window && !window->m_closing)
                {
                    auto const store = window->m_shortcutStore;
                    THROW_HR_IF(E_ILLEGAL_METHOD_CALL, !store);
                    if (!store->Save()) { window->ReportShellShortcutProblem(); }
                    window->RefreshTransportShortcutTips();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to save the keyboard shortcuts.")
        };
        host.addDetails = [registry = &m_commandRegistry](controls::Panel const& detail, commandkit::CommandInfo const& info)
        {
            std::set<std::wstring> shown{};
            for (auto const& shortcut : registry->Effective(info.id))
            {
                for (auto const& note : seq::ShortcutNotes(*registry, info.id, shortcut))
                {
                    auto const text = ShortcutNoteText(note);
                    if (!shown.insert(text).second) { continue; }
                    controls::TextBlock line{};
                    line.Text(text);
                    line.TextWrapping(xaml::TextWrapping::Wrap);
                    detail.Children().Append(line);
                }
            }
        };
        host.run = [weak, root](std::wstring const& id) noexcept
        {
            try
            {
                auto const window = weak.get();
                if (!window || window->m_closing) { return; }
                auto const content = root->get();
                auto const origin = content ? content.XamlRoot() : nullptr;
                if (!content || !content.IsLoaded() || !origin)
                {
                    auto result = seq::CommandNotAvailable(L"ShellHostUnavailable");
                    window->ReportShellDialogResult(result);
                    return;
                }
                if (seq::FindCommand(id))
                {
                    window->InvokeApplicationCommandInContext(id, commandkit::Source::Button,
                        window->ReadApplicationCommandContext(origin));
                }
                else
                {
                    commandkit::RunOptions options{};
                    options.source = commandkit::Source::Button;
                    window->m_commandRegistry.Start(id, std::move(options));
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                try
                {
                    if (auto window = weak.get())
                    {
                        auto result = seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Running a command from Keyboard shortcuts failed.");
                        window->ReportShellDialogResult(result);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to report a Keyboard shortcuts command failure.")
            }
        };

        auto view = std::make_shared<commandkit::ui::ShortcutsView>(std::move(host));
        auto const content = view->MakeRoot().as<xaml::FrameworkElement>();
        automation::AutomationProperties::SetAutomationId(content, L"settings:keyboard.shortcuts");
        *root = winrt::make_weak(content);
        // Retired roots can still own queued view callbacks until the docking content is discarded.
        m_shortcutViews.push_back(std::move(view));
        return content;
    }
}
