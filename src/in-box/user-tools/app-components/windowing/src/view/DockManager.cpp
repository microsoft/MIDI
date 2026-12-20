// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The docking view's manager: panes, windows, operations, focus, and announcements.
// Building controls is in DockManagerBuild.cpp, dragging in DockManagerDrag.cpp, and the
// keyboard (commands, menus, keyboard move, switcher) in DockManagerKeys.cpp.

#include "pch.h"
#include "DockManager.h"
#include "DockText.h"
#include "DockControls.h"
#include "GuideOverlay.h"
#include "HostWindow.h"
#include "DockState.h"
#include "DockTrace.h"

namespace docking::ui
{
    _Use_decl_annotations_
    DockManager::DockManager(DockOptions options) :
        m_options(std::move(options))
    {
        if (m_options.mainContentHost && !m_options.mainWindow)
        {
            throw winrt::hresult_invalid_argument();
        }
        SetResourceErrorReporter(m_options.reportError ? std::function<void(std::wstring const&)>(
            [this, alive = std::weak_ptr<bool>(m_alive), report = m_options.reportError](std::wstring const& text)
            {
                // Counted as a call into the app while this manager is there, on its thread.
                if (alive.lock() && m_queue && m_queue.HasThreadAccess())
                {
                    CallApp(report, text);
                    return;
                }

                report(text);
            }) : nullptr);
        InstallDockResources();
        m_locked = m_options.lockDragging;
        m_overlay = std::make_unique<GuideOverlay>();
        m_transitions.OnSuppressedError([] { LOG_CAUGHT_EXCEPTION(); });
        m_queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        RegisterCommands();
    }

    DockManager::~DockManager()
    {
        // Queued steps and work tokens check this first.
        m_alive.reset();

        try
        {
            if (m_dragTimer) m_dragTimer.Stop();
        }
        CATCH_LOG();
        m_drag.reset();
        m_keyMove.reset();
        m_switcher.reset();
        m_overlay.reset();
        m_hosts.clear();
    }

    // -------------------------------------------------------------------- panes

    _Use_decl_annotations_
    void DockManager::RegisterPane(PaneSpec spec)
    {
        PaneId id = spec.id;

        // Replacing it would give the content the app retired a working registration again.
        if (m_registrations.Withdrawn(id))
        {
            throw winrt::hresult_illegal_state_change(L"A pane being retired can't be registered again until RetirePane finishes.");
        }

        m_registrations.Register(id);

        if (!m_panes.contains(id))
        {
            m_paneOrder.push_back(id);
        }

        m_panes[id] = std::move(spec);

        for (auto const& [token, handler] : m_registeredHandlers)
        {
            CallApp(handler);
        }
    }

    _Use_decl_annotations_
    PaneSpec const* DockManager::Pane(PaneId const& id) const
    {
        auto it = m_panes.find(id);
        return it == m_panes.end() ? nullptr : &it->second;
    }

    std::vector<PaneSpec const*> DockManager::Panes() const
    {
        std::vector<PaneSpec const*> out;

        for (auto const& id : m_paneOrder)
        {
            out.push_back(&m_panes.at(id));
        }

        return out;
    }

    _Use_decl_annotations_
    xaml::UIElement DockManager::ContentFor(PaneId const& pane)
    {
        // Withdrawn while a commit opened it: neither its cached content nor new content goes in.
        if (m_registrations.Withheld(pane))
        {
            return nullptr;
        }

        auto it = m_content.find(pane);

        if (it != m_content.end())
        {
            return it->second;
        }

        // The app has finished with a withdrawn pane, so its content isn't made again.
        if (m_registrations.Withdrawn(pane))
        {
            return nullptr;
        }

        xaml::UIElement content{ nullptr };
        auto spec = Pane(pane);

        // Held to the end: the factory is app code, and the rest goes on using the manager.
        auto appCall = CallingApp();

        if (spec && spec->create)
        {
            auto calling = HoldWork();
            content = spec->create();
        }

        if (m_registrations.Withheld(pane))
        {
            return nullptr;
        }

        if (!content)
        {
            controls::TextBlock text;
            text.Text(PaneTitle(pane));
            text.Margin(xaml::ThicknessHelper::FromUniformLength(12));
            content = text;
        }

        content = WrapPaneContent(pane, content);
        m_content.insert_or_assign(pane, content);
        return content;
    }

    void DockManager::DetachAllContent() noexcept
    {
        for (auto& [id, host] : m_hosts)
        {
            for (auto& [gid, view] : host->groups)
            {
                try
                {
                    view->body.Child(nullptr);
                }
                CATCH_LOG();
            }
        }
    }

    // -------------------------------------------------------------------- names

    _Use_decl_annotations_
    std::wstring DockManager::PaneTitle(PaneId const& pane) const
    {
        auto spec = Pane(pane);
        return spec && !spec->title.empty() ? spec->title : pane;
    }

    _Use_decl_annotations_
    std::wstring DockManager::GroupName(NodeId group) const
    {
        auto node = m_layout.FindNode(group);

        if (!node || !node->isGroup)
        {
            return {};
        }

        std::wstring name;

        for (auto const& p : node->panes)
        {
            name = name.empty() ? PaneTitle(p) : text::Format(L"NameList", { name, PaneTitle(p) });
        }

        return name;
    }

    _Use_decl_annotations_
    std::wstring DockManager::WindowName(WindowId window) const
    {
        auto w = m_layout.Window(window);

        if (!w)
        {
            return {};
        }

        if (w->isMain)
        {
            return text::Get(L"MainWindowName");
        }

        if (!w->name.empty())
        {
            return text::Format(L"NamedWindow", { w->name });
        }

        if (auto given = m_layout.PaneSetNameFor(window, m_options.floatingWindowNames); !given.empty())
        {
            return text::Format(L"NamedWindow", { given });
        }

        std::wstring name;

        for (auto g : m_layout.Groups(window))
        {
            if (auto p = g->ActivePane())
            {
                name = name.empty() ? PaneTitle(*p) : text::Format(L"NameList", { name, PaneTitle(*p) });
            }
        }

        return text::Format(L"NamedWindow", { name });
    }

    // -------------------------------------------------------------------- windows

    _Use_decl_annotations_
    HostWindow* DockManager::Host(WindowId window) const
    {
        auto it = m_hosts.find(window);
        return it == m_hosts.end() ? nullptr : it->second.get();
    }

    _Use_decl_annotations_
    HostWindow* DockManager::HostForHwnd(HWND hwnd) const
    {
        for (auto const& [id, host] : m_hosts)
        {
            if (host->Hwnd() == hwnd)
            {
                return host.get();
            }
        }

        return nullptr;
    }

    xaml::Window DockManager::MainWindow() const
    {
        auto host = Host(m_layout.MainWindow()->id);
        return host ? host->Window() : nullptr;
    }

    HWND DockManager::MainHwnd() const
    {
        auto host = Host(m_layout.MainWindow()->id);
        return host ? host->Hwnd() : nullptr;
    }

    _Use_decl_annotations_
    void DockManager::SetMainTitle(std::wstring const& title, std::wstring const& accessibleName)
    {
        m_mainTitle = title;
        m_mainSpoken = accessibleName;
        auto main = m_layout.MainWindow();
        auto host = main ? Host(main->id) : nullptr;

        // A main window a pane fills keeps its pane's name after the title; the next sync puts that back.
        if (host && main->filled.empty())
        {
            std::wstring spoken = m_mainSpoken.empty() ? text::Format(L"AppMainWindow", { m_options.appName }) : m_mainSpoken;
            host->SetTitle(m_mainTitle.empty() ? m_options.appName : m_mainTitle, main->pinned ? text::Format(L"SpokenPinnedOnTop", { spoken }) : spoken);
        }
    }

    void DockManager::CloseMain()
    {
        m_closeMain = true;
        auto failed = wil::scope_exit([this] { m_closeMain = false; });

        // As a close from the system (WM_CLOSE), so it goes through the window's Closing like any other close and the app's
        // mainWindowClosing runs: Window.Close doesn't raise AppWindow.Closing.
        if (auto hwnd = MainHwnd(); hwnd && PostMessageW(hwnd, WM_CLOSE, 0, 0))
        {
            failed.release();
            return;
        }

        auto main = m_layout.MainWindow();
        if (auto host = main ? Host(main->id) : nullptr)
        {
            host->CloseApprovedMain();
            failed.release();
        }
    }

    bool DockManager::MainMayClose()
    {
        return m_closeMain || !m_options.mainWindowMayClose || CallApp(m_options.mainWindowMayClose);
    }

    std::vector<MonitorInfo> DockManager::Monitors() const
    {
        return EnumerateMonitors();
    }

    WindowId DockManager::FocusedWindow() const
    {
        if (auto place = m_layout.Find(m_focusedPane))
        {
            return place->window;
        }

        HWND foreground = GetForegroundWindow();

        if (auto host = HostForHwnd(foreground))
        {
            return host->Id();
        }

        return m_layout.MainWindow()->id;
    }

    DockManager::HostWindows DockManager::PrepareWindows()
    {
        HostWindows added;

        for (auto const& w : m_layout.Windows())
        {
            if (m_hosts.contains(w->id))
            {
                continue;
            }

            xaml::UIElement titleContent{ nullptr };
            xaml::UIElement trailingContent{ nullptr };

            // The title content and the host appearance attacher are app code.
            auto calling = CallingApp();

            if (w->isMain && m_options.mainTitleContent)
            {
                titleContent = m_options.mainTitleContent();
            }
            else if (!w->isMain && m_options.floatingTitleContent)
            {
                titleContent = m_options.floatingTitleContent(*w);
            }
            if (w->isMain && m_options.mainTitleTrailingContent)
            {
                trailingContent = m_options.mainTitleTrailingContent();
            }

            auto host = std::make_unique<HostWindow>(this, w->id, w->isMain, titleContent,
                w->isMain ? m_options.mainWindow : nullptr, w->isMain ? m_options.mainContentHost : nullptr,
                m_options.attachHostAppearance, w->isMain && m_options.mainTitleNamePlate, trailingContent);
            Placement placement = w->placement;

            if (placement.bounds.Empty())
            {
                auto monitors = EnumerateMonitors();
                HWND main = MainHwnd();
                if (!main)
                {
                    if (auto staged = added.find(m_layout.MainWindow()->id); staged != added.end())
                    {
                        main = staged->second->Hwnd();
                    }
                }
                MonitorInfo monitor = main ? MonitorForWindow(main) : (monitors.empty() ? MonitorInfo{} : monitors.front());

                for (auto const& m : monitors)
                {
                    if (!main && m.primary)
                    {
                        monitor = m;
                    }
                }

                double scale = monitor.dpi / 96.0;
                int width = static_cast<int>((w->isMain ? MainWindowWidth : m_options.floatWidth) * scale);
                int height = static_cast<int>((w->isMain ? MainWindowHeight : m_options.floatHeight) * scale);
                Rect work = monitor.work.Empty() ? Rect{ 0, 0, 1920, 1080 } : monitor.work;
                width = std::min(width, work.width);
                height = std::min(height, work.height);
                placement.bounds = Rect{ work.x + (work.width - width) / 2, work.y + (work.height - height) / 2, width, height };
                m_layout.SetPlacement(w->id, placement);
            }

            host->Place(placement);
            added.emplace(w->id, std::move(host));
        }

        return added;
    }

    _Use_decl_annotations_
    void DockManager::PrepareMoveUnits(Layout& layout) const
    {
        std::map<PaneId, std::set<PaneId>> definitions;
        for (auto const& [id, spec] : m_panes)
        {
            if (!spec.moveUnitMembers.empty())
            {
                auto& eligible = definitions[id];
                for (auto const& pane : spec.moveUnitMembers)
                {
                    if (m_panes.contains(pane)) { eligible.insert(pane); }
                }
            }
        }
        layout.ConfigureMoveUnits(definitions);
    }

    _Use_decl_annotations_
    bool DockManager::CommitLayout(Layout layout, LayoutHistory history, bool placeExisting, DockTransitionKind kind, bool hideSlide)
    {
        if (m_syncing || m_transitions.Running())
        {
            throw winrt::hresult_error(E_ILLEGAL_METHOD_CALL);
        }

        // Where panes floated is kept through every commit (undo, redo, a layout), and a pane that
        // leaves a floating window remembers it.
        layout.RememberFloating(m_layout);

        // A withdrawn pane that isn't open stays closed whatever the layout says (an undo step, a
        // saved layout). One withdrawn while this commit runs is withheld instead (RetirePane).
        m_registrations.StripWithdrawn(layout, m_layout);
        PrepareMoveUnits(layout);
        m_inFlight = m_registrations.Stage(m_layout, layout);
        m_syncing = true;
        auto finished = wil::scope_exit([this]
            {
                m_syncing = false;
                m_inFlight.clear();
                NoteMaybeIdle();
            });
        HostWindows added;

        // Start's first build has nothing in place to keep, so it can't be refused.
        bool canRefuse = kind != DockTransitionKind::Start || !m_hosts.empty();

        return m_transitions.Run(m_options.mayTransition, m_options.transitionFinished,
            [&]
            {
                DockTransition transition;
                transition.kind = kind;
                transition.before = m_layout;
                transition.after = layout;
                transition.slidOutBefore = m_slidOut;
                transition.slidOutAfter = hideSlide ? PaneId{} : SlidOutAfter(layout, m_slidOut);
                DescribeHosts(transition, placeExisting);
                return transition;
            },
            [&]
            {
                Layout before = std::move(m_layout);
                m_layout = std::move(layout);
                auto rollback = wil::scope_exit([this, &before]
                    {
                        m_layout = std::move(before);
                    });
                added = PrepareWindows();
                m_history = std::move(history);
                rollback.release();

                // The openings are current from here: the commit can't roll back now.
                m_registrations.Publish(m_inFlight);

                if (hideSlide)
                {
                    m_slidOut.clear();
                }
            },
            [&]
            {
                // From here, hosts and content change to match the committed layout. A later view
                // failure must not restore only the old model and leave it paired with the new hosts.
                SyncWindows(std::move(added), placeExisting);
            },
            canRefuse);
    }

    _Use_decl_annotations_
    void DockManager::Sync(bool placeExisting)
    {
        if (m_syncing)
        {
            return;
        }

        m_syncing = true;
        auto finished = wil::scope_exit([this]
            {
                m_syncing = false;
                NoteMaybeIdle();
            });
        SyncWindows(PrepareWindows(), placeExisting);
    }

    _Use_decl_annotations_
    bool DockManager::SyncChange(DockTransitionKind kind, std::function<std::pair<Layout, PaneId>()> const& proposed, std::function<void()> const& commit)
    {
        if (!Hooked())
        {
            if (commit)
            {
                commit();
            }

            Sync();
            return true;
        }

        if (m_syncing || m_transitions.Running())
        {
            return false;
        }

        m_syncing = true;
        auto finished = wil::scope_exit([this]
            {
                m_syncing = false;
                NoteMaybeIdle();
            });
        return m_transitions.Run(m_options.mayTransition, m_options.transitionFinished,
            [&]
            {
                DockTransition transition;
                transition.kind = kind;
                transition.before = m_layout;
                transition.slidOutBefore = m_slidOut;

                if (proposed)
                {
                    std::tie(transition.after, transition.slidOutAfter) = proposed();
                }
                else
                {
                    transition.after = m_layout;
                    transition.slidOutAfter = SlidOutAfter(m_layout, m_slidOut);
                }

                DescribeHosts(transition, false);
                return transition;
            },
            commit,
            [&]
            {
                SyncWindows(PrepareWindows(), false);
            });
    }

    _Use_decl_annotations_
    void DockManager::DescribeHosts(DockTransition& transition, bool placeExisting) const
    {
        std::vector<WindowId> hosts;

        for (auto const& [id, host] : m_hosts)
        {
            hosts.push_back(id);
        }

        DescribeDockTransition(transition, hosts, [this](PaneId const& pane)
            {
                auto content = m_content.find(pane);
                return content != m_content.end() && content->second && media::VisualTreeHelper::GetParent(content->second) != nullptr;
            }, placeExisting);
    }

    _Use_decl_annotations_
    Placement DockManager::NormalPlacement(WindowId window, HostWindow const& host)
    {
        Placement measured = host.CurrentPlacement();

        if (m_options.normalPlacement)
        {
            auto calling = HoldWork();

            if (auto normal = m_options.normalPlacement(window, measured))
            {
                return *normal;
            }
        }

        return measured;
    }

    _Use_decl_annotations_
    void DockManager::SyncWindows(HostWindows added, bool placeExisting)
    {
        m_hosts.merge(added);
        DetachAllContent();

        for (auto it = m_hosts.begin(); it != m_hosts.end();)
        {
            if (!m_layout.Window(it->first))
            {
                // Destruction disconnects and closes owned windows without throwing.
                it = m_hosts.erase(it);
            }
            else
            {
                ++it;
            }
        }

        if (auto slid = m_layout.Find(m_slidOut); !slid || !slid->collapsed)
        {
            m_slidOut.clear();
        }

        for (auto const& w : m_layout.Windows())
        {
            auto host = Host(w->id);
            if (placeExisting && !w->placement.bounds.Empty())
            {
                host->Place(w->placement);
            }
            Build(*host);
            host->SetPinned(w->pinned);
            host->SetLocked(m_locked);
            host->HookChildWindows();
            ShowWindowTitle(*w);


            if (!host->IsVisible() && !host->hiddenWithMain)
            {
                host->Show(!w->isMain && m_started);
            }
        }

        RefreshFocusLook();
    }

    _Use_decl_annotations_
    void DockManager::Start(Layout layout)
    {
        std::vector<PaneId> known(m_paneOrder.begin(), m_paneOrder.end());
        layout.Reconcile(known);

        for (auto const& w : layout.Windows())
        {
            if (!w->placement.bounds.Empty())
            {
                layout.SetPlacement(w->id, FitToMonitors(w->placement, EnumerateMonitors()));
            }
        }

        if (!CommitLayout(std::move(layout), LayoutHistory{}, false, DockTransitionKind::Start))
        {
            return;
        }

        m_started = true;

        if (auto main = Host(m_layout.MainWindow()->id))
        {
            main->Show(true);
        }

        auto panes = m_layout.Panes(m_layout.MainWindow()->id);

        if (!panes.empty())
        {
            auto groups = m_layout.Groups(m_layout.MainWindow()->id);
            FocusPane(*groups.front()->ActivePane(), false);
        }
    }

    Layout DockManager::Snapshot()
    {
        for (auto const& [id, host] : m_hosts)
        {
            if (host->Hwnd())
            {
                m_layout.SetPlacement(id, NormalPlacement(id, *host));
            }
        }

        if (m_options.outside)
        {
            m_layout.outside.clear();

            for (auto const& info : m_options.outside->List())
            {
                OutsideWindow ow;
                ow.id = info.id;
                ow.pinned = info.pinned;
                ow.open = info.visible;

                if (auto p = m_options.outside->GetPlacement(info.id))
                {
                    ow.placement = *p;
                }

                m_layout.outside.push_back(std::move(ow));
            }
        }

        return m_layout;
    }

    _Use_decl_annotations_
    std::vector<std::wstring> DockManager::ApplyLayout(Layout layout)
    {
        std::vector<std::wstring> moved;
        auto monitors = EnumerateMonitors();
        std::vector<PaneId> known(m_paneOrder.begin(), m_paneOrder.end());
        layout.Reconcile(known);

        for (auto const& w : layout.Windows())
        {
            if (w->placement.bounds.Empty())
            {
                continue;
            }

            bool wasMoved = false;
            layout.SetPlacement(w->id, FitToMonitors(w->placement, monitors, &wasMoved));

            if (wasMoved)
            {
                auto const given = w->name.empty() ? layout.PaneSetNameFor(w->id, m_options.floatingWindowNames) : w->name;
                moved.push_back(w->isMain ? text::Get(L"MovedMainWindow") : (given.empty() ? text::Get(L"MovedFloatingWindow") : text::Format(L"MovedNamedWindow", { given })));
            }
        }

        auto history = m_history;
        history.Push(Snapshot());
        std::wstring layoutName = layout.name;

        if (!CommitLayout(std::move(layout), std::move(history), true, DockTransitionKind::Apply))
        {
            return {};
        }

        if (m_options.outside)
        {
            for (auto const& ow : m_layout.outside)
            {
                if (!ow.placement.bounds.Empty())
                {
                    bool wasMoved = false;
                    m_options.outside->SetPlacement(ow.id, FitToMonitors(ow.placement, monitors, &wasMoved));
                }

                m_options.outside->SetPinned(ow.id, ow.pinned);
                m_options.outside->SetVisible(ow.id, ow.open);
            }
        }

        auto groups = m_layout.Groups(m_layout.MainWindow()->id);

        if (!groups.empty())
        {
            FocusPane(*groups.front()->ActivePane());
        }

        Announce(layoutName.empty() ? text::Get(L"LayoutReset") : text::Format(L"LayoutNamed", { layoutName }));
        return moved;
    }

    // -------------------------------------------------------------------- changes

    _Use_decl_annotations_
    bool DockManager::Change(std::function<bool(Layout&)> const& op, std::wstring const& announce, PaneId const& focusAfter, bool hideSlide)
    {
        Layout before = Snapshot();
        Layout layout = before;
        bool changed = false;
        PrepareMoveUnits(layout);

        {
            auto calling = HoldWork();
            changed = op(layout);
        }

        if (!changed)
        {
            return false;
        }

        auto history = m_history;
        history.Push(before);

        if (!CommitLayout(std::move(layout), std::move(history), false, DockTransitionKind::Change, hideSlide))
        {
            return false;
        }

        if (!focusAfter.empty() && m_layout.Contains(focusAfter))
        {
            FocusPane(focusAfter);
        }

        if (!announce.empty())
        {
            Announce(announce);
        }

        if (m_options.layoutChanged)
        {
            CallApp(m_options.layoutChanged);
        }

        return true;
    }

    _Use_decl_annotations_
    bool DockManager::OpenPane(PaneId const& pane)
    {
        if (m_layout.Contains(pane))
        {
            FocusPane(pane);
            return true;
        }

        auto spec = Pane(pane);

        // Being retired: it never opens again.
        if (!spec || m_registrations.Withdrawn(pane))
        {
            return false;
        }

        auto fallback = spec->defaultPlace;
        bool const preferDefaultPlace = spec->preferDefaultPlace;
        return Change([&](Layout& l) { auto calling = CallingApp(); return l.Open(pane, fallback, preferDefaultPlace); }, text::Format(L"PaneOpened", { PaneTitle(pane) }), pane);
    }

    _Use_decl_annotations_
    bool DockManager::ClosePane(PaneId const& pane)
    {
        auto spec = Pane(pane);

        if (spec && !spec->canClose)
        {
            Announce(text::Format(L"PaneCantBeClosed", { PaneTitle(pane) }));
            return false;
        }

        auto place = m_layout.Find(pane);
        PaneId next;

        if (place)
        {
            auto group = m_layout.FindNode(place->group);

            if (group->panes.size() > 1)
            {
                next = group->panes[place->index > 0 ? place->index - 1 : 1];
            }
        }

        bool done = CloseChange({ pane }, [&](Layout& l) { return l.Close(pane); }, text::Format(L"NameClosed", { PaneTitle(pane) }), next);

        if (done && next.empty())
        {
            auto groups = m_layout.Groups(FocusedWindow());

            if (!groups.empty())
            {
                FocusPane(*groups.front()->ActivePane());
            }
        }

        return done;
    }

    _Use_decl_annotations_
    bool DockManager::CloseChange(std::vector<PaneId> const& closing, std::function<bool(Layout&)> const& close, std::wstring const& closed, PaneId const& focusAfter)
    {
        // Copies: the app could register a pane again and replace its spec. A failure counts as a
        // refusal, so the close still happens.
        std::vector<std::pair<PaneId, ReturnOffer>> offers;

        for (auto const& pane : closing)
        {
            if (auto spec = Pane(pane); spec && spec->returnOnClose)
            {
                offers.emplace_back(pane, [this, returnOnClose = spec->returnOnClose](Layout& l, PaneId const& p)
                    {
                        try
                        {
                            auto calling = CallingApp();
                            return returnOnClose(l, p);
                        }
                        catch (...)
                        {
                            LOG_CAUGHT_EXCEPTION();
                            Trace(std::format(L"{} stays closed: putting it back failed (0x{:08X})", p, static_cast<uint32_t>(wil::ResultFromCaughtException())));
                            return false;
                        }
                    });
            }
        }

        if (offers.empty())
        {
            return Change(close, closed, focusAfter);
        }

        size_t closedCount = 0;
        std::vector<PaneId> back;
        bool done = Change([&](Layout& l)
            {
                if (!close(l))
                {
                    return false;
                }

                closedCount = static_cast<size_t>(std::count_if(closing.begin(), closing.end(), [&](auto const& p) { return !l.Contains(p); }));
                back = ReturnClosedPanes(l, offers);
                return true;
            }, {}, focusAfter);

        if (!done)
        {
            return false;
        }

        // Where the panes that went back are now, by window. When all of them went back, that's all
        // there is to say.
        std::map<WindowId, std::wstring> names;

        for (auto const& pane : back)
        {
            if (auto place = m_layout.Find(pane))
            {
                auto& list = names[place->window];
                list = list.empty() ? PaneTitle(pane) : text::Format(L"NameList", { list, PaneTitle(pane) });
            }
        }

        std::wstring words = !back.empty() && back.size() == closedCount ? std::wstring{} : closed;

        for (auto const& [window, list] : names)
        {
            auto went = text::Format(L"NameWentBack", { list, WindowName(window) });
            words = words.empty() ? went : text::Format(L"AnnouncementList", { words, went });
        }

        if (!words.empty())
        {
            Announce(words);
        }

        return true;
    }

    _Use_decl_annotations_
    bool DockManager::CloseOtherTabs(PaneId const& pane)
    {
        auto place = m_layout.Find(pane);

        if (!place)
        {
            return false;
        }

        std::vector<PaneId> others;

        for (auto const& p : m_layout.FindNode(place->group)->panes)
        {
            auto spec = Pane(p);

            if (p != pane && (!spec || spec->canClose))
            {
                others.push_back(p);
            }
        }

        return CloseChange(others, [&](Layout& l)
            {
                bool any = false;

                for (auto const& p : others)
                {
                    any = l.Close(p) || any;
                }

                return any;
            }, text::Get(L"OtherTabsClosed"), pane);
    }

    _Use_decl_annotations_
    Placement DockManager::NewFloatPlacement(POINT cursor, int width, int height, POINT grabOffset) const
    {
        Placement p;
        p.bounds = Rect{ cursor.x - grabOffset.x, cursor.y - grabOffset.y, width, height };
        HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        GetMonitorInfoW(monitor, &info);
        UINT dpiX = 96;
        UINT dpiY = 96;
        GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
        p.monitor = info.szDevice;
        p.monitorRect = Rect{ info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top };
        p.dpi = dpiX;
        return p;
    }

    _Use_decl_annotations_
    Rect DockManager::MovingBounds(std::vector<PaneId> const& selection) const
    {
        Rect bounds;
        for (auto const& pane : m_layout.MovingPanes(selection))
        {
            auto place = m_layout.Find(pane);
            auto host = place ? Host(place->window) : nullptr;
            if (!host || place->collapsed || !host->groups.contains(place->group)) { continue; }
            auto const rect = host->ScreenRect(host->groups.at(place->group)->root);
            if (bounds.Empty()) { bounds = rect; }
            else
            {
                int32_t const right = std::max(bounds.Right(), rect.Right());
                int32_t const bottom = std::max(bounds.Bottom(), rect.Bottom());
                bounds.x = std::min(bounds.x, rect.x);
                bounds.y = std::min(bounds.y, rect.y);
                bounds.width = right - bounds.x;
                bounds.height = bottom - bounds.y;
            }
        }
        return bounds;
    }

    _Use_decl_annotations_
    FloatSources DockManager::FloatSourcesFor(PaneId const& pane)
    {
        FloatSources sources;

        if (auto it = m_layout.lastFloating.find(pane); it != m_layout.lastFloating.end())
        {
            sources.remembered = it->second;
        }

        // A remembered window comes first (FloatPlacement), so the pane isn't asked.
        if (!Pane(pane) || (sources.remembered && !sources.remembered->bounds.Empty()))
        {
            return sources;
        }

        auto const [width, height] = RecommendedSizeFor(pane, true);
        sources.recommendedWidth = width;
        sources.recommendedHeight = height;
        return sources;
    }

    _Use_decl_annotations_
    std::pair<int32_t, int32_t> DockManager::RecommendedSizeFor(PaneId const& pane, bool allowDocked)
    {
        auto spec = Pane(pane);

        if (!spec)
        {
            return { 0, 0 };
        }

        // Copies: the call below could register the pane again and replace its spec.
        FloatRequest request;
        request.width = spec->floatWidth;
        request.height = spec->floatHeight;
        bool const docked = allowDocked && spec->floatAtDockedSize;
        auto const content = spec->floatContentSize;

        if (content)
        {
            try
            {
                if (auto const size = CallApp(content))
                {
                    request.contentWidth = size->Width;
                    request.contentHeight = size->Height;
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                Trace(std::format(L"{}'s content size for floating failed (0x{:08X}); it floats at its other sizes", pane, static_cast<uint32_t>(wil::ResultFromCaughtException())));
            }
        }

        // The frame is measured on the window the pane is in now; a new floating window has the same.
        FloatChrome chrome;
        chrome.titleBar = m_sizes.titleBarHeight;
        chrome.gap = m_appearance.paneSpacing;
        chrome.leastWidth = m_options.floatWidth;
        chrome.leastHeight = m_options.floatHeight;
        auto const place = m_layout.Find(pane);
        auto const host = place ? Host(place->window) : nullptr;
        double const scale = host && host->Scale() > 0 ? host->Scale() : 1.0;

        if (auto const window = host ? host->AppWindow() : nullptr)
        {
            chrome.frameWidth = std::max(0, window.Size().Width - window.ClientSize().Width) / scale;
            chrome.frameHeight = std::max(0, window.Size().Height - window.ClientSize().Height) / scale;
        }

        if (docked && place && !place->collapsed)
        {
            if (auto const bounds = MovingBounds({ pane }); !bounds.Empty())
            {
                request.dockedWidth = bounds.width / scale;
                request.dockedHeight = bounds.height / scale;
            }
        }

        return RecommendedFloatSize(request, chrome);
    }

    _Use_decl_annotations_
    bool DockManager::FloatPane(PaneId const& pane)
    {
        auto place = m_layout.Find(pane);

        if (!place)
        {
            return false;
        }

        // Near where the pane was, offset a little so it's clearly a new window.
        auto host = Host(place->window);
        POINT at{ 200, 200 };
        double scale = host ? host->Scale() : 1.0;
        auto const moving = m_layout.MovingPanes({ pane });
        if (moving.size() > 1 && !m_layout.Window(place->window)->isMain &&
            moving.size() == m_layout.Panes(place->window).size())
        {
            FocusPane(pane);
            return true;
        }

        auto const bounds = MovingBounds({ pane });
        if (!bounds.Empty())
        {
            at = POINT{ bounds.x + static_cast<LONG>(40 * scale), bounds.y + static_cast<LONG>(40 * scale) };
        }

        int const width = moving.size() > 1 && !bounds.Empty() ? bounds.width : static_cast<int>(m_options.floatWidth * scale);
        int const height = moving.size() > 1 && !bounds.Empty() ? bounds.height + static_cast<int>(32 * scale) : static_cast<int>(m_options.floatHeight * scale);
        auto placement = NewFloatPlacement(at, width, height, POINT{ 0, 0 });

        // A new window goes back where the pane last floated, or starts at the size it recommends.
        // A pane alone in its floating window keeps that window.
        if (m_layout.Window(place->window)->isMain || moving.size() != m_layout.Panes(place->window).size())
        {
            placement = FloatPlacement(FloatSourcesFor(pane), placement, Monitors());
        }

        return Change([&](Layout& l) { return l.Float(pane, placement) != NoWindow; }, text::Format(L"PaneInOwnWindow", { PaneTitle(pane) }), pane);
    }

    _Use_decl_annotations_
    bool DockManager::MovePaneToNewWindow(PaneId const& pane)
    {
        return FloatPane(pane);
    }

    _Use_decl_annotations_
    bool DockManager::FloatGroup(NodeId group)
    {
        WindowId window = NoWindow;
        auto node = m_layout.FindNode(group, &window);

        if (!node || !node->isGroup)
        {
            return false;
        }

        auto host = Host(window);
        double scale = host ? host->Scale() : 1.0;
        POINT at{ 200, 200 };

        if (host && host->groups.contains(group))
        {
            auto r = host->ScreenRect(host->groups[group]->root);
            at = POINT{ r.x + static_cast<LONG>(40 * scale), r.y + static_cast<LONG>(40 * scale) };
        }

        PaneId active = *node->ActivePane();
        std::wstring name = GroupName(group);
        auto placement = NewFloatPlacement(at, static_cast<int>(m_options.floatWidth * scale), static_cast<int>(m_options.floatHeight * scale), POINT{ 0, 0 });

        // A new window goes back where its showing pane last floated, or starts at the size that
        // pane recommends. A group that's a floating window's whole tree keeps that window.
        if (auto w = m_layout.Window(window); w && (w->isMain || w->root.get() != node))
        {
            placement = FloatPlacement(FloatSourcesFor(active), placement, Monitors());
        }

        return Change([&](Layout& l) { return l.FloatGroup(group, placement) != NoWindow; }, text::Format(L"GroupInOwnWindow", { name }), active);
    }

    _Use_decl_annotations_
    bool DockManager::DockPane(PaneId const& pane, NodeId targetGroup, Side side)
    {
        WindowId window = NoWindow;
        m_layout.FindNode(targetGroup, &window);
        std::wstring words = text::Format(L"MovedWhere", { PaneTitle(pane), WhereBeside(side, GroupName(targetGroup), WindowName(window)) });
        return Change([&](Layout& l) { return l.Dock(pane, targetGroup, side); }, words, pane);
    }

    _Use_decl_annotations_
    bool DockManager::OpenBesideNow(PaneId const& pane, PaneId const& target, Side side, double share)
    {
        // Being retired: it can move while it's open, but it never opens again.
        if (m_registrations.Withdrawn(pane) && !m_layout.Contains(pane))
        {
            return false;
        }

        auto spec = Pane(pane);
        auto there = pane == target ? std::optional<PanePlace>{} : m_layout.Find(target);

        if (!spec || !there)
        {
            return OpenPane(pane);
        }

        auto place = m_layout.Find(pane);
        Side shown = there->collapsed ? Side::Center : side;

        if (place && place->group == there->group && shown == Side::Center)
        {
            FocusPane(pane);
            return true;
        }

        std::wstring where = WhereBeside(shown, GroupName(there->group), WindowName(there->window));
        std::wstring words = place ? text::Format(L"MovedWhere", { PaneTitle(pane), where }) : text::Format(L"OpenedWhere", { PaneTitle(pane), where });
        auto fallback = spec->defaultPlace;
        return Change([&](Layout& l) { auto calling = CallingApp(); return l.OpenBeside(pane, target, side, share, fallback); }, words, pane);
    }

    _Use_decl_annotations_
    bool DockManager::DockGroup(NodeId group, NodeId targetGroup, Side side)
    {
        WindowId window = NoWindow;
        m_layout.FindNode(targetGroup, &window);
        auto node = m_layout.FindNode(group);
        PaneId active = node && node->ActivePane() ? *node->ActivePane() : PaneId{};
        std::wstring words = text::Format(L"MovedWhere", { GroupName(group), WhereBeside(side, GroupName(targetGroup), WindowName(window)) });
        return Change([&](Layout& l) { return l.DockGroup(group, targetGroup, side); }, words, active);
    }

    _Use_decl_annotations_
    bool DockManager::DockPaneToEdge(PaneId const& pane, WindowId window, Side side)
    {
        std::wstring words = text::Format(L"MovedWhere", { PaneTitle(pane), WhereAlongEdge(side, WindowName(window)) });
        return Change([&](Layout& l) { return l.DockToEdge(pane, window, side); }, words, pane);
    }

    _Use_decl_annotations_
    bool DockManager::DockGroupToEdge(NodeId group, WindowId window, Side side)
    {
        auto node = m_layout.FindNode(group);
        PaneId active = node && node->ActivePane() ? *node->ActivePane() : PaneId{};
        std::wstring words = text::Format(L"MovedWhere", { GroupName(group), WhereAlongEdge(side, WindowName(window)) });
        return Change([&](Layout& l) { return l.DockGroupToEdge(group, window, side); }, words, active);
    }

    _Use_decl_annotations_
    bool DockManager::AutoFillSingleTab(DockWindow const& window) const
    {
        if (!m_options.fillSingleFloatingTab || !window.HasSingleFloatingTab()) { return false; }
        auto spec = Pane(window.root->panes.front());
        return spec && !spec->headerless;
    }

    _Use_decl_annotations_
    PaneId const& DockManager::FilledPane(DockWindow const& window) const
    {
        return m_layout.FilledPane(window, AutoFillSingleTab(window));
    }

    _Use_decl_annotations_
    bool DockManager::ToggleFill(PaneId const& pane)
    {
        auto place = m_layout.Find(pane);

        if (!place)
        {
            return false;
        }

        auto window = m_layout.Window(place->window);

        bool const autoFill = AutoFillSingleTab(*window);
        if (!FilledPane(*window).empty())
        {
            return Change([&](Layout& l) { return l.Unfill(place->window, autoFill); }, text::Get(L"LayoutRestored"), pane);
        }

        return Change([&](Layout& l) { return l.Fill(pane, autoFill); }, text::Format(L"PaneFillsWindow", { PaneTitle(pane) }), pane);
    }

    _Use_decl_annotations_
    bool DockManager::TogglePinned(WindowId window)
    {
        auto w = m_layout.Window(window);

        if (!w)
        {
            return false;
        }

        bool pinned = !w->pinned;
        std::wstring name = w->isMain ? m_options.appName : WindowName(window);
        return Change([&](Layout& l) { return l.SetPinned(window, pinned); }, pinned ? text::Format(L"WindowPinnedOnTop", { name }) : text::Format(L"WindowNoLongerPinned", { name }));
    }

    _Use_decl_annotations_
    void DockManager::SetDraggingLocked(bool locked)
    {
        if (locked == m_locked)
        {
            return;
        }

        m_locked = locked;
        m_drag.reset();
        m_overlay->Hide();

        for (auto& [id, host] : m_hosts)
        {
            host->SetLocked(locked);
        }

        Announce(locked ? text::Get(L"DraggingLocked") : text::Get(L"DraggingUnlocked"));

        if (m_options.lockChanged)
        {
            CallApp(m_options.lockChanged, locked);
        }
    }

    _Use_decl_annotations_
    bool DockManager::ActivatePane(PaneId const& pane)
    {
        auto place = m_layout.Find(pane);

        if (!place)
        {
            return false;
        }

        auto host = Host(place->window);
        bool shows = host && host->groups.contains(place->group);

        // A collapsed pane shows by sliding out.
        if (place->collapsed && !shows)
        {
            return ShowSlideOut(pane);
        }

        auto show = [&](bool attach)
            {
                auto& view = *host->groups[place->group];
                auto node = m_layout.FindNode(place->group);

                for (size_t i = 0; i < view.strip->tabs.size(); i++)
                {
                    view.strip->tabs[i]->SetSelected(i == node->active);
                }

                if (attach)
                {
                    view.body.Child(nullptr);
                    auto content = ContentFor(pane);

                    // None for a pane being retired (RetirePane): the body stays empty.
                    if (content)
                    {
                        if (auto parent = media::VisualTreeHelper::GetParent(content).try_as<controls::Border>())
                        {
                            parent.Child(nullptr);
                        }
                    }

                    view.body.Child(content);
                }

                view.tabScroller.UpdateLayout();
                view.strip->tabs[node->active]->StartBringIntoView();
            };

        // With transition hooks, content already in its group stays put, and a tab change that takes
        // content out is asked about first.
        bool attach = shows;

        if (shows && Hooked())
        {
            // What the body would hold after the change: nothing for a withheld pane, or for a
            // withdrawn one with no content made.
            auto content = m_content.find(pane);
            bool none = m_registrations.Withheld(pane) || (content == m_content.end() && m_registrations.Withdrawn(pane));
            auto body = host->groups[place->group]->body.Child();

            if (none)
            {
                attach = body != nullptr;
            }
            else
            {
                attach = content == m_content.end() || body != content->second;
            }
        }

        if (attach && Hooked())
        {
            auto idle = wil::scope_exit([this] { NoteMaybeIdle(); });
            bool approved = m_transitions.Run(m_options.mayTransition, m_options.transitionFinished,
                [&]
                {
                    DockTransition transition;
                    transition.kind = DockTransitionKind::Activate;
                    transition.before = m_layout;
                    transition.after = m_layout;
                    transition.after.Activate(pane);
                    transition.slidOutBefore = m_slidOut;
                    transition.slidOutAfter = m_slidOut;
                    DescribeHosts(transition, false);
                    return transition;
                },
                [&] { m_layout.Activate(pane); },
                [&] { show(true); });

            if (!approved)
            {
                return false;
            }
        }
        else
        {
            m_layout.Activate(pane);

            if (shows)
            {
                show(attach);
            }
        }

        NotePaneUsed(pane);
        return true;
    }

    _Use_decl_annotations_
    bool DockManager::MoveTab(PaneId const& pane, int delta)
    {
        auto place = m_layout.Find(pane);

        if (!place)
        {
            return false;
        }

        auto node = m_layout.FindNode(place->group);
        int to = static_cast<int>(place->index) + delta;

        if (to < 0 || to >= static_cast<int>(node->panes.size()))
        {
            return false;
        }

        NodeId group = place->group;
        size_t from = place->index;
        return Change([&](Layout& l) { return l.Reorder(group, from, static_cast<size_t>(to)); },
            text::Format(L"TabPosition", { PaneTitle(pane), std::to_wstring(to + 1), std::to_wstring(node->panes.size()) }), pane);
    }

    bool DockManager::Undo()
    {
        auto history = m_history;
        auto previous = history.Undo(Snapshot());

        if (!previous)
        {
            return false;
        }

        if (!CommitLayout(std::move(*previous), std::move(history), true, DockTransitionKind::Undo))
        {
            return false;
        }

        Announce(text::Get(L"LayoutChangeUndone"));
        return true;
    }

    bool DockManager::Redo()
    {
        auto history = m_history;
        auto next = history.Redo(Snapshot());

        if (!next)
        {
            return false;
        }

        if (!CommitLayout(std::move(*next), std::move(history), false, DockTransitionKind::Redo))
        {
            return false;
        }

        Announce(text::Get(L"LayoutChangeRedone"));
        return true;
    }

    bool DockManager::ResetWindowPlacements()
    {
        if (!m_started || m_closeMain || m_syncing || m_transitions.Running() || m_drag || m_keyMove ||
            std::ranges::any_of(m_hosts, [](auto const& entry) { return entry.second->moving || entry.second->closing; }))
        {
            return false;
        }

        auto const monitors = EnumerateMonitors();
        Placement const main = ResetPlacement(monitors, MainWindowWidth, MainWindowHeight);
        int32_t const step = std::max(16, static_cast<int32_t>(std::lround(m_sizes.titleBarHeight)));

        // The sizes come first, from copies: a pane's floatContentSize is app code, so it isn't called
        // while the layout and its history change.
        std::map<PaneId, std::pair<int32_t, int32_t>> sizes;
        auto const note = [&sizes](PaneId const& sizing, size_t) { sizes.try_emplace(sizing); return Placement{}; };
        Layout notedLayout = m_layout;
        notedLayout.ResetWindowPlaces(main, note);
        LayoutHistory notedHistory = m_history;
        notedHistory.ResetWindowPlaces(main, note);

        for (auto& [pane, size] : sizes)
        {
            size = pane.empty() ? std::pair<int32_t, int32_t>{ 0, 0 } : RecommendedSizeFor(pane, false);

            if (size.first <= 0 || size.second <= 0)
            {
                size = { m_options.floatWidth, m_options.floatHeight };
            }
        }

        auto const place = [&](PaneId const& sizing, size_t index)
        {
            auto const found = sizes.find(sizing);
            auto const size = found != sizes.end() ? found->second : std::pair<int32_t, int32_t>{ m_options.floatWidth, m_options.floatHeight };
            return ResetPlacement(monitors, size.first, size.second, static_cast<int32_t>(index % 10), step);
        };

        m_layout.ResetWindowPlaces(main, place);
        m_history.ResetWindowPlaces(main, place);

        // The main window first, so floating windows it hid when it was minimized come back with it.
        std::vector<std::pair<HostWindow*, int64_t>> floating;

        for (auto const& w : m_layout.Windows())
        {
            auto const host = Host(w->id);

            if (!host)
            {
                continue;
            }

            try
            {
                bool const placed = host->PlaceRestored(w->placement);

                if (!w->isMain)
                {
                    host->hiddenWithMain = false;

                    if (!host->IsVisible())
                    {
                        host->Show(false);
                    }

                    if (placed)
                    {
                        floating.emplace_back(host, static_cast<int64_t>(w->placement.bounds.width) * w->placement.bounds.height);
                    }
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                Trace(std::format(L"Window {} couldn't be reset (0x{:08X})", w->id, static_cast<uint32_t>(wil::ResultFromCaughtException())));
            }
        }

        // Floating windows go above the main window without taking focus, the biggest lowest, so
        // none is out of sight behind another.
        std::ranges::stable_sort(floating, std::greater{}, [](auto const& entry) { return entry.second; });

        for (auto const& [host, area] : floating)
        {
            SetWindowPos(host->Hwnd(), HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }

        Announce(text::Get(L"WindowPlacementsReset"));

        if (m_options.layoutChanged)
        {
            CallApp(m_options.layoutChanged);
        }

        if (m_options.windowPlacesReset)
        {
            CallApp(m_options.windowPlacesReset);
        }

        return true;
    }

    // -------------------------------------------------------------------- focus

    _Use_decl_annotations_
    void DockManager::NotePaneUsed(PaneId const& pane)
    {
        std::erase(m_recentPanes, pane);
        m_recentPanes.insert(m_recentPanes.begin(), pane);
    }

    void DockManager::RefreshFocusLook()
    {
        auto place = m_layout.Find(m_focusedPane);

        for (auto& [id, host] : m_hosts)
        {
            for (auto& [gid, view] : host->groups)
            {
                view->SetFocused(place && place->group == gid);
            }

            for (auto& [edge, strip] : host->edgeStrips)
            {
                for (auto& tab : strip->tabs)
                {
                    tab->SetSelected(tab->pane == m_slidOut);
                }
            }
        }
    }

    _Use_decl_annotations_
    void DockManager::OnGroupFocused(NodeId group)
    {
        auto node = m_layout.FindNode(group);

        if (!node || !node->ActivePane())
        {
            return;
        }

        // Focus moving to another group slides the slid-out pane away.
        if (auto slid = m_layout.Find(m_slidOut); slid && slid->group != group)
        {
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

        if (m_focusedPane != *node->ActivePane())
        {
            m_focusedPane = *node->ActivePane();
            NotePaneUsed(m_focusedPane);
            RefreshFocusLook();
        }
    }

    _Use_decl_annotations_
    void DockManager::FocusPane(PaneId const& pane, bool fromKeyboard)
    {
        // Pointer state never draws a focus rectangle; programmatic focus would at start, when WinUI
        // treats the keyboard as the last input.
        auto state = fromKeyboard ? xaml::FocusState::Keyboard : xaml::FocusState::Pointer;
        auto place = m_layout.Find(pane);

        if (!place)
        {
            return;
        }

        if (!ActivatePane(pane))
        {
            return;
        }

        m_focusedPane = pane;
        RefreshFocusLook();
        auto host = Host(place->window);

        if (!host || !host->groups.contains(place->group))
        {
            return;
        }

        if (GetForegroundWindow() != host->Hwnd())
        {
            host->Show(true);
            SetForegroundWindow(host->Hwnd());
        }

        auto& view = *host->groups[place->group];
        auto tab = view.strip->tabs[m_layout.FindNode(place->group)->active];
        auto dispatcher = host->Window().DispatcherQueue();

        // Queued focus acts only on this opening of the pane, so a retired pane's id opened again
        // (RetirePane) doesn't take focus meant for the one before.
        auto opening = OpeningOf(pane);

        // A pane filling its window with its tab row hidden: focus goes into the pane's content
        // (or the title bar's pane menu when the content takes no focus), never off to the menus.
        if (view.header.Visibility() == xaml::Visibility::Collapsed)
        {
            auto body = view.body;
            auto menuButton = host->PaneMenuButton();
            dispatcher.TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [body, menuButton, state, opening]
                {
                    if (!opening.Unchanged())
                    {
                        return;
                    }

                    // Still that group's body in that pane's host, not one a rebuild replaced.
                    auto now = opening.manager->Current().Find(opening.pane);
                    auto shown = now ? opening.manager->Host(now->window) : nullptr;

                    if (!shown || !shown->groups.contains(now->group) || shown->groups.at(now->group)->body != body)
                    {
                        return;
                    }

                    auto first = input::FocusManager::FindFirstFocusableElement(body).try_as<xaml::Controls::Control>();

                    if (!(first && first.Focus(state)) && menuButton)
                    {
                        menuButton.as<xaml::Controls::Control>().Focus(state);
                    }
                });
            return;
        }

        // Focus after layout, so a group made a moment ago can take it.
        dispatcher.TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weak = tab->get_weak(), state, opening]
            {
                if (!opening.Unchanged())
                {
                    return;
                }

                if (auto t = weak.get())
                {
                    t->Focus(state);
                }
            });
    }

    _Use_decl_annotations_
    void DockManager::FocusNextGroup(bool backwards)
    {
        WindowId window = FocusedWindow();
        auto w = m_layout.Window(window);
        auto host = Host(window);

        if (!w)
        {
            return;
        }

        // The stops: each docked group (just the one filling the window, if any), then each strip
        // of collapsed groups.
        struct Stop
        {
            NodeId group = NoNode;
            Side edge = Side::Center;
        };

        std::vector<Stop> stops;

        if (!w->filled.empty())
        {
            stops.push_back({ m_layout.Find(w->filled)->group });
        }
        else
        {
            for (auto g : m_layout.Groups(window))
            {
                stops.push_back({ g->id });
            }
        }

        if (host)
        {
            for (auto const& [edge, strip] : host->edgeStrips)
            {
                if (!strip->tabs.empty())
                {
                    stops.push_back({ NoNode, edge });
                }
            }
        }

        if (stops.empty())
        {
            return;
        }

        // Where focus is now: a tab on a strip, or the focused pane's group (a slid-out pane
        // counts as its strip).
        std::optional<size_t> index;

        if (host && host->Root().XamlRoot())
        {
            auto focused = input::FocusManager::GetFocusedElement(host->Root().XamlRoot());

            for (size_t i = 0; i < stops.size() && focused && !index; i++)
            {
                if (stops[i].group == NoNode)
                {
                    for (auto const& tab : host->edgeStrips[stops[i].edge]->tabs)
                    {
                        if (tab.as<foundation::IInspectable>() == focused)
                        {
                            index = i;
                        }
                    }
                }
            }
        }

        if (!index)
        {
            auto place = m_layout.Find(m_focusedPane);
            auto collapsed = place && place->collapsed ? m_layout.Collapsed(place->group) : nullptr;

            for (size_t i = 0; i < stops.size() && place; i++)
            {
                if ((!place->collapsed && stops[i].group == place->group) || (collapsed && stops[i].group == NoNode && stops[i].edge == collapsed->edge))
                {
                    index = i;
                }
            }
        }

        size_t at = index.value_or(backwards ? 0 : stops.size() - 1);
        size_t next = backwards ? (at + stops.size() - 1) % stops.size() : (at + 1) % stops.size();
        auto const& stop = stops[next];

        if (stop.group != NoNode)
        {
            FocusPane(*m_layout.FindNode(stop.group)->ActivePane());
            // The tab says its own name when it takes focus; this adds which group it's in.
            Announce(text::Format(L"GroupFocused", { GroupName(stop.group) }));
            return;
        }

        auto const& tabs = host->edgeStrips[stop.edge]->tabs;
        auto pick = tabs.front();

        for (auto const& tab : tabs)
        {
            if (tab->pane == m_slidOut)
            {
                pick = tab;
            }
        }

        pick->Focus(xaml::FocusState::Keyboard);
        Announce(text::Format(L"EdgeStripFocused", { EdgeLabel(stop.edge) }));
    }
    _Use_decl_annotations_
    void DockManager::NextTab(bool backwards)
    {
        auto place = m_layout.Find(m_focusedPane);

        if (!place)
        {
            return;
        }

        auto node = m_layout.FindNode(place->group);
        size_t n = node->panes.size();
        size_t next = backwards ? (place->index + n - 1) % n : (place->index + 1) % n;
        FocusPane(node->panes[next]);
    }

    _Use_decl_annotations_
    void DockManager::Announce(std::wstring const& text)
    {
        Trace(L"announce: " + text);
        auto host = Host(FocusedWindow());

        if (!host)
        {
            return;
        }

        auto root = host->Root();
        auto peer = peers::FrameworkElementAutomationPeer::FromElement(root);

        if (!peer)
        {
            peer = peers::FrameworkElementAutomationPeer::CreatePeerForElement(root);
        }

        if (peer)
        {
            peer.RaiseNotificationEvent(peers::AutomationNotificationKind::ActionCompleted, peers::AutomationNotificationProcessing::ImportantMostRecent, text, L"DockingAnnouncement");
        }
    }

    // -------------------------------------------------------------------- splitters

    _Use_decl_annotations_
    void DockManager::OnSplitterDrag(NodeId split, size_t index, double deltaDips, double splitSizeDips, bool starting)
    {
        if (starting)
        {
            m_history.Push(Snapshot());
            return;
        }

        if (splitSizeDips <= 0 || !m_layout.MoveSplitter(split, index, deltaDips / splitSizeDips, 60.0 / splitSizeDips))
        {
            return;
        }

        WindowId window = NoWindow;
        auto node = m_layout.FindNode(split, &window);
        auto host = Host(window);

        if (host && host->splits.contains(split))
        {
            FitSplit(host->splits[split], *node, host->splitMins[split], m_appearance.paneSpacing, host->splitFit[split]);
        }
    }

    _Use_decl_annotations_
    bool DockManager::OnSplitterKey(NodeId split, size_t index, double deltaFraction)
    {
        WindowId window = NoWindow;
        auto node = m_layout.FindNode(split, &window);
        auto host = Host(window);

        if (!node || !host || !host->splits.contains(split))
        {
            return false;
        }

        auto grid = host->splits[split];
        double size = node->orientation == Orientation::Horizontal ? grid.ActualWidth() : grid.ActualHeight();
        Layout before = m_layout;

        if (!m_layout.MoveSplitter(split, index, deltaFraction, size > 0 ? 60.0 / size : 0.05))
        {
            return false;
        }

        m_history.Push(before);
        FitSplit(grid, *m_layout.FindNode(split), host->splitMins[split], m_appearance.paneSpacing, host->splitFit[split]);
        return true;
    }

    // -------------------------------------------------------------------- window events

    _Use_decl_annotations_
    void DockManager::OnWindowClosing(WindowId window)
    {
        auto w = m_layout.Window(window);

        if (!w)
        {
            return;
        }

        if (w->isMain)
        {
            auto failed = wil::scope_exit([this] { m_closeMain = false; });
            auto closing = HoldWork();
            Snapshot();
            m_overlay->Hide();

            if (m_options.mainWindowClosing)
            {
                m_options.mainWindowClosing();
            }

            // Every host goes with the main window, so the app can't refuse this transition.
            m_transitions.Run(m_options.mayTransition, m_options.transitionFinished,
                [&]
                {
                    DockTransition transition;
                    transition.kind = DockTransitionKind::MainClose;
                    transition.before = m_layout;
                    transition.after = m_layout;
                    transition.slidOutBefore = m_slidOut;
                    DescribeHosts(transition, false);
                    return transition;
                },
                {},
                [&]
                {
                    DetachAllContent();
                    for (auto& [id, host] : m_hosts)
                    {
                        if (id != window)
                        {
                            host->CloseOwnedWindow();
                        }
                    }
                },
                false);

            failed.release();
            return;
        }

        CloseAfterAsking(m_layout.Panes(window), [this, window]
            {
                std::wstring which = WindowArg(window);

                if (CloseFloatingWindow(window))
                {
                    ReportGesture(L"window.closeWindow", { { L"Pane", which } });
                }
            });
    }

    _Use_decl_annotations_
    void DockManager::OnWindowMinimizedChanged(WindowId window, bool minimized)
    {
        auto w = m_layout.Window(window);

        if (!w || !w->isMain || !m_options.hideFloatingWithMain)
        {
            return;
        }

        HMONITOR mainMonitor = MonitorFromWindow(MainHwnd(), MONITOR_DEFAULTTONEAREST);

        for (auto& [id, host] : m_hosts)
        {
            if (id == window)
            {
                continue;
            }

            if (minimized)
            {
                if (host->IsVisible() && MonitorFromWindow(host->Hwnd(), MONITOR_DEFAULTTONEAREST) == mainMonitor)
                {
                    host->hiddenWithMain = true;
                    host->Hide();
                }
            }
            else if (host->hiddenWithMain)
            {
                host->hiddenWithMain = false;
                host->Show(false);
            }
        }
    }
}
