// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The row of controls that wraps (WrapRow.h).

#include "pch.h"
#include "WrapRow.h"

namespace commandkit::ui
{
    _Use_decl_annotations_
    WrapRow::WrapRow(double columnSpacing, double rowSpacing) : m_spacing(columnSpacing)
    {
        m_root = controls::StackPanel();
        m_root.Spacing(rowSpacing);
    }

    _Use_decl_annotations_
    void WrapRow::Add(xaml::FrameworkElement const& element, double minWidth, bool stretch, bool end)
    {
        m_items.push_back({ element, minWidth, stretch, end });
        m_rowOf.clear();
        Arrange(m_width, true);
    }

    _Use_decl_annotations_
    void WrapRow::Arrange(double width, bool force)
    {
        if (!(width > 0))
        {
            width = std::numeric_limits<double>::infinity();
        }

        m_width = width;
        std::vector<size_t> rowOf;
        size_t row = 0;
        double x = 0;

        for (size_t i = 0; i < m_items.size(); i++)
        {
            auto const& item = m_items[i];
            double w = item.minWidth;

            if (!item.stretch && width < std::numeric_limits<double>::infinity())
            {
                item.element.Measure(foundation::Size{ std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity() });
                w = std::max(w, static_cast<double>(item.element.DesiredSize().Width));
            }

            if (i > 0 && x + m_spacing + w > width + 0.5)
            {
                row++;
                x = w;
            }
            else
            {
                x += (i > 0 ? m_spacing : 0) + w;
            }

            rowOf.push_back(row);
        }

        if (!force && rowOf == m_rowOf)
        {
            return;
        }

        m_rowOf = rowOf;

        for (auto const& old : m_root.Children())
        {
            if (auto grid = old.try_as<controls::Grid>())
            {
                grid.Children().Clear();
            }
        }

        m_root.Children().Clear();

        for (size_t start = 0; start < m_items.size();)
        {
            size_t stop = start;

            while (stop < m_items.size() && rowOf[stop] == rowOf[start])
            {
                stop++;
            }

            controls::Grid grid;
            grid.ColumnSpacing(m_spacing);
            bool anyStretch = std::any_of(m_items.begin() + static_cast<ptrdiff_t>(start), m_items.begin() + static_cast<ptrdiff_t>(stop), [](Item const& i) { return i.stretch; });
            int column = 0;

            for (size_t i = start; i < stop; i++)
            {
                auto const& item = m_items[i];

                if (item.end && !anyStretch)
                {
                    // Pushes this item to the right end of its row.
                    grid.ColumnDefinitions().Append(controls::ColumnDefinition());
                    anyStretch = true;
                    column++;
                }

                controls::ColumnDefinition definition;
                definition.Width(item.stretch ? xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star) : xaml::GridLengthHelper::Auto());

                if (item.stretch)
                {
                    definition.MinWidth(item.minWidth);
                }

                grid.ColumnDefinitions().Append(definition);
                controls::Grid::SetColumn(item.element, column++);
                grid.Children().Append(item.element);
            }

            m_root.Children().Append(grid);
            start = stop;
        }
    }
}
