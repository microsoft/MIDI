// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <algorithm>
#include <sal.h>

namespace settingskit::ui
{
    inline constexpr double MinimumTitleSearchWidth = 96;

    struct TitleSearchLayout
    {
        double spacer{};
        double searchWidth{};
        bool showSearch{};
    };

    // Available width already excludes the host's chrome, optional history buttons and gaps.
    inline TitleSearchLayout FitTitleSearch(
        _In_ double available, _In_ double preferredSpacer, _In_ double menuWidth,
        _In_ double buttonWidth, _In_ bool requested, _In_ bool active) noexcept
    {
        TitleSearchLayout result;
        auto const room = std::max(0.0, available);
        auto const searchRoom = std::max(0.0, room - menuWidth);
        result.showSearch = requested && (active || searchRoom >= 160);
        result.searchWidth = std::min(380.0, searchRoom);
        auto const content = result.showSearch ? result.searchWidth + menuWidth : buttonWidth;
        result.spacer = std::min(std::max(0.0, preferredSpacer), std::max(0.0, room - content));
        return result;
    }

    template<typename Popup, typename Panel>
    void PlaceSearchResults(
        _In_ Popup const& popup, _In_ Panel const& panel, _In_ double availableWidth,
        _In_ double anchorX, _In_ double anchorBottom)
    {
        auto const width = std::min(600.0, std::max(0.0, availableWidth - 16));
        // Popup stores offsets as floats; compare and write that same precision.
        auto const left = static_cast<float>(std::clamp(anchorX, 8.0, std::max(8.0, availableWidth - width - 8)));
        auto const top = static_cast<float>(anchorBottom + 4);
        // LayoutUpdated also calls this. Repeated property writes must not request another pass.
        if (panel.Width() != width) { panel.Width(width); }
        if (popup.HorizontalOffset() != left) { popup.HorizontalOffset(left); }
        if (popup.VerticalOffset() != top) { popup.VerticalOffset(top); }
    }
}
