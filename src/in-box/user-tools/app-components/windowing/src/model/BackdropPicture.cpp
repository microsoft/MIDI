// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "BackdropPicture.h"

#include <cmath>

namespace docking
{
    namespace
    {
        size_t Wrapped(_In_ int i, _In_ int count, _In_ bool wrap)
        {
            return static_cast<size_t>(wrap ? ((i % count) + count) % count : std::clamp(i, 0, count - 1));
        }

        void BlurLine(_In_ uint8_t const* src, _Inout_ uint8_t* dst, _In_ int count, _In_ size_t step, _In_ int radius, _In_ bool wrap)
        {
            for (size_t c = 0; c < 4; c++)
            {
                int sum = 0;

                for (int i = -radius; i <= radius; i++)
                {
                    sum += src[Wrapped(i, count, wrap) * step + c];
                }

                for (int x = 0; x < count; x++)
                {
                    dst[static_cast<size_t>(x) * step + c] = static_cast<uint8_t>(sum / (2 * radius + 1));
                    sum += src[Wrapped(x + radius + 1, count, wrap) * step + c] - src[Wrapped(x - radius, count, wrap) * step + c];
                }
            }
        }
    }

    _Use_decl_annotations_
    void BoxBlur(std::vector<uint8_t>& pixels, uint32_t width, uint32_t height, int radius, bool wrap)
    {
        if (radius <= 0 || width == 0 || height == 0 || pixels.size() < static_cast<size_t>(width) * height * 4)
        {
            return;
        }

        std::vector<uint8_t> tmp(pixels.size());
        int w = static_cast<int>(width);
        int h = static_cast<int>(height);

        for (int pass = 0; pass < 3; pass++)
        {
            for (int y = 0; y < h; y++)
            {
                size_t row = static_cast<size_t>(y) * width * 4;
                BlurLine(pixels.data() + row, tmp.data() + row, w, 4, radius, wrap);
            }

            for (int x = 0; x < w; x++)
            {
                size_t column = static_cast<size_t>(x) * 4;
                BlurLine(tmp.data() + column, pixels.data() + column, h, static_cast<size_t>(width) * 4, radius, wrap);
            }
        }
    }

    _Use_decl_annotations_
    TileGrid TilesFor(double areaWidth, double areaHeight, double tileWidth, double tileHeight)
    {
        if (areaWidth <= 0 || areaHeight <= 0 || tileWidth < 1 || tileHeight < 1)
        {
            return {};
        }

        return { static_cast<int>(std::ceil(areaWidth / tileWidth)), static_cast<int>(std::ceil(areaHeight / tileHeight)) };
    }

    _Use_decl_annotations_
    FillTarget FillTargetFor(double areaWidth, double areaHeight, double blurEpx)
    {
        if (areaWidth < 1 || areaHeight < 1)
        {
            return {};
        }

        auto steps = [](double pixels) { return static_cast<uint32_t>(std::max(1.0, std::round(pixels / 8))) * 8; };
        double longArea = std::max(areaWidth, areaHeight);
        double shortArea = std::min(areaWidth, areaHeight);
        uint32_t longSide = std::min(BackdropPictureSide, steps(longArea));
        uint32_t shortSide = std::min(longSide, steps(longSide * shortArea / longArea));

        FillTarget target;
        target.width = areaWidth >= areaHeight ? longSide : shortSide;
        target.height = areaWidth >= areaHeight ? shortSide : longSide;
        target.blurRadius = static_cast<int>(std::lround(std::max(0.0, blurEpx) * longSide / longArea));
        return target;
    }

    _Use_decl_annotations_
    PixelRect CoverCrop(uint32_t pictureWidth, uint32_t pictureHeight, uint32_t targetWidth, uint32_t targetHeight)
    {
        if (pictureWidth == 0 || pictureHeight == 0 || targetWidth == 0 || targetHeight == 0)
        {
            return { 0, 0, pictureWidth, pictureHeight };
        }

        // Wider than the target: the sides are cut; taller: the top and bottom.
        if (static_cast<uint64_t>(pictureWidth) * targetHeight > static_cast<uint64_t>(pictureHeight) * targetWidth)
        {
            auto width = static_cast<uint32_t>(std::clamp<uint64_t>((static_cast<uint64_t>(pictureHeight) * targetWidth + targetHeight / 2) / targetHeight, 1, pictureWidth));
            return { (pictureWidth - width) / 2, 0, width, pictureHeight };
        }

        auto height = static_cast<uint32_t>(std::clamp<uint64_t>((static_cast<uint64_t>(pictureWidth) * targetHeight + targetWidth / 2) / targetWidth, 1, pictureHeight));
        return { 0, (pictureHeight - height) / 2, pictureWidth, height };
    }

    _Use_decl_annotations_
    void RepeatTile(std::vector<uint8_t>& pixels, uint32_t& width, uint32_t& height, uint32_t minSide)
    {
        if (width == 0 || height == 0 || pixels.size() < static_cast<size_t>(width) * height * 4)
        {
            return;
        }

        uint32_t across = (minSide + width - 1) / width;
        uint32_t down = (minSide + height - 1) / height;

        if (across <= 1 && down <= 1)
        {
            return;
        }

        uint32_t newWidth = width * across;
        uint32_t newHeight = height * down;
        std::vector<uint8_t> out(static_cast<size_t>(newWidth) * newHeight * 4);

        for (uint32_t y = 0; y < newHeight; y++)
        {
            uint8_t const* source = pixels.data() + static_cast<size_t>(y % height) * width * 4;

            for (uint32_t x = 0; x < across; x++)
            {
                std::copy_n(source, static_cast<size_t>(width) * 4, out.data() + (static_cast<size_t>(y) * newWidth + static_cast<size_t>(x) * width) * 4);
            }
        }

        pixels = std::move(out);
        width = newWidth;
        height = newHeight;
    }
}
