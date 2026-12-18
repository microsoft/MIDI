// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <array>
#include <optional>
#include <string_view>

// The choices, saved words and sizes of a palette's tiles (MIDI Patchbay's Steps pane, MIDI Glass's
// Add pane), with no XAML, so settings code and tests can use them. PaletteTiles.h builds the tiles.
namespace midiapp::palette
{
    // In the order the settings store them.
    enum class PaletteView : int32_t
    {
        SmallIcons = 0,
        LargeIcons = 1,
        List = 2,
    };

    // The words the settings file and the settings commands use, in the order of PaletteView.
    inline constexpr std::array<wchar_t const*, 3> ViewWords{ L"smallIcons", L"largeIcons", L"list" };

    inline constexpr PaletteView DefaultView{ PaletteView::LargeIcons };

    inline std::wstring_view ViewWord(_In_ PaletteView view) noexcept
    {
        auto const index = static_cast<size_t>(view);
        return index < ViewWords.size() ? ViewWords[index] : ViewWords[static_cast<size_t>(DefaultView)];
    }

    inline std::optional<PaletteView> ViewFromWord(_In_ std::wstring_view word) noexcept
    {
        for (size_t i = 0; i < ViewWords.size(); i++)
        {
            if (word == ViewWords[i])
            {
                return static_cast<PaletteView>(i);
            }
        }

        return std::nullopt;
    }

    // A stored number back to a view; anything else is the default.
    inline PaletteView ViewFromNumber(_In_ uint32_t value) noexcept
    {
        return value < ViewWords.size() ? static_cast<PaletteView>(value) : DefaultView;
    }

    // A tile's size, and the two fixed rows inside it: the art row is always the same height, so
    // every caption in a row of tiles starts on the same line whatever its art is shaped like.
    struct TileMetrics
    {
        double Width;
        double Height;
        double ArtRow;
        double CaptionRow;
        double CaptionSize;
        double CaptionLineHeight;
        int32_t CaptionLines;
    };

    inline constexpr TileMetrics LargeTile{ 76, 76, 26, 28, 11, 13, 2 };
    inline constexpr TileMetrics SmallTile{ 58, 46, 20, 15, 10, 12, 1 };

    // The space between tiles, so the slot a wrap panel gives each tile is its size plus this.
    inline constexpr double TileGap{ 4 };

    // The list view's icon: the tile's face, smaller, beside the name and what it does.
    inline constexpr double ListIconSize{ 32 };

    inline TileMetrics const& MetricsFor(_In_ PaletteView view) noexcept
    {
        return view == PaletteView::SmallIcons ? SmallTile : LargeTile;
    }
}
