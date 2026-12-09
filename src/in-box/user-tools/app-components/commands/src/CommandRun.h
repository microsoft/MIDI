// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Running a command: the coroutine type commands are written as, the context they ask through,
// and the run that a host (the command window, a script, a key press) drives one prompt at a time.
//
// A command that asks questions is a coroutine:
//
//     registry.Register(info, [](commandkit::Context& c) -> commandkit::Task
//     {
//         auto semitones = co_await c.Ask(L"Semitones");
//         ...
//         co_return {};
//     });
//
// Ask takes the answer from the arguments the command was given, then from plain values given in
// order, and otherwise asks: the run goes to Waiting, the prompt host shows CurrentPrompt(), and
// the run carries on when the host calls Answer() (or stops on Cancel()). When nobody can be asked
// (a script), the default is used, and with no default the run stops with a reason.
//
// Everything here runs on one thread, the app's UI thread. Nothing is thread safe.

#pragma once

#include "Params.h"
#include "Value.h"

#include <coroutine>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace commandkit
{
    struct CommandInfo;
    class CommandRegistry;
    class CommandRun;
    class Context;

    // Where a command was started from. The history shows it, and Script can't be asked.
    enum class Source
    {
        Other,
        Key,
        Menu,
        Button,
        Mouse,
        Line,   // typed in the command window
        Macro,  // macro text: a toolbar button, an alias, a saved macro
        Script,
        Node,   // the node editor (later)
        Api,    // another program (later)
    };

    std::wstring_view SourceName(_In_ Source source);

    // Why a run with more plain answers than it has parameters to take them is refused: "Set node
    // value takes 2 plain answers; Hello is one too many. Give Value by name: Value=Hello." takes is
    // how many parameters take plain answers (not optional, not options, not given by name), extra
    // the answers past those, and byName the first optional parameter or option not named, if any.
    std::wstring TooManyAnswers(_In_ CommandInfo const& info, _In_ size_t takes, _In_ std::vector<Value> const& extra, _In_opt_ ParamInfo const* byName);

    enum class RunState
    {
        Running,
        Waiting,   // asking; see CurrentPrompt()
        Done,
        Canceled, // Esc, or Cancel()
        Failed,    // couldn't run, a bad answer from a script, or the command said why it couldn't
    };

    // Thrown to stop a command: by Ask when it can't ask or was canceled, and by Context::Fail.
    // Commands don't catch it.
    struct Stopped
    {
        RunState state = RunState::Failed;
        std::wstring reason;
        bool recorded = true;
    };

    class Task
    {
    public:
        struct promise_type
        {
            Value result;
            std::exception_ptr error;
            CommandRun* run = nullptr;

            Task get_return_object() noexcept;
            std::suspend_always initial_suspend() noexcept { return {}; }

            struct FinalAwaiter
            {
                bool await_ready() noexcept { return false; }
                void await_suspend(_In_ std::coroutine_handle<promise_type> handle) noexcept;
                void await_resume() noexcept {}
            };

            FinalAwaiter final_suspend() noexcept { return {}; }
            void return_value(_In_ Value value) { result = std::move(value); }
            void unhandled_exception() noexcept { error = std::current_exception(); }
        };

        Task() = default;
        explicit Task(_In_ std::coroutine_handle<promise_type> handle) : m_handle(handle) {}
        Task(_In_ Task&& other) noexcept : m_handle(std::exchange(other.m_handle, {})) {}
        Task& operator=(_In_ Task&& other) noexcept;
        Task(Task const&) = delete;
        Task& operator=(Task const&) = delete;
        ~Task();

        std::coroutine_handle<promise_type> Handle() const { return m_handle; }

    private:
        std::coroutine_handle<promise_type> m_handle;
    };

    using CommandBody = std::function<Task(Context&)>;

    // The app's undo stack. Groups nest: a script opens one around everything it runs, and each
    // command inside opens its own. Cancel throws away everything since the matching Begin.
    struct IUndo
    {
        virtual ~IUndo() = default;
        virtual void Begin(_In_ std::wstring const& name) = 0;
        virtual void End() = 0;
        virtual void Cancel() = 0;
    };

    // Shows prompts: the command window, normally. Asking is called each time the prompt changes
    // (a new question, or an option changed); Finished once, when the run ends.
    struct IPromptHost
    {
        virtual ~IPromptHost() = default;
        virtual void Asking(_Inout_ CommandRun& run) = 0;
        virtual void Finished(CommandRun&) {}
    };

    struct RunOptions
    {
        Source source = Source::Other;
        Record args;                 // named answers, like Semitones=12
        std::vector<Value> answers;  // plain answers, taken by the prompts in order
        bool noDialog = false;       // the command line's "-": don't show a dialog box, ask on the line
        std::optional<bool> canAsk;  // unset: everything but Script can ask
        IPromptHost* host = nullptr; // unset: the registry's prompt host
    };

    struct PromptOption
    {
        std::wstring name;  // English: what's saved, and what scripts and macros use
        std::wstring label; // what the button shows, in the app's language
        Value value;        // an option's current value; Nothing for a choice word that answers the prompt
        bool choice = false;
    };

    struct Prompt
    {
        ParamInfo const* param = nullptr;
        std::wstring text;        // "How far, in semitones"
        std::wstring defaultText; // "12", or what describeDefault says; empty when there's no default
        std::vector<PromptOption> options;
    };

    class Context
    {
    public:
        struct AskAwaiter
        {
            Context* context;
            std::wstring name;
            Value answer;

            bool await_ready();
            void await_suspend(_In_ std::coroutine_handle<> handle);
            Value await_resume();
        };

        // The parameter's value: given, or asked for. Throws Stopped when it can't be had.
        AskAwaiter Ask(_In_ std::wstring_view param) { return AskAwaiter{ this, std::wstring(param), {} }; }

        // Given or default; never asks. For options and optional parameters.
        Value Arg(_In_ std::wstring_view param) const;
        bool Given(_In_ std::wstring_view param) const;

        Source GetSource() const;
        bool CanAsk() const;
        bool NoDialog() const;

        // A line for the history: "Moved 24 notes up 7 semitones." The last one said is kept.
        void Say(_In_ std::wstring text);

        // Stops the command with a reason in plain words: "No track is selected."
        [[noreturn]] void Fail(_In_ std::wstring reason);

        // Stops the command as Canceled and keeps it out of the history: it changed nothing because the
        // user said no (Cancel in a Save, Discard, or Cancel question). Whoever started it still sees why.
        [[noreturn]] void Withdraw(_In_ std::wstring reason);

        CommandRun& Run() const { return *m_run; }

    private:
        friend class CommandRun;
        explicit Context(_In_ CommandRun* run) : m_run(run) {}
        CommandRun* m_run;
    };

    class CommandRun : public std::enable_shared_from_this<CommandRun>
    {
    public:
        ~CommandRun();
        CommandRun(CommandRun const&) = delete;
        CommandRun& operator=(CommandRun const&) = delete;

        CommandInfo const& Info() const { return *m_info; }
        Source GetSource() const { return m_options.source; }
        bool CanAsk() const;
        bool NoDialog() const { return m_options.noDialog; }
        RunState State() const { return m_state; }
        bool Finished() const { return m_state == RunState::Done || m_state == RunState::Canceled || m_state == RunState::Failed; }

        // Every answer the run used that wasn't a default, in the order of the command's
        // parameters. This is what the history writes as the command line.
        Record Answers() const;

        Value const& Result() const { return m_result; }

        // False when the command withdrew (Context::Withdraw); histories leave it out.
        bool Recorded() const { return m_recorded; }

        // What the command said (Say), or why it stopped.
        std::wstring const& Message() const { return m_message; }

        // While Waiting.
        Prompt const* CurrentPrompt() const { return m_state == RunState::Waiting ? &m_prompt : nullptr; }

        // Answers the current prompt. A bad answer leaves it waiting and says why.
        bool Answer(_In_ Value answer, _Out_opt_ std::wstring* why = nullptr);

        // Enter on an empty line: takes the default, if there is one.
        bool AnswerDefault(_Out_opt_ std::wstring* why = nullptr);

        // Clicking an option: a choice word answers the prompt; an option parameter changes and the
        // prompt stays. value is ignored for choice words.
        bool SetOption(_In_ std::wstring_view name, _In_ Value value, _Out_opt_ std::wstring* why = nullptr);

        // Undo while asking: throws away what the command did so far and asks the last question
        // again. False if nothing has been answered at a prompt yet.
        bool CanGoBack() const;
        bool Back();

        // Esc. Takes effect at once while Waiting; otherwise when the command next asks.
        void Cancel();

        // Called once when the run ends, after the prompt host and the registry's listeners.
        void OnFinished(_In_ std::function<void(CommandRun&)> callback);

    private:
        friend class CommandRegistry;
        friend class Context;
        friend struct Task::promise_type::FinalAwaiter;

        struct Tag {};

    public:
        CommandRun(Tag, _In_ CommandRegistry* registry, _In_ CommandInfo const* info, _In_ CommandBody body, _In_ RunOptions options);

    private:
        void Begin(_In_ std::wstring const& whyNot);
        void BeginSimple(_In_ std::function<void()> const& run, _In_ std::wstring const& whyNot);
        void StartBody();
        void ResumeBody();
        void BodyFinished();
        void Finish(_In_ RunState state, _In_ std::wstring message);

        bool TakeGiven(_In_ std::wstring const& name, _Inout_ Value& answer);
        void StartAsking(_In_ std::wstring const& name, _In_ std::coroutine_handle<> handle);
        Value TakeAnswer();
        void ShowPrompt();
        ParamInfo const* FindParam(_In_ std::wstring_view name) const;
        Value ArgOf(_In_ std::wstring_view name) const;
        IPromptHost* Host() const;

        CommandRegistry* m_registry;
        std::unique_ptr<CommandInfo> m_ownedInfo; // for Ask, which has no registered command
        CommandInfo const* m_info;
        CommandBody m_body;
        RunOptions m_options;
        Context m_context;

        Task m_task;
        RunState m_state = RunState::Running;
        Value m_result;
        std::wstring m_message;

        Record m_given;                        // checked named arguments
        size_t m_nextPlain = 0;                // the next plain answer to take
        Record m_asked;                        // answers given at prompts, in the order given
        std::vector<std::wstring> m_askedOrder;

        Prompt m_prompt;
        std::coroutine_handle<> m_waiting;
        std::optional<Value> m_pendingAnswer;
        bool m_cancel = false;
        bool m_recorded = true;
        bool m_undoOpen = false;
        std::vector<std::function<void(CommandRun&)>> m_onFinished;
    };
}
