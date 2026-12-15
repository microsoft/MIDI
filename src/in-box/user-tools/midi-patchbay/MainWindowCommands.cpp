// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What each command in PatchbayCommands.cpp does in this window, and when it can run. The keys,
// the menu bar, the toolbar, the patch header, the context menus and the command palette all come
// through RunCommand, so an action works the same however it is started.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "App.xaml.h"
#include "PatchbayAutomation.h"
#include "SettingsWindowHost.h"
#include "StringResources.h"

using namespace winrt::Microsoft::UI::Xaml;

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        constexpr wchar_t OnlineHelpUri[] = L"https://microsoft.github.io/MIDI/tools/midipatchbay/";

        bool IsKeyDown(_In_ int virtualKey) noexcept
        {
            return (::GetKeyState(virtualKey) & 0x8000) != 0;
        }
    }

    void MainWindow::InitializeCommands() noexcept
    {
        try
        {
            auto const failed = patchbay::commands::RegisterCommands(m_commands,
                [](std::wstring const& key) { return std::wstring{ resources::GetString(key) }; },
                [this](patchbay::commands::CommandSpec const& spec) { return CommandActionFor(spec.Id); });

            for (auto const& id : failed)
            {
                MIDIAPP_LOG_INFO_WITH_DETAIL(L"A command could not be registered.", id.c_str());
            }

            // Scripts and MCP clients read the patch through this. It lives in the window's own
            // registry, so it goes with the window.
            if (!patchbay::automation::RegisterPatchInspection(m_commands,
                [weak = get_weak()]()
                {
                    auto const strong = weak.get();
                    return strong != nullptr ? strong->InspectPatch() : patchbay::automation::PatchInspection{};
                },
                [](std::wstring_view key) { return std::wstring{ resources::GetString(key) }; }))
            {
                MIDIAPP_LOG_INFO_WITH_DETAIL(L"A command could not be registered.", patchbay::automation::InspectCommandId);
            }

            // The customer's own keys, changed in Settings (which then hands them to every window
            // through ApplyShortcutOverrides). A file that can't be read leaves the default keys.
            if (auto const file = patchbay::ShortcutsFile(); std::filesystem::exists(file))
            {
                std::wstring error{};

                if (!m_commands.LoadOverridesFile(file, &error))
                {
                    MIDIAPP_LOG_INFO_WITH_DETAIL(L"Unable to read the keyboard shortcuts file.", error.c_str());
                }
            }

            m_commandOverridesToken = m_commands.AddOverridesListener([weak = get_weak()]()
                {
                    if (auto strong = weak.get())
                    {
                        strong->RefreshCommandText();
                    }
                });

            RefreshCommandText();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set up the commands.")
    }

    void MainWindow::ShutdownCommands() noexcept
    {
        try
        {
            if (m_commandOverridesToken != 0)
            {
                m_commands.RemoveListener(std::exchange(m_commandOverridesToken, 0));
            }

            m_refreshMenuBar = nullptr;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to shut down the commands.")
    }

    _Use_decl_annotations_
    void MainWindow::ApplyShortcutOverrides(std::wstring const& json) noexcept
    {
        try
        {
            if (m_closing)
            {
                return;
            }

            std::wstring error{};

            if (!m_commands.LoadOverrides(json, &error))
            {
                MIDIAPP_LOG_INFO_WITH_DETAIL(L"Unable to take the changed keyboard shortcuts.", error.c_str());
            }

            RefreshCommandText();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to take the changed keyboard shortcuts.")
    }

    _Use_decl_annotations_
    patchbay::commands::CommandAction MainWindow::CommandActionFor(std::wstring const& id)
    {
        // The registry lives in this window and goes with it, so these never outlive it.
        patchbay::commands::CommandAction action{};
        action.WhyNot = [this, id]() { return CommandWhyNot(id); };

        auto const anchorOr = [this](xaml::FrameworkElement const& fallback)
            {
                return m_commandAnchor != nullptr ? m_commandAnchor : fallback;
            };

        if (id == L"file.save") { action.Run = [this]() { ShowSavePatchDialogAsync(); }; }
        else if (id == L"file.deletePatch") { action.Run = [this]() { ShowDeletePatchDialogAsync(); }; }
        else if (id == L"file.closeWindow")
        {
            // Queued: a key press reaches this from inside the docking library, which mustn't be
            // let go of while it's still handling the key.
            action.Run = [this]()
                {
                    if (auto const queue = DispatcherQueue())
                    {
                        queue.TryEnqueue([weak = get_weak()]()
                            {
                                if (auto strong = weak.get())
                                {
                                    strong->CloseEditor();
                                }
                            });
                    }
                };
        }
        else if (id == L"edit.undo") { action.Run = [this]() { Undo(); }; }
        else if (id == L"edit.redo") { action.Run = [this]() { Redo(); }; }
        else if (id == L"edit.cut") { action.Run = [this]() { CutSelection(); }; }
        else if (id == L"edit.copy") { action.Run = [this]() { CopySelection(); }; }
        else if (id == L"edit.paste") { action.Run = [this]() { PasteAsync(); }; }
        else if (id == L"edit.duplicate") { action.Run = [this]() { DuplicateSelection(); }; }
        else if (id == L"edit.delete") { action.Run = [this]() { DeleteSelection(); }; }
        else if (id == L"edit.stepSettings")
        {
            action.Run = [this]()
                {
                    if (auto const selected = m_canvas.SelectedNodeIds(); selected.size() == 1)
                    {
                        ShowBlockDialogAsync(selected.front());
                    }
                };
        }
        else if (id == L"edit.selectAll") { action.Run = [this]() { SelectEverything(); }; }
        else if (id == L"app.commandPalette") { action.Run = [this]() { ShowCommandPalette(); }; }
        else if (id == L"view.zoomIn") { action.Run = [this]() { StepZoom(true); }; }
        else if (id == L"view.zoomOut") { action.Run = [this]() { StepZoom(false); }; }
        else if (id == L"view.zoomToFit") { action.Run = [this]() { ZoomToFit(); }; }
        else if (id == L"view.steps") { action.Run = [this]() { TogglePane(patchbay::StepsPaneId); }; }
        else if (id == L"view.endpoints") { action.Run = [this]() { TogglePane(patchbay::EndpointsPaneId); }; }
        else if (id == L"view.inspector") { action.Run = [this]() { TogglePane(patchbay::InspectorPaneId); }; }
        else if (id == L"view.memoriesAndTags") { action.Run = [this]() { ShowLogicNames(!m_showingLogicNames); }; }
        else if (id == L"layout.reset") { action.Run = [this]() { ResetLayout(); }; }
        else if (id == L"view.liveRouting")
        {
            action.Run = [this]()
                {
                    ShowLiveRouting(!m_showingLiveRouting);
                    LiveRoutingToggle().IsChecked(m_showingLiveRouting);
                };
        }
        else if (id == L"patch.routing") { action.Run = [this]() { ToggleRouting(); }; }
        else if (id == L"patch.startAutomatically") { action.Run = [this]() { ToggleStartAutomatically(); }; }
        else if (id == L"patch.waitForSendComplete") { action.Run = [this]() { ToggleWaitForSendComplete(); }; }
        else if (id == L"patch.autoArrange") { action.Run = [this]() { m_canvas.AutoArrange(); }; }
        else if (id == L"patch.watch") { action.Run = [this]() { WatchSelection(); }; }
        else if (id == L"patch.showLoop") { action.Run = [this]() { ShowFirstLoop(); }; }
        else if (id == L"insert.endpoint") { action.Run = [this, anchorOr]() { ShowEndpointPalette(anchorOr(AddEndpointButton())); }; }
        else if (id == L"insert.loopback") { action.Run = [this]() { ShowCreateLoopbackDialogAsync(); }; }
        else if (id == L"tools.test") { action.Run = [this, anchorOr]() { ShowTestMenu(anchorOr(TestButton())); }; }
        else if (id == L"tools.traceMessages") { action.Run = [this]() { ShowTraceDialogAsync(); }; }
        else if (id == L"window.library") { action.Run = []() { App::ActivateLibraryWindow(); }; }
        else if (id == L"app.onlineHelp") { action.Run = [this]() { OpenOnlineHelpAsync(); }; }
        else if (id == L"script.run")
        {
            // Queued, like Settings: the key may arrive from inside the docking library, which
            // is about to show the pane.
            action.Run = [this]()
                {
                    if (auto const queue = DispatcherQueue())
                    {
                        queue.TryEnqueue([weak = get_weak()]()
                            {
                                if (auto strong = weak.get(); strong != nullptr && !strong->m_closing)
                                {
                                    strong->OpenScriptPane();
                                }
                            });
                    }
                };
        }
        else if (id == L"script.stop") { action.Run = [this]() { StopScript(); }; }
        else if (id == L"settings.open")
        {
            // Queued, like Close window: the key may arrive from inside the docking library.
            action.Run = [this]()
                {
                    if (auto const queue = DispatcherQueue())
                    {
                        queue.TryEnqueue([weak = get_weak()]()
                            {
                                if (auto strong = weak.get(); strong != nullptr && !strong->m_closing)
                                {
                                    App::OpenSettingsWindow(strong->m_chrome.WindowHandle());
                                }
                            });
                    }
                };
        }

        return action;
    }

    _Use_decl_annotations_
    std::wstring MainWindow::CommandWhyNot(std::wstring const& id) noexcept
    {
        try
        {
            // These work with or without a patch.
            if (id == L"app.commandPalette" || id == L"app.onlineHelp" ||
                id == L"window.library" || id == L"file.closeWindow" || id == L"settings.open")
            {
                return {};
            }

            // The panes only move, open and close when the window could be docked.
            if (id == L"view.steps" || id == L"view.endpoints" || id == L"view.inspector" || id == L"layout.reset")
            {
                return m_dockManager != nullptr && !m_closing
                    ? std::wstring{}
                    : std::wstring{ resources::GetString(L"CommandWhyNotNoPanes") };
            }

            if (id == L"script.stop")
            {
                return m_scriptRun != nullptr && !m_closing
                    ? std::wstring{}
                    : std::wstring{ resources::GetString(L"ScriptNotRunning") };
            }

            if (id == L"script.run" && (m_dockManager == nullptr || m_closing))
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotNoPanes") };
            }

            if (m_closing || CurrentPatch() == nullptr)
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotNoPatch") };
            }

            auto const hasNodes = !m_canvas.SelectedNodeIds().empty();
            auto const kind = m_canvas.SelectionKind();
            auto const nothingSelected = std::wstring{ resources::GetString(L"CommandWhyNotNothingSelected") };

            if (id == L"edit.undo" && m_undoStates.empty())
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotNothingToUndo") };
            }

            if (id == L"edit.redo" && m_redoStates.empty())
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotNothingToRedo") };
            }

            if ((id == L"edit.cut" || id == L"edit.copy" || id == L"edit.duplicate") && !hasNodes)
            {
                return nothingSelected;
            }

            if (id == L"edit.delete" && !hasNodes && kind != patchbay::CanvasSelectionKind::Connection)
            {
                return nothingSelected;
            }

            if (id == L"edit.stepSettings" &&
                (kind != patchbay::CanvasSelectionKind::Block || m_canvas.SelectedNodeIds().size() != 1))
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotSelectOneStep") };
            }

            if (id == L"patch.watch" &&
                kind != patchbay::CanvasSelectionKind::Connection &&
                kind != patchbay::CanvasSelectionKind::Block &&
                kind != patchbay::CanvasSelectionKind::Endpoint)
            {
                return nothingSelected;
            }

            if (id == L"patch.showLoop")
            {
                auto const& analysis = Analysis();

                if (analysis.Loops.empty() || analysis.Loops.front().ConnectionIds.empty())
                {
                    return std::wstring{ resources::GetString(L"CommandWhyNotNoLoop") };
                }
            }

            return {};
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to tell whether a command can run.");
            return std::wstring{ resources::GetString(L"CommandWhyNotNoPatch") };
        }
    }

    _Use_decl_annotations_
    bool MainWindow::CommandChecked(std::wstring const& id) noexcept
    {
        try
        {
            if (id == L"view.memoriesAndTags")
            {
                return m_showingLogicNames;
            }

            if (id == L"view.liveRouting")
            {
                return m_showingLiveRouting;
            }

            if (id == L"view.steps")
            {
                return IsDockedPaneOpen(patchbay::StepsPaneId);
            }

            if (id == L"view.endpoints")
            {
                return IsDockedPaneOpen(patchbay::EndpointsPaneId);
            }

            if (id == L"view.inspector")
            {
                return IsDockedPaneOpen(patchbay::InspectorPaneId);
            }

            auto const* patch = CurrentPatch();

            if (patch == nullptr)
            {
                return false;
            }

            if (id == L"patch.routing")
            {
                return patchbay::PatchLibrary::Current().IsRouting(m_patchKey);
            }

            if (id == L"patch.startAutomatically")
            {
                return !patch->FilePath.empty() && patch->ActivateAtStartup;
            }

            if (id == L"patch.waitForSendComplete")
            {
                return patch->WaitForSendComplete;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to tell whether a command is on.")

        return false;
    }

    _Use_decl_annotations_
    bool MainWindow::RunCommand(std::wstring const& id, commandkit::Source source, xaml::FrameworkElement const& anchor) noexcept
    {
        try
        {
            m_commandAnchor = anchor;
            auto const resetAnchor = wil::scope_exit([this]() { m_commandAnchor = nullptr; });

            commandkit::RunOptions options{};
            options.source = source;

            auto const run = m_commands.Start(id, std::move(options));

            return run != nullptr && run->State() != commandkit::RunState::Failed;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to run a command.")

        return false;
    }

    _Use_decl_annotations_
    winrt::hstring MainWindow::ShortcutText(std::wstring const& id) noexcept
    {
        try
        {
            auto const shortcuts = m_commands.Effective(id);
            std::wstring text{};

            for (auto const& shortcut : shortcuts)
            {
                auto const one = commandkit::DisplayText(shortcut);

                if (one.empty())
                {
                    continue;
                }

                text = text.empty() ? one : std::wstring{ resources::FormatString(L"ShortcutAlternatives", text, one) };
            }

            return winrt::hstring{ text };
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show a command's keys.")

        return {};
    }

    void MainWindow::RefreshCommandText() noexcept
    {
        try
        {
            // A button names its command, with the keys, so the keys are found by hovering.
            auto const setTip = [this](xaml::DependencyObject const& target, std::wstring const& id)
                {
                    auto const* spec = patchbay::commands::FindCommandSpec(id);

                    if (spec == nullptr)
                    {
                        return;
                    }

                    auto const name = std::wstring{ resources::GetString(spec->NameKey) };
                    auto const keys = std::wstring{ ShortcutText(id) };

                    controls::ToolTipService::SetToolTip(target, winrt::box_value(keys.empty()
                        ? winrt::hstring{ name }
                        : resources::FormatString(L"CommandTipFormat", name, keys)));
                };

            setTip(UndoButton(), L"edit.undo");
            setTip(RedoButton(), L"edit.redo");
            setTip(CutButton(), L"edit.cut");
            setTip(CopyButton(), L"edit.copy");
            setTip(PasteButton(), L"edit.paste");
            setTip(DeleteButton(), L"edit.delete");
            setTip(ZoomInButton(), L"view.zoomIn");
            setTip(ZoomOutButton(), L"view.zoomOut");
            setTip(ZoomFitButton(), L"view.zoomToFit");

            if (m_refreshMenuBar)
            {
                m_refreshMenuBar();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the commands' keys.")
    }

    _Use_decl_annotations_
    void MainWindow::HandleKeyDown(input::KeyRoutedEventArgs const& args) noexcept
    {
        try
        {
            // Anything the customer might be typing in keeps its keys.
            auto const focused = xaml::Input::FocusManager::GetFocusedElement(Content().XamlRoot());

            if (focused.try_as<controls::TextBox>() != nullptr ||
                focused.try_as<controls::NumberBox>() != nullptr ||
                focused.try_as<controls::AutoSuggestBox>() != nullptr ||
                focused.try_as<controls::RichEditBox>() != nullptr)
            {
                return;
            }

            auto const key = static_cast<uint16_t>(args.Key());

            if (commandkit::IsModifierKey(key))
            {
                return;
            }

            uint8_t modifiers{ commandkit::None };

            if (IsKeyDown(VK_CONTROL)) { modifiers |= commandkit::Ctrl; }
            if (IsKeyDown(VK_MENU)) { modifiers |= commandkit::Alt; }
            if (IsKeyDown(VK_SHIFT)) { modifiers |= commandkit::Shift; }
            if (IsKeyDown(VK_LWIN) || IsKeyDown(VK_RWIN)) { modifiers |= commandkit::Win; }

            // A command that can't run now leaves the key alone, as the old keys did.
            if (m_commands.HandleKey(commandkit::KeyChord{ key, modifiers }, {}) != commandkit::KeyResult::NotHandled)
            {
                args.Handled(true);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to act on a key.")
    }

    void MainWindow::ToggleWaitForSendComplete() noexcept
    {
        try
        {
            if (auto* patch = CurrentPatch())
            {
                patch->WaitForSendComplete = !patch->WaitForSendComplete;
                CommitChange(true, false);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change how the patch sends.")
    }

    void MainWindow::SelectEverything() noexcept
    {
        try
        {
            auto const* patch = CurrentPatch();

            if (patch == nullptr)
            {
                return;
            }

            std::vector<std::wstring> everything{};

            for (auto const& endpoint : patch->Endpoints)
            {
                everything.push_back(endpoint.Id);
            }

            for (auto const& block : patch->Blocks)
            {
                everything.push_back(block.Id);
            }

            m_canvas.SelectNodes(everything);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to select everything.")
    }

    winrt::fire_and_forget MainWindow::OpenOnlineHelpAsync()
    {
        auto strong = get_strong();

        try
        {
            co_await winrt::Windows::System::Launcher::LaunchUriAsync(foundation::Uri{ OnlineHelpUri });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the online help.")
    }
}
