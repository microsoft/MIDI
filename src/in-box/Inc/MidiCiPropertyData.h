// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <stdint.h>
#include <stddef.h>

#include "MidiCiMessage.h"

// Property Exchange data helpers: the Mcoded7 codec, seven bit escaping of text for JSON and for
// acknowledgment messages, resource media defaults and reply status classes. Every function works
// on caller supplied buffers and allocates nothing.

namespace WindowsMidiServicesCapabilityInquiry
{
    // Mcoded7 (M2-103-UM section 6.1.7) sends up to seven bytes behind one byte that holds their
    // high bits. The first byte of the group has its high bit in bit 6, the next in bit 5, and so on.
    inline constexpr size_t Mcoded7GroupByteCount{ 7 };

    // The size of the encoded form of dataByteCount bytes. False if it doesn't fit in a size_t.
    inline bool Mcoded7EncodedByteCount(
        _In_ size_t const dataByteCount,
        _Out_ size_t& encodedByteCount
    ) noexcept
    {
        auto const groupCount = (dataByteCount / Mcoded7GroupByteCount) +
            ((dataByteCount % Mcoded7GroupByteCount) != 0 ? 1 : 0);

        if (dataByteCount > SIZE_MAX - groupCount)
        {
            encodedByteCount = 0;
            return false;
        }

        encodedByteCount = dataByteCount + groupCount;
        return true;
    }

    // Writes nothing and returns false if the output doesn't fit. Empty input is valid.
    inline bool EncodeMcoded7(
        _In_reads_opt_(dataByteCount) uint8_t const* const data,
        _In_ size_t const dataByteCount,
        _Out_writes_to_opt_(capacity, encodedByteCount) uint8_t* const encoded,
        _In_ size_t const capacity,
        _Out_ size_t& encodedByteCount
    ) noexcept
    {
        encodedByteCount = 0;

        size_t required{ 0 };

        if (!Mcoded7EncodedByteCount(dataByteCount, required))
        {
            return false;
        }

        if (required == 0)
        {
            return true;
        }

        if (data == nullptr || encoded == nullptr || capacity < required)
        {
            return false;
        }

        size_t written{ 0 };
        size_t prefixIndex{ 0 };

        // Capacity was checked above, so the checks in this loop never fail. They let static
        // analysis see that every access is in range.
        for (size_t i = 0; i < dataByteCount; i++)
        {
            auto const position = i % Mcoded7GroupByteCount;

            if (position == 0)
            {
                if (written >= capacity)
                {
                    return false;
                }

                prefixIndex = written;
                encoded[written++] = 0;
            }

            if (written >= capacity || prefixIndex >= written)
            {
                return false;
            }

            auto const value = data[i];

            if ((value & 0x80) != 0)
            {
                encoded[prefixIndex] = static_cast<uint8_t>(encoded[prefixIndex] | (0x40 >> position));
            }

            encoded[written++] = static_cast<uint8_t>(value & 0x7F);
        }
        encodedByteCount = written;
        return true;
    }

    // The decoded form is never larger than the encoded form, so a buffer of encodedByteCount bytes
    // is always enough. Refuses an encoded byte with its high bit set, a prefix with no data after
    // it, and a short final group whose unused prefix bits aren't zero. On failure nothing decoded
    // is reported, so a caller never uses part of a bad payload.
    inline bool DecodeMcoded7(
        _In_reads_opt_(encodedByteCount) uint8_t const* const encoded,
        _In_ size_t const encodedByteCount,
        _Out_writes_to_opt_(capacity, dataByteCount) uint8_t* const data,
        _In_ size_t const capacity,
        _Out_ size_t& dataByteCount
    ) noexcept
    {
        dataByteCount = 0;

        if (encodedByteCount == 0)
        {
            return true;
        }

        if (encoded == nullptr || data == nullptr)
        {
            return false;
        }

        size_t offset{ 0 };
        size_t written{ 0 };

        while (offset < encodedByteCount)
        {
            auto const highBits = encoded[offset++];

            if ((highBits & 0x80) != 0)
            {
                return false;
            }

            auto const remaining = encodedByteCount - offset;
            auto const count = remaining < Mcoded7GroupByteCount ? remaining : Mcoded7GroupByteCount;

            if (count == 0)
            {
                return false;
            }

            auto const unusedBits = static_cast<uint8_t>((1u << (Mcoded7GroupByteCount - count)) - 1);

            if ((highBits & unusedBits) != 0)
            {
                return false;
            }

            if (capacity - written < count)
            {
                return false;
            }

            for (size_t i = 0; i < count && offset < encodedByteCount && written < capacity; i++)
            {
                auto const value = encoded[offset++];

                if ((value & 0x80) != 0)
                {
                    return false;
                }

                auto const highBit = ((highBits & (0x40 >> i)) != 0) ? static_cast<uint8_t>(0x80) : static_cast<uint8_t>(0);

                data[written++] = static_cast<uint8_t>(value | highBit);
            }
        }

        dataByteCount = written;
        return true;
    }

    namespace Details
    {
        inline void WriteUtf16Escape(
            _Out_writes_(6) char* const destination,
            _In_ char16_t const value
        ) noexcept
        {
            static constexpr char digits[] = "0123456789ABCDEF";

            destination[0] = '\\';
            destination[1] = 'u';
            destination[2] = digits[(value >> 12) & 0x0F];
            destination[3] = digits[(value >> 8) & 0x0F];
            destination[4] = digits[(value >> 4) & 0x0F];
            destination[5] = digits[value & 0x0F];
        }

        inline bool IsHighSurrogate(_In_ char16_t const value) noexcept
        {
            return value >= 0xD800 && value <= 0xDBFF;
        }

        inline bool IsLowSurrogate(_In_ char16_t const value) noexcept
        {
            return value >= 0xDC00 && value <= 0xDFFF;
        }

        inline int HexDigitValue(_In_ char const value) noexcept
        {
            if (value >= '0' && value <= '9') { return value - '0'; }
            if (value >= 'a' && value <= 'f') { return value - 'a' + 10; }
            if (value >= 'A' && value <= 'F') { return value - 'A' + 10; }

            return -1;
        }
    }

    // Converts JSON text that is already valid JSON in UTF-16, such as the output of a JSON
    // serializer, to the seven bit form Property Exchange carries (M2-103-UM section 7.6). Every
    // code unit outside seven bit ASCII becomes a "\u" escape, so a supplementary character becomes
    // both halves of its surrogate pair. Other characters are copied as they are.
    //
    // With a null buffer, nothing is written and length reports the size needed. Returns false and
    // writes nothing if the result doesn't fit.
    inline bool EscapeJsonTextToSevenBit(
        _In_reads_opt_(textLength) char16_t const* const text,
        _In_ size_t const textLength,
        _Out_writes_opt_(capacity) char* const buffer,
        _In_ size_t const capacity,
        _Out_ size_t& length
    ) noexcept
    {
        length = 0;

        if (text == nullptr && textLength > 0)
        {
            return false;
        }

        size_t required{ 0 };

        for (size_t i = 0; i < textLength; i++)
        {
            auto const add = text[i] < 0x80 ? static_cast<size_t>(1) : static_cast<size_t>(6);

            if (required > SIZE_MAX - add)
            {
                return false;
            }

            required += add;
        }

        if (buffer == nullptr)
        {
            length = required;
            return true;
        }

        if (capacity < required)
        {
            return false;
        }

        size_t written{ 0 };

        for (size_t i = 0; i < textLength; i++)
        {
            if (text[i] < 0x80)
            {
                buffer[written++] = static_cast<char>(text[i]);
            }
            else
            {
                Details::WriteUtf16Escape(buffer + written, text[i]);
                written += 6;
            }
        }

        length = written;
        return true;
    }

    // How many bytes text takes as a JSON string value in a Property Exchange header, without the
    // surrounding quotes: JSON string escaping first (quote, backslash and control characters, as
    // Windows.Data.Json writes them), then every code unit outside seven bit ASCII as a six byte
    // "\u" escape (M2-103-UM section 7.6). Returns false if the count doesn't fit in a size_t.
    inline bool JsonStringSevenBitByteCount(
        _In_reads_opt_(textLength) char16_t const* const text,
        _In_ size_t const textLength,
        _Out_ size_t& count
    ) noexcept
    {
        count = 0;

        if (text == nullptr && textLength > 0)
        {
            return false;
        }

        size_t required{ 0 };

        for (size_t i = 0; i < textLength; i++)
        {
            auto const value = text[i];
            size_t add{ 1 };

            if (value == u'"' || value == u'\\' ||
                value == u'\b' || value == u'\f' || value == u'\n' || value == u'\r' || value == u'\t')
            {
                add = 2;
            }
            else if (value < 0x20 || value >= 0x80)
            {
                add = 6;
            }

            if (required > SIZE_MAX - add)
            {
                return false;
            }

            required += add;
        }

        count = required;
        return true;
    }

    // The message text of an ACK or NAK (M2-101-UM section 5.10.4). A backslash is escaped as in
    // JSON, characters outside seven bit ASCII become UTF-16 "\u" escapes, and control characters
    // other than line feed are left out. Stops before the first character that won't fit in
    // maximumByteCount, so an escape or a surrogate pair is never split. Returns how many bytes
    // were written, and never fails.
    inline size_t EscapeAcknowledgmentMessageText(
        _In_reads_opt_(textLength) char16_t const* const text,
        _In_ size_t const textLength,
        _Out_writes_opt_(maximumByteCount) char* const buffer,
        _In_ size_t const maximumByteCount
    ) noexcept
    {
        if (text == nullptr || buffer == nullptr)
        {
            return 0;
        }

        size_t written{ 0 };
        size_t i{ 0 };

        while (i < textLength)
        {
            auto const value = text[i];

            if (value < 0x20 && value != 0x0A)
            {
                i++;
                continue;
            }

            if (value == '\\')
            {
                if (maximumByteCount - written < 2)
                {
                    break;
                }

                buffer[written++] = '\\';
                buffer[written++] = '\\';
                i++;
                continue;
            }

            if (value < 0x80)
            {
                if (maximumByteCount - written < 1)
                {
                    break;
                }

                buffer[written++] = static_cast<char>(value);
                i++;
                continue;
            }

            if (Details::IsHighSurrogate(value) && i + 1 < textLength && Details::IsLowSurrogate(text[i + 1]))
            {
                if (maximumByteCount - written < 12)
                {
                    break;
                }

                Details::WriteUtf16Escape(buffer + written, value);
                Details::WriteUtf16Escape(buffer + written + 6, text[i + 1]);
                written += 12;
                i += 2;
                continue;
            }

            if (maximumByteCount - written < 6)
            {
                break;
            }

            Details::WriteUtf16Escape(buffer + written, value);
            written += 6;
            i++;
        }

        return written;
    }

    // How many bytes of message text an ACK or NAK can carry and still fit, F0 and F7 included,
    // in a receiver's declared maximum system exclusive size.
    inline size_t AcknowledgmentMessageTextByteLimit(_In_ size_t const maximumSysExMessageSize) noexcept
    {
        auto const overhead = AcknowledgmentFixedByteCount + 2;

        if (maximumSysExMessageSize <= overhead)
        {
            return 0;
        }

        auto const available = maximumSysExMessageSize - overhead;

        return available > 0x3FFF ? static_cast<size_t>(0x3FFF) : available;
    }

    // Reads the message text of an ACK or NAK back to UTF-16. Undoes "\u" escapes in either case
    // and the JSON escapes \\ \/ \" \n \t \r \b \f. A malformed escape is kept as it arrived, a
    // byte with the high bit set becomes U+FFFD, and control characters other than line feed are
    // left out. The output is never longer than the input, so a buffer of byteCount code units is
    // always enough. Returns how many code units were written.
    inline size_t DecodeAcknowledgmentMessageText(
        _In_reads_opt_(byteCount) uint8_t const* const bytes,
        _In_ size_t const byteCount,
        _Out_writes_opt_(capacity) char16_t* const text,
        _In_ size_t const capacity
    ) noexcept
    {
        if (bytes == nullptr || text == nullptr)
        {
            return 0;
        }

        size_t written{ 0 };
        size_t i{ 0 };

        auto const append = [&](char16_t const value) noexcept
        {
            if (value < 0x20 && value != 0x0A)
            {
                return;
            }

            if (written < capacity)
            {
                text[written++] = value;
            }
        };

        while (i < byteCount)
        {
            auto const value = bytes[i];

            if (value >= 0x80)
            {
                append(static_cast<char16_t>(0xFFFD));
                i++;
                continue;
            }

            if (value != '\\' || i + 1 >= byteCount)
            {
                append(static_cast<char16_t>(value));
                i++;
                continue;
            }

            auto const next = static_cast<char>(bytes[i + 1]);

            if (next == 'u')
            {
                if (i + 5 < byteCount)
                {
                    int code{ 0 };
                    bool valid{ true };

                    for (size_t d = 2; d < 6; d++)
                    {
                        auto const digit = Details::HexDigitValue(static_cast<char>(bytes[i + d]));

                        if (digit < 0)
                        {
                            valid = false;
                            break;
                        }

                        code = (code << 4) | digit;
                    }

                    if (valid)
                    {
                        append(static_cast<char16_t>(code));
                        i += 6;
                        continue;
                    }
                }

                append(static_cast<char16_t>(value));
                i++;
                continue;
            }

            char16_t replacement{ 0 };

            switch (next)
            {
            case '\\': replacement = u'\\'; break;
            case '/': replacement = u'/'; break;
            case '"': replacement = u'"'; break;
            case 'n': replacement = u'\n'; break;
            case 't': replacement = u'\t'; break;
            case 'r': replacement = u'\r'; break;
            case 'b': replacement = u'\b'; break;
            case 'f': replacement = u'\f'; break;
            default: break;
            }

            if (replacement == 0)
            {
                append(static_cast<char16_t>(value));
                i++;
                continue;
            }

            append(replacement);
            i += 2;
        }

        return written;
    }

    // How a resource's data travels when a ResourceList entry or a reply header says nothing
    // (M2-103-UM sections 7.5 and 14). The State resource is the exception: M2-111-UM section 3.4
    // makes it binary.
    struct ResourceMediaDefaults
    {
        char const* MediaType{ "application/json" };
        char const* Encoding{ "ASCII" };
    };

    inline ResourceMediaDefaults ResourceMediaDefaultsFor(_In_opt_z_ char const* const resource) noexcept
    {
        static constexpr char state[] = "State";

        if (resource != nullptr)
        {
            size_t i = 0;

            while (state[i] != '\0' && state[i] == resource[i])
            {
                i++;
            }

            if (state[i] == '\0' && resource[i] == '\0')
            {
                return ResourceMediaDefaults{ "application/octet-stream", "Mcoded7" };
            }
        }

        return ResourceMediaDefaults{};
    }

    // The reply status codes M2-103-UM Table 15 defines.
    inline bool IsDefinedPropertyExchangeReplyStatus(_In_ int64_t const status) noexcept
    {
        switch (status)
        {
        case 200: case 201:
        case 341: case 342: case 343:
        case 400: case 403: case 404: case 405: case 406: case 407: case 413: case 415: case 445:
        case 500:
            return true;
        default:
            return false;
        }
    }

    // A defined status in the 200 range. 201 means a Set was accepted, not that it was applied.
    inline bool IsSuccessfulPropertyExchangeReplyStatus(_In_ int64_t const status) noexcept
    {
        return IsDefinedPropertyExchangeReplyStatus(status) && status >= 200 && status <= 299;
    }

    // Media types are case-insensitive (RFC 6838 section 4.2), so "Application/JSON" is
    // "application/json".
    inline bool MediaTypesMatch(
        _In_reads_(firstLength) wchar_t const* const first,
        _In_ size_t const firstLength,
        _In_reads_(secondLength) wchar_t const* const second,
        _In_ size_t const secondLength
    ) noexcept
    {
        if (firstLength != secondLength || (firstLength > 0 && (first == nullptr || second == nullptr)))
        {
            return false;
        }

        for (size_t i = 0; i < firstLength; i++)
        {
            auto a = first[i];
            auto b = second[i];

            if (a >= L'A' && a <= L'Z') { a = static_cast<wchar_t>(a - L'A' + L'a'); }
            if (b >= L'A' && b <= L'Z') { b = static_cast<wchar_t>(b - L'A' + L'a'); }

            if (a != b)
            {
                return false;
            }
        }

        return true;
    }

    // One reference token of a JSON Pointer (RFC 6901 section 4), with ~1 turned back into / and
    // ~0 into ~. False for any other use of ~, or if the result doesn't fit. A decoded token is
    // never longer than the encoded one.
    inline bool DecodeJsonPointerToken(
        _In_reads_(length) wchar_t const* const token,
        _In_ size_t const length,
        _Out_writes_to_(capacity, *written) wchar_t* const decoded,
        _In_ size_t const capacity,
        _Out_ size_t* const written
    ) noexcept
    {
        if (written == nullptr)
        {
            return false;
        }

        *written = 0;

        if ((length > 0 && token == nullptr) || decoded == nullptr)
        {
            return false;
        }

        size_t count{ 0 };

        for (size_t i = 0; i < length; i++)
        {
            auto value = token[i];

            if (value == L'~')
            {
                if (i + 1 >= length)
                {
                    return false;
                }

                auto const next = token[++i];

                if (next == L'0')
                {
                    value = L'~';
                }
                else if (next == L'1')
                {
                    value = L'/';
                }
                else
                {
                    return false;
                }
            }

            if (count >= capacity)
            {
                return false;
            }

            decoded[count++] = value;
        }

        *written = count;
        return true;
    }

    // A decoded JSON Pointer token used as an array index: decimal digits with no leading zero
    // (RFC 6901 section 4). "-" names the element after the last one, which a Set can't change.
    inline bool TryParseJsonPointerArrayIndex(
        _In_reads_(length) wchar_t const* const token,
        _In_ size_t const length,
        _Out_ uint32_t* const index
    ) noexcept
    {
        if (index == nullptr)
        {
            return false;
        }

        *index = 0;

        if (token == nullptr || length == 0 || length > 9 || (length > 1 && token[0] == L'0'))
        {
            return false;
        }

        uint32_t value{ 0 };

        for (size_t i = 0; i < length; i++)
        {
            if (token[i] < L'0' || token[i] > L'9')
            {
                return false;
            }

            value = value * 10 + static_cast<uint32_t>(token[i] - L'0');
        }

        *index = value;
        return true;
    }
}
