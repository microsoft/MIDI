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
    namespace
    {
        bool TakesSettingPath(_In_ ApplicationCommand operation) noexcept
        {
            return operation == ApplicationCommand::SetSetting || operation == ApplicationCommand::ResetSetting;
        }

        wchar_t const* PathParameter(_In_ ApplicationCommand operation) noexcept
        {
            return TakesSettingPath(operation) ? L"Path" : L"path";
        }
    }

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
        ApplicationCommandShell Shell{};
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

            if (UsesShellCommand(info.Operation, context))
            {
                if (!Shell.Enablement || !Shell.Run)
                {
                    return { false, CommandShellMessageKey };
                }
                auto const nativeText = context.Focus == FocusedPart::Text && IsNativeTextCommand(info.Operation);
                if (nativeText && (!context.NativeTextTarget || context.NativeTextTarget->Id == 0))
                {
                    return { false, CommandTextTargetMessageKey };
                }

                auto const common = nativeText ? CommandEnablement{} : CanRun(info, context);
                return common.Enabled ? Shell.Enablement(info.Operation, context) : common;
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
                    if (UsesShellCommand(Request.Operation, Request.Context))
                    {
                        Owner->Shell.Run(std::move(Request), complete);
                    }
                    else
                    {
                        Owner->Host.Run(std::move(Request), complete);
                    }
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
                    if (owner->Host.Capture)
                    {
                        invocation->Request.Context = owner->Host.Capture(info->Operation, std::move(invocation->Request.Context));
                    }
                }
                ApplicationCommandArguments arguments{};
                bool valid{ true };
                auto const pathParameter = PathParameter(info->Operation);
                if (context.Given(pathParameter))
                {
                    auto value = context.Arg(pathParameter);
                    valid = info->AcceptsPath && value.GetKind() == commandkit::Value::Kind::Text;
                    if (valid)
                    {
                        arguments.Path = value.AsText();
                        valid = !arguments.Path->empty() && arguments.Path->find(L'\0') == std::wstring::npos &&
                            (TakesSettingPath(info->Operation) || arguments.Path->find(L'"') == std::wstring::npos);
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
                if (context.Given(L"Value"))
                {
                    valid = valid && info->Operation == ApplicationCommand::SetSetting;
                    arguments.Value = context.Arg(L"Value");
                }
                if (context.Given(L"Tab"))
                {
                    auto value = context.Arg(L"Tab");
                    valid = valid && info->Operation == ApplicationCommand::ResetSetting &&
                        value.GetKind() == commandkit::Value::Kind::Text;
                    if (valid)
                    {
                        arguments.Tab = value.AsText();
                        valid = !arguments.Tab->empty() && arguments.Tab->find(L'\0') == std::wstring::npos;
                    }
                }
                if (context.Given(L"Name"))
                {
                    auto const value = context.Arg(L"Name");
                    valid = valid && info->Operation == ApplicationCommand::LoadLayout &&
                        value.GetKind() == commandkit::Value::Kind::Text;
                    if (valid)
                    {
                        arguments.LayoutName = value.AsText();
                        valid = !arguments.LayoutName->empty() && arguments.LayoutName->find(L'\0') == std::wstring::npos;
                    }
                }
                if (info->Operation == ApplicationCommand::LoadLayout)
                {
                    valid = valid && arguments.LayoutName.has_value();
                }
                else if (info->Operation == ApplicationCommand::SetSetting)
                {
                    valid = valid && arguments.Path && arguments.Value;
                }
                else if (info->Operation == ApplicationCommand::ResetSetting)
                {
                    valid = valid && (arguments.Path.has_value() != arguments.Tab.has_value());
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

    _Use_decl_annotations_
    void AppCommandBindings::SetShellCallbacks(ApplicationCommandShell callbacks)
    {
        if (m_state->Closed || m_state->Shell.Run || !callbacks.Enablement || !callbacks.Run)
        {
            throw std::invalid_argument("Shell command callbacks must be supplied once, before closing.");
        }
        m_state->Shell = std::move(callbacks);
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
                // Keyboard shortcut settings and messages show the command away from its menu, so
                // they get the full name. Menus keep the short caption (Name below).
                registered.name = state->Host.Text(FullNameKeyOf(info));
                registered.group = state->Host.Text(info.GroupKey);
                registered.lineName = info.Id;
                registered.hasDialog = info.HasDialog;
                registered.standard = info.Standard;
                for (auto const key : { info.DefaultKey, info.AlternateDefaultKey })
                {
                    if (key.key != 0) { registered.defaults.push_back(commandkit::Shortcut{ { key } }); }
                }

                // UndoStack/EditJournal already record the canonical operation. CommandKit must
                // not wrap it in a second history step.
                registered.changesProject = false;

                // Run checks each argument itself, so CommandKit passes it on as given (Any) and
                // converts nothing: "true" isn't taken for on. exactKind tells the request catalog
                // and request checks the one kind Run takes: text for the path, Tab and Name, and
                // yes or no for on. A setting's Value can be anything; the setting checks it.
                struct Parameter
                {
                    wchar_t const* Name;
                    commandkit::ParamKind Kind;
                    bool Accepted;
                };
                for (auto const& [name, kind, accepted] : {
                    Parameter{ PathParameter(info.Operation), commandkit::ParamKind::Text, info.AcceptsPath },
                    Parameter{ L"on", commandkit::ParamKind::Bool, info.AcceptsOn },
                    Parameter{ L"Value", commandkit::ParamKind::Any, info.Operation == ApplicationCommand::SetSetting },
                    Parameter{ L"Tab", commandkit::ParamKind::Text, info.Operation == ApplicationCommand::ResetSetting },
                    Parameter{ L"Name", commandkit::ParamKind::Text, info.Operation == ApplicationCommand::LoadLayout } })
                {
                    if (accepted)
                    {
                        commandkit::ParamInfo parameter{};
                        parameter.name = name;
                        parameter.kind = commandkit::ParamKind::Any;
                        parameter.exactKind = kind;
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
        return InvokeCore(id, source, std::move(arguments), std::nullopt);
    }

    _Use_decl_annotations_
    std::shared_ptr<ApplicationCommandInvocation> AppCommandBindings::InvokeInContext(
        std::wstring_view id, commandkit::Source source, CommandContext context, ApplicationCommandArguments arguments)
    {
        return InvokeCore(id, source, std::move(arguments), std::move(context));
    }

    _Use_decl_annotations_
    std::shared_ptr<ApplicationCommandInvocation> AppCommandBindings::InvokeCore(
        std::wstring_view id, commandkit::Source source, ApplicationCommandArguments arguments,
        std::optional<CommandContext> capturedContext)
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
            invocation->Request = { info->Operation,
                capturedContext ? std::move(*capturedContext) : state->Host.ReadContext(), std::move(arguments) };
            if (!capturedContext && state->Host.Capture)
            {
                invocation->Request.Context = state->Host.Capture(info->Operation, std::move(invocation->Request.Context));
            }
            options.source = source;
            if (invocation->Request.Arguments.Path)
            {
                options.args.emplace_back(PathParameter(info->Operation), commandkit::Value{ *invocation->Request.Arguments.Path });
            }
            if (invocation->Request.Arguments.On)
            {
                options.args.emplace_back(L"on", commandkit::Value{ *invocation->Request.Arguments.On });
            }
            if (invocation->Request.Arguments.Value)
            {
                options.args.emplace_back(L"Value", *invocation->Request.Arguments.Value);
            }
            if (invocation->Request.Arguments.Tab)
            {
                options.args.emplace_back(L"Tab", commandkit::Value{ *invocation->Request.Arguments.Tab });
            }
            if (invocation->Request.Arguments.LayoutName)
            {
                options.args.emplace_back(L"Name", commandkit::Value{ *invocation->Request.Arguments.LayoutName });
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

    _Use_decl_annotations_
    std::wstring AppCommandBindings::Name(std::wstring_view id, CommandContext const& context) const
    {
        auto const state = m_state;
        try
        {
            auto const info = FindCommand(id);
            if (!info || info->Operation == ApplicationCommand::None)
            {
                return state->Host.Text(CommandUnknownMessageKey);
            }
            auto const& name = UsesShellCommand(info->Operation, context) ? state->Shell.Name : state->Host.Name;
            if (name)
            {
                auto result = name(info->Operation, context);
                if (!result.empty()) { return result; }
            }
            return state->Host.Text(info->NameKey);
        }
        catch (...)
        {
            auto const failed = CommandFailed(UnexpectedFailureMessageKey, L"Reading the application command name threw.");
            state->Host.Report(id, failed);
            return state->Host.Text(failed.MessageKey);
        }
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
