// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "CommandRequests.h"

namespace midi::scripting
{
    enum class ScriptState { Running, Done, Failed, Canceled, TimedOut, TooLarge };

    // Create, advance, cancel, and destroy on the registry's UI thread. The registry must
    // outlive the session. One advance runs at most one slice of JS or starts one request.
    class CommandScript final
    {
    public:
        CommandScript(_Inout_ commandkit::CommandRegistry& registry, _In_ commandkit::RequestPolicy policy,
            _In_ std::wstring target, _In_ std::wstring source);
        ~CommandScript();
        CommandScript(CommandScript const&) = delete;
        CommandScript& operator=(_In_ CommandScript const&) = delete;

        ScriptState Advance();
        void Cancel();
        std::wstring const& Output() const;
        std::wstring const& Error() const;

        static constexpr size_t MaximumSource = 64 * 1024;
    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}
