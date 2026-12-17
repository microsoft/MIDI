// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The panes of the layout editor, where they go, and which keys reach them. Nothing here touches
// XAML, so the unit tests can check it.
//
// The pane ids are English and permanent: saved arrangements name panes by them.

#include <sal.h>

#include "DockLayout.h"
#include "ShortcutRouting.h"

#include <cstdint>
#include <vector>

namespace midiglass
{
    // The controls to add, and the outline of the page. Tabbed together on the left.
    inline constexpr wchar_t AddPaneId[] = L"pane.add";
    inline constexpr wchar_t OutlinePaneId[] = L"pane.outline";

    // The page being edited: its toolbar, canvas and page tabs. Always open.
    inline constexpr wchar_t PagePaneId[] = L"pane.page";

    // The details of what's selected, on the right.
    inline constexpr wchar_t InspectorPaneId[] = L"pane.inspector";

    // What the layout sent, under the page.
    inline constexpr wchar_t MonitorPaneId[] = L"pane.monitor";

    // The layout's own settings: theme, pages and devices, and details. Opens as a tab beside the
    // page when asked for.
    inline constexpr wchar_t LayoutSettingsPaneId[] = L"pane.layoutsettings";

    // The steps of one sequence. Opens as a tab beside the page when a sequence is edited.
    inline constexpr wchar_t SequencePaneId[] = L"pane.sequence";

    // Where a pasted script runs (Tools > Run script). Opens as a tab beside the details.
    inline constexpr wchar_t ScriptPaneId[] = L"pane.script";

    // Every pane the editor has, in the order F6 and the menus list them. Not the editors.
    std::vector<docking::PaneId> GlassPaneIds();

    // The panes that open when there's something to edit.
    std::vector<docking::PaneId> GlassEditorPaneIds();

    // The first sizes of the panes, in DIPs. Zero means the standard size.
    struct GlassPaneSizes
    {
        int32_t LeftWidth{ 0 };
        int32_t InspectorWidth{ 0 };
        int32_t MonitorHeight{ 0 };
    };

    // The layout the editor starts with when none has been saved: Add and Outline on the left, the
    // page in the middle with what it sent under it, and the details on the right. `windowWidth`
    // and `windowHeight` are the room the panes share, in DIPs; 0 means a typical editor window.
    docking::Layout MakeDefaultGlassLayout(
        _In_ int32_t windowWidth,
        _In_ int32_t windowHeight,
        _In_ GlassPaneSizes const& sizes);

    // Opens a pane where it belongs when it has no place of its own to go back to. True when the
    // pane is open afterward. Throws std::invalid_argument for a pane that isn't the editor's.
    bool PlaceGlassPane(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& pane);

    // Puts back the page, when a saved layout has lost it. Returns the panes it put back.
    std::vector<docking::PaneId> RestoreRequiredGlassPanes(_Inout_ docking::Layout& layout);

    // Who gets a key pressed in the editor.
    enum class GlassKeyRoute
    {
        // The commands, scoped to the pane that has focus.
        Commands,

        // The commands that aren't about the controls on the page: a text box has focus, and the
        // key isn't one it uses.
        CommandsWithoutPane,

        // The control that has focus.
        FocusedControl,
    };

    // Key-up always goes to the commands, so a two-key shortcut can finish. While a text box has
    // focus, it keeps the keys it edits with. F6 and Alt+Minus still move between panes, and
    // function keys and chords with Ctrl or Alt still reach the commands, so Ctrl+S and F5 work
    // while typing.
    GlassKeyRoute RouteGlassKey(_In_ docking::ShortcutKeyEvent const& event, _In_ bool textFocused) noexcept;
}
