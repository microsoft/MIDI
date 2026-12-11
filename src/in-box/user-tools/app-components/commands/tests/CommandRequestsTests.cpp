// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for requests: reading them inside the limits, the catalog, checking every step before
// any runs, checking each later step again before it runs, stopping at the first failure,
// nothing asking, and canceling while a step is busy.

#include "pch.h"

#include "CommandRegistry.h"
#include "CommandRequests.h"

#include <coroutine>
#include <memory>
#include <winrt/Windows.Foundation.Collections.h>

using namespace commandkit;
using winrt::Windows::Data::Json::JsonObject;

namespace
{
    Request Read(_In_ std::wstring_view json, _In_ RequestLimits const& limits = {})
    {
        Request request;
        RequestError error;
        VERIFY_IS_TRUE(ParseRequest(json, limits, request, error));
        VERIFY_ARE_EQUAL(static_cast<int>(RequestErrorCode::None), static_cast<int>(error.code));
        return request;
    }

    RequestError Refused(_In_ std::wstring_view json, _In_ RequestLimits const& limits = {})
    {
        Request request;
        RequestError error;
        VERIFY_IS_FALSE(ParseRequest(json, limits, request, error));
        VERIFY_IS_TRUE(request.steps.empty());
        VERIFY_IS_FALSE(error.message.empty());
        return error;
    }

    void VerifyCode(_In_ RequestErrorCode expected, _In_ RequestError const& error)
    {
        VERIFY_ARE_EQUAL(std::wstring(RequestErrorName(expected)), std::wstring(RequestErrorName(error.code)));
    }

    CommandInfo Command(_In_ wchar_t const* id, _In_ wchar_t const* name)
    {
        CommandInfo info;
        info.id = id;
        info.name = name;
        info.group = L"Test";
        return info;
    }

    ParamInfo Param(_In_ wchar_t const* name, _In_ ParamKind kind)
    {
        ParamInfo param;
        param.name = name;
        param.kind = kind;
        return param;
    }

    // Each command id that ran, in order, with what it was given.
    using Ran = std::shared_ptr<std::vector<std::pair<std::wstring, Record>>>;

    // A command with a whole-number Count (1 to 8) and an optional yes-or-no Loud.
    void RegisterCounter(_Inout_ CommandRegistry& registry, _In_ wchar_t const* id, _In_ Ran ran)
    {
        auto info = Command(id, L"Count");
        auto count = Param(L"Count", ParamKind::Int);
        count.min = 1;
        count.max = 8;
        count.defaultValue = Value(2);
        auto loud = Param(L"Loud", ParamKind::Bool);
        loud.optional = true;
        info.params = { count, loud };
        info.result = Param(L"Total", ParamKind::Int);

        std::wstring const name{ id };
        VERIFY_IS_TRUE(registry.Register(std::move(info), [ran, name](Context& c) -> Task
        {
            auto count = co_await c.Ask(L"Count");
            ran->emplace_back(name, Record{ { L"Count", count }, { L"Loud", c.Arg(L"Loud") } });
            co_return Value(count.AsInt() * 10);
        }));
    }

    // Holds a step that's busy, like one waiting for a file to be written, until Open.
    struct Gate
    {
        std::shared_ptr<std::coroutine_handle<>> waiting{ std::make_shared<std::coroutine_handle<>>() };

        bool await_ready() const noexcept { return false; }
        void await_suspend(_In_ std::coroutine_handle<> handle) const noexcept { *waiting = handle; }
        void await_resume() const noexcept {}

        bool Busy() const { return static_cast<bool>(*waiting); }

        void Open() const
        {
            auto handle = std::exchange(*waiting, {});
            VERIFY_IS_TRUE(static_cast<bool>(handle));
            handle.resume();
        }
    };

    Task WaitAtGate(_In_ Gate gate, _In_ Ran ran)
    {
        co_await gate;
        ran->emplace_back(L"test.busy", Record{});
        co_return {};
    }
}

class CommandRequestsTests : public WEX::TestClass<CommandRequestsTests>
{
public:
    TEST_CLASS(CommandRequestsTests);

    TEST_METHOD(RequestsAreReadWithTheirArguments)
    {
        auto const request = Read(LR"({"format": 1, "target": "song", "steps": [
            {"command": "test.first"},
            {"command": "test.second", "args": {"on": true, "Count": 3, "Ratio": 0.5, "Name": "Piano",
                "Bars": [1, 2], "Where": {"Bar": 4}}}]})");

        VERIFY_ARE_EQUAL(std::wstring(L"song"), request.target);
        VERIFY_ARE_EQUAL(size_t{ 2 }, request.steps.size());
        VERIFY_ARE_EQUAL(std::wstring(L"test.first"), request.steps[0].command);
        VERIFY_IS_TRUE(request.steps[0].args.empty());

        auto const& args = request.steps[1].args;
        VERIFY_ARE_EQUAL(size_t{ 6 }, args.size());
        VERIFY_IS_TRUE(*FindField(args, L"on") == Value(true));
        VERIFY_IS_TRUE(FindField(args, L"Count")->GetKind() == Value::Kind::Int);
        VERIFY_ARE_EQUAL(3ll, static_cast<long long>(FindField(args, L"Count")->AsInt()));
        VERIFY_IS_TRUE(FindField(args, L"Ratio")->GetKind() == Value::Kind::Number);
        VERIFY_IS_TRUE(*FindField(args, L"Name") == Value(L"Piano"));
        VERIFY_ARE_EQUAL(size_t{ 2 }, FindField(args, L"Bars")->AsList().size());
        VERIFY_IS_TRUE(FindField(args, L"Where")->Field(L"Bar") == Value(4));
    }

    TEST_METHOD(WhatIsntARequestIsRefusedWithACode)
    {
        VerifyCode(RequestErrorCode::NotJson, Refused(L"[1, 2]"));
        VerifyCode(RequestErrorCode::NotJson, Refused(L"{\"format\": 1,"));
        VerifyCode(RequestErrorCode::WrongFormat, Refused(LR"({"steps": [{"command": "a"}]})"));
        VerifyCode(RequestErrorCode::WrongFormat, Refused(LR"({"format": 2, "steps": [{"command": "a"}]})"));
        VerifyCode(RequestErrorCode::WrongFormat, Refused(LR"({"format": "1", "steps": [{"command": "a"}]})"));
        VerifyCode(RequestErrorCode::BadRequest, Refused(LR"({"format": 1, "steps": []})"));
        VerifyCode(RequestErrorCode::BadRequest, Refused(LR"({"format": 1, "target": 7, "steps": [{"command": "a"}]})"));

        // A misspelled field is refused, not ignored.
        auto error = Refused(LR"({"format": 1, "step": [{"command": "a"}]})");
        VerifyCode(RequestErrorCode::BadRequest, error);
        VERIFY_IS_FALSE(error.step.has_value());

        error = Refused(LR"({"format": 1, "steps": [{"command": "a"}, {"command": "b", "arguments": {}}]})");
        VerifyCode(RequestErrorCode::BadRequest, error);
        VERIFY_ARE_EQUAL(size_t{ 1 }, error.step.value_or(99));

        error = Refused(LR"({"format": 1, "steps": [{"command": "a"}, {"args": {}}]})");
        VerifyCode(RequestErrorCode::BadRequest, error);
        VERIFY_ARE_EQUAL(size_t{ 1 }, error.step.value_or(99));

        VerifyCode(RequestErrorCode::BadRequest, Refused(LR"({"format": 1, "steps": [{"command": "a", "args": [true]}]})"));
        VerifyCode(RequestErrorCode::BadArgument, Refused(LR"({"format": 1, "steps": [{"command": "a", "args": {"on": null}}]})"));
        VerifyCode(RequestErrorCode::BadArgument, Refused(LR"({"format": 1, "steps": [{"command": "a", "args": {"on": true, "On": false}}]})"));
    }

    TEST_METHOD(RequestsPastALimitAreRefused)
    {
        RequestLimits limits;
        limits.maximumLength = 200;
        limits.maximumSteps = 2;
        limits.maximumArguments = 2;
        limits.maximumText = 8;
        limits.maximumValues = 4;
        limits.maximumDepth = 1;

        // Just inside every limit.
        Read(LR"({"format": 1, "steps": [{"command": "a", "args": {"x": [1, 2], "y": "12345678"}}, {"command": "b"}]})", limits);

        VerifyCode(RequestErrorCode::TooLarge, Refused(std::wstring(201, L' '), limits));
        VerifyCode(RequestErrorCode::TooLarge, Refused(LR"({"format": 1, "steps": [{"command": "a"}, {"command": "b"}, {"command": "c"}]})", limits));
        VerifyCode(RequestErrorCode::TooLarge, Refused(LR"({"format": 1, "steps": [{"command": "a", "args": {"x": 1, "y": 2, "z": 3}}]})", limits));
        VerifyCode(RequestErrorCode::TooLarge, Refused(LR"({"format": 1, "steps": [{"command": "a", "args": {"x": "123456789"}}]})", limits));
        VerifyCode(RequestErrorCode::TooLarge, Refused(LR"({"format": 1, "steps": [{"command": "a123456789"}]})", limits));
        VerifyCode(RequestErrorCode::TooLarge, Refused(LR"({"format": 1, "steps": [{"command": "a", "args": {"x": [[1]]}}]})", limits));
        VerifyCode(RequestErrorCode::TooLarge, Refused(LR"({"format": 1, "steps": [{"command": "a", "args": {"x": [1, 2, 3, 4]}}]})", limits));
    }

    TEST_METHOD(TheCatalogListsWhatARequestMayRunWithItsArguments)
    {
        CommandRegistry registry;
        auto ran = std::make_shared<std::vector<std::pair<std::wstring, Record>>>();
        RegisterCounter(registry, L"test.count", ran);

        auto pick = Command(L"test.pick", L"Pick a side");
        auto side = Param(L"Side", ParamKind::Choice);
        side.choices = { L"Left", L"Right" };
        side.prompt = L"Which side";
        pick.params = { side };
        VERIFY_IS_TRUE(registry.Register(pick, []() {}));

        auto dialog = Command(L"test.dialog", L"Open file");
        dialog.hasDialog = true;
        VERIFY_IS_TRUE(registry.Register(dialog, []() {}));
        VERIFY_IS_TRUE(registry.Register(Command(L"test.secret", L"Secret"), []() {}));

        // A command that checks its argument itself takes it as given (Any), and names the one kind it takes.
        auto toggle = Command(L"test.toggle", L"Show the clip launcher");
        auto on = Param(L"on", ParamKind::Any);
        on.exactKind = ParamKind::Bool;
        on.optional = true;
        toggle.params = { on };
        auto seen = std::make_shared<Value>();
        VERIFY_IS_TRUE(registry.Register(toggle, [seen](Context& c) -> Task
        {
            *seen = c.Arg(L"on");
            co_return {};
        }));

        RequestPolicy policy;
        policy.allow = [](CommandInfo const& info) { return info.id == L"test.secret" ? std::wstring(L"Not from here.") : std::wstring{}; };

        JsonObject catalog{ nullptr };
        VERIFY_IS_TRUE(JsonObject::TryParse(winrt::hstring(CatalogToJson(registry, policy, L"song")), catalog));
        VERIFY_ARE_EQUAL(1.0, catalog.GetNamedNumber(L"format"));
        VERIFY_ARE_EQUAL(std::wstring(L"song"), std::wstring(catalog.GetNamedString(L"target")));

        // A command with a dialog box, and one the policy refuses, aren't listed.
        auto const commands = catalog.GetNamedArray(L"commands");
        VERIFY_ARE_EQUAL(3u, commands.Size());

        auto const count = commands.GetObjectAt(0);
        VERIFY_ARE_EQUAL(std::wstring(L"test.count"), std::wstring(count.GetNamedString(L"id")));
        VERIFY_ARE_EQUAL(std::wstring(L"Count"), std::wstring(count.GetNamedString(L"name")));
        auto const arguments = count.GetNamedObject(L"arguments");
        VERIFY_IS_FALSE(arguments.GetNamedBoolean(L"additionalProperties"));
        auto const countSchema = arguments.GetNamedObject(L"properties").GetNamedObject(L"Count");
        VERIFY_ARE_EQUAL(std::wstring(L"integer"), std::wstring(countSchema.GetNamedString(L"type")));
        VERIFY_ARE_EQUAL(1.0, countSchema.GetNamedNumber(L"minimum"));
        VERIFY_ARE_EQUAL(8.0, countSchema.GetNamedNumber(L"maximum"));
        VERIFY_ARE_EQUAL(2.0, countSchema.GetNamedNumber(L"default"));
        VERIFY_ARE_EQUAL(std::wstring(L"integer"), std::wstring(count.GetNamedObject(L"result").GetNamedString(L"type")));

        // Count has a default, so neither argument has to be given.
        VERIFY_ARE_EQUAL(0u, arguments.GetNamedArray(L"required").Size());

        auto const pickArguments = commands.GetObjectAt(1).GetNamedObject(L"arguments");
        auto const sideSchema = pickArguments.GetNamedObject(L"properties").GetNamedObject(L"Side");
        VERIFY_ARE_EQUAL(2u, sideSchema.GetNamedArray(L"enum").Size());
        VERIFY_ARE_EQUAL(std::wstring(L"Which side"), std::wstring(sideSchema.GetNamedString(L"description")));
        VERIFY_ARE_EQUAL(std::wstring(L"Side"), std::wstring(pickArguments.GetNamedArray(L"required").GetStringAt(0)));

        auto const onSchema = commands.GetObjectAt(2).GetNamedObject(L"arguments").GetNamedObject(L"properties").GetNamedObject(L"on");
        VERIFY_ARE_EQUAL(std::wstring(L"boolean"), std::wstring(onSchema.GetNamedString(L"type")));

        // A request must give that kind: "Yes" is refused, true is passed on as it is.
        auto run = RequestRun::Start(registry, Read(LR"({"format": 1, "steps": [{"command": "test.toggle", "args": {"on": "Yes"}}]})"), policy, Source::Api);
        VerifyCode(RequestErrorCode::BadArgument, run->Error());
        VERIFY_IS_TRUE(seen->IsNothing());
        run = RequestRun::Start(registry, Read(LR"({"format": 1, "steps": [{"command": "test.toggle", "args": {"on": true}}]})"), policy, Source::Api);
        VERIFY_IS_TRUE(run->State() == RequestState::Done);
        VERIFY_IS_TRUE(*seen == Value(true));

        // Anyone else starting the command gets nothing converted either, so the command can refuse "Yes" itself.
        RunOptions direct;
        direct.args = { { L"on", Value(L"Yes") } };
        VERIFY_IS_TRUE(registry.Start(L"test.toggle", std::move(direct))->State() == RunState::Done);
        VERIFY_IS_TRUE(*seen == Value(L"Yes"));
    }

    TEST_METHOD(StepsRunInOrderAndTheResultIsStructured)
    {
        CommandRegistry registry;
        auto ran = std::make_shared<std::vector<std::pair<std::wstring, Record>>>();
        RegisterCounter(registry, L"test.count", ran);

        auto ref = Command(L"test.ref", L"Find track");
        VERIFY_IS_TRUE(registry.Register(ref, [](Context&) -> Task
        {
            co_return Value(Record{ { L"track", Value(Ref{ L"track", L"7" }) }, { L"ratio", Value(0.5) } });
        }));

        std::vector<Source> sources;
        registry.AddRunListener([&sources](CommandRun const& run) { sources.push_back(run.GetSource()); });

        int finished = 0;
        auto const run = RequestRun::Start(registry,
            Read(LR"({"format": 1, "steps": [{"command": "test.count", "args": {"Count": 3, "Loud": true}},
                {"command": "TEST.COUNT"}, {"command": "test.ref"}]})"),
            {}, Source::Script, [&finished](RequestRun&) { finished++; });

        VERIFY_IS_TRUE(run->State() == RequestState::Done);
        VERIFY_ARE_EQUAL(1, finished);
        VERIFY_ARE_EQUAL(size_t{ 2 }, ran->size());
        VERIFY_IS_TRUE(*FindField((*ran)[0].second, L"Count") == Value(3));
        VERIFY_IS_TRUE(*FindField((*ran)[0].second, L"Loud") == Value(true));
        VERIFY_IS_TRUE(*FindField((*ran)[1].second, L"Count") == Value(2));
        VERIFY_ARE_EQUAL(size_t{ 3 }, sources.size());
        VERIFY_IS_TRUE(sources[0] == Source::Script);

        JsonObject result{ nullptr };
        VERIFY_IS_TRUE(JsonObject::TryParse(winrt::hstring(run->ToJson()), result));
        VERIFY_ARE_EQUAL(std::wstring(L"done"), std::wstring(result.GetNamedString(L"status")));
        VERIFY_IS_FALSE(result.HasKey(L"error"));
        auto const steps = result.GetNamedArray(L"steps");
        VERIFY_ARE_EQUAL(3u, steps.Size());
        VERIFY_ARE_EQUAL(std::wstring(L"test.count"), std::wstring(steps.GetObjectAt(1).GetNamedString(L"command")));
        VERIFY_ARE_EQUAL(30.0, steps.GetObjectAt(0).GetNamedNumber(L"result"));
        auto const found = steps.GetObjectAt(2).GetNamedObject(L"result");
        VERIFY_ARE_EQUAL(std::wstring(L"7"), std::wstring(found.GetNamedObject(L"track").GetNamedObject(L"$ref").GetNamedString(L"id")));
        VERIFY_ARE_EQUAL(0.5, found.GetNamedNumber(L"ratio"));
    }

    TEST_METHOD(EveryStepIsCheckedBeforeAnyRuns)
    {
        CommandRegistry registry;
        auto ran = std::make_shared<std::vector<std::pair<std::wstring, Record>>>();
        RegisterCounter(registry, L"test.count", ran);
        auto dialog = Command(L"test.dialog", L"Open file");
        dialog.hasDialog = true;
        VERIFY_IS_TRUE(registry.Register(dialog, []() {}));
        VERIFY_IS_TRUE(registry.Register(Command(L"test.secret", L"Secret"), []() {}));
        auto translated = Command(L"test.translated", L"Tally");
        translated.lineName = L"Tally";
        translated.translatedLineName = L"Zaehlen";
        VERIFY_IS_TRUE(registry.Register(translated, []() {}));

        // Name has no default, and nothing asks, so the catalog lists it as required.
        auto needs = Command(L"test.needs", L"Rename");
        needs.params = { Param(L"Name", ParamKind::Text) };
        VERIFY_IS_TRUE(registry.Register(needs, [ran](Context& c) -> Task
        {
            auto name = co_await c.Ask(L"Name");
            ran->emplace_back(L"test.needs", Record{ { L"Name", name } });
            co_return {};
        }));

        RequestPolicy policy;
        policy.checkTarget = [](std::wstring const& target) { return target == L"song" ? std::wstring{} : std::wstring(L"That isn't open."); };
        policy.allow = [](CommandInfo const& info) { return info.id == L"test.secret" ? std::wstring(L"Not from here.") : std::wstring{}; };

        auto const refused = [&](std::wstring_view json, RequestErrorCode code, std::optional<size_t> step)
        {
            int finished = 0;
            auto const run = RequestRun::Start(registry, Read(json), policy, Source::Api, [&finished](RequestRun&) { finished++; });
            VERIFY_IS_TRUE(run->State() == RequestState::Failed);
            VERIFY_ARE_EQUAL(1, finished);
            VerifyCode(code, run->Error());
            VERIFY_IS_TRUE(run->Error().step == step);
            VERIFY_IS_TRUE(run->Steps().empty());
            VERIFY_IS_FALSE(run->Cancel());
        };

        refused(LR"({"format": 1, "target": "other", "steps": [{"command": "test.count"}]})", RequestErrorCode::WrongTarget, std::nullopt);
        refused(LR"({"format": 1, "steps": [{"command": "test.count"}]})", RequestErrorCode::WrongTarget, std::nullopt);
        refused(LR"({"format": 1, "target": "song", "steps": [{"command": "test.count"}, {"command": "test.nothing"}]})", RequestErrorCode::UnknownCommand, size_t{ 1 });
        refused(LR"({"format": 1, "target": "song", "steps": [{"command": "test.count"}, {"command": "test.dialog"}]})", RequestErrorCode::NotAllowed, size_t{ 1 });
        refused(LR"({"format": 1, "target": "song", "steps": [{"command": "test.count"}, {"command": "test.secret"}]})", RequestErrorCode::NotAllowed, size_t{ 1 });
        refused(LR"({"format": 1, "target": "song", "steps": [{"command": "test.count"}, {"command": "test.count", "args": {"Volume": 3}}]})", RequestErrorCode::BadArgument, size_t{ 1 });
        refused(LR"({"format": 1, "target": "song", "steps": [{"command": "test.count"}, {"command": "test.count", "args": {"Count": 9}}]})", RequestErrorCode::BadArgument, size_t{ 1 });
        refused(LR"({"format": 1, "target": "song", "steps": [{"command": "test.count"}, {"command": "test.count", "args": {"Count": "many"}}]})", RequestErrorCode::BadArgument, size_t{ 1 });

        // A required argument left out of a later step is refused before the first step runs,
        // not when the later step gets to it.
        refused(LR"({"format": 1, "target": "song", "steps": [{"command": "test.count"}, {"command": "test.needs"}]})", RequestErrorCode::BadArgument, size_t{ 1 });

        // Each argument has the JSON type the catalog lists: no 1 or "Yes" for a boolean, no
        // text for a whole number, and a list only where the catalog says array.
        refused(LR"({"format": 1, "target": "song", "steps": [{"command": "test.count"}, {"command": "test.count", "args": {"Loud": 1}}]})", RequestErrorCode::BadArgument, size_t{ 1 });
        refused(LR"({"format": 1, "target": "song", "steps": [{"command": "test.count"}, {"command": "test.count", "args": {"Loud": "Yes"}}]})", RequestErrorCode::BadArgument, size_t{ 1 });
        refused(LR"({"format": 1, "target": "song", "steps": [{"command": "test.count"}, {"command": "test.count", "args": {"Count": "3"}}]})", RequestErrorCode::BadArgument, size_t{ 1 });
        refused(LR"({"format": 1, "target": "song", "steps": [{"command": "test.count"}, {"command": "test.count", "args": {"Count": [3]}}]})", RequestErrorCode::BadArgument, size_t{ 1 });
        refused(LR"({"format": 1, "target": "song", "steps": [{"command": "test.count"}, {"command": "test.needs", "args": {"Name": 5}}]})", RequestErrorCode::BadArgument, size_t{ 1 });

        // A line name in the app's language works on the command line, but not in a request.
        VERIFY_IS_NOT_NULL(registry.FindByName(L"Zaehlen"));
        refused(LR"({"format": 1, "target": "song", "steps": [{"command": "Zaehlen"}]})", RequestErrorCode::UnknownCommand, size_t{ 0 });

        VERIFY_IS_TRUE(ran->empty());

        // Given, in any case, the required argument is enough; Count and Loud keep their defaults.
        auto const run = RequestRun::Start(registry,
            Read(LR"({"format": 1, "target": "song", "steps": [{"command": "test.count"}, {"command": "test.needs", "args": {"name": "Piano"}}]})"),
            policy, Source::Api);
        VERIFY_IS_TRUE(run->State() == RequestState::Done);
        VERIFY_ARE_EQUAL(size_t{ 2 }, ran->size());
        VERIFY_IS_TRUE(*FindField((*ran)[0].second, L"Count") == Value(2));
        VERIFY_IS_TRUE(*FindField((*ran)[1].second, L"Name") == Value(L"Piano"));
    }

    TEST_METHOD(ExactKindsCheckConstraintsBeforeAnyStepRuns)
    {
        CommandRegistry registry;
        auto ran = std::make_shared<std::vector<std::pair<std::wstring, Record>>>();
        RegisterCounter(registry, L"test.count", ran);

        auto limited = Command(L"test.limited", L"Set an amount and side");
        auto amount = Param(L"Amount", ParamKind::Any);
        amount.exactKind = ParamKind::Number;
        amount.min = 1;
        amount.max = 8;
        auto side = Param(L"Side", ParamKind::Any);
        side.exactKind = ParamKind::Choice;
        side.choices = { L"Left", L"Right" };
        limited.params = { amount, side };
        VERIFY_IS_TRUE(registry.Register(limited, [ran](Context& c) -> Task
        {
            ran->emplace_back(L"test.limited", Record{ { L"Amount", c.Arg(L"Amount") }, { L"Side", c.Arg(L"Side") } });
            co_return {};
        }));

        JsonObject catalog{ nullptr };
        VERIFY_IS_TRUE(JsonObject::TryParse(winrt::hstring(CatalogToJson(registry, {}, L"song")), catalog));
        auto const schema = catalog.GetNamedArray(L"commands").GetObjectAt(1).GetNamedObject(L"arguments").GetNamedObject(L"properties");
        VERIFY_ARE_EQUAL(1.0, schema.GetNamedObject(L"Amount").GetNamedNumber(L"minimum"));
        VERIFY_ARE_EQUAL(8.0, schema.GetNamedObject(L"Amount").GetNamedNumber(L"maximum"));
        VERIFY_ARE_EQUAL(std::wstring(L"Left"), std::wstring(schema.GetNamedObject(L"Side").GetNamedArray(L"enum").GetStringAt(0)));

        for (auto args : { LR"({"Amount": 9, "Side": "Left"})", LR"({"Amount": 0.5, "Side": "Left"})",
                 LR"({"Amount": 3, "Side": "Up"})", LR"({"Amount": "3", "Side": "Left"})", LR"({"Amount": 3, "Side": 1})" })
        {
            auto const request = Read(std::wstring{ LR"({"format": 1, "steps": [{"command": "test.count"}, {"command": "test.limited", "args": )" } + args + L"}]}");
            int finished = 0;
            auto const run = RequestRun::Start(registry, request, {}, Source::Api, [&finished](RequestRun&) { finished++; });
            VERIFY_IS_TRUE(run->State() == RequestState::Failed);
            VerifyCode(RequestErrorCode::BadArgument, run->Error());
            VERIFY_ARE_EQUAL(size_t{ 1 }, run->Error().step.value_or(99));
            VERIFY_IS_TRUE(run->Steps().empty());
            VERIFY_IS_TRUE(ran->empty());
            VERIFY_ARE_EQUAL(1, finished);
        }

        // Checking Number may produce a double, but the command still receives the original integer.
        auto const run = RequestRun::Start(registry,
            Read(LR"({"format": 1, "steps": [{"command": "test.count"}, {"command": "test.limited", "args": {"Amount": 8, "Side": "Right"}}]})"),
            {}, Source::Api);
        VERIFY_IS_TRUE(run->State() == RequestState::Done);
        VERIFY_ARE_EQUAL(size_t{ 2 }, ran->size());
        VERIFY_IS_TRUE(FindField(ran->back().second, L"Amount")->GetKind() == Value::Kind::Int);
        VERIFY_IS_TRUE(*FindField(ran->back().second, L"Amount") == Value(8));
        VERIFY_IS_TRUE(*FindField(ran->back().second, L"Side") == Value(L"Right"));

        // The metadata and direct calls still use Any; only request preflight applies exactKind.
        RunOptions direct;
        direct.args = { { L"Amount", Value(9) }, { L"Side", Value(L"Up") } };
        VERIFY_IS_TRUE(registry.Start(L"test.limited", std::move(direct))->State() == RunState::Done);
        VERIFY_IS_TRUE(*FindField(ran->back().second, L"Amount") == Value(9));
        VERIFY_IS_TRUE(*FindField(ran->back().second, L"Side") == Value(L"Up"));
    }

    TEST_METHOD(TheFirstStepThatDoesntFinishStopsTheRest)
    {
        CommandRegistry registry;
        auto ran = std::make_shared<std::vector<std::pair<std::wstring, Record>>>();
        RegisterCounter(registry, L"test.count", ran);
        VERIFY_IS_TRUE(registry.Register(Command(L"test.fail", L"Quantize"), [](Context& c) -> Task
        {
            c.Fail(L"No track is selected.");
            co_return {};
        }));

        // What an argument names in the app is checked only when its step runs. A track the app
        // doesn't have passes the checks, then stops its step after the step before it ran.
        auto rename = Command(L"test.rename", L"Rename track");
        auto track = Param(L"Track", ParamKind::Ref);
        track.refKind = L"track";
        track.resolve = [](Value const& answer, std::wstring& why) -> Value
        {
            if (answer.GetKind() == Value::Kind::Text && answer.AsText() == L"Piano")
            {
                return Value(Ref{ L"track", L"7" });
            }

            why = L"No track is called that.";
            return {};
        };
        rename.params = { track };
        VERIFY_IS_TRUE(registry.Register(rename, [](Context& c) -> Task
        {
            co_await c.Ask(L"Track");
            co_return {};
        }));

        auto run = RequestRun::Start(registry,
            Read(LR"({"format": 1, "steps": [{"command": "test.count"}, {"command": "test.fail"}, {"command": "test.count"}]})"),
            {}, Source::Script);
        VERIFY_IS_TRUE(run->State() == RequestState::Failed);
        VerifyCode(RequestErrorCode::Failed, run->Error());
        VERIFY_ARE_EQUAL(size_t{ 1 }, run->Error().step.value_or(99));
        VERIFY_ARE_EQUAL(std::wstring(L"No track is selected."), run->Error().message);
        VERIFY_ARE_EQUAL(size_t{ 2 }, run->Steps().size());
        VERIFY_IS_TRUE(run->Steps()[0].state == RunState::Done);
        VERIFY_IS_TRUE(run->Steps()[1].state == RunState::Failed);
        VERIFY_ARE_EQUAL(size_t{ 1 }, ran->size());

        run = RequestRun::Start(registry,
            Read(LR"({"format": 1, "steps": [{"command": "test.count"}, {"command": "test.rename", "args": {"Track": "Drums"}}]})"),
            {}, Source::Api);
        VERIFY_IS_TRUE(run->State() == RequestState::Failed);
        VerifyCode(RequestErrorCode::Failed, run->Error());
        VERIFY_ARE_EQUAL(size_t{ 1 }, run->Error().step.value_or(99));
        VERIFY_ARE_EQUAL(std::wstring(L"No track is called that."), run->Error().message);
        VERIFY_ARE_EQUAL(size_t{ 2 }, run->Steps().size());
        VERIFY_IS_TRUE(run->Steps()[1].state == RunState::Failed);
        VERIFY_ARE_EQUAL(size_t{ 2 }, ran->size());
    }

    TEST_METHOD(CancelWaitsForABusyStepAndStartsNoMore)
    {
        CommandRegistry registry;
        auto ran = std::make_shared<std::vector<std::pair<std::wstring, Record>>>();
        RegisterCounter(registry, L"test.count", ran);
        Gate gate;
        VERIFY_IS_TRUE(registry.Register(Command(L"test.busy", L"Write file"), [gate, ran](Context&) { return WaitAtGate(gate, ran); }));

        int finished = 0;
        auto run = RequestRun::Start(registry,
            Read(LR"({"format": 1, "steps": [{"command": "test.busy"}, {"command": "test.count"}]})"),
            {}, Source::Script, [&finished](RequestRun&) { finished++; });
        VERIFY_IS_TRUE(run->State() == RequestState::Running);
        VERIFY_IS_TRUE(gate.Busy());

        VERIFY_IS_TRUE(run->Cancel());
        VERIFY_IS_TRUE(run->State() == RequestState::Running);
        VERIFY_ARE_EQUAL(0, finished);

        // Whoever started it can let go; the busy step still ends it.
        std::weak_ptr<RequestRun> weak = run;
        run.reset();
        VERIFY_IS_FALSE(weak.expired());

        gate.Open();
        VERIFY_ARE_EQUAL(1, finished);
        VERIFY_ARE_EQUAL(size_t{ 1 }, ran->size());
        VERIFY_ARE_EQUAL(std::wstring(L"test.busy"), (*ran)[0].first);
        VERIFY_IS_TRUE(weak.expired());
    }

    TEST_METHOD(CancelBeforeTheBusyStepEndsReportsTheStepItStoppedAt)
    {
        CommandRegistry registry;
        auto ran = std::make_shared<std::vector<std::pair<std::wstring, Record>>>();
        RegisterCounter(registry, L"test.count", ran);
        Gate gate;
        VERIFY_IS_TRUE(registry.Register(Command(L"test.busy", L"Write file"), [gate, ran](Context&) { return WaitAtGate(gate, ran); }));

        std::wstring json;
        auto const run = RequestRun::Start(registry,
            Read(LR"({"format": 1, "steps": [{"command": "test.count"}, {"command": "test.busy"}, {"command": "test.count"}]})"),
            {}, Source::Script, [&json](RequestRun& done) { json = done.ToJson(); });

        VERIFY_IS_TRUE(run->Cancel());
        gate.Open();

        VERIFY_IS_TRUE(run->State() == RequestState::Canceled);
        VerifyCode(RequestErrorCode::Canceled, run->Error());
        VERIFY_ARE_EQUAL(size_t{ 2 }, run->Error().step.value_or(99));
        VERIFY_ARE_EQUAL(size_t{ 2 }, run->Steps().size());
        VERIFY_IS_TRUE(run->Steps()[1].state == RunState::Done);
        VERIFY_ARE_EQUAL(std::ptrdiff_t{ 1 }, std::count_if(ran->begin(), ran->end(), [](auto const& item) { return item.first == L"test.count"; }));

        JsonObject result{ nullptr };
        VERIFY_IS_TRUE(JsonObject::TryParse(winrt::hstring(json), result));
        VERIFY_ARE_EQUAL(std::wstring(L"canceled"), std::wstring(result.GetNamedString(L"status")));
        VERIFY_ARE_EQUAL(std::wstring(L"canceled"), std::wstring(result.GetNamedObject(L"error").GetNamedString(L"code")));
        VERIFY_ARE_EQUAL(2.0, result.GetNamedObject(L"error").GetNamedNumber(L"step"));
        VERIFY_IS_FALSE(run->Cancel());
    }

    TEST_METHOD(LaterStepsAreCheckedAgainBeforeTheyRun)
    {
        CommandRegistry registry;
        auto ran = std::make_shared<std::vector<std::pair<std::wstring, Record>>>();
        RegisterCounter(registry, L"test.count", ran);
        Gate gate;
        VERIFY_IS_TRUE(registry.Register(Command(L"test.busy", L"Write file"), [gate, ran](Context&) { return WaitAtGate(gate, ran); }));

        // What the app has open, and what it lets requests run, can change while a step waits.
        auto open = std::make_shared<std::wstring>(L"song");
        auto allowed = std::make_shared<bool>(true);
        RequestPolicy policy;
        policy.checkTarget = [open](std::wstring const& target) { return target == *open ? std::wstring{} : std::wstring(L"That isn't open."); };
        policy.allow = [allowed](CommandInfo const& info) { return *allowed || info.id != L"test.count" ? std::wstring{} : std::wstring(L"Not any more."); };

        std::wstring_view const json = LR"({"format": 1, "target": "song", "steps": [{"command": "test.busy"}, {"command": "test.count"}]})";

        // Nothing changes: both steps run.
        int finished = 0;
        auto const run = RequestRun::Start(registry, Read(json), policy, Source::Api, [&finished](RequestRun&) { finished++; });
        VERIFY_IS_TRUE(gate.Busy());
        gate.Open();
        VERIFY_IS_TRUE(run->State() == RequestState::Done);
        VERIFY_ARE_EQUAL(1, finished);
        VERIFY_ARE_EQUAL(size_t{ 2 }, ran->size());

        // change happens while test.busy waits. test.busy's result stands, and test.count never starts.
        auto const stopsBeforeTheSecondStep = [&](std::function<void()> const& change, RequestErrorCode code, std::wstring const& message)
        {
            ran->clear();
            int ended = 0;
            std::wstring reported;
            auto const held = RequestRun::Start(registry, Read(json), policy, Source::Api,
                [&ended, &reported](RequestRun& done) { ended++; reported = done.ToJson(); });
            VERIFY_IS_TRUE(held->State() == RequestState::Running);
            VERIFY_IS_TRUE(gate.Busy());

            change();
            gate.Open();

            VERIFY_IS_TRUE(held->State() == RequestState::Failed);
            VERIFY_ARE_EQUAL(1, ended);
            VerifyCode(code, held->Error());
            VERIFY_ARE_EQUAL(size_t{ 1 }, held->Error().step.value_or(99));
            VERIFY_IS_FALSE(held->Error().message.empty());
            if (!message.empty())
            {
                VERIFY_ARE_EQUAL(message, held->Error().message);
            }

            VERIFY_ARE_EQUAL(size_t{ 1 }, held->Steps().size());
            VERIFY_ARE_EQUAL(std::wstring(L"test.busy"), held->Steps()[0].command);
            VERIFY_IS_TRUE(held->Steps()[0].state == RunState::Done);
            VERIFY_ARE_EQUAL(size_t{ 1 }, ran->size());
            VERIFY_ARE_EQUAL(std::wstring(L"test.busy"), (*ran)[0].first);

            JsonObject result{ nullptr };
            VERIFY_IS_TRUE(JsonObject::TryParse(winrt::hstring(reported), result));
            VERIFY_ARE_EQUAL(std::wstring(L"failed"), std::wstring(result.GetNamedString(L"status")));
            auto const steps = result.GetNamedArray(L"steps");
            VERIFY_ARE_EQUAL(1u, steps.Size());
            VERIFY_ARE_EQUAL(std::wstring(L"done"), std::wstring(steps.GetObjectAt(0).GetNamedString(L"status")));
            VERIFY_ARE_EQUAL(std::wstring(RequestErrorName(code)), std::wstring(result.GetNamedObject(L"error").GetNamedString(L"code")));
            VERIFY_ARE_EQUAL(1.0, result.GetNamedObject(L"error").GetNamedNumber(L"step"));

            // It's over: Cancel does nothing, and finished isn't called again.
            VERIFY_IS_FALSE(held->Cancel());
            VERIFY_ARE_EQUAL(1, ended);
        };

        // The song was closed while the file was written.
        stopsBeforeTheSecondStep([open]() { *open = L"other"; }, RequestErrorCode::WrongTarget, L"That isn't open.");
        *open = L"song";

        // Requests may no longer run the second command.
        stopsBeforeTheSecondStep([allowed]() { *allowed = false; }, RequestErrorCode::NotAllowed, L"Not any more.");
        *allowed = true;

        // The second command was registered again, and now opens a dialog box.
        stopsBeforeTheSecondStep([&registry]()
        {
            VERIFY_IS_TRUE(registry.Unregister(L"test.count"));
            auto dialog = Command(L"test.count", L"Count");
            dialog.hasDialog = true;
            VERIFY_IS_TRUE(registry.Register(dialog, []() {}));
        }, RequestErrorCode::NotAllowed, {});
    }
};
