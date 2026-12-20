// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// A pane's title and tooltip changed after it was registered (SetPaneTitle, SetPaneTooltip): every
// place that shows them is updated in place, with no rebuild of the windows.

#include "pch.h"
#include "DockManager.h"
#include "DockText.h"
#include "DockControls.h"
#include "DockState.h"
#include "HostWindow.h"

namespace docking::ui
{
    void DockTab::RefreshTitle()
    {
        std::wstring title = manager->PaneTitle(pane);
        winrt::hstring old = text.Text();
        text.Text(title);
        automation::AutomationProperties::SetName(close, text::Format(L"CloseName", { title }));
        auto spec = manager->Pane(pane);
        bool tip = spec && !spec->tooltip.empty();
        controls::ToolTipService::SetToolTip(root, tip ? winrt::box_value(spec->tooltip) : nullptr);

        // A tab on a left or right strip is turned, so its length follows the title.
        if (edge == Side::Left || edge == Side::Right)
        {
            root.Width(std::numeric_limits<double>::quiet_NaN());
            root.Measure(foundation::Size{ std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity() });
            double length = root.DesiredSize().Width;

            if (length < 20)
            {
                length = 44 + 7.0 * title.size();
            }

            root.Width(length);
            Height(length);

            if (auto canvas = Content().try_as<controls::Canvas>())
            {
                canvas.Height(length);
            }
        }

        auto self = get_strong().as<xaml::UIElement>();

        if (auto peer = peers::FrameworkElementAutomationPeer::FromElement(self))
        {
            peer.RaisePropertyChangedEvent(automation::AutomationElementIdentifiers::NameProperty(), winrt::box_value(old), winrt::box_value(title));
        }
    }

    _Use_decl_annotations_
    void DockManager::ShowWindowTitle(DockWindow const& w)
    {
        auto host = Host(w.id);

        if (!host)
        {
            return;
        }

        // A named floating window shows its name alone ("Settings"), on screen and to Windows. So does
        // one named for the panes in it (DockOptions::floatingWindowNames).
        std::wstring const given = w.name.empty() ? m_layout.PaneSetNameFor(w.id, m_options.floatingWindowNames) : w.name;
        std::wstring appTitle = m_mainTitle.empty() ? m_options.appName : m_mainTitle;
        std::wstring title = w.isMain ? appTitle : (given.empty() ? WindowName(w.id) : given);
        std::wstring spoken = w.isMain ? (m_mainSpoken.empty() ? text::Format(L"AppMainWindow", { m_options.appName }) : m_mainSpoken) : (given.empty() ? WindowName(w.id) : given);

        if (w.pinned)
        {
            spoken = text::Format(L"SpokenPinnedOnTop", { spoken });
        }

        if (auto const& filled = FilledPane(w); !filled.empty())
        {
            auto place = m_layout.Find(filled);
            std::wstring what = place ? GroupName(place->group) : PaneTitle(filled);
            if (!w.filled.empty() || given.empty())
            {
                title = w.isMain ? text::Format(L"MainTitleFilled", { appTitle, what }) : what;
            }
            spoken = text::Format(L"SpokenFillsWindow", { spoken, what });
        }

        host->SetTitle(title, spoken);
    }

    _Use_decl_annotations_
    bool DockManager::SetPaneTitle(PaneId const& pane, std::wstring const& title)
    {
        auto it = m_panes.find(pane);

        if (it == m_panes.end())
        {
            return false;
        }

        if (it->second.title == title)
        {
            return true;
        }

        it->second.title = title;
        RefreshPaneTitle(pane);

        auto handlers = m_titleHandlers;

        for (auto const& [token, handler] : handlers)
        {
            CallApp(handler, pane);
        }

        auto registered = m_registeredHandlers;

        for (auto const& [token, handler] : registered)
        {
            CallApp(handler);
        }

        return true;
    }

    _Use_decl_annotations_
    bool DockManager::SetPaneTooltip(PaneId const& pane, std::wstring const& tooltip)
    {
        auto it = m_panes.find(pane);

        if (it == m_panes.end())
        {
            return false;
        }

        it->second.tooltip = tooltip;
        RefreshPaneTitle(pane);
        return true;
    }

    _Use_decl_annotations_
    winrt::event_token DockManager::PaneTitleChanged(std::function<void(PaneId const&)> handler)
    {
        int64_t token = m_nextToken++;
        m_titleHandlers.emplace(token, std::move(handler));
        return winrt::event_token{ token };
    }

    _Use_decl_annotations_
    void DockManager::PaneTitleChanged(winrt::event_token token)
    {
        m_titleHandlers.erase(token.value);
    }

    _Use_decl_annotations_
    void DockManager::RefreshPaneTitle(PaneId const& pane)
    {
        auto place = m_layout.Find(pane);

        if (!place)
        {
            return;
        }

        auto host = Host(place->window);
        auto window = m_layout.Window(place->window);

        if (!host || !window)
        {
            return;
        }

        std::wstring title = PaneTitle(pane);
        auto refreshTabs = [&](DockTabStrip& strip)
        {
            for (auto const& tab : strip.tabs)
            {
                if (tab->pane == pane)
                {
                    tab->RefreshTitle();
                }
            }
        };

        // Its group (docked, or slid out), with the names its buttons and screen readers use.
        if (auto found = host->groups.find(place->group); found != host->groups.end())
        {
            auto& view = *found->second;
            std::wstring group = GroupName(place->group);
            refreshTabs(*view.strip);
            automation::AutomationProperties::SetName(view.menu, text::Format(L"MenuFor", { group }));
            automation::AutomationProperties::SetName(view.close, text::Format(L"CloseName", { group }));

            if (view.edge)
            {
                automation::AutomationProperties::SetName(view.edge, place->collapsed ? text::Format(L"DockBackName", { group }) : text::Format(L"CollapseToEdgeName", { group }));
            }

            if (view.header.Visibility() == xaml::Visibility::Collapsed)
            {
                automation::AutomationProperties::SetName(view.root, title);
            }
        }

        for (auto const& [edge, strip] : host->edgeStrips)
        {
            refreshTabs(*strip);
        }

        if (FilledPane(*window) == pane)
        {
            if (auto node = m_layout.FindNode(place->group); node && node->panes.size() == 1)
            {
                host->SetFilledPane(pane, title);
            }
        }

        ShowWindowTitle(*window);

        if (m_switcher)
        {
            for (auto& item : m_switcher->items)
            {
                if (item.pane == pane && !item.heading)
                {
                    item.text = title;

                    if (item.label)
                    {
                        item.label.Text(title);
                    }
                }
            }
        }
    }
}
