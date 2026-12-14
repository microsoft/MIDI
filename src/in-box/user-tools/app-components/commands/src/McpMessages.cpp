// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "McpMessages.h"
#include "CommandRegistry.h"

namespace commandkit::mcp::wire
{
    _Use_decl_annotations_
    bool FitsJson(std::wstring_view text, size_t maximumLength) noexcept
    {
        if (text.size() > maximumLength) { return false; }
        size_t depth{};
        bool quoted{}, escaped{};
        for (auto const c : text)
        {
            if (quoted)
            {
                if (escaped) { escaped = false; }
                else if (c == L'\\') { escaped = true; }
                else if (c == L'"') { quoted = false; }
            }
            else if (c == L'"') { quoted = true; }
            else if (c == L'{' || c == L'[') { if (++depth > 32) { return false; } }
            else if (c == L'}' || c == L']') { if (depth == 0) { return false; } --depth; }
        }
        return depth == 0 && !quoted;
    }

    _Use_decl_annotations_
    bool Text(JsonObject const& object, std::wstring_view key, std::wstring& value)
    {
        auto const item = object ? object.GetNamedValue(winrt::hstring{ key }, nullptr) : nullptr;
        if (!item || item.ValueType() != JsonValueType::String) { return false; }
        value = item.GetString();
        return true;
    }

    _Use_decl_annotations_
    JsonObject Object(JsonObject const& object, std::wstring_view key)
    {
        auto const item = object ? object.GetNamedValue(winrt::hstring{ key }, nullptr) : nullptr;
        return item && item.ValueType() == JsonValueType::Object ? item.GetObject() : nullptr;
    }

    _Use_decl_annotations_
    bool Identity(JsonObject const& object, std::wstring const& bridge, ClientIdentity& client)
    {
        client = {};
        client.bridgeIdentity = bridge;
        return Text(object, L"name", client.name) && Text(object, L"version", client.version) &&
            !client.name.empty() && !client.version.empty() && client.name.size() <= 1024 && client.version.size() <= 1024;
    }

    _Use_decl_annotations_
    bool Read(std::wstring_view text, Message& message, int& error)
    {
        message = {};
        error = -32700;
        JsonValue value{ nullptr };
        if (!FitsJson(text) || !JsonValue::TryParse(winrt::hstring{ text }, value)) { return false; }
        error = -32600;
        if (value.ValueType() != JsonValueType::Object) { return false; }
        auto const root = value.GetObject();
        auto const id = root.GetNamedValue(L"id", nullptr);
        if (id)
        {
            if (id.ValueType() == JsonValueType::String)
            {
                if (id.GetString().size() > 1024) { return false; }
            }
            else if (id.ValueType() == JsonValueType::Number)
            {
                auto const number = id.GetNumber();
                if (!std::isfinite(number) || std::floor(number) != number || std::abs(number) > 9007199254740991.0) { return false; }
            }
            else { return false; }
            message.id = id;
            message.key = id.Stringify();
        }
        std::wstring version;
        if (!Text(root, L"jsonrpc", version) || version != L"2.0" ||
            !Text(root, L"method", message.method) || message.method.empty() || message.method.size() > 128 ||
            root.HasKey(L"result") || root.HasKey(L"error")) { return false; }
        error = -32602;
        message.params = root.HasKey(L"params") ? Object(root, L"params") : JsonObject{};
        if (!message.params) { return false; }
        message.meta = Object(message.params, L"_meta");
        if (message.params.HasKey(L"_meta") && !message.meta) { return false; }
        message.modern = message.meta && message.meta.HasKey(L"io.modelcontextprotocol/protocolVersion");
        return true;
    }

    _Use_decl_annotations_
    std::wstring Error(IJsonValue const& id, int code, std::wstring_view message, JsonObject const& data)
    {
        JsonObject error;
        error.Insert(L"code", JsonValue::CreateNumberValue(code));
        error.Insert(L"message", JsonValue::CreateStringValue(winrt::hstring{ message }));
        if (data) { error.Insert(L"data", data); }
        JsonObject root;
        root.Insert(L"jsonrpc", JsonValue::CreateStringValue(L"2.0"));
        root.Insert(L"id", id ? id : JsonValue::CreateNullValue());
        root.Insert(L"error", error);
        return std::wstring{ root.Stringify() };
    }

    namespace
    {
        JsonObject Server(_In_ ServerOptions const& options)
        {
            JsonObject info;
            info.Insert(L"name", JsonValue::CreateStringValue(options.name));
            info.Insert(L"version", JsonValue::CreateStringValue(options.version));
            return info;
        }

        JsonObject Capabilities()
        {
            JsonObject caps;
            caps.Insert(L"tools", JsonObject{});
            return caps;
        }
    }

    _Use_decl_annotations_
    std::wstring Result(Message const& request, JsonObject result, ServerOptions const& options)
    {
        if (request.modern)
        {
            result.Insert(L"resultType", JsonValue::CreateStringValue(L"complete"));
            auto meta = Object(result, L"_meta");
            if (!meta) { meta = JsonObject{}; }
            meta.Insert(L"io.modelcontextprotocol/serverInfo", Server(options));
            result.Insert(L"_meta", meta);
        }
        JsonObject root;
        root.Insert(L"jsonrpc", JsonValue::CreateStringValue(L"2.0"));
        root.Insert(L"id", request.id);
        root.Insert(L"result", result);
        return std::wstring{ root.Stringify() };
    }

    _Use_decl_annotations_
    JsonObject Discovery(ServerOptions const& options)
    {
        JsonObject result;
        JsonArray versions;
        versions.Append(JsonValue::CreateStringValue(ModernVersion));
        versions.Append(JsonValue::CreateStringValue(LegacyVersion));
        result.Insert(L"supportedVersions", versions);
        result.Insert(L"capabilities", Capabilities());
        JsonObject meta;
        meta.Insert(L"io.modelcontextprotocol/serverInfo", Server(options));
        result.Insert(L"_meta", meta);
        return result;
    }

    _Use_decl_annotations_
    JsonObject Initialization(ServerOptions const& options)
    {
        JsonObject result;
        result.Insert(L"protocolVersion", JsonValue::CreateStringValue(LegacyVersion));
        result.Insert(L"capabilities", Capabilities());
        result.Insert(L"serverInfo", Server(options));
        return result;
    }

    _Use_decl_annotations_
    bool Call(Message const& message, std::wstring const& target, Request& request, RequestError& error)
    {
        std::wstring name;
        if (!Text(message.params, L"name", name)) { return false; }
        auto const args = message.params.HasKey(L"arguments") ? Object(message.params, L"arguments") : JsonObject{};
        if (!args) { return false; }
        JsonObject step;
        step.Insert(L"command", JsonValue::CreateStringValue(name));
        step.Insert(L"args", args);
        JsonArray steps;
        steps.Append(step);
        JsonObject value;
        value.Insert(L"format", JsonValue::CreateNumberValue(RequestFormat));
        value.Insert(L"target", JsonValue::CreateStringValue(target));
        value.Insert(L"steps", steps);
        return ParseRequest(value.Stringify(), RequestLimits{}, request, error);
    }
}

namespace commandkit::mcp
{
    _Use_decl_annotations_
    std::wstring ToolsToJson(CommandRegistry const& registry, RequestPolicy const& policy, std::wstring const& target, bool modern)
    {
        using namespace wire;
        auto const catalog = JsonObject::Parse(CatalogToJson(registry, policy, target));
        JsonArray tools;
        for (auto const& value : catalog.GetNamedArray(L"commands"))
        {
            auto const command = value.GetObject();
            JsonObject tool;
            tool.Insert(L"name", command.GetNamedValue(L"id"));
            tool.Insert(L"title", command.GetNamedValue(L"name"));
            tool.Insert(L"description", command.GetNamedValue(L"description", command.GetNamedValue(L"name")));
            tool.Insert(L"inputSchema", command.GetNamedObject(L"arguments"));
            tools.Append(tool);
        }
        JsonObject result;
        result.Insert(L"tools", tools);
        JsonObject meta;
        meta.Insert(TargetMetadata, JsonValue::CreateStringValue(target));
        result.Insert(L"_meta", meta);
        if (modern) { result.Insert(L"resultType", JsonValue::CreateStringValue(L"complete")); }
        return std::wstring{ result.Stringify() };
    }

    _Use_decl_annotations_
    bool LineBuffer::Feed(std::string_view bytes, std::vector<std::string>& lines)
    {
        lines.clear();
        if (m_failed) { return false; }
        for (auto const c : bytes)
        {
            if (c == '\0' || (c != '\n' && m_pending.size() == MaximumMessageBytes))
            {
                m_failed = true;
                lines.clear();
                return false;
            }
            if (c != '\n') { m_pending.push_back(c); continue; }
            if (!m_pending.empty() && m_pending.back() == '\r') { m_pending.pop_back(); }
            if (m_pending.empty() || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, m_pending.data(),
                static_cast<int>(m_pending.size()), nullptr, 0) == 0)
            {
                m_failed = true;
                lines.clear();
                return false;
            }
            lines.push_back(std::exchange(m_pending, {}));
        }
        return true;
    }
}
