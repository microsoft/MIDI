// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include <sal.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace commandkit::mcp
{
    class ControlLease;
    std::wstring PipeName(_In_ std::wstring_view appId, _In_ std::wstring_view userSid);
    std::wstring ControlName(_In_ std::wstring_view appId, _In_ std::wstring_view userSid);
    std::shared_ptr<ControlLease> TryAcquireControlLease(_In_ std::wstring_view appId);
    std::wstring CurrentUserSid();
    bool IsCurrentUserProcess(_In_ uint32_t processId);
    std::wstring ProcessPath(_In_ uint32_t processId);
    std::wstring BridgeGreeting(_In_ std::wstring_view hostPath);
    bool ReadBridgeGreeting(_In_ std::wstring_view greeting, _In_ std::wstring_view executable,
        _Out_ std::wstring& identity);
    bool BridgeOutputValid(_In_ std::wstring_view message);

    class PipePeer
    {
    public:
        ~PipePeer();
        uint64_t Id() const noexcept;
        bool Open() const noexcept;
        bool Send(_In_ std::wstring_view message);
        void Close() noexcept;

        struct State;
        explicit PipePeer(_In_ std::shared_ptr<State> state);
    private:
        std::shared_ptr<State> m_state;
        friend class PipeServer;
    };

    struct PipeCallbacks
    {
        std::function<bool(std::function<void()>)> dispatch;
        std::function<void(std::shared_ptr<PipePeer>, std::wstring)> connected;
        std::function<void(std::shared_ptr<PipePeer>, std::wstring)> message;
        std::function<void(uint64_t)> closed;
    };

    // Four bounded I/O workers; callbacks are queued, never waited on. Stop cancels kernel I/O
    // and joins only those workers. It doesn't wait for UI callbacks or command completion.
    // No listener exists before Start. A new Start uses a new callback generation.
    class PipeServer
    {
    public:
        PipeServer();
        ~PipeServer();
        PipeServer(PipeServer const&) = delete;
        PipeServer& operator=(PipeServer const&) = delete;
        void Start(_In_ std::wstring_view appId, _In_ PipeCallbacks callbacks);
        void Stop() noexcept;
    private:
        struct State;
        std::shared_ptr<State> m_state;
    };
}
