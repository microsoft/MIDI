// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Dragging: reordering tabs, tearing a tab or group off into a floating window, and docking a
// floating window by dropping it on a guide.
//
// A tear-off makes the floating window under the pointer at once; a drag that moves a whole
// floating window takes that window. The manager then moves the window with the pointer itself
// (DragTick) until the button comes up, and Esc puts back what the drag moved. A floating window
// dragged by its title bar uses Windows' own move loop instead, with Windows' own Esc: HostWindow
// passes on WM_MOVING and the guides follow the pointer; WM_EXITSIZEMOVE is the drop.

#include "pch.h"
#include "DockManager.h"
#include "DockText.h"
#include "DockControls.h"
#include "DockState.h"
#include "GuideOverlay.h"
#include "HostWindow.h"
#include "DockTrace.h"

namespace docking::ui
{
    namespace
    {
        bool KeyIsDown(_In_ int vk)
        {
            return (GetAsyncKeyState(vk) & 0x8000) != 0;
        }

        BOOL CALLBACK CollectWindow(_In_ HWND hwnd, _In_ LPARAM data)
        {
            reinterpret_cast<std::vector<HWND>*>(data)->push_back(hwnd);
            return TRUE;
        }

        std::wstring Capitalized(_In_ std::wstring text)
        {
            if (!text.empty())
            {
                text[0] = static_cast<wchar_t>(towupper(text[0]));
            }

            return text;
        }
    }

    _Use_decl_annotations_
    void DockManager::OnTabPointerPressed(PaneId const& pane, xaml::UIElement const& tab, input::PointerRoutedEventArgs const& args)
    {
        auto place = m_layout.Find(pane);

        if (!place)
        {
            return;
        }

        // The app refused taking the shown tab's content out: no activation, and no drag.
        if (!ActivatePane(pane))
        {
            m_drag.reset();
            return;
        }

        m_focusedPane = pane;
        RefreshFocusLook();

        auto host = Host(place->window);

        if (!host || !host->groups.contains(place->group))
        {
            return;
        }

        if (m_locked)
        {
            Trace(L"tab pressed while dragging is locked: " + pane);
            m_drag.reset();
            return;
        }

        m_drag = std::make_unique<DragState>();
        m_drag->pane = pane;
        m_drag->opening = OpeningOf(pane);
        m_drag->group = place->group;
        m_drag->source = tab;
        m_drag->scale = host->Scale();
        GetCursorPos(&m_drag->start);
        bool captured = tab.CapturePointer(args.Pointer());
        Trace(std::format(L"tab pressed: {} at {},{} captured={}", pane, m_drag->start.x, m_drag->start.y, captured));

        // The press ends with a release or a lost capture. Without capture it may never hear of
        // its release, so it holds nothing and doesn't drag (OnTabPointerMoved).
        if (captured)
        {
            m_drag->captured = true;
            m_drag->busy = HoldWork();
        }

        auto& view = *host->groups[place->group];
        m_drag->headerRect = host->ScreenRect(view.header);

        if (auto node = m_layout.FindNode(place->group))
        {
            m_drag->panes = node->panes;
        }

        for (auto const& t : view.strip->tabs)
        {
            m_drag->tabRects.push_back(host->ScreenRect(t.as<xaml::FrameworkElement>()));
        }
    }

    _Use_decl_annotations_
    void DockManager::OnHeaderPointerPressed(NodeId group, xaml::UIElement const& header, input::PointerRoutedEventArgs const& args)
    {
        WindowId window = NoWindow;
        auto node = m_layout.FindNode(group, &window);
        auto host = Host(window);

        if (!node || !host)
        {
            return;
        }

        m_focusedPane = *node->ActivePane();
        RefreshFocusLook();

        if (m_locked)
        {
            Trace(L"header pressed while dragging is locked");
            m_drag.reset();
            return;
        }

        m_drag = std::make_unique<DragState>();
        m_drag->pane = *node->ActivePane();
        m_drag->opening = OpeningOf(m_drag->pane);
        m_drag->group = group;
        m_drag->wholeGroup = true;
        m_drag->source = header;
        m_drag->scale = host->Scale();
        GetCursorPos(&m_drag->start);
        bool captured = header.CapturePointer(args.Pointer());
        Trace(std::format(L"header pressed: group {} captured={}", group, captured));

        if (captured)
        {
            m_drag->captured = true;
            m_drag->busy = HoldWork();
        }

        args.Handled(true);
    }

    _Use_decl_annotations_
    void DockManager::OnEdgeTabPointerPressed(PaneId const& pane, xaml::UIElement const& tab, input::PointerRoutedEventArgs const& args)
    {
        auto place = m_layout.Find(pane);
        auto host = place ? Host(place->window) : nullptr;

        if (!host)
        {
            return;
        }

        // A click slides the pane out (OnEdgeTabPointerReleased); a drag tears it off, unless
        // dragging is locked.
        m_drag = std::make_unique<DragState>();
        m_drag->pane = pane;
        m_drag->opening = OpeningOf(pane);
        m_drag->group = place->group;
        m_drag->edge = true;
        m_drag->source = tab;
        m_drag->scale = host->Scale();
        GetCursorPos(&m_drag->start);

        if (!m_locked && tab.CapturePointer(args.Pointer()))
        {
            m_drag->captured = true;
            m_drag->busy = HoldWork();
        }

        Trace(L"edge tab pressed: " + pane);
    }

    _Use_decl_annotations_
    void DockManager::OnEdgeTabPointerReleased(PaneId const& pane)
    {
        if (m_drag && m_drag->phase == DragState::Phase::Moving)
        {
            return;
        }

        bool clicked = m_drag && m_drag->edge && m_drag->pane == pane;
        auto d = std::move(m_drag);

        if (d && d->source)
        {
            d->source.ReleasePointerCaptures();
        }

        // Only the opening that was pressed: not a later registration or opening of the same id.
        if (!clicked || !d->opening.Unchanged())
        {
            return;
        }

        // Busy until it runs, and only for that opening of the pane.
        auto busy = HoldWork();
        auto opening = d->opening;
        winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().TryEnqueue([this, pane, busy, opening]
            {
                if (!opening.Unchanged())
                {
                    return;
                }

                Guarded(L"edge tab click", [&]
                    {
                        if (m_slidOut == pane)
                        {
                            HideSlideOut(false);
                        }
                        else
                        {
                            ShowSlideOut(pane);
                        }
                    });
            });
    }

    _Use_decl_annotations_
    void DockManager::OnTabPointerMoved(input::PointerRoutedEventArgs const&)
    {
        // Only a captured press drags: it holds work (so no pane is retired) until its release or
        // lost capture. An uncaptured press may never hear of its release, so it never drags.
        if (!m_drag || m_drag->phase == DragState::Phase::Moving || !m_drag->source || !m_drag->captured || (m_drag->edge && m_locked))
        {
            return;
        }

        auto& d = *m_drag;
        POINT cursor{};
        GetCursorPos(&cursor);
        double threshold = 6 * d.scale;

        if (d.phase == DragState::Phase::Pressed && std::abs(cursor.x - d.start.x) < threshold && std::abs(cursor.y - d.start.y) < threshold)
        {
            return;
        }

        // The pressed pane was closed and opened again since the press (by a command, say): the
        // drag ends, and nothing moves.
        if (!d.opening.Unchanged())
        {
            Trace(L"the pressed pane changed: drag ended");
            EndPress();
            return;
        }

        auto host = Host(m_layout.Find(d.pane) ? m_layout.Find(d.pane)->window : NoWindow);
        GroupView* view = !d.edge && host && host->groups.contains(d.group) && host->groups[d.group]->header.Visibility() == xaml::Visibility::Visible ? host->groups[d.group].get() : nullptr;

        if (!d.wholeGroup && view)
        {
            Rect band = d.headerRect;
            int32_t padX = static_cast<int32_t>(30 * d.scale);
            int32_t padY = static_cast<int32_t>(14 * d.scale);
            band = Rect{ band.x - padX, band.y - padY, band.width + padX * 2, band.height + padY * 2 };

            if (band.Contains(cursor.x, cursor.y))
            {
                // The insert point is measured against the group's tabs at the press, so a change to
                // them since (a pane closed or opened by a command, say) ends the reorder here.
                auto node = m_layout.FindNode(d.group);

                if (!node || node->panes != d.panes || view->strip->tabs.size() != d.tabRects.size())
                {
                    Trace(L"tabs changed while reordering: drag ended");
                    EndPress();
                    return;
                }

                if (d.phase != DragState::Phase::Reordering)
                {
                    Trace(L"reordering tabs");
                }

                d.phase = DragState::Phase::Reordering;
                int count = static_cast<int>(d.tabRects.size());
                int insert = count;

                for (int i = 0; i < count; i++)
                {
                    if (cursor.x < d.tabRects[static_cast<size_t>(i)].x + d.tabRects[static_cast<size_t>(i)].width / 2)
                    {
                        insert = i;
                        break;
                    }
                }

                d.insertIndex = count > 1 ? insert : -1;

                for (int i = 0; i < count; i++)
                {
                    bool before = d.insertIndex == i && i < count;
                    bool after = d.insertIndex == count && i == count - 1;
                    view->strip->tabs[static_cast<size_t>(i)]->SetInsertMark(before, after);
                }

                return;
            }

            for (auto const& t : view->strip->tabs)
            {
                t->SetInsertMark(false, false);
            }
        }

        // Tear off once this pointer event is over: making windows and changing the layout in
        // the middle of WinUI's input handling isn't safe. The step belongs to this press: the
        // press's work token lives only while m_drag holds it, so a later press never matches.
        Trace(std::format(L"tear off {} at {},{}", d.wholeGroup ? L"group" : d.pane.c_str(), cursor.x, cursor.y));
        d.phase = DragState::Phase::Moving;
        bool wholeGroup = d.wholeGroup;
        std::weak_ptr<WorkToken> press = d.busy;
        auto busy = HoldWork();
        winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().TryEnqueue([this, wholeGroup, press, busy]
            {
                Guarded(L"tear off", [&]
                    {
                        auto pressed = press.lock();

                        if (!pressed || !m_drag || m_drag->busy != pressed || m_drag->window != NoWindow)
                        {
                            return;
                        }

                        if (!m_drag->opening.Unchanged())
                        {
                            Trace(L"the pressed pane changed: tear-off canceled");
                            EndPress();
                            return;
                        }

                        BeginTearOff(wholeGroup);
                    });
            });
    }

    _Use_decl_annotations_
    void DockManager::OnTabPointerReleased(input::PointerRoutedEventArgs const&)
    {
        if (!m_drag || m_drag->phase == DragState::Phase::Moving)
        {
            return;
        }

        auto d = std::move(m_drag);

        if (d->source)
        {
            d->source.ReleasePointerCaptures();
        }

        if (d->phase != DragState::Phase::Reordering || d->insertIndex < 0)
        {
            return;
        }

        // The marks are on the group the press measured.
        WindowId pressedWindow = NoWindow;

        if (m_layout.FindNode(d->group, &pressedWindow))
        {
            if (auto host = Host(pressedWindow); host && host->groups.contains(d->group))
            {
                for (auto const& t : host->groups[d->group]->strip->tabs)
                {
                    t->SetInsertMark(false, false);
                }
            }
        }

        // Only the pressed opening of the pane moves, and only among the group's tabs at the press,
        // which the insert point was measured against.
        auto place = m_layout.Find(d->pane);
        auto node = place ? m_layout.FindNode(place->group) : nullptr;

        if (!place || !d->opening.Unchanged() || place->group != d->group || !node || node->panes != d->panes)
        {
            Trace(L"tabs changed while reordering: nothing moved");
            return;
        }

        size_t from = place->index;
        size_t to = static_cast<size_t>(d->insertIndex) > from ? static_cast<size_t>(d->insertIndex) - 1 : static_cast<size_t>(d->insertIndex);

        if (to != from)
        {
            PaneId pane = d->pane;
            int delta = static_cast<int>(to) - static_cast<int>(from);
            Trace(std::format(L"reorder {} by {}", pane, delta));
            auto busy = HoldWork();
            auto opening = d->opening;
            winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().TryEnqueue([this, pane, delta, busy, opening]
                {
                    if (!opening.Unchanged())
                    {
                        return;
                    }

                    Guarded(L"reorder", [&]
                        {
                            if (MoveTab(pane, delta))
                            {
                                auto now = m_layout.Find(pane);
                                ReportGesture(L"window.moveTab", { { L"Pane", PaneArg(pane) }, { L"To", std::to_wstring(now ? now->index + 1 : 0) } });
                            }
                        });
                });
        }
    }

    _Use_decl_annotations_
    void DockManager::BeginTearOff(bool wholeGroup)
    {
        auto& d = *m_drag;

        if (d.source)
        {
            d.source.ReleasePointerCaptures();
            d.source = nullptr;
        }

        auto place = m_layout.Find(d.pane);

        if (!place)
        {
            m_drag.reset();
            return;
        }

        WindowId from = place->window;
        auto host = Host(from);
        double scale = host->Scale();
        auto const selection = wholeGroup ? m_layout.FindNode(d.group)->panes : std::vector<PaneId>{ d.pane };
        Rect groupRect = MovingBounds(selection);
        if (groupRect.Empty()) { groupRect = Rect{ 0, 0, 520, 380 }; }
        int width = std::clamp(groupRect.width, static_cast<int>(320 * scale), static_cast<int>(900 * scale));
        int height = std::clamp(groupRect.height + static_cast<int>(32 * scale), static_cast<int>(240 * scale), static_cast<int>(700 * scale));
        POINT cursor{};
        GetCursorPos(&cursor);
        POINT grab{ static_cast<LONG>(90 * scale), static_cast<LONG>(16 * scale) };

        bool const alone = m_layout.DragMovesWholeWindow(d.pane, wholeGroup);
        WindowId moving = from;

        if (!alone)
        {
            // At the size the pane last floated at, or the size it recommends; the pointer holds it.
            PaneId key = d.pane;
            if (auto const* node = wholeGroup ? m_layout.FindNode(d.group) : nullptr; node && node->ActivePane())
            {
                key = *node->ActivePane();
            }
            Placement placement = FloatPlacement(FloatSourcesFor(key), NewFloatPlacement(cursor, width, height, grab), Monitors(), true);
            // The pointer holds the window 90 epx along its title bar, so it's never so small that the
            // pointer is off it. A long, narrow size a pane recommends (a toolbar) stays long and narrow.
            placement.bounds.width = std::max(placement.bounds.width, static_cast<int32_t>(2 * grab.x));
            placement.bounds.height = std::max(placement.bounds.height, static_cast<int32_t>(2 * m_sizes.titleBarHeight * scale));
            Layout before = Snapshot();
            Layout layout = before;
            moving = wholeGroup ? layout.FloatGroup(d.group, placement) : layout.Float(d.pane, placement);

            if (moving == NoWindow)
            {
                m_drag.reset();
                return;
            }

            auto history = m_history;
            history.Push(before);
            try
            {
                if (!CommitLayout(std::move(layout), std::move(history), false, DockTransitionKind::Drag))
                {
                    m_drag.reset();
                    return;
                }
            }
            catch (...)
            {
                m_drag.reset();
                throw;
            }
            d.tornOff = true;
            RefreshFocusLook();
        }

        d.phase = DragState::Phase::Moving;
        d.window = moving;
        auto movingHost = Host(moving);
        Trace(std::format(L"torn off into window {} (new window: {})", moving, d.tornOff));

        if (!movingHost)
        {
            m_drag.reset();
            return;
        }

        HWND hwnd = movingHost->Hwnd();

        // A floating window the drag moves whole goes back here if Esc ends the drag (EndDrag).
        // Without it, Esc couldn't undo the move, so the window doesn't move.
        if (!d.tornOff)
        {
            RECT before{};

            if (!LOG_IF_WIN32_BOOL_FALSE(GetWindowRect(hwnd, &before)))
            {
                Trace(std::format(L"window {} not moved: where it was is unknown", moving));
                m_drag.reset();
                return;
            }

            d.putBack = Rect{ before.left, before.top, before.right - before.left, before.bottom - before.top };
        }

        movingHost->Show(true);

        // Move the torn-off window with the pointer until the button comes up. WinUI's pointer
        // input doesn't go through the thread's message queue, so Windows' own move loop
        // (SC_MOVE or a title bar mouse-down) thinks the button is already up and waits for a
        // click instead; checking the pointer on a short timer doesn't depend on that.
        // The window snaps under the pointer, which holds it by the title bar near its top left,
        // so the pointer is always in the same place on a torn-off window.
        POINT at{};
        GetCursorPos(&at);
        double hostScale = movingHost->Scale();
        d.grab = POINT{ static_cast<LONG>(110 * hostScale), static_cast<LONG>(16 * hostScale) };
        SetWindowPos(hwnd, nullptr, at.x - d.grab.x, at.y - d.grab.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        d.polled = true;
        MeasureDragTargets(moving);

        if (!m_dragTimer)
        {
            m_dragTimer = movingHost->Window().DispatcherQueue().CreateTimer();
            m_dragTimer.Interval(std::chrono::milliseconds(10));
            m_dragTimer.Tick([this](auto&&, auto&&) { Guarded(L"drag tick", [&] { DragTick(); }); });
        }

        Trace(std::format(L"following the pointer with window {}", moving));
        m_dragTimer.Start();
    }

    void DockManager::DragTick()
    {
        if (!m_drag || !m_drag->polled)
        {
            m_dragTimer.Stop();
            return;
        }

        auto& d = *m_drag;
        WindowId window = d.window;
        auto host = Host(window);
        bool down = KeyIsDown(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON);
        bool escape = d.escapePressed || KeyIsDown(VK_ESCAPE);

        if (!host || !down || escape)
        {
            m_dragTimer.Stop();
            Trace(std::format(L"pointer drag of window {} ended: button down={} escape={}", window, down, escape));
            EndDrag(window, escape);
            return;
        }

        POINT cursor{};
        GetCursorPos(&cursor);
        SetWindowPos(host->Hwnd(), nullptr, cursor.x - d.grab.x, cursor.y - d.grab.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

        if (!m_locked)
        {
            // Measure again every 100 ms: right after a tear-off the windows haven't been laid out,
            // so the panes measure as nothing, and windows can move during the drag.
            if (d.ticks++ % 10 == 0)
            {
                MeasureDragTargets(window);
            }

            UpdateDragTargets(cursor);
        }
    }

    _Use_decl_annotations_
    void DockManager::OnWindowMoveSizeStart(WindowId)
    {
    }

    _Use_decl_annotations_
    void DockManager::OnWindowMoving(WindowId window)
    {
        auto w = m_layout.Window(window);

        if (!w || w->isMain || m_locked || (m_drag && m_drag->polled))
        {
            return;
        }

        if (!m_drag || m_drag->window != window)
        {
            Trace(std::format(L"window {} moving: starting a dock drag", window));
            m_drag = std::make_unique<DragState>();
            m_drag->phase = DragState::Phase::Moving;
            m_drag->window = window;

            // Windows' move loop ends with OnWindowMoveSizeEnd.
            m_drag->busy = HoldWork();
            MeasureDragTargets(window);
        }

        POINT cursor{};
        GetCursorPos(&cursor);
        UpdateDragTargets(cursor);
    }

    _Use_decl_annotations_
    void DockManager::MeasureDragTargets(WindowId window)
    {
        m_drag->targets.clear();
        std::vector<HWND> order;
        EnumWindows(CollectWindow, reinterpret_cast<LPARAM>(&order));

        for (HWND hwnd : order)
        {
            auto host = HostForHwnd(hwnd);

            if (!host || host->Id() == window || !IsWindowVisible(hwnd) || IsIconic(hwnd))
            {
                continue;
            }

            // A window that one pane fills takes no drops until its other panes are back.
            if (auto lw = m_layout.Window(host->Id()); lw && !lw->filled.empty())
            {
                continue;
            }

            DragTarget t;
            t.window = host->Id();
            t.hwnd = hwnd;
            RECT r{};
            GetWindowRect(hwnd, &r);
            t.windowRect = Rect{ r.left, r.top, r.right - r.left, r.bottom - r.top };
            t.dockArea = host->ScreenRect(host->DockArea());
            t.scale = host->Scale();
            auto target = m_layout.Window(t.window);
            t.empty = !target || !target->root;

            for (auto const& [gid, view] : host->groups)
            {
                t.groups.emplace_back(gid, host->ScreenRect(view->root));
            }

            m_drag->targets.push_back(std::move(t));
        }
    }

    _Use_decl_annotations_
    void DockManager::UpdateDragTargets(POINT cursor)
    {
        auto& d = *m_drag;
        d.hot.reset();
        d.hotWindow = NoWindow;
        d.hotGroup = NoNode;

        // Ctrl moves a window with no guides, as in Visual Studio.
        if (KeyIsDown(VK_CONTROL))
        {
            m_overlay->Hide();
            return;
        }

        DragTarget const* target = nullptr;

        for (auto const& t : d.targets)
        {
            if (t.hwnd && t.windowRect.Contains(cursor.x, cursor.y))
            {
                target = &t;
                break;
            }
        }

        if (!target)
        {
            m_overlay->Hide();
            return;
        }

        OverlayScene scene;
        scene.area = target->windowRect;
        scene.scale = target->scale;
        scene.edgeGuides = EdgeGuides(target->dockArea, target->scale);
        NodeId groupUnder = NoNode;
        Rect groupRect;

        for (auto const& [gid, rect] : target->groups)
        {
            if (rect.Contains(cursor.x, cursor.y))
            {
                groupUnder = gid;
                groupRect = rect;
                break;
            }
        }

        if (groupUnder != NoNode)
        {
            scene.groupGuides = GroupGuides(groupRect, target->scale);
            scene.diamond = DiamondBounds(groupRect, target->scale);
        }

        std::vector<Guide> all = scene.groupGuides;
        all.insert(all.end(), scene.edgeGuides.begin(), scene.edgeGuides.end());

        if (auto hit = HitGuide(all, cursor.x, cursor.y))
        {
            d.hot = hit;
            d.hotWindow = target->window;
            d.hotGroup = hit->kind == GuideKind::Group ? groupUnder : NoNode;
            scene.hot = hit;

            if (hit->kind == GuideKind::Group)
            {
                scene.preview = PreviewRect(groupRect, hit->side, PreviewFraction(GuideKind::Group));
            }
            else
            {
                scene.preview = target->empty ? target->dockArea : PreviewRect(target->dockArea, hit->side, PreviewFraction(GuideKind::Edge));
            }
        }

        bool dark = true;

        if (auto main = Host(m_layout.MainWindow()->id))
        {
            dark = main->Root().as<xaml::FrameworkElement>().ActualTheme() == xaml::ElementTheme::Dark;
        }

        m_overlay->Show(scene, CurrentGuideColors(dark));
    }

    _Use_decl_annotations_
    void DockManager::OnWindowMoveSizeEnd(WindowId window)
    {
        // HostWindow::moving is clear now; a ready callback can run once nothing else is busy.
        auto idle = wil::scope_exit([this] { NoteMaybeIdle(); });
        EndDrag(window);
    }

    _Use_decl_annotations_
    void DockManager::EndDrag(WindowId window, std::optional<bool> canceled)
    {
        m_overlay->Hide();
        auto host = Host(window);

        if (!m_drag || m_drag->window != window)
        {
            // A resize, or a move with no docking (the main window).
            if (host)
            {
                m_layout.SetPlacement(window, NormalPlacement(window, *host));
            }

            return;
        }

        auto d = std::move(m_drag);

        if (!host)
        {
            return;
        }

        RECT now{};
        GetWindowRect(host->Hwnd(), &now);
        POINT cursor{};
        GetCursorPos(&cursor);
        bool sameRect = EqualRect(&now, &host->moveStartRect) != FALSE;
        bool cursorMoved = std::abs(cursor.x - host->moveStartCursor.x) + std::abs(cursor.y - host->moveStartCursor.y) > 8;
        auto queue = host->Window().DispatcherQueue();
        Trace(std::format(L"drop window {}: hot guide={} same place={} pointer moved={}", window, d->hot.has_value(), sameRect, cursorMoved));

        // Esc puts back what the drag moved: a torn-off pane, or a floating window the drag moved
        // whole. Windows' move loop says so by putting the window back where it started; the
        // pointer drag says so directly.
        DragEnd const end = HowDragEnds({ .movedByManager = canceled.has_value(), .escape = canceled.value_or(false),
            .tornOff = d->tornOff, .backWhereItStarted = sameRect, .pointerMoved = cursorMoved });

        if (end != DragEnd::Drop)
        {
            if (end == DragEnd::PutTornOffBack)
            {
                PaneId pane = d->pane;
                bool group = d->wholeGroup;
                auto busy = HoldWork();
                auto opening = d->opening;
                queue.TryEnqueue([this, pane, window, group, busy, opening]
                    {
                        Guarded(L"cancel tear-off", [&]
                            {
                                auto history = m_history;
                                if (auto previous = history.Undo(Snapshot()))
                                {
                                    // The torn-off window never came to rest, so it isn't where its
                                    // panes last floated: they keep what they remembered before.
                                    auto const remembered = previous->lastFloating;
                                    auto const torn = m_layout.Panes(window);

                                    // Refused: the torn-off window stays where it is.
                                    if (!CommitLayout(std::move(*previous), std::move(history), false, DockTransitionKind::Drag))
                                    {
                                        KeepFloating(window, true, group, pane);
                                        return;
                                    }

                                    for (auto const& p : torn)
                                    {
                                        if (auto it = remembered.find(p); it != remembered.end())
                                        {
                                            m_layout.lastFloating[p] = it->second;
                                        }
                                        else
                                        {
                                            m_layout.lastFloating.erase(p);
                                        }
                                    }

                                    // Only the pressed opening, not a later one of the same id.
                                    if (opening.Unchanged())
                                    {
                                        FocusPane(pane);
                                        Announce(text::Format(L"MoveCanceledBack", { PaneTitle(pane) }));
                                    }
                                }
                            });
                    });
            }
            else if (end == DragEnd::PutWindowBack)
            {
                // The drag changed nothing in the layout, so there's nothing to undo or save: the
                // window goes back where it was, and the layout records where it is. BeginTearOff
                // doesn't move a window without its place to go back to.
                bool const back = d->putBack && host->PutBack(*d->putBack);
                Trace(std::format(L"window {} {}", window, back ? L"put back where it was" : L"not put back"));
                m_layout.SetPlacement(window, NormalPlacement(window, *host));

                // Only once it's back, and only the pressed opening, not a later one of the same id.
                if (back && d->opening.Unchanged())
                {
                    Announce(text::Format(L"MoveCanceledBack", { PaneTitle(d->pane) }));
                }
            }

            return;
        }

        if (!d->hot)
        {
            KeepFloating(window, d->tornOff, d->wholeGroup, d->pane);
            return;
        }

        Guide hot = *d->hot;
        WindowId targetWindow = d->hotWindow;
        NodeId targetGroup = d->hotGroup;
        bool tornOff = d->tornOff;
        bool wholeGroup = d->wholeGroup;
        PaneId draggedPane = d->pane;

        // Dock after the move loop has fully ended; docking closes this window.
        queue.TryEnqueue([=, this, busy = HoldWork()]
            {
                // Where the dragged window rested before this drag, kept before Snapshot reads the
                // drop: that's where its panes last floated. A torn-off window never rested.
                std::optional<Placement> resting;
                if (auto const* w = m_layout.Window(window); w && !tornOff && !w->placement.bounds.Empty())
                {
                    resting = w->placement;
                }

                Layout before = Snapshot();
                auto groups = m_layout.Groups(window);
                PaneId focus = !groups.empty() && groups.front()->ActivePane() ? *groups.front()->ActivePane() : PaneId{};
                std::wstring what;

                for (auto const& p : m_layout.Panes(window))
                {
                    what = what.empty() ? PaneTitle(p) : text::Format(L"NameList", { what, PaneTitle(p) });
                }

                std::wstring where;
                bool done = false;
                auto targetNode = m_layout.FindNode(targetGroup);
                std::wstring targetArg = targetNode && targetNode->ActivePane() ? PaneArg(*targetNode->ActivePane()) : std::wstring{};
                std::wstring windowArg = WindowArg(targetWindow);
                std::wstring movedArg = PaneArg(tornOff ? draggedPane : focus);
                Layout after = m_layout;

                if (hot.kind == GuideKind::Group)
                {
                    where = WhereBeside(hot.side, GroupName(targetGroup), WindowName(targetWindow));
                    done = after.DockWindowInto(window, targetGroup, hot.side);
                }
                else
                {
                    where = WhereAlongEdge(hot.side, WindowName(targetWindow));
                    done = after.DockWindowToEdge(window, targetWindow, hot.side);
                }

                if (!done)
                {
                    return;
                }

                if (resting)
                {
                    for (auto const& p : before.Panes(window))
                    {
                        if (auto now = after.Find(p); !now || now->window != window)
                        {
                            after.lastFloating[p] = *resting;
                        }
                    }
                }

                bool docked = SyncChange(DockTransitionKind::Drag,
                    [&]
                    {
                        return std::pair{ after, SlidOutAfter(after, m_slidOut) };
                    },
                    [&]
                    {
                        if (!tornOff)
                        {
                            m_history.Push(before);
                        }

                        m_layout = std::move(after);
                    });

                // Refused: the dragged window stays where it was dropped.
                if (!docked)
                {
                    KeepFloating(window, tornOff, wholeGroup, draggedPane);
                    return;
                }

                if (!focus.empty())
                {
                    FocusPane(focus);
                }

                Announce(Capitalized(text::Format(L"DockedWhere", { what, where })));

                // One line in the history, as the command that does the same: a torn-off pane or
                // group docks as itself; an existing floating window docks as the window.
                static wchar_t const* const sideWords[] = { L"Left", L"Above", L"Right", L"Below", L"Tab" };
                static wchar_t const* const edgeWords[] = { L"Left", L"Top", L"Right", L"Bottom", L"Bottom" };
                std::wstring sideArg = sideWords[static_cast<int>(hot.side)];
                std::wstring edgeArg = edgeWords[static_cast<int>(hot.side)];

                if (hot.kind == GuideKind::Group)
                {
                    wchar_t const* id = tornOff ? (wholeGroup ? L"window.dockGroup" : L"window.dock") : L"window.dockWindow";
                    ReportGesture(id, { { L"Pane", movedArg }, { L"Target", targetArg }, { L"Side", sideArg } });
                }
                else
                {
                    wchar_t const* id = tornOff ? (wholeGroup ? L"window.dockGroupToEdge" : L"window.dockToEdge") : L"window.dockWindowToEdge";
                    ReportGesture(id, { { L"Pane", movedArg }, { L"Window", windowArg }, { L"Edge", edgeArg } });
                }

                if (m_options.layoutChanged)
                {
                    CallApp(m_options.layoutChanged);
                }
            });
    }

    _Use_decl_annotations_
    void DockManager::KeepFloating(WindowId window, bool tornOff, bool wholeGroup, PaneId const& pane)
    {
        auto host = Host(window);

        if (!host)
        {
            return;
        }

        auto placement = NormalPlacement(window, *host);
        m_layout.SetPlacement(window, placement);

        if (tornOff)
        {
            auto const& b = placement.bounds;
            ReportGesture(wholeGroup ? L"window.floatGroup" : L"window.float", {
                { L"Pane", PaneArg(pane) },
                { L"At", std::format(L"{},{}", b.x, b.y) },
                { L"Size", std::format(L"{},{}", b.width, b.height) } });

            if (m_options.layoutChanged)
            {
                CallApp(m_options.layoutChanged);
            }
        }
    }

    void DockManager::CancelDrag()
    {
        if (m_dragTimer)
        {
            m_dragTimer.Stop();
        }

        m_overlay->Hide();
        m_drag.reset();
    }

    void DockManager::EndPress()
    {
        // Out of m_drag first: releasing the capture calls OnTabPointerReleased again.
        auto ended = std::move(m_drag);

        if (!ended)
        {
            return;
        }

        WindowId window = NoWindow;

        if (m_layout.FindNode(ended->group, &window))
        {
            if (auto host = Host(window); host && host->groups.contains(ended->group))
            {
                for (auto const& t : host->groups[ended->group]->strip->tabs)
                {
                    t->SetInsertMark(false, false);
                }
            }
        }

        if (ended->source)
        {
            ended->source.ReleasePointerCaptures();
        }
    }
}
