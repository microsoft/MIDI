// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The panels beside the canvas when they couldn't be docked, sizing the palette's tiles to the
// palette, and sizing the step dialog to the window.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "DialogSizing.h"

namespace patchbay = ::midipatchbay;

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        // A step dialog wider than this only makes its lines longer, not fewer.
        constexpr double MaximumBlockDialogWidth = 1100.0;

        // Only used when the panes couldn't be docked, so the window still has its old shape.
        constexpr double MinimumPaletteWidth = 200.0;
        constexpr double MaximumPaletteWidth = 440.0;
        constexpr double MinimumInspectorWidth = 240.0;
        constexpr double MaximumInspectorWidth = 600.0;
    }

    void MainWindow::ApplyFallbackPaneWidths() noexcept
    {
        try
        {
            auto const& settings = patchbay::AppSettings::Current();

            if (auto const width = settings.EditorPaletteWidth(); width > 0)
            {
                PaletteColumn().Width(std::clamp(static_cast<double>(width), MinimumPaletteWidth, MaximumPaletteWidth));
            }

            if (auto const width = settings.EditorInspectorWidth(); width > 0)
            {
                InspectorPanel().Width(std::clamp(static_cast<double>(width), MinimumInspectorWidth, MaximumInspectorWidth));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to size the panels.")
    }

    _Use_decl_annotations_
    void MainWindow::SetInspectorVisible(bool visible) noexcept
    {
        try
        {
            if (m_dockManager != nullptr)
            {
                // Docked, the details pane stays where the customer put it, and says what to
                // select when nothing is. Only a request to see it (OpenInspector) opens it again.
                return;
            }

            InspectorPanel().Visibility(visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show or hide the details panel.")
    }

    _Use_decl_annotations_
    void MainWindow::OnPaletteContentSizeChanged(foundation::IInspectable const& sender, xaml::SizeChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        SizePaletteTiles();
    }

    void MainWindow::SizePaletteTiles() noexcept
    {
        try
        {
            auto const content = StepsContent();
            auto const padding = content.Padding();
            auto const width = content.ActualWidth() - padding.Left - padding.Right;

            if (width <= 0)
            {
                return;
            }

            // Each slot holds a tile and its right margin, and the panel never lets the last
            // margin hang past the edge, so three whole slots fit inside the grid. Square, so a
            // row of tiles lines up however long their names are. Two pixels are kept back, or
            // rounding to whole pixels can push the third tile onto the next row.
            for (auto const& grid : m_paletteGrids)
            {
                auto const room = grid.ActualWidth() > 0 ? grid.ActualWidth() : width;
                auto const slot = std::floor((room - 2.0) / 3.0);

                // Setting the same size again still lays every tile out again.
                if (auto const panel = grid.ItemsPanelRoot().try_as<controls::VariableSizedWrapGrid>();
                    panel != nullptr && panel.ItemWidth() != slot)
                {
                    panel.ItemWidth(slot);
                    panel.ItemHeight(slot);
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to size the palette tiles.")
    }

    void MainWindow::FitBlockDialogToWindow() noexcept
    {
        try
        {
            // In the step editor pane, the pane's own size decides.
            if (m_stepEditorInPane)
            {
                return;
            }

            auto const space = midiapp::DialogContentSpace(Content().XamlRoot());

            BlockDialogBody().Width((std::min)(static_cast<double>(space.Width), MaximumBlockDialogWidth));
            BlockDialogBody().MaxHeight(space.Height);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to size the step dialog.")
    }
}
