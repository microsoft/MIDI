// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Sizing the Steps pane's tiles.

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
            // A fixed size, rather than a share of the pane, so a tile looks the same however wide
            // the pane is, and a wider pane fits more to a row. Each slot holds a tile and its
            // margin (PaletteTileContainerStyle).
            auto const& metrics = ::midiapp::palette::MetricsFor(::midipatchbay::AppSettings::Current().StepsPaneView());
            auto const width = metrics.Width + ::midiapp::palette::TileGap;
            auto const height = metrics.Height + ::midiapp::palette::TileGap;

            for (auto const& grid : m_paletteGrids)
            {
                // Setting the same size again still lays every tile out again.
                if (auto const panel = grid.ItemsPanelRoot().try_as<controls::VariableSizedWrapGrid>();
                    panel != nullptr && (panel.ItemWidth() != width || panel.ItemHeight() != height))
                {
                    panel.ItemWidth(width);
                    panel.ItemHeight(height);
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to size the palette tiles.")
    }
}
