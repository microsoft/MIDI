// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The command palette: type part of a command's name and run it. It's hidden until Window >
// Command palette or its keys open it, and lists every command in PatchbayCommands.cpp except
// itself.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "CommandPalette.h"
#include "CommandPaletteView.h"
#include "StringResources.h"

namespace resources = ::midipatchbay::resources;

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        constexpr wchar_t PaletteCommandId[] = L"app.commandPalette";
    }

    void MainWindow::ShowCommandPalette() noexcept
    {
        try
        {
            if (m_closing)
            {
                return;
            }

            auto const weak = get_weak();

            commandkit::PaletteQuery query{};
            query.include = [](commandkit::CommandInfo const& info)
                {
                    return info.id != PaletteCommandId;
                };
            query.whyNot = [weak](commandkit::CommandInfo const& info) -> std::wstring
                {
                    auto const window = weak.get();

                    if (window == nullptr)
                    {
                        return std::wstring{ resources::GetString(L"CommandWhyNotNoPatch") };
                    }

                    return window->CommandWhyNot(info.id);
                };

            commandkit::ui::CommandPaletteHost host{};
            host.find = [weak, query](std::wstring_view typed)
                {
                    auto const window = weak.get();

                    return window != nullptr
                        ? commandkit::FindCommands(window->m_commands, typed, query)
                        : std::vector<commandkit::PaletteEntry>{};
                };
            host.run = [weak](std::wstring const& id)
                {
                    if (auto const window = weak.get())
                    {
                        window->RunCommand(id, commandkit::Source::Line);
                    }
                };

            // Opened from the menu bar, the menu is still closing and would take the focus back,
            // which closes the palette. So it opens on the next turn.
            DispatcherQueue().TryEnqueue([weak, host = std::move(host)]() mutable
                {
                    try
                    {
                        auto const window = weak.get();

                        if (window == nullptr || window->m_closing)
                        {
                            return;
                        }

                        if (!commandkit::ui::ShowCommandPalette(window->RootGrid(), std::move(host)))
                        {
                            window->ShowStatus(resources::GetString(L"CommandPaletteUnavailable"),
                                controls::InfoBarSeverity::Warning);
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to open the command palette.")
                });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the command palette.")
    }
}
