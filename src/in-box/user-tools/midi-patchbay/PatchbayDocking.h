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

    // The editors that used to be dialogs. They open as tabs beside the patch, and can be torn off.
    // The step editor shows one step's full settings; the trace pane picks messages to trace.
    inline constexpr wchar_t StepEditorPaneId[] = L"pane.stepEditor";
    inline constexpr wchar_t TracePaneId[] = L"pane.trace";

    // Runs a command script the customer pastes in. It opens beside the details, when they show.
    inline constexpr wchar_t ScriptPaneId[] = L"pane.script";

    // Every pane a patch window has, in the order F6 and the menus list them. Not the editors.
    std::vector<docking::PaneId> PatchbayPaneIds();

    // The editor panes, which open when there's something to edit.
    std::vector<docking::PaneId> PatchbayEditorPaneIds();

    // Opens an editor pane as a tab beside the patch (the script pane beside the details), or at the
    // main window's right edge when that isn't showing. True when the pane is open afterward. Throws
    // std::invalid_argument for a pane that isn't an editor.
    bool PlacePatchbayEditorPane(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& pane);

    // Closes the step editor in a saved or loaded layout, so a new window never starts with an empty
    // editor. Where it was is remembered, so it opens there again. True when it was open.
    bool CloseStepEditorPane(_Inout_ docking::Layout& layout);

    // The layout a patch window starts with when none has been saved: Steps and Endpoints on the
    // left, the patch in the middle, and the details on the right. The side widths are in DIPs,
    // and come from the widths the old resize bars saved; 0 means the default width. `windowWidth`
    // is the width they're shared out of, also in DIPs; 0 means a typical editor window.
    docking::Layout MakeDefaultPatchbayLayout(_In_ int32_t paletteWidth, _In_ int32_t inspectorWidth, _In_ int32_t windowWidth);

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
