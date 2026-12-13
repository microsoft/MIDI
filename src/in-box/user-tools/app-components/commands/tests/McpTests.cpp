// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "CommandRegistry.h"
#include "McpProtocol.h"
#include "McpPipe.h"
#include "McpControl.h"
#include "McpDispatch.h"
#include <array>
#include <coroutine>
#include <stdexcept>
#include <wil/cppwinrt.h>
#include <wil/resource.h>
#include <winrt/Windows.Foundation.Collections.h>

using namespace commandkit;
using namespace commandkit::mcp;
using namespace winrt::Windows::Data::Json;
namespace mcpdetail = commandkit::mcp::detail;

namespace
{
    ClientIdentity Client() { return { L"Test client", L"1", L"test-bridge.exe|test-host.exe" }; }

    struct FakeControlLease final : ControlLease
    {
        explicit FakeControlLease(_In_ std::shared_ptr<bool> state) : occupied(std::move(state)) { *occupied = true; }
        ~FakeControlLease() override { *occupied = false; }
        std::shared_ptr<bool> occupied;
    };

    struct ConsentFixture
    {
        std::vector<uint64_t> prompts;
        std::vector<ConsentResult> results;
        std::wstring saved;
        bool failSave{};
        std::shared_ptr<ConsentStore> store = std::make_shared<ConsentStore>(
            [this](uint64_t token, ClientIdentity const&) { prompts.push_back(token); },
            [this](std::wstring const& json)
            {
                if (failSave) { throw std::runtime_error("Expected persistence failure."); }
                saved = json;
            });

        void Check(_In_ ClientIdentity client = Client(), _In_ ConsentStore::Clock::time_point now = {})
        {
            store->Check(std::move(client), [this](ConsentResult result) { results.push_back(result); }, now);
        }
    };

    struct Gate
    {
        std::coroutine_handle<> waiting;
        bool await_ready() const noexcept { return false; }
        void await_suspend(_In_ std::coroutine_handle<> handle) noexcept { waiting = handle; }
        void await_resume() const noexcept {}
        void Open() { auto handle = std::exchange(waiting, {}); VERIFY_IS_TRUE(static_cast<bool>(handle)); handle.resume(); }
    };

    struct FakeUndo : IUndo
    {
        int begun{}, ended{}, canceled{};
        void Begin(_In_ std::wstring const&) override { ++begun; }
        void End() override { ++ended; }
        void Cancel() override { ++canceled; }
    };

    struct ProtocolFixture
    {
        ConsentFixture access;
        FakeUndo undo;
        CommandRegistry registry;
        std::wstring target{ L"song-1" };
        int changed{};
        Gate gate;
        Gate* nextGate{ &gate };
        std::vector<JsonObject> responses;
        ServerOptions options;
        std::unique_ptr<Session> session;

        ProtocolFixture()
        {
            registry.SetUndo(&undo);
            CommandInfo read;
            read.id = L"test.read";
            read.name = L"Read the test value";
            read.description = L"Returns a fake value.";
            VERIFY_IS_TRUE(registry.Register(read, [](Context&) -> Task { co_return Value(7); }));
            CommandInfo edit;
            edit.id = L"test.edit";
            edit.name = L"Edit the test value";
            edit.changesProject = true;
            ParamInfo number;
            number.name = L"Count";
            number.kind = ParamKind::Any;
            number.exactKind = ParamKind::Int;
            number.min = 1;
            number.max = 8;
            edit.params.push_back(number);
            VERIFY_IS_TRUE(registry.Register(edit, [this](Context& context) -> Task
            {
                auto value = co_await context.Ask(L"Count");
                changed = static_cast<int>(value.AsInt());
                co_return value;
            }));
            CommandInfo operation;
            operation.id = L"test.operation";
            operation.name = L"No undo";
            VERIFY_IS_TRUE(registry.Register(operation, [this] { ++changed; }));
            CommandInfo dialog;
            dialog.id = L"test.dialog";
            dialog.name = L"Needs a dialog";
            dialog.hasDialog = true;
            VERIFY_IS_TRUE(registry.Register(dialog, [this] { ++changed; }));
            CommandInfo wait;
            wait.id = L"test.wait";
            wait.name = L"Wait for a fake result";
            VERIFY_IS_TRUE(registry.Register(wait, [this](Context&) -> Task
            {
                co_await *nextGate;
                co_return Value(9);
            }));
            options.name = L"test-server";
            options.version = L"1";
            options.target = [this] { return target; };
            options.policy = [this]
            {
                RequestPolicy policy;
                policy.checkTarget = [this](std::wstring const& requested)
                {
                    return requested == target ? std::wstring{} : std::wstring{ L"The target changed." };
                };
                policy.allow = [](CommandInfo const& info)
                {
                    return info.id == L"test.read" || info.id == L"test.edit" || info.id == L"test.wait" || info.id == L"test.dialog" ?
                        std::wstring{} : std::wstring{ L"This operation has no undo support." };
                };
                return policy;
            };
            Reopen();
            access.store->SetEnabled(true);
        }

        void Reopen()
        {
            session.reset();
            session = std::make_unique<Session>(registry, access.store, options, Client().bridgeIdentity,
                [this](std::wstring response) { responses.push_back(JsonObject::Parse(response)); });
        }

        void Modern(_In_ std::wstring_view method, _In_ int id = 1, _In_ std::wstring_view arguments = L"{}",
            _In_ std::wstring_view version = ModernVersion)
        {
            auto params = JsonObject::Parse(winrt::hstring{ arguments });
            JsonObject info;
            info.Insert(L"name", JsonValue::CreateStringValue(Client().name));
            info.Insert(L"version", JsonValue::CreateStringValue(Client().version));
            JsonObject meta;
            meta.Insert(L"io.modelcontextprotocol/protocolVersion", JsonValue::CreateStringValue(winrt::hstring{ version }));
            meta.Insert(L"io.modelcontextprotocol/clientCapabilities", JsonObject{});
            meta.Insert(L"io.modelcontextprotocol/clientInfo", info);
            params.Insert(L"_meta", meta);
            JsonObject request;
            request.Insert(L"jsonrpc", JsonValue::CreateStringValue(L"2.0"));
            request.Insert(L"id", JsonValue::CreateNumberValue(id));
            request.Insert(L"method", JsonValue::CreateStringValue(winrt::hstring{ method }));
            request.Insert(L"params", params);
            session->Receive(request.Stringify());
        }

        void Approve() { VERIFY_IS_FALSE(access.prompts.empty()); access.store->Resolve(access.prompts.back(), true); }
        void Cancel(_In_ int id)
        {
            JsonObject request, params;
            request.Insert(L"jsonrpc", JsonValue::CreateStringValue(L"2.0"));
            request.Insert(L"method", JsonValue::CreateStringValue(CancellationMethod));
            params.Insert(L"requestId", JsonValue::CreateNumberValue(id));
            request.Insert(L"params", params);
            session->Receive(request.Stringify());
        }
        int Error() const { return static_cast<int>(responses.back().GetNamedObject(L"error").GetNamedNumber(L"code")); }
        JsonObject Result() const { return responses.back().GetNamedObject(L"result"); }
    };
}

class McpTests : public WEX::TestClass<McpTests>
{
public:
    TEST_CLASS(McpTests);

    TEST_METHOD(ControlOwnershipRefusesSecondInstanceAndReloadsOnlyAfterAcquiring)
    {
        auto occupied = std::make_shared<bool>(false);
        auto acquire = [occupied]() -> std::shared_ptr<ControlLease>
        {
            return *occupied ? nullptr : std::make_shared<FakeControlLease>(occupied);
        };
        std::wstring saved{ L"first approval" }, firstCache, secondCache, reopenedCache;
        ControlOwner first, second;
        VERIFY_IS_TRUE(first.Start(acquire, [&] { firstCache = saved; }));
        VERIFY_IS_FALSE(second.Start(acquire, [&] { secondCache = saved; }));
        VERIFY_IS_TRUE(secondCache.empty());
        VERIFY_THROWS(second.Run([&] { saved.clear(); }), std::logic_error);
        first.Run([&] { saved = L"changed approval"; });
        first.Close();
        VERIFY_THROWS(second.Start(acquire, [&] { secondCache = saved; }), std::logic_error);
        VERIFY_THROWS(second.Run([&] { saved.clear(); }), std::logic_error);
        ControlOwner reopened;
        VERIFY_IS_TRUE(reopened.Start(acquire, [&] { reopenedCache = saved; }));
        VERIFY_ARE_EQUAL(std::wstring{ L"first approval" }, firstCache);
        VERIFY_ARE_EQUAL(std::wstring{ L"changed approval" }, reopenedCache);
    }

    TEST_METHOD(ControlCloseRefusesLateWritesAndFailedLoadKeepsTheLease)
    {
        auto occupied = std::make_shared<bool>(false);
        auto acquire = [occupied]() -> std::shared_ptr<ControlLease>
        {
            return *occupied ? nullptr : std::make_shared<FakeControlLease>(occupied);
        };
        ControlOwner owner;
        VERIFY_THROWS(owner.Start(acquire, [] { throw std::runtime_error("Invalid saved approval."); }), std::runtime_error);
        VERIFY_IS_TRUE(owner.Owns());
        int writes{};
        auto lateSave = [&] { owner.Run([&] { ++writes; }); };
        owner.Run([&]
        {
            owner.Close();
            VERIFY_IS_FALSE(owner.Owns());
            ControlOwner other;
            VERIFY_IS_FALSE(other.Start(acquire, [] {}));
            VERIFY_THROWS(lateSave(), std::logic_error);
        });
        VERIFY_IS_FALSE(*occupied);
        VERIFY_THROWS(lateSave(), std::logic_error);
        VERIFY_ARE_EQUAL(0, writes);
        ControlOwner next;
        VERIFY_IS_TRUE(next.Start(acquire, [] {}));
    }

    TEST_METHOD(ConsentStartsOffAndSharesOnePromptPerIdentity)
    {
        ConsentFixture f;
        f.Check();
        VERIFY_IS_TRUE(f.results.back() == ConsentResult::Disabled);
        VERIFY_IS_TRUE(f.prompts.empty());
        f.store->SetEnabled(true);
        f.Check();
        f.Check();
        VERIFY_ARE_EQUAL(size_t{ 1 }, f.prompts.size());
        f.store->Resolve(f.prompts.front(), true);
        VERIFY_IS_TRUE(f.results[1] == ConsentResult::Allowed && f.results[2] == ConsentResult::Allowed);
        VERIFY_IS_TRUE(f.store->Approved(Client()));
        VERIFY_IS_FALSE(f.saved.empty());
    }

    TEST_METHOD(ApprovalsPersistButDoNotEnableAccess)
    {
        ConsentFixture f;
        f.store->SetEnabled(true);
        f.Check();
        f.store->Resolve(f.prompts.front(), true);
        ConsentFixture restored;
        restored.store->Load(f.saved);
        VERIFY_IS_FALSE(restored.store->Approved(Client()));
        restored.store->SetEnabled(true);
        restored.Check();
        VERIFY_IS_TRUE(restored.results.back() == ConsentResult::Allowed);
        VERIFY_IS_TRUE(restored.prompts.empty());
        auto other = Client();
        other.bridgeIdentity = L"other.exe";
        restored.Check(other);
        VERIFY_ARE_EQUAL(size_t{ 1 }, restored.prompts.size());
    }

    TEST_METHOD(ConsentTimeoutDisableAndRevokeInvalidateOldPromptTokens)
    {
        ConsentFixture f;
        f.store->SetEnabled(true);
        f.Check();
        auto const first = f.prompts.back();
        f.store->Expire(ConsentStore::Clock::time_point{} + std::chrono::seconds(60));
        VERIFY_IS_TRUE(f.results.back() == ConsentResult::TimedOut);
        f.store->Resolve(first, true);
        VERIFY_IS_FALSE(f.store->Approved(Client()));
        f.Check();
        auto const second = f.prompts.back();
        f.store->SetEnabled(false);
        f.store->SetEnabled(true);
        f.store->Resolve(second, true);
        VERIFY_IS_FALSE(f.store->Approved(Client()));
        f.Check();
        auto const third = f.prompts.back();
        f.store->RevokeAll();
        f.store->Resolve(third, true);
        VERIFY_IS_FALSE(f.store->Approved(Client()));
        VERIFY_IS_TRUE(f.results.back() == ConsentResult::Denied);
    }

    TEST_METHOD(FailedPersistenceDoesNotGrantAndDoesNotUndoRevocation)
    {
        ConsentFixture f;
        f.store->SetEnabled(true);
        f.Check();
        f.failSave = true;
        f.store->Resolve(f.prompts.back(), true);
        VERIFY_IS_TRUE(f.results.back() == ConsentResult::SaveFailed);
        VERIFY_IS_FALSE(f.store->Approved(Client()));
        f.failSave = false;
        f.Check();
        f.store->Resolve(f.prompts.back(), true);
        f.failSave = true;
        VERIFY_THROWS(f.store->Revoke(Client()), std::runtime_error);
        VERIFY_IS_FALSE(f.store->Approved(Client()));
    }

    TEST_METHOD(ReentrantPromptCanDecideImmediatelyAndDisableKeepsNewPrompts)
    {
        std::shared_ptr<ConsentStore> store;
        bool allowed{};
        store = std::make_shared<ConsentStore>(
            [&](uint64_t token, ClientIdentity const&) { store->Resolve(token, true); },
            [](std::wstring const&) {});
        store->SetEnabled(true);
        store->Check(Client(), [&](ConsentResult result) { allowed = result == ConsentResult::Allowed; }, {});
        VERIFY_IS_TRUE(allowed);

        uint64_t latest{};
        store = std::make_shared<ConsentStore>(
            [&](uint64_t token, ClientIdentity const&) { latest = token; }, [](std::wstring const&) {});
        store->SetEnabled(true);
        store->Check(Client(), [&](ConsentResult result)
        {
            VERIFY_IS_TRUE(result == ConsentResult::Disabled);
            store->SetEnabled(true);
            store->Check(Client(), [](ConsentResult) {}, {});
        }, {});
        auto old = latest;
        store->SetEnabled(false);
        VERIFY_IS_FALSE(store->Pending(old));
        VERIFY_IS_TRUE(store->Pending(latest));
    }

    TEST_METHOD(PendingConsentAndMessageFramingHaveHardLimits)
    {
        ConsentFixture f;
        f.store->SetEnabled(true);
        for (int i = 0; i < 9; ++i)
        {
            auto client = Client();
            client.name += std::to_wstring(i);
            f.Check(client);
        }
        VERIFY_ARE_EQUAL(size_t{ 8 }, f.prompts.size());
        VERIFY_IS_TRUE(f.results.back() == ConsentResult::Unavailable);
        LineBuffer buffer;
        std::vector<std::string> lines;
        VERIFY_IS_TRUE(buffer.Feed("{\"x\":\"\xe2", lines));
        VERIFY_IS_TRUE(lines.empty());
        VERIFY_IS_TRUE(buffer.Feed("\x82\xac\"}\r\n{}\n", lines));
        VERIFY_ARE_EQUAL(size_t{ 2 }, lines.size());
        VERIFY_IS_TRUE(buffer.Finish());
        VERIFY_IS_FALSE(buffer.Feed("\xc0\xaf\n", lines));
        VERIFY_IS_FALSE(buffer.Feed("{}\n", lines));
        buffer.Clear();
        VERIFY_IS_TRUE(buffer.Feed("{", lines));
        VERIFY_IS_FALSE(buffer.Finish());
        buffer.Clear();
        VERIFY_IS_FALSE(buffer.Feed(std::string(MaximumMessageBytes + 1, 'x'), lines));
    }

    TEST_METHOD(RevocationDuringPersistenceCannotRestoreAStaleApproval)
    {
        std::shared_ptr<ConsentStore> store;
        uint64_t token{};
        bool revoke{ true };
        ConsentResult decision{ ConsentResult::Allowed };
        std::wstring saved;
        store = std::make_shared<ConsentStore>(
            [&](uint64_t value, ClientIdentity const&) { token = value; },
            [&](std::wstring const& json)
            {
                if (std::exchange(revoke, false)) { store->RevokeAll(); }
                saved = json;
            });
        store->SetEnabled(true);
        store->Check(Client(), [&](ConsentResult result) { decision = result; }, {});
        store->Resolve(token, true);
        VERIFY_IS_FALSE(store->Approved(Client()));
        VERIFY_IS_TRUE(decision == ConsentResult::Denied);
        VERIFY_ARE_EQUAL(0u, JsonObject::Parse(saved).GetNamedArray(L"clients").Size());
    }

    TEST_METHOD(BridgeFramingNamesAndIdentityCannotChooseAnotherPipe)
    {
        VERIFY_ARE_EQUAL(std::wstring{ LR"(\\.\pipe\Microsoft.WindowsMidi.midi-sequencer.Mcp.S-1-5-21-1)" },
            PipeName(L"midi-sequencer", L"S-1-5-21-1"));
        VERIFY_THROWS(PipeName(L"..\\other", L"S-1-5-21-1"), std::invalid_argument);
        VERIFY_THROWS(PipeName(L"app", L"S-1-5\\other"), std::invalid_argument);
        VERIFY_ARE_EQUAL(std::wstring{ L"Global\\Microsoft.WindowsMidi.midi-sequencer.Mcp.S-1-5-21-1.Control" },
            ControlName(L"midi-sequencer", L"S-1-5-21-1"));
        VERIFY_THROWS(ControlName(L"..\\other", L"S-1-5-21-1"), std::invalid_argument);
        VERIFY_THROWS(ControlName(L"app", L"S-1-5\\other"), std::invalid_argument);
        std::wstring identity;
        VERIFY_IS_TRUE(ReadBridgeGreeting(BridgeGreeting(LR"(C:\Test\host.exe)"), LR"(C:\Test\bridge.exe)", identity));
        VERIFY_ARE_EQUAL(std::wstring{ LR"(C:\Test\bridge.exe)" }, std::wstring{ JsonObject::Parse(identity).GetNamedString(L"executable") });
        VERIFY_IS_FALSE(ReadBridgeGreeting(LR"({"bridge":2,"host":"fake"})", L"bridge.exe", identity));
        VERIFY_IS_TRUE(identity.empty());
        VERIFY_IS_TRUE(BridgeOutputValid(LR"({"jsonrpc":"2.0","id":1,"result":{}})"));
        VERIFY_IS_FALSE(BridgeOutputValid(L"Diagnostics don't belong on stdout."));
        VERIFY_IS_FALSE(BridgeOutputValid(LR"({"jsonrpc":"2.0","id":1,"result":{},"error":{}})"));
        VERIFY_IS_FALSE(BridgeOutputValid(LR"({"jsonrpc":"2.0","id":1,"error":{}})"));
        VERIFY_IS_FALSE(BridgeOutputValid(LR"({"jsonrpc":"2.0","id":null,"result":{}})"));
    }

    TEST_METHOD(UndrainedDispatchRejectsUnexposedConnectionChurn)
    {
        std::vector<std::function<void()>> callbacks;
        int connected{}, closed{};
        mcpdetail::PipeDispatchQueue queue{ [&](std::function<void()> action)
            {
                callbacks.push_back(std::move(action));
                return true;
            } };
        auto connect = [&](std::wstring_view greeting)
        {
            std::wstring identity;
            mcpdetail::PipeDispatchQueue::Ticket ticket;
            if (ReadBridgeGreeting(greeting, L"test-bridge.exe", identity))
            {
                ticket = queue.Connect([&] { ++connected; }, [&] { ++closed; });
            }
            VERIFY_IS_TRUE(queue.Retire(ticket));
        };
        for (int i = 0; i < 1000; ++i) { connect(L"invalid greeting"); }
        VERIFY_IS_TRUE(callbacks.empty());
        auto const greeting = BridgeGreeting(L"test-host.exe");
        for (int i = 0; i < 1000; ++i) { connect(greeting); }
        VERIFY_ARE_EQUAL(size_t{ 8 }, callbacks.size());
        for (auto& action : std::exchange(callbacks, {})) { action(); }
        VERIFY_ARE_EQUAL(0, connected);
        VERIFY_ARE_EQUAL(0, closed);
        auto ticket = queue.Connect([&] { ++connected; }, [&] { ++closed; });
        VERIFY_IS_TRUE(static_cast<bool>(ticket));
        for (auto& action : std::exchange(callbacks, {})) { action(); }
        VERIFY_ARE_EQUAL(1, connected);
        VERIFY_IS_TRUE(queue.Retire(ticket));
        for (auto& action : std::exchange(callbacks, {})) { action(); }
        VERIFY_ARE_EQUAL(1, closed);
    }

    TEST_METHOD(SaturatedDispatchReservesExactlyOneCleanupPerExposedPeer)
    {
        std::vector<std::function<void()>> callbacks;
        std::array<int, 4> connected{}, closed{};
        std::array<mcpdetail::PipeDispatchQueue::Ticket, 4> peers;
        mcpdetail::PipeDispatchQueue queue{ [&](std::function<void()> action)
            {
                callbacks.push_back(std::move(action));
                return true;
            } };
        for (size_t i = 0; i < peers.size(); ++i)
        {
            peers[i] = queue.Connect([&, i] { ++connected[i]; }, [&, i] { ++closed[i]; });
            VERIFY_IS_TRUE(static_cast<bool>(peers[i]));
        }
        for (auto& action : std::exchange(callbacks, {})) { action(); }
        for (auto value : connected) { VERIFY_ARE_EQUAL(1, value); }
        int messages{};
        for (size_t i = 0; i < 60; ++i)
        {
            VERIFY_IS_TRUE(queue.Post(peers[i % peers.size()], [&] { ++messages; }));
        }
        VERIFY_IS_FALSE(queue.Post(peers[0], [&] { ++messages; }));
        for (auto const& peer : peers)
        {
            VERIFY_IS_TRUE(queue.Retire(peer));
            VERIFY_IS_TRUE(queue.Retire(peer));
        }
        for (int i = 0; i < 1000; ++i)
        {
            VERIFY_IS_FALSE(static_cast<bool>(queue.Connect([] {}, [] {})));
        }
        VERIFY_ARE_EQUAL(size_t{ 64 }, callbacks.size());
        for (auto& action : std::exchange(callbacks, {})) { action(); }
        VERIFY_ARE_EQUAL(0, messages);
        for (auto value : closed) { VERIFY_ARE_EQUAL(1, value); }
        auto ticket = queue.Connect([&] { ++messages; }, [&] { ++messages; });
        VERIFY_IS_TRUE(static_cast<bool>(ticket));
        VERIFY_IS_TRUE(queue.Retire(ticket));
        queue.Stop();
        for (auto& action : std::exchange(callbacks, {})) { action(); }
        VERIFY_ARE_EQUAL(0, messages);
        VERIFY_IS_FALSE(static_cast<bool>(queue.Connect([] {}, [] {})));
    }

    TEST_METHOD(ModernDiscoveryNeedsNoConsentButNegotiatesVersion)
    {
        ProtocolFixture f;
        f.Modern(L"server/discover");
        VERIFY_IS_TRUE(f.access.prompts.empty());
        VERIFY_ARE_EQUAL(std::wstring{ L"complete" }, std::wstring{ f.Result().GetNamedString(L"resultType") });
        VERIFY_ARE_EQUAL(2u, f.Result().GetNamedArray(L"supportedVersions").Size());
        f.Modern(L"server/discover", 2, L"{}", L"unknown");
        VERIFY_ARE_EQUAL(-32022, f.Error());
        VERIFY_ARE_EQUAL(std::wstring{ L"unknown" },
            std::wstring{ f.responses.back().GetNamedObject(L"error").GetNamedObject(L"data").GetNamedString(L"requested") });
        f.access.store->SetEnabled(false);
        f.Modern(L"server/discover", 3);
        VERIFY_ARE_EQUAL(-33002, f.Error());
    }

    TEST_METHOD(ApprovalStorageRejectsDeepJsonBeforeParsing)
    {
        ConsentFixture f;
        std::wstring nested(40, L'[');
        nested += L"0";
        nested += std::wstring(40, L']');
        VERIFY_THROWS(f.store->Load(nested), std::invalid_argument);
        VERIFY_IS_TRUE(f.store->Approvals().empty());
    }

    TEST_METHOD(ToolsReuseTypedSchemasAndExcludeDialogsAndUnsupportedMutations)
    {
        ProtocolFixture f;
        f.Modern(L"tools/list");
        VERIFY_IS_TRUE(f.responses.empty());
        f.Approve();
        auto tools = f.Result().GetNamedArray(L"tools");
        VERIFY_ARE_EQUAL(3u, tools.Size());
        auto schema = tools.GetObjectAt(1).GetNamedObject(L"inputSchema");
        auto count = schema.GetNamedObject(L"properties").GetNamedObject(L"Count");
        VERIFY_ARE_EQUAL(std::wstring{ L"integer" }, std::wstring{ count.GetNamedString(L"type") });
        VERIFY_ARE_EQUAL(1.0, count.GetNamedNumber(L"minimum"));
        VERIFY_ARE_EQUAL(8.0, count.GetNamedNumber(L"maximum"));
        VERIFY_IS_FALSE(schema.GetNamedBoolean(L"additionalProperties"));
        f.Modern(L"tools/call", 2, LR"({"name":"test.operation"})");
        VERIFY_ARE_EQUAL(-33001, f.Error());
        f.Modern(L"tools/call", 3, LR"({"name":"test.dialog"})");
        VERIFY_ARE_EQUAL(-33001, f.Error());
        VERIFY_ARE_EQUAL(0, f.changed);
    }

    TEST_METHOD(CallsKeepPreflightUndoAndStructuredResults)
    {
        ProtocolFixture f;
        f.Modern(L"tools/call", 1, LR"({"name":"test.edit","arguments":{"Count":9}})");
        f.Approve();
        VERIFY_ARE_EQUAL(-32602, f.Error());
        VERIFY_ARE_EQUAL(0, f.changed);
        VERIFY_ARE_EQUAL(0, f.undo.begun);
        f.Modern(L"tools/call", 2, LR"({"name":"test.edit","arguments":{"Count":3}})");
        VERIFY_IS_FALSE(f.Result().GetNamedBoolean(L"isError"));
        VERIFY_ARE_EQUAL(std::wstring{ L"done" }, std::wstring{ f.Result().GetNamedObject(L"structuredContent").GetNamedString(L"status") });
        VERIFY_ARE_EQUAL(3, f.changed);
        VERIFY_ARE_EQUAL(1, f.undo.begun);
        VERIFY_ARE_EQUAL(1, f.undo.ended);
        VERIFY_ARE_EQUAL(0, f.undo.canceled);
    }

    TEST_METHOD(TargetIsRecheckedAfterConsentAndUnknownToolsDoNotRun)
    {
        ProtocolFixture f;
        f.Modern(L"tools/call", 1, LR"({"name":"test.edit","arguments":{"Count":3}})");
        f.target = L"song-2";
        f.Approve();
        VERIFY_IS_TRUE(f.Result().GetNamedBoolean(L"isError"));
        VERIFY_ARE_EQUAL(0, f.changed);
        f.Modern(L"tools/call", 2, LR"({"name":"Edit the test value","arguments":{"Count":3}})");
        VERIFY_ARE_EQUAL(-32602, f.Error());
        VERIFY_ARE_EQUAL(0, f.changed);
    }

    TEST_METHOD(LegacyInitializationWaitsForConsentAndInitializedNotification)
    {
        ProtocolFixture f;
        f.session->Receive(LR"({"jsonrpc":"2.0","id":"hello","method":"initialize","params":{"protocolVersion":"old","capabilities":{},"clientInfo":{"name":"Test client","version":"1"}}})");
        VERIFY_IS_TRUE(f.responses.empty());
        f.Approve();
        VERIFY_ARE_EQUAL(std::wstring{ LegacyVersion }, std::wstring{ f.Result().GetNamedString(L"protocolVersion") });
        VERIFY_IS_FALSE(f.Result().HasKey(L"resultType"));
        f.session->Receive(LR"({"jsonrpc":"2.0","id":2,"method":"tools/list"})");
        VERIFY_ARE_EQUAL(-32602, f.Error());
        auto const before = f.responses.size();
        f.session->Receive(LR"({"jsonrpc":"2.0","method":"notifications/initialized"})");
        VERIFY_ARE_EQUAL(before, f.responses.size());
        f.session->Receive(LR"({"jsonrpc":"2.0","id":3,"method":"tools/list"})");
        VERIFY_ARE_EQUAL(3u, f.Result().GetNamedArray(L"tools").Size());
    }

    TEST_METHOD(DeniedAndUnansweredConsentReturnErrorsWithoutRunningCommands)
    {
        ProtocolFixture f;
        f.Modern(L"tools/call", 1, LR"({"name":"test.edit","arguments":{"Count":3}})");
        f.access.store->Resolve(f.access.prompts.back(), false);
        VERIFY_ARE_EQUAL(-33001, f.Error());
        f.Modern(L"tools/call", 2, LR"({"name":"test.edit","arguments":{"Count":3}})");
        f.access.store->Expire(ConsentStore::Clock::now() + std::chrono::seconds(61));
        VERIFY_ARE_EQUAL(-33003, f.Error());
        VERIFY_ARE_EQUAL(0, f.changed);
    }

    TEST_METHOD(CancelBeforeConsentAndDuringExecutionDoesNotResurrectResponses)
    {
        ProtocolFixture f;
        f.Modern(L"tools/call", 1, LR"({"name":"test.edit","arguments":{"Count":3}})");
        f.Cancel(1);
        f.Approve();
        VERIFY_IS_TRUE(f.responses.empty());
        VERIFY_ARE_EQUAL(0, f.changed);
        f.Modern(L"tools/call", 2, LR"({"name":"test.wait"})");
        VERIFY_IS_TRUE(static_cast<bool>(f.gate.waiting));
        f.Cancel(2);
        f.gate.Open();
        VERIFY_IS_TRUE(f.responses.empty());
    }

    TEST_METHOD(CloseDropsLateConsentAndCommandCompletion)
    {
        ProtocolFixture f;
        f.Modern(L"tools/list");
        f.session->Close();
        f.Approve();
        VERIFY_IS_TRUE(f.responses.empty());
        ProtocolFixture busy;
        busy.Modern(L"tools/call", 1, LR"({"name":"test.wait"})");
        busy.Approve();
        busy.session.reset();
        busy.gate.Open();
        VERIFY_IS_TRUE(busy.responses.empty());
    }

    TEST_METHOD(CanceledExecutionsKeepCapacityAndIdsUntilCompletion)
    {
        ProtocolFixture f;
        std::array<Gate, 17> gates;
        auto cleanup = wil::scope_exit([&]
        {
            f.session->Close();
            for (auto& gate : gates) { if (gate.waiting) { gate.Open(); } }
        });
        f.Modern(L"tools/list");
        f.Approve();
        f.responses.clear();
        for (size_t i = 0; i < 16; ++i)
        {
            f.nextGate = &gates[i];
            f.Modern(L"tools/call", static_cast<int>(i + 100), LR"({"name":"test.wait"})");
            VERIFY_IS_TRUE(static_cast<bool>(gates[i].waiting));
            f.Cancel(static_cast<int>(i + 100));
        }
        VERIFY_IS_TRUE(f.responses.empty());
        f.Modern(L"tools/call", 100, LR"({"name":"test.read"})");
        VERIFY_ARE_EQUAL(-32600, f.Error());
        f.Modern(L"tools/call", 200, LR"({"name":"test.read"})");
        VERIFY_ARE_EQUAL(-33006, f.Error());
        auto count = f.responses.size();
        gates[0].Open();
        VERIFY_ARE_EQUAL(count, f.responses.size());
        f.nextGate = &gates[16];
        f.Modern(L"tools/call", 100, LR"({"name":"test.wait"})");
        VERIFY_IS_TRUE(static_cast<bool>(gates[16].waiting));
        f.Modern(L"tools/call", 201, LR"({"name":"test.read"})");
        VERIFY_ARE_EQUAL(-33006, f.Error());
        count = f.responses.size();
        for (size_t i = 1; i < 16; ++i) { gates[i].Open(); }
        VERIFY_ARE_EQUAL(count, f.responses.size());
        gates[16].Open();
        VERIFY_ARE_EQUAL(count + 1, f.responses.size());
        VERIFY_ARE_EQUAL(100.0, f.responses.back().GetNamedNumber(L"id"));
        VERIFY_IS_FALSE(f.Result().GetNamedBoolean(L"isError"));
        f.Modern(L"tools/call", 100, LR"({"name":"test.read"})");
        VERIFY_IS_FALSE(f.Result().GetNamedBoolean(L"isError"));
    }

    TEST_METHOD(ClosedConnectionsRetainSharedExecutionBudgetUntilCompletion)
    {
        ProtocolFixture f;
        std::array<Gate, 65> gates;
        auto cleanup = wil::scope_exit([&]
        {
            f.session->Close();
            for (auto& gate : gates) { if (gate.waiting) { gate.Open(); } }
        });
        f.Modern(L"tools/list");
        f.Approve();
        f.responses.clear();
        for (size_t i = 0; i < 64; ++i)
        {
            if (i != 0 && i % 16 == 0) { f.Reopen(); }
            f.nextGate = &gates[i];
            f.Modern(L"tools/call", static_cast<int>(i), LR"({"name":"test.wait"})");
            VERIFY_IS_TRUE(static_cast<bool>(gates[i].waiting));
            f.Cancel(static_cast<int>(i));
        }
        f.Reopen();
        VERIFY_IS_TRUE(f.responses.empty());
        f.Modern(L"tools/call", 100, LR"({"name":"test.read"})");
        VERIFY_ARE_EQUAL(-33006, f.Error());
        auto count = f.responses.size();
        gates[0].Open();
        VERIFY_ARE_EQUAL(count, f.responses.size());
        f.nextGate = &gates[64];
        f.Modern(L"tools/call", 101, LR"({"name":"test.wait"})");
        VERIFY_IS_TRUE(static_cast<bool>(gates[64].waiting));
        f.Modern(L"tools/call", 102, LR"({"name":"test.read"})");
        VERIFY_ARE_EQUAL(-33006, f.Error());
        count = f.responses.size();
        for (size_t i = 1; i < 64; ++i) { gates[i].Open(); }
        VERIFY_ARE_EQUAL(count, f.responses.size());
        f.Reopen();
        gates[64].Open();
        VERIFY_ARE_EQUAL(count, f.responses.size());
        f.Modern(L"tools/call", 103, LR"({"name":"test.read"})");
        VERIFY_IS_FALSE(f.Result().GetNamedBoolean(L"isError"));
    }

    TEST_METHOD(RevocationDuringAReadDoesNotReturnItsResult)
    {
        ProtocolFixture f;
        f.Modern(L"tools/call", 1, LR"({"name":"test.wait"})");
        f.Approve();
        f.access.store->Revoke(Client());
        f.gate.Open();
        VERIFY_ARE_EQUAL(-33001, f.Error());
        VERIFY_IS_FALSE(f.responses.back().HasKey(L"result"));
    }

    TEST_METHOD(MalformedRequestsUnknownMethodsAndNotificationsAreHandled)
    {
        ProtocolFixture f;
        f.session->Receive(L"{");
        VERIFY_ARE_EQUAL(-32700, f.Error());
        f.session->Receive(L"[]");
        VERIFY_ARE_EQUAL(-32600, f.Error());
        f.session->Receive(LR"({"jsonrpc":"2.0","id":9,"method":"ping","params":{"_meta":"invalid"}})");
        VERIFY_ARE_EQUAL(-32602, f.Error());
        f.session->Receive(LR"({"jsonrpc":"2.0","id":null,"method":"ping"})");
        VERIFY_ARE_EQUAL(-32600, f.Error());
        f.Modern(L"unknown/method");
        VERIFY_ARE_EQUAL(-32601, f.Error());
        auto count = f.responses.size();
        f.session->Receive(LR"({"jsonrpc":"2.0","method":"tools/call","params":{"name":"test.edit","arguments":{"Count":3}}})");
        f.session->Receive(LR"({"jsonrpc":"2.0","method":"notifications/unknown"})");
        VERIFY_ARE_EQUAL(count, f.responses.size());
        VERIFY_ARE_EQUAL(0, f.changed);
        VERIFY_IS_TRUE(f.access.prompts.empty());
    }
};
