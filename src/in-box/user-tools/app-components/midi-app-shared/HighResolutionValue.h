// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <windows.h>

// windows.h can define GetObject as a macro, which breaks Json GetObject() in
// files that include C++/WinRT before this header.
#ifdef GetObject
#undef GetObject
#endif

#include <sal.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>

namespace midiapp
{
    // The numbers are the registry values, so they never change meaning.
    enum class ValueDisplayScale : int32_t
    {
        SevenBit = 0,   // 0-127
        Percent = 1,    // 0-100
        Raw = 2,        // the count that was sent, as a whole number
    };

    inline constexpr ValueDisplayScale DefaultValueDisplayScale{ ValueDisplayScale::Percent };
    inline constexpr int32_t DefaultDecimalPlaces{ 2 };
    inline constexpr int32_t MaximumDecimalPlaces{ 4 };

    // A MIDI 1.0 value has 128 steps. It is always a whole number from 0 to 127, whichever scale
    // is chosen, because nothing exists between two steps.
    inline constexpr uint32_t SevenBitMaximum{ 127 };

    using HighResolutionValueFormatter = std::wstring (*)(_In_ uint32_t raw, _In_ uint32_t maximum);

    namespace valuenumbers
    {
        struct Layout
        {
            std::wstring Decimal{ L"." };
            std::wstring Thousand{ L"," };
            UINT Grouping{ 3 };
            UINT LeadingZero{ 1 };
            UINT NegativeOrder{ 1 };
        };

        inline std::wstring LocaleText(_In_opt_z_ wchar_t const* localeName, _In_ LCTYPE type, _In_ std::wstring_view fallback)
        {
            wchar_t buffer[16]{};

            if (::GetLocaleInfoEx(localeName, type, buffer, ARRAYSIZE(buffer)) > 0)
            {
                return buffer;
            }

            return std::wstring{ fallback };
        }

        inline UINT LocaleNumber(_In_opt_z_ wchar_t const* localeName, _In_ LCTYPE type, _In_ UINT fallback)
        {
            UINT number{};

            if (::GetLocaleInfoEx(localeName, type | LOCALE_RETURN_NUMBER, reinterpret_cast<LPWSTR>(&number), sizeof(number) / sizeof(wchar_t)) > 0)
            {
                return number;
            }

            return fallback;
        }

        // "3;0" is groups of three and "3;2;0" is three then twos. NUMBERFMT wants those as 3
        // and 32. A list that doesn't end in 0 doesn't repeat its last group, which NUMBERFMT
        // writes as a trailing 0.
        inline UINT GroupingFromText(_In_ std::wstring_view text)
        {
            std::wstring digits{};

            for (auto const c : text)
            {
                if (c >= L'0' && c <= L'9')
                {
                    digits.push_back(c);
                }
            }

            if (digits.empty())
            {
                return 0;
            }

            if (digits.back() == L'0')
            {
                digits.pop_back();
            }
            else
            {
                digits.push_back(L'0');
            }

            UINT grouping{};

            for (auto const c : digits)
            {
                grouping = grouping * 10 + static_cast<UINT>(c - L'0');
            }

            return grouping;
        }

        inline Layout ReadLayout(_In_opt_z_ wchar_t const* localeName)
        {
            Layout layout{};
            layout.Decimal = LocaleText(localeName, LOCALE_SDECIMAL, L".");
            layout.Thousand = LocaleText(localeName, LOCALE_STHOUSAND, L",");
            layout.Grouping = GroupingFromText(LocaleText(localeName, LOCALE_SGROUPING, L"3;0"));
            layout.LeadingZero = LocaleNumber(localeName, LOCALE_ILZERO, 1);
            layout.NegativeOrder = LocaleNumber(localeName, LOCALE_INEGNUMBER, 1);
            return layout;
        }

        // The person's own settings are read once, because a readout can be drawn for every
        // message in a busy window.
        inline Layout const& UserLayout()
        {
            static Layout const layout{ ReadLayout(LOCALE_NAME_USER_DEFAULT) };
            return layout;
        }

        // plain holds digits and an optional period only, which is what GetNumberFormatEx reads.
        inline std::wstring Localize(_In_ std::wstring const& plain, _In_ int32_t decimals, _In_opt_z_ wchar_t const* localeName)
        {
            Layout own{};
            Layout const* layout{ &UserLayout() };

            if (localeName != LOCALE_NAME_USER_DEFAULT)
            {
                own = ReadLayout(localeName);
                layout = &own;
            }

            NUMBERFMTW format{};
            format.NumDigits = static_cast<UINT>(decimals);
            format.LeadingZero = layout->LeadingZero;
            format.Grouping = layout->Grouping;
            format.lpDecimalSep = const_cast<LPWSTR>(layout->Decimal.c_str());
            format.lpThousandSep = const_cast<LPWSTR>(layout->Thousand.c_str());
            format.NegativeOrder = layout->NegativeOrder;

            wchar_t buffer[128]{};

            if (::GetNumberFormatEx(localeName, 0, plain.c_str(), &format, buffer, ARRAYSIZE(buffer)) > 0)
            {
                return buffer;
            }

            return plain;
        }
    }

    // The digits of a count, grouped the way the person's region groups them: 4,294,967,295.
    // Pass a locale name such as L"en-US" in a test, so the answer doesn't depend on the PC.
    inline std::wstring FormatWholeNumber(
        _In_ uint64_t value,
        _In_opt_z_ wchar_t const* localeName = LOCALE_NAME_USER_DEFAULT)
    {
        return valuenumbers::Localize(std::to_wstring(value), 0, localeName);
    }

    // What a choice of decimal places looks like: 1, 1.0, 1.00 and so on.
    inline std::wstring FormatDecimalPlacesExample(
        _In_ int32_t decimals,
        _In_opt_z_ wchar_t const* localeName = LOCALE_NAME_USER_DEFAULT)
    {
        decimals = std::clamp(decimals, 0, MaximumDecimalPlaces);
        return valuenumbers::Localize(std::format(L"{:.{}f}", 1.0, decimals), decimals, localeName);
    }

    // A number that is already in its shown range, for apps that keep their own values and work
    // out the number themselves.
    inline std::wstring FormatDecimalNumber(
        _In_ double value,
        _In_ int32_t decimals,
        _In_opt_z_ wchar_t const* localeName = LOCALE_NAME_USER_DEFAULT)
    {
        if (!std::isfinite(value) || value < 0.0)
        {
            throw std::invalid_argument("Invalid MIDI value.");
        }

        decimals = std::clamp(decimals, 0, MaximumDecimalPlaces);
        return valuenumbers::Localize(std::format(L"{:.{}f}", value, decimals), decimals, localeName);
    }

    // The app supplies any localized unit suffix after formatting the number. A fraction has no
    // count to show, so Raw reads as 0-127, the same as it does for a number typed into a box.
    inline std::wstring FormatValueFraction(
        _In_ double fraction,
        _In_ ValueDisplayScale scale,
        _In_ int32_t decimals = DefaultDecimalPlaces,
        _In_opt_z_ wchar_t const* localeName = LOCALE_NAME_USER_DEFAULT)
    {
        if (!std::isfinite(fraction) || fraction < 0.0 || fraction > 1.0)
        {
            throw std::invalid_argument("Invalid MIDI value fraction.");
        }

        decimals = std::clamp(decimals, 0, MaximumDecimalPlaces);
        auto const top = scale == ValueDisplayScale::Percent ? 100.0 : 127.0;
        return valuenumbers::Localize(std::format(L"{:.{}f}", fraction * top, decimals), decimals, localeName);
    }

    // A 7-bit value is always whole, and so is Raw. Anything wider is 0-127 or 0-100 with the
    // chosen decimal places.
    inline std::wstring FormatHighResolutionValue(
        _In_ uint32_t raw,
        _In_ uint32_t maximum,
        _In_ ValueDisplayScale scale,
        _In_ int32_t decimals = DefaultDecimalPlaces,
        _In_opt_z_ wchar_t const* localeName = LOCALE_NAME_USER_DEFAULT)
    {
        if (maximum == 0 || raw > maximum)
        {
            throw std::invalid_argument("Invalid MIDI value range.");
        }

        if (scale == ValueDisplayScale::Raw || maximum <= SevenBitMaximum)
        {
            return FormatWholeNumber(raw, localeName);
        }

        return FormatValueFraction(static_cast<double>(raw) / maximum, scale, decimals, localeName);
    }

    // Whether the app adds its percent sign after FormatHighResolutionValue. A 7-bit value is
    // a whole number and never takes one.
    inline bool ShowsPercentSign(_In_ ValueDisplayScale scale, _In_ uint32_t maximum) noexcept
    {
        return scale == ValueDisplayScale::Percent && maximum > SevenBitMaximum;
    }
}
