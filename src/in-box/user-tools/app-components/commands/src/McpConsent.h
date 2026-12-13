// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include <sal.h>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace commandkit::mcp
{
    // Display and consent identity, not authentication. The pipe's Windows ACL is the boundary.
    struct ClientIdentity
    {
        std::wstring name;
        std::wstring version;
        std::wstring bridgeIdentity;
        bool operator==(_In_ ClientIdentity const&) const = default;
    };

    enum class ConsentResult { Allowed, Denied, Disabled, TimedOut, Unavailable, SaveFailed };

    // UI-thread only. The app supplies persistence and shows one prompt per pending identity.
    // Turning access off forgets pending prompts, not saved approvals.
    class ConsentStore
    {
    public:
        using Clock = std::chrono::steady_clock;
        using Completion = std::function<void(ConsentResult)>;
        using Prompt = std::function<void(uint64_t, ClientIdentity const&)>;
        using Save = std::function<void(std::wstring const&)>;

        ConsentStore(_In_ Prompt prompt, _In_ Save save);
        bool Enabled() const noexcept { return m_enabled; }
        void SetEnabled(_In_ bool enabled);
        bool Approved(_In_ ClientIdentity const& client) const;
        bool Pending(_In_ uint64_t token) const noexcept;
        std::vector<ClientIdentity> const& Approvals() const noexcept { return m_approved; }
        void Check(_In_ ClientIdentity client, _In_ Completion complete, _In_ Clock::time_point now);
        void Resolve(_In_ uint64_t token, _In_ bool allow);
        void Expire(_In_ Clock::time_point now);
        void Revoke(_In_ ClientIdentity const& client);
        void RevokeAll();
        void Load(_In_ std::wstring_view json);
        std::wstring ToJson() const;

    private:
        struct Waiting
        {
            ClientIdentity client;
            Clock::time_point deadline;
            std::vector<Completion> completions;
        };
        void Finish(_In_ uint64_t token, _In_ ConsentResult result);
        bool Store(_In_ std::vector<ClientIdentity> clients);

        Prompt m_prompt;
        Save m_save;
        bool m_enabled{};
        uint64_t m_next{ 1 };
        uint64_t m_revision{};
        std::vector<ClientIdentity> m_approved;
        std::map<uint64_t, Waiting> m_waiting;
    };
}
