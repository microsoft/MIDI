// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Requests: running registered commands for a script or another program, with no one there to
// answer questions. A request is JSON text:
//
//     {"format": 1, "target": "song", "steps": [
//         {"command": "transport.play"},
//         {"command": "arrange.launcher", "args": {"on": true}}]}
//
// Each step names a command by its id or its English line name, and gives arguments by name.
// Every step is checked before any of them runs: the command is known, the app allows it, it
// doesn't open a dialog box, it takes the arguments given, each has the JSON type the catalog
// lists, and every argument without a default is given. Then the steps run in order, one at a
// time, and the request stops at the first step that doesn't finish. Nothing asks: a command
// uses the arguments it was given and the defaults of the rest.
//
// A step can wait, for a file to be written say, while the app moves on. So the target and each
// later step are checked again just before that step runs, and the request stops there if the
// app closed the target or no longer allows the step.
//
// The catalog (CatalogToJson) lists the commands a request may run, with each command's
// arguments as a JSON schema, so a script editor or another program can check a request first.
//
// This is the format and the runner only. Nothing here listens for requests: the app decides
// where they come from, who may send them and what each sender may run (RequestPolicy).
//
// Everything here runs on the app's UI thread, like the registry. Nothing is thread safe.

#pragma once

#include "CommandRun.h"
#include "Value.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace commandkit
{
    struct CommandInfo;
    class CommandRegistry;

    // The request and catalog format this version reads and writes.
    inline constexpr int RequestFormat = 1;

    // How big a request may be. Anything larger is refused before it's read any further.
    struct RequestLimits
    {
        size_t maximumLength = 64 * 1024; // characters of JSON text
        size_t maximumSteps = 32;
        size_t maximumArguments = 16;     // in one step
        size_t maximumText = 4096;        // characters in a command name, an argument name or a text value
        size_t maximumValues = 256;       // values in one step's arguments, counting what's in lists and records
        size_t maximumDepth = 4;          // lists and records inside one another
    };

    enum class RequestErrorCode
    {
        None,
        NotJson,        // not a JSON object
        WrongFormat,    // "format" is missing, or isn't RequestFormat
        BadRequest,     // a field is missing or the wrong type
        TooLarge,       // past a RequestLimits limit
        WrongTarget,    // RequestPolicy::checkTarget said no, at the start or before a later step
        UnknownCommand,
        NotAllowed,     // RequestPolicy::allow said no, or the command opens a dialog box
        BadArgument,    // not an argument the command takes, the wrong type or out of range, or a required one left out
        Failed,         // a step ran and didn't finish
        Canceled,
    };

    // The code as it's written in JSON, like "unknownCommand". Never translated.
    std::wstring_view RequestErrorName(_In_ RequestErrorCode code) noexcept;

    struct RequestError
    {
        RequestErrorCode code = RequestErrorCode::None;
        std::wstring message;       // plain words, in the app's language
        std::optional<size_t> step; // which step, counting from 0
    };

    struct RequestStep
    {
        std::wstring command; // as the request named it
        Record args;
    };

    struct Request
    {
        std::wstring target; // what the sender means to change, for the app to check; empty when not given
        std::vector<RequestStep> steps;
    };

    // Reads a request. JSON true and false become yes or no, whole numbers become whole numbers,
    // other numbers numbers, strings text, arrays lists and objects records. null isn't a value:
    // leave the argument out instead. False, with error set, when the text isn't a request this
    // version can read or is past a limit.
    bool ParseRequest(_In_ std::wstring_view json, _In_ RequestLimits const& limits, _Out_ Request& request, _Out_ RequestError& error);

    // What the app lets requests do. Each returns why not, in plain words, or nothing.
    struct RequestPolicy
    {
        std::function<std::wstring(std::wstring const& target)> checkTarget; // unset: any target
        std::function<std::wstring(CommandInfo const& command)> allow;       // unset: any command without a dialog box
    };

    // The commands a request may run under this policy, in the order they were registered:
    //
    //     {"format": 1, "target": "song", "commands": [{"id": "arrange.launcher",
    //         "lineName": "arrange.launcher", "name": "Clip launcher", "group": "View",
    //         "changesProject": false, "arguments": {"type": "object", "properties": {"on":
    //         {"type": "boolean"}}, "required": [], "additionalProperties": false}}]}
    //
    // "description", "scope" and "result" are there when the command has them. A parameter's
    // type comes from its kind, or for Any from its exactKind. The target is what the app
    // expects requests to name; empty leaves it out.
    std::wstring CatalogToJson(_In_ CommandRegistry const& registry, _In_ RequestPolicy const& policy, _In_ std::wstring const& target = {});

    // A value as JSON: Nothing is null, a reference is {"$ref": {"kind": "track", "id": "7"}},
    // and a number that isn't finite is null.
    std::wstring ValueToJson(_In_ Value const& value);

    enum class RequestState
    {
        Running,
        Done,
        Failed,
        Canceled,
    };

    // What one step did.
    struct StepResult
    {
        std::wstring command; // the command's id
        RunState state = RunState::Failed;
        std::wstring message; // what the command said, or why it stopped
        Value result;
    };

    class RequestRun : public std::enable_shared_from_this<RequestRun>
    {
    public:
        // Checks every step, then runs them in order with source (Script or Api, normally). No
        // step can ask or show a dialog box. finished is called once when the request ends,
        // which can be before Start returns. A request refused by the checks ends Failed without
        // running anything. The request keeps a copy of policy, and checks the target and each
        // later step with it again just before that step runs. The registry must outlive the
        // request, and so must anything policy's functions use.
        static std::shared_ptr<RequestRun> Start(
            _Inout_ CommandRegistry& registry,
            _In_ Request request,
            _In_ RequestPolicy const& policy,
            _In_ Source source,
            _In_ std::function<void(RequestRun&)> finished = {});

        RequestState State() const { return m_state; }
        bool Finished() const { return m_state != RequestState::Running; }

        // Why the request didn't finish. code is None while it's running and when it's done.
        RequestError const& Error() const { return m_error; }

        // The steps that have run, in order.
        std::vector<StepResult> const& Steps() const { return m_steps; }

        // No more steps start. A step that's asking a question stops. A step that's busy, such
        // as one waiting for a file to be written, finishes first, and Steps() says how it went.
        // False when the request has already ended, or when it's called from another thread.
        bool Cancel();

        // {"format": 1, "status": "failed", "steps": [{"command": "transport.play",
        //     "status": "done", "message": "", "result": null}], "error": {"code": "failed",
        //     "message": "...", "step": 1}}
        // "error" is there only when the request didn't finish.
        std::wstring ToJson() const;

        struct Tag {};
        RequestRun(Tag, _Inout_ CommandRegistry& registry, _In_ Source source, _In_ std::function<void(RequestRun&)> finished);

    private:
        void Advance();
        void StepFinished(_In_ CommandRun& run);
        void End(_In_ RequestState state, _In_ RequestError error);

        CommandRegistry* m_registry;
        Source m_source;
        std::function<void(RequestRun&)> m_finished;
        std::thread::id m_thread;

        RequestPolicy m_policy;
        std::wstring m_target;
        std::vector<std::wstring> m_ids; // each step's command id, as checked
        std::vector<Record> m_args;
        size_t m_next = 0;
        std::shared_ptr<CommandRun> m_current;
        bool m_advancing = false;
        bool m_cancel = false;

        RequestState m_state = RequestState::Running;
        RequestError m_error;
        std::vector<StepResult> m_steps;
    };
}
