// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The command palette: a search box over a list of commands, in a flyout near the top of the
// window. Type part of a name, then press Enter or click a command to run it. Up and Down move
// through the list, and Esc closes it.
//
// - The list comes from the app (find), normally CommandKit's FindCommands with the app's own
//   include and whyNot. The view keeps no registry pointer, so nothing in it outlives the app.
// - A command that can't run now stays in the list. Choosing it says why instead of running it.
// - The chosen command runs after the flyout has closed (run), so focus is back where it was.
// - Each item is a ListViewItem with its command id in its AutomationId (CommandPaletteItem:<id>).
// - UI thread only.

#pragma once

#include "CommandPalette.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.h>

namespace commandkit::ui
{
    struct CommandPaletteHost
    {
        // The list for what's typed, best first.
        std::function<std::vector<commandkit::PaletteEntry>(std::wstring_view typed)> find{};

        // Runs the chosen command, after the palette has closed.
        std::function<void(std::wstring const& id)> run{};
    };

    // Shows the palette over the top middle of anchor, normally the window's content. False if it
    // couldn't open: no anchor, no find or run, or the anchor isn't in a window.
    bool ShowCommandPalette(_In_ winrt::Microsoft::UI::Xaml::FrameworkElement const& anchor, _In_ CommandPaletteHost host);
}
