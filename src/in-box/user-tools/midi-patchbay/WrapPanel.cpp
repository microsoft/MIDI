// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================
#include "pch.h"
#include "WrapPanel.h"
#include "WrapPanel.g.cpp"

#include <algorithm>
#include <limits>

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        // Calls place(child, x, y) for each visible child and returns the size they cover.
        template <typename Place>
        foundation::Size Flow(
            _In_ controls::UIElementCollection const& children,
            _In_ float width,
            _In_ float columnGap,
            _In_ float rowGap,
            _In_ Place&& place)
        {
            float x{ 0 };
            float y{ 0 };
            float rowHeight{ 0 };
            float used{ 0 };

            for (auto const& child : children)
            {
                auto const size = child.DesiredSize();

                if (child.Visibility() != xaml::Visibility::Visible || (size.Width <= 0 && size.Height <= 0))
                {
                    continue;
                }

                // A little give: layout rounding can arrange the panel a fraction narrower than it
                // measured, which would otherwise drop the last child onto a row no one made room for.
                if (x > 0 && x + size.Width > width + 1.0f)
                {
                    y += rowHeight + rowGap;
                    x = 0;
                    rowHeight = 0;
                }

                place(child, x, y);

                x += size.Width;
                used = (std::max)(used, x);
                x += columnGap;
                rowHeight = (std::max)(rowHeight, size.Height);
            }

            return foundation::Size{ used, y + rowHeight };
        }
    }

    _Use_decl_annotations_
    foundation::Size WrapPanel::MeasureOverride(foundation::Size const& availableSize)
    {
        auto const children = Children();

        for (auto const& child : children)
        {
            child.Measure(foundation::Size{ availableSize.Width, std::numeric_limits<float>::infinity() });
        }

        return Flow(children, availableSize.Width, ColumnGap, RowGap, [](auto&&, float, float) {});
    }

    _Use_decl_annotations_
    foundation::Size WrapPanel::ArrangeOverride(foundation::Size const& finalSize)
    {
        auto const children = Children();

        for (auto const& child : children)
        {
            if (child.Visibility() != xaml::Visibility::Visible)
            {
                child.Arrange(foundation::Rect{ 0, 0, 0, 0 });
            }
        }

        Flow(children, finalSize.Width, ColumnGap, RowGap, [](xaml::UIElement const& child, float x, float y)
            {
                auto const size = child.DesiredSize();
                child.Arrange(foundation::Rect{ x, y, size.Width, size.Height });
            });

        return finalSize;
    }
}