// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "SequencerShortcuts.h"
#include "DockManager.h"
#include "DockText.h"

// The edge strips' tabs (HostWindow::edgeStrips) have no public way in, so this file reads them
// from the library's own headers, which expect these names from the library's precompiled header.
namespace peers = ::winrt::Microsoft::UI::Xaml::Automation::Peers;
namespace uiwin = ::winrt::Microsoft::UI::Windowing;
namespace xshapes = ::winrt::Microsoft::UI::Xaml::Shapes;
#include "HostWindow.h"

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // Focus the main window's first or last stop in the library's F6 order
        // (DockManager::FocusNextGroup): the group that fills the window, or else each docked group,
        // then each edge strip with tabs. It tells Narrator what it focused, as F6 does. False when
        // the window has no stop.
        bool FocusMainWindowStop(_In_ docking::ui::DockManager& manager, _In_ bool last)
        {
            auto const& layout = manager.Current();
            auto const main = layout.MainWindow();
            if (!main) { return false; }
            std::vector<docking::NodeId> groups{};
            if (!main->filled.empty())
            {
                if (auto const place = layout.Find(main->filled)) { groups.push_back(place->group); }
            }
            else
            {
                for (auto const group : layout.Groups(main->id)) { groups.push_back(group->id); }
            }
            auto const host = manager.Host(main->id);
            std::vector<docking::Side> edges{};
            if (host)
            {
                for (auto const& [edge, strip] : host->edgeStrips)
                {
                    if (strip && !strip->tabs.empty()) { edges.push_back(edge); }
                }
            }
            if (last ? edges.empty() : !groups.empty())
            {
                if (groups.empty()) { return false; }
                auto const group = last ? groups.back() : groups.front();
                auto const node = layout.FindNode(group);
                auto const active = node ? node->ActivePane() : nullptr;
                if (!active) { return false; }
                docking::PaneId const pane{ *active };
                auto const name = manager.GroupName(group);
                manager.FocusPane(pane);
                manager.Announce(docking::ui::text::Format(L"GroupFocused", { name }));
                return true;
            }
            if (edges.empty()) { return false; }
            auto const edge = last ? edges.back() : edges.front();
            auto const& tabs = host->edgeStrips.at(edge)->tabs;
            auto pick = tabs.front();
            for (auto const& tab : tabs)
            {
                if (tab && tab->pane == manager.SlidOutPane()) { pick = tab; }
            }
            if (!pick) { return false; }
            pick->Focus(xaml::FocusState::Keyboard);
            manager.Announce(docking::ui::text::Format(L"EdgeStripFocused", { docking::ui::EdgeLabel(edge) }));
            return true;
        }
    }

    _Use_decl_annotations_
    void MainWindow::ConfigureShellInput(docking::ui::DockOptions& options)
    {
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, options.routeShortcut || m_shellInputReady);
        // The registry waits for a second key without saying which key came first, and a key
        // pressed in the status bar needs it (StatusBarKey). Every key the registry gets comes here
        // first, so the first key is the last one sent on while the registry wasn't waiting. Plain
        // Esc goes to the registry without coming here while the library owns it (filling a window,
        // for one). If a custom shortcut starts with Esc and another key is held down across it, the
        // first key here is wrong until the wait ends.
        options.routeShortcut = [weak = get_weak(), first = std::make_shared<std::optional<commandkit::KeyChord>>()](
            docking::ShortcutKeyEvent const& event) noexcept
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
                auto& registry = window->m_commandRegistry;
                bool const waiting = !registry.PendingText().empty();
                if (!waiting) { first->reset(); }
                if (!event.down) { return docking::ShortcutRoute::Registry; }
                auto const root = window->ShellWindowRoot(event.window);
                THROW_HR_IF(RO_E_CLOSED, !root);
                auto const context = window->ReadApplicationCommandContext(root);
                auto const editor = window->FocusedClipEditor(root);
                seq::FocusState const focus{
                    context.FocusedPane == L"pane.stage" ? seq::FocusArea::StagePane :
                        context.FocusedPane == L"pane.eventList" ? seq::FocusArea::EventList :
                        context.FocusedPane == L"pane.chords" ? seq::FocusArea::ChordsPane :
                        context.FocusedPane == L"pane.key" ? seq::FocusArea::KeyPane : seq::FocusArea::Main,
                    context.Focus,
                    editor ? editor->m_patternStepByKeys && editor->m_pattern.HasAnySelection() :
                        window->m_patternStepByKeys && window->m_pattern.HasAnySelection() };
                // A box takes every key, except the ones that open the pane menu and the group menu.
                commandkit::KeyChord const key{ event.key, event.modifiers };
                switch (seq::RouteShellKey(registry, focus, key))
                {
                case seq::KeyRoute::SetlistStep:
                    window->StepSetlistInRoot(event.key == seq::RoutedKeys::F8, root);
                    return docking::ShortcutRoute::Handled;
                case seq::KeyRoute::Shortcut:
                    break;
                default:
                    return docking::ShortcutRoute::FocusedControl;
                }
                if (statusBar)
                {
                    // The status bar isn't in a pane, so docking commands are decided here, by the
                    // commands' own keys (StatusBarKey). The app's own commands read where focus
                    // really is, so they run from the registry as usual.
                    auto const use = seq::StatusBarKey(registry, *first, key);
                    if (use != seq::StatusBarKeyUse::Registry)
                    {
                        registry.CancelPending();
                        first->reset();
                        auto const manager = window->m_dockManager;
                        auto const main = manager ? manager->Current().MainWindow() : nullptr;
                        if (!main) { return docking::ShortcutRoute::FocusedControl; }
                        switch (use)
                        {
                        case seq::StatusBarKeyUse::FirstStop:
                        case seq::StatusBarKeyUse::LastStop:
                            return FocusMainWindowStop(*manager, use == seq::StatusBarKeyUse::LastStop) ?
                                docking::ShortcutRoute::Handled : docking::ShortcutRoute::FocusedControl;
                        case seq::StatusBarKeyUse::Switcher:
                        case seq::StatusBarKeyUse::SwitcherBack:
                            // The switcher opens in the window of the last pane that had focus. When
                            // that's a floating window, the key does nothing rather than open it there.
                            if (manager->FocusedWindow() != main->id) { return docking::ShortcutRoute::FocusedControl; }
                            manager->ShowSwitcher(use == seq::StatusBarKeyUse::SwitcherBack);
                            return docking::ShortcutRoute::Handled;
                        default:
                            return docking::ShortcutRoute::FocusedControl;
                        }
                    }
                }
                if (!waiting && !commandkit::IsModifierKey(event.key)) { *first = key; }
                return docking::ShortcutRoute::Registry;
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to route a shell shortcut.")
            return docking::ShortcutRoute::FocusedControl;
        };
    }

    _Use_decl_annotations_
    void MainWindow::ConfigureShellPaneEscape(docking::ui::PaneSpec& pane)
    {
        // The stage uses Esc to leave full screen, and the Chords and Key windows to close themselves.
        pane.usesEscape = [weak = get_weak(), prior = std::move(pane.usesEscape),
            ownsEscape = pane.id == L"pane.stage" || pane.id == L"pane.chords" || pane.id == L"pane.key"]()
        {
            if (prior && prior()) { return true; }
            auto const window = weak.get();
            return window && !window->m_closing && (ownsEscape || !window->m_controlLearnTarget.empty());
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
        keep(RootGrid());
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
        // never sees half a key. Docking shortcuts are decided in ConfigureShellInput.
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
    docking::ui::HostAppearanceCleanup MainWindow::AttachShellHostInput(controls::Grid const& root, xaml::Window const& host)
    {
        auto const source = winrt::make_weak(root);
        auto const observe = [weak = get_weak(), source]()
        {
            auto const window = weak.get();
            auto const content = source.get();
            if (!window || window->m_closing || !content || !content.XamlRoot()) { return; }
            THROW_HR_IF(E_ILLEGAL_METHOD_CALL, !window->m_nativeTextCommands);
            window->m_nativeTextCommands->ObserveRoot(content.XamlRoot());
            window->BindNativeStatusHints(content);
        };
        winrt::event_token loaded{};
        winrt::event_token keyDown{};
        winrt::event_token activated{};
        docking::ui::HostAppearanceCleanup cleanup{};
        // Tokens are plain values: dropping the terminal cleanup must not make new XAML calls.
        auto rollback = wil::scope_exit([&]() noexcept
        {
            try { if (loaded) { root.Loaded(loaded); } }
            MIDIAPP_CATCH_AND_LOG(L"Unable to unwind a shell host's load handler.")
            try { if (keyDown) { root.PreviewKeyDown(keyDown); } }
            MIDIAPP_CATCH_AND_LOG(L"Unable to unwind a shell host's Escape handler.")
            try { if (activated) { host.Activated(activated); } }
            MIDIAPP_CATCH_AND_LOG(L"Unable to unwind a shell host's activation handler.")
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
        // Any host can be the last one active. Wait for the new foreground window before
        // deciding whether the user switched apps or just moved between Sequencer windows.
        activated = host.Activated([weak = get_weak()](auto const&, xaml::WindowActivatedEventArgs const& args) noexcept
        {
            try
            {
                auto const window = weak.get();
                if (!window || window->m_closing || !window->m_chords ||
                    args.WindowActivationState() != xaml::WindowActivationState::Deactivated) { return; }

                if (!window->DispatcherQueue().TryEnqueue([weak]() noexcept
                {
                    if (auto current = weak.get(); current && !current->m_closing && !current->ChordsMayPlay())
                    {
                        current->StopChordsPreview();
                    }
                }))
                {
                    window->StopChordsPreview();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to check chord previews after switching windows.")
        });
        cleanup = [source, loaded, keyDown, owner = winrt::make_weak(host), activated]() noexcept
        {
            try { if (auto window = owner.get()) { window.Activated(activated); } }
            MIDIAPP_CATCH_AND_LOG(L"Unable to detach a shell host's activation handler.")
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
