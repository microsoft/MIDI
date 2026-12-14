// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for running commands: values, checking answers, line names, prompts that wait, plain
// answers, scripts that can't be asked, options, going back, canceling, undo groups, reports, and
// the listeners the history and menus use.

#include "pch.h"

#include "CommandRegistry.h"

using namespace commandkit;

namespace
{
    struct FakeUndo : IUndo
    {
        std::vector<std::wstring> log;
        int depth = 0;

        void Begin(_In_ std::wstring const& name) override { log.push_back(L"begin " + name); depth++; }
        void End() override { log.push_back(L"end"); depth--; }
        void Cancel() override { log.push_back(L"cancel"); depth--; }
    };

    struct FakeHost : IPromptHost
    {
        int asked = 0;
        int finished = 0;
        std::wstring lastPrompt;

        void Asking(_Inout_ CommandRun& run) override
        {
            asked++;
            lastPrompt = run.CurrentPrompt()->text;
        }

        void Finished(CommandRun&) override { finished++; }
    };

    ParamInfo Param(_In_ wchar_t const* name, _In_ ParamKind kind)
    {
        ParamInfo p;
        p.name = name;
        p.kind = kind;
        return p;
    }

    // Transpose: Notes (Ref with Selected/All), Semitones (-48 to 48, default 12), and a
    // KeepInRange option. Gives back the number of semitones it used.
    CommandInfo TransposeInfo()
    {
        CommandInfo info;
        info.id = L"edit.notes.transpose";
        info.name = L"Transpose notes";
        info.lineName = L"Transpose";
        info.changesProject = true;

        auto notes = Param(L"Notes", ParamKind::Ref);
        notes.refKind = L"notes";
        notes.choices = { L"Selected", L"All" };
        notes.prompt = L"Notes to transpose";
        notes.defaultValue = Value(L"Selected");
        info.params.push_back(notes);

        auto semitones = Param(L"Semitones", ParamKind::Int);
        semitones.min = -48;
        semitones.max = 48;
        semitones.prompt = L"How far, in semitones";
        info.params.push_back(semitones);

        auto keep = Param(L"KeepInRange", ParamKind::Bool);
        keep.asOption = true;
        keep.defaultValue = Value(true);
        info.params.push_back(keep);
        return info;
    }

    struct Transposed
    {
        int count = 0;
        std::wstring notes;
        int64_t semitones = 0;
        bool keep = false;
    };

    void RegisterTranspose(_Inout_ CommandRegistry& registry, _Inout_ Transposed& done)
    {
        VERIFY_IS_TRUE(registry.Register(TransposeInfo(), [&done](Context& c) -> Task
        {
            auto notes = co_await c.Ask(L"Notes");
            auto semitones = co_await c.Ask(L"Semitones");
            done.count++;
            done.notes = notes.AsText();
            done.semitones = semitones.AsInt();
            done.keep = c.Arg(L"KeepInRange").AsBool();
            c.Say(L"Moved notes.");
            co_return semitones;
        }));
    }

    RunOptions From(_In_ Source source, _In_ Record args = {})
    {
        RunOptions options;
        options.source = source;
        options.args = std::move(args);
        return options;
    }
}

class RunTests : public WEX::TestClass<RunTests>
{
public:
    TEST_CLASS(RunTests);

    TEST_METHOD(ValuesDescribeAndCompare)
    {
        VERIFY_ARE_EQUAL(std::wstring(L"12"), Value(12).Describe());
        VERIFY_ARE_EQUAL(std::wstring(L"Yes"), Value(true).Describe());
        VERIFY_ARE_EQUAL(std::wstring(L"-4.5"), Value(-4.5).Describe());
        VERIFY_ARE_EQUAL(std::wstring(L"\"Piano\""), Value(L"Piano").Describe());
        VERIFY_ARE_EQUAL(std::wstring(L"track:7"), Value(Ref{ L"track", L"7" }).Describe());
        VERIFY_ARE_EQUAL(std::wstring(L"(1, 2)"), Value(List{ Value(1), Value(2) }).Describe());

        Record a{ { L"Semitones", Value(12) } };
        Record b{ { L"semitones", Value(12) } };
        VERIFY_IS_TRUE(Value(a) == Value(b));
        VERIFY_IS_FALSE(Value(1) == Value(1.0));
        VERIFY_ARE_EQUAL(12, Value(a).Field(L"SEMITONES").AsInt());
        VERIFY_IS_TRUE(Value(a).Field(L"Other").IsNothing());
    }

    TEST_METHOD(AnswersAreCheckedAndConverted)
    {
        std::wstring why;
        auto yesNo = Param(L"Loop", ParamKind::Bool);
        VERIFY_IS_TRUE(Coerce(yesNo, Value(L"on"), why) == Value(true));
        VERIFY_IS_TRUE(Coerce(yesNo, Value(L"No"), why) == Value(false));
        VERIFY_IS_TRUE(Coerce(yesNo, Value(L"maybe"), why).IsNothing());
        VERIFY_ARE_EQUAL(std::wstring(L"Loop is Yes or No."), why);

        auto semis = Param(L"Semitones", ParamKind::Int);
        semis.min = -48;
        semis.max = 48;
        VERIFY_IS_TRUE(Coerce(semis, Value(L"+7"), why) == Value(7));
        VERIFY_IS_TRUE(Coerce(semis, Value(L"60"), why).IsNothing());
        VERIFY_ARE_EQUAL(std::wstring(L"Semitones is from -48 to 48."), why);
        VERIFY_IS_TRUE(Coerce(semis, Value(L"1.5"), why).IsNothing());
        VERIFY_ARE_EQUAL(std::wstring(L"Semitones is a whole number."), why);
        VERIFY_IS_TRUE(Coerce(semis, Value(3.0), why) == Value(3));

        auto offset = Param(L"Offset", ParamKind::Number);
        offset.unit = L"ms";
        VERIFY_IS_TRUE(Coerce(offset, Value(L"-4.5ms"), why) == Value(-4.5));
        VERIFY_IS_TRUE(Coerce(offset, Value(L"-4.5"), why) == Value(-4.5));
        VERIFY_IS_TRUE(Coerce(offset, Value(L"late"), why).IsNothing());

        auto format = Param(L"Format", ParamKind::Choice);
        format.choices = { L"CSV", L"JSON", L"JSON5" };
        VERIFY_IS_TRUE(Coerce(format, Value(L"csv"), why) == Value(L"CSV"));
        VERIFY_IS_TRUE(Coerce(format, Value(L"json"), why) == Value(L"JSON")); // whole word wins over a longer choice
        VERIFY_IS_TRUE(Coerce(format, Value(L"J"), why).IsNothing());          // two choices start with J
        VERIFY_ARE_EQUAL(std::wstring(L"Format is CSV, JSON, or JSON5."), why);

        auto track = Param(L"Track", ParamKind::Ref);
        track.refKind = L"track";
        track.choices = { L"Selected" };
        track.resolve = [](Value const& v, std::wstring& reason) -> Value
        {
            if (v.AsText() == L"Piano")
            {
                return Value(Ref{ L"track", L"11" });
            }

            reason = L"There's no track called " + v.AsText() + L".";
            return {};
        };
        VERIFY_IS_TRUE(Coerce(track, Value(L"sel"), why) == Value(L"Selected"));
        VERIFY_IS_TRUE(Coerce(track, Value(L"Piano"), why) == Value(Ref{ L"track", L"11" }));
        VERIFY_IS_TRUE(Coerce(track, Value(L"Kazoo"), why).IsNothing());
        VERIFY_ARE_EQUAL(std::wstring(L"There's no track called Kazoo."), why);
        VERIFY_IS_TRUE(Coerce(track, Value(Ref{ L"clip", L"3" }), why).IsNothing());

        auto many = Param(L"Values", ParamKind::Int);
        many.list = true;
        VERIFY_IS_TRUE(Coerce(many, Value(List{ Value(L"1"), Value(2) }), why) == Value(List{ Value(1), Value(2) }));
        VERIFY_IS_TRUE(Coerce(many, Value(5), why) == Value(List{ Value(5) }));

        VERIFY_IS_TRUE(Coerce(semis, Value{}, why).IsNothing());
        VERIFY_ARE_EQUAL(std::wstring(L"Semitones needs a value."), why);
    }

    TEST_METHOD(LineNamesAreMadeAndFound)
    {
        CommandRegistry registry;
        CommandInfo a;
        a.id = L"window.nextGroup";
        a.name = L"Next pane group";
        VERIFY_IS_TRUE(registry.Register(a, [] {}));
        VERIFY_ARE_EQUAL(std::wstring(L"NextPaneGroup"), registry.Find(L"window.nextGroup")->lineName);

        // The same name again: the line name falls back to the id.
        CommandInfo b;
        b.id = L"other.nextGroup";
        b.name = L"Next pane group";
        VERIFY_IS_TRUE(registry.Register(b, [] {}));
        VERIFY_ARE_EQUAL(std::wstring(L"other.nextGroup"), registry.Find(L"other.nextGroup")->lineName);

        // A line name set on purpose can't be taken twice.
        CommandInfo c;
        c.id = L"c";
        c.name = L"C";
        c.lineName = L"nextpanegroup";
        VERIFY_IS_FALSE(registry.Register(c, [] {}));

        VERIFY_ARE_EQUAL(std::wstring(L"window.nextGroup"), registry.FindByName(L"NEXTPANEGROUP")->id);
        VERIFY_ARE_EQUAL(std::wstring(L"window.nextGroup"), registry.FindByName(L"next pane group")->id);
        VERIFY_ARE_EQUAL(std::wstring(L"other.nextGroup"), registry.FindByName(L"other.nextgroup")->id);
        VERIFY_IS_NULL(registry.FindByName(L"Nothing"));
    }

    TEST_METHOD(SimpleCommandsRunAndAreLogged)
    {
        CommandRegistry registry;
        int ran = 0;
        std::vector<std::wstring> log;
        registry.AddRunListener([&](CommandRun const& run) { log.push_back(std::wstring(SourceName(run.GetSource())) + L" " + run.Info().id); });

        CommandInfo info;
        info.id = L"window.float";
        info.name = L"Float pane";
        registry.Register(info, [&] { ran++; });

        auto run = registry.Start(L"window.float", From(Source::Menu));
        VERIFY_IS_TRUE(run->State() == RunState::Done);
        VERIFY_ARE_EQUAL(1, ran);

        run = registry.Start(L"window.float", From(Source::Line, { { L"Pane", Value(L"Explorer") } }));
        VERIFY_IS_TRUE(run->State() == RunState::Failed);
        VERIFY_ARE_EQUAL(std::wstring(L"Float pane doesn't take anything."), run->Message());
        VERIFY_ARE_EQUAL(1, ran);

        VERIFY_IS_NULL(registry.Start(L"nobody"));
        VERIFY_ARE_EQUAL(size_t(2), log.size());
        VERIFY_ARE_EQUAL(std::wstring(L"menu window.float"), log[0]);
    }

    TEST_METHOD(KeysStartRuns)
    {
        CommandRegistry registry;
        Transposed done;
        RegisterTranspose(registry, done);
        registry.SetOverride(L"edit.notes.transpose", { *ParseShortcut(L"Ctrl+Shift+T") });
        std::vector<Source> sources;
        registry.AddRunListener([&](CommandRun const& run) { sources.push_back(run.GetSource()); });

        FakeHost host;
        registry.SetPromptHost(&host);
        VERIFY_IS_TRUE(registry.HandleKey(ParseShortcut(L"Ctrl+Shift+T")->chords[0], {}) == KeyResult::Handled);
        VERIFY_ARE_EQUAL(1, host.asked); // Notes has a default, but a key press can ask
        VERIFY_ARE_EQUAL(std::wstring(L"Notes to transpose"), host.lastPrompt);
        VERIFY_IS_TRUE(sources.empty());
    }

    TEST_METHOD(GivenArgumentsNeverAsk)
    {
        CommandRegistry registry;
        Transposed done;
        RegisterTranspose(registry, done);
        FakeHost host;
        registry.SetPromptHost(&host);

        auto run = registry.Start(L"edit.notes.transpose", From(Source::Line, { { L"semitones", Value(L"7") }, { L"Notes", Value(L"all") }, { L"KeepInRange", Value(L"No") } }));
        VERIFY_IS_TRUE(run->State() == RunState::Done);
        VERIFY_ARE_EQUAL(0, host.asked);
        VERIFY_ARE_EQUAL(1, host.finished);
        VERIFY_ARE_EQUAL(std::wstring(L"All"), done.notes);
        VERIFY_ARE_EQUAL(int64_t(7), done.semitones);
        VERIFY_IS_FALSE(done.keep);
        VERIFY_IS_TRUE(run->Result() == Value(7));
        VERIFY_ARE_EQUAL(std::wstring(L"Moved notes."), run->Message());

        // In the command's order, with their own names, for the history.
        auto answers = run->Answers();
        VERIFY_ARE_EQUAL(size_t(3), answers.size());
        VERIFY_ARE_EQUAL(std::wstring(L"Notes"), answers[0].first);
        VERIFY_ARE_EQUAL(std::wstring(L"Semitones"), answers[1].first);
        VERIFY_ARE_EQUAL(std::wstring(L"KeepInRange"), answers[2].first);
    }

    TEST_METHOD(BadArgumentsFailBeforeAnythingRuns)
    {
        CommandRegistry registry;
        Transposed done;
        RegisterTranspose(registry, done);
        FakeUndo undo;
        registry.SetUndo(&undo);

        auto run = registry.Start(L"edit.notes.transpose", From(Source::Line, { { L"Semitone", Value(7) } }));
        VERIFY_IS_TRUE(run->State() == RunState::Failed);
        VERIFY_ARE_EQUAL(std::wstring(L"Transpose notes doesn't take Semitone."), run->Message());

        run = registry.Start(L"edit.notes.transpose", From(Source::Line, { { L"Semitones", Value(99) } }));
        VERIFY_ARE_EQUAL(std::wstring(L"Semitones is from -48 to 48."), run->Message());
        VERIFY_ARE_EQUAL(0, done.count);
        VERIFY_IS_TRUE(undo.log.empty());
    }

    TEST_METHOD(PromptsWaitForAnswers)
    {
        CommandRegistry registry;
        Transposed done;
        RegisterTranspose(registry, done);
        FakeHost host;
        FakeUndo undo;
        registry.SetPromptHost(&host);
        registry.SetUndo(&undo);

        auto run = registry.Start(L"edit.notes.transpose", From(Source::Line));
        VERIFY_IS_TRUE(run->State() == RunState::Waiting);
        auto prompt = run->CurrentPrompt();
        VERIFY_ARE_EQUAL(std::wstring(L"Notes to transpose"), prompt->text);
        VERIFY_ARE_EQUAL(std::wstring(L"Selected"), prompt->defaultText);
        VERIFY_ARE_EQUAL(size_t(3), prompt->options.size()); // Selected, All, KeepInRange
        VERIFY_IS_TRUE(prompt->options[0].choice);
        VERIFY_ARE_EQUAL(std::wstring(L"KeepInRange"), prompt->options[2].name);
        VERIFY_IS_TRUE(prompt->options[2].value == Value(true));

        VERIFY_IS_TRUE(run->AnswerDefault());
        VERIFY_ARE_EQUAL(std::wstring(L"How far, in semitones"), run->CurrentPrompt()->text);

        std::wstring why;
        VERIFY_IS_FALSE(run->AnswerDefault(&why));
        VERIFY_ARE_EQUAL(std::wstring(L"Semitones has no default. Type a value, or press Esc."), why);
        VERIFY_IS_FALSE(run->Answer(Value(L"lots"), &why));
        VERIFY_ARE_EQUAL(std::wstring(L"Semitones is a whole number."), why);
        VERIFY_IS_TRUE(run->State() == RunState::Waiting);

        VERIFY_IS_TRUE(run->Answer(Value(L"-12")));
        VERIFY_IS_TRUE(run->State() == RunState::Done);
        VERIFY_ARE_EQUAL(std::wstring(L"Selected"), done.notes);
        VERIFY_ARE_EQUAL(int64_t(-12), done.semitones);
        VERIFY_ARE_EQUAL(2, host.asked);
        VERIFY_ARE_EQUAL(1, host.finished);
        VERIFY_ARE_EQUAL(size_t(2), undo.log.size());
        VERIFY_ARE_EQUAL(std::wstring(L"begin Transpose notes"), undo.log[0]);
        VERIFY_ARE_EQUAL(std::wstring(L"end"), undo.log[1]);
        VERIFY_ARE_EQUAL(size_t(2), run->Answers().size());
    }

    TEST_METHOD(PlainAnswersGoInOrder)
    {
        CommandRegistry registry;
        Transposed done;
        RegisterTranspose(registry, done);
        FakeHost host;
        registry.SetPromptHost(&host);

        RunOptions options = From(Source::Macro);
        options.answers = { Value(L"All"), Value(L"5") };
        auto run = registry.Start(L"edit.notes.transpose", options);
        VERIFY_IS_TRUE(run->State() == RunState::Done);
        VERIFY_ARE_EQUAL(std::wstring(L"All"), done.notes);
        VERIFY_ARE_EQUAL(int64_t(5), done.semitones);
        VERIFY_ARE_EQUAL(0, host.asked);

        // A named answer takes its own prompt; plain ones fill the rest.
        options = From(Source::Macro, { { L"Notes", Value(L"Selected") } });
        options.answers = { Value(L"3") };
        run = registry.Start(L"edit.notes.transpose", options);
        VERIFY_IS_TRUE(run->State() == RunState::Done);
        VERIFY_ARE_EQUAL(int64_t(3), done.semitones);
    }

    TEST_METHOD(TooManyPlainAnswersAreRefused)
    {
        CommandRegistry registry;
        Transposed done;
        RegisterTranspose(registry, done);
        FakeHost host;
        FakeUndo undo;
        registry.SetPromptHost(&host);
        registry.SetUndo(&undo);

        // Notes and Semitones take plain answers; KeepInRange is an option, so it needs its name.
        RunOptions options = From(Source::Line);
        options.answers = { Value(L"All"), Value(L"5"), Value(L"No") };
        auto run = registry.Start(L"edit.notes.transpose", options);
        VERIFY_IS_TRUE(run->State() == RunState::Failed);
        VERIFY_ARE_EQUAL(std::wstring(L"Transpose notes takes 2 plain answers; No is one too many. Give KeepInRange by name: KeepInRange=No."), run->Message());
        VERIFY_ARE_EQUAL(0, done.count);
        VERIFY_ARE_EQUAL(0, host.asked);
        VERIFY_IS_TRUE(undo.log.empty());

        // A name takes a parameter out of the plain answers' reach.
        options = From(Source::Line, { { L"Notes", Value(L"All") }, { L"KeepInRange", Value(false) } });
        options.answers = { Value(L"5"), Value(L"6"), Value(L"seven eight") };
        run = registry.Start(L"edit.notes.transpose", options);
        VERIFY_ARE_EQUAL(std::wstring(L"Transpose notes takes 1 plain answer; 6 and seven eight are 2 too many."), run->Message());

        // As many as it takes still run.
        options = From(Source::Line);
        options.answers = { Value(L"All"), Value(L"5") };
        VERIFY_IS_TRUE(registry.Start(L"edit.notes.transpose", options)->State() == RunState::Done);
        VERIFY_ARE_EQUAL(1, done.count);
    }

    TEST_METHOD(ScriptsCantBeAsked)
    {
        CommandRegistry registry;
        Transposed done;
        RegisterTranspose(registry, done);
        FakeHost host;
        FakeUndo undo;
        registry.SetPromptHost(&host);
        registry.SetUndo(&undo);

        auto run = registry.Start(L"edit.notes.transpose", From(Source::Script));
        VERIFY_IS_TRUE(run->State() == RunState::Failed);
        VERIFY_ARE_EQUAL(std::wstring(L"Transpose notes stopped: Semitones wasn't given, and a script can't be asked."), run->Message());
        VERIFY_ARE_EQUAL(0, host.asked);
        VERIFY_ARE_EQUAL(std::wstring(L"cancel"), undo.log.back());

        // Notes has a default, so a script that gives Semitones runs.
        run = registry.Start(L"edit.notes.transpose", From(Source::Script, { { L"Semitones", Value(2) } }));
        VERIFY_IS_TRUE(run->State() == RunState::Done);
        VERIFY_ARE_EQUAL(std::wstring(L"Selected"), done.notes);
        VERIFY_IS_TRUE(done.keep);
    }

    TEST_METHOD(OptionsChangeWhileAsking)
    {
        CommandRegistry registry;
        Transposed done;
        RegisterTranspose(registry, done);
        FakeHost host;
        registry.SetPromptHost(&host);

        auto run = registry.Start(L"edit.notes.transpose", From(Source::Line));
        VERIFY_IS_TRUE(run->SetOption(L"KeepInRange", {}));
        VERIFY_ARE_EQUAL(2, host.asked);
        VERIFY_IS_TRUE(run->CurrentPrompt()->options[2].value == Value(false));
        VERIFY_IS_TRUE(run->State() == RunState::Waiting);

        std::wstring why;
        VERIFY_IS_FALSE(run->SetOption(L"Semitones", Value(3), &why));
        VERIFY_ARE_EQUAL(std::wstring(L"Semitones isn't an option here."), why);

        VERIFY_IS_TRUE(run->SetOption(L"all", {})); // a choice word answers the prompt
        VERIFY_ARE_EQUAL(std::wstring(L"How far, in semitones"), run->CurrentPrompt()->text);
        VERIFY_IS_TRUE(run->Answer(Value(1)));
        VERIFY_ARE_EQUAL(std::wstring(L"All"), done.notes);
        VERIFY_IS_FALSE(done.keep);
        VERIFY_ARE_EQUAL(size_t(3), run->Answers().size());
    }

    TEST_METHOD(BackAsksTheLastQuestionAgain)
    {
        CommandRegistry registry;
        Transposed done;
        RegisterTranspose(registry, done);
        FakeHost host;
        FakeUndo undo;
        registry.SetPromptHost(&host);
        registry.SetUndo(&undo);

        auto run = registry.Start(L"edit.notes.transpose", From(Source::Line));
        VERIFY_IS_FALSE(run->CanGoBack());
        VERIFY_IS_TRUE(run->Answer(Value(L"All")));
        VERIFY_IS_TRUE(run->CanGoBack());
        VERIFY_IS_TRUE(run->Back());
        VERIFY_ARE_EQUAL(std::wstring(L"Notes to transpose"), run->CurrentPrompt()->text);
        VERIFY_ARE_EQUAL(std::wstring(L"cancel"), undo.log[1]);
        VERIFY_ARE_EQUAL(std::wstring(L"begin Transpose notes"), undo.log[2]);

        VERIFY_IS_TRUE(run->Answer(Value(L"Selected")));
        VERIFY_IS_TRUE(run->Answer(Value(4)));
        VERIFY_IS_TRUE(run->State() == RunState::Done);
        VERIFY_ARE_EQUAL(std::wstring(L"Selected"), done.notes);
        VERIFY_ARE_EQUAL(1, done.count);
        VERIFY_ARE_EQUAL(0, undo.depth);
    }

    TEST_METHOD(CancelStopsAndThrowsAwayTheUndoGroup)
    {
        CommandRegistry registry;
        Transposed done;
        RegisterTranspose(registry, done);
        FakeHost host;
        FakeUndo undo;
        registry.SetPromptHost(&host);
        registry.SetUndo(&undo);
        std::vector<RunState> ended;
        registry.AddRunListener([&](CommandRun const& r) { ended.push_back(r.State()); });

        auto run = registry.Start(L"edit.notes.transpose", From(Source::Line));
        bool called = false;
        run->OnFinished([&](CommandRun& r) { called = r.State() == RunState::Canceled; });
        run->Cancel();
        VERIFY_IS_TRUE(run->State() == RunState::Canceled);
        VERIFY_IS_TRUE(called);
        VERIFY_ARE_EQUAL(0, done.count);
        VERIFY_ARE_EQUAL(std::wstring(L"cancel"), undo.log.back());
        VERIFY_ARE_EQUAL(0, undo.depth);
        VERIFY_ARE_EQUAL(size_t(1), ended.size());
        VERIFY_IS_FALSE(run->Answer(Value(L"All")));
    }

    TEST_METHOD(WithdrawCancelsAndIsNotRecorded)
    {
        CommandRegistry registry;
        CommandInfo info;
        info.id = L"pane.close";
        info.name = L"Close pane";
        registry.Register(info, [](Context& c) -> Task
        {
            c.Withdraw(L"Notes stayed open.");
            co_return {};
        });

        auto run = registry.Start(L"pane.close", From(Source::Key));
        VERIFY_IS_TRUE(run->State() == RunState::Canceled);
        VERIFY_IS_FALSE(run->Recorded());
        VERIFY_ARE_EQUAL(std::wstring(L"Notes stayed open."), run->Message());
    }

    TEST_METHOD(CommandsSayWhyTheyCantRun)
    {
        CommandRegistry registry;
        bool haveTrack = false;
        CommandInfo info;
        info.id = L"track.quantize";
        info.name = L"Quantize track";
        info.changesProject = true;
        registry.Register(info, [](Context& c) -> Task
        {
            c.Fail(L"Can't quantize Drums: it has no notes to quantize.");
            co_return {};
        }, [&]() -> std::wstring { return haveTrack ? L"" : L"No track is selected."; });

        FakeUndo undo;
        registry.SetUndo(&undo);
        VERIFY_ARE_EQUAL(std::wstring(L"No track is selected."), registry.WhyNot(L"track.quantize"));
        auto run = registry.Start(L"track.quantize", From(Source::Menu));
        VERIFY_IS_TRUE(run->State() == RunState::Failed);
        VERIFY_ARE_EQUAL(std::wstring(L"No track is selected."), run->Message());
        VERIFY_IS_TRUE(undo.log.empty());

        haveTrack = true;
        run = registry.Start(L"track.quantize", From(Source::Menu));
        VERIFY_IS_TRUE(run->State() == RunState::Failed);
        VERIFY_ARE_EQUAL(std::wstring(L"Can't quantize Drums: it has no notes to quantize."), run->Message());
        VERIFY_ARE_EQUAL(std::wstring(L"cancel"), undo.log.back());

        CommandInfo broken;
        broken.id = L"broken";
        broken.name = L"Broken";
        registry.Register(broken, [](Context&) -> Task
        {
            throw std::runtime_error("disk full");
            co_return {};
        });
        run = registry.Start(L"broken");
        VERIFY_ARE_EQUAL(std::wstring(L"Broken failed: disk full"), run->Message());
    }

    TEST_METHOD(ThrownErrorsEndTheRunAndItsUndoGroup)
    {
        CommandRegistry registry;
        FakeUndo undo;
        registry.SetUndo(&undo);

        // A WinRT error keeps its message.
        winrt::hresult_error locked(E_ACCESSDENIED, L"The file is locked.");
        CommandInfo save;
        save.id = L"file.save";
        save.name = L"Save";
        save.changesProject = true;
        registry.Register(save, [&] { throw locked; });

        auto run = registry.Start(L"file.save", From(Source::Menu));
        VERIFY_IS_TRUE(run->State() == RunState::Failed);
        VERIFY_ARE_EQUAL(L"Save failed: " + std::wstring(locked.message()), run->Message());
        VERIFY_IS_TRUE((undo.log == std::vector<std::wstring>{ L"begin Save", L"cancel" }));
        VERIFY_ARE_EQUAL(0, undo.depth);

        // Anything else ends the run without a message of its own, rather than ending the app.
        CommandInfo odd;
        odd.id = L"odd";
        odd.name = L"Odd";
        odd.changesProject = true;
        registry.Register(odd, [] { throw 42; });

        run = registry.Start(L"odd", From(Source::Menu));
        VERIFY_IS_TRUE(run->State() == RunState::Failed);
        VERIFY_ARE_EQUAL(std::wstring(L"Odd failed."), run->Message());
        VERIFY_ARE_EQUAL(std::wstring(L"cancel"), undo.log.back());
        VERIFY_ARE_EQUAL(0, undo.depth);

        // The same holds for a command that runs over time.
        CommandInfo later;
        later.id = L"later";
        later.name = L"Later";
        registry.Register(later, [](Context&) -> Task
        {
            throw 42;
            co_return {};
        });

        run = registry.Start(L"later");
        VERIFY_IS_TRUE(run->State() == RunState::Failed);
        VERIFY_ARE_EQUAL(std::wstring(L"Later failed."), run->Message());
    }

    TEST_METHOD(ReportsRecordWhatAlreadyHappened)
    {
        CommandRegistry registry;
        CommandInfo info;
        info.id = L"window.float";
        info.name = L"Float pane";
        info.params.push_back(Param(L"Pane", ParamKind::Text));
        int ran = 0;
        registry.Register(info, [&](Context&) -> Task { ran++; co_return {}; });

        std::vector<std::wstring> seen;
        registry.AddRunListener([&](CommandRun const& r)
        {
            seen.push_back(std::wstring(SourceName(r.GetSource())) + L" " + r.Answers().at(0).second.AsText());
        });

        auto run = registry.Report(L"window.float", { { L"Pane", Value(L"Explorer") } }, Source::Mouse);
        VERIFY_IS_TRUE(run->State() == RunState::Done);
        VERIFY_ARE_EQUAL(0, ran);
        VERIFY_ARE_EQUAL(size_t(1), seen.size());
        VERIFY_ARE_EQUAL(std::wstring(L"mouse Explorer"), seen[0]);
    }

    TEST_METHOD(TranslatedNamesAndChoices)
    {
        CommandRegistry registry;
        CommandInfo info;
        info.id = L"edit.notes.transpose";
        info.name = L"Noten transponieren";
        info.lineName = L"Transpose";
        info.translatedLineName = L"Transponieren";
        auto notes = Param(L"Notes", ParamKind::Ref);
        notes.choices = { L"Selected", L"All" };
        notes.choiceNames = { L"Ausgewählt", L"Alle" };
        info.params.push_back(notes);
        std::wstring got;
        VERIFY_IS_TRUE(registry.Register(info, [&](Context& c) -> Task
        {
            got = (co_await c.Ask(L"Notes")).AsText();
            co_return {};
        }));

        // The translated line name finds it, and so does the English one; _ means English only.
        VERIFY_IS_NOT_NULL(registry.FindByName(L"transponieren"));
        VERIFY_IS_NOT_NULL(registry.FindByName(L"Transpose"));
        VERIFY_IS_NOT_NULL(registry.FindByName(L"Transpose", true));
        VERIFY_IS_NULL(registry.FindByName(L"Transponieren", true));

        // Choice words in either language, always given to the command in English.
        std::wstring why;
        VERIFY_IS_TRUE(Coerce(notes, Value(L"alle"), why) == Value(L"All"));
        VERIFY_IS_TRUE(Coerce(notes, Value(L"Aus"), why) == Value(L"Selected"));
        VERIFY_IS_TRUE(Coerce(notes, Value(L"_Selected"), why) == Value(L"Selected"));
        VERIFY_IS_FALSE(MatchChoice(notes, L"_Alle").has_value());
        VERIFY_ARE_EQUAL(std::wstring(L"Alle"), ChoiceName(notes, L"All"));

        // Prompt buttons show the translated word and answer with the English one.
        FakeHost host;
        registry.SetPromptHost(&host);
        auto run = registry.Start(L"edit.notes.transpose", From(Source::Line));
        VERIFY_ARE_EQUAL(std::wstring(L"Alle"), run->CurrentPrompt()->options[1].label);
        VERIFY_ARE_EQUAL(std::wstring(L"All"), run->CurrentPrompt()->options[1].name);
        VERIFY_IS_TRUE(run->SetOption(L"Alle", {}));
        VERIFY_ARE_EQUAL(std::wstring(L"All"), got);
    }

    // A parameter without English names keeps the original rules, odd cases included: a start of
    // an English choice wins unless it starts exactly one translated name, even when it's all of
    // another one, and translated names that aren't one for each choice aren't taken. Setting
    // choiceEnglishNames is what opts into the name rules.
    TEST_METHOD(ChoicesWithoutEnglishNamesMatchAsBefore)
    {
        auto kind = Param(L"Kind", ParamKind::Choice);
        kind.choices = { L"Move", L"A", L"B", L"C" };
        kind.choiceNames = { L"Other", L"Mobile", L"Moment", L"Mo" };

        std::wstring why;
        VERIFY_IS_TRUE(Coerce(kind, Value(L"Mo"), why) == Value(L"Move"));
        VERIFY_IS_TRUE(Coerce(kind, Value(L"_Mo"), why) == Value(L"Move"));
        VERIFY_IS_TRUE(Coerce(kind, Value(L"Mob"), why) == Value(L"A"));
        VERIFY_IS_TRUE(Coerce(kind, Value(L"Other"), why) == Value(L"Move"));
        VERIFY_IS_TRUE(Coerce(kind, Value(L"Moment"), why) == Value(L"B"));

        auto named = kind;
        named.choiceEnglishNames = { L"Move", L"A", L"B", L"C" };
        VERIFY_IS_TRUE(Coerce(named, Value(L"Mo"), why) == Value(L"C"));

        auto side = Param(L"Side", ParamKind::Choice);
        side.choices = { L"Left", L"Right" };
        side.choiceNames = { L"Lefty" };
        VERIFY_IS_TRUE(Coerce(side, Value(L"Left"), why) == Value(L"Left"));
        VERIFY_IS_TRUE(Coerce(side, Value(L"Ri"), why) == Value(L"Right"));
        VERIFY_IS_TRUE(Coerce(side, Value(L"Le"), why).IsNothing());
        VERIFY_IS_TRUE(Coerce(side, Value(L"Lefty"), why).IsNothing());
    }

    // A parameter also takes its choices by the names the English app shows for them
    // (choiceEnglishNames), in any language: whole, or by a start only one choice's names have. They
    // aren't shown, and _ still means the English choices only.
    TEST_METHOD(EnglishNamesAreTakenInEveryLanguage)
    {
        CommandRegistry registry;
        CommandInfo info;
        info.id = L"view.font";
        info.name = L"Schrift";
        info.lineName = L"Font";
        auto place = Param(L"Place", ParamKind::Choice);
        place.choices = { L"TitleBars", L"PaneText", L"Tabs", L"Toolbars" };
        place.choiceNames = { L"Fenstertitel", L"Bereichstext", L"Registerkarten", L"Werkzeugleisten" };
        place.choiceEnglishNames = { L"Window title bars", L"Pane text", L"Tabs", L"Toolbars" };
        info.params.push_back(place);
        std::wstring got;
        VERIFY_IS_TRUE(registry.Register(info, [&](Context& c) -> Task
        {
            got = (co_await c.Ask(L"Place")).AsText();
            co_return {};
        }));

        std::wstring why;
        VERIFY_IS_TRUE(Coerce(place, Value(L"Window title bars"), why) == Value(L"TitleBars"));
        VERIFY_IS_TRUE(Coerce(place, Value(L"window title BARS"), why) == Value(L"TitleBars"));
        VERIFY_IS_TRUE(Coerce(place, Value(L"Wi"), why) == Value(L"TitleBars"));
        VERIFY_IS_TRUE(Coerce(place, Value(L"Fenstertitel"), why) == Value(L"TitleBars"));
        VERIFY_IS_TRUE(Coerce(place, Value(L"TitleBars"), why) == Value(L"TitleBars"));
        VERIFY_IS_TRUE(Coerce(place, Value(L"Pane text"), why) == Value(L"PaneText"));
        VERIFY_IS_TRUE(Coerce(place, Value(L"Pane"), why) == Value(L"PaneText"));
        VERIFY_IS_TRUE(Coerce(place, Value(L"Bereich"), why) == Value(L"PaneText"));
        VERIFY_IS_TRUE(Coerce(place, Value(L"We"), why) == Value(L"Toolbars"));

        // A start more than one choice has: W starts Window title bars and Werkzeugleisten; T starts
        // TitleBars, Tabs, and Toolbars.
        VERIFY_IS_TRUE(Coerce(place, Value(L"W"), why).IsNothing());
        VERIFY_IS_TRUE(Coerce(place, Value(L"T"), why).IsNothing());

        // _ is the English choices only, not the names in either language.
        VERIFY_IS_TRUE(Coerce(place, Value(L"_TitleBars"), why) == Value(L"TitleBars"));
        VERIFY_IS_TRUE(Coerce(place, Value(L"_Window title bars"), why).IsNothing());
        VERIFY_IS_TRUE(Coerce(place, Value(L"_Fenstertitel"), why).IsNothing());

        // In English the names shown are the English names; one in both lists isn't two matches.
        auto english = place;
        english.choiceNames = english.choiceEnglishNames;
        VERIFY_IS_TRUE(Coerce(english, Value(L"Window"), why) == Value(L"TitleBars"));
        VERIFY_IS_TRUE(Coerce(english, Value(L"Pane"), why) == Value(L"PaneText"));

        // Shown once, in the app's language; the English name still answers the prompt.
        VERIFY_ARE_EQUAL(std::wstring(L"Fenstertitel"), ChoiceName(place, L"TitleBars"));
        FakeHost host;
        registry.SetPromptHost(&host);
        auto run = registry.Start(L"view.font", From(Source::Line));
        VERIFY_ARE_EQUAL(size_t(4), run->CurrentPrompt()->options.size());
        VERIFY_ARE_EQUAL(std::wstring(L"Fenstertitel"), run->CurrentPrompt()->options[0].label);
        VERIFY_ARE_EQUAL(std::wstring(L"TitleBars"), run->CurrentPrompt()->options[0].name);
        VERIFY_IS_TRUE(run->SetOption(L"Window title bars", {}));
        VERIFY_ARE_EQUAL(std::wstring(L"TitleBars"), got);
    }

    TEST_METHOD(OverrideListenersHearEveryChange)
    {
        CommandRegistry registry;
        int heard = 0;
        int token = registry.AddOverridesListener([&] { heard++; });
        registry.SetOverride(L"a", {});
        registry.ClearOverride(L"a");
        registry.ClearAllOverrides();
        VERIFY_IS_TRUE(registry.LoadOverrides(LR"({"format": 1, "overrides": {"a": ["F6"]}})"));
        VERIFY_ARE_EQUAL(4, heard);
        registry.RemoveListener(token);
        registry.SetOverride(L"a", {});
        VERIFY_ARE_EQUAL(4, heard);
    }
};
