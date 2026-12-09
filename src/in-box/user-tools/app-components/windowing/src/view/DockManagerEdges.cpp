// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Collapsing groups to a window's edge, and sliding a collapsed pane out over the layout. The
// model keeps collapsed groups; Build draws their strips and the slid-out pane.

#include "pch.h"
#include "DockManager.h"
#include "DockText.h"
#include "DockControls.h"
#include "HostWindow.h"
#include "DockState.h"
#include "DockTrace.h"

namespace docking::ui
{
    _Use_decl_annotations_
    bool DockManager::CollapseGroup(NodeId group, std::optional<Side> edge)
    {
        WindowId window = NoWindow;
        auto node = m_layout.FindNode(group, &window);

        if (!node || !node->isGroup || (edge && *edge == Side::Center))
        {
            return false;
        }

        auto already = m_layout.Collapsed(group);
        Side to = edge ? *edge : (already ? already->edge : m_layout.NearestEdge(group));

        if (already && already->edge == to)
        {
            return false;
        }

        // Focus stays in the window, on another docked group.
        PaneId focusAfter;

        for (auto g : m_layout.Groups(window))
        {
            if (g->id != group && g->ActivePane())
            {
                focusAfter = *g->ActivePane();
                break;
            }
        }

        // The slid-out pane slides away when its group moves. With transition hooks it does so only
        // once the change is approved.
        bool hideSlide = false;

        if (auto slid = m_layout.Find(m_slidOut); slid && slid->group == group)
        {
            hideSlide = true;

            if (!Hooked())
            {
                m_slidOut.clear();
            }
        }

        std::wstring name = GroupName(group);
        std::wstring said = to == Side::Left ? text::Format(L"CollapsedToLeftEdge", { name })
            : to == Side::Right ? text::Format(L"CollapsedToRightEdge", { name })
            : to == Side::Top ? text::Format(L"CollapsedToTopEdge", { name })
            : text::Format(L"CollapsedToBottomEdge", { name });
        bool moving = already != nullptr;
        return Change([&](Layout& l)
            {
                Layout copy = l;

                if ((moving && !copy.Expand(group)) || !copy.Collapse(group, to))
                {
                    return false;
                }

                l = std::move(copy);
                return true;
            }, said, focusAfter, hideSlide);
    }

    _Use_decl_annotations_
    bool DockManager::ExpandGroup(NodeId group)
    {
        auto node = m_layout.FindNode(group);

        if (!node || !m_layout.IsCollapsed(group))
        {
            return false;
        }

        bool hideSlide = false;

        if (auto slid = m_layout.Find(m_slidOut); slid && slid->group == group)
        {
            hideSlide = true;

            if (!Hooked())
            {
                m_slidOut.clear();
            }
        }

        PaneId active = node->ActivePane() ? *node->ActivePane() : PaneId{};
        std::wstring name = GroupName(group);
        return Change([&](Layout& l) { return l.Expand(group); }, text::Format(L"GroupDockedBack", { name }), active, hideSlide);
    }

    _Use_decl_annotations_
    bool DockManager::ShowSlideOut(PaneId const& pane)
    {
        auto place = m_layout.Find(pane);

        if (!place || !place->collapsed)
        {
            return false;
        }

        bool shown = SyncChange(DockTransitionKind::SlideOut,
            [&]
            {
                Layout after = m_layout;
                after.Activate(pane);
                return std::pair{ std::move(after), pane };
            },
            [&]
            {
                if (m_slidOut.empty())
                {
                    auto from = m_layout.Find(m_focusedPane);
                    m_slideReturn = from && !from->collapsed ? m_focusedPane : PaneId{};
                }

                m_layout.Activate(pane);
                m_slidOut = pane;
                Trace(L"slide out " + pane);
            });

        if (!shown)
        {
            return false;
        }

        FocusPane(pane);
        Announce(text::Format(L"PaneSlidOut", { PaneTitle(pane) }));
        return true;
    }

    _Use_decl_annotations_
    void DockManager::HideSlideOut(bool restoreFocus)
    {
        if (m_slidOut.empty())
        {
            return;
        }

        PaneId was = m_slidOut;
        bool hidden = SyncChange(DockTransitionKind::SlideOut,
            [&]
            {
                return std::pair{ m_layout, PaneId{} };
            },
            [&]
            {
                m_slidOut.clear();
                Trace(L"slide away " + was);
            });

        // Refused: the pane stays slid out.
        if (!hidden)
        {
            return;
        }

        if (restoreFocus)
        {
            if (!m_slideReturn.empty() && m_layout.Contains(m_slideReturn))
            {
                FocusPane(m_slideReturn);
            }
            else if (auto place = m_layout.Find(was))
            {
                // Nothing docked to go back to: the pane's tab on its strip.
                if (auto host = Host(place->window))
                {
                    for (auto const& [edge, strip] : host->edgeStrips)
                    {
                        for (auto const& tab : strip->tabs)
                        {
                            if (tab->pane == was)
                            {
                                auto opening = OpeningOf(was);
                                host->Window().DispatcherQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weak = tab->get_weak(), opening]
                                    {
                                        if (!opening.Unchanged())
                                        {
                                            return;
                                        }

                                        if (auto t = weak.get())
                                        {
                                            t->Focus(xaml::FocusState::Keyboard);
                                        }
                                    });
                            }
                        }
                    }
                }
            }
        }

        m_slideReturn.clear();
        Announce(text::Format(L"PaneSlidAway", { PaneTitle(was) }));
    }

    _Use_decl_annotations_
    bool DockManager::SetSlideOutSize(NodeId group, double dips)
    {
        WindowId window = NoWindow;

        if (!m_layout.Collapsed(group, &window) || !m_layout.SetCollapsedSize(group, std::max(120.0, dips)))
        {
            return false;
        }

        auto c = m_layout.Collapsed(group);
        auto host = Host(window);
        auto slid = m_layout.Find(m_slidOut);

        if (host && host->slideOut && slid && slid->group == group)
        {
            if (c->edge == Side::Left || c->edge == Side::Right)
            {
                host->slideOut.Width(c->size);
            }
            else
            {
                host->slideOut.Height(c->size);
            }
        }

        if (m_options.layoutChanged)
        {
            CallApp(m_options.layoutChanged);
        }

        return true;
    }

    _Use_decl_annotations_
    void DockManager::OnSlideOutResized(NodeId group, double dips, bool fromPointer)
    {
        if (!m_layout.SetCollapsedSize(group, dips))
        {
            return;
        }

        if (m_options.layoutChanged)
        {
            CallApp(m_options.layoutChanged);
        }

        auto node = m_layout.FindNode(group);

        if (fromPointer && node && node->ActivePane())
        {
            ReportGesture(L"window.setSlideOutSize", { { L"Pane", PaneArg(*node->ActivePane()) }, { L"Size", std::format(L"{:.0f}", dips) } });
        }
        else if (!fromPointer)
        {
            Announce(text::Format(L"SlideOutSizePixels", { std::format(L"{:.0f}", dips) }));
        }
    }

    void DockManager::OnDockAreaPressed()
    {
        bool inside = m_pressInSlide;
        m_pressInSlide = false;

        if (inside || m_slidOut.empty())
        {
            return;
        }

        // A press anywhere else in the window: the pane slides away once this event is over.
        auto opening = OpeningOf(m_slidOut);
        winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().TryEnqueue([this, opening]
            {
                // Not after the manager went, or once that id was retired and opened again.
                if (!opening.alive.lock() || (m_slidOut == opening.pane && !opening.Unchanged()))
                {
                    return;
                }

                Guarded(L"slide away", [&] { HideSlideOut(false); });
            });
    }
}
