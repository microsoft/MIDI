// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Building a window's controls from the dock model: splits with splitters, groups with tab
// strips, the empty main window, and the banner shown while one pane fills a window.

#include "pch.h"
#include "DockManager.h"
#include "DockText.h"
#include "DockControls.h"
#include "HostWindow.h"
#include "DockTrace.h"
#include "Splitters.h"

namespace docking::ui
{
    namespace
    {
        std::wstring FirstTitle(_In_ DockManager const& manager, _In_ Node const& node)
        {
            if (node.isGroup)
            {
                return manager.GroupName(node.id);
            }

            return FirstTitle(manager, *node.children.front());
        }

        void RemoveTagged(_In_ controls::Grid const& layer, _In_ wchar_t const* tag)
        {
            auto children = layer.Children();

            for (int32_t i = static_cast<int32_t>(children.Size()) - 1; i >= 0; i--)
            {
                auto fe = children.GetAt(static_cast<uint32_t>(i)).try_as<xaml::FrameworkElement>();

                if (fe && fe.Tag() && winrt::unbox_value_or<winrt::hstring>(fe.Tag(), L"") == tag)
                {
                    children.RemoveAt(static_cast<uint32_t>(i));
                }
            }
        }
    }

    _Use_decl_annotations_
    void DockManager::Build(HostWindow& host)
    {
        auto window = m_layout.Window(host.Id());
        host.groups.clear();
        host.splits.clear();
        host.splitMins.clear();
        host.splitFit.clear();
        host.edgeStrips.clear();
        host.slideOut = nullptr;
        host.DockArea().Children().Clear();
        RemoveTagged(host.Layer(), L"fill");
        host.SetFilledPane({}, {});

        // The dock area: strips of collapsed groups around the edges, the dock tree in the middle,
        // and a slid-out pane over the tree.
        controls::Grid frame;
        controls::Grid center;

        for (int i = 0; i < 3; i++)
        {
            controls::ColumnDefinition c;
            c.Width(i == 1 ? xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star) : xaml::GridLengthHelper::Auto());
            frame.ColumnDefinitions().Append(c);
            controls::RowDefinition r;
            r.Height(i == 1 ? xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star) : xaml::GridLengthHelper::Auto());
            frame.RowDefinitions().Append(r);
        }

        controls::Grid::SetRow(center, 1);
        controls::Grid::SetColumn(center, 1);

        // The gap between panes also goes around the dock area's edge, so groups read as cards.
        double gap = m_appearance.paneSpacing;
        double radius = gap > 0 ? m_appearance.cornerRadius : 0;
        center.Margin(xaml::ThicknessHelper::FromUniformLength(gap));
        frame.Children().Append(center);
        frame.AddHandler(xaml::UIElement::PointerPressedEvent(), winrt::box_value(input::PointerEventHandler([this](auto&&, auto&&) { OnDockAreaPressed(); })), true);
        host.DockArea().Children().Append(frame);

        std::function<xaml::UIElement(Node const&)> buildNode;

        // A group can't be made shorter than its tab row plus room for its content at the content's
        // density (a pane's own density counts), so Touch content isn't cut in half.
        // The least room a node needs along a split's direction: a group, its tab row plus room for
        // its content at the content's density (a pane's own density counts) or 60 epx across; a
        // split, its children side by side along that direction, or its largest child across it.
        std::function<double(Node const&, bool)> minAlong = [&](Node const& n, bool vertical) -> double
        {
            if (n.isGroup)
            {
                if (!vertical)
                {
                    return 60.0;
                }

                auto content = m_sizes;

                for (auto const& p : n.panes)
                {
                    auto s = SizesFor(m_shown.ResolvePane(p).density);

                    if (s.toolbarHeight > content.toolbarHeight)
                    {
                        content = s;
                    }
                }

                return GroupMinHeight(m_sizes, content);
            }

            bool along = (n.orientation == Orientation::Vertical) == vertical;
            double total = 0;

            for (auto const& child : n.children)
            {
                double m = minAlong(*child, vertical);
                total = along ? total + m : std::max(total, m);
            }

            return along ? total + std::max(gap, 1.0) * static_cast<double>(n.children.size() - 1) : total;
        };
        auto buildGroup = [&](Node const& node) -> xaml::UIElement
        {
            auto view = std::make_unique<GroupView>();
            view->id = node.id;
            NodeId id = node.id;

            view->root = controls::Grid();
            auto rows = view->root.RowDefinitions();
            controls::RowDefinition headerRow;
            headerRow.Height(xaml::GridLengthHelper::FromPixels(m_sizes.tabHeight));
            rows.Append(headerRow);
            rows.Append(controls::RowDefinition());

            view->header = controls::Grid();
            view->header.Style(DockStyle(L"DockHeader"));
            auto cols = view->header.ColumnDefinitions();
            cols.Append(controls::ColumnDefinition());
            controls::ColumnDefinition buttonsCol;
            buttonsCol.Width(xaml::GridLengthHelper::Auto());
            cols.Append(buttonsCol);

            view->tabScroller = controls::ScrollViewer();
            view->tabScroller.HorizontalScrollMode(controls::ScrollMode::Enabled);
            view->tabScroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Hidden);
            view->tabScroller.VerticalScrollMode(controls::ScrollMode::Disabled);
            view->tabScroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
            view->tabScroller.IsTabStop(false);

            view->strip = winrt::make_self<DockTabStrip>(this, id);
            auto stripElement = view->strip.as<xaml::FrameworkElement>();
            int32_t count = static_cast<int32_t>(node.panes.size());

            for (int32_t i = 0; i < count; i++)
            {
                auto tab = winrt::make_self<DockTab>(this, node.panes[static_cast<size_t>(i)], id);
                tab->strip = stripElement;
                tab->SetSelected(static_cast<size_t>(i) == node.active);
                auto tabElement = tab.as<xaml::UIElement>();
                automation::AutomationProperties::SetPositionInSet(tabElement, i + 1);
                automation::AutomationProperties::SetSizeOfSet(tabElement, count);
                view->strip->Children().Append(tabElement);
                view->strip->tabs.push_back(tab);
            }

            view->tabScroller.Content(stripElement);

            view->header.Children().Append(view->tabScroller);

            controls::StackPanel buttons;
            buttons.Orientation(controls::Orientation::Horizontal);
            buttons.Margin(xaml::ThicknessHelper::FromLengths(4, 0, 4, 0));
            buttons.Spacing(2);
            controls::Grid::SetColumn(buttons, 1);

            // Collapse to the nearest edge, or (slid out) dock it back. A floating window's only
            // docked group stays docked, so the window always shows something.
            bool collapsed = m_layout.IsCollapsed(id);
            bool canCollapse = window && (window->isMain || window->root.get() != &node);

            if (collapsed || canCollapse)
            {
                controls::Button edgeButton;
                edgeButton.Style(DockStyle(L"DockIconButton"));
                edgeButton.Content(MakeIcon(collapsed ? L"\uE718" : L"\uED1A", 11));
                std::wstring tip = collapsed ? text::Get(L"DockBackTooltip") : text::Get(L"CollapseToEdgeTooltip");
                automation::AutomationProperties::SetName(edgeButton, collapsed ? text::Format(L"DockBackName", { GroupName(id) }) : text::Format(L"CollapseToEdgeName", { GroupName(id) }));
                controls::ToolTipService::SetToolTip(edgeButton, winrt::box_value(tip));
                edgeButton.Click([this, id, collapsed](auto&&, auto&&)
                    {
                        auto n = m_layout.FindNode(id);
                        std::wstring title = n && n->ActivePane() ? PaneArg(*n->ActivePane()) : std::wstring{};

                        if (collapsed)
                        {
                            if (ExpandGroup(id))
                            {
                                ReportGesture(L"window.expandGroup", { { L"Pane", title } });
                            }
                        }
                        else if (CollapseGroup(id))
                        {
                            auto c = m_layout.Collapsed(id);
                            ReportGesture(L"window.collapseGroup", { { L"Pane", title }, { L"Edge", c ? EdgeName(c->edge) : L"Left" } });
                        }
                    });
                buttons.Children().Append(edgeButton);
                view->edge = edgeButton;
            }

            view->menu = controls::Button();
            view->menu.Style(DockStyle(L"DockIconButton"));
            view->menu.Content(MakeIcon(L"\uE70D", 11));
            automation::AutomationProperties::SetName(view->menu, text::Format(L"MenuFor", { GroupName(id) }));
            controls::ToolTipService::SetToolTip(view->menu, winrt::box_value(text::Get(L"GroupMenuTooltip")));
            view->menu.Click([this, id, overflow = view->overflow](foundation::IInspectable const& sender, auto&&)
                {
                    // When some tabs don't fit, the menu lists every tab first.
                    if (*overflow)
                    {
                        ShowTabOverflowMenu(*this, id, sender.as<xaml::FrameworkElement>());
                    }
                    else if (auto n = m_layout.FindNode(id); n && n->ActivePane())
                    {
                        ShowPaneMenu(*n->ActivePane(), true);
                    }
                });
            buttons.Children().Append(view->menu);

            view->close = controls::Button();
            view->close.Style(DockStyle(L"DockIconButton"));
            view->close.Content(MakeIcon(L"\uE8BB", 10));
            automation::AutomationProperties::SetName(view->close, text::Format(L"CloseName", { GroupName(id) }));
            controls::ToolTipService::SetToolTip(view->close, winrt::box_value(text::Get(L"CloseGroupTooltip")));
            view->close.Click([this, id](auto&&, auto&&)
                {
                    auto n = m_layout.FindNode(id);

                    if (!n)
                    {
                        return;
                    }

                    CloseAfterAsking(n->panes, [this, id]
                        {
                            auto now = m_layout.FindNode(id);
                            std::wstring title = now && now->isGroup && now->ActivePane() ? PaneArg(*now->ActivePane()) : std::wstring{};

                            if (CloseGroup(id))
                            {
                                ReportGesture(L"window.closeGroup", { { L"Pane", title } });
                            }
                        });
                });
            buttons.Children().Append(view->close);
            InstallTabFitting(*view, m_sizes);
            view->header.Children().Append(buttons);

            view->focusLine = xshapes::Rectangle();
            view->focusLine.Style(DockStyle(L"DockAccent"));
            view->focusLine.Height(2);
            view->focusLine.VerticalAlignment(xaml::VerticalAlignment::Top);
            view->focusLine.IsHitTestVisible(false);
            controls::Grid::SetColumnSpan(view->focusLine, 2);
            view->header.Children().Append(view->focusLine);

            auto header = view->header;
            view->header.PointerPressed([this, id, header](auto&&, input::PointerRoutedEventArgs const& args)
                {
                    if (args.GetCurrentPoint(header).Properties().IsLeftButtonPressed())
                    {
                        Guarded(L"header press", [&] { OnHeaderPointerPressed(id, header, args); });
                    }
                });
            view->header.PointerMoved([this](auto&&, input::PointerRoutedEventArgs const& args) { Guarded(L"header move", [&] { OnTabPointerMoved(args); }); });
            view->header.PointerReleased([this](auto&&, input::PointerRoutedEventArgs const& args) { Guarded(L"header release", [&] { OnTabPointerReleased(args); }); });
            view->header.PointerCaptureLost([this](auto&&, input::PointerRoutedEventArgs const& args) { Guarded(L"header capture lost", [&] { OnTabPointerReleased(args); }); });
            view->root.Children().Append(view->header);

            view->body = controls::Border();
            view->body.Style(DockStyle(m_options.attachHostAppearance ? L"DockBodyClear" : L"DockBody"));
            controls::Grid::SetRow(view->body, 1);

            if (auto active = node.ActivePane())
            {
                // None for a pane being retired (RetirePane): the body stays empty.
                auto content = ContentFor(*active);

                try
                {
                    view->body.Child(content);
                }
                catch (winrt::hresult_error const&)
                {
                    LOG_CAUGHT_EXCEPTION();

                    // WinUI wouldn't move this content to another window: make it again here. Not
                    // for a pane being retired: the app has finished with it.
                    if (!m_registrations.Withdrawn(*active))
                    {
                        m_content.erase(*active);
                        view->body.Child(ContentFor(*active));
                    }
                }
            }

            view->root.Children().Append(view->body);

            RoundCorners(view->root, radius);
            view->root.GotFocus([this, id](auto&&, auto&&) { OnGroupFocused(id); });
            view->root.AddHandler(xaml::UIElement::PointerPressedEvent(), winrt::box_value(input::PointerEventHandler([this, id](auto&&, auto&&) { OnGroupFocused(id); })), true);

            view->SetFocused(false);

            // A headerless pane alone in a docked group has no tab row; its own content can start a
            // tab drag (OnTabPointerPressed), Alt+Minus opens its menu, and the group carries its name.
            if (node.panes.size() == 1 && !m_layout.IsCollapsed(id))
            {
                if (auto spec = Pane(node.panes.front()); spec && spec->headerless)
                {
                    view->header.Visibility(xaml::Visibility::Collapsed);
                    view->root.RowDefinitions().GetAt(0).Height(xaml::GridLengthHelper::FromPixels(0));
                    automation::AutomationProperties::SetName(view->root, PaneTitle(node.panes.front()));
                    automation::AutomationProperties::SetLandmarkType(view->root, peers::AutomationLandmarkType::Custom);
                    automation::AutomationProperties::SetLocalizedLandmarkType(view->root, text::Get(L"PaneLandmarkType"));
                }
            }
            xaml::UIElement result = view->root;
            host.groups[id] = std::move(view);
            return result;
        };

        // A bar alone in its group (PaneSpec::bar), or a split made only of bars: as big as its content.
        std::function<bool(Node const&)> isBar = [&](Node const& n) -> bool
        {
            if (n.isGroup)
            {
                auto spec = n.panes.size() == 1 ? Pane(n.panes.front()) : nullptr;
                return spec && spec->bar && spec->headerless;
            }

            return !n.children.empty() && std::all_of(n.children.begin(), n.children.end(), [&](auto const& c) { return isBar(*c); });
        };

        // The orientation of the split being built, while its children are built.
        std::optional<Orientation> parentOrientation;

        buildNode = [&](Node const& node) -> xaml::UIElement
        {
            if (node.isGroup)
            {
                return buildGroup(node);
            }

            controls::Grid grid;
            bool horizontal = node.orientation == Orientation::Horizontal;
            std::vector<double> mins;
            std::vector<bool> fit;

            // A split made only of bars (a toolbar beside a command line) fits its content across.
            // Along its length nothing else would take the rest, so its bars share it by weight,
            // unless the parent lays it out that same way (and so fits its length too).
            bool share = isBar(node) && parentOrientation != node.orientation;

            for (auto const& c : node.children)
            {
                fit.push_back(!share && isBar(*c));
            }

            for (size_t i = 0; i < node.children.size(); i++)
            {
                if (i > 0)
                {
                    if (horizontal)
                    {
                        controls::ColumnDefinition c;
                        c.Width(xaml::GridLengthHelper::FromPixels(std::max(gap, 1.0)));
                        grid.ColumnDefinitions().Append(c);
                    }
                    else
                    {
                        controls::RowDefinition r;
                        r.Height(xaml::GridLengthHelper::FromPixels(std::max(gap, 1.0)));
                        grid.RowDefinitions().Append(r);
                    }

                    xaml::FrameworkElement element{ nullptr };

                    // Beside a bar (an Auto row or column) a splitter would change weights nothing
                    // uses, so there's only the gap, or with no gap a divider line.
                    if (SplitterBetween(fit, i))
                    {
                        std::wstring name = text::Format(L"SplitterName", { FirstTitle(*this, *node.children[i - 1]), FirstTitle(*this, *node.children[i]) });
                        auto splitter = winrt::make_self<DockSplitter>(this, node.id, i, node.orientation, name);
                        element = splitter.as<xaml::FrameworkElement>();
                        automation::AutomationProperties::SetName(element, name);
                        splitter->SetGap(gap, m_sizes.splitterHitWidth);

                        // Above the panes beside it, so its hit area can reach over their edges.
                        controls::Canvas::SetZIndex(element, 1);
                    }
                    else if (gap <= 0)
                    {
                        xshapes::Rectangle divider;
                        divider.Style(DockStyle(L"DockSplitterDivider"));
                        divider.IsHitTestVisible(false);
                        element = divider;
                    }

                    if (element)
                    {
                        if (horizontal)
                        {
                            controls::Grid::SetColumn(element, static_cast<int32_t>(i * 2 - 1));
                        }
                        else
                        {
                            controls::Grid::SetRow(element, static_cast<int32_t>(i * 2 - 1));
                        }

                        grid.Children().Append(element);
                    }
                }

                auto length = fit[i] ? xaml::GridLengthHelper::Auto() : xaml::GridLengthHelper::FromValueAndType(node.weights[i], xaml::GridUnitType::Star);

                if (horizontal)
                {
                    controls::ColumnDefinition c;
                    c.Width(length);
                    grid.ColumnDefinitions().Append(c);
                }
                else
                {
                    controls::RowDefinition r;
                    r.Height(length);
                    grid.RowDefinitions().Append(r);
                }

                mins.push_back(minAlong(*node.children[i], !horizontal));
                auto outer = parentOrientation;
                parentOrientation = node.orientation;
                auto child = buildNode(*node.children[i]);
                parentOrientation = outer;

                if (horizontal)
                {
                    controls::Grid::SetColumn(child.as<xaml::FrameworkElement>(), static_cast<int32_t>(i * 2));
                }
                else
                {
                    controls::Grid::SetRow(child.as<xaml::FrameworkElement>(), static_cast<int32_t>(i * 2));
                }

                grid.Children().Append(child);

                // A bar's content can change size by itself (a density change re-resolves its
                // theme resources with no rebuild); its Auto row follows, and the rest refit.
                if (fit[i])
                {
                    child.as<xaml::FrameworkElement>().SizeChanged([this, id = node.id](auto&&, auto&&) { RefitSplit(id); });
                }
            }

            // Minimums are applied by FitSplit, not by WinUI (which gives a star row its minimum
            // without taking it from the others, so the tree could run past the window's edge).
            host.splits.insert_or_assign(node.id, grid);
            host.splitMins.insert_or_assign(node.id, mins);
            host.splitFit.insert_or_assign(node.id, fit);
            grid.SizeChanged([this, id = node.id](auto&&, auto&&) { RefitSplit(id); });
            return grid;
        };

        if (!window || !window->root)
        {
            controls::StackPanel empty;
            empty.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            empty.VerticalAlignment(xaml::VerticalAlignment::Center);
            empty.Spacing(12);
            controls::TextBlock text;
            text.Style(DockStyle(L"DockSubtleText"));
            text.FontSize(14);
            text.Text(text::Get(L"NoPanesInWindow"));
            empty.Children().Append(text);
            controls::Button bring;
            bring.Content(winrt::box_value(text::Get(L"BringPanesBack")));
            bring.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            bring.Click([this](auto&&, auto&&)
                {
                    if (m_options.defaultLayout)
                    {
                        ApplyLayout(CallApp(m_options.defaultLayout));
                    }
                });
            empty.Children().Append(bring);

            if (window && window->collapsed.empty())
            {
                center.Children().Append(empty);
            }
        }
        else if (!window->filled.empty() && m_layout.Find(window->filled))
        {
            if (auto place = m_layout.Find(window->filled))
            {
                // One group fills the window. When it has a single tab, the tab row is redundant, so
                // it's hidden and the pane's menu moves to the title bar; with more tabs the row stays,
                // so every tab can still be reached. Nothing can be dropped in until the others are back.
                auto group = m_layout.FindNode(place->group);
                center.Children().Append(buildGroup(*group));

                if (group->panes.size() == 1)
                {
                    auto& view = *host.groups[place->group];
                    view.header.Visibility(xaml::Visibility::Collapsed);
                    view.root.RowDefinitions().GetAt(0).Height(xaml::GridLengthHelper::FromPixels(0));
                    host.SetFilledPane(window->filled, PaneTitle(window->filled));
                }
            }
        }
        else
        {
            host.SetFilledPane({}, {});
            center.Children().Append(buildNode(*window->root));
        }

        if (!window)
        {
            return;
        }

        // ---- strips of collapsed groups
        std::map<Side, std::vector<CollapsedGroup const*>> byEdge;

        for (auto const& c : window->collapsed)
        {
            byEdge[c.edge].push_back(&c);
        }

        for (auto const& [edge, list] : byEdge)
        {
            bool across = edge == Side::Left || edge == Side::Right;
            auto strip = winrt::make_self<DockTabStrip>(this, NoNode);
            strip->label = EdgeLabel(edge);
            strip->Orientation(across ? controls::Orientation::Vertical : controls::Orientation::Horizontal);
            auto stripElement = strip.as<xaml::FrameworkElement>();
            int32_t count = 0;

            for (auto c : list)
            {
                count += static_cast<int32_t>(c->group->panes.size());
            }

            int32_t position = 0;

            for (size_t g = 0; g < list.size(); g++)
            {
                auto const& node = *list[g]->group;

                for (size_t i = 0; i < node.panes.size(); i++)
                {
                    auto tab = winrt::make_self<DockTab>(this, node.panes[i], node.id, edge);
                    tab->strip = stripElement;
                    tab->owner = strip.get();
                    tab->SetSelected(node.panes[i] == m_slidOut);
                    auto tabElement = tab.as<xaml::FrameworkElement>();

                    // A gap before each group after the first keeps a group's tabs together.
                    if (g > 0 && i == 0)
                    {
                        tabElement.Margin(across ? xaml::ThicknessHelper::FromLengths(0, 12, 0, 0) : xaml::ThicknessHelper::FromLengths(12, 0, 0, 0));
                    }

                    automation::AutomationProperties::SetPositionInSet(tabElement, ++position);
                    automation::AutomationProperties::SetSizeOfSet(tabElement, count);
                    strip->Children().Append(tabElement);
                    strip->tabs.push_back(tab);
                }
            }

            controls::Border border;
            border.Style(DockStyle(L"DockEdgeStrip"));
            border.BorderThickness(edge == Side::Left ? xaml::ThicknessHelper::FromLengths(0, 0, 1, 0) :
                edge == Side::Right ? xaml::ThicknessHelper::FromLengths(1, 0, 0, 0) :
                edge == Side::Top ? xaml::ThicknessHelper::FromLengths(0, 0, 0, 1) : xaml::ThicknessHelper::FromLengths(0, 1, 0, 0));
            border.Padding(across ? xaml::ThicknessHelper::FromLengths(0, 6, 0, 6) : xaml::ThicknessHelper::FromLengths(6, 0, 6, 0));
            border.Child(stripElement);
            border.AddHandler(xaml::UIElement::PointerPressedEvent(), winrt::box_value(input::PointerEventHandler([this](auto&&, auto&&) { NotePressInSlideOut(); })), true);

            if (across)
            {
                controls::Grid::SetRow(border, 1);
                controls::Grid::SetColumn(border, edge == Side::Left ? 0 : 2);
            }
            else
            {
                controls::Grid::SetRow(border, edge == Side::Top ? 0 : 2);
                controls::Grid::SetColumnSpan(border, 3);
            }

            frame.Children().Append(border);
            host.edgeStrips[edge] = strip;
        }

        // ---- the slid-out pane, over the tree
        auto slid = m_slidOut.empty() ? std::nullopt : m_layout.Find(m_slidOut);

        if (slid && slid->collapsed && slid->window == host.Id())
        {
            auto c = m_layout.Collapsed(slid->group);
            bool across = c->edge == Side::Left || c->edge == Side::Right;
            double size = c->size > 0 ? c->size : (across ? 340 : 300);

            controls::Border panel;
            panel.Style(DockStyle(L"DockSlideOut"));
            panel.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(m_appearance.cornerRadius));
            controls::Grid inside;
            inside.Children().Append(buildGroup(*c->group));
            auto grip = winrt::make_self<DockSlideGrip>(this, slid->group, c->edge, panel, size, text::Format(L"ResizeName", { GroupName(slid->group) }));
            inside.Children().Append(grip.as<xaml::UIElement>());
            panel.Child(inside);

            if (across)
            {
                panel.Width(size);
                panel.HorizontalAlignment(c->edge == Side::Left ? xaml::HorizontalAlignment::Left : xaml::HorizontalAlignment::Right);
            }
            else
            {
                panel.Height(size);
                panel.VerticalAlignment(c->edge == Side::Top ? xaml::VerticalAlignment::Top : xaml::VerticalAlignment::Bottom);
            }

            controls::Canvas::SetZIndex(panel, 10);
            panel.AddHandler(xaml::UIElement::PointerPressedEvent(), winrt::box_value(input::PointerEventHandler([this](auto&&, auto&&) { NotePressInSlideOut(); })), true);
            center.Children().Append(panel);
            host.slideOut = panel;
        }
    }
}
