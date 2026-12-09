// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppCommandBindings.h"

#include <algorithm>
#include <coroutine>
#include <stdexcept>
#include <utility>

namespace midisequencer
{
    struct CommandCompletion::State
    {
        std::function<void(CommandResult)> Callback;
        CommandResult Dropped{ CommandCanceled(CanceledReason::Superseded) };

        ~State()
        {
            if (Callback)
            {
                Callback(std::move(Dropped));
            }
        }

        void Finish(_In_ CommandResult result)
        {
            auto callback = std::exchange(Callback, {});
            if (callback)
            {
                callback(std::move(result));
            }
        }
    };

    _Use_decl_annotations_
    CommandCompletion::CommandCompletion(std::function<void(CommandResult)> callback)
    {
        if (callback)
        {
            m_state = std::make_shared<State>();
            m_state->Callback = std::move(callback);
        }
    }

    _Use_decl_annotations_
    void CommandCompletion::operator()(CommandResult result) const
    {
        auto state = m_state;
        if (state)
        {
            state->Finish(std::move(result));
        }
    }

    CommandCompletion::operator bool() const noexcept
    {
        return m_state && static_cast<bool>(m_state->Callback);
    }

    struct AppCommandBindings::State
    {
        commandkit::CommandRegistry& Registry;
        ApplicationCommandHost Host;
        std::shared_ptr<ApplicationCommandInvocation> Starting{};
        bool Entered{ false };
        bool Registered{ false };
        bool Closed{ false };
        std::vector<std::weak_ptr<CommandCompletion::State>> Pending{};

        State(_Inout_ commandkit::CommandRegistry& registry, _In_ ApplicationCommandHost host)
            : Registry(registry), Host(std::move(host))
        {
        }

        CommandEnablement Enabled(_In_ CommandInfo const& info, _In_ CommandContext const& context) const
        {
            if (Closed)
            {
                return { false, CanceledMessageKey(CanceledReason::Closing) };
            }

            auto common = CanRun(info, context);
            return common.Enabled ? Host.Enablement(info.Operation, context) : common;
        }

        std::shared_ptr<ApplicationCommandInvocation> StartingFor(_In_ std::wstring_view id) const
        {
            return Starting && !Entered && !Starting->Result && Starting->Id == id ? Starting : nullptr;
        }

        std::wstring WhyNot(_In_ CommandInfo const& info)
        {
            auto invocation = StartingFor(info.Id);
            try
            {
                if (Closed)
                {
                    if (invocation)
                    {
                        invocation->Result = CommandCanceled(CanceledReason::Closing);
                    }
                    return Host.Text(CanceledMessageKey(CanceledReason::Closing));
                }
                auto enabled = Enabled(info, invocation ? invocation->Request.Context : Host.ReadContext());
                if (enabled.Enabled)
                {
                    return {};
                }

                if (invocation)
                {
                    invocation->Result = CommandNotAvailable(enabled.ReasonKey);
                }
                return Host.Text(enabled.ReasonKey);
            }
            catch (...)
            {
                auto failed = CommandFailed(UnexpectedFailureMessageKey, L"Checking application command enablement threw.");
                if (invocation) { invocation->Result = failed; }
                else { Host.Report(info.Id, failed); }
                return Host.Text(failed.MessageKey);
            }
        }

        struct AwaitOperation
        {
            std::shared_ptr<State> Owner;
            ApplicationCommandRequest Request;
            commandkit::Context& Context;

            struct PendingResult
            {
                bool Starting{ true };
                std::optional<CommandResult> Result{};
                std::shared_ptr<commandkit::CommandRun> Keep{};
                std::coroutine_handle<> Continuation{};
            };
            std::shared_ptr<PendingResult> Pending{ std::make_shared<PendingResult>() };

            bool await_ready() const noexcept { return false; }

            bool await_suspend(_In_ std::coroutine_handle<> continuation)
            {
                Pending->Keep = Context.Run().shared_from_this();
                Pending->Continuation = continuation;
                CommandCompletion complete{ [pending = Pending](CommandResult result) noexcept
                {
                    pending->Result = std::move(result);
                    auto keep = std::move(pending->Keep);
                    if (!pending->Starting)
                    {
                        auto resume = std::exchange(pending->Continuation, {});
                        resume.resume();
                    }
                } };

                std::erase_if(Owner->Pending, [](auto const& item) { return item.expired(); });
                Owner->Pending.push_back(complete.m_state);
                try
                {
                    Owner->Host.Run(std::move(Request), complete);
                }
                catch (...)
                {
                    complete(CommandFailed(UnexpectedFailureMessageKey, L"The application command handler threw."));
                }

                // Releasing an unanswered synchronous callback is also a completion. Do it before
                // testing the early answer, so the coroutine isn't resumed inside await_suspend.
                complete = {};
                Pending->Starting = false;
                return !Pending->Result.has_value();
            }

            CommandResult await_resume()
            {
                return std::move(*Pending->Result);
            }
        };

        static commandkit::Task Run(
            _In_ std::shared_ptr<State> owner,
            _In_ CommandInfo const* info,
            _Inout_ commandkit::Context& context)
        {
            auto invocation = owner->StartingFor(info->Id);
            auto const hasContext = static_cast<bool>(invocation);
            if (hasContext)
            {
                owner->Entered = true;
            }
            else
            {
                invocation = std::make_shared<ApplicationCommandInvocation>();
                invocation->Id = info->Id;
                invocation->Request.Operation = info->Operation;
            }

            try
            {
                if (!hasContext)
                {
                    invocation->Request.Context = owner->Host.ReadContext();
                }
                ApplicationCommandArguments arguments{};
                bool valid{ true };
                if (context.Given(L"path"))
                {
                    auto value = context.Arg(L"path");
                    valid = info->AcceptsPath && value.GetKind() == commandkit::Value::Kind::Text;
                    if (valid)
                    {
                        arguments.Path = value.AsText();
                        valid = !arguments.Path->empty() && arguments.Path->find_first_of(std::wstring_view{ L"\0\"", 2 }) == std::wstring::npos;
                    }
                }
                if (context.Given(L"on"))
                {
                    auto value = context.Arg(L"on");
                    valid = valid && info->AcceptsOn && value.GetKind() == commandkit::Value::Kind::Bool;
                    if (valid)
                    {
                        arguments.On = value.AsBool();
                    }
                }

                invocation->Request.Arguments = std::move(arguments);
                if (!valid)
                {
                    invocation->Result = CommandFailed(CommandArgumentsMessageKey, L"The command arguments don't match the operation.");
                }
                else if (owner->Closed)
                {
                    invocation->Result = CommandCanceled(CanceledReason::Closing);
                }
                else
                {
                    auto enabled = owner->Enabled(*info, invocation->Request.Context);
                    if (!enabled.Enabled)
                    {
                        invocation->Result = CommandNotAvailable(enabled.ReasonKey);
                    }
                    else
                    {
                        invocation->HandlerStarted = true;
                        invocation->Result = co_await AwaitOperation{ owner, invocation->Request, context };
                    }
                }
            }
            catch (...)
            {
                invocation->Result = CommandFailed(UnexpectedFailureMessageKey, L"The application command binding threw.");
            }

            owner->Host.Report(invocation->Id, *invocation->Result);
            auto const& result = *invocation->Result;
            if (result.Status == CommandStatus::Canceled)
            {
                context.Withdraw(owner->Host.Text(result.MessageKey));
            }
            if (!result.IsDone())
            {
                context.Fail(owner->Host.Text(result.MessageKey));
            }
            co_return {};
        }
    };

    _Use_decl_annotations_
    AppCommandBindings::AppCommandBindings(commandkit::CommandRegistry& registry, ApplicationCommandHost host)
    {
        if (!host.ReadContext || !host.Enablement || !host.Run || !host.Text || !host.Report)
        {
            throw std::invalid_argument("Application command host callbacks are required.");
        }
        m_state = std::make_shared<State>(registry, std::move(host));
    }

    AppCommandBindings::~AppCommandBindings()
    {
        Close();
    }

    CommandResult AppCommandBindings::Register()
    {
        auto const state = m_state;
        if (state->Registered || state->Closed)
        {
            return CommandFailed(UnexpectedFailureMessageKey, L"Application commands were already registered or closed.");
        }

        for (auto const& info : MappedCommands())
        {
            if (info.Operation != ApplicationCommand::None && state->Registry.Find(std::wstring{ info.Id }))
            {
                return CommandFailed(UnexpectedFailureMessageKey, L"A mapped application command id is already registered.");
            }
        }

        std::vector<std::wstring> added{};
        try
        {
            for (auto const& info : MappedCommands())
            {
                if (info.Operation == ApplicationCommand::None)
                {
                    continue;
                }

                commandkit::CommandInfo registered{};
                registered.id = info.Id;
                registered.name = state->Host.Text(info.NameKey);
                registered.group = state->Host.Text(info.GroupKey);
                registered.lineName = info.Id;
                registered.hasDialog = info.HasDialog;
                if (info.DefaultKey.key != 0)
                {
                    registered.defaults.push_back(commandkit::Shortcut{ { info.DefaultKey } });
                }

                // UndoStack/EditJournal already record the canonical operation. CommandKit must
                // not wrap it in a second history step.
                registered.changesProject = false;

                for (auto const& [name, accepted] : { std::pair{ L"path", info.AcceptsPath }, std::pair{ L"on", info.AcceptsOn } })
                {
                    if (accepted)
                    {
                        commandkit::ParamInfo parameter{};
                        parameter.name = name;
                        parameter.kind = commandkit::ParamKind::Any;
                        parameter.optional = true;
                        registered.params.push_back(std::move(parameter));
                    }
                }

                added.push_back(registered.id);
                auto const mapped = &info;
                if (!state->Registry.Register(std::move(registered),
                    [state, mapped](commandkit::Context& context) { return State::Run(state, mapped, context); },
                    [state, mapped]() { return state->WhyNot(*mapped); }))
                {
                    throw std::runtime_error("A mapped application command could not be registered.");
                }
            }
        }
        catch (...)
        {
            for (auto const& id : added)
            {
                state->Registry.Unregister(id);
            }
            return CommandFailed(UnexpectedFailureMessageKey, L"Application command registration failed.");
        }

        state->Registered = true;
        return CommandDone();
    }

    _Use_decl_annotations_
    CommandEnablement AppCommandBindings::Enablement(std::wstring_view id, CommandContext const& context) const
    {
        auto const state = m_state;
        try
        {
            auto const info = FindCommand(id);
            if (!info || info->Operation == ApplicationCommand::None || !state->Registered ||
                !state->Registry.Find(std::wstring{ id }))
            {
                return { false, CommandUnknownMessageKey };
            }
            return state->Enabled(*info, context);
        }
        catch (...)
        {
            auto failed = CommandFailed(UnexpectedFailureMessageKey, L"Checking application command enablement threw.");
            state->Host.Report(id, failed);
            return { false, std::move(failed.MessageKey) };
        }
    }

    _Use_decl_annotations_
    std::shared_ptr<ApplicationCommandInvocation> AppCommandBindings::Invoke(
        std::wstring_view id, commandkit::Source source, ApplicationCommandArguments arguments)
    {
        auto const state = m_state;
        auto invocation = std::make_shared<ApplicationCommandInvocation>();
        invocation->Id = id;
        if (state->Closed)
        {
            invocation->Result = CommandCanceled(CanceledReason::Closing);
            state->Host.Report(id, *invocation->Result);
            return invocation;
        }
        auto const info = FindCommand(id);
        if (!info || info->Operation == ApplicationCommand::None || !state->Registered)
        {
            invocation->Result = CommandNotAvailable(CommandUnknownMessageKey);
            state->Host.Report(id, *invocation->Result);
            return invocation;
        }

        commandkit::RunOptions options{};
        try
        {
            invocation->Request = { info->Operation, state->Host.ReadContext(), std::move(arguments) };
            options.source = source;
            if (invocation->Request.Arguments.Path)
            {
                options.args.emplace_back(L"path", commandkit::Value{ *invocation->Request.Arguments.Path });
            }
            if (invocation->Request.Arguments.On)
            {
                options.args.emplace_back(L"on", commandkit::Value{ *invocation->Request.Arguments.On });
            }
        }
        catch (...)
        {
            invocation->Result = CommandFailed(UnexpectedFailureMessageKey, L"Capturing the application command context threw.");
            state->Host.Report(id, *invocation->Result);
            return invocation;
        }

        auto previous = std::exchange(state->Starting, invocation);
        auto const entered = std::exchange(state->Entered, false);
        try
        {
            invocation->Run = state->Registry.Start(std::wstring{ id }, std::move(options));
            if (!invocation->Run)
            {
                invocation->Result = CommandNotAvailable(CommandUnknownMessageKey);
            }
            else if (!state->Entered && !invocation->Result)
            {
                invocation->Result = CommandFailed(CommandArgumentsMessageKey, invocation->Run->Message());
            }
        }
        catch (...)
        {
            invocation->Result = CommandFailed(UnexpectedFailureMessageKey, L"Starting the registered application command threw.");
        }

        auto const ran = state->Entered;
        state->Starting = std::move(previous);
        state->Entered = entered;
        if (!ran && invocation->Result)
        {
            state->Host.Report(id, *invocation->Result);
        }
        return invocation;
    }

    void AppCommandBindings::Close()
    {
        auto const state = m_state;
        if (state->Closed)
        {
            return;
        }
        state->Closed = true;
        auto pending = std::move(state->Pending);
        for (auto const& item : pending)
        {
            if (auto completion = item.lock())
            {
                completion->Finish(CommandCanceled(CanceledReason::Closing));
            }
        }
    }
}
