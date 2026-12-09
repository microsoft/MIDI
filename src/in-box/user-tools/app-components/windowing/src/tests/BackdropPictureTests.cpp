// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for the picture backdrop's arithmetic: the blur (and its wrap-around for tiles), tiles
// covering a window, and small tiles repeated within themselves.

#include "pch.h"

#include "BackdropPicture.h"

using namespace docking;

namespace
{
    // One row of pixels, all black but one white pixel at `lit`.
    std::vector<uint8_t> Row(_In_ uint32_t width, _In_ uint32_t lit)
    {
        std::vector<uint8_t> pixels(static_cast<size_t>(width) * 4, 0);
        std::fill_n(pixels.begin() + static_cast<size_t>(lit) * 4, 4, uint8_t{ 255 });
        return pixels;
    }

    uint8_t At(_In_ std::vector<uint8_t> const& pixels, _In_ uint32_t x) { return pixels[static_cast<size_t>(x) * 4]; }
}

class BackdropPictureTests : public WEX::TestClass<BackdropPictureTests>
{
public:
    TEST_CLASS(BackdropPictureTests);

    TEST_METHOD(WrappedBlurCrossesTheEdge)
    {
        auto clamped = Row(16, 0);
        BoxBlur(clamped, 16, 1, 1, false);
        VERIFY_ARE_EQUAL(uint8_t{ 0 }, At(clamped, 15));
        VERIFY_IS_TRUE(At(clamped, 1) > 0);

        // Wrapped, the last pixel is the first one's neighbor, just like the second.
        auto wrapped = Row(16, 0);
        BoxBlur(wrapped, 16, 1, 1, true);
        VERIFY_IS_TRUE(At(wrapped, 15) > 0);
        VERIFY_ARE_EQUAL(At(wrapped, 1), At(wrapped, 15));
        VERIFY_ARE_EQUAL(At(wrapped, 2), At(wrapped, 14));
    }

    TEST_METHOD(BlurOfZeroChangesNothing)
    {
        auto pixels = Row(8, 3);
        auto before = pixels;
        BoxBlur(pixels, 8, 1, 0, true);
        VERIFY_IS_TRUE(pixels == before);
    }

    TEST_METHOD(EachWindowGetsAFillPictureOfItsOwnShape)
    {
        // A wide main window and a tall floating one: each its own shape, 640 on the long side.
        auto wide = FillTargetFor(1600, 900, 24);
        VERIFY_ARE_EQUAL(640u, wide.width);
        VERIFY_ARE_EQUAL(360u, wide.height);
        VERIFY_ARE_EQUAL(10, wide.blurRadius);  // 24 epx over 1600 epx is 24 * 640 / 1600 pixels

        auto tall = FillTargetFor(300, 800, 24);
        VERIFY_ARE_EQUAL(240u, tall.width);
        VERIFY_ARE_EQUAL(640u, tall.height);
        VERIFY_ARE_EQUAL(19, tall.blurRadius);

        // A small window isn't made bigger than itself, so its blur is the full 24 epx.
        auto little = FillTargetFor(400, 200, 24);
        VERIFY_ARE_EQUAL(400u, little.width);
        VERIFY_ARE_EQUAL(200u, little.height);
        VERIFY_ARE_EQUAL(24, little.blurRadius);

        // A resize of a few epx keeps the same picture; no size, no picture.
        VERIFY_IS_TRUE(FillTargetFor(1603, 902, 24) == wide);
        VERIFY_IS_TRUE(FillTargetFor(0, 900, 24).IsEmpty());
    }

    TEST_METHOD(FillShowsTheMiddleOfThePicture)
    {
        // A 4:3 picture in a 16:9 window loses its top and bottom; in a tall window, its sides.
        auto crop = CoverCrop(1600, 1200, 640, 360);
        VERIFY_IS_TRUE(crop == (PixelRect{ 0, 150, 1600, 900 }));

        crop = CoverCrop(1600, 1200, 240, 640);
        VERIFY_IS_TRUE(crop == (PixelRect{ 575, 0, 450, 1200 }));

        crop = CoverCrop(800, 600, 400, 300);
        VERIFY_IS_TRUE(crop == (PixelRect{ 0, 0, 800, 600 }));
    }

    TEST_METHOD(TilesCoverTheArea)
    {
        auto grid = TilesFor(1000, 500, 640, 480);
        VERIFY_ARE_EQUAL(2, grid.columns);
        VERIFY_ARE_EQUAL(2, grid.rows);

        grid = TilesFor(640, 480, 640, 480);
        VERIFY_ARE_EQUAL(1, grid.columns);
        VERIFY_ARE_EQUAL(1, grid.rows);

        VERIFY_ARE_EQUAL(0, TilesFor(0, 500, 640, 480).columns);
        VERIFY_ARE_EQUAL(0, TilesFor(1000, 500, 0, 480).rows);
    }

    TEST_METHOD(SmallTilesRepeatWithinThemselves)
    {
        // A 2 x 1 tile of white then black becomes 256 x 256, still alternating.
        std::vector<uint8_t> pixels = { 255, 255, 255, 255, 0, 0, 0, 255 };
        uint32_t width = 2;
        uint32_t height = 1;
        RepeatTile(pixels, width, height, 256);
        VERIFY_ARE_EQUAL(256u, width);
        VERIFY_ARE_EQUAL(256u, height);
        VERIFY_ARE_EQUAL(size_t{ 256 * 256 * 4 }, pixels.size());
        VERIFY_ARE_EQUAL(uint8_t{ 255 }, pixels[(255 * 256 + 254) * 4]);
        VERIFY_ARE_EQUAL(uint8_t{ 0 }, pixels[(255 * 256 + 255) * 4]);

        // Big enough already: unchanged.
        std::vector<uint8_t> big(300 * 300 * 4, 7);
        uint32_t bigWidth = 300;
        uint32_t bigHeight = 300;
        RepeatTile(big, bigWidth, bigHeight, 256);
        VERIFY_ARE_EQUAL(300u, bigWidth);
        VERIFY_ARE_EQUAL(size_t{ 300 * 300 * 4 }, big.size());
    }
};
