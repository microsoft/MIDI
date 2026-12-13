// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Small helpers for QuickJS-ng values, shared by the engine's own files. Internal.

#include <sal.h>

#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

#include <quickjs.h>

namespace midiscript::js
{
    // A JavaScript number that isn't NaN. Anything else, including NaN, is false.
    inline bool NumberOf(_In_ JSValueConst value, _Out_ double& number) noexcept
    {
        int const tag = JS_VALUE_GET_TAG(value);

        if (tag == JS_TAG_INT)
        {
            number = static_cast<double>(JS_VALUE_GET_INT(value));
            return true;
        }

        if (JS_TAG_IS_FLOAT64(tag))
        {
            number = JS_VALUE_GET_FLOAT64(value);
            return !std::isnan(number);
        }

        number = 0;
        return false;
    }

    // An argument as a number, or NaN when it's missing or isn't one.
    inline double ArgumentNumber(_In_ int argc, _In_reads_(argc) JSValueConst const* argv, _In_ int index) noexcept
    {
        double number{ 0 };

        if (index < argc && NumberOf(argv[index], number))
        {
            return number;
        }

        return std::nan("");
    }

    // Whole numbers that fit go in as integers, which QuickJS handles faster.
    inline JSValue Number(_In_ JSContext* ctx, _In_ double value) noexcept
    {
        if (value >= -2147483648.0 && value <= 2147483647.0 && std::trunc(value) == value && !(value == 0 && std::signbit(value)))
        {
            return JS_NewInt32(ctx, static_cast<int32_t>(value));
        }

        return JS_NewFloat64(ctx, value);
    }

    inline JSValue NumberOrUndefined(_In_ JSContext* ctx, _In_ std::optional<double> const& value) noexcept
    {
        return value.has_value() ? Number(ctx, *value) : JS_UNDEFINED;
    }

    // Clears the exception QuickJS left pending, when the engine handles the failure itself.
    inline void ClearException(_In_ JSContext* ctx) noexcept
    {
        JS_FreeValue(ctx, JS_GetException(ctx));
    }

    // A value's or an atom's text, in UTF-8, freed when this goes away. Empty and false when
    // QuickJS couldn't make it; the exception it threw is still pending.
    class CString
    {
    public:
        CString(_In_ JSContext* ctx, _In_ JSValueConst value) noexcept :
            m_ctx{ ctx },
            m_text{ JS_ToCStringLen(ctx, &m_length, value) }
        {
        }

        CString(_In_ JSContext* ctx, _In_ JSAtom atom) noexcept :
            m_ctx{ ctx },
            m_text{ JS_AtomToCStringLen(ctx, &m_length, atom) }
        {
        }

        ~CString()
        {
            if (m_text != nullptr)
            {
                JS_FreeCString(m_ctx, m_text);
            }
        }

        CString(CString const&) = delete;
        CString& operator=(CString const&) = delete;

        explicit operator bool() const noexcept { return m_text != nullptr; }

        std::string_view View() const noexcept
        {
            return m_text != nullptr ? std::string_view{ m_text, m_length } : std::string_view{};
        }

    private:
        JSContext* m_ctx;
        size_t m_length{ 0 };
        char const* m_text;
    };
}
