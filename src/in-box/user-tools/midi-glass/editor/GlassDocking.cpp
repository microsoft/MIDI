// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Pure: no precompiled header, so the unit tests compile this file exactly as it ships.

#include "GlassDocking.h"

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <utility>

namespace midiglass
{
    namespace
    {
        // The sizes the editor's panes had before they could be moved, in DIPs.
        constexpr int32_t DefaultLeftWidth = 240;
        constexpr int32_t DefaultInspectorWidth = 300;
        constexpr int32_t DefaultMonitorHeight = 104;

        // The editor's first window, less its title bar, page toolbar and status bar.
        constexpr int32_t DefaultWindowWidth = 1500;
        constexpr int32_t DefaultWindowHeight = 950;
        constexpr int32_t ChromeHeight = 114;

        // The least of the window the page keeps.
        constexpr int32_t MinimumPageWidth = 240;
        constexpr int32_t MinimumPageHeight = 120;

        // Bounds on a size carried over from before, so a stray value can't hide a pane.
        constexpr int32_t MinimumSideWidth = 150;

        // The Add and Outline tabs and the group's buttons all fit across the top at this width.
        constexpr int32_t MinimumLeftWidth = 240;
        constexpr int32_t MaximumSideWidth = 520;
        constexpr int32_t MinimumMonitorHeight = 28;
        constexpr int32_t MaximumMonitorHeight = 420;

        // How much of the page's column the monitor takes when it comes back.
        constexpr double MonitorShare = 0.15;

        // Virtual key codes, here so this file needs no Windows headers.
        constexpr uint16_t KeyBack = 0x08;
        constexpr uint16_t KeyEnd = 0x23;
        constexpr uint16_t KeyHome = 0x24;
        constexpr uint16_t KeyLeft = 0x25;
        constexpr uint16_t KeyUp = 0x26;
        constexpr uint16_t KeyRight = 0x27;
        constexpr uint16_t KeyDown = 0x28;
        constexpr uint16_t KeyInsert = 0x2D;
        constexpr uint16_t KeyDelete = 0x2E;
        constexpr uint16_t KeyF1 = 0x70;
        constexpr uint16_t KeyF6 = 0x75;
        constexpr uint16_t KeyF24 = 0x87;
        constexpr uint16_t KeyOemMinus = 0xBD;

        int32_t SizeOr(_In_ int32_t value, _In_ int32_t standard, _In_ int32_t least, _In_ int32_t most)
        {
            return value > 0 ? std::clamp(value, least, most) : standard;
        }

        bool IsOpenAndShowing(_In_ docking::Layout const& layout, _In_ docking::PaneId const& pane)
        {
            auto const place = layout.Find(pane);
            return place.has_value() && !place->collapsed;
        }

        bool IsInMain(_In_ docking::Layout const& layout, _In_ docking::PaneId const& pane)
        {
            auto const main = layout.MainWindow();
            auto const place = layout.Find(pane);
            return main != nullptr && place.has_value() && !place->collapsed && place->window == main->id;
        }

        // Opens the pane in the main window, then moves it to the main window's edge if anything
        // else is there.
        bool OpenAtMainEdge(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& pane, _In_ docking::Side side)
        {
            auto const main = layout.MainWindow();
            if (main == nullptr) { return false; }
            auto const id = main->id;
            if (!layout.Open(pane)) { return false; }
            if (layout.Panes(id).size() > 1 && !layout.DockToEdge(pane, id, side)) { return false; }
            return layout.Contains(pane);
        }

        bool IsEditingKey(_In_ uint16_t key) noexcept
        {
            return key == KeyBack || key == KeyDelete || key == KeyInsert ||
                key == KeyHome || key == KeyEnd ||
                key == KeyLeft || key == KeyRight || key == KeyUp || key == KeyDown;
        }

        // The Ctrl chords a text box uses itself: select all, the clipboard, its own undo, and
        // moving and selecting by word.
        bool IsTextChord(_In_ uint16_t key, _In_ uint8_t modifiers) noexcept
        {
            auto const withoutShift = static_cast<uint8_t>(modifiers & ~commandkit::Shift);

            if (withoutShift != commandkit::Ctrl)
            {
                return false;
            }

            if (IsEditingKey(key))
            {
                return true;
            }

            switch (key)
            {
            case 'A':
            case 'C':
            case 'V':
            case 'X':
            case 'Y':
            case 'Z':
                return true;
            default:
                return false;
            }
        }
    }

    std::vector<docking::PaneId> GlassPaneIds()
    {
        return { AddPaneId, OutlinePaneId, PagePaneId, InspectorPaneId, MonitorPaneId };
    }

    std::vector<docking::PaneId> GlassEditorPaneIds()
    {
        return { LayoutSettingsPaneId, SequencePaneId, ScriptPaneId };
    }

    _Use_decl_annotations_
    docking::Layout MakeDefaultGlassLayout(int32_t windowWidth, int32_t windowHeight, GlassPaneSizes const& sizes)
    {
        auto const left = SizeOr(sizes.LeftWidth, DefaultLeftWidth, MinimumLeftWidth, MaximumSideWidth);
        auto const inspector = SizeOr(sizes.InspectorWidth, DefaultInspectorWidth, MinimumSideWidth, MaximumSideWidth);
        auto const monitor = SizeOr(sizes.MonitorHeight, DefaultMonitorHeight, MinimumMonitorHeight, MaximumMonitorHeight);

        auto const width = windowWidth > 0 ? windowWidth : DefaultWindowWidth;
        auto const height = (windowHeight > 0 ? windowHeight : DefaultWindowHeight) - ChromeHeight;

        auto const page = (std::max)(width - left - inspector, MinimumPageWidth);
        auto const pageHeight = (std::max)(height - monitor, MinimumPageHeight);

        std::vector<std::unique_ptr<docking::Node>> middle{};
        middle.push_back(docking::Layout::MakeGroup({ PagePaneId }));
        middle.push_back(docking::Layout::MakeGroup({ MonitorPaneId }));

        std::vector<std::unique_ptr<docking::Node>> columns{};
        columns.push_back(docking::Layout::MakeGroup({ AddPaneId, OutlinePaneId }));
        columns.push_back(docking::Layout::MakeSplit(
            docking::Orientation::Vertical,
            std::move(middle),
            { static_cast<double>(pageHeight), static_cast<double>(monitor) }));
        columns.push_back(docking::Layout::MakeGroup({ InspectorPaneId }));

        docking::Layout layout{};
        layout.SetMainRoot(docking::Layout::MakeSplit(
            docking::Orientation::Horizontal,
            std::move(columns),
            { static_cast<double>(left), static_cast<double>(page), static_cast<double>(inspector) }));
        return layout;
    }

    _Use_decl_annotations_
    bool PlaceGlassPane(docking::Layout& layout, docking::PaneId const& pane)
    {
        if (pane != AddPaneId && pane != OutlinePaneId && pane != PagePaneId &&
            pane != InspectorPaneId && pane != MonitorPaneId && pane != LayoutSettingsPaneId && pane != SequencePaneId &&
            pane != ScriptPaneId)
        {
            throw std::invalid_argument("A MIDI Glass editor pane ID is required.");
        }

        if (layout.Contains(pane)) { return layout.Activate(pane); }

        if (pane == AddPaneId || pane == OutlinePaneId)
        {
            // A tab beside the other one, or else the left edge.
            auto const other = docking::PaneId{ pane == AddPaneId ? OutlinePaneId : AddPaneId };
            if (IsOpenAndShowing(layout, other)) { return layout.OpenBeside(pane, other, docking::Side::Center); }
            return OpenAtMainEdge(layout, pane, docking::Side::Left);
        }

        if (pane == PagePaneId)
        {
            // Over what it sent, or between the left pane and the details.
            if (IsInMain(layout, MonitorPaneId)) { return layout.OpenBeside(pane, MonitorPaneId, docking::Side::Top, 0.85); }
            for (docking::PaneId const left : { AddPaneId, OutlinePaneId })
            {
                if (IsInMain(layout, left)) { return layout.OpenBeside(pane, left, docking::Side::Right, 0.8); }
            }
            if (IsInMain(layout, InspectorPaneId)) { return layout.OpenBeside(pane, InspectorPaneId, docking::Side::Left, 0.75); }
            return OpenAtMainEdge(layout, pane, docking::Side::Left);
        }

        if (pane == MonitorPaneId)
        {
            if (IsOpenAndShowing(layout, PagePaneId)) { return layout.OpenBeside(pane, PagePaneId, docking::Side::Bottom, MonitorShare); }
            return OpenAtMainEdge(layout, pane, docking::Side::Bottom);
        }

        if (pane == LayoutSettingsPaneId || pane == SequencePaneId)
        {
            // A tab beside the page, where the screen it replaces used to cover the editor.
            if (IsOpenAndShowing(layout, PagePaneId)) { return layout.OpenBeside(pane, PagePaneId, docking::Side::Center); }
            return OpenAtMainEdge(layout, pane, docking::Side::Right);
        }

        if (pane == ScriptPaneId)
        {
            // A tab beside the details, so the page stays in view while the script changes it.
            if (IsOpenAndShowing(layout, InspectorPaneId)) { return layout.OpenBeside(pane, InspectorPaneId, docking::Side::Center); }
            return OpenAtMainEdge(layout, pane, docking::Side::Right);
        }

        return OpenAtMainEdge(layout, pane, docking::Side::Right);
    }

    _Use_decl_annotations_
    std::vector<docking::PaneId> RestoreRequiredGlassPanes(docking::Layout& layout)
    {
        std::vector<docking::PaneId> restored{};
        docking::PaneId const pane{ PagePaneId };

        if (!layout.Contains(pane))
        {
            layout.closedHints.erase(pane);

            if (!PlaceGlassPane(layout, pane) || !layout.Contains(pane))
            {
                throw std::logic_error("The page could not be put back in the main window.");
            }

            restored.push_back(pane);
        }

        return restored;
    }

    _Use_decl_annotations_
    GlassKeyRoute RouteGlassKey(docking::ShortcutKeyEvent const& event, bool textFocused) noexcept
    {
        if (!event.down || !textFocused)
        {
            return GlassKeyRoute::Commands;
        }

        auto const key = event.key;
        auto const modifiers = event.modifiers;
        auto const withoutShift = static_cast<uint8_t>(modifiers & ~commandkit::Shift);

        // Out of the box to another pane, and the pane and group menus.
        if (key == KeyF6 && withoutShift == commandkit::None)
        {
            return GlassKeyRoute::Commands;
        }

        if (key == KeyOemMinus && withoutShift == commandkit::Alt)
        {
            return GlassKeyRoute::Commands;
        }

        if (key >= KeyF1 && key <= KeyF24)
        {
            return GlassKeyRoute::CommandsWithoutPane;
        }

        if ((modifiers & (commandkit::Ctrl | commandkit::Alt)) != 0 && !IsTextChord(key, modifiers))
        {
            return GlassKeyRoute::CommandsWithoutPane;
        }

        return GlassKeyRoute::FocusedControl;
    }
}
