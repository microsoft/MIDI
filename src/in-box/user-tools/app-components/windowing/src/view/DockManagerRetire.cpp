// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Retiring a dynamic pane (hosting.md, "Retiring a dynamic pane"): the handles that name one
// registration and opening of a pane, the work that makes RetirePane Busy, the ready callbacks, and
// taking a pane out of the layout, the history, and the manager for good.

#include "pch.h"
#include "DockManager.h"
#include "DockState.h"
#include "HostWindow.h"
#include "DockTrace.h"

namespace docking::ui
{
    namespace
    {
        // The handle stopped matching while the retirement was being prepared: nothing changed.
        struct StaleRetirement
        {
        };

        uint32_t CaughtCode() noexcept
        {
            return static_cast<uint32_t>(wil::ResultFromCaughtException());
        }

        // Message text that can't throw: empty when it couldn't be made, and that failure is logged.
        template <typename... Args>
        std::wstring Message(_In_ std::wformat_string<Args...> const format, _In_ Args&&... args) noexcept
        {
            try
            {
                return std::format(format, std::forward<Args>(args)...);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return {};
            }
        }

        template <typename... Args>
        void TraceQuietly(_In_ std::wformat_string<Args...> const format, _In_ Args&&... args) noexcept
        {
            try
            {
                Trace(std::format(format, std::forward<Args>(args)...));
            }
            CATCH_LOG();
        }

        // Forgetting a retired pane can't stop halfway.
        static_assert(std::is_nothrow_move_assignable_v<Layout> && std::is_nothrow_move_assignable_v<LayoutHistory>);
    }

    // -------------------------------------------------------------------- handles

    bool PaneOpening::Unchanged() const
    {
        if (!alive.lock() || !manager)
        {
            return false;
        }

        auto now = manager->OpeningOf(pane);
        return now.opening == opening && now.lineage == lineage;
    }

    _Use_decl_annotations_
    PaneOpening DockManager::OpeningOf(PaneId const& pane) const
    {
        return PaneOpening{ m_alive, this, pane, m_registrations.Opening(pane), m_registrations.Lineage(pane) };
    }

    _Use_decl_annotations_
    PaneRegistration DockManager::Registration(PaneId const& pane) const
    {
        return m_registrations.Current(pane);
    }

    // -------------------------------------------------------------------- busy and ready

    std::shared_ptr<WorkToken> DockManager::HoldWork()
    {
        auto token = std::make_shared<WorkToken>([this, alive = std::weak_ptr<bool>(m_alive)]
            {
                if (alive.lock())
                {
                    --m_pendingWork;
                    NoteMaybeIdle();
                }
            });

        ++m_pendingWork;
        return token;
    }

    bool DockManager::RetirementBusy() const
    {
        if (m_syncing || m_transitions.Running() || m_pendingWork > 0)
        {
            return true;
        }

        for (auto const& [id, host] : m_hosts)
        {
            if (host->moving)
            {
                return true;
            }
        }

        return false;
    }

    void DockManager::NoteMaybeIdle() noexcept
    {
        try
        {
            if ((m_readyWaiters.empty() && m_releaseWaiters.empty() && !m_contentRefit.Waiting() && m_contentProblems.empty()) || m_idleCheckPosted || !m_queue)
            {
                return;
            }

            m_idleCheckPosted = true;
            auto notPosted = wil::scope_exit([this] { m_idleCheckPosted = false; });

            bool posted = m_queue.TryEnqueue([this, alive = std::weak_ptr<bool>(m_alive)]
                {
                    if (!alive.lock())
                    {
                        return;
                    }

                    try
                    {
                        CallWaiter();
                    }
                    CATCH_LOG();
                });

            if (posted)
            {
                notPosted.release();
            }
        }
        CATCH_LOG();
    }

    void DockManager::CallWaiter()
    {
        m_idleCheckPosted = false;

        // What reading content minimums found wrong goes to reportError first, in a check of its
        // own, once nothing is busy: no rebuild, transition, held work or reading has the layout's
        // nodes in hand, so reportError can change the layout or run a nested message loop. While
        // something is busy it waits, and the end of that work checks again.
        if (!m_contentProblems.empty() && !RetirementBusy() && !m_contentRefit.InReading())
        {
            std::weak_ptr<bool> alive = m_alive;
            ReportContentProblems();

            if (alive.lock())
            {
                NoteMaybeIdle();
            }

            return;
        }

        // A waiting content-minimum reading goes first, in a check of its own, once nothing is
        // rebuilding (the end of the rebuild notes it). It calls only contentMinHeight, so ready
        // and done callbacks keep their order and their one-per-check rule after it.
        if (m_contentRefit.Take(m_syncing || m_transitions.Running()))
        {
            std::weak_ptr<bool> alive = m_alive;

            try
            {
                RefitContentMinimums();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();

                if (alive.lock())
                {
                    ReportError(Message(L"Refitting the splits to new content minimums failed (0x{:08X}); they keep the minimums they had.", CaughtCode()));
                }
            }

            if (alive.lock())
            {
                NoteMaybeIdle();
            }

            return;
        }

        // Ready callbacks keep their order and their one-per-check rule; done waits for them.
        if (!m_readyWaiters.empty())
        {
            CallReadyWaiter();
            return;
        }

        CallReleaseWaiter();
    }

    void DockManager::CallReadyWaiter()
    {
        m_idleCheckPosted = false;

        // Whatever makes it Busy notes when it ends, and that posts the next check.
        if (m_readyWaiters.empty() || RetirementBusy())
        {
            return;
        }

        auto waiter = std::move(m_readyWaiters.front());
        m_readyWaiters.erase(m_readyWaiters.begin());
        std::weak_ptr<bool> alive = m_alive;

        try
        {
            CallApp(waiter.second);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            if (alive.lock())
            {
                ReportError(Message(L"The ready callback for retiring pane {} failed (0x{:08X}).", waiter.first, CaughtCode()));
            }
        }

        // One callback per check, so each finds the manager as it is after the one before.
        if (alive.lock())
        {
            NoteMaybeIdle();
        }
    }

    _Use_decl_annotations_
    DockManager::AppCall::AppCall(DockManager* manager, std::weak_ptr<bool> alive) noexcept :
        m_manager(manager), m_alive(std::move(alive))
    {
        ++m_manager->m_appCalls;
    }

    DockManager::AppCall::~AppCall()
    {
        // The call may have destroyed the manager (a done callback); then there's nothing to note.
        if (!m_alive.lock())
        {
            return;
        }

        --m_manager->m_appCalls;

        if (m_manager->m_appCalls == 0 && !m_manager->m_releaseWaiters.empty())
        {
            m_manager->NoteMaybeIdle();
        }
    }

    void DockManager::CallReleaseWaiter()
    {
        // Busy's end and the last app call's end each note it, and that posts the next check.
        if (m_releaseWaiters.empty() || RetirementBusy() || m_appCalls > 0)
        {
            return;
        }

        auto done = std::move(m_releaseWaiters.front());
        m_releaseWaiters.erase(m_releaseWaiters.begin());
        std::weak_ptr<bool> alive = m_alive;

        try
        {
            CallApp(done);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            if (alive.lock())
            {
                ReportError(Message(L"A ReleaseWhenIdle callback failed (0x{:08X}).", CaughtCode()));
            }
        }

        // done may have destroyed the manager.
        if (alive.lock())
        {
            NoteMaybeIdle();
        }
    }

    _Use_decl_annotations_
    void DockManager::ReleaseWhenIdle(std::function<void()> done) noexcept
    {
        try
        {
            if (!done)
            {
                return;
            }

            if (!m_queue || !m_queue.HasThreadAccess())
            {
                ReportError(Message(L"ReleaseWhenIdle was called off the manager's UI thread; its callback won't run."));
                return;
            }

            m_releaseWaiters.push_back(std::move(done));
            NoteMaybeIdle();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ReportError(Message(L"ReleaseWhenIdle couldn't keep its callback (0x{:08X}); it won't run.", CaughtCode()));
        }
    }

    _Use_decl_annotations_
    void DockManager::ReportError(std::wstring const& text) noexcept
    {
        // Empty when the message couldn't be made; that failure is in the log.
        if (text.empty())
        {
            return;
        }

        try
        {
            Trace(text);

            if (m_options.reportError)
            {
                CallApp(m_options.reportError, text);
            }
        }
        CATCH_LOG();
    }

    // -------------------------------------------------------------------- retiring

    void DockManager::NotePanesChanged() noexcept
    {
        std::weak_ptr<bool> alive = m_alive;

        try
        {
            std::vector<int64_t> tokens;
            tokens.reserve(m_registeredHandlers.size());

            for (auto const& [token, handler] : m_registeredHandlers)
            {
                tokens.push_back(token);
            }

            // A handler can add or remove handlers, register panes, or open them.
            for (auto token : tokens)
            {
                try
                {
                    auto it = m_registeredHandlers.find(token);

                    if (it == m_registeredHandlers.end())
                    {
                        continue;
                    }

                    auto handler = it->second;
                    CallApp(handler);
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();

                    if (alive.lock())
                    {
                        ReportError(Message(L"A pane list handler failed after a pane was retired (0x{:08X}).", CaughtCode()));
                    }
                }

                if (!alive.lock())
                {
                    return;
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            if (alive.lock())
            {
                ReportError(Message(L"The pane list handlers couldn't run after a pane was retired (0x{:08X}).", CaughtCode()));
            }
        }
    }

    _Use_decl_annotations_
    void DockManager::ForgetPane(PaneId const& pane) noexcept
    {
        m_registrations.Remove(pane);
        m_panes.erase(pane);
        std::erase(m_paneOrder, pane);
        m_content.erase(pane);
        m_badContentMinimums.erase(pane);
        m_contentReentriesReported.erase(pane);
        std::erase(m_recentPanes, pane);

        if (m_focusedPane == pane)
        {
            m_focusedPane.clear();
        }

        if (m_slidOut == pane)
        {
            m_slidOut.clear();
        }

        if (m_slideReturn == pane)
        {
            m_slideReturn.clear();
        }
    }

    _Use_decl_annotations_
    PaneRetirement DockManager::RetirePane(PaneRegistration const& handle, std::function<void()> ready) noexcept
    {
        // A callback can drop the app's handle while this runs, so the work uses a copy.
        PaneRegistration registration;

        try
        {
            if (!handle || !m_panes.contains(handle.id) || !m_registrations.Matches(handle))
            {
                TraceQuietly(L"retire {}: stale", handle.id);
                return PaneRetirement::Stale;
            }

            // Withdrawn first, whatever this returns (Withdraw can't throw): nothing can register
            // the id again or open it. A commit running now that opens it withholds its content too.
            bool busy = RetirementBusy();
            m_registrations.Withdraw(handle, busy && m_inFlight.contains(handle.id));
            registration = handle;

            if (busy)
            {
                if (ready)
                {
                    m_readyWaiters.emplace_back(registration.id, std::move(ready));
                    NoteMaybeIdle();
                }

                TraceQuietly(L"retire {}: busy", registration.id);
                return PaneRetirement::Busy;
            }

            return m_layout.Contains(registration.id) ? RetirePlaced(registration) : RetireUnplaced(registration);
        }
        catch (...)
        {
            // Only before the pane is forgotten: from then on, RetireUnplaced and RetirePlaced
            // report errors rather than throw them.
            LOG_CAUGHT_EXCEPTION();
            ReportError(Message(L"Retiring pane {} failed (0x{:08X}).", registration.id, CaughtCode()));
            return PaneRetirement::Failed;
        }
    }

    _Use_decl_annotations_
    PaneRetirement DockManager::RetireUnplaced(PaneRegistration const& registration)
    {
        PaneId pane = registration.id;

        // Worked out on copies, so a failure changes nothing. Nothing after the copies throws.
        Layout layout = m_layout;
        LayoutHistory history = m_history;
        layout.Forget(pane);
        history.Forget(pane);

        m_layout = std::move(layout);
        m_history = std::move(history);
        ForgetPane(pane);
        TraceQuietly(L"retired {}", pane);
        NotePanesChanged();
        return PaneRetirement::Retired;
    }

    _Use_decl_annotations_
    PaneRetirement DockManager::RetirePlaced(PaneRegistration const& registration)
    {
        PaneId pane = registration.id;
        auto place = m_layout.Find(pane);
        WindowId window = place->window;

        Layout after = m_layout;
        after.Forget(pane);
        LayoutHistory history = m_history;
        history.Forget(pane);
        PaneId slidOutAfter = m_slidOut == pane ? PaneId{} : SlidOutAfter(after, m_slidOut);

        // Where focus goes if the pane had it, as ClosePane picks it: the tab before it in its group,
        // else the first group of its window (the main window's when its window goes with it).
        bool hadFocus = m_focusedPane == pane;
        PaneId neighbor;

        if (auto group = m_layout.FindNode(place->group); group && group->panes.size() > 1)
        {
            neighbor = group->panes[place->index > 0 ? place->index - 1 : 1];
        }
        else
        {
            WindowId where = after.Window(window) ? window : after.MainWindow()->id;

            if (auto groups = after.Groups(where); !groups.empty() && groups.front()->ActivePane())
            {
                neighbor = *groups.front()->ActivePane();
            }
        }

        auto neighborOpening = OpeningOf(neighbor);
        std::weak_ptr<bool> alive = m_alive;
        HostWindows added;
        bool scrubbed = false;
        bool applied = false;
        bool focusKnown = false;
        uint32_t focusError = 0;
        WindowId focusWindow = NoWindow;
        foundation::IInspectable focusAfterRebuild{ nullptr };
        auto focusedIn = [this](WindowId w) -> foundation::IInspectable
            {
                auto host = Host(w);
                return host && host->Root().XamlRoot() ? input::FocusManager::GetFocusedElement(host->Root().XamlRoot()) : nullptr;
            };

        m_syncing = true;
        auto syncing = wil::scope_exit([this]
            {
                m_syncing = false;
                NoteMaybeIdle();
            });

        try
        {
            bool done = m_transitions.Run(m_options.mayTransition, m_options.transitionFinished,
                [&]
                {
                    DockTransition transition;
                    transition.kind = DockTransitionKind::Retire;
                    transition.retired = pane;
                    transition.before = m_layout;
                    transition.after = after;
                    transition.slidOutBefore = m_slidOut;
                    transition.slidOutAfter = slidOutAfter;

                    // A rebuild: every other shown or attached pane is described as for any commit.
                    DescribeHosts(transition, false);
                    return transition;
                },
                [&]
                {
                    if (!m_registrations.Matches(registration))
                    {
                        throw StaleRetirement{};
                    }

                    Layout before = std::move(m_layout);
                    m_layout = std::move(after);
                    auto rollback = wil::scope_exit([this, &before]
                        {
                            m_layout = std::move(before);
                        });
                    added = PrepareWindows();

                    // Preparing the windows can call the app: check again before anything is final.
                    if (!m_registrations.Matches(registration))
                    {
                        added.clear();
                        throw StaleRetirement{};
                    }

                    rollback.release();
                    m_history = std::move(history);

                    // Gone before the app hears of the transition finishing, so a registration of
                    // the id the app makes from then on is a new one that nothing here touches.
                    // From here on nothing throws out of this function: errors are reported, and
                    // the result is Retired or Incomplete.
                    ForgetPane(pane);
                    scrubbed = true;
                },
                [&]
                {
                    SyncWindows(std::move(added), false);
                    applied = true;

                    // Where focus is after the rebuild, so a later move of it can be told apart. If
                    // that can't be found, the neighbor just isn't focused.
                    try
                    {
                        focusWindow = m_layout.Window(window) ? window : FocusedWindow();
                        focusAfterRebuild = focusedIn(focusWindow);
                        focusKnown = true;
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                        focusError = CaughtCode();
                    }
                },
                true);

            if (!done)
            {
                // The withdrawal stays, so the pane can't open again; the handle still matches.
                if (!alive.lock())
                {
                    syncing.release();
                }

                TraceQuietly(L"retire {}: refused", pane);
                return PaneRetirement::Refused;
            }
        }
        catch (StaleRetirement const&)
        {
            if (!alive.lock())
            {
                syncing.release();
            }

            TraceQuietly(L"retire {}: stale", pane);
            return PaneRetirement::Stale;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            auto code = CaughtCode();

            // mayTransition and transitionFinished must not destroy the manager (hosting.md,
            // "Transition hooks"): the transition gate itself is still using it. This check only
            // stops a broken app's manager from being used further.
            if (!alive.lock())
            {
                syncing.release();
                return !scrubbed ? PaneRetirement::Failed : !applied ? PaneRetirement::Incomplete : PaneRetirement::Retired;
            }

            if (!scrubbed)
            {
                // Rolled back; the withdrawal stays.
                ReportError(Message(L"Retiring pane {} failed (0x{:08X}).", pane, code));
                return PaneRetirement::Failed;
            }

            if (!applied)
            {
                ReportError(Message(L"Pane {} was retired, but rebuilding the windows failed (0x{:08X}).", pane, code));
                syncing.reset();
                NotePanesChanged();
                return PaneRetirement::Incomplete;
            }

            // Only the app's transition finish threw: the pane is retired.
            ReportError(Message(L"The transition finish after retiring pane {} failed (0x{:08X}).", pane, code));
        }

        // Defensive only, as above: transitionFinished must not destroy the manager.
        if (!alive.lock())
        {
            syncing.release();
            return PaneRetirement::Retired;
        }

        syncing.reset();
        TraceQuietly(L"retired {}", pane);

        if (focusError != 0)
        {
            ReportError(Message(L"Finding the focus after retiring pane {} failed (0x{:08X}).", pane, focusError));
        }

        if (hadFocus && focusKnown && !neighbor.empty())
        {
            try
            {
                // Only when nothing has moved focus since the rebuild and nothing replaced the pane.
                if (!m_registrations.Current(pane) && m_focusedPane.empty() && m_layout.Contains(neighbor) &&
                    neighborOpening.Unchanged() && focusedIn(focusWindow) == focusAfterRebuild)
                {
                    FocusPane(neighbor);
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();

                if (alive.lock())
                {
                    ReportError(Message(L"Focusing a pane after retiring pane {} failed (0x{:08X}).", pane, CaughtCode()));
                }
            }

            if (!alive.lock())
            {
                return PaneRetirement::Retired;
            }
        }

        NotePanesChanged();
        return PaneRetirement::Retired;
    }
}
