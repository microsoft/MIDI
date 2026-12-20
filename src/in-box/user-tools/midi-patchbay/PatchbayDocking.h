// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The panes of a patch window, where they go, and which keys reach them. Nothing here touches
// XAML, so the unit tests can check it.
//
// The pane ids are English and permanent: saved layouts name panes by them.

#include <sal.h>

#include "DockLayout.h"
#include "ShortcutRouting.h"

#include <cstdint>
#include <vector>

namespace midipatchbay
{
    // The steps to add, and the endpoints to add. Tabbed together on the left.
    inline constexpr wchar_t StepsPaneId[] = L"pane.steps";
    inline constexpr wchar_t EndpointsPaneId[] = L"pane.endpoints";

    // The patch: its header, messages, toolbar, canvas and status. Always open.
    inline constexpr wchar_t PatchPaneId[] = L"pane.patch";

    // The details of what's selected, on the right.
    inline constexpr wchar_t InspectorPaneId[] = L"pane.inspector";

    // The memories and tags in the patch. Closed until asked for; opens under the details.
    inline constexpr wchar_t MemoriesPaneId[] = L"pane.memories";

    // The editors that used to be dialogs. The trace pane picks messages to trace, and opens in a
    // window of its own. A step's settings are in the details pane.
    inline constexpr wchar_t TracePaneId[] = L"pane.trace";

    // Runs a command script the customer pastes in. It opens beside the details, when they show.
    inline constexpr wchar_t ScriptPaneId[] = L"pane.script";

    // The MIDI-CI Profile Builder. It opens beside the details too.
    inline constexpr wchar_t ProfileBuilderPaneId[] = L"pane.cibuilder";

    // Every pane a patch window has, in the order F6 and the menus list them. Not the editors.
    std::vector<docking::PaneId> PatchbayPaneIds();

    // The editor panes, which open when there's something to edit.
    std::vector<docking::PaneId> PatchbayEditorPaneIds();

    // Opens an editor pane where it goes when it has no place to go back to: trace in a window of its
    // own, the script pane and the Profile Builder beside the details (or at the main window's right
    // edge when they aren't showing). True when the pane is open afterward. Throws
    // std::invalid_argument for a pane that isn't an editor.
    bool PlacePatchbayEditorPane(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& pane);

    // The layout a patch window starts with when none has been saved: Steps and Endpoints on the
    // left, the patch in the middle, and the details on the right. `windowWidth` is the width the
    // panes share, in DIPs; 0 means a typical editor window.
    docking::Layout MakeDefaultPatchbayLayout(_In_ int32_t windowWidth);

    // Opens a pane where it belongs when it has no place of its own to go back to. True when the
    // pane is open afterward. Throws std::invalid_argument for a pane that isn't a patch window's.
    bool PlacePatchbayPane(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& pane);

    // Puts back the panes a patch window can't do without (the patch), when a saved layout has
    // lost one. Returns the panes it put back.
    std::vector<docking::PaneId> RestoreRequiredPatchbayPanes(_Inout_ docking::Layout& layout);

    // Who gets a key pressed in a patch window. Key-up always goes to the commands, so a two-key
    // shortcut can finish. While a text box has focus, it keeps its keys, except the ones that move
    // between panes (F6) and open the pane and group menus (Alt+Minus, Alt+Shift+Minus), so the
    // keyboard can always leave a box. Everything else goes to the commands, which leave a key
    // alone when no command takes it.
    docking::ShortcutRoute RoutePatchbayKey(_In_ docking::ShortcutKeyEvent const& event, _In_ bool textFocused) noexcept;
}
