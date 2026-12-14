// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The picture backdrop's arithmetic, kept out of the view so it can be tested: the blur, and how
// tiles cover a window. The view decodes the picture (WIC) and shows the result.

#pragma once

#include <cstdint>
#include <vector>

namespace docking
{
    // The longest side a picture is decoded at. It's blurred, so more would only cost memory.
    constexpr uint32_t BackdropPictureSide = 640;

    // Three box blurs each way, close to a Gaussian blur, on 32-bit pixels (any channel order).
    // With `wrap`, the left edge blurs into the right and the top into the bottom, so a tiled
    // picture shows no seams.
    void BoxBlur(_Inout_ std::vector<uint8_t>& pixels, _In_ uint32_t width, _In_ uint32_t height, _In_ int radius, _In_ bool wrap);

    struct TileGrid
    {
        int columns = 0;
        int rows = 0;
    };

    // How many tiles, from the top left, cover an area.
    TileGrid TilesFor(_In_ double areaWidth, _In_ double areaHeight, _In_ double tileWidth, _In_ double tileHeight);

    // A Fill picture made for one window: its own shape, at most BackdropPictureSide on its long
    // side (8 pixel steps, so a small resize keeps the same picture), and the blur in its pixels
    // that looks like `blurEpx` once stretched over the window. Empty for an area with no size.
    struct FillTarget
    {
        uint32_t width = 0;
        uint32_t height = 0;
        int blurRadius = 0;

        bool IsEmpty() const { return width == 0 || height == 0; }
        bool operator==(FillTarget const&) const = default;
    };

    FillTarget FillTargetFor(_In_ double areaWidth, _In_ double areaHeight, _In_ double blurEpx);

    struct PixelRect
    {
        uint32_t x = 0;
        uint32_t y = 0;
        uint32_t width = 0;
        uint32_t height = 0;

        bool operator==(PixelRect const&) const = default;
    };

    // The middle of a picture with the target's shape: what Fill shows of it.
    PixelRect CoverCrop(_In_ uint32_t pictureWidth, _In_ uint32_t pictureHeight, _In_ uint32_t targetWidth, _In_ uint32_t targetHeight);

    // A small tile repeated within itself until each side is at least `minSide`, so a window
    // needs a few dozen tiles at most, not thousands.
    void RepeatTile(_Inout_ std::vector<uint8_t>& pixels, _Inout_ uint32_t& width, _Inout_ uint32_t& height, _In_ uint32_t minSide);
}
