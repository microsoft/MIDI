// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include "EngineTests.h"

#include "MidiAppUtf8.h"
#include "MidiScriptStep.h"
#include "MidiScriptVariables.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;

namespace
{
    namespace catalog = ::midiscript::catalog;
    namespace variables = ::midiscript::variables;

    using ::midiscript::ForwardFrom;
    using ::midiscript::HostKind;
    using ::midiscript::HostNames;
    using ::midiscript::IClock;
    using ::midiscript::IHostValues;
    using ::midiscript::ISharedValues;
    using ::midiscript::IStepOutput;
    using ::midiscript::MessageOutcome;
    using ::midiscript::MessageResult;
    using ::midiscript::OnError;
    using ::midiscript::Step;
    using ::midiscript::StepServices;
    using ::midiscript::StepSettings;
    using ::midiscript::StepState;
    using ::midiscript::VariableValue;

    struct Ump
    {
        std::array<uint32_t, 4> Words{};
        uint8_t Count{ 1 };
    };

    Ump Midi2NoteOn(_In_ uint32_t group, _In_ uint32_t channel, _In_ uint32_t note)
    {
        return Ump{ { 0x40900000 | (group << 24) | (channel << 16) | (note << 8), 0x80000000, 0, 0 }, 2 };
    }

    Ump Midi2NoteOff(_In_ uint32_t group, _In_ uint32_t channel, _In_ uint32_t note)
    {
        return Ump{ { 0x40800000 | (group << 24) | (channel << 16) | (note << 8), 0, 0, 0 }, 2 };
    }

    Ump Midi1NoteOn(_In_ uint32_t group, _In_ uint32_t channel, _In_ uint32_t note, _In_ uint32_t velocity)
    {
        return Ump{ { 0x20900000 | (group << 24) | (channel << 16) | (note << 8) | velocity, 0, 0, 0 }, 1 };
    }

    template <typename T>
    int AsInt(_In_ T value)
    {
        return static_cast<int>(value);
    }

    class SteadyClock final : public IClock
    {
    public:
        uint64_t NowMicroseconds() noexcept override
        {
            auto const now = std::chrono::steady_clock::now().time_since_epoch();
            return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(now).count());
        }
    };

    struct Delivery
    {
        ForwardFrom From{ ForwardFrom::Script };
        uint32_t Output{ 0 };
        std::vector<uint32_t> Words{};
        uint64_t Timestamp{ 0 };
        std::vector<VariableValue> Run{};
    };

    class Recorder final : public IStepOutput
    {
    public:
        void Deliver(
            _In_ ForwardFrom from,
            _In_ uint32_t output,
            _In_reads_(wordCount) uint32_t const* words,
            _In_ uint8_t wordCount,
            _In_ uint64_t timestamp,
            _In_reads_opt_(runCount) VariableValue const* run,
            _In_ size_t runCount) noexcept override
        {
            try
            {
                Delivery delivery{ from, output, std::vector<uint32_t>(words, words + wordCount), timestamp, {} };

                if (run != nullptr)
                {
                    delivery.Run.assign(run, run + runCount);
                }

                Deliveries.push_back(std::move(delivery));

                if (Inside)
                {
                    Inside();
                }
            }
            catch (...)
            {
                Failed = true;
            }
        }

        void ReloadNeeded() noexcept override
        {
            Reloads++;
        }

        std::vector<Delivery> Deliveries{};
        uint32_t Reloads{ 0 };
        bool Failed{ false };

        // Runs inside a delivery, with the step's lock held.
        std::function<void()> Inside{};
    };

    class TestShared final : public ISharedValues
    {
    public:
        explicit TestShared(_In_ size_t count) :
            Values(count)
        {
        }

        VariableValue Get(_In_ size_t index) noexcept override
        {
            return index < Values.size() ? Values[index] : VariableValue{};
        }

        void Set(_In_ size_t index, _In_ VariableValue const& value) noexcept override
        {
            if (index < Values.size())
            {
                Values[index] = value;
            }
        }

        std::vector<VariableValue> Values{};
    };

    class TestHostValues final : public IHostValues
    {
    public:
        bool Get(_In_ size_t index, _Out_ double& value) noexcept override
        {
            value = 0;

            if (index != 0)
            {
                return false;
            }

            value = Tempo;
            return true;
        }

        double Tempo{ 120 };
    };

    // Generous time limits, so a busy test PC never times out a test that isn't about time.
    StepSettings Defaults()
    {
        StepSettings settings{};
        settings.Limits.TimeoutMicroseconds = 2'000'000;
        settings.Limits.LoadTimeoutMicroseconds = 2'000'000;

        return settings;
    }

    struct Harness
    {
        explicit Harness(_In_ StepSettings settings = Defaults(), _In_opt_ ISharedValues* shared = nullptr, _In_opt_ IHostValues* hostValues = nullptr)
        {
            StepServices services{};
            services.Clock = &Clock;
            services.Output = &Output;
            services.Shared = shared;
            services.HostValues = hostValues;

            Engine = std::make_unique<Step>(std::move(settings), services);
        }

        bool Load(_In_ std::string_view text)
        {
            bool const loaded = Engine->Load(text);

            if (!loaded)
            {
                Log::Comment((L"Didn't load: " + Engine->LastError()).c_str());
            }

            return loaded;
        }

        MessageResult Send(_In_ Ump const& message, _In_ std::vector<VariableValue> const& run = {}, _In_ uint64_t timestamp = 0)
        {
            auto const result = Engine->OnMessage(message.Words.data(), message.Count, timestamp, run.empty() ? nullptr : run.data(), run.size());

            if (result.Outcome == MessageOutcome::Failed)
            {
                Log::Comment((L"Failed: " + Engine->LastError()).c_str());
            }

            return result;
        }

        SteadyClock Clock{};
        Recorder Output{};

        // Last, so it's destroyed first: it ends its notes into Output.
        std::unique_ptr<Step> Engine{};
    };

    void VerifyHas(_In_ std::wstring const& text, _In_ std::wstring_view part)
    {
        bool const has = text.find(part) != std::wstring::npos;

        if (!has)
        {
            Log::Comment((L"Looked for \"" + std::wstring{ part } + L"\" in \"" + text + L"\"").c_str());
        }

        VERIFY_IS_TRUE(has);
    }

    void VerifyOutcome(_In_ MessageOutcome expected, _In_ MessageResult const& result)
    {
        VERIFY_ARE_EQUAL(AsInt(expected), AsInt(result.Outcome));
    }

    void VerifyState(_In_ StepState expected, _In_ Step const& step)
    {
        VERIFY_ARE_EQUAL(AsInt(expected), AsInt(step.State()));
    }

    // Loads each script in its own step, and checks it doesn't load for the reason given.
    void VerifyLoadErrors(_In_ std::vector<std::pair<std::string, std::wstring>> const& cases, _In_ StepSettings const& settings = Defaults())
    {
        for (auto const& [text, expected] : cases)
        {
            Log::Comment(midiapp::Utf8ToWide(std::string_view{ text }.substr(0, 200)).c_str());

            Harness h{ settings };
            VERIFY_IS_FALSE(h.Engine->Load(text));
            Log::Comment((L"Error: " + h.Engine->LastError()).c_str());
            VerifyState(StepState::LoadFailed, *h.Engine);
            VerifyHas(h.Engine->LastError(), expected);
        }
    }

    constexpr uint64_t AFewSeconds{ 5'000'000 };
}

void EngineTests::RunawayCallsTripTheBreaker()
{
    StepSettings settings = Defaults();
    settings.Limits.TimeoutMicroseconds = 20'000;
    settings.Limits.BreakerCount = 3;
    settings.Limits.BreakerWindowMicroseconds = 600'000'000;
    settings.OnError = OnError::PassThrough;

    Harness h{ settings };
    VERIFY_IS_TRUE(h.Load("function onMessage(m) { forward(m); while (true) {} }"));

    for (uint32_t call = 1; call <= 3; call++)
    {
        auto const result = h.Send(Midi2NoteOn(0, 0, 60));

        // Stopped at the timeout: not left running, and its forward thrown away.
        VerifyOutcome(MessageOutcome::Failed, result);
        VERIFY_IS_GREATER_THAN_OR_EQUAL(result.ElapsedMicroseconds, settings.Limits.TimeoutMicroseconds);
        VERIFY_IS_LESS_THAN(result.ElapsedMicroseconds, AFewSeconds);
        VerifyHas(h.Engine->LastError(), L"CallTooLong");
        VERIFY_ARE_EQUAL(size_t{ call }, h.Output.Deliveries.size());
        VERIFY_ARE_EQUAL(AsInt(ForwardFrom::PassThrough), AsInt(h.Output.Deliveries.back().From));
    }

    VerifyState(StepState::TurnedOff, *h.Engine);
    VERIFY_ARE_EQUAL(uint64_t{ 3 }, h.Engine->GetCounters().Errors);
    VERIFY_ARE_EQUAL(uint64_t{ 1 }, h.Engine->GetCounters().TurnedOff);

    // While it's off, a message is handled as for an error, but the script doesn't run.
    VerifyOutcome(MessageOutcome::NotRunning, h.Send(Midi2NoteOn(0, 0, 61)));
    VERIFY_ARE_EQUAL(size_t{ 4 }, h.Output.Deliveries.size());
    VERIFY_ARE_EQUAL(AsInt(ForwardFrom::PassThrough), AsInt(h.Output.Deliveries.back().From));
    VERIFY_ARE_EQUAL(uint64_t{ 3 }, h.Engine->GetCounters().Errors);

    // A change of names doesn't turn it back on.
    VERIFY_IS_FALSE(h.Engine->ChangeNames(HostNames{ { "octave" }, {}, {}, false }));
    VerifyState(StepState::TurnedOff, *h.Engine);

    // The person turns it back on, and the breaker starts over.
    VERIFY_IS_TRUE(h.Engine->Restart());
    VerifyState(StepState::Running, *h.Engine);
    VerifyOutcome(MessageOutcome::Failed, h.Send(Midi2NoteOn(0, 0, 60), { VariableValue{} }));
    VerifyState(StepState::Running, *h.Engine);
}

void EngineTests::RunawayTopLevelCodeDoesntLoad()
{
    StepSettings settings = Defaults();
    settings.Limits.LoadTimeoutMicroseconds = 50'000;
    settings.OnError = OnError::PassThrough;

    Harness h{ settings };

    uint64_t const start = h.Clock.NowMicroseconds();
    VERIFY_IS_FALSE(h.Engine->Load("while (true) {}\nfunction onMessage(m) { forward(m); }"));
    VERIFY_IS_LESS_THAN(h.Clock.NowMicroseconds() - start, AFewSeconds);

    VerifyState(StepState::LoadFailed, *h.Engine);
    VerifyHas(h.Engine->LastError(), L"TopLevelTooLong");

    // A script that didn't load passes nothing on, whatever OnError says, and isn't retried.
    VerifyOutcome(MessageOutcome::NotRunning, h.Send(Midi2NoteOn(0, 0, 60)));
    VERIFY_ARE_EQUAL(size_t{ 0 }, h.Output.Deliveries.size());
    VERIFY_IS_FALSE(h.Engine->ReloadPending());
    VERIFY_IS_FALSE(h.Engine->Reload());
}

void EngineTests::OutOfMemoryReloadsUntilTheBreakerTrips()
{
    // Catching the error doesn't help: running out of memory throws the copy away anyway.
    constexpr std::string_view hungry = R"(
function onMessage(m) {
  const hold = [];
  try {
    for (;;) {
      hold.push(new Array(4096).fill(m.note));
    }
  } catch (e) {
  }
  forward(m);
}
)";

    StepSettings settings = Defaults();
    settings.Limits.MemoryBytes = 256 * 1024;
    settings.Limits.BreakerCount = 3;
    settings.Limits.BreakerWindowMicroseconds = 600'000'000;

    Harness h{ settings };
    VERIFY_IS_TRUE(h.Load(hungry));

    for (uint32_t time = 1; time <= 2; time++)
    {
        VerifyOutcome(MessageOutcome::Failed, h.Send(Midi2NoteOn(0, 0, 60)));
        VerifyHas(h.Engine->LastError(), L"OutOfMemory");
        VERIFY_ARE_EQUAL(size_t{ 0 }, h.Output.Deliveries.size());

        VERIFY_IS_TRUE(h.Engine->ReloadPending());
        VerifyState(StepState::Loading, *h.Engine);
        VERIFY_ARE_EQUAL(time, h.Output.Reloads);

        // Until it's back, messages are handled as for a start in progress.
        VerifyOutcome(MessageOutcome::NotRunning, h.Send(Midi2NoteOn(0, 0, 61)));

        VERIFY_IS_TRUE(h.Engine->Reload());
        VerifyState(StepState::Running, *h.Engine);
        VERIFY_IS_FALSE(h.Engine->ReloadPending());
    }

    // The third time within the window, the breaker turns it off instead of reloading it.
    VerifyOutcome(MessageOutcome::Failed, h.Send(Midi2NoteOn(0, 0, 60)));
    VerifyState(StepState::TurnedOff, *h.Engine);
    VERIFY_IS_FALSE(h.Engine->ReloadPending());
    VERIFY_IS_FALSE(h.Engine->Reload());
    VERIFY_ARE_EQUAL(2u, h.Output.Reloads);
    VERIFY_ARE_EQUAL(uint64_t{ 3 }, h.Engine->GetCounters().Errors);
    VERIFY_ARE_EQUAL(uint64_t{ 1 }, h.Engine->GetCounters().TurnedOff);
}

void EngineTests::OutOfMemoryInTopLevelCodeDoesntRetry()
{
    StepSettings settings = Defaults();
    settings.Limits.MemoryBytes = 256 * 1024;

    Harness h{ settings };
    VERIFY_IS_FALSE(h.Engine->Load("const hold = [];\nfor (;;) { hold.push(new Array(4096).fill(0)); }\nfunction onMessage(m) {}"));
    VerifyState(StepState::LoadFailed, *h.Engine);
    VerifyHas(h.Engine->LastError(), L"OutOfMemory");
    VERIFY_IS_FALSE(h.Engine->ReloadPending());
    VERIFY_ARE_EQUAL(0u, h.Output.Reloads);

    // Running out of memory while compiling fails the same way: one string longer than the limit.
    std::string big{ "const big = \"" };
    big.append(300 * 1024, 'a');
    big.append("\";\nfunction onMessage(m) {}");

    settings.Limits.ScriptBytes = big.size() + 1;
    VerifyLoadErrors({ { big, L"OutOfMemory" } }, settings);
}

void EngineTests::StackOverflowIsARangeError()
{
    Harness h{};
    VERIFY_IS_TRUE(h.Load(R"(
function deeper(n) { return deeper(n + 1) + 1; }

function onMessage(m) {
  if (m.note === 1) {
    deeper(0);
  }
  try {
    deeper(0);
  } catch (e) {
    if (e instanceof RangeError) {
      forward(m);
    }
  }
}
)"));

    // Caught by the script.
    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(0, 0, 60)));
    VERIFY_ARE_EQUAL(size_t{ 1 }, h.Output.Deliveries.size());

    // Not caught: an ordinary error, and the next message runs normally.
    VerifyOutcome(MessageOutcome::Failed, h.Send(Midi2NoteOn(0, 0, 1)));
    VerifyHas(h.Engine->LastError(), L"RangeError");

    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(0, 0, 62)));
    VERIFY_ARE_EQUAL(size_t{ 2 }, h.Output.Deliveries.size());
    VerifyState(StepState::Running, *h.Engine);
}

void EngineTests::RefusedJavaScriptDoesntLoad()
{
    VerifyLoadErrors({
        { "const big = 10n;\nfunction onMessage(m) {}", L"RefusedSyntax" },
        { "async function later() {}\nfunction onMessage(m) {}", L"RefusedSyntax" },
        { "function* notes() {}\nfunction onMessage(m) {}", L"RefusedSyntax" },
        { "function onMessage(m) { import(\"other\"); }", L"RefusedSyntax" },
        { "import other from \"other\";\nfunction onMessage(m) {}", L"SyntaxError" },
        { "function onMessage(m) { return /a/.test(\"a\"); }", L"SyntaxError" },
        { "function onMessage(m) { with (m) {} }", L"SyntaxError" },
        { "const onMessage = function (m) {};", L"MissingOnMessage" },
        { "function onMessage(m) {", L"SyntaxError" },
        });

    // The checks on the text come before anything else.
    StepSettings small = Defaults();
    small.Limits.ScriptBytes = 16;
    VerifyLoadErrors({ { "function onMessage(m) {}", L"ScriptTooBig" } }, small);
    VerifyLoadErrors({ { "function onMessage(m) {} // \xC3", L"ScriptNotUtf8" } });
}

void EngineTests::CompilersAreGone()
{
    Harness h{};
    VERIFY_IS_TRUE(h.Load(R"(
function refused(make) {
  try {
    make();
    return false;
  } catch (e) {
    return e instanceof TypeError || e instanceof ReferenceError;
  }
}

function onMessage(m) {
  const gone =
    typeof eval === "undefined" &&
    typeof Function === "undefined" &&
    typeof Math.random === "undefined" &&
    typeof Promise === "undefined" &&
    typeof parseInt === "undefined";

  const blocked =
    refused(() => eval("1")) &&
    refused(() => (function () {}).constructor("return 1")) &&
    refused(() => (() => {}).constructor("return 1")) &&
    refused(() => Reflect.construct((function () {}).constructor, ["return 1"]));

  if (gone && blocked) {
    forward(m);
  }
}
)"));

    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(0, 0, 60)));
    VERIFY_ARE_EQUAL(size_t{ 1 }, h.Output.Deliveries.size());
}

void EngineTests::GlobalsMatchTheCatalog()
{
    Harness h{};
    VERIFY_IS_TRUE(h.Load(R"(
console.log(Object.getOwnPropertyNames(globalThis).sort().join(","));
console.log(Object.getOwnPropertySymbols(globalThis).map(String).join(","));
function onMessage(m) {}
)"));

    std::vector<std::string> expected{ "onMessage" };

    for (auto const name : catalog::JavaScriptGlobals)
    {
        expected.emplace_back(name);
    }

    for (auto const& global : catalog::Globals)
    {
        expected.emplace_back(global.Name);
    }

    std::sort(expected.begin(), expected.end());

    std::wstring joined{};

    for (auto const& name : expected)
    {
        joined.append(joined.empty() ? L"" : L",");
        joined.append(name.begin(), name.end());
    }

    auto const lines = h.Engine->TakeConsole();
    VERIFY_ARE_EQUAL(size_t{ 2 }, lines.size());
    VERIFY_ARE_EQUAL(joined, lines[0].Text);

    // QuickJS-ng's own label for the global object, which only Object.prototype.toString reads.
    VERIFY_ARE_EQUAL(std::wstring{ L"Symbol(Symbol.toStringTag)" }, lines[1].Text);
}

void EngineTests::MessageBuffersStayPut()
{
    Harness h{};
    VERIFY_IS_TRUE(h.Load(R"(
function stays(message) {
  const buffer = message.words.buffer;

  if (typeof buffer.transfer !== "undefined" ||
      typeof buffer.transferToFixedLength !== "undefined" ||
      typeof buffer.transferToImmutable !== "undefined" ||
      buffer.resizable !== false ||
      buffer.byteLength !== 16) {
    return false;
  }

  try {
    buffer.resize(32);
    return false;
  } catch (e) {
    if (!(e instanceof TypeError)) {
      return false;
    }
  }

  return message.words.length === 4 && buffer.byteLength === 16;
}

function onMessage(m) {
  const made = midi.newMessage();

  if (!stays(m) || !stays(made)) {
    return;
  }

  // Both still work after the attempts.
  m.words[1] = 0x12345678;
  made.copyFrom(m);
  made.note = 64;
  forward(m);
  forward(made);
}
)"));

    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(0, 0, 60)));
    VERIFY_ARE_EQUAL(size_t{ 2 }, h.Output.Deliveries.size());
    VERIFY_ARE_EQUAL(0x40903C00u, h.Output.Deliveries[0].Words[0]);
    VERIFY_ARE_EQUAL(0x12345678u, h.Output.Deliveries[0].Words[1]);
    VERIFY_ARE_EQUAL(0x40904000u, h.Output.Deliveries[1].Words[0]);
    VERIFY_ARE_EQUAL(0x12345678u, h.Output.Deliveries[1].Words[1]);
}

void EngineTests::MistakesAreIgnoredAndCounted()
{
    StepSettings settings = Defaults();
    settings.Names = HostNames{ { "octave" }, { "count" }, { "tempo" }, false };

    TestShared shared{ 1 };
    TestHostValues hostValues{};
    Harness h{ settings, &shared, &hostValues };

    VERIFY_IS_TRUE(h.Load(R"(
midi.declare({ outputs: ["notes"] });

function onMessage(m) {
  // Writes that are ignored and counted: 9.
  m.velcity = 100;
  m.raw.nope = 1;
  run.nope = 1;
  shared.nope = 1;
  host.tempo = 1;
  outputs.notes = 2;
  m.kind = Kind.NoteOff;
  m.note = "60";
  m.getBits = null;

  // Reads of names that aren't there give undefined, and are never counted.
  if (m.nope !== undefined || run.nope !== undefined || host.nope !== undefined || outputs.nope !== undefined) {
    return;
  }

  // Nothing new was made.
  if ("velcity" in m || Object.isExtensible(m) || typeof m.getBits !== "function") {
    return;
  }

  forward(m);
}
)"));

    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(0, 0, 60), { VariableValue{} }));
    VERIFY_ARE_EQUAL(size_t{ 1 }, h.Output.Deliveries.size());
    VERIFY_ARE_EQUAL(0x40903C00u, h.Output.Deliveries[0].Words[0]);
    VERIFY_ARE_EQUAL(uint64_t{ 9 }, h.Engine->GetCounters().Ignored);
    VERIFY_ARE_EQUAL(uint64_t{ 0 }, h.Engine->GetCounters().Errors);
    VERIFY_IS_FALSE(shared.Values[0].IsSet);
}

void EngineTests::CheckingModeThrowsInstead()
{
    std::vector<std::pair<std::string, std::wstring>> const cases{
        { "m.velcity = 100;", L"NameNotThere" },
        { "const x = m.velcity;", L"NameNotThere" },
        { "m.raw.nope = 1;", L"NameNotThere" },
        { "const x = run.nope;", L"NameNotThere" },
        { "shared.nope = 1;", L"NameNotThere" },
        { "const x = host.nope;", L"NameNotThere" },
        { "const x = outputs.nope;", L"NameNotThere" },
        { "host.tempo = 1;", L"ReadOnly" },
        { "m.kind = 3;", L"ReadOnly" },
        { "m.note = \"60\";", L"NotANumber" },
        { "forward(m, 5);", L"NoSuchOutput" },
        { "forward({});", L"NotAMessage" },
    };

    for (auto const& [statement, expected] : cases)
    {
        Log::Comment(midiapp::Utf8ToWide(statement).c_str());

        StepSettings settings = Defaults();
        settings.Checking = true;
        settings.Names = HostNames{ { "octave" }, { "count" }, { "tempo" }, false };

        TestShared shared{ 1 };
        TestHostValues hostValues{};
        Harness h{ settings, &shared, &hostValues };

        VERIFY_IS_TRUE(h.Load("function onMessage(m) { " + statement + " forward(m); }"));
        VerifyOutcome(MessageOutcome::Failed, h.Send(Midi2NoteOn(0, 0, 60), { VariableValue{} }));
        VerifyHas(h.Engine->LastError(), expected);
        VERIFY_ARE_EQUAL(size_t{ 0 }, h.Output.Deliveries.size());
        VERIFY_ARE_EQUAL(uint64_t{ 0 }, h.Engine->GetCounters().Ignored);
    }

    // A name that's there, but not on this message, still reads undefined.
    StepSettings settings = Defaults();
    settings.Checking = true;

    Harness h{ settings };
    VERIFY_IS_TRUE(h.Load("function onMessage(m) { if (m.controller === undefined) { forward(m); } }"));
    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(0, 0, 60)));
    VERIFY_ARE_EQUAL(size_t{ 1 }, h.Output.Deliveries.size());
}

void EngineTests::HostGlobalsCantBeReplaced()
{
    VerifyLoadErrors({
        { "let forward = 1;\nfunction onMessage(m) {}", L"SyntaxError: redeclaration of 'forward'" },
        { "const midi = {};\nfunction onMessage(m) {}", L"SyntaxError: redeclaration of 'midi'" },
        { "class Kind {}\nfunction onMessage(m) {}", L"SyntaxError: redeclaration of 'Kind'" },
        { "function run() {}\nfunction onMessage(m) {}", L"TypeError: cannot define variable 'run'" },
        { "var shared = 1;\nfunction onMessage(m) {}", L"TypeError: 'shared' is read-only" },
        { "midi.newMessage = null;\nfunction onMessage(m) {}", L"TypeError: 'newMessage' is read-only" },
        { "Kind.NoteOn = 2;\nfunction onMessage(m) {}", L"TypeError: 'NoteOn' is read-only" },
        });

    Harness h{};
    VERIFY_IS_TRUE(h.Load("function onMessage(m) { forward = null; }"));
    VerifyOutcome(MessageOutcome::Failed, h.Send(Midi2NoteOn(0, 0, 60)));
    VerifyHas(h.Engine->LastError(), L"TypeError");
}

void EngineTests::DeclareAppliesItsSettings()
{
    {
        StepSettings settings = Defaults();
        settings.Names.IgnoreCase = true;

        Harness h{ settings };
        VERIFY_IS_TRUE(h.Load(R"(
midi.declare({ outputs: ["notes", "drums"], fullScale: undefined });
function onMessage(m) {
  forward(m, outputs.drums);
  forward(m, outputs.NOTES);
}
)"));

        auto const names = h.Engine->OutputNames();
        VERIFY_ARE_EQUAL(size_t{ 2 }, names.size());
        VERIFY_IS_TRUE(names[0] == "notes" && names[1] == "drums");
        VERIFY_ARE_EQUAL(2u, h.Engine->OutputCount());

        VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(0, 0, 60)));
        VERIFY_ARE_EQUAL(size_t{ 2 }, h.Output.Deliveries.size());
        VERIFY_ARE_EQUAL(1u, h.Output.Deliveries[0].Output);
        VERIFY_ARE_EQUAL(0u, h.Output.Deliveries[1].Output);
    }

    // A MIDI 1.0 note on with velocity 0 is a note off unless the script says otherwise.
    for (bool const noteOff : { true, false })
    {
        Harness h{};
        std::string text{ noteOff ? "" : "midi.declare({ velocityZeroIsNoteOff: false });\n" };
        text.append("function onMessage(m) { if (m.kind === Kind.NoteOn) { forward(m); } }");

        VERIFY_IS_TRUE(h.Load(text));
        VERIFY_ARE_EQUAL(1u, h.Engine->OutputCount());
        VerifyOutcome(MessageOutcome::Ran, h.Send(Midi1NoteOn(0, 0, 60, 0)));
        VERIFY_ARE_EQUAL(size_t{ noteOff ? 0u : 1u }, h.Output.Deliveries.size());
    }

    // Full scale reads a 7-bit velocity on the 16-bit scale.
    for (bool const fullScale : { true, false })
    {
        Harness h{};
        std::string text{ fullScale ? "midi.declare({ fullScale: true });\n" : "" };
        text.append("function onMessage(m) { if (m.velocity === 65535 || m.velocity === 127) { forward(m); } console.log(String(m.velocity)); }");

        VERIFY_IS_TRUE(h.Load(text));
        VerifyOutcome(MessageOutcome::Ran, h.Send(Midi1NoteOn(0, 0, 60, 127)));
        VERIFY_ARE_EQUAL(size_t{ 1 }, h.Output.Deliveries.size());

        auto const lines = h.Engine->TakeConsole();
        VERIFY_ARE_EQUAL(size_t{ 1 }, lines.size());
        VERIFY_ARE_EQUAL(std::wstring{ fullScale ? L"65535" : L"127" }, lines[0].Text);
    }
}

void EngineTests::DeclareRefusesBadSettings()
{
    VerifyLoadErrors({
        { "midi.declare({ outputs: [\"a\"] });\nmidi.declare({ outputs: [\"b\"] });\nfunction onMessage(m) {}", L"DeclareTwice" },
        { "midi.declare({ color: 1 });\nfunction onMessage(m) {}", L"DeclareUnknownSetting" },
        { "midi.declare({ [Symbol()]: 1 });\nfunction onMessage(m) {}", L"DeclareUnknownSetting: Symbol()" },
        { "midi.declare({ fullScale: 1 });\nfunction onMessage(m) {}", L"DeclareNotBoolean" },
        { "midi.declare({ velocityZeroIsNoteOff: \"no\" });\nfunction onMessage(m) {}", L"DeclareNotBoolean" },
        { "midi.declare({ outputs: \"a\" });\nfunction onMessage(m) {}", L"DeclareOutputsNotList" },
        { "midi.declare({ outputs: [1] });\nfunction onMessage(m) {}", L"DeclareOutputsNotList" },
        { "midi.declare({ outputs: [] });\nfunction onMessage(m) {}", L"DeclareOutputsCount" },
        { "midi.declare({ outputs: [\"a\", \"A\"] });\nfunction onMessage(m) {}", L"DeclareOutputDuplicate" },
        { "midi.declare({ outputs: [\"1a\"] });\nfunction onMessage(m) {}", L"DeclareOutputName" },
        { "midi.declare({ outputs: [\"\"] });\nfunction onMessage(m) {}", L"DeclareOutputName" },
        { "midi.declare([]);\nfunction onMessage(m) {}", L"DeclareNotObject" },
        { "midi.declare(null);\nfunction onMessage(m) {}", L"DeclareNotObject" },
        { "midi.declare(5);\nfunction onMessage(m) {}", L"DeclareNotObject" },
        { "midi.declare(Object.create({ fullScale: true }));\nfunction onMessage(m) {}", L"DeclareNotObject" },

        // Calling it with nothing declares nothing, and is still the one call.
        { "midi.declare();\nmidi.declare({});\nfunction onMessage(m) {}", L"DeclareTwice" },
        });

    // A bad setting stops the whole declare: nothing in it applies.
    {
        Harness h{};
        VERIFY_IS_TRUE(h.Load(R"(
try { midi.declare({ outputs: ["a", "b"], fullScale: 1 }); } catch (e) {}
function onMessage(m) { forward(m, 1); }
)"));
        VERIFY_ARE_EQUAL(1u, h.Engine->OutputCount());
    }

    // Outputs are Patchbay's. The Sequencer's input scripts have one output.
    StepSettings sequencer = Defaults();
    sequencer.Host = HostKind::SequencerInput;
    VerifyLoadErrors({ { "midi.declare({ outputs: [\"a\"] });\nfunction onMessage(m) {}", L"DeclareNotInThisHost" } }, sequencer);

    // Only top-level code can declare.
    Harness h{};
    VERIFY_IS_TRUE(h.Load("function onMessage(m) { midi.declare({ fullScale: true }); }"));
    VerifyOutcome(MessageOutcome::Failed, h.Send(Midi2NoteOn(0, 0, 60)));
    VerifyHas(h.Engine->LastError(), L"DeclareOutsideTopLevel");
}

void EngineTests::ForwardChecksItsArguments()
{
    StepSettings settings = Defaults();
    settings.Limits.ForwardsPerCall = 4;

    Harness h{ settings };
    VERIFY_IS_TRUE(h.Load(R"(
midi.declare({ outputs: ["a", "b"] });

// Top-level code can't forward, and isn't counted for trying.
if (forward(midi.newMessage()) !== false) {
  throw new Error("forwarded from top-level code");
}

function onMessage(m) {
  // Ignored and counted: 7.
  const bad = [
    forward(m, 2),
    forward(m, -1),
    forward(m, 1.5),
    forward(m, "a"),
    forward(m, undefined),
    forward({}),
    forward(),
  ];

  if (bad.some((result) => result !== false)) {
    return;
  }

  // Four go out, and six are refused over the cap.
  for (let index = 0; index < 10; index++) {
    forward(m, index % 2);
  }
}
)"));

    VERIFY_ARE_EQUAL(uint64_t{ 0 }, h.Engine->GetCounters().Ignored);

    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(0, 0, 60)));
    VERIFY_ARE_EQUAL(size_t{ 4 }, h.Output.Deliveries.size());

    for (uint32_t index = 0; index < 4; index++)
    {
        VERIFY_ARE_EQUAL(index % 2, h.Output.Deliveries[index].Output);
    }

    VERIFY_ARE_EQUAL(uint64_t{ 7 }, h.Engine->GetCounters().Ignored);
    VERIFY_ARE_EQUAL(uint64_t{ 6 }, h.Engine->GetCounters().Refused);
}

void EngineTests::ForwardsCarryTheirRunValues()
{
    StepSettings settings = Defaults();
    settings.Names.Run = { "octave" };

    Harness h{ settings };
    VERIFY_IS_TRUE(h.Load(R"(
function onMessage(m) {
  run.octave = run.octave + 1;
  forward(m);
  run.octave = 4;
  m.note = 1;
  forward(m);
}
)"));

    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(0, 0, 60), { variables::FromNumber(2) }, 5000));
    VERIFY_ARE_EQUAL(size_t{ 2 }, h.Output.Deliveries.size());

    // Each forward carries the words and the run values as they were when it was made, and the
    // timestamp of the message that started the call.
    VERIFY_ARE_EQUAL(0x40903C00u, h.Output.Deliveries[0].Words[0]);
    VERIFY_IS_TRUE(h.Output.Deliveries[0].Run == std::vector<VariableValue>{ variables::FromNumber(3) });
    VERIFY_ARE_EQUAL(0x40900100u, h.Output.Deliveries[1].Words[0]);
    VERIFY_IS_TRUE(h.Output.Deliveries[1].Run == std::vector<VariableValue>{ variables::FromNumber(4) });
    VERIFY_ARE_EQUAL(uint64_t{ 5000 }, h.Output.Deliveries[0].Timestamp);
    VERIFY_ARE_EQUAL(uint64_t{ 5000 }, h.Output.Deliveries[1].Timestamp);

    // The host has to give every run value it names.
    VerifyOutcome(MessageOutcome::NotRunning, h.Send(Midi2NoteOn(0, 0, 60)));
}

void EngineTests::AnErrorPassesTheOriginalThrough()
{
    constexpr std::string_view throws = R"(
function onMessage(m) {
  run.octave = 5;
  m.note = 1;
  forward(m);
  if (m.group === 1) {
    throw new Error("stop");
  }
}
)";

    for (auto const onError : { OnError::PassThrough, OnError::Drop })
    {
        StepSettings settings = Defaults();
        settings.Names.Run = { "octave" };
        settings.OnError = onError;

        Harness h{ settings };
        VERIFY_IS_TRUE(h.Load(throws));

        auto const original = Midi2NoteOn(1, 0, 60);
        VerifyOutcome(MessageOutcome::Failed, h.Send(original, { variables::FromNumber(2) }, 7000));
        VerifyHas(h.Engine->LastError(), L"stop");
        VERIFY_ARE_EQUAL(uint64_t{ 1 }, h.Engine->GetCounters().Errors);

        if (onError == OnError::Drop)
        {
            VERIFY_ARE_EQUAL(size_t{ 0 }, h.Output.Deliveries.size());
            continue;
        }

        // The forward made before the error is gone. The message goes on as it came in, with
        // the run values it came in with.
        VERIFY_ARE_EQUAL(size_t{ 1 }, h.Output.Deliveries.size());

        auto const& passed = h.Output.Deliveries[0];
        VERIFY_ARE_EQUAL(AsInt(ForwardFrom::PassThrough), AsInt(passed.From));
        VERIFY_ARE_EQUAL(0u, passed.Output);
        VERIFY_IS_TRUE(passed.Words == std::vector<uint32_t>(original.Words.begin(), original.Words.begin() + original.Count));
        VERIFY_IS_TRUE(passed.Run == std::vector<VariableValue>{ variables::FromNumber(2) });
        VERIFY_ARE_EQUAL(uint64_t{ 7000 }, passed.Timestamp);
    }
}

void EngineTests::NotesEndWhenACopyIsThrownAway()
{
    constexpr std::string_view transposer = R"(
function onMessage(m) {
  if (m.kind === Kind.NoteOn || m.kind === Kind.NoteOff) {
    m.note += 12;
  }
  forward(m);
}
)";

    Harness h{};
    VERIFY_IS_TRUE(h.Load(transposer));

    auto const verifyEnded = [&](uint32_t note)
        {
            VERIFY_IS_FALSE(h.Output.Deliveries.empty());

            auto const& ended = h.Output.Deliveries.back();
            VERIFY_ARE_EQUAL(AsInt(ForwardFrom::Host), AsInt(ended.From));
            VERIFY_ARE_EQUAL(0u, ended.Output);
            VERIFY_ARE_EQUAL(size_t{ 2 }, ended.Words.size());
            VERIFY_ARE_EQUAL(Midi2NoteOff(2, 3, note).Words[0], ended.Words[0]);
            VERIFY_IS_TRUE(ended.Run.empty());
            VERIFY_ARE_EQUAL(uint64_t{ 0 }, ended.Timestamp);
        };

    // Routing starts again: the old copy's note ends, as it sent it.
    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(2, 3, 60), {}, 9000));
    VERIFY_ARE_EQUAL(0x42934800u, h.Output.Deliveries.back().Words[0]);
    VERIFY_IS_TRUE(h.Engine->Restart());
    VERIFY_ARE_EQUAL(size_t{ 2 }, h.Output.Deliveries.size());
    verifyEnded(72);

    // A note the script ended itself isn't ended again.
    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(2, 3, 60)));
    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOff(2, 3, 60)));
    h.Engine->Stop();
    VERIFY_ARE_EQUAL(size_t{ 4 }, h.Output.Deliveries.size());
    VerifyState(StepState::Stopped, *h.Engine);

    // Routing stops.
    VERIFY_IS_TRUE(h.Engine->Restart());
    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(2, 3, 61)));
    h.Engine->Stop();
    VERIFY_ARE_EQUAL(size_t{ 6 }, h.Output.Deliveries.size());
    verifyEnded(73);

    // The script is edited.
    VERIFY_IS_TRUE(h.Engine->Restart());
    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(2, 3, 62)));
    VERIFY_IS_TRUE(h.Load("function onMessage(m) { forward(m); }"));
    VERIFY_ARE_EQUAL(size_t{ 8 }, h.Output.Deliveries.size());
    verifyEnded(74);

    // The step is removed.
    VERIFY_IS_TRUE(h.Load(transposer));
    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(2, 3, 63)));
    h.Engine.reset();
    VERIFY_ARE_EQUAL(size_t{ 10 }, h.Output.Deliveries.size());
    verifyEnded(75);
}

void EngineTests::ACallInsideACallIsRefused()
{
    Harness h{};
    VERIFY_IS_TRUE(h.Load("function onMessage(m) { forward(m); }"));

    MessageResult inner{ MessageOutcome::Ran };
    StepState state{ StepState::Stopped };
    bool restarted{ true };

    h.Output.Inside = [&]()
        {
            // None of these may hang: the delivery runs with the step's lock held.
            auto const again = Midi2NoteOn(0, 0, 61);
            inner = h.Engine->OnMessage(again.Words.data(), again.Count, 0, nullptr, 0);
            state = h.Engine->State();
            restarted = h.Engine->Restart();
            static_cast<void>(h.Engine->GetCounters());
        };

    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(0, 0, 60)));
    VerifyOutcome(MessageOutcome::NotRunning, inner);
    VERIFY_ARE_EQUAL(AsInt(StepState::Running), AsInt(state));
    VERIFY_IS_FALSE(restarted);
    VERIFY_ARE_EQUAL(size_t{ 1 }, h.Output.Deliveries.size());

    h.Output.Inside = nullptr;
}

void EngineTests::SharedAndHostValuesReachTheHost()
{
    StepSettings settings = Defaults();
    settings.Names = HostNames{ {}, { "noteCount" }, { "tempo" }, true };

    TestShared shared{ 1 };
    TestHostValues hostValues{};
    Harness h{ settings, &shared, &hostValues };

    VERIFY_IS_TRUE(h.Load(R"(
function onMessage(m) {
  shared.noteCount = (shared.NOTECOUNT ?? 0) + 1;
  if (host.tempo === 120 && host.Tempo === 120) {
    forward(m);
  }
}
)"));

    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(0, 0, 60)));
    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(0, 0, 61)));
    VERIFY_IS_TRUE(shared.Values[0] == variables::FromNumber(2));
    VERIFY_ARE_EQUAL(size_t{ 2 }, h.Output.Deliveries.size());

    // A host value that isn't available reads undefined.
    hostValues.Tempo = 90;
    VerifyOutcome(MessageOutcome::Ran, h.Send(Midi2NoteOn(0, 0, 62)));
    VERIFY_ARE_EQUAL(size_t{ 2 }, h.Output.Deliveries.size());
}
