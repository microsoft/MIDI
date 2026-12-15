// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Pure: no precompiled header, so the unit tests compile this file exactly as it ships.

#include "PatchbayDocking.h"

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <utility>

namespace midipatchbay
{
    namespace
    {
        // The widths the old resize bars started at, and the range they allowed, in DIPs.
        constexpr int32_t DefaultPaletteWidth = 240;
        constexpr int32_t MinimumPaletteWidth = 200;
        constexpr int32_t MaximumPaletteWidth = 440;
        constexpr int32_t DefaultInspectorWidth = 300;
        constexpr int32_t MinimumInspectorWidth = 240;
        constexpr int32_t MaximumInspectorWidth = 600;

        // A typical editor window, and the least the canvas keeps of it.
        constexpr int32_t DefaultWindowWidth = 1360;
        constexpr int32_t MinimumCanvasWidth = 240;

        // Virtual key codes, here so this file needs no Windows headers.
        constexpr uint16_t KeyF6 = 0x75;
        constexpr uint16_t KeyOemMinus = 0xBD;

        int32_t ClampWidth(_In_ int32_t width, _In_ int32_t fallback, _In_ int32_t minimum, _In_ int32_t maximum) noexcept
        {
            return width <= 0 ? fallback : (std::clamp)(width, minimum, maximum);
        }

        bool IsOpenAndShowing(_In_ docking::Layout const& layout, _In_ docking::PaneId const& pane)
        {
            auto const place = layout.Find(pane);
            return place.has_value() && !place->collapsed;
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
    }

    std::vector<docking::PaneId> PatchbayPaneIds()
    {
        return { StepsPaneId, EndpointsPaneId, PatchPaneId, InspectorPaneId, MemoriesPaneId };
    }

    std::vector<docking::PaneId> PatchbayEditorPaneIds()
    {
        return { StepEditorPaneId, TracePaneId, ScriptPaneId };
    }

    _Use_decl_annotations_
    bool PlacePatchbayEditorPane(docking::Layout& layout, docking::PaneId const& pane)
    {
        if (pane != StepEditorPaneId && pane != TracePaneId && pane != ScriptPaneId)
        {
            throw std::invalid_argument("A Patchbay editor pane ID is required.");
        }

        if (layout.Contains(pane)) { return layout.Activate(pane); }

        // Beside the details rather than the patch, so what a script changes stays in sight.
        if (pane == ScriptPaneId)
        {
            return IsOpenAndShowing(layout, InspectorPaneId) ?
                layout.OpenBeside(pane, InspectorPaneId, docking::Side::Center) :
                OpenAtMainEdge(layout, pane, docking::Side::Right);
        }

        if (IsOpenAndShowing(layout, PatchPaneId))
        {
            return layout.OpenBeside(pane, PatchPaneId, docking::Side::Center);
        }

        return OpenAtMainEdge(layout, pane, docking::Side::Right);
    }

    _Use_decl_annotations_
    bool CloseStepEditorPane(docking::Layout& layout)
    {
        docking::PaneId const pane{ StepEditorPaneId };
        return layout.Contains(pane) && layout.Close(pane);
    }

    _Use_decl_annotations_
    docking::Layout MakeDefaultPatchbayLayout(int32_t paletteWidth, int32_t inspectorWidth, int32_t windowWidth)
    {
        auto const palette = ClampWidth(paletteWidth, DefaultPaletteWidth, MinimumPaletteWidth, MaximumPaletteWidth);
        auto const inspector = ClampWidth(inspectorWidth, DefaultInspectorWidth, MinimumInspectorWidth, MaximumInspectorWidth);
        auto const window = windowWidth > 0 ? windowWidth : DefaultWindowWidth;
        auto const canvas = (std::max)(window - palette - inspector, MinimumCanvasWidth);

        std::vector<std::unique_ptr<docking::Node>> columns{};
        columns.push_back(docking::Layout::MakeGroup({ StepsPaneId, EndpointsPaneId }));
        columns.push_back(docking::Layout::MakeGroup({ PatchPaneId }));
        columns.push_back(docking::Layout::MakeGroup({ InspectorPaneId }));

        docking::Layout layout{};
        layout.SetMainRoot(docking::Layout::MakeSplit(
            docking::Orientation::Horizontal,
            std::move(columns),
            { static_cast<double>(palette), static_cast<double>(canvas), static_cast<double>(inspector) }));
        return layout;
    }

    _Use_decl_annotations_
    bool PlacePatchbayPane(docking::Layout& layout, docking::PaneId const& pane)
    {
        if (pane != StepsPaneId && pane != EndpointsPaneId && pane != PatchPaneId &&
            pane != InspectorPaneId && pane != MemoriesPaneId)
        {
            throw std::invalid_argument("A Patchbay pane ID is required.");
        }

        if (layout.Contains(pane)) { return layout.Activate(pane); }

        if (pane == StepsPaneId || pane == EndpointsPaneId)
        {
            // A tab beside the other one, or else the left edge.
            auto const other = docking::PaneId{ pane == StepsPaneId ? EndpointsPaneId : StepsPaneId };
            if (IsOpenAndShowing(layout, other)) { return layout.OpenBeside(pane, other, docking::Side::Center); }
            return OpenAtMainEdge(layout, pane, docking::Side::Left);
        }

        if (pane == PatchPaneId)
        {
            // Between the palette and the details, whichever of them is there.
            auto const main = layout.MainWindow();
            if (main == nullptr) { return false; }
            auto const inMain = [&layout, id = main->id](docking::PaneId const& other)
                {
                    auto const place = layout.Find(other);
                    return place.has_value() && !place->collapsed && place->window == id;
                };
            for (docking::PaneId const left : { StepsPaneId, EndpointsPaneId })
            {
                if (inMain(left)) { return layout.OpenBeside(pane, left, docking::Side::Right, 0.8); }
            }
            for (docking::PaneId const right : { InspectorPaneId, MemoriesPaneId })
            {
                if (inMain(right)) { return layout.OpenBeside(pane, right, docking::Side::Left, 0.75); }
            }
            return OpenAtMainEdge(layout, pane, docking::Side::Left);
        }

        if (pane == MemoriesPaneId && IsOpenAndShowing(layout, InspectorPaneId))
        {
            return layout.OpenBeside(pane, InspectorPaneId, docking::Side::Bottom);
        }

        if (pane == InspectorPaneId && IsOpenAndShowing(layout, MemoriesPaneId))
        {
            return layout.OpenBeside(pane, MemoriesPaneId, docking::Side::Top);
        }

        return OpenAtMainEdge(layout, pane, docking::Side::Right);
    }

    _Use_decl_annotations_
    std::vector<docking::PaneId> RestoreRequiredPatchbayPanes(docking::Layout& layout)
    {
        std::vector<docking::PaneId> restored{};
        docking::PaneId const pane{ PatchPaneId };
        if (!layout.Contains(pane))
        {
            layout.closedHints.erase(pane);
            if (!PlacePatchbayPane(layout, pane) || !layout.Contains(pane))
            {
                throw std::logic_error("The patch could not be put back in the main window.");
            }
            restored.push_back(pane);
        }
        return restored;
    }

    _Use_decl_annotations_
    docking::ShortcutRoute RoutePatchbayKey(docking::ShortcutKeyEvent const& event, bool textFocused) noexcept
    {
        if (!event.down || !textFocused)
        {
            return docking::ShortcutRoute::Registry;
        }

        auto const modifiers = static_cast<uint8_t>(event.modifiers & ~commandkit::Shift);
        if (event.key == KeyF6 && modifiers == commandkit::None)
        {
            return docking::ShortcutRoute::Registry;
        }
        if (event.key == KeyOemMinus && modifiers == commandkit::Alt)
        {
            return docking::ShortcutRoute::Registry;
        }
        return docking::ShortcutRoute::FocusedControl;
    }
}
