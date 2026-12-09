// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "AppCommand.h"
#include "CommandRegistry.h"
#include "CommandRun.h"

#include <functional>
#include <memory>

namespace midisequencer
{
    inline constexpr wchar_t CommandUnknownMessageKey[]{ L"CommandNotAvailableUnknown" };
    inline constexpr wchar_t CommandArgumentsMessageKey[]{ L"CommandFailedArguments" };
    inline constexpr wchar_t CommandShellMessageKey[]{ L"CommandNotAvailableShell" };
    inline constexpr wchar_t CommandTextTargetMessageKey[]{ L"CommandNotAvailableTextTarget" };

    struct ApplicationCommandArguments
    {
        std::optional<std::wstring> Path{};
        std::optional<bool> On{};
        std::optional<commandkit::Value> Value{};
        std::optional<std::wstring> Tab{};
        std::optional<std::wstring> LayoutName{};
    };

    struct ApplicationCommandRequest
    {
        ApplicationCommand Operation{ ApplicationCommand::None };
        CommandContext Context{};
        ApplicationCommandArguments Arguments{};
    };

    // UI-thread completion. Copies share one answer. Dropping the last copy without answering
    // cancels the request, including an action removed from the bounded MIDI-ready queue.
    // The callback must not throw.
    class CommandCompletion
    {
    public:
        CommandCompletion() = default;
        explicit CommandCompletion(_In_ std::function<void(CommandResult)> callback);
        void operator()(_In_ CommandResult result) const;
        explicit operator bool() const noexcept;

    private:
        struct State;
        std::shared_ptr<State> m_state{};
        friend class AppCommandBindings;
    };

    struct ApplicationCommandInvocation
    {
        std::wstring Id{};
        ApplicationCommandRequest Request{};
        std::shared_ptr<commandkit::CommandRun> Run{};
        bool HandlerStarted{ false };

        // Empty until the operation finishes. In particular, dispatching an async operation
        // isn't Done. This keeps the two application outcomes CommandKit doesn't have.
        std::optional<CommandResult> Result{};
    };

    struct ApplicationCommandHost
    {
        std::function<CommandContext()> ReadContext;
        std::function<CommandEnablement(ApplicationCommand, CommandContext const&)> Enablement;
        std::function<void(ApplicationCommandRequest, CommandCompletion)> Run;
        std::function<std::wstring(std::wstring_view)> Text;
        std::function<void(std::wstring_view, CommandResult const&)> Report;
        std::function<std::wstring(ApplicationCommand, CommandContext const&)> Name;
        std::function<CommandContext(ApplicationCommand, CommandContext)> Capture;
    };

    struct ApplicationCommandShell
    {
        std::function<CommandEnablement(ApplicationCommand, CommandContext const&)> Enablement;
        std::function<void(ApplicationCommandRequest, CommandCompletion)> Run;
        std::function<std::wstring(ApplicationCommand, CommandContext const&)> Name;
    };

    // Application-lifetime bindings, not a registry. The shell owns the one registry and passes
    // it here and to DockManager. Close before destroying that registry or the application.
    // All calls and host callbacks run on the UI thread; Report must not throw.
    class AppCommandBindings
    {
    public:
        AppCommandBindings(_Inout_ commandkit::CommandRegistry& registry, _In_ ApplicationCommandHost host);
        ~AppCommandBindings();
        AppCommandBindings(AppCommandBindings const&) = delete;
        AppCommandBindings& operator=(AppCommandBindings const&) = delete;

        CommandResult Register();
        void SetShellCallbacks(_In_ ApplicationCommandShell callbacks);
        CommandEnablement Enablement(_In_ std::wstring_view id, _In_ CommandContext const& context) const;
        std::wstring Name(_In_ std::wstring_view id, _In_ CommandContext const& context) const;
        std::shared_ptr<ApplicationCommandInvocation> Invoke(
            _In_ std::wstring_view id,
            _In_ commandkit::Source source,
            _In_ ApplicationCommandArguments arguments = {});
        std::shared_ptr<ApplicationCommandInvocation> InvokeInContext(
            _In_ std::wstring_view id,
            _In_ commandkit::Source source,
            _In_ CommandContext context,
            _In_ ApplicationCommandArguments arguments = {});
        void Close();

    private:
        std::shared_ptr<ApplicationCommandInvocation> InvokeCore(
            _In_ std::wstring_view id,
            _In_ commandkit::Source source,
            _In_ ApplicationCommandArguments arguments,
            _In_ std::optional<CommandContext> capturedContext);
        struct State;
        std::shared_ptr<State> m_state;
    };
}
