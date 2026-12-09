// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Fitting a group's tab row to its width (FitTabStrip in the model): which of the group's buttons
// stay, how wide titles may be, which tabs show, and the menu that lists every tab when some
// don't fit. No tab is ever cut off, and the selected tab and its close button always show whole.
// Also FitSplit: a split's rows or columns sized so the tree always fits its window.

#include "pch.h"
#include "DockManager.h"
#include "DockText.h"
#include "DockControls.h"
#include "DockState.h"
#include "DockTrace.h"

namespace docking::ui
{
    _Use_decl_annotations_
    void InstallTabFitting(GroupView& view, DensitySizes const& sizes)
    {
        // Fitted to the header's real width each time it changes, after the gap, the window's edge,
        // and any strips are taken out by layout.
        view.header.SizeChanged([strip = view.strip, edge = view.edge, close = view.close, menu = view.menu, overflow = view.overflow, sizes](auto&&, xaml::SizeChangedEventArgs const& args)
            {
                Guarded(L"tab fitting", [&]
                    {
                        size_t wanted = 2 + (edge ? 1 : 0);
                        auto fit = FitTabStrip(args.NewSize().Width, strip->tabs.size(), wanted, sizes);

                        // The menu always stays; close goes before the collapse button.
                        close.Visibility(fit.buttons >= 2 ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

                        if (edge)
                        {
                            edge.Visibility(fit.buttons >= 3 ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                        }

                        size_t count = strip->tabs.size();
                        size_t selected = 0;

                        for (size_t i = 0; i < count; i++)
                        {
                            if (strip->tabs[i]->selected)
                            {
                                selected = i;
                            }
                        }

                        // The tabs that show: from the first, unless the selected one would be left out.
                        size_t first = selected < fit.visibleTabs ? 0 : selected - fit.visibleTabs + 1;

                        for (size_t i = 0; i < count; i++)
                        {
                            auto& tab = *strip->tabs[i];
                            bool shown = i >= first && i < first + fit.visibleTabs;
                            tab.Visibility(shown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                            tab.text.MaxWidth(fit.titleWidth);
                            tab.text.Visibility(fit.titleWidth >= 4 ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                            tab.icon.Visibility(fit.showIcons ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                        }

                        if (*overflow != fit.overflow)
                        {
                            *overflow = fit.overflow;
                            menu.Content(MakeIcon(fit.overflow ? L"\uE712" : L"\uE70D", 11));
                            controls::ToolTipService::SetToolTip(menu, winrt::box_value(fit.overflow ? text::Get(L"AllTabsTooltip") : text::Get(L"GroupMenuTooltip")));
                        }
                    });
            });
    }

    _Use_decl_annotations_
    void ShowTabOverflowMenu(DockManager& manager, NodeId group, xaml::FrameworkElement const& anchor)
    {
        auto node = manager.Current().FindNode(group);

        if (!node || !node->isGroup)
        {
            return;
        }

        controls::MenuFlyout flyout;

        for (auto const& pane : node->panes)
        {
            controls::ToggleMenuFlyoutItem item;
            item.Text(manager.PaneTitle(pane));
            item.IsChecked(node->ActivePane() && *node->ActivePane() == pane);

            // The opening the menu listed: not a later registration or opening of the same id.
            item.Click([&manager, pane, opening = manager.OpeningOf(pane)](auto&&, auto&&)
                {
                    // After the click is over: activating rebuilds the group.
                    winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().TryEnqueue([&manager, pane, opening]
                        {
                            if (!opening.Unchanged())
                            {
                                return;
                            }

                            Guarded(L"overflow tab", [&] { manager.FocusPane(pane); });
                        });
                });
            flyout.Items().Append(item);
        }

        flyout.Items().Append(controls::MenuFlyoutSeparator());
        controls::MenuFlyoutItem more;
        more.Text(text::Get(L"MenuGroupMenu"));
        auto shown = manager.OpeningOf(node->ActivePane() ? *node->ActivePane() : PaneId{});
        more.Click([&manager, group, shown](auto&&, auto&&)
            {
                winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().TryEnqueue([&manager, group, shown]
                    {
                        if (!shown.Unchanged())
                        {
                            return;
                        }

                        Guarded(L"overflow group menu", [&]
                            {
                                // Only while the pane the menu was for is still the group's shown pane.
                                if (auto n = manager.Current().FindNode(group); n && n->ActivePane() && *n->ActivePane() == shown.pane)
                                {
                                    manager.ShowPaneMenu(*n->ActivePane(), true);
                                }
                            });
                    });
            });
        flyout.Items().Append(more);
        flyout.ShowAt(anchor);
    }

    _Use_decl_annotations_
    void FitSplit(controls::Grid const& grid, Node const& node, std::vector<double> const& minimums, double gap, std::vector<bool> const& fit)
    {
        bool horizontal = node.orientation == Orientation::Horizontal;
        size_t count = node.children.size();
        double size = horizontal ? grid.ActualWidth() : grid.ActualHeight();
        double available = size - std::max(gap, 1.0) * static_cast<double>(count > 0 ? count - 1 : 0);
        auto fits = [&](size_t i) { return i < fit.size() && fit[i]; };

        // Bars take their content's size (an Auto row or column); the others share what's left.
        std::vector<size_t> shared;
        std::vector<double> weights;
        std::vector<double> mins;

        for (size_t i = 0; i < count; i++)
        {
            uint32_t index = static_cast<uint32_t>(i * 2);

            if (fits(i))
            {
                available -= horizontal ? grid.ColumnDefinitions().GetAt(index).ActualWidth() : grid.RowDefinitions().GetAt(index).ActualHeight();
                continue;
            }

            shared.push_back(i);
            weights.push_back(i < node.weights.size() ? node.weights[i] : 1.0);
            mins.push_back(i < minimums.size() ? minimums[i] : 0.0);
        }

        // Not laid out yet: the weights alone, until the first SizeChanged.
        auto sizes = weights;

        if (available > 0 && !shared.empty())
        {
            sizes = ResolveSplit(weights, mins, available);
        }

        for (size_t k = 0; k < shared.size() && k < sizes.size(); k++)
        {
            // Star values equal to the resolved sizes add up to the space, so WinUI lays them out exactly.
            auto length = xaml::GridLengthHelper::FromValueAndType(std::max(sizes[k], 0.001), xaml::GridUnitType::Star);
            uint32_t index = static_cast<uint32_t>(shared[k] * 2);

            if (horizontal)
            {
                grid.ColumnDefinitions().GetAt(index).Width(length);
            }
            else
            {
                grid.RowDefinitions().GetAt(index).Height(length);
            }
        }
    }
}