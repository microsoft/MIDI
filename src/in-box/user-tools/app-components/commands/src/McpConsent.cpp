// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "McpConsent.h"
#include "McpMessages.h"
#include <stdexcept>

namespace commandkit::mcp
{
    namespace
    {
        using namespace winrt::Windows::Data::Json;
        constexpr size_t MaximumClients = 64;
        constexpr size_t MaximumPending = 8;

        bool Valid(_In_ ClientIdentity const& client)
        {
            auto const field = [](std::wstring const& value, size_t limit)
            {
                return !value.empty() && value.size() <= limit &&
                    std::none_of(value.begin(), value.end(), [](wchar_t c) { return c < L' '; });
            };
            return field(client.name, 1024) && field(client.version, 1024) && field(client.bridgeIdentity, 4096);
        }

        std::wstring Encode(_In_ std::vector<ClientIdentity> const& clients)
        {
            JsonObject root;
            root.Insert(L"format", JsonValue::CreateNumberValue(1));
            JsonArray values;
            for (auto const& client : clients)
            {
                JsonObject value;
                value.Insert(L"name", JsonValue::CreateStringValue(client.name));
                value.Insert(L"version", JsonValue::CreateStringValue(client.version));
                value.Insert(L"bridgeIdentity", JsonValue::CreateStringValue(client.bridgeIdentity));
                values.Append(value);
            }
            root.Insert(L"clients", values);
            return std::wstring{ root.Stringify() };
        }
    }

    _Use_decl_annotations_
    ConsentStore::ConsentStore(Prompt prompt, Save save) : m_prompt(std::move(prompt)), m_save(std::move(save))
    {
        if (!m_prompt || !m_save) { throw std::invalid_argument("MCP consent needs prompt and persistence callbacks."); }
    }

    _Use_decl_annotations_
    bool ConsentStore::Approved(ClientIdentity const& client) const
    {
        return m_enabled && std::find(m_approved.begin(), m_approved.end(), client) != m_approved.end();
    }

    _Use_decl_annotations_
    bool ConsentStore::Pending(uint64_t token) const noexcept
    {
        return m_waiting.contains(token);
    }

    _Use_decl_annotations_
    void ConsentStore::SetEnabled(bool enabled)
    {
        m_enabled = enabled;
        ++m_revision;
        if (!enabled)
        {
            // Remove the entire old batch first: a callback can enable access and create a new prompt.
            auto waiting = std::exchange(m_waiting, {});
            for (auto& [token, item] : waiting)
            {
                for (auto& complete : item.completions) { complete(ConsentResult::Disabled); }
            }
        }
    }

    _Use_decl_annotations_
    void ConsentStore::Check(ClientIdentity client, Completion complete, Clock::time_point now)
    {
        if (!complete) { throw std::invalid_argument("MCP consent needs a completion."); }
        if (!m_enabled) { complete(ConsentResult::Disabled); return; }
        if (!Valid(client)) { complete(ConsentResult::Unavailable); return; }
        if (Approved(client)) { complete(ConsentResult::Allowed); return; }
        for (auto& [token, item] : m_waiting)
        {
            if (item.client == client)
            {
                if (item.completions.size() == MaximumPending) { complete(ConsentResult::Unavailable); }
                else { item.completions.push_back(std::move(complete)); }
                return;
            }
        }
        if (m_waiting.size() == MaximumPending || m_approved.size() == MaximumClients || m_next == UINT64_MAX)
        {
            complete(ConsentResult::Unavailable);
            return;
        }
        auto const token = m_next++;
        m_waiting.emplace(token, Waiting{ client, now + std::chrono::seconds(60), { std::move(complete) } });
        try { m_prompt(token, client); }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            Finish(token, ConsentResult::Unavailable);
        }
    }

    _Use_decl_annotations_
    void ConsentStore::Finish(uint64_t token, ConsentResult result)
    {
        auto node = m_waiting.extract(token);
        if (node.empty()) { return; }
        for (auto& complete : node.mapped().completions) { complete(result); }
    }

    _Use_decl_annotations_
    bool ConsentStore::Store(std::vector<ClientIdentity> clients)
    {
        auto const revision = m_revision;
        m_save(Encode(clients));
        if (revision != m_revision)
        {
            // A persistence callback may have revoked access. Do not publish its stale before-image.
            m_save(Encode(m_approved));
            return false;
        }
        m_approved = std::move(clients);
        ++m_revision;
        return true;
    }

    _Use_decl_annotations_
    void ConsentStore::Resolve(uint64_t token, bool allow)
    {
        auto const found = m_waiting.find(token);
        if (found == m_waiting.end()) { return; }
        if (!allow || !m_enabled) { Finish(token, ConsentResult::Denied); return; }
        auto clients = m_approved;
        if (std::find(clients.begin(), clients.end(), found->second.client) == clients.end())
        {
            if (clients.size() == MaximumClients) { Finish(token, ConsentResult::Unavailable); return; }
            clients.push_back(found->second.client);
        }
        try
        {
            if (!Store(std::move(clients))) { Finish(token, ConsentResult::Unavailable); return; }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            Finish(token, ConsentResult::SaveFailed);
            return;
        }
        Finish(token, m_enabled ? ConsentResult::Allowed : ConsentResult::Disabled);
    }

    _Use_decl_annotations_
    void ConsentStore::Expire(Clock::time_point now)
    {
        std::vector<uint64_t> expired;
        for (auto const& [token, item] : m_waiting) { if (item.deadline <= now) { expired.push_back(token); } }
        for (auto token : expired) { Finish(token, ConsentResult::TimedOut); }
    }

    _Use_decl_annotations_
    void ConsentStore::Revoke(ClientIdentity const& client)
    {
        // Revocation takes effect even if saving fails. The caller must report the persistence error.
        std::erase(m_approved, client);
        ++m_revision;
        std::vector<uint64_t> pending;
        for (auto const& [token, item] : m_waiting) { if (item.client == client) { pending.push_back(token); } }
        for (auto token : pending) { Finish(token, ConsentResult::Denied); }
        m_save(ToJson());
    }

    void ConsentStore::RevokeAll()
    {
        m_approved.clear();
        ++m_revision;
        auto waiting = std::exchange(m_waiting, {});
        for (auto& [token, item] : waiting)
        {
            for (auto& complete : item.completions) { complete(ConsentResult::Denied); }
        }
        m_save(ToJson());
    }

    std::wstring ConsentStore::ToJson() const { return Encode(m_approved); }

    _Use_decl_annotations_
    void ConsentStore::Load(std::wstring_view json)
    {
        if (m_enabled || !m_waiting.empty()) { throw std::logic_error("Load MCP approvals before enabling access."); }
        m_approved.clear();
        ++m_revision;
        if (json.empty()) { return; }
        if (!wire::FitsJson(json, 1024 * 1024)) { throw std::invalid_argument("MCP approval storage exceeds JSON limits."); }
        auto const root = JsonObject::Parse(winrt::hstring{ json });
        if (root.GetNamedNumber(L"format") != 1) { throw std::invalid_argument("Unsupported MCP approval format."); }
        auto const clients = root.GetNamedArray(L"clients");
        if (clients.Size() > MaximumClients) { throw std::invalid_argument("Too many MCP approvals."); }
        std::vector<ClientIdentity> loaded;
        for (auto const& value : clients)
        {
            auto const object = value.GetObject();
            ClientIdentity client{ std::wstring{ object.GetNamedString(L"name") }, std::wstring{ object.GetNamedString(L"version") },
                std::wstring{ object.GetNamedString(L"bridgeIdentity") } };
            if (!Valid(client) || std::find(loaded.begin(), loaded.end(), client) != loaded.end())
            {
                throw std::invalid_argument("Invalid or duplicate MCP approval.");
            }
            loaded.push_back(std::move(client));
        }
        m_approved = std::move(loaded);
    }
}
