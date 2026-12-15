// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Sizing the palette's tiles to the palette.

#include "pch.h"
#include "MainWindow.xaml.h"

namespace winrt::midipatchbay::implementation
{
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
}
