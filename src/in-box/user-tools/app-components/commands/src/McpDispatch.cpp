// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "McpDispatch.h"
#include <wil/resource.h>
#include <atomic>
#include <stdexcept>

namespace commandkit::mcp::detail
{
    struct PipeDispatchQueue::State : std::enable_shared_from_this<State>
    {
        Dispatch dispatch;
        std::atomic<size_t> queued{}, peers{};
        std::atomic<bool> stopped{};
        DWORD thread{ GetCurrentThreadId() };

        bool Post(_In_ Action action, _In_ bool retirement, _In_ Action completed = {})
        {
            if (stopped) { if (completed) { completed(); } return false; }
            auto const count = queued.fetch_add(1);
            if (!retirement && count >= 60) { --queued; return false; }
            auto self = shared_from_this();
            bool accepted{};
            try
            {
                accepted = dispatch([self, action = std::move(action), completed]
                {
                    auto finish = wil::scope_exit([&]
                    {
                        --self->queued;
                        if (completed) { completed(); }
                    });
                    if (!self->stopped && self->thread == GetCurrentThreadId())
                    {
                        try { action(); }
                        catch (...) { LOG_CAUGHT_EXCEPTION(); }
                    }
                    else if (!self->stopped) { LOG_HR(E_ILLEGAL_METHOD_CALL); }
                });
            }
            catch (...)
            {
                --queued;
                if (completed) { completed(); }
                throw;
            }
            if (!accepted)
            {
                --queued;
                if (completed) { completed(); }
            }
            return accepted;
        }
    };

    struct PipeDispatchQueue::Connection
    {
        std::weak_ptr<State> owner;
        Action closed;
        std::atomic<bool> retired{};
        bool exposed{}; // UI-thread only.
    };

    _Use_decl_annotations_
    PipeDispatchQueue::PipeDispatchQueue(Dispatch dispatch) : m_state(std::make_shared<State>())
    {
        if (!dispatch) { throw std::invalid_argument("Missing MCP UI dispatcher."); }
        m_state->dispatch = std::move(dispatch);
    }

    PipeDispatchQueue::~PipeDispatchQueue() { Stop(); }
    void PipeDispatchQueue::Stop() noexcept { m_state->stopped = true; }

    _Use_decl_annotations_
    PipeDispatchQueue::Ticket PipeDispatchQueue::Connect(Action connected, Action closed)
    {
        auto state = m_state;
        if (state->stopped) { return {}; }
        auto count = state->peers.load();
        do
        {
            if (count >= 4) { return {}; }
        } while (!state->peers.compare_exchange_weak(count, count + 1));
        auto release = wil::scope_exit([&] { --state->peers; });
        auto ticket = std::make_shared<Connection>();
        ticket->owner = state;
        ticket->closed = std::move(closed);
        if (!state->Post([ticket, connected = std::move(connected)]
            {
                if (ticket->retired) { return; }
                ticket->exposed = true;
                connected();
            }, false)) { return {}; }
        release.release();
        return ticket;
    }

    _Use_decl_annotations_
    bool PipeDispatchQueue::Post(Ticket const& ticket, Action action)
    {
        if (!ticket || ticket->owner.lock() != m_state || ticket->retired) { return false; }
        return m_state->Post([ticket, action = std::move(action)]
            {
                if (!ticket->retired) { action(); }
            }, false);
    }

    _Use_decl_annotations_
    bool PipeDispatchQueue::Retire(Ticket const& ticket) noexcept
    {
        if (!ticket) { return true; }
        auto state = m_state;
        if (ticket->owner.lock() != state) { LOG_HR(E_INVALIDARG); return false; }
        if (ticket->retired.exchange(true)) { return true; }
        try
        {
            if (state->Post([ticket]
                {
                    if (ticket->exposed) { ticket->closed(); }
                }, true, [state] { --state->peers; })) { return true; }
        }
        catch (...) { LOG_CAUGHT_EXCEPTION(); }
        // A dispatcher that refuses cleanup is closing. Stop admitting work; the host closes
        // its remaining sessions during shutdown instead of letting stale peers accumulate.
        state->stopped = true;
        return false;
    }
}
