// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "McpProtocol.h"
#include <winrt/Windows.Data.Json.h>

namespace commandkit::mcp::wire
{
    using winrt::Windows::Data::Json::IJsonValue;
    using winrt::Windows::Data::Json::JsonArray;
    using winrt::Windows::Data::Json::JsonObject;
    using winrt::Windows::Data::Json::JsonValue;
    using winrt::Windows::Data::Json::JsonValueType;

    struct Message
    {
        IJsonValue id{ nullptr };
        std::wstring key;
        std::wstring method;
        JsonObject params{ nullptr };
        JsonObject meta{ nullptr };
        ClientIdentity client;
        bool modern{};
    };

    bool Read(_In_ std::wstring_view text, _Out_ Message& message, _Out_ int& error);
    bool Text(_In_ JsonObject const& object, _In_ std::wstring_view key, _Out_ std::wstring& value);
    JsonObject Object(_In_ JsonObject const& object, _In_ std::wstring_view key);
    bool Identity(_In_ JsonObject const& object, _In_ std::wstring const& bridge, _Out_ ClientIdentity& client);
    std::wstring Error(_In_opt_ IJsonValue const& id, _In_ int code, _In_ std::wstring_view message,
        _In_opt_ JsonObject const& data = nullptr);
    std::wstring Result(_In_ Message const& request, _In_ JsonObject result, _In_ ServerOptions const& options);
    JsonObject Discovery(_In_ ServerOptions const& options);
    JsonObject Initialization(_In_ ServerOptions const& options);
    bool Call(_In_ Message const& message, _In_ std::wstring const& target, _Out_ Request& request, _Out_ RequestError& error);
    bool FitsJson(_In_ std::wstring_view text, _In_ size_t maximumLength = MaximumMessageBytes) noexcept;
}
