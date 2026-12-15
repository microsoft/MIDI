// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include <windows.h>
#include "CommandScript.h"
#include "CommandRegistry.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <winrt/base.h>
#pragma warning(push)
#pragma warning(disable: 4244) // QuickJS-NG 0.13 narrows a short BigInt in an inline helper.
#include <quickjs.h>
#pragma warning(pop)

namespace midi::scripting
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        constexpr size_t MaximumOutput = 16 * 1024;
        constexpr size_t HeapBytes = 16 * 1024 * 1024;

        // The script is a function body, not interpolated into this program. Yield gives the
        // app back its UI thread before running a command and while waiting for its result.
        constexpr char Prepare[] = R"js(
            ((source, catalog, print) => {
                const parse = JSON.parse, stringify = JSON.stringify, finite = Number.isFinite;
                let ticket, request;
                const midi = Object.freeze({
                    list: () => parse(catalog).commands,
                    print,
                    run: (command, args = {}) => {
                        if (ticket) throw new TypeError("expectedYield");
                        ticket = {};
                        request = stringify({format: 1, steps: [{command, args}]}, (_, v) => {
                            if (v === null || typeof v === "undefined" || typeof v === "function" ||
                                typeof v === "symbol" || (typeof v === "number" && !finite(v)))
                                throw new TypeError("invalidArgument");
                            return v;
                        });
                        return ticket;
                    }
                });
                const generator = (function*() {}).constructor("midi", '"use strict";\n' + source);
                const it = generator(midi);
                const next = it.next.bind(it);
                return answer => {
                    ticket = request = undefined;
                    const step = next(answer);
                    if (step.done && !ticket) return step;
                    if (step.done || !ticket || step.value !== ticket) throw new TypeError("expectedYield");
                    return {done: false, value: request};
                };
            })
        )js";

        struct Fault
        {
            ScriptState state;
            std::wstring detail{};
        };

        struct Local
        {
            JSContext* ctx;
            JSValue value;
            Local(_In_ JSContext* c, _In_ JSValue v) noexcept : ctx(c), value(v) {}
            Local(Local const&) = delete;
            Local& operator=(_In_ Local const&) = delete;
            ~Local() { JS_FreeValue(ctx, value); }
        };

        std::wstring Text(_In_ JSContext* ctx, _In_ JSValueConst value, _In_ size_t limit)
        {
            size_t length{};
            auto const chars = JS_ToCStringLenUTF16(ctx, &length, value);
            if (!chars) { throw Fault{ ScriptState::Failed }; }
            auto freeChars = [ctx](uint16_t const* p) { JS_FreeCStringUTF16(ctx, p); };
            std::unique_ptr<uint16_t const, decltype(freeChars)> release(chars, freeChars);
            if (length > limit) { throw Fault{ ScriptState::TooLarge }; }
            return std::wstring(chars, chars + length);
        }
    }

    struct CommandScript::Impl
    {
        commandkit::CommandRegistry& registry;
        commandkit::RequestPolicy policy;
        std::wstring const target;
        std::wstring source;
        std::thread::id const owner{ std::this_thread::get_id() };
        std::wstring output, error;
        ScriptState state{ ScriptState::Running };
        size_t steps{};
        Clock::time_point const end{ Clock::now() + std::chrono::seconds(10) };
        Clock::time_point interruptAt{};
        std::unique_ptr<JSRuntime, decltype(&JS_FreeRuntime)> runtime{ nullptr, JS_FreeRuntime };
        std::unique_ptr<JSContext, decltype(&JS_FreeContext)> context{ nullptr, JS_FreeContext };
        JSValue next{ JS_UNDEFINED };
        std::shared_ptr<commandkit::RequestRun> pending;
        std::wstring reply;

        Impl(_Inout_ commandkit::CommandRegistry& r, _In_ commandkit::RequestPolicy p,
            _In_ std::wstring t, _In_ std::wstring s) :
            registry(r), policy(std::move(p)), target(std::move(t)), source(std::move(s))
        {
            if (!policy.allow || !policy.checkTarget || target.empty())
            {
                throw std::invalid_argument("A script needs a target and a command policy.");
            }
        }

        ~Impl()
        {
            if (context) { JS_FreeValue(context.get(), next); }
        }

        void CheckThread() const
        {
            if (std::this_thread::get_id() != owner) { throw winrt::hresult_wrong_thread(); }
        }

        // QuickJS-ng 0.13 supplies a runtime; 0.18 supplies a context. Neither owns the deadline.
        template<typename T>
        static int Interrupt(_In_ T*, _In_ void* data) noexcept
        {
            return Clock::now() >= static_cast<Impl*>(data)->interruptAt;
        }

        static JSValue Print(_In_ JSContext* ctx, JSValueConst, _In_ int count, _In_reads_(count) JSValueConst* args) noexcept
        {
            auto& self = *static_cast<Impl*>(JS_GetContextOpaque(ctx));
            if (count != 1 || !JS_IsString(args[0])) { return JS_ThrowTypeError(ctx, "expectedString"); }
            try
            {
                self.Append(Text(ctx, args[0], MaximumOutput));
                return JS_UNDEFINED;
            }
            catch (Fault const& fault)
            {
                self.state = fault.state;
                return JS_ThrowRangeError(ctx, "outputLimit");
            }
            catch (std::bad_alloc const&) { return JS_ThrowOutOfMemory(ctx); }
        }

        void Append(_In_ std::wstring_view line)
        {
            if (line.size() + 1 > MaximumOutput - output.size()) { throw Fault{ ScriptState::TooLarge }; }
            output.append(line);
            output.push_back(L'\n');
        }

        JSValue Checked(_In_ JSValue value)
        {
            if (JS_IsException(value))
            {
                Local exc(context.get(), JS_GetException(context.get()));
                if (Clock::now() >= interruptAt) { throw Fault{ ScriptState::TimedOut }; }
                if (state != ScriptState::Running) { throw Fault{ state }; }
                throw Fault{ ScriptState::Failed, Text(context.get(), exc.value, MaximumOutput) };
            }
            return value;
        }

        void Initialize()
        {
            if (source.size() > MaximumSource) { throw Fault{ ScriptState::TooLarge }; }
            runtime.reset(JS_NewRuntime());
            if (!runtime) { throw std::bad_alloc{}; }
            JS_SetMemoryLimit(runtime.get(), HeapBytes);
            JS_SetMaxStackSize(runtime.get(), 256 * 1024);
            JS_SetCanBlock(runtime.get(), false);
            JS_SetInterruptHandler(runtime.get(), Interrupt, this);
            context.reset(JS_NewContextRaw(runtime.get()));
            auto ctx = context.get();
            if (!ctx) { throw std::bad_alloc{}; }
            JS_SetContextOpaque(ctx, this);
            // No module loader, OS helpers, shared memory, or background job pump.
            if (JS_AddIntrinsicBaseObjects(ctx) < 0 || JS_AddIntrinsicDate(ctx) < 0 || JS_AddIntrinsicEval(ctx) < 0 ||
                JS_AddIntrinsicRegExp(ctx) < 0 || JS_AddIntrinsicJSON(ctx) < 0 || JS_AddIntrinsicMapSet(ctx) < 0)
            {
                throw std::bad_alloc{};
            }
            Local factory(ctx, Checked(JS_Eval(ctx, Prepare, sizeof(Prepare) - 1, "<midi>", JS_EVAL_TYPE_GLOBAL)));
            auto const body = winrt::to_string(source);
            auto const catalog = winrt::to_string(commandkit::CatalogToJson(registry, policy, target));
            Local jsBody(ctx, Checked(JS_NewStringLen(ctx, body.data(), body.size())));
            Local jsCatalog(ctx, Checked(JS_NewStringLen(ctx, catalog.data(), catalog.size())));
            Local print(ctx, Checked(JS_NewCFunction(ctx, Print, "print", 1)));
            JSValueConst args[]{ jsBody.value, jsCatalog.value, print.value };
            next = Checked(JS_Call(ctx, factory.value, JS_UNDEFINED, 3, args));
        }

        void Step()
        {
            if (Clock::now() >= end) { throw Fault{ ScriptState::TimedOut }; }
            if (pending && !pending->Finished()) { return; }
            interruptAt = (std::min)(end, Clock::now() + std::chrono::milliseconds(200));
            if (!context) { Initialize(); }
            auto ctx = context.get();
            Local answer(ctx, JS_UNDEFINED);
            if (pending)
            {
                for (auto const& step : pending->Steps()) { Append(step.command); }
                if (auto const& message = pending->Error().message; !message.empty()) { Append(message); }
                reply = pending->ToJson();
                pending.reset();
            }
            if (!reply.empty())
            {
                auto const json = winrt::to_string(reply);
                answer.value = Checked(JS_ParseJSON(ctx, json.data(), json.size(), "<result>"));
                reply.clear();
            }
            Local step(ctx, Checked(JS_Call(ctx, next, JS_UNDEFINED, 1, &answer.value)));
            if (state != ScriptState::Running) { return; }
            if (Clock::now() >= interruptAt) { throw Fault{ ScriptState::TimedOut }; }
            Local done(ctx, Checked(JS_GetPropertyStr(ctx, step.value, "done")));
            Local value(ctx, Checked(JS_GetPropertyStr(ctx, step.value, "value")));
            if (JS_ToBool(ctx, done.value))
            {
                if (!JS_IsUndefined(value.value)) { Append(Text(ctx, value.value, MaximumOutput)); }
                if (state == ScriptState::Running) { state = ScriptState::Done; }
                return;
            }
            commandkit::RequestLimits limits{};
            if (++steps > limits.maximumSteps) { throw Fault{ ScriptState::TooLarge }; }
            if (!JS_IsString(value.value)) { throw Fault{ ScriptState::Failed, L"expectedRequest" }; }
            commandkit::Request request;
            commandkit::RequestError why;
            if (!commandkit::ParseRequest(Text(ctx, value.value, limits.maximumLength), limits, request, why))
            {
                Append(why.message);
                commandkit::Record problem{ { L"code", commandkit::RequestErrorName(why.code) },
                    { L"message", std::move(why.message) } };
                if (why.step) { problem.emplace_back(L"step", static_cast<int64_t>(*why.step)); }
                reply = commandkit::ValueToJson(commandkit::Record{ { L"format", commandkit::RequestFormat },
                    { L"status", L"failed" }, { L"steps", commandkit::List{} }, { L"error", std::move(problem) } });
                return;
            }
            if (request.steps.size() != 1) { throw Fault{ ScriptState::Failed, L"expectedOneCommand" }; }
            // The caller, not JavaScript, owns the target. Each command keeps its normal undo
            // step. Never leave a journal group open while the UI or a busy command can run.
            request.target = target;
            pending = commandkit::RequestRun::Start(registry, std::move(request), policy, commandkit::Source::Script);
        }
    };

    _Use_decl_annotations_
    CommandScript::CommandScript(commandkit::CommandRegistry& registry, commandkit::RequestPolicy policy,
        std::wstring target, std::wstring source) :
        m_impl(std::make_unique<Impl>(registry, std::move(policy), std::move(target), std::move(source))) {}

    CommandScript::~CommandScript()
    {
        if (m_impl->pending) { m_impl->pending->Cancel(); }
    }

    ScriptState CommandScript::Advance()
    {
        auto& self = *m_impl;
        self.CheckThread();
        if (self.state != ScriptState::Running) { return self.state; }
        try { self.Step(); }
        catch (Fault& fault)
        {
            self.state = fault.state;
            self.error = std::move(fault.detail);
        }
        if (self.state != ScriptState::Running && self.pending) { self.pending->Cancel(); }
        return self.state;
    }

    void CommandScript::Cancel()
    {
        m_impl->CheckThread();
        if (m_impl->state != ScriptState::Running) { return; }
        m_impl->state = ScriptState::Canceled;
        if (m_impl->pending) { m_impl->pending->Cancel(); }
    }

    std::wstring const& CommandScript::Output() const { return m_impl->output; }
    std::wstring const& CommandScript::Error() const { return m_impl->error; }
}
