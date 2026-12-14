// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// No pch or XAML, so isolated tests can use the same persistence code.
#include "HighResolutionValueSettings.h"

#include <atomic>
#include <mutex>

namespace midiapp::valuedisplay
{
    namespace
    {
        struct State
        {
            std::mutex Lock{};
            Settings Values{};
            std::wstring ToolKeyPath{};
        };

        State& Shared()
        {
            static State state{};
            return state;
        }

        // The scale in the low byte and the decimal places above it, so a reader never sees one
        // from before a change and the other from after.
        uint32_t Pack(_In_ DisplayFormat const& format) noexcept
        {
            return static_cast<uint32_t>(format.Scale) | (static_cast<uint32_t>(format.Decimals) << 8);
        }

        DisplayFormat Unpack(_In_ uint32_t packed) noexcept
        {
            return { static_cast<ValueDisplayScale>(packed & 0xFF), static_cast<int32_t>(packed >> 8) };
        }

        std::atomic<uint32_t> g_format{ Pack(DisplayFormat{}) };

        bool IsKnownScale(_In_ DWORD raw) noexcept
        {
            return raw <= static_cast<DWORD>(ValueDisplayScale::Raw);
        }

        bool IsKnownPlaces(_In_ DWORD raw) noexcept
        {
            return raw <= static_cast<DWORD>(MaximumDecimalPlaces);
        }

        // Missing is fine, and so is a value of the wrong type or size. Those are marked Invalid
        // so the settings panel can say so, and the readouts use the default.
        HRESULT ReadDword(
            _In_ std::wstring const& keyPath,
            _In_z_ wchar_t const* name,
            _In_ bool (*isKnown)(DWORD),
            _Out_ ValueState& state,
            _Out_ DWORD& value) noexcept
        {
            state = ValueState::Missing;
            value = 0;
            DWORD type{};
            DWORD raw{};
            DWORD size{ sizeof(raw) };
            auto const result = ::RegGetValueW(HKEY_CURRENT_USER, keyPath.c_str(), name,
                RRF_RT_ANY | RRF_NOEXPAND, &type, &raw, &size);
            if (result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND)
            {
                return S_OK;
            }

            state = ValueState::Invalid;
            if (result == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(raw) && isKnown(raw))
            {
                state = ValueState::Valid;
                value = raw;
            }

            return result == ERROR_MORE_DATA ? S_OK : HRESULT_FROM_WIN32(result);
        }

        HRESULT ReadScale(_In_ std::wstring const& keyPath, _In_z_ wchar_t const* name, _Out_ StoredValue& stored) noexcept
        {
            stored = {};
            DWORD raw{};
            auto const result = ReadDword(keyPath, name, IsKnownScale, stored.State, raw);
            if (stored.State == ValueState::Valid)
            {
                stored.Scale = static_cast<ValueDisplayScale>(raw);
            }

            return result;
        }

        HRESULT ReadPlaces(_In_ std::wstring const& keyPath, _In_z_ wchar_t const* name, _Out_ StoredDecimals& stored) noexcept
        {
            stored = {};
            DWORD raw{};
            auto const result = ReadDword(keyPath, name, IsKnownPlaces, stored.State, raw);
            if (stored.State == ValueState::Valid)
            {
                stored.Places = static_cast<int32_t>(raw);
            }

            return result;
        }

        HRESULT WriteDword(
            _In_ std::wstring const& keyPath,
            _In_z_ wchar_t const* name,
            _In_ std::optional<DWORD> value) noexcept
        {
            if (keyPath.empty())
            {
                return E_INVALIDARG;
            }

            if (!value)
            {
                auto const result = ::RegDeleteKeyValueW(HKEY_CURRENT_USER, keyPath.c_str(), name);
                return result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND ? S_OK : HRESULT_FROM_WIN32(result);
            }

            HKEY key{};
            auto result = ::RegCreateKeyExW(HKEY_CURRENT_USER, keyPath.c_str(), 0, nullptr,
                REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &key, nullptr);
            if (result != ERROR_SUCCESS)
            {
                return HRESULT_FROM_WIN32(result);
            }

            DWORD const raw{ *value };
            result = ::RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<BYTE const*>(&raw), sizeof(raw));
            ::RegCloseKey(key);
            return HRESULT_FROM_WIN32(result);
        }

        HRESULT ChangeScale(_In_ bool isDefault, _In_ std::optional<ValueDisplayScale> scale) noexcept
        {
            if (scale && !IsKnownScale(static_cast<DWORD>(*scale)))
            {
                return E_INVALIDARG;
            }

            try
            {
                auto& state = Shared();
                std::scoped_lock lock{ state.Lock };
                auto const result = WriteDword(isDefault ? ToolsKeyPath : state.ToolKeyPath,
                    isDefault ? DefaultValueName : OverrideValueName,
                    scale ? std::optional<DWORD>{ static_cast<DWORD>(*scale) } : std::nullopt);
                if (FAILED(result))
                {
                    return result;
                }

                auto& value = isDefault ? state.Values.Default : state.Values.Override;
                value = scale ? StoredValue{ ValueState::Valid, *scale } : StoredValue{};
                g_format.store(Pack(state.Values.EffectiveFormat()), std::memory_order_relaxed);
                return S_OK;
            }
            catch (std::bad_alloc const&)
            {
                return E_OUTOFMEMORY;
            }
            catch (...)
            {
                return E_UNEXPECTED;
            }
        }

        HRESULT ChangePlaces(_In_ bool isDefault, _In_ std::optional<int32_t> places) noexcept
        {
            if (places && (*places < 0 || !IsKnownPlaces(static_cast<DWORD>(*places))))
            {
                return E_INVALIDARG;
            }

            try
            {
                auto& state = Shared();
                std::scoped_lock lock{ state.Lock };
                auto const result = WriteDword(isDefault ? ToolsKeyPath : state.ToolKeyPath,
                    isDefault ? DefaultDecimalsValueName : OverrideDecimalsValueName,
                    places ? std::optional<DWORD>{ static_cast<DWORD>(*places) } : std::nullopt);
                if (FAILED(result))
                {
                    return result;
                }

                auto& value = isDefault ? state.Values.DefaultDecimals : state.Values.OverrideDecimals;
                value = places ? StoredDecimals{ ValueState::Valid, *places } : StoredDecimals{};
                g_format.store(Pack(state.Values.EffectiveFormat()), std::memory_order_relaxed);
                return S_OK;
            }
            catch (std::bad_alloc const&)
            {
                return E_OUTOFMEMORY;
            }
            catch (...)
            {
                return E_UNEXPECTED;
            }
        }
    }

    _Use_decl_annotations_
    HRESULT Initialize(std::wstring_view toolKeyPath) noexcept
    {
        try
        {
            if (toolKeyPath.empty())
            {
                return E_INVALIDARG;
            }

            auto& state = Shared();
            std::scoped_lock lock{ state.Lock };
            state.ToolKeyPath = toolKeyPath;

            HRESULT first{ S_OK };
            auto const keep = [&first](HRESULT result) noexcept
                {
                    if (FAILED(result) && SUCCEEDED(first))
                    {
                        first = result;
                    }
                };

            keep(ReadScale(ToolsKeyPath, DefaultValueName, state.Values.Default));
            keep(ReadScale(state.ToolKeyPath, OverrideValueName, state.Values.Override));
            keep(ReadPlaces(ToolsKeyPath, DefaultDecimalsValueName, state.Values.DefaultDecimals));
            keep(ReadPlaces(state.ToolKeyPath, OverrideDecimalsValueName, state.Values.OverrideDecimals));
            g_format.store(Pack(state.Values.EffectiveFormat()), std::memory_order_relaxed);
            return first;
        }
        catch (std::bad_alloc const&)
        {
            return E_OUTOFMEMORY;
        }
        catch (...)
        {
            return E_UNEXPECTED;
        }
    }

    Settings Current()
    {
        auto& state = Shared();
        std::scoped_lock lock{ state.Lock };
        return state.Values;
    }

    DisplayFormat Format() noexcept
    {
        return Unpack(g_format.load(std::memory_order_relaxed));
    }

    ValueDisplayScale Scale() noexcept
    {
        return Format().Scale;
    }

    int32_t DecimalPlaces() noexcept
    {
        return Format().Decimals;
    }

    _Use_decl_annotations_
    HRESULT SetDefault(std::optional<ValueDisplayScale> scale) noexcept
    {
        return ChangeScale(true, scale);
    }

    _Use_decl_annotations_
    HRESULT SetOverride(std::optional<ValueDisplayScale> scale) noexcept
    {
        return ChangeScale(false, scale);
    }

    _Use_decl_annotations_
    HRESULT SetDefaultDecimalPlaces(std::optional<int32_t> places) noexcept
    {
        return ChangePlaces(true, places);
    }

    _Use_decl_annotations_
    HRESULT SetOverrideDecimalPlaces(std::optional<int32_t> places) noexcept
    {
        return ChangePlaces(false, places);
    }
}
