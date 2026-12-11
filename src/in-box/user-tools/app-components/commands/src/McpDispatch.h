// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include <sal.h>
#include <functional>
#include <memory>

namespace commandkit::mcp::detail
{
    // At most four admitted peers, retained through UI cleanup. Ordinary callbacks use at most
    // 60 slots; each admitted peer reserves one of the remaining four for its retirement.
    class PipeDispatchQueue
    {
    public:
        using Action = std::function<void()>;
        using Dispatch = std::function<bool(Action)>;
        struct Connection;
        using Ticket = std::shared_ptr<Connection>;

        explicit PipeDispatchQueue(_In_ Dispatch dispatch);
        ~PipeDispatchQueue();
        PipeDispatchQueue(PipeDispatchQueue const&) = delete;
        PipeDispatchQueue& operator=(PipeDispatchQueue const&) = delete;
        Ticket Connect(_In_ Action connected, _In_ Action closed);
        bool Post(_In_ Ticket const& ticket, _In_ Action action);
        bool Retire(_In_opt_ Ticket const& ticket) noexcept;
        void Stop() noexcept;

    private:
        struct State;
        std::shared_ptr<State> m_state;
    };
}
