// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include <algorithm>
#include <format>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "MidiCiPropertyBody.h"
#include "Deflate.h"

namespace json = ::winrt::Windows::Data::Json;

namespace midiapp::ci
{
    _Use_decl_annotations_
    std::vector<uint8_t> EncodeMcoded7(std::span<uint8_t const> data)
    {
        std::vector<uint8_t> output{};
        output.reserve(data.size() + data.size() / 7 + 1);

        for (size_t start = 0; start < data.size(); start += 7)
        {
            auto const count = std::min<size_t>(7, data.size() - start);
            uint8_t highBits{ 0 };

            for (size_t i = 0; i < count; i++)
            {
                if (data[start + i] & 0x80)
                {
                    highBits |= static_cast<uint8_t>(0x40 >> i);
                }
            }

            output.push_back(highBits);

            for (size_t i = 0; i < count; i++)
            {
                output.push_back(data[start + i] & 0x7F);
            }
        }

        return output;
    }

    _Use_decl_annotations_
    bool DecodeMcoded7(std::span<uint8_t const> data, std::vector<uint8_t>& output)
    {
        output.clear();
        output.reserve(data.size());

        bool ok{ true };

        for (size_t start = 0; start < data.size(); start += 8)
        {
            auto const highBits = data[start];
            auto const count = std::min<size_t>(7, data.size() - start - 1);

            if (highBits & 0x80)
            {
                ok = false;
            }

            for (size_t i = 0; i < count; i++)
            {
                auto const low = data[start + 1 + i];

                if (low & 0x80)
                {
                    ok = false;
                }

                output.push_back(static_cast<uint8_t>((low & 0x7F) | ((highBits & (0x40 >> i)) ? 0x80 : 0x00)));
            }
        }

        return ok;
    }

    _Use_decl_annotations_
    PropertyBodyEncoding EncodingFromHeader(json::JsonObject const& header) noexcept
    {
        try
        {
            if (header == nullptr)
            {
                return PropertyBodyEncoding::Ascii;
            }

            auto const value = header.TryLookup(L"mutualEncoding");

            if (value == nullptr || value.ValueType() != json::JsonValueType::String)
            {
                return PropertyBodyEncoding::Ascii;
            }

            auto const name = value.GetString();

            // the spec's own examples spell it both Mcoded7 and MCoded7
            if (_wcsicmp(name.c_str(), L"ASCII") == 0) return PropertyBodyEncoding::Ascii;
            if (_wcsicmp(name.c_str(), L"Mcoded7") == 0) return PropertyBodyEncoding::Mcoded7;
            if (_wcsicmp(name.c_str(), L"zlib+Mcoded7") == 0) return PropertyBodyEncoding::ZlibMcoded7;

            return PropertyBodyEncoding::Other;
        }
        catch (...)
        {
        }

        return PropertyBodyEncoding::Other;
    }

    _Use_decl_annotations_
    bool DecodeZlib(std::span<uint8_t const> data, std::vector<uint8_t>& output) noexcept
    {
        output.clear();

        // two header bytes and four check bytes around at least one byte of deflate data
        if (data.size() < 7)
        {
            return false;
        }

        auto const method = data[0];
        auto const flags = data[1];

        // deflate with a window of at most 32 KB, a header check that holds, and no preset dictionary
        if ((method & 0x0F) != 8 || (method >> 4) > 7 || ((static_cast<uint32_t>(method) << 8) | flags) % 31 != 0 || (flags & 0x20) != 0)
        {
            return false;
        }

        if (!::midiapp::InflateUpTo(data.data() + 2, data.size() - 6, MaximumZlibBodySize, output))
        {
            return false;
        }

        // Adler-32 of what came out, stored high byte first
        uint32_t a{ 1 };
        uint32_t b{ 0 };

        for (auto const value : output)
        {
            a = (a + value) % 65521;
            b = (b + a) % 65521;
        }

        auto const tail = data.last(4);
        auto const stored = (static_cast<uint32_t>(tail[0]) << 24) | (static_cast<uint32_t>(tail[1]) << 16) | (static_cast<uint32_t>(tail[2]) << 8) | tail[3];

        if (stored != ((b << 16) | a))
        {
            output.clear();
            return false;
        }

        return true;
    }

    _Use_decl_annotations_
    DecodedPropertyBody DecodePropertyBody(json::JsonObject const& header, std::span<uint8_t const> body) noexcept
    {
        DecodedPropertyBody decoded{};

        try
        {
            decoded.Encoding = EncodingFromHeader(header);

            switch (decoded.Encoding)
            {
            case PropertyBodyEncoding::Mcoded7:
                decoded.Decoded = DecodeMcoded7(body, decoded.Bytes);
                break;

            case PropertyBodyEncoding::ZlibMcoded7:
            {
                // Mcoded7 is the outer layer, so it comes off first
                std::vector<uint8_t> compressed{};
                decoded.Decoded = DecodeMcoded7(body, compressed) && DecodeZlib(compressed, decoded.Bytes);

                if (!decoded.Decoded)
                {
                    decoded.Bytes.assign(body.begin(), body.end());
                }
                break;
            }

            case PropertyBodyEncoding::Ascii:
                decoded.Bytes.assign(body.begin(), body.end());
                break;

            default:
                decoded.Decoded = false;
                decoded.Bytes.assign(body.begin(), body.end());
                break;
            }

            bool isText{ !decoded.Bytes.empty() };

            for (auto const b : decoded.Bytes)
            {
                if (b >= 0x80 || (b < 0x20 && b != '\t' && b != '\r' && b != '\n'))
                {
                    isText = false;
                    break;
                }
            }

            if (isText)
            {
                decoded.Text.assign(decoded.Bytes.begin(), decoded.Bytes.end());

                json::JsonValue parsed{ nullptr };

                if (json::JsonValue::TryParse(decoded.Text, parsed))
                {
                    decoded.Json = parsed;
                }
            }
        }
        catch (...)
        {
        }

        return decoded;
    }

    _Use_decl_annotations_
    std::vector<uint8_t> ToAsciiJson(std::wstring_view text)
    {
        std::vector<uint8_t> output{};
        output.reserve(text.size());

        // wchar_t is UTF-16 here, so a character outside the BMP is already a surrogate pair,
        // which is exactly how JSON escapes it
        for (auto const c : text)
        {
            if (c < 0x80)
            {
                output.push_back(static_cast<uint8_t>(c));
            }
            else
            {
                auto const escaped = std::format("\\u{:04x}", static_cast<uint16_t>(c));
                output.insert(output.end(), escaped.begin(), escaped.end());
            }
        }

        return output;
    }

    _Use_decl_annotations_
    std::wstring PrettyJson(std::wstring_view text)
    {
        std::wstring output{};
        output.reserve(text.size() * 2);

        size_t depth{ 0 };
        bool inString{ false };
        bool escaped{ false };

        // Indenting stops growing past this depth. Real JSON is never that deep, and a device could
        // otherwise send thousands of [ in a header and make the formatted text enormous.
        constexpr size_t MaximumIndentDepth{ 16 };
        constexpr size_t MaximumInlineLength{ 160 };

        auto newLine = [&]()
        {
            output.push_back(L'\n');
            output.append((std::min)(depth, MaximumIndentDepth) * 2, L' ');
        };

        for (size_t i = 0; i < text.size(); i++)
        {
            auto const c = text[i];

            if (inString)
            {
                output.push_back(c);

                if (escaped) escaped = false;
                else if (c == L'\\') escaped = true;
                else if (c == L'"') inString = false;

                continue;
            }

            switch (c)
            {
            case L' ':
            case L'\t':
            case L'\r':
            case L'\n':
                break;

            case L'"':
                inString = true;
                output.push_back(c);
                break;

            case L'{':
            case L'[':
            {
                // A short object or array with nothing nested inside stays on one line, such as
                // "bankPC": [0, 0, 1] or one field of a message. The look-ahead stops at the first
                // nested bracket or past the length limit, so it costs little on hostile input.
                std::wstring compact{ c };
                bool compactString{ false };
                bool compactEscaped{ false };
                bool closed{ false };
                size_t next = i + 1;

                for (; next < text.size() && compact.size() <= MaximumInlineLength; next++)
                {
                    auto const d = text[next];

                    if (compactString)
                    {
                        compact.push_back(d);

                        if (compactEscaped) compactEscaped = false;
                        else if (d == L'\\') compactEscaped = true;
                        else if (d == L'"') compactString = false;

                        continue;
                    }

                    if (d == L' ' || d == L'\t' || d == L'\r' || d == L'\n') continue;
                    if (d == L'{' || d == L'[') break;

                    if (d == L'}' || d == L']')
                    {
                        compact.push_back(d);
                        closed = true;
                        break;
                    }

                    if (d == L'"') compactString = true;

                    if (d == L',') compact.append(L", ");
                    else if (d == L':') compact.append(L": ");
                    else compact.push_back(d);
                }

                if (closed && compact.size() <= MaximumInlineLength)
                {
                    output.append(compact);
                    i = next;
                    break;
                }

                output.push_back(c);
                depth++;
                newLine();
                break;
            }

            case L'}':
            case L']':
                if (depth > 0) depth--;
                newLine();
                output.push_back(c);
                break;

            case L',':
                output.push_back(c);
                newLine();
                break;

            case L':':
                output.append(L": ");
                break;

            default:
                output.push_back(c);
                break;
            }
        }

        return output;
    }
}
