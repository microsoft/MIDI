// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include "CoreTests.h"

#include "MidiScriptConsole.h"
#include "MidiScriptNoteTracker.h"
#include "MidiScriptText.h"
#include "MidiScriptTokenScan.h"
#include "MidiScriptVariables.h"

#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;

namespace
{
    namespace variables = ::midiscript::variables;

    using ::midiscript::ValueKind;
    using ::midiscript::VariableValue;
    using Words = std::array<uint32_t, 4>;

    VariableValue Scaled(uint32_t raw, uint32_t range, ValueKind kind)
    {
        return VariableValue{ true, raw, range, kind };
    }

    double ReadOr(VariableValue const& value, bool fullScale)
    {
        return variables::Read(value, fullScale).value_or(-1);
    }

    double ReadAtOr(VariableValue const& value, uint8_t bits)
    {
        return variables::ReadAt(value, bits).value_or(-1);
    }

    std::wstring Wide(std::string const& text)
    {
        // The test scripts are ASCII.
        std::wstring wide{};

        for (char const c : text)
        {
            wide.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
        }

        return wide;
    }

    void ExpectRefused(std::string_view script, std::string_view token)
    {
        auto const result = ::midiscript::ScanTokens(script);

        if (result.Refused != token)
        {
            Log::Error(String().Format(L"Script: %s\nExpected %s, got %s",
                Wide(std::string(script)).c_str(), Wide(std::string(token)).c_str(), Wide(result.Refused).c_str()));
        }

        VERIFY_ARE_EQUAL(Wide(std::string(token)), Wide(result.Refused));
    }

    void ExpectAllowed(std::string_view script)
    {
        ExpectRefused(script, "");
    }

    struct Sent
    {
        uint32_t Output;
        Words Message;
    };

    std::vector<Sent> EndAll(::midiscript::NoteTracker& tracker)
    {
        std::vector<Sent> sent{};

        tracker.EndAll([&](uint32_t output, Words const& words) noexcept
        {
            try
            {
                sent.push_back(Sent{ output, words });
            }
            catch (...)
            {
            }
        });

        return sent;
    }
}

// ---- variables (section 7)

void VariablesTests::ReadsFollowSectionSeven()
{
    VERIFY_IS_FALSE(variables::Read(VariableValue{}, false).has_value());
    VERIFY_IS_FALSE(variables::Read(VariableValue{}, true).has_value());

    VariableValue const plain{ true, 64, 0, ValueKind::Plain };
    VERIFY_ARE_EQUAL(64.0, ReadOr(plain, false));
    VERIFY_ARE_EQUAL(64.0, ReadOr(plain, true));

    // A stored 7-bit 64 reads as 64 by default. With fullScale, as 32,768 when it's a velocity,
    // and 2,147,483,648 when it's a controller value.
    auto const velocity = Scaled(64, 127, ValueKind::Velocity);
    VERIFY_ARE_EQUAL(64.0, ReadOr(velocity, false));
    VERIFY_ARE_EQUAL(32768.0, ReadOr(velocity, true));

    auto const value = Scaled(64, 127, ValueKind::Value);
    VERIFY_ARE_EQUAL(64.0, ReadOr(value, false));
    VERIFY_ARE_EQUAL(2147483648.0, ReadOr(value, true));

    // A MIDI 2.0 velocity reads as the number the message held.
    auto const velocity16 = Scaled(0xC000, 0xFFFF, ValueKind::Velocity);
    VERIFY_ARE_EQUAL(static_cast<double>(0xC000), ReadOr(velocity16, false));
    VERIFY_ARE_EQUAL(static_cast<double>(0xC000), ReadOr(velocity16, true));

    // A percent always reads on the 32-bit scale: 50% reads 2,147,483,648.
    auto const percent = Scaled(5000, 10000, ValueKind::Percent);
    VERIFY_ARE_EQUAL(2147483648.0, ReadOr(percent, false));
    VERIFY_ARE_EQUAL(2147483648.0, ReadOr(percent, true));
    VERIFY_ARE_EQUAL(4294967295.0, ReadOr(Scaled(10000, 10000, ValueKind::Percent), false));
    VERIFY_ARE_EQUAL(0.0, ReadOr(Scaled(0, 10000, ValueKind::Percent), false));
}

void VariablesTests::ReadAtConverts()
{
    VERIFY_ARE_EQUAL(127.0, ReadAtOr(Scaled(0xFFFF, 0xFFFF, ValueKind::Velocity), 7));
    VERIFY_ARE_EQUAL(static_cast<double>(0xFFFF), ReadAtOr(Scaled(127, 127, ValueKind::Velocity), 16));
    VERIFY_ARE_EQUAL(static_cast<double>(0xC104), ReadAtOr(Scaled(96, 127, ValueKind::Velocity), 16));
    VERIFY_ARE_EQUAL(87.0, ReadAtOr(Scaled(0xAEBA, 0xFFFF, ValueKind::Velocity), 7));
    VERIFY_ARE_EQUAL(64.0, ReadAtOr(Scaled(5000, 10000, ValueKind::Percent), 7));
    VERIFY_ARE_EQUAL(100.0, ReadAtOr(VariableValue{ true, 100, 0, ValueKind::Plain }, 16));
    VERIFY_IS_FALSE(variables::ReadAt(VariableValue{}, 7).has_value());

    VERIFY_ARE_EQUAL(static_cast<uint8_t>(7), variables::BitsOfRange(127));
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(32), variables::BitsOfRange(0xFFFFFFFF));
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(0), variables::BitsOfRange(10000));
}

void VariablesTests::WritesClamp()
{
    VERIFY_ARE_EQUAL(0u, variables::FromNumber(-5).Raw);
    VERIFY_ARE_EQUAL(3u, variables::FromNumber(3.9).Raw);
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, variables::FromNumber(5e12).Raw);
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, variables::FromNumber(std::numeric_limits<double>::infinity()).Raw);
    VERIFY_ARE_EQUAL(0u, variables::FromNumber(-std::numeric_limits<double>::infinity()).Raw);

    auto const written = variables::FromNumber(42);
    VERIFY_IS_TRUE(written.IsSet);
    VERIFY_IS_TRUE(written.Kind == ValueKind::Plain);
    VERIFY_ARE_EQUAL(0u, written.Range);

    VERIFY_IS_FALSE(variables::Cleared().IsSet);
}

// ---- the token scan (section 15.8)

void TokenScanTests::RefusesWhatSectionFifteenEightRefuses()
{
    ExpectRefused("let a = 10n;", "10n");
    ExpectRefused("let a = 0x1Fn;", "0x1Fn");
    ExpectRefused("let a = 1_000n;", "1_000n");
    ExpectRefused("async function f() {}", "async");
    ExpectRefused("const f = async () => 1;", "async");
    ExpectRefused("function f() { return await g(); }", "await");
    ExpectRefused("let await = 1;", "await");
    ExpectRefused("function* g() {}", "function*");
    ExpectRefused("function /* note */ * g() {}", "function*");
    ExpectRefused("const g = function*() {};", "function*");
    ExpectRefused("const o = { *g() {} };", "*");
    ExpectRefused("const o = { a: 1, *g() {} };", "*");
    ExpectRefused("class A { static *g() {} }", "*");
    ExpectRefused("class A { a() {} ; *g() {} }", "*");
    ExpectRefused("function f() { yield 1; }", "yield");
    ExpectRefused("import(\"x\");", "import");
    ExpectRefused("const u = import.meta;", "import");
    ExpectRefused("let \\u0061sync = 1;", "\\u0061sync");
    ExpectRefused("let \\u{61}wait = 1;", "\\u{61}wait");
    ExpectRefused("const f = function async() {};", "async");
    ExpectRefused("const o = { async: 1 };", "async");

    // Unicode white space isn't part of a name.
    ExpectRefused("let a =\xC2\xA0" "await b;", "await");

    // Inside a template's ${ }, it's code.
    ExpectRefused("const s = `a ${ await b } c`;", "await");
    ExpectRefused("const s = `a ${ `b ${ async } c` } d`;", "async");

    // A --> that starts a line is a comment, but in the middle of a line it's code.
    ExpectRefused("let a = b-->async;", "async");
}

void TokenScanTests::AllowsTheWordsAfterADotAndInText()
{
    ExpectAllowed("m.async = 1; x.await; y.yield; z.import(1);");
    ExpectAllowed("a?.await; b?.import;");
    ExpectAllowed("a. /* note */ async;");
    ExpectAllowed("const s = \"async await yield import function*\";");
    ExpectAllowed("const s = 'async \\' await';");
    ExpectAllowed("const s = `async ${ 1 + 2 } await`;");
    ExpectAllowed("const s = `${ { a: 1 }.a } async`;");
    ExpectAllowed("// async await\n/* yield import 10n */");
    ExpectAllowed("<!-- async\nlet a = 1;");
    ExpectAllowed("let a = 1;\n--> async\nlet b = 2;");
    ExpectAllowed("#!/usr/bin/env async\nlet a = 1;");
    ExpectAllowed("let a = b / c / d; let e = a /= 2;");
    ExpectAllowed("let a = 1..toString(); let b = 0x1F; let c = 1e5; let d = .5; let n = 2;");
    ExpectAllowed("let a = b * c; let d = (e) * f; let g = h[0] * 2;");
    ExpectAllowed("class A { #async = 1; get() { return this.#async; } }");
    ExpectAllowed("let a = x ? .5 : 1;");
    ExpectAllowed("let a = b++ * 2; let c = d-- * 3;");
}

void TokenScanTests::GivesTheLine()
{
    auto const result = ::midiscript::ScanTokens("let a = 1;\n/* one\ntwo */\nlet s = `x\ny`;\nlet b = 10n;");

    VERIFY_ARE_EQUAL(std::wstring(L"10n"), Wide(result.Refused));
    VERIFY_ARE_EQUAL(6u, result.Line);

    auto const escaped = ::midiscript::ScanTokens("let s = 'a\\\nb';\nasync function f() {}");
    VERIFY_ARE_EQUAL(3u, escaped.Line);
}

void TokenScanTests::FindsTopLevelFunctionDeclarations()
{
    auto const result = ::midiscript::ScanTokens(
        "function onMessage(m) { function inner() {} }\n"
        "var f = function notThis() {};\n"
        "(function alsoNotThis() {});\n"
        "{ function blockScoped() {} }\n"
        "let x = 1\n"
        "function afterAutomaticSemicolon() {}\n"
        "const t = `${ { a: 1 }.a }`;\n"
        "function afterTemplate() {}\n"
        "const g = x => function arrowBody() {};\n"
        "if (x) { } function afterBlock() {}\n");

    VERIFY_IS_TRUE(result.Refused.empty());

    std::vector<std::string> const expected{ "onMessage", "afterAutomaticSemicolon", "afterTemplate", "afterBlock" };

    for (auto const& name : result.TopLevelFunctions)
    {
        Log::Comment(String().Format(L"Found %s", Wide(name).c_str()));
    }

    VERIFY_IS_TRUE(expected == result.TopLevelFunctions);
}

// ---- note tracking (section 15.12)

void NoteTrackerTests::EndsSoundingNotesInOrder()
{
    ::midiscript::NoteTracker tracker{};
    tracker.Prepare(2);

    Words const midi2NoteOn{ 0x41923C00u, 0xC0000000u, 0, 0 };
    Words const midi1NoteOn{ 0x22954064u, 0, 0, 0 };
    Words const midi1Lower{ 0x22953064u, 0, 0, 0 };

    tracker.Observe(1, midi2NoteOn.data());
    tracker.Observe(0, midi1NoteOn.data());
    tracker.Observe(0, midi1Lower.data());
    tracker.Observe(0, midi1Lower.data());

    // Outputs that weren't prepared are ignored.
    tracker.Observe(5, midi1NoteOn.data());

    VERIFY_IS_TRUE(tracker.AnySounding());

    auto const sent = EndAll(tracker);

    VERIFY_ARE_EQUAL(3u, static_cast<uint32_t>(sent.size()));

    VERIFY_ARE_EQUAL(0u, sent[0].Output);
    VERIFY_ARE_EQUAL(0x22853040u, sent[0].Message[0]);
    VERIFY_ARE_EQUAL(0u, sent[1].Output);
    VERIFY_ARE_EQUAL(0x22854040u, sent[1].Message[0]);
    VERIFY_ARE_EQUAL(1u, sent[2].Output);
    VERIFY_ARE_EQUAL(0x41823C00u, sent[2].Message[0]);
    VERIFY_ARE_EQUAL(0x80000000u, sent[2].Message[1]);

    VERIFY_IS_FALSE(tracker.AnySounding());
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(EndAll(tracker).size()));
}

void NoteTrackerTests::NoteOffsAndAllNotesOffEndNotes()
{
    ::midiscript::NoteTracker tracker{};
    tracker.Prepare(1);

    // A MIDI 2.0 note off ends a MIDI 1.0 note: either protocol counts.
    tracker.Observe(0, Words{ 0x20904064u, 0, 0, 0 }.data());
    tracker.Observe(0, Words{ 0x40804000u, 0x80000000u, 0, 0 }.data());
    VERIFY_IS_FALSE(tracker.AnySounding());

    // Control change 123 on another channel leaves the note. On its channel, it ends it.
    tracker.Observe(0, Words{ 0x20904064u, 0, 0, 0 }.data());
    tracker.Observe(0, Words{ 0x20934164u, 0, 0, 0 }.data());
    tracker.Observe(0, Words{ 0x20B17B00u, 0, 0, 0 }.data());
    VERIFY_IS_TRUE(tracker.AnySounding());
    tracker.Observe(0, Words{ 0x20B07B00u, 0, 0, 0 }.data());

    // So does control change 120, in MIDI 2.0.
    tracker.Observe(0, Words{ 0x40B37800u, 0, 0, 0 }.data());
    VERIFY_IS_FALSE(tracker.AnySounding());

    // Other controllers don't.
    tracker.Observe(0, Words{ 0x20904064u, 0, 0, 0 }.data());
    tracker.Observe(0, Words{ 0x20B04000u, 0, 0, 0 }.data());
    VERIFY_IS_TRUE(tracker.AnySounding());

    tracker.Clear();
    VERIFY_IS_FALSE(tracker.AnySounding());
}

void NoteTrackerTests::VelocityZeroEndsANoteWhateverTheSetting()
{
    ::midiscript::NoteTracker tracker{};
    tracker.Prepare(1);

    tracker.Observe(0, Words{ 0x20904064u, 0, 0, 0 }.data());
    tracker.Observe(0, Words{ 0x20904000u, 0, 0, 0 }.data());
    VERIFY_IS_FALSE(tracker.AnySounding());

    // A MIDI 2.0 note on with velocity 0 is a note on.
    tracker.Observe(0, Words{ 0x40904000u, 0x00000000u, 0, 0 }.data());
    VERIFY_IS_TRUE(tracker.AnySounding());
}

// ---- console (section 14)

void ConsoleTests::DropsLinesOverTheRate()
{
    ::midiscript::Console console{};
    console.SetLimits(1000, 100);

    for (uint32_t line = 0; line < 100; line++)
    {
        VERIFY_IS_TRUE(console.Add(::midiscript::ConsoleLevel::Log, L"line", 1000 + line));
    }

    VERIFY_IS_FALSE(console.Add(::midiscript::ConsoleLevel::Warning, L"dropped", 999'999));
    VERIFY_ARE_EQUAL(1ull, console.Dropped());

    // A second after the window started, a new one starts.
    VERIFY_IS_TRUE(console.Add(::midiscript::ConsoleLevel::Error, L"later", 1'001'000));

    auto const lines = console.Take();
    VERIFY_ARE_EQUAL(101u, static_cast<uint32_t>(lines.size()));
    VERIFY_ARE_EQUAL(std::wstring(L"later"), lines.back().Text);
    VERIFY_IS_TRUE(lines.back().Level == ::midiscript::ConsoleLevel::Error);
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(console.Take().size()));
}

void ConsoleTests::KeepsTheLastLines()
{
    ::midiscript::Console console{};
    console.SetLimits(3, 100);

    for (uint32_t line = 0; line < 5; line++)
    {
        VERIFY_IS_TRUE(console.Add(::midiscript::ConsoleLevel::Log, std::to_wstring(line), line));
    }

    auto const lines = console.Take();
    VERIFY_ARE_EQUAL(3u, static_cast<uint32_t>(lines.size()));
    VERIFY_ARE_EQUAL(std::wstring(L"2"), lines[0].Text);
    VERIFY_ARE_EQUAL(std::wstring(L"4"), lines[2].Text);
    VERIFY_ARE_EQUAL(0ull, console.Dropped());
}

void ConsoleTests::FormatsText()
{
    VERIFY_ARE_EQUAL(std::wstring(L"Output 'nots' doesn't exist (line 4)"),
        ::midiscript::FormatText(L"Output '{0}' doesn't exist (line {1})", { L"nots", L"4" }));
    VERIFY_ARE_EQUAL(std::wstring(L"a {9} b"), ::midiscript::FormatText(L"a {9} b", { L"x" }));

    // With no provider, the id's name stands in.
    VERIFY_ARE_EQUAL(std::wstring(L"NoSuchOutput: nots"), ::midiscript::MakeText(nullptr, ::midiscript::TextId::NoSuchOutput, { L"nots" }));
    VERIFY_ARE_EQUAL(std::wstring(L"ScriptTooBig"), ::midiscript::MakeText(nullptr, ::midiscript::TextId::ScriptTooBig, {}));
}
