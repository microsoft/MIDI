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
    namespace
    {
        // True when the key could start, or finish, a shortcut of a command the app didn't register
        // itself: a docking command, which acts on the last pane that had focus.
        bool CouldRunDockingCommand(_In_ commandkit::CommandRegistry const& registry, _In_ commandkit::KeyChord chord)
        {
            // While a two-key shortcut waits, the key can only finish one, so only second keys count.
            bool const waiting = !registry.PendingText().empty();
            for (auto const info : registry.Commands())
            {
                auto const mapped = seq::FindCommand(info->id);
                if (mapped && mapped->Operation != seq::ApplicationCommand::None) { continue; }
                for (auto const& shortcut : registry.Effective(info->id))
                {
                    auto const& keys = shortcut.chords;
                    if (waiting ? keys.size() == 2 && keys[1] == chord : !keys.empty() && keys[0] == chord) { return true; }
                }
            }
            return false;
        }
    }

    _Use_decl_annotations_
    void MainWindow::ConfigureShellInput(docking::ui::DockOptions& options)
    {
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, options.routeShortcut || m_shellInputReady);
        options.routeShortcut = [weak = get_weak()](docking::ShortcutKeyEvent const& event) noexcept
        {
            try
            {
                auto const window = weak.get();
                if (!window || window->m_closing || !window->m_shellInputReady)
                {
                    return docking::ShortcutRoute::FocusedControl;
                }
                // Taken here, so a key a command routes while it runs isn't treated as the status bar's.
                bool const statusBar = std::exchange(window->m_routingStatusBarKey, false);
                if (!event.down) { return docking::ShortcutRoute::Registry; }
                auto const root = window->ShellWindowRoot(event.window);
                THROW_HR_IF(RO_E_CLOSED, !root);
                auto const context = window->ReadApplicationCommandContext(root);
                auto const editor = window->FocusedClipEditor(root);
                seq::FocusState const focus{
                    context.FocusedPane == L"pane.stage" ? seq::FocusArea::StagePane :
                        context.FocusedPane == L"pane.eventList" ? seq::FocusArea::EventList : seq::FocusArea::Main,
                    context.Focus,
                    editor ? editor->m_patternStepByKeys && editor->m_pattern.HasSelection() :
                        window->m_patternStepByKeys && window->m_pattern.HasSelection() };
                seq::KeyChord const chord{ event.key, (event.modifiers & commandkit::Ctrl) != 0,
                    (event.modifiers & commandkit::Shift) != 0, (event.modifiers & commandkit::Alt) != 0,
                    (event.modifiers & commandkit::Win) != 0 };
                switch (seq::RouteKey(focus, chord))
                {
                case seq::KeyRoute::SetlistStep:
                    window->StepSetlistInRoot(event.key == seq::RoutedKeys::F8, root);
                    return docking::ShortcutRoute::Handled;
                case seq::KeyRoute::StageLeavesOut:
                case seq::KeyRoute::FocusedPart:
                    return docking::ShortcutRoute::FocusedControl;
                case seq::KeyRoute::Shortcut:
                    // The status bar isn't in a pane, but a docking command run from there would act on
                    // the last pane that had focus. Only the app's own commands run from the status
                    // bar, and they read where focus really is.
                    if (statusBar && CouldRunDockingCommand(window->m_commandRegistry, commandkit::KeyChord{ event.key, event.modifiers }))
                    {
                        window->m_commandRegistry.CancelPending();
                        return docking::ShortcutRoute::FocusedControl;
                    }
                    return docking::ShortcutRoute::Registry;
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to route a shell shortcut.")
            return docking::ShortcutRoute::FocusedControl;
        };
    }

    _Use_decl_annotations_
    void MainWindow::ConfigureShellPaneEscape(docking::ui::PaneSpec& pane)
    {
        pane.usesEscape = [weak = get_weak(), prior = std::move(pane.usesEscape), stage = pane.id == L"pane.stage"]()
        {
            if (prior && prior()) { return true; }
            auto const window = weak.get();
            return window && !window->m_closing && (stage || !window->m_controlLearnTarget.empty());
        };
    }

    void MainWindow::RetireLegacyAccelerators()
    {
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, m_shellInputReady || !m_dockManager || !m_shortcutStore);
        THROW_HR_IF(RO_E_CLOSED, m_closing);
        using Saved = std::pair<xaml::UIElement, std::vector<input::KeyboardAccelerator>>;
        std::vector<Saved> saved{};
        auto const keep = [&](xaml::UIElement const& element)
        {
            auto const keys = element.KeyboardAccelerators();
            if (keys.Size()) { saved.emplace_back(element, std::vector<input::KeyboardAccelerator>{ keys.begin(), keys.end() }); }
        };
        auto const menu = [&](auto const& self, auto const& items) -> void
        {
            for (auto const& item : items)
            {
                keep(item);
                if (auto const sub = item.template try_as<controls::MenuFlyoutSubItem>()) { self(self, sub.Items()); }
            }
        };
        keep(RootGrid());
        menu(menu, FileMenu().Items());
        auto rollback = wil::scope_exit([&]() noexcept
        {
            for (auto const& [element, keys] : saved)
            {
                try
                {
                    auto const target = element.KeyboardAccelerators();
                    target.Clear();
                    for (auto const& key : keys) { target.Append(key); }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to restore the pre-shell keyboard accelerators.")
            }
        });
        // The status bar is outside ShellContentHost, so the main host's key router never sees a key
        // pressed there, and the accelerators that covered it are about to go. Forward its keys to
        // the router as the host does; they follow the same RouteKey rules as the rest of the window.
        // Space on a status-bar button is left to the button, as it was before the shell, so it
        // clicks the button instead of running Play/Stop. Down and up are both left, so the router
        // never sees half a key. Docking shortcuts aren't run from here: see ConfigureShellInput.
        auto const forward = [weak = get_weak()](input::KeyRoutedEventArgs const& args, bool down) noexcept
        {
            try
            {
                auto const window = weak.get();
                if (!window || window->m_closing || !window->m_shellInputReady || args.Handled()) { return; }
                if (args.Key() == winrt::Windows::System::VirtualKey::Space &&
                    args.OriginalSource().try_as<primitives::ButtonBase>()) { return; }
                auto const manager = window->m_dockManager;
                auto const main = manager ? manager->Current().MainWindow() : nullptr;
                if (!main) { return; }
                window->m_routingStatusBarKey = true;
                auto const routed = wil::scope_exit([&window]() noexcept { window->m_routingStatusBarKey = false; });
                if (manager->OnPreviewKey(main->id, args.Key(), down)) { args.Handled(true); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to route a key pressed in the status bar.")
        };
        StatusBar().PreviewKeyDown([forward](auto const&, input::KeyRoutedEventArgs const& args) { forward(args, true); });
        StatusBar().PreviewKeyUp([forward](auto const&, input::KeyRoutedEventArgs const& args) { forward(args, false); });
        for (auto const& entry : saved)
        {
            entry.first.KeyboardAccelerators().Clear();
        }
        // No message loop or app callback separates removal from enabling the provider router.
        m_shellInputReady = true;
        rollback.release();
    }

    _Use_decl_annotations_
    docking::ui::HostAppearanceCleanup MainWindow::AttachShellHostInput(controls::Grid const& root)
    {
        auto const source = winrt::make_weak(root);
        auto const observe = [weak = get_weak(), source]()
        {
            auto const window = weak.get();
            auto const content = source.get();
            if (!window || window->m_closing || !content || !content.XamlRoot()) { return; }
            THROW_HR_IF(E_ILLEGAL_METHOD_CALL, !window->m_nativeTextCommands);
            window->m_nativeTextCommands->ObserveRoot(content.XamlRoot());
        };
        winrt::event_token loaded{};
        winrt::event_token keyDown{};
        docking::ui::HostAppearanceCleanup cleanup{};
        // Tokens are plain values: dropping the terminal cleanup must not make new XAML calls.
        auto rollback = wil::scope_exit([&]() noexcept
        {
            try { if (loaded) { root.Loaded(loaded); } }
            MIDIAPP_CATCH_AND_LOG(L"Unable to unwind a shell host's load handler.")
            try { if (keyDown) { root.PreviewKeyDown(keyDown); } }
            MIDIAPP_CATCH_AND_LOG(L"Unable to unwind a shell host's Escape handler.")
        });
        loaded = root.Loaded([observe](auto const&, auto const&) noexcept
        {
            try { observe(); }
            MIDIAPP_CATCH_AND_LOG(L"Unable to observe a shell host's native text controls.")
        });
        // HostWindow's handler was attached first. Docking modes and native Escape owners win.
        keyDown = root.PreviewKeyDown([weak = get_weak(), source](auto const&, input::KeyRoutedEventArgs const& args) noexcept
        {
            try
            {
                auto const window = weak.get();
                auto const content = source.get();
                if (window && content) { window->HandleShellEscape(content.XamlRoot(), args); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to handle a shell pane's Escape key.")
        });
        cleanup = [source, loaded, keyDown]() noexcept
        {
            try
            {
                auto const content = source.get();
                if (!content) { return; }
                try { content.Loaded(loaded); }
                MIDIAPP_CATCH_AND_LOG(L"Unable to detach a shell host's load handler.")
                try { content.PreviewKeyDown(keyDown); }
                MIDIAPP_CATCH_AND_LOG(L"Unable to detach a shell host's Escape handler.")
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to find a shell host while detaching its input handlers.")
        };
        observe();
        rollback.release();
        return cleanup;
    }

    _Use_decl_annotations_
    void MainWindow::HandleShellEscape(xaml::XamlRoot const& root, input::KeyRoutedEventArgs const& args)
    {
        if (m_closing || !m_shellInputReady || !root || args.Handled() ||
            args.Key() != winrt::Windows::System::VirtualKey::Escape) { return; }
        for (auto const key : { VK_CONTROL, VK_SHIFT, VK_MENU, VK_LWIN, VK_RWIN })
        {
            if (::GetKeyState(key) & 0x8000) { return; }
        }
        for (auto const& popup : media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root))
        {
            if (!popup.Child().try_as<controls::ToolTip>()) { return; }
        }
        auto const focused = input::FocusManager::GetFocusedElement(root);
        if (focused.try_as<controls::TextBox>() || focused.try_as<controls::RichEditBox>() ||
            focused.try_as<controls::PasswordBox>()) { return; }
        if (auto const combo = focused.try_as<controls::ComboBox>(); combo && (combo.IsEditable() || combo.IsDropDownOpen())) { return; }
        if (!m_controlLearnTarget.empty())
        {
            StopControllerLearn(true);
            args.Handled(true);
            return;
        }
        if (ReadApplicationCommandContext(root).FocusedPane == L"pane.stage")
        {
            args.Handled(true);
            auto result = RunStageEscape();
            ReportShellDialogResult(result);
        }
    }

    _Use_decl_annotations_
    bool MainWindow::RunWindowShortcut(winrt::Windows::System::VirtualKey key, bool control)
    {
        using winrt::Windows::System::VirtualKey;

        if (control && key == static_cast<VirtualKey>(VK_OEM_COMMA))
        {
            InvokeApplicationCommand(L"settings.open", commandkit::Source::Key);
            return true;
        }

        switch (key)
        {
        case VirtualKey::F7:
        case VirtualKey::F8:
            StepSetlist(key == VirtualKey::F8);
            break;

        case VirtualKey::F11:
            ShowStageView(!m_stageShown);
            break;

        case VirtualKey::Space:
            InvokeApplicationCommand(L"transport.playStop", commandkit::Source::Key);
            break;

        case VirtualKey::NumberPad0:
            InvokeApplicationCommand(L"transport.stop", commandkit::Source::Key);
            break;

        case VirtualKey::F1:
            InvokeApplicationCommand(L"app.onlineHelp", commandkit::Source::Key);
            break;

        case VirtualKey::A:
            InvokeApplicationCommand(L"edit.selectAll", commandkit::Source::Key);
            break;

        case VirtualKey::Z:
            InvokeApplicationCommand(L"edit.undo", commandkit::Source::Key);
            break;

        case VirtualKey::Y:
            InvokeApplicationCommand(L"edit.redo", commandkit::Source::Key);
            break;

        case VirtualKey::C:
        case VirtualKey::X:
        case VirtualKey::V:
            return OnClipboardKey(key);

        case VirtualKey::Delete:
            if (m_selectedLanePoint != SIZE_MAX || m_selectedTempoPoint != SIZE_MAX)
            {
                DeleteSelectedAutomationPoint();
            }
            else if (m_selectedChord != SIZE_MAX || m_selectedKey != SIZE_MAX)
            {
                DeleteSelectedHarmony();
            }
            else if (m_selectedMeter != SIZE_MAX)
            {
                DeleteSelectedMeter();
            }
            else if (!m_roll.Selection().empty() && !m_editorClipId.empty())
            {
                ApplyRollEdit(m_roll.DeleteSelection());
            }
            else
            {
                DeleteSelectedPlacement();
            }
            break;

        case VirtualKey::D:
            if (control)
            {
                DuplicateSelectedPlacement();
            }
            break;

        case VirtualKey::Home:
            SetPosition(0);
            break;

        case VirtualKey::End:
            GoToSongEnd();
            break;

        case VirtualKey::Subtract:
        case VirtualKey::Add:
            StepBar(key == VirtualKey::Add);
            break;

        case VirtualKey::Divide:
            LoopToggle().IsChecked(!LoopToggle().IsChecked().GetBoolean());
            ApplyEngineSettings();
            InvalidateArrange();
            break;

        case VirtualKey::Multiply:
            InvokeApplicationCommand(L"record.record", commandkit::Source::Key);
            break;

        case VirtualKey::T:
            if (control)
            {
                AddTrack(false);
            }
            else
            {
                TapTempoNow();
            }
            break;

        case VirtualKey::G:
            ShowPositionEntry();
            break;

        default:
            return false;
        }

        return true;
    }
}
