// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================
#pragma once

#include "WrapPanel.g.h"

namespace winrt::midipatchbay::implementation
{
    struct WrapPanel : WrapPanelT<WrapPanel>
    {
        WrapPanel() = default;

        foundation::Size MeasureOverride(_In_ foundation::Size const& availableSize);
        foundation::Size ArrangeOverride(_In_ foundation::Size const& finalSize);

        // Space between two children on a row, and between two rows.
        float ColumnGap{ 12.0f };
        float RowGap{ 8.0f };
    };
}

namespace winrt::midipatchbay::factory_implementation
{
    struct WrapPanel : WrapPanelT<WrapPanel, implementation::WrapPanel>
    {
    };
}

namespace midipatchbay::parts
{
    // A row that folds onto more rows when it's too narrow for everything in it.
    inline controls::Panel WrapRow(_In_ float columnGap = 12.0f, _In_ float rowGap = 8.0f)
    {
        auto panel = winrt::make_self<winrt::midipatchbay::implementation::WrapPanel>();

        panel->ColumnGap = columnGap;
        panel->RowGap = rowGap;

        return panel.as<controls::Panel>();
    }
}