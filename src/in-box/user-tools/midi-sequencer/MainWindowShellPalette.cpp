// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The command palette (View > Command palette…, app.commandPalette): find any command by name and
// run it. The list and the view are shared (CommandKit's CommandPalette.h, ShortcutsView's
// CommandPaletteView.h). This file decides what's listed, and runs the choice. It lists the commands
// AppCommand.cpp maps, and the few the docking library registers that PaletteListsRegistryCommand
// names, such as Reset window positions and sizes.
//
// The palette is opened from somewhere: a pane, a selection, a text box. That place is the
// context the command was started with, and the palette keeps it. Whether each command can run
// is checked against it, and the chosen command runs in it, as a menu does. The palette's own
// search box never becomes the target.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "StringResources.h"
#include "CommandPaletteView.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // Commands the palette can't run well are left out: those that need a value it can't ask
        // for, and the palette itself.
        bool PaletteLists(_In_ seq::CommandInfo const& command)
        {
            switch (command.Operation)
            {
            case seq::ApplicationCommand::None:
            case seq::ApplicationCommand::ShowCommandPalette:
            case seq::ApplicationCommand::SetSetting:
            case seq::ApplicationCommand::ResetSetting:
            case seq::ApplicationCommand::LoadLayout:
                return false;
            case seq::ApplicationCommand::AskAssistant:
                // Hidden like its menu item while the AI assistant setting is off.
                return seq::AppSettings::Current().ShowAssistant();
            default:
                return true;
            }
        }

        // Commands the docking library registers that the palette lists too, though AppCommand.cpp
        // doesn't map them. They run through the command registry.
        bool PaletteListsRegistryCommand(_In_ std::wstring const& id)
        {
            return id == L"window.resetPlacements";
        }
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::ShowCommandPalette(seq::CommandContext const& context)
    {
        if (m_closing || !m_applicationCommands)
        {
            return seq::CommandNotAvailable(L"CommandPaletteUnavailable");
        }

        auto const weak = get_weak();
        auto const captured = std::make_shared<seq::CommandContext const>(context);

        commandkit::PaletteQuery query{};
        query.include = [](commandkit::CommandInfo const& info)
        {
            auto const command = seq::FindCommand(info.id);
            return command != nullptr ? PaletteLists(*command) : PaletteListsRegistryCommand(info.id);
        };
        query.whyNot = [weak, captured](commandkit::CommandInfo const& info) -> std::wstring
        {
            auto const window = weak.get();
            if (!window || window->m_closing || !window->m_applicationCommands)
            {
                return std::wstring{ res::GetString(seq::CanceledMessageKey(seq::CanceledReason::Closing)) };
            }
            if (!seq::FindCommand(info.id))
            {
                return window->m_commandRegistry.WhyNot(info.id);
            }
            auto const enabled = window->m_applicationCommands->Enablement(info.id, *captured);
            return enabled.Enabled ? std::wstring{} : std::wstring{ res::GetString(enabled.ReasonKey) };
        };

        commandkit::ui::CommandPaletteHost host{};
        host.find = [weak, query](std::wstring_view typed)
        {
            auto const window = weak.get();
            return window ? commandkit::FindCommands(window->m_commandRegistry, typed, query) : std::vector<commandkit::PaletteEntry>{};
        };
        host.run = [weak, captured](std::wstring const& id)
        {
            auto const window = weak.get();
            if (!window || window->m_closing) { return; }
            try
            {
                if (!seq::FindCommand(id) && PaletteListsRegistryCommand(id))
                {
                    commandkit::RunOptions options{};
                    options.source = commandkit::Source::Line;
                    window->m_commandRegistry.Start(id, std::move(options));
                }
                else
                {
                    window->InvokeApplicationCommandInContext(id, commandkit::Source::Line, *captured);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to run a command from the command palette.")
        };

        // Opened from a menu, the menu is still closing and would take the focus back, which
        // closes a flyout. Open on the next turn instead.
        auto const queued = DispatcherQueue().TryEnqueue([weak, host = std::move(host)]() mutable
        {
            try
            {
                auto const window = weak.get();
                if (!window || window->m_closing) { return; }
                if (!commandkit::ui::ShowCommandPalette(window->RootGrid(), std::move(host)))
                {
                    window->ShowMessage(res::GetString(L"CommandPaletteUnavailable"));
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to open the command palette.")
        });
        return queued ? seq::CommandDone() : seq::CommandNotAvailable(L"CommandPaletteUnavailable");
    }
}
