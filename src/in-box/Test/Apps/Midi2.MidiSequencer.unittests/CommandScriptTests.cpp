// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include <windows.h>
#define INLINE_TEST_METHOD_MARKUP
#include <WexTestClass.h>
#include <winrt/base.h>
#include "CommandRegistry.h"
#include "CommandScript.h"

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
