// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "McpProtocol.h"
#include "McpMessages.h"
#include "CommandKitText.h"
#include "CommandRegistry.h"
#include <wil/resource.h>
#include <atomic>
#include <stdexcept>

namespace commandkit::mcp
{
    using namespace wire;

    struct ExecutionBudget::State
    {
        std::atomic<size_t> active{};
    };

    struct ExecutionBudget::Lease
    {
        std::shared_ptr<State> state;
        explicit Lease(_In_ std::shared_ptr<State> owner) : state(std::move(owner)) {}
        ~Lease() { --state->active; }
    };

    ExecutionBudget::ExecutionBudget() : m_state(std::make_shared<State>()) {}

    std::shared_ptr<ExecutionBudget::Lease> ExecutionBudget::Acquire()
    {
        auto count = m_state->active.load();
        do
        {
            if (count >= 64) { return {}; }
        } while (!m_state->active.compare_exchange_weak(count, count + 1));
        auto release = wil::scope_exit([&] { --m_state->active; });
        auto lease = std::make_shared<Lease>(m_state);
        release.release();
        return lease;
    }

    struct Session::State : std::enable_shared_from_this<State>
    {
        struct Pending
        {
            Message message;
            std::wstring target;
            RequestPolicy policy;
            std::shared_ptr<RequestRun> run;
            std::shared_ptr<ExecutionBudget::Lease> execution;
            bool canceled{}, executing{};
        };

        CommandRegistry& registry;
        std::shared_ptr<ConsentStore> consent;
        ServerOptions options;
        std::wstring bridge;
        std::function<void(std::wstring)> send;
        std::map<std::wstring, std::shared_ptr<Pending>> requests;
        ClientIdentity legacyClient;
        DWORD thread{ GetCurrentThreadId() };
        bool closed{}, initializing{}, initialized{}, ready{};

        State(_Inout_ CommandRegistry& commands, _In_ std::shared_ptr<ConsentStore> access,
            _In_ ServerOptions server, _In_ std::wstring identity, _In_ std::function<void(std::wstring)> output) :
            registry(commands), consent(std::move(access)), options(std::move(server)),
            bridge(std::move(identity)), send(std::move(output))
        {
            if (!consent || !options.target || !options.policy || options.name.empty() || options.version.empty() ||
                bridge.empty() || !send || !options.executions) { throw std::invalid_argument("Incomplete MCP server callbacks or identity."); }
        }

        bool Current(_In_ std::shared_ptr<Pending> const& pending) const
        {
            auto const found = requests.find(pending->message.key);
            return !closed && !pending->canceled && found != requests.end() && found->second == pending;
        }

        void SendError(_In_ Message const& message, _In_ int code, _In_ std::wstring_view key,
            _In_opt_ JsonObject const& data = nullptr)
        {
            if (!closed) { send(wire::Error(message.id, code, text::Get(key), data)); }
        }

        void Refuse(_In_ std::shared_ptr<Pending> const& pending, _In_ int code, _In_ std::wstring_view reason)
        {
            if (!Current(pending)) { return; }
            requests.erase(pending->message.key);
            if (pending->message.method == L"initialize") { initializing = false; }
            send(wire::Error(pending->message.id, code, reason));
        }

        void Reply(_In_ std::shared_ptr<Pending> const& pending, _In_ JsonObject result)
        {
            if (!Current(pending)) { return; }
            auto response = wire::Result(pending->message, result, options);
            if (winrt::to_string(response).size() > MaximumMessageBytes)
            {
                Refuse(pending, -33008, text::Get(L"McpResponseTooLarge"));
                return;
            }
            requests.erase(pending->message.key);
            send(std::move(response));
        }

        void Completed(_In_ std::shared_ptr<Pending> const& pending, _Inout_ RequestRun& run) noexcept
        {
            try
            {
                if (!Current(pending))
                {
                    auto const found = requests.find(pending->message.key);
                    if (found != requests.end() && found->second == pending) { requests.erase(found); }
                    return;
                }
                if (!consent->Approved(pending->message.client))
                {
                    Refuse(pending, -33001, text::Get(L"McpConsentDenied"));
                    return;
                }
                auto const code = run.Error().code;
                if (code == RequestErrorCode::UnknownCommand || code == RequestErrorCode::BadArgument)
                {
                    Refuse(pending, -32602, run.Error().message);
                    return;
                }
                if (code == RequestErrorCode::NotAllowed)
                {
                    Refuse(pending, -33001, run.Error().message);
                    return;
                }
                auto const content = run.ToJson();
                JsonObject item;
                item.Insert(L"type", JsonValue::CreateStringValue(L"text"));
                item.Insert(L"text", JsonValue::CreateStringValue(content));
                JsonArray items;
                items.Append(item);
                JsonObject result;
                result.Insert(L"content", items);
                result.Insert(L"structuredContent", JsonObject::Parse(content));
                result.Insert(L"isError", JsonValue::CreateBooleanValue(run.State() != RequestState::Done));
                Reply(pending, result);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                try { Refuse(pending, -32603, text::Get(L"McpInternalError")); }
                catch (...) { LOG_CAUGHT_EXCEPTION(); Close(); }
            }
        }

        RequestPolicy Policy(_In_ std::shared_ptr<Pending> const& pending)
        {
            auto policy = pending->policy;
            auto const weak = weak_from_this();
            auto const client = pending->message.client;
            policy.allow = [weak, client, allow = policy.allow](CommandInfo const& info) -> std::wstring
            {
                auto self = weak.lock();
                if (!self || self->closed || !self->consent->Approved(client)) { return text::Get(L"McpConsentDenied"); }
                return allow ? allow(info) : text::Get(L"McpEligibilityRequired");
            };
            policy.checkTarget = [weak, client, check = policy.checkTarget](std::wstring const& target) -> std::wstring
            {
                auto self = weak.lock();
                if (!self || self->closed || !self->consent->Approved(client)) { return text::Get(L"McpConsentDenied"); }
                return check ? check(target) : text::Get(L"McpEligibilityRequired");
            };
            return policy;
        }

        void Authorized(_In_ std::shared_ptr<Pending> const& pending, _In_ ConsentResult decision) noexcept
        {
            try
            {
                if (!Current(pending)) { return; }
                if (decision != ConsentResult::Allowed || !consent->Approved(pending->message.client))
                {
                    auto key = L"McpConsentDenied";
                    auto code = -33001;
                    switch (decision)
                    {
                    case ConsentResult::Disabled: key = L"McpDisabled"; code = -33002; break;
                    case ConsentResult::TimedOut: key = L"McpConsentTimedOut"; code = -33003; break;
                    case ConsentResult::Unavailable: key = L"McpConsentUnavailable"; break;
                    case ConsentResult::SaveFailed: key = L"McpConsentSaveFailed"; break;
                    default: break;
                    }
                    Refuse(pending, code, text::Get(key));
                    return;
                }
                auto const& message = pending->message;
                if (message.method == L"initialize")
                {
                    legacyClient = message.client;
                    initializing = false;
                    initialized = true;
                    Reply(pending, Initialization(options));
                }
                else if (message.method == L"tools/list")
                {
                    if (message.params.HasKey(L"cursor"))
                    {
                        Refuse(pending, -32602, text::Get(L"McpInvalidParams"));
                        return;
                    }
                    Reply(pending, JsonObject::Parse(ToolsToJson(registry, Policy(pending), pending->target, message.modern)));
                }
                else
                {
                    Request request;
                    RequestError error;
                    if (!wire::Call(message, pending->target, request, error))
                    {
                        Refuse(pending, -32602, error.message.empty() ? text::Get(L"McpInvalidParams") : error.message);
                        return;
                    }
                    // MCP names are registry IDs, never translated names or command-line aliases.
                    if (!registry.Find(request.steps.front().command))
                    {
                        Refuse(pending, -32602, text::Get(L"McpUnknownTool"));
                        return;
                    }
                    pending->execution = options.executions->Acquire();
                    if (!pending->execution)
                    {
                        Refuse(pending, -33006, text::Get(L"McpTooManyRequests"));
                        return;
                    }
                    auto const weak = weak_from_this();
                    pending->executing = true;
                    auto run = RequestRun::Start(registry, std::move(request), Policy(pending), Source::Api,
                        [weak, pending](RequestRun& finished)
                        {
                            auto release = wil::scope_exit([&]
                            {
                                pending->run.reset();
                                pending->execution.reset();
                            });
                            pending->executing = false;
                            if (auto self = weak.lock()) { self->Completed(pending, finished); }
                        });
                    if (pending->executing)
                    {
                        pending->run = std::move(run);
                        if (pending->canceled) { pending->run->Cancel(); }
                    }
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                if (!pending->run)
                {
                    pending->executing = false;
                    pending->execution.reset();
                    if (pending->canceled)
                    {
                        auto const found = requests.find(pending->message.key);
                        if (found != requests.end() && found->second == pending) { requests.erase(found); }
                    }
                }
                try { Refuse(pending, -32603, text::Get(L"McpInternalError")); }
                catch (...) { LOG_CAUGHT_EXCEPTION(); Close(); }
            }
        }

        void Cancel(_In_ std::wstring const& key)
        {
            auto const found = requests.find(key);
            if (found == requests.end()) { return; }
            auto pending = found->second;
            pending->canceled = true;
            if (!pending->executing) { requests.erase(found); }
            if (pending->message.method == L"initialize") { initializing = false; }
            if (pending->run) { pending->run->Cancel(); }
        }

        void Close() noexcept
        {
            if (closed) { return; }
            closed = true;
            auto pending = std::exchange(requests, {});
            for (auto& [key, request] : pending)
            {
                request->canceled = true;
                try { if (request->run) { request->run->Cancel(); } }
                catch (...) { LOG_CAUGHT_EXCEPTION(); }
            }
        }

        void Receive(_In_ std::wstring_view input)
        {
            if (closed) { return; }
            Message message;
            int error{};
            if (!wire::Read(input, message, error))
            {
                // A recognizable notification never gets a JSON-RPC response.
                if (!message.id && !message.method.empty()) { return; }
                SendError(message, error, error == -32700 ? L"McpParseError" :
                    error == -32602 ? L"McpInvalidParams" : L"McpInvalidRequest");
                return;
            }
            if (!message.id)
            {
                if (message.method == L"notifications/initialized" && initialized) { ready = true; }
                else if (message.method == CancellationMethod)
                {
                    auto const id = message.params.GetNamedValue(L"requestId", nullptr);
                    if (id && (id.ValueType() == JsonValueType::String || id.ValueType() == JsonValueType::Number))
                    {
                        Cancel(std::wstring{ id.Stringify() });
                    }
                }
                return;
            }
            if (!consent->Enabled()) { SendError(message, -33002, L"McpDisabled"); return; }
            if (requests.contains(message.key)) { SendError(message, -32600, L"McpDuplicateId"); return; }
            if (requests.size() >= 16) { SendError(message, -33006, L"McpTooManyRequests"); return; }
            if (message.modern)
            {
                std::wstring version;
                if (!Text(message.meta, L"io.modelcontextprotocol/protocolVersion", version) ||
                    !Object(message.meta, L"io.modelcontextprotocol/clientCapabilities"))
                {
                    SendError(message, -32602, L"McpMetadataRequired");
                    return;
                }
                if (version != ModernVersion)
                {
                    JsonArray supported;
                    supported.Append(JsonValue::CreateStringValue(ModernVersion));
                    JsonObject data;
                    data.Insert(L"supported", supported);
                    data.Insert(L"requested", JsonValue::CreateStringValue(version));
                    SendError(message, -32022, L"McpUnsupportedVersion", data);
                    return;
                }
            }
            if (message.method == L"ping")
            {
                send(wire::Result(message, JsonObject{}, options));
                return;
            }
            if (message.method == L"server/discover" && message.modern)
            {
                send(wire::Result(message, Discovery(options), options));
                return;
            }
            if (message.method == L"initialize" && !message.modern)
            {
                std::wstring version;
                if (!Text(message.params, L"protocolVersion", version) || version.empty() ||
                    !Object(message.params, L"capabilities") ||
                    !Identity(Object(message.params, L"clientInfo"), bridge, message.client))
                {
                    SendError(message, -32602, L"McpInvalidParams");
                    return;
                }
                if (initialized || initializing) { SendError(message, -32600, L"McpAlreadyInitialized"); return; }
            }
            else if (message.method == L"tools/list" || message.method == L"tools/call")
            {
                if (message.modern)
                {
                    if (!Identity(Object(message.meta, L"io.modelcontextprotocol/clientInfo"), bridge, message.client))
                    {
                        SendError(message, -33004, L"McpIdentityRequired");
                        return;
                    }
                }
                else
                {
                    if (!ready) { SendError(message, -32602, L"McpNotInitialized"); return; }
                    message.client = legacyClient;
                }
            }
            else { SendError(message, -32601, L"McpMethodNotFound"); return; }

            auto pending = std::make_shared<Pending>();
            pending->target = options.target();
            if (message.meta && message.meta.HasKey(TargetMetadata))
            {
                if (!Text(message.meta, TargetMetadata, pending->target) || pending->target.size() > 4096)
                {
                    SendError(message, -32602, L"McpInvalidParams");
                    return;
                }
            }
            pending->policy = options.policy();
            pending->message = std::move(message);
            requests.emplace(pending->message.key, pending);
            if (pending->message.method == L"initialize") { initializing = true; }
            auto const weak = weak_from_this();
            consent->Check(pending->message.client, [weak, pending](ConsentResult decision)
            {
                if (auto self = weak.lock()) { self->Authorized(pending, decision); }
            }, ConsentStore::Clock::now());
        }
    };

    _Use_decl_annotations_
    Session::Session(CommandRegistry& registry, std::shared_ptr<ConsentStore> consent, ServerOptions options,
        std::wstring bridgeIdentity, std::function<void(std::wstring)> send) :
        m_state(std::make_shared<State>(registry, std::move(consent), std::move(options), std::move(bridgeIdentity), std::move(send)))
    {
    }

    Session::~Session() { Close(); }

    _Use_decl_annotations_
    void Session::Receive(std::wstring_view message) noexcept
    {
        auto state = m_state;
        if (state->thread != GetCurrentThreadId()) { LOG_HR(E_UNEXPECTED); return; }
        try { state->Receive(message); }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            try { state->SendError({}, -32603, L"McpInternalError"); }
            catch (...) { LOG_CAUGHT_EXCEPTION(); }
            state->Close();
        }
    }

    void Session::Close() noexcept
    {
        if (m_state->thread != GetCurrentThreadId()) { LOG_HR(E_UNEXPECTED); return; }
        m_state->Close();
    }
}
