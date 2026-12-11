// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Settings window: the tree pane, opening at a tab or a setting, and swapping the picked area's
// tabs into the tab group.

#include "pch.h"
#include "SettingsView.h"
#include "SettingsParts.h"
#include "SettingsViewText.h"

namespace settingskit::ui
{
    namespace
    {
        constexpr wchar_t TreePane[] = L"settings:tree";
        constexpr wchar_t TabPanePrefix[] = L"settings:";

        // The tree's share of the window's width, and the tabs'.
        constexpr double TreeWeight = 0.236;
        constexpr double TabsWeight = 0.764;
    }

    _Use_decl_annotations_
    SettingsWindow::SettingsWindow(SettingsHost host) : m_host(std::move(host))
    {
    }

    SettingsWindow::~SettingsWindow()
    {
        *m_titleAlive = false;
        m_titleLoaded.revoke();
        m_titleUnloaded.revoke();
        DetachTitleLayout();
    }

    _Use_decl_annotations_
    docking::PaneId SettingsWindow::PaneFor(std::wstring const& tab) const
    {
        return m_host.paneFor ? m_host.paneFor(tab) : TabPanePrefix + tab;
    }

    _Use_decl_annotations_
    void SettingsWindow::Run(std::wstring const& id, commandkit::Record args, commandkit::Source source) const
    {
        if (m_host.run)
        {
            m_host.run(id, std::move(args), source);
            return;
        }

        commandkit::RunOptions options;
        options.source = source;
        options.args = std::move(args);
        m_host.commands->Start(id, std::move(options));
    }

    _Use_decl_annotations_
    void SettingsWindow::Later(std::function<void()> work) const
    {
        if (m_host.later)
        {
            m_host.later(std::move(work));
            return;
        }

        auto queue = dispatching::DispatcherQueue::GetForCurrentThread();

        if (!queue || !queue.TryEnqueue(dispatching::DispatcherQueuePriority::Low, [work] { work(); }))
        {
            work();
        }
    }

    _Use_decl_annotations_
    std::wstring SettingsWindow::KeysFor(std::wstring const& id) const
    {
        auto keys = m_host.commands->Effective(id);
        return keys.empty() ? std::wstring{} : commandkit::DisplayText(keys.front());
    }

    _Use_decl_annotations_
    xaml::Style SettingsWindow::StyleFor(StylePart part) const
    {
        if (m_host.style)
        {
            if (auto style = m_host.style(part))
            {
                return style;
            }
        }

        return parts::BuiltInStyle(part);
    }

    std::wstring SettingsWindow::Title() const
    {
        return m_host.title.empty() ? text::Get(L"WindowTitle") : m_host.title;
    }

    bool SettingsWindow::SearchBoxSetting() const
    {
        return m_host.searchBoxSetting.empty() || m_host.store->Get(m_host.searchBoxSetting).AsBool();
    }

    _Use_decl_annotations_
    bool SettingsWindow::IsTabPane(docking::PaneId const& pane) const
    {
        return pane != TreePane && (pane.starts_with(TabPanePrefix) || m_tabPanes.contains(pane));
    }

    // A group in the window holding the tree that has a settings tab in it (the tab group).
    _Use_decl_annotations_
    docking::NodeId SettingsWindow::FindTabGroup(docking::Layout const& layout) const
    {
        auto tree = layout.Find(TreePane);

        if (!tree)
        {
            return docking::NoNode;
        }

        for (auto group : layout.Groups(tree->window))
        {
            for (auto const& pane : group->panes)
            {
                if (IsTabPane(pane))
                {
                    return group->id;
                }
            }
        }

        return docking::NoNode;
    }

    docking::Placement SettingsWindow::CenteredOverMain() const
    {
        HWND main = m_host.dock->MainHwnd();
        docking::Placement placement;
        RECT rect{};
        GetWindowRect(main, &rect);
        UINT dpi = GetDpiForWindow(main);
        int width = MulDiv(static_cast<int>(std::lround(m_host.width)), static_cast<int>(dpi), 96);
        int height = MulDiv(static_cast<int>(std::lround(m_host.height)), static_cast<int>(dpi), 96);
        placement.bounds = { (rect.left + rect.right - width) / 2, (rect.top + rect.bottom - height) / 2, width, height };
        placement.dpi = dpi;

        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);

        if (GetMonitorInfoW(MonitorFromWindow(main, MONITOR_DEFAULTTONEAREST), &info))
        {
            placement.monitor = info.szDevice;
            placement.monitorRect = { info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top };
            auto const& work = info.rcWork;
            placement.bounds.x = std::clamp(placement.bounds.x, static_cast<int32_t>(work.left), std::max(static_cast<int32_t>(work.left), static_cast<int32_t>(work.right) - width));
            placement.bounds.y = std::clamp(placement.bounds.y, static_cast<int32_t>(work.top), std::max(static_cast<int32_t>(work.top), static_cast<int32_t>(work.bottom) - height));
        }

        return placement;
    }

    void SettingsWindow::RegisterPanes()
    {
        auto& dock = *m_host.dock;

        docking::ui::PaneSpec tree;
        tree.id = TreePane;
        tree.title = Title();
        tree.glyph = parts::glyph::Settings;
        tree.headerless = true;
        tree.usesEscape = [this] { return m_search && !std::wstring(m_search.Text()).empty() && m_search.FocusState() != xaml::FocusState::Unfocused; };
        tree.create = [this] { return MakeTree(); };
        tree.defaultPlace = [this](docking::Layout& layout, docking::PaneId const& pane)
        {
            layout.AddFloatingWindow(docking::Layout::MakeGroup({ pane }), CenteredOverMain(), Title());
            return true;
        };
        dock.RegisterPane(std::move(tree));

        auto& catalog = *m_host.catalog;

        for (auto const& area : catalog.Areas())
        {
            for (auto tab : catalog.TabsOf(area.id))
            {
                m_tabPanes.insert(PaneFor(tab->id));
            }
        }

        for (auto const& area : catalog.Areas())
        {
            for (auto tab : catalog.TabsOf(area.id))
            {
                docking::ui::PaneSpec spec;
                spec.id = PaneFor(tab->id);
                spec.title = tab->title;
                spec.glyph = parts::glyph::Settings;
                std::wstring tabId = tab->id;

                spec.create = [this, tabId]() -> xaml::UIElement
                {
                    auto found = m_host.catalog->FindTab(tabId);

                    if (!found)
                    {
                        return nullptr;
                    }

                    // The app's own content for the tab's pane, when it has one.
                    if (m_host.makePane)
                    {
                        if (auto content = m_host.makePane(*found))
                        {
                            return content;
                        }
                    }

                    auto& page = m_pages[tabId];

                    if (!page)
                    {
                        page = std::make_shared<SettingsPage>(*this, *found);
                    }

                    return page->MakeRoot();
                };

                // A tab opened with nowhere saved goes in the window's tab group.
                spec.defaultPlace = [this](docking::Layout& layout, docking::PaneId const& pane)
                {
                    if (auto group = FindTabGroup(layout); group != docking::NoNode)
                    {
                        return layout.AddTab(pane, group);
                    }

                    // The first tab: beside the tree, which makes the tab group.
                    auto tree = layout.Find(TreePane);
                    return tree && layout.AddTab(pane, tree->group) && layout.Dock(pane, tree->group, docking::Side::Right);
                };
                dock.RegisterPane(std::move(spec));
            }
        }
    }

    bool SettingsWindow::IsOpen() const
    {
        return m_host.dock->Current().Contains(TreePane);
    }

    std::optional<docking::WindowId> SettingsWindow::Window() const
    {
        auto place = m_host.dock->Current().Find(TreePane);
        return place ? std::optional<docking::WindowId>(place->window) : std::nullopt;
    }

    docking::NodeId SettingsWindow::TabGroup() const
    {
        return FindTabGroup(m_host.dock->Current());
    }

    void SettingsWindow::MakeWindow()
    {
        auto& dock = *m_host.dock;
        dock.OpenPane(TreePane);

        // A closed window leaves a "where it was" note for the tree, which can name a pane that's
        // elsewhere now (a pane the app shows for a tab, docked in the main window): the tree would
        // land beside it. The window is always a window of its own when it opens.
        auto place = dock.Current().Find(TreePane);
        auto node = place ? dock.Current().FindNode(place->group) : nullptr;
        auto window = place ? dock.Current().Window(place->window) : nullptr;

        if (!window || window->isMain || !node || node->panes.size() != 1 || dock.Current().Groups(place->window).size() != 1)
        {
            dock.FloatPaneAt(TreePane, CenteredOverMain());
        }

        if (auto id = Window(); id && !dock.Current().Window(*id)->isMain)
        {
            dock.RenameWindow(*id, Title());
        }
    }

    _Use_decl_annotations_
    void SettingsWindow::Open(std::wstring const& tab, std::wstring const& setting, std::wstring const& search)
    {
        auto& dock = *m_host.dock;
        auto& catalog = *m_host.catalog;

        // Opening with nothing given while the window has the keys closes it.
        if (tab.empty() && setting.empty() && search.empty() && IsOpen())
        {
            auto window = Window();
            auto layoutWindow = window ? dock.Current().Window(*window) : nullptr;

            if (layoutWindow && !layoutWindow->isMain && dock.FocusedWindow() == *window)
            {
                dock.CloseFloatingWindow(*window);
                return;
            }
        }

        bool fresh = !IsOpen();

        if (fresh)
        {
            MakeWindow();
        }

        std::wstring tabId = tab;
        std::wstring settingId;

        if (!setting.empty())
        {
            if (auto found = catalog.FindByPath(setting))
            {
                settingId = found->id;
                tabId = found->tab;
            }
        }

        if (!tabId.empty())
        {
            if (auto found = catalog.FindTabByPath(tabId))
            {
                tabId = found->id;
            }
            else
            {
                tabId.clear();
            }
        }

        if (!tabId.empty())
        {
            GoTo(tabId, settingId);
        }
        else
        {
            if (fresh || TabGroup() == docking::NoNode)
            {
                std::wstring area = m_area.empty() ? m_host.firstArea : m_area;

                if (area.empty())
                {
                    auto roots = catalog.Children(L"");

                    if (!roots.empty())
                    {
                        area = roots.front()->id;
                    }
                }

                ShowArea(area);
            }

            dock.FocusPane(TreePane);
        }

        if (!search.empty())
        {
            Later([this, search]
                {
                    ShowSearchBox(!SearchBoxSetting());

                    if (m_search)
                    {
                        m_search.Text(search);
                        m_search.Focus(xaml::FocusState::Programmatic);
                    }
                });
        }
    }

    _Use_decl_annotations_
    void SettingsWindow::ShowArea(std::wstring const& areaId, std::wstring const& tab)
    {
        auto& dock = *m_host.dock;
        auto& catalog = *m_host.catalog;
        auto tabs = catalog.TabsOf(areaId);

        if (tabs.empty())
        {
            // A parent with no tabs of its own shows its first child's.
            auto children = catalog.Children(areaId);

            if (children.empty())
            {
                return;
            }

            return ShowArea(children.front()->id, tab);
        }

        auto window = Window();

        if (!window)
        {
            MakeWindow();
            window = Window();

            if (!window)
            {
                return;
            }
        }

        std::vector<docking::PaneId> wanted;

        for (auto t : tabs)
        {
            wanted.push_back(PaneFor(t->id));
        }

        auto show = tab.empty() ? wanted.front() : PaneFor(tab);
        auto area = catalog.FindArea(areaId);

        // One change: the area's tabs join the tab group (or make it, beside the tree), the other
        // area's tabs leave it, and the tab to show is picked. Tabs torn off elsewhere stay put, and
        // so does any other pane someone docked into the group.
        dock.ChangeLayout([&](docking::Layout& layout)
            {
                auto tree = layout.Find(TreePane);

                if (!tree)
                {
                    return false;
                }

                auto group = FindTabGroup(layout);

                for (auto const& pane : wanted)
                {
                    if (layout.Contains(pane))
                    {
                        continue;
                    }

                    if (group == docking::NoNode)
                    {
                        auto treeGroup = layout.Find(TreePane)->group;
                        layout.AddTab(pane, treeGroup);
                        layout.Dock(pane, treeGroup, docking::Side::Right);

                        size_t index = 0;

                        if (auto split = layout.Parent(layout.Find(TreePane)->group, &index); split && split->children.size() == 2)
                        {
                            layout.SetWeights(split->id, index == 0 ? std::vector<double>{ TreeWeight, TabsWeight } : std::vector<double>{ TabsWeight, TreeWeight });
                        }

                        group = FindTabGroup(layout);
                    }
                    else
                    {
                        layout.AddTab(pane, group);
                    }
                }

                if (group != docking::NoNode)
                {
                    if (auto node = layout.FindNode(group))
                    {
                        auto panes = node->panes;

                        for (auto const& pane : panes)
                        {
                            if (IsTabPane(pane) && std::find(wanted.begin(), wanted.end(), pane) == wanted.end())
                            {
                                layout.Close(pane);
                            }
                        }
                    }
                }

                layout.Activate(show);
                return true;
            }, text::Format(L"AreaLayoutName", { area ? area->title : areaId }));
        m_area = areaId;

        // The tree shows the area picked.
        if (m_tree && !m_selecting)
        {
            FillTree();
        }
    }

    _Use_decl_annotations_
    void SettingsWindow::GoTo(std::wstring const& tab, std::wstring const& setting)
    {
        auto& dock = *m_host.dock;
        auto found = m_host.catalog->FindTab(tab);

        if (!found)
        {
            return;
        }

        auto pane = PaneFor(found->id);

        // A tab torn off somewhere else is shown there; otherwise its area comes into the group.
        if (!dock.Current().Contains(pane) || m_area != found->area)
        {
            if (!dock.Current().Contains(pane) || TabGroup() == docking::NoNode || dock.Current().Find(pane)->group == TabGroup())
            {
                ShowArea(found->area, found->id);
            }
        }

        dock.ActivatePane(pane);
        dock.FocusPane(pane);

        if (!setting.empty())
        {
            std::wstring tabId = found->id;
            Later([this, tabId, setting]
                {
                    if (auto page = m_pages.find(tabId); page != m_pages.end() && page->second)
                    {
                        page->second->Highlight(setting);
                    }
                });
        }
    }

    _Use_decl_annotations_
    void SettingsWindow::RebuildPages(std::wstring const& prefix)
    {
        // After the event that made the change: it may have come from a control on the page.
        Later([this, prefix]
            {
                for (auto& [tab, page] : m_pages)
                {
                    if (page && tab.starts_with(prefix))
                    {
                        page->Rebuild();
                    }
                }
            });
    }

    _Use_decl_annotations_
    void SettingsWindow::SettingChanged(std::wstring const& id)
    {
        for (auto& [tab, page] : m_pages)
        {
            if (page)
            {
                page->SettingChanged(id);
            }
        }

        if (!m_host.searchBoxSetting.empty() && id == m_host.searchBoxSetting)
        {
            // Hiding the box ends the search it held: the search button takes its place.
            if (m_search && !SearchBoxSetting() && !m_searchForOnce && !std::wstring(m_search.Text()).empty())
            {
                m_search.Text(L"");
            }

            UpdateSearchVisibility();
        }

        // A value shown in the search results changed: refresh them once, after this burst of
        // changes, without announcing (only typing announces the count).
        if (m_search && !std::wstring(m_search.Text()).empty() && !m_resultsQueued)
        {
            bool shown = std::any_of(m_found.begin(), m_found.end(), [&id](auto const& r) { return r.setting->id == id; });

            if (shown)
            {
                m_resultsQueued = true;
                Later([this]
                    {
                        m_resultsQueued = false;
                        OnSearchChanged(false);
                    });
            }
        }
    }
}
