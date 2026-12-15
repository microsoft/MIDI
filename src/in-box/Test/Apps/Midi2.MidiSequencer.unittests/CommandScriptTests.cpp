// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include <windows.h>
#define INLINE_TEST_METHOD_MARKUP
#include <WexTestClass.h>
#include <winrt/base.h>
#include <winrt/Windows.Data.Json.h>
#include "CommandRegistry.h"
#include "CommandScript.h"
#include "McpProtocol.h"
#include "SequencerAutomation.h"

using namespace commandkit;
using namespace midi::scripting;

namespace
{
    struct Undo final : IUndo
    {
        std::wstring events;
        void Begin(_In_ std::wstring const&) override { events += L'B'; }
        void End() override { events += L'E'; }
        void Cancel() override { events += L'C'; }
    };

    struct Fixture
    {
        Undo undo;
        CommandRegistry registry;
        size_t calls{};
        bool fromScript{};
        std::thread::id thread;
        bool allowed{ true };
        std::wstring target{ L"song-1" };

        Fixture()
        {
            registry.SetUndo(&undo);
            CommandInfo info{};
            info.id = L"test.note";
            info.name = L"Note";
            info.changesProject = true;
            ParamInfo label{};
            label.name = L"label";
            label.kind = ParamKind::Text;
            info.params.push_back(label);
            VERIFY_IS_TRUE(registry.Register(std::move(info), [this](Context& c) -> Task
            {
                ++calls;
                fromScript = c.GetSource() == Source::Script;
                thread = std::this_thread::get_id();
                co_return c.Arg(L"label");
            }));
        }

        CommandScript Script(_In_ std::wstring source)
        {
            RequestPolicy policy{};
            policy.allow = [this](auto const&) { return allowed ? L"" : L"denied"; };
            policy.checkTarget = [this](auto const& id) { return id == target ? L"" : L"stale"; };
            return CommandScript{ registry, std::move(policy), target, std::move(source) };
        }
    };

    ScriptState Finish(_Inout_ CommandScript& script)
    {
        ScriptState state{};
        for (int i = 0; i < 40 && (state = script.Advance()) == ScriptState::Running; ++i) {}
        return state;
    }
}

class CommandScriptTests : public WEX::TestClass<CommandScriptTests>
{
public:
    BEGIN_TEST_CLASS(CommandScriptTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
        TEST_CLASS_PROPERTY(L"ThreadingModel", L"MTA")
    END_TEST_CLASS()

    TEST_METHOD(ScriptAndApprovedMcpClientCanReadTheSameSong)
    {
        namespace seq = midisequencer;
        using winrt::Windows::Data::Json::JsonObject;
        seq::SequenceInspection song{ .Document = 17, .Version = 9007199254740993ull,
            .Name = L"Song \u266a", .SelectedTrack = L"bass" };
        auto const text = [](std::wstring_view key) { return std::wstring{ key }; };
        auto const target = [&] { return std::to_wstring(song.Document); };
        CommandRegistry registry;
        VERIFY_IS_TRUE(seq::RegisterSequenceInspection(registry, [&] { return song; }, text));

        CommandScript script{ registry, seq::MakeRequestPolicy(seq::RequestLevel::Play, target, text), target(), LR"(
            const reply = yield midi.run("sequence.inspect");
            const song = reply.steps[0].result;
            return [song.name, song.documentVersion, song.selection.trackId].join("|");
        )" };
        VERIFY_IS_TRUE(Finish(script) == ScriptState::Done);
        VERIFY_ARE_EQUAL(std::wstring{ L"sequence.inspect\nSong \u266a|9007199254740993|bass\n" }, script.Output());

        uint64_t prompt{};
        auto consent = std::make_shared<mcp::ConsentStore>(
            [&](uint64_t token, auto const&) { prompt = token; }, [](auto const&) {});
        consent->SetEnabled(true);
        mcp::ServerOptions options;
        options.name = L"midi-sequencer";
        options.version = L"test";
        options.target = target;
        options.policy = [&] { return seq::MakeMcpRequestPolicy(target,
            [&] { return seq::CommandContext{ .Document = song.Document }; }, text); };
        std::wstring reply;
        mcp::Session client{ registry, consent, options, L"test-bridge",
            [&](std::wstring result) { reply = std::move(result); } };
        client.Receive(LR"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"sequence.inspect","_meta":{
            "com.microsoft.commandkit/target":"17","io.modelcontextprotocol/protocolVersion":"2026-07-28",
            "io.modelcontextprotocol/clientCapabilities":{},"io.modelcontextprotocol/clientInfo":{"name":"test","version":"1"}}}})");
        VERIFY_IS_TRUE(consent->Pending(prompt));
        VERIFY_IS_TRUE(reply.empty());
        consent->Resolve(prompt, true);
        auto const result = JsonObject::Parse(reply).GetNamedObject(L"result").GetNamedObject(L"structuredContent");
        VERIFY_IS_TRUE(result.GetNamedString(L"status") == L"done");
        auto const value = result.GetNamedArray(L"steps").GetObjectAt(0).GetNamedObject(L"result");
        VERIFY_ARE_EQUAL(song.Name, std::wstring{ value.GetNamedString(L"name") });
        VERIFY_ARE_EQUAL(std::to_wstring(song.Version), std::wstring{ value.GetNamedString(L"documentVersion") });
        VERIFY_ARE_EQUAL(song.SelectedTrack, std::wstring{ value.GetNamedObject(L"selection").GetNamedString(L"trackId") });
    }

    TEST_METHOD(CommandsUseTypedRequestsAndOwnTheirUndo)
    {
        Fixture f;
        auto s = f.Script(LR"(
            midi.print(midi.list()[0].id);
            const ok = yield midi.run("test.note", {label: "♬"});
            midi.print(ok.steps[0].result);
            const bad = yield midi.run("test.note", {label: false});
            midi.print(bad.error.code);
            return (yield midi.run("test.note", {label: "x".repeat(4097)})).error.code;
        )");
        VERIFY_IS_TRUE(Finish(s) == ScriptState::Done);
        VERIFY_IS_TRUE(s.Output().find(L"♬\n") != std::wstring::npos);
        VERIFY_IS_TRUE(s.Output().find(L"badArgument\n") != std::wstring::npos);
        VERIFY_IS_TRUE(s.Output().ends_with(L"tooLarge\n"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, f.calls);
        VERIFY_IS_TRUE(f.fromScript && f.thread == std::this_thread::get_id());
        VERIFY_ARE_EQUAL(std::wstring{ L"BE" }, f.undo.events);
    }

    TEST_METHOD(EachCommandChecksCurrentPolicyAndTarget)
    {
        for (bool changeSong : { false, true })
        {
            Fixture f;
            auto s = f.Script(LR"(
                yield midi.run("test.note", {label:"first"});
                return (yield midi.run("test.note", {label:"second"})).error.code;
            )");
            VERIFY_IS_TRUE(s.Advance() == ScriptState::Running);
            if (changeSong) { f.target = L"song-2"; } else { f.allowed = false; }
            VERIFY_IS_TRUE(Finish(s) == ScriptState::Done);
            VERIFY_IS_TRUE(s.Output().ends_with(changeSong ? L"wrongTarget\n" : L"notAllowed\n"));
            VERIFY_ARE_EQUAL(size_t{ 1 }, f.calls);
        }
    }

    TEST_METHOD(CancelKeepsCompletedEditsAndStartsNoMoreCommands)
    {
        Fixture f;
        auto s = f.Script(L"while (true) yield midi.run('test.note', {label:'x'});");
        VERIFY_IS_TRUE(s.Advance() == ScriptState::Running);
        s.Cancel();
        VERIFY_IS_TRUE(s.Advance() == ScriptState::Canceled);
        VERIFY_ARE_EQUAL(size_t{ 1 }, f.calls);
        VERIFY_ARE_EQUAL(std::wstring{ L"BE" }, f.undo.events);
    }

    TEST_METHOD(OnlyTheOwnerThreadCanRunJavaScriptOrCommands)
    {
        Fixture f;
        auto s = f.Script(L"yield midi.run('test.note', {label:'x'});");
        bool rejected{};
        std::thread other{ [&]
        {
            try { s.Advance(); } catch (winrt::hresult_wrong_thread const&) { rejected = true; }
        } };
        other.join();
        VERIFY_IS_TRUE(rejected);
        VERIFY_ARE_EQUAL(size_t{ 0 }, f.calls);
        VERIFY_IS_TRUE(Finish(s) == ScriptState::Done);
        VERIFY_IS_TRUE(f.thread == std::this_thread::get_id());
    }

    TEST_METHOD(AWaitingCommandDoesNotBlockTheUiOrResumeACanceledScript)
    {
        Fixture f;
        std::coroutine_handle<> continuation;
        struct Wait
        {
            std::coroutine_handle<>& continuation;
            bool await_ready() const noexcept { return false; }
            void await_suspend(_In_ std::coroutine_handle<> h) const noexcept { continuation = h; }
            void await_resume() const noexcept {}
        };
        CommandInfo info{};
        info.id = L"test.wait";
        info.name = L"Wait";
        VERIFY_IS_TRUE(f.registry.Register(std::move(info), [&](Context&) -> Task
        {
            co_await Wait{ continuation };
            co_return {};
        }));
        auto s = f.Script(L"yield midi.run('test.wait'); yield midi.run('test.note', {label:'later'});");
        VERIFY_IS_TRUE(s.Advance() == ScriptState::Running);
        VERIFY_IS_TRUE(static_cast<bool>(continuation));
        VERIFY_IS_TRUE(s.Advance() == ScriptState::Running);
        s.Cancel();
        continuation.resume();
        VERIFY_IS_TRUE(s.Advance() == ScriptState::Canceled);
        VERIFY_ARE_EQUAL(size_t{ 0 }, f.calls);
    }

    TEST_METHOD(RunawayCodeIsInterruptedAndCannotBlockOrUseTheOS)
    {
        Fixture f;
        auto s = f.Script(L"for (;;) {}");
        auto start = std::chrono::steady_clock::now();
        VERIFY_IS_TRUE(s.Advance() == ScriptState::TimedOut);
        VERIFY_IS_TRUE(std::chrono::steady_clock::now() - start < std::chrono::seconds(3));
        auto fresh = f.Script(L"return [typeof std, typeof os, typeof fetch, typeof process, typeof Atomics, typeof require].join(',');");
        VERIFY_IS_TRUE(Finish(fresh) == ScriptState::Done);
        VERIFY_ARE_EQUAL(std::wstring{ L"undefined,undefined,undefined,undefined,undefined,undefined\n" }, fresh.Output());
    }

    TEST_METHOD(SyntaxAllocationAndOutputFailuresDoNotReachCommands)
    {
        Fixture f;
        auto syntax = f.Script(L"if (");
        VERIFY_IS_TRUE(Finish(syntax) == ScriptState::Failed);
        VERIFY_IS_FALSE(syntax.Error().empty());
        auto missingYield = f.Script(L"midi.run('test.note', {label:'x'});");
        VERIFY_IS_TRUE(Finish(missingYield) == ScriptState::Failed);
        auto memory = f.Script(L"return new Array(8 * 1024 * 1024).fill(1).length;");
        VERIFY_IS_TRUE(Finish(memory) == ScriptState::Failed);
        auto output = f.Script(L"midi.print('x'.repeat(17000)); yield midi.run('test.note',{label:'x'});");
        VERIFY_IS_TRUE(Finish(output) == ScriptState::TooLarge);
        VERIFY_ARE_EQUAL(size_t{ 0 }, f.calls);
    }
};
