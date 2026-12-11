// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "CommandRequests.h"
#include "McpConsent.h"
#include "McpProtocolNames.h"
#include <memory>
#include <string>
#include <string_view>

namespace commandkit::mcp
{
    inline constexpr size_t MaximumMessageBytes = 256 * 1024;

    // Share one budget across all connections and listener restarts for an app. A lease belongs
    // to the execution, not the connection, and is released only when the command really ends.
    class ExecutionBudget
    {
    public:
        struct Lease;
        ExecutionBudget();
        std::shared_ptr<Lease> Acquire();

    private:
        struct State;
        std::shared_ptr<State> m_state;
    };

    struct ServerOptions
    {
        std::wstring name;
        std::wstring version;
        std::function<std::wstring()> target;
        std::function<RequestPolicy()> policy;
        std::shared_ptr<ExecutionBudget> executions{ std::make_shared<ExecutionBudget>() };
    };

    // One pipe connection. The app marshals Receive/Close to its UI thread, as with RequestRun.
    // Consent and command execution are asynchronous; send may be called after Receive returns.
    // Close suppresses output, but the registry and command handlers must outlive unfinished
    // commands. No transport or app model is owned here.
    class Session
    {
    public:
        Session(_Inout_ CommandRegistry& registry, _In_ std::shared_ptr<ConsentStore> consent,
            _In_ ServerOptions options, _In_ std::wstring bridgeIdentity,
            _In_ std::function<void(std::wstring)> send);
        ~Session();
        Session(Session const&) = delete;
        Session& operator=(Session const&) = delete;
        void Receive(_In_ std::wstring_view message) noexcept;
        void Close() noexcept;

    private:
        struct State;
        std::shared_ptr<State> m_state;
    };

    // The catalog's schemas are reused, not independently reconstructed for MCP.
    std::wstring ToolsToJson(_In_ CommandRegistry const& registry, _In_ RequestPolicy const& policy,
        _In_ std::wstring const& target, _In_ bool modern);

    // Bounded newline framing shared by the pipe and stdio bridge. Feed rejects overlong lines,
    // NUL and non-UTF-8 data. Finish rejects a truncated last frame; Clear starts a new stream.
    class LineBuffer
    {
    public:
        bool Feed(_In_ std::string_view bytes, _Out_ std::vector<std::string>& lines);
        bool Finish() const noexcept { return m_pending.empty() && !m_failed; }
        void Clear() noexcept { m_pending.clear(); m_failed = false; }

    private:
        std::string m_pending;
        bool m_failed{};
    };
}
