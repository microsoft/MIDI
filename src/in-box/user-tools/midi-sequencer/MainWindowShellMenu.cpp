// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "StringResources.h"
#include "LayoutStore.h"
#include "DockManager.h"

namespace winrt::midisequencer::implementation
{
    namespace
    {
        struct ShellMenuPaneToggle
        {
            std::wstring Pane{};
            // No command of its own: the menu decides whether it's enabled.
            bool Own{};
            winrt::weak_ref<controls::ToggleMenuFlyoutItem> Item{};
        };

        struct ShellMenuState
        {
            std::optional<seq::CommandContext> Context{};
            std::vector<std::pair<std::wstring, winrt::weak_ref<controls::MenuFlyoutItemBase>>> Items{};
            std::vector<ShellMenuPaneToggle> PaneToggles{};
            // Commands the docking library registers, which AppCommand.cpp doesn't map.
            std::vector<std::pair<std::wstring, winrt::weak_ref<controls::MenuFlyoutItem>>> RegistryItems{};
            size_t VisibleMenus{};
            uint64_t VisibilityEpoch{};
        };

        // A command's keys as a menu shows them: "Ctrl+S", or alternatives joined.
        std::wstring ShortcutHint(_In_ std::vector<commandkit::Shortcut> const& keys)
        {
            std::wstring hint{};
            for (auto const& key : keys)
            {
                auto const text = commandkit::DisplayText(key);
                hint = hint.empty() ? text : std::wstring{ ::midisequencer::resources::FormatString(
                    L"ShellShortcutAlternatives", hint, text) };
            }
            return hint;
        }

        bool IsMenuFocus(_In_ foundation::IInspectable const& focused)
        {
            for (auto current = focused.try_as<xaml::DependencyObject>(); current;
                current = media::VisualTreeHelper::GetParent(current))
            {
                if (current.try_as<controls::MenuBar>() || current.try_as<controls::MenuBarItem>() ||
                    current.try_as<controls::MenuFlyoutItemBase>() || current.try_as<controls::MenuFlyoutPresenter>())
                {
                    return true;
                }
            }
            return false;
        }
    }

    controls::MenuBar MainWindow::CreateShellMenu()
    {
        auto const weak = get_weak();
        auto const state = std::make_shared<ShellMenuState>();
        controls::MenuBar bar{};
        auto const menuRef = winrt::make_weak(bar);
        xaml::Automation::AutomationProperties::SetAutomationId(bar, L"menu.main");

        auto const refresh = [weak, state]() noexcept
        {
            try
            {
                auto const window = weak.get();
                if (window && state->Context)
                {
                    state->Context->GestureActive = window->GestureActive() ||
                        (window->m_appearanceSettings && window->m_appearanceSettings->ColorEditActive());
                }
                for (auto const& [id, reference] : state->Items)
                {
                    auto const item = reference.get();
                    if (!item) { continue; }
                    if (id == L"harmony.askAssistant")
                    {
                        // Hidden, not just turned off, while the AI assistant setting is off, as on
                        // the Key and chords row's menu.
                        item.Visibility(seq::AppSettings::Current().ShowAssistant() ?
                            xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                    }
                    auto const ready = window && !window->m_closing && window->m_applicationCommands && state->Context;
                    auto const enabled = ready ? window->m_applicationCommands->Enablement(id, *state->Context) :
                        seq::CommandEnablement{ false, L"ShellHostUnavailable" };
                    item.IsEnabled(enabled.Enabled);
                    // WinUI doesn't open a tooltip over a disabled item, so the reason also goes to
                    // UI Automation, where a screen reader can read it.
                    auto const reason = enabled.Enabled ? winrt::hstring{} :
                        winrt::hstring{ ::midisequencer::resources::GetString(enabled.ReasonKey) };
                    controls::ToolTipService::SetToolTip(item, enabled.Enabled ? nullptr : winrt::box_value(reason));
                    xaml::Automation::AutomationProperties::SetHelpText(item, reason);
                    if (!ready) { continue; }

                    auto const name = window->m_applicationCommands->Name(id, *state->Context);
                    std::wstring hint = ShortcutHint(window->m_commandRegistry.Effective(id));
                    if (hint.empty() && id == L"file.closeWindow")
                    {
                        hint = commandkit::DisplayText(commandkit::KeyChord{ VK_F4, commandkit::Alt });
                    }
                    if (auto const toggle = item.try_as<controls::ToggleMenuFlyoutItem>())
                    {
                        toggle.Text(name);
                        toggle.KeyboardAcceleratorTextOverride(hint);
                        if (id == L"record.recordPerformance") { toggle.IsChecked(window->m_performanceOn); }
                        else if (id == L"app.alwaysOnTop") { toggle.IsChecked(seq::AppSettings::Current().AlwaysOnTop()); }
                        else if (id == L"harmony.romanNumerals") { toggle.IsChecked(seq::AppSettings::Current().ShowRomanNumerals()); }
                        else if (id == L"harmony.keyAndChords") { toggle.IsChecked(window->KeyAndChordsShown()); }
                        else if (id == L"arrange.launcher") { toggle.IsChecked(window->LauncherShown()); }
                    }
                    else
                    {
                        auto const command = item.as<controls::MenuFlyoutItem>();
                        command.Text(name);
                        command.KeyboardAcceleratorTextOverride(hint);
                    }
                }
                for (auto const& entry : state->PaneToggles)
                {
                    auto const toggle = entry.Item.get();
                    if (!toggle) { continue; }
                    auto const ready = window && !window->m_closing && state->Context && window->ShellPanesReady();
                    if (entry.Own)
                    {
                        toggle.IsEnabled(ready);
                        auto const reason = ready ? winrt::hstring{} :
                            winrt::hstring{ ::midisequencer::resources::GetString(L"ShellHostUnavailable") };
                        controls::ToolTipService::SetToolTip(toggle, ready ? nullptr : winrt::box_value(reason));
                        xaml::Automation::AutomationProperties::SetHelpText(toggle, reason);
                    }
                    toggle.IsChecked(ready && window->IsShellPaneOpen(entry.Pane));
                }
                for (auto const& [id, reference] : state->RegistryItems)
                {
                    auto const item = reference.get();
                    if (!item) { continue; }
                    auto const info = window && !window->m_closing ? window->m_commandRegistry.Find(id) : nullptr;
                    auto const why = info ? window->m_commandRegistry.WhyNot(id) :
                        std::wstring{ ::midisequencer::resources::GetString(L"ShellHostUnavailable") };
                    item.IsEnabled(why.empty());
                    auto const reason = winrt::hstring{ why };
                    controls::ToolTipService::SetToolTip(item, why.empty() ? nullptr : winrt::box_value(reason));
                    xaml::Automation::AutomationProperties::SetHelpText(item, reason);
                    if (!info) { continue; }
                    item.Text(info->name);
                    item.KeyboardAcceleratorTextOverride(ShortcutHint(window->m_commandRegistry.Effective(id)));
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                // Do not leave an item enabled after a failed context refresh.
                for (auto const& entry : state->Items)
                {
                    try { if (auto const item = entry.second.get()) { item.IsEnabled(false); } }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to disable a menu item after a refresh failure.")
                }
                for (auto const& entry : state->PaneToggles)
                {
                    try { if (auto const item = entry.Item.get()) { item.IsEnabled(false); } }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to disable a pane menu item after a refresh failure.")
                }
                for (auto const& entry : state->RegistryItems)
                {
                    try { if (auto const item = entry.second.get()) { item.IsEnabled(false); } }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to disable a menu item after a refresh failure.")
                }
            }
        };
        auto const capture = [weak, state, menuRef, refresh]() noexcept
        {
            try
            {
                auto const window = weak.get();
                auto const menu = menuRef.get();
                auto const root = menu ? menu.XamlRoot() : nullptr;
                if (!window || window->m_closing || !root)
                {
                    state->Context.reset();
                }
                else if (!state->Context || !IsMenuFocus(input::FocusManager::GetFocusedElement(root)) ||
                    state->Context->Document != window->m_document.Id() ||
                    state->Context->DocumentVersion != window->m_version ||
                    state->Context->Selection != window->m_selection.Snapshot(window->m_document.Id(), window->m_doc))
                {
                    state->Context = window->ReadApplicationCommandContext(root);
                }
                // Moving between menus, or closing one with Esc and opening another, keeps the
                // original pane and text selection while the song and its selection are unchanged.
                refresh();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                state->Context.reset();
                refresh();
            }
        };
        auto const makeItem = [weak, state, refresh](std::wstring const& id) -> controls::MenuFlyoutItemBase
        {
            auto const info = seq::FindCommand(id);
            THROW_HR_IF(E_INVALIDARG, !info);
            controls::MenuFlyoutItemBase item{ nullptr };
            auto const text = ::midisequencer::resources::GetString(info->NameKey);
            if (info->Operation == seq::ApplicationCommand::RecordPerformance ||
                info->Operation == seq::ApplicationCommand::SetAlwaysOnTop ||
                info->Operation == seq::ApplicationCommand::SetRomanNumerals ||
                info->Operation == seq::ApplicationCommand::SetKeyAndChordsShown ||
                info->Operation == seq::ApplicationCommand::SetLauncherShown)
            {
                controls::ToggleMenuFlyoutItem toggle{};
                toggle.Text(text);
                toggle.Click([weak, state, refresh, id](auto const& sender, auto const&) noexcept
                {
                    try
                    {
                        if (auto const window = weak.get(); window && !window->m_closing && state->Context)
                        {
                            window->InvokeApplicationCommandInContext(id, commandkit::Source::Menu, *state->Context,
                                { .On = sender.template as<controls::ToggleMenuFlyoutItem>().IsChecked() });
                        }
                        refresh();
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to run a menu toggle.")
                });
                item = toggle;
            }
            else
            {
                controls::MenuFlyoutItem command{};
                command.Text(text);
                command.Click([weak, state, refresh, id](auto const&, auto const&) noexcept
                {
                    try
                    {
                        if (auto const window = weak.get(); window && !window->m_closing && state->Context)
                        {
                            window->InvokeApplicationCommandInContext(id, commandkit::Source::Menu, *state->Context);
                        }
                        refresh();
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to run a menu command.")
                });
                item = command;
            }
            item.IsEnabled(false);
            xaml::Automation::AutomationProperties::SetAutomationId(item, id + L"@menu.main");
            state->Items.emplace_back(id, winrt::make_weak(item));
            return item;
        };
        auto const addItems = [makeItem](auto const& items, std::initializer_list<wchar_t const*> ids)
        {
            for (auto const id : ids)
            {
                if (*id) { items.Append(makeItem(id)); }
                else { items.Append(controls::MenuFlyoutSeparator{}); }
            }
        };
        // A command the docking library registers: it runs through the command registry, and takes
        // its name, keys and reason from there. Named on the first refresh.
        auto const makeRegistryItem = [weak, state, refresh](std::wstring const& id) -> controls::MenuFlyoutItemBase
        {
            controls::MenuFlyoutItem command{};
            command.IsEnabled(false);
            command.Click([weak, refresh, id](auto const&, auto const&) noexcept
            {
                try
                {
                    if (auto const window = weak.get(); window && !window->m_closing)
                    {
                        commandkit::RunOptions options{};
                        options.source = commandkit::Source::Menu;
                        window->m_commandRegistry.Start(id, std::move(options));
                    }
                    refresh();
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to run a menu command.")
            });
            xaml::Automation::AutomationProperties::SetAutomationId(command, id + L"@menu.main");
            state->RegistryItems.emplace_back(id, winrt::make_weak(command));
            return command;
        };
        // A pane in the View menu is checked while it's open. Choosing it opens it, closes it, or,
        // for one that can't be closed, brings it forward. One with a command of its own keeps that
        // command's name, shortcut, enablement and ID; the others are named for the pane.
        auto const makePaneItem = [weak, state, refresh](std::wstring const& pane, std::wstring const& command,
            wchar_t const* nameKey) -> controls::MenuFlyoutItemBase
        {
            controls::ToggleMenuFlyoutItem toggle{};
            toggle.Text(::midisequencer::resources::GetString(nameKey));
            toggle.IsEnabled(false);
            toggle.Click([weak, state, refresh, pane, command](auto const&, auto const&) noexcept
            {
                try
                {
                    if (auto const window = weak.get(); window && !window->m_closing && state->Context)
                    {
                        window->ToggleShellPaneFromMenu(pane, command, *state->Context);
                    }
                    refresh();
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to show or hide a pane from the View menu.")
            });
            xaml::Automation::AutomationProperties::SetAutomationId(toggle, (command.empty() ? pane : command) + L"@menu.main");
            controls::MenuFlyoutItemBase item{ toggle };
            if (!command.empty()) { state->Items.emplace_back(command, winrt::make_weak(item)); }
            state->PaneToggles.push_back({ pane, command.empty(), winrt::make_weak(toggle) });
            return item;
        };
        auto const addMenu = [capture, &bar](wchar_t const* name, wchar_t const* id, wchar_t const* accessKey)
        {
            controls::MenuBarItem menu{};
            menu.Title(::midisequencer::resources::GetString(name));
            menu.AccessKey(::midisequencer::resources::GetString(accessKey));
            xaml::Automation::AutomationProperties::SetAutomationId(menu, id);
            menu.PointerEntered([capture](auto const&, auto const&) noexcept { capture(); });
            menu.GettingFocus([capture](auto const&, auto const&) noexcept { capture(); });
            menu.AccessKeyInvoked([capture](auto const&, auto const&) noexcept { capture(); });
            bar.Items().Append(menu);
            return menu;
        };

        auto const file = addMenu(L"CommandGroupFile", L"menu.file@menu.main", L"ShellFileAccessKey");
        addItems(file.Items(), { L"file.new", L"file.open", L"file.openRecent", L"file.openSample", L"stage.editSetlist", L"",
            L"file.save", L"file.saveAs", L"" });
        controls::MenuFlyoutSubItem import{};
        import.Text(::midisequencer::resources::GetString(L"ShellImport"));
        addItems(import.Items(), { L"file.importStandardMidiFile", L"file.importClipFile", L"file.importDawProject",
            L"file.importMusicXml", L"file.importCapture", L"file.importPaste" });
        file.Items().Append(import);
        controls::MenuFlyoutSubItem exportMenu{};
        exportMenu.Text(::midisequencer::resources::GetString(L"ShellExport"));
        addItems(exportMenu.Items(), { L"file.exportStandardMidiFile", L"file.exportClipFiles",
            L"file.exportDawProject", L"file.exportMusicXml", L"file.exportLyrics" });
        file.Items().Append(exportMenu);
        addItems(file.Items(), { L"", L"file.closeWindow" });

        auto const edit = addMenu(L"CommandGroupEdit", L"menu.edit@menu.main", L"ShellEditAccessKey");
        addItems(edit.Items(), { L"edit.undo", L"edit.redo", L"", L"edit.cut", L"edit.copy", L"edit.paste",
            L"edit.duplicate", L"edit.delete", L"edit.selectAll", L"" });
        controls::MenuFlyoutSubItem paste{};
        paste.Text(::midisequencer::resources::GetString(L"ShellPasteSpecial"));
        addItems(paste.Items(), { L"clipboard.pasteClipFile", L"clipboard.pasteStandardMidiFile",
            L"clipboard.pasteMessages", L"clipboard.pasteHooktheory", L"clipboard.pasteChords",
            L"clipboard.pastePatternSteps", L"clipboard.pasteAsNewPatternLane" });
        edit.Items().Append(paste);
        addItems(edit.Items(), { L"", L"script.run", L"script.stop", L"", L"settings.open" });

        auto const sequence = addMenu(L"CommandGroupSequence", L"menu.sequence@menu.main", L"ShellSequenceAccessKey");
        addItems(sequence.Items(), { L"harmony.keyAndChords", L"harmony.askAssistant", L"lyrics.editLyrics", L"automation.drawLine", L"automation.fillWithShape", L"remote.remoteControl",
            L"record.recordPerformance", L"perform.performanceSettings", L"provenance.sequenceInfo", L"" });
        controls::MenuFlyoutSubItem transport{};
        transport.Text(::midisequencer::resources::GetString(L"CommandGroupTransport"));
        xaml::Automation::AutomationProperties::SetAutomationId(transport, L"menu.transport@menu.main");
        addItems(transport.Items(), { L"transport.playStop", L"transport.stop", L"", L"transport.goToStart",
            L"transport.stepBarBack", L"transport.stepBarForward", L"transport.goToSongEnd", L"",
            L"transport.speedSlower", L"transport.speedFaster", L"transport.speedNormal", L"",
            L"record.record", L"record.capture" });
        sequence.Items().Append(transport);
        auto const studio = addMenu(L"CommandGroupStudio", L"menu.studio@menu.main", L"ShellStudioAccessKey");
        addItems(studio.Items(), { L"studio.setup", L"studio.setTransposeSource", L"clock.clock" });
        auto const view = addMenu(L"CommandGroupView", L"menu.view@menu.main", L"ShellViewAccessKey");
        addItems(view.Items(), { L"app.commandPalette", L"" });
        view.Items().Append(makePaneItem(L"pane.arrangement", {}, L"ShellArrangementTitle"));
        // Part of the arrangement, checked with the same state as its toolbar button.
        view.Items().Append(makeItem(L"arrange.launcher"));
        view.Items().Append(makePaneItem(L"pane.mixer", {}, L"ShellMixerTitle"));
        view.Items().Append(makePaneItem(L"pane.eventList", L"eventlist.eventList", L"EventListTitle"));
        view.Items().Append(makePaneItem(L"pane.chords", L"harmony.chords", L"ChordsPaneTitle"));
        view.Items().Append(makePaneItem(L"pane.key", L"harmony.key", L"KeyPaneTitle"));
        view.Items().Append(makePaneItem(L"pane.stage", L"stage.stageView", L"StageViewName"));
        addItems(view.Items(), { L"", L"app.alwaysOnTop", L"harmony.romanNumerals" });
        controls::MenuFlyoutSubItem layouts{};
        layouts.Text(::midisequencer::resources::GetString(L"ShellLayouts"));
        xaml::Automation::AutomationProperties::SetAutomationId(layouts, L"menu.layouts@menu.main");
        controls::MenuFlyoutSubItem load{};
        load.Text(::midisequencer::resources::GetString(L"ShellLoadLayout"));
        xaml::Automation::AutomationProperties::SetAutomationId(load, L"menu.loadLayout@menu.main");
        layouts.Items().Append(load);
        addItems(layouts.Items(), { L"layout.reset" });
        // Next to Reset to default layout: this one leaves the panes where they are and brings the
        // windows back onto the screen.
        layouts.Items().Append(makeRegistryItem(L"window.resetPlacements"));
        view.Items().Append(layouts);
        auto const refreshLayouts = [weak, state, target = winrt::make_weak(load)]() noexcept
        {
            try
            {
                auto const menu = target.get();
                if (!menu) { return; }
                menu.Items().Clear();
                auto const window = weak.get();
                if (!window || window->m_closing) { return; }
                THROW_HR_IF(E_ILLEGAL_METHOD_CALL, !window->m_shellLayoutStore || !window->m_applicationCommands);
                auto const entries = window->m_shellLayoutStore->List();
                if (entries.empty())
                {
                    controls::MenuFlyoutItem empty{};
                    empty.Text(::midisequencer::resources::GetString(L"ShellNoLayouts"));
                    empty.IsEnabled(false);
                    menu.Items().Append(empty);
                }
                for (auto const& entry : entries)
                {
                    controls::MenuFlyoutItem item{};
                    item.Text(entry.name);
                    auto const enabled = state->Context ?
                        window->m_applicationCommands->Enablement(L"layout.load", *state->Context) :
                        seq::CommandEnablement{ false, L"ShellHostUnavailable" };
                    item.IsEnabled(enabled.Enabled);
                    auto const reason = enabled.Enabled ? winrt::hstring{} :
                        winrt::hstring{ ::midisequencer::resources::GetString(enabled.ReasonKey) };
                    controls::ToolTipService::SetToolTip(item, enabled.Enabled ? nullptr : winrt::box_value(reason));
                    xaml::Automation::AutomationProperties::SetHelpText(item, reason);
                    xaml::Automation::AutomationProperties::SetAutomationId(item, L"layout.load@menu.main:" + entry.name);
                    item.Click([weak, state, name = entry.name](auto const&, auto const&) noexcept
                    {
                        try
                        {
                            if (auto const owner = weak.get(); owner && !owner->m_closing && state->Context)
                            {
                                owner->InvokeApplicationCommandInContext(L"layout.load", commandkit::Source::Menu,
                                    *state->Context, { .LayoutName = name });
                            }
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to load the selected pane layout.")
                    });
                    menu.Items().Append(item);
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                try
                {
                    if (auto const menu = target.get())
                    {
                        menu.Items().Clear();
                        controls::MenuFlyoutItem error{};
                        error.Text(::midisequencer::resources::GetString(L"ShellLayoutLoadFailed"));
                        error.IsEnabled(false);
                        menu.Items().Append(error);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to show the pane layout list failure.")
            }
        };
        auto const help = addMenu(L"CommandGroupHelp", L"menu.help@menu.main", L"ShellHelpAccessKey");
        addItems(help.Items(), { L"app.onlineHelp", L"app.about" });

        for (auto const& menu : bar.Items())
        {
            auto const first = menu.Items().GetAt(0);
            first.Loaded([state, capture, refreshLayouts, isView = menu == view](auto const&, auto const&) noexcept
            {
                ++state->VisibleMenus;
                ++state->VisibilityEpoch;
                capture();
                if (isView) { refreshLayouts(); }
            });
            first.Unloaded([weak, state, menuRef](auto const&, auto const&) noexcept
            {
                try
                {
                    if (state->VisibleMenus) { --state->VisibleMenus; }
                    auto const window = weak.get();
                    if (!window || window->m_closing)
                    {
                        state->Context.reset();
                        return;
                    }
                    // Closing one menu can immediately open its neighbor, and Esc leaves focus on the
                    // menu bar. Clear only after the switch, and only once focus has left the menus.
                    auto const queued = window->DispatcherQueue().TryEnqueue([state, menuRef, epoch = state->VisibilityEpoch]()
                    {
                        try
                        {
                            if (state->VisibleMenus || state->VisibilityEpoch != epoch) { return; }
                            auto const menu = menuRef.get();
                            auto const root = menu ? menu.XamlRoot() : nullptr;
                            if (!root || !IsMenuFocus(input::FocusManager::GetFocusedElement(root))) { state->Context.reset(); }
                        }
                        catch (...)
                        {
                            LOG_CAUGHT_EXCEPTION();
                            state->Context.reset();
                        }
                    });
                    if (!queued)
                    {
                        state->Context.reset();
                        MIDIAPP_LOG_WARNING(L"The dispatcher refused menu context cleanup.");
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to release a closed menu's context.")
            });
        }
        bar.LosingFocus([state](auto const&, input::LosingFocusEventArgs const& args) noexcept
        {
            try
            {
                auto const next = args.NewFocusedElement();
                if (!state->VisibleMenus && next && !IsMenuFocus(next)) { state->Context.reset(); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to release the menu context after focus left the menus.")
        });
        m_refreshShellMenu = refresh;
        return bar;
    }

    _Use_decl_annotations_
    void MainWindow::ToggleShellPaneFromMenu(std::wstring const& pane, std::wstring const& command,
        seq::CommandContext const& context) noexcept
    {
        try
        {
            auto const owner = get_strong();
            if (m_closing) { return; }
            auto const manager = m_dockManager.get();
            auto const spec = manager ? manager->Pane(pane) : nullptr;
            if (!spec || !ShellPanesReady())
            {
                auto result = seq::CommandNotAvailable(L"ShellHostUnavailable");
                ReportShellDialogResult(result);
                return;
            }
            if (IsShellPaneOpen(pane) && spec->canClose)
            {
                // The mixer and the stage view keep their toolbar buttons and their own state in step.
                if (pane == L"pane.mixer") { ShowMixer(false); }
                else if (pane == L"pane.stage") { ShowStageView(false); }
                else
                {
                    auto result = HideShellPane(pane);
                    ReportShellDialogResult(result);
                }
                return;
            }
            // Closed, or open and unable to close (the arrangement): opening it brings it forward.
            if (!command.empty()) { InvokeApplicationCommandInContext(command, commandkit::Source::Menu, context); }
            else if (pane == L"pane.mixer") { ShowMixer(true); }
            else
            {
                auto result = OpenShellPane(pane);
                ReportShellDialogResult(result);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show or hide a pane from the View menu.")
    }
}
