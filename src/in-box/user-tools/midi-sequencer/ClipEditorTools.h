// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include <cstdint>

namespace midisequencer
{
    enum class RollTool : uint8_t
    {
        Select = 0,
        Draw = 1,
        Strum = 2,
        Erase = 3,
        Preview = 4,
    };

    enum class PatternTool : uint8_t
    {
        Select = 0,
        Draw = 1,
        Erase = 2,
    };
}
