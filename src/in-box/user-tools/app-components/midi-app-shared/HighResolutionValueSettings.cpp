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

        std::atomic<ValueDisplayScale> g_scale{ ValueDisplayScale::SevenBit };

        HRESULT ReadValue(_In_ std::wstring const& keyPath, _In_z_ wchar_t const* name, _Out_ StoredValue& value) noexcept
        {
            value = {};
            DWORD type{};
            DWORD raw{};
            DWORD size{ sizeof(raw) };
            auto const result = ::RegGetValueW(HKEY_CURRENT_USER, keyPath.c_str(), name,
                RRF_RT_ANY | RRF_NOEXPAND, &type, &raw, &size);
            if (result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND)
            {
                return S_OK;
            }

            value.State = ValueState::Invalid;
            if (result == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(raw) && raw <= 1)
            {
                value = { ValueState::Valid, static_cast<ValueDisplayScale>(raw) };
            }

            return result == ERROR_MORE_DATA ? S_OK : HRESULT_FROM_WIN32(result);
        }

        HRESULT WriteValue(_In_ std::wstring const& keyPath, _In_z_ wchar_t const* name,
            _In_ std::optional<ValueDisplayScale> scale) noexcept
        {
            if (keyPath.empty() || (scale && static_cast<uint32_t>(*scale) > 1))
            {
                return E_INVALIDARG;
            }

            if (!scale)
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

            DWORD const raw{ static_cast<DWORD>(*scale) };
            result = ::RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<BYTE const*>(&raw), sizeof(raw));
            ::RegCloseKey(key);
            return HRESULT_FROM_WIN32(result);
        }

        HRESULT ChangeValue(_In_ bool isDefault, _In_ std::optional<ValueDisplayScale> scale) noexcept
        {
            try
            {
                auto& state = Shared();
                std::scoped_lock lock{ state.Lock };
                auto const result = WriteValue(isDefault ? ToolsKeyPath : state.ToolKeyPath,
                    isDefault ? DefaultValueName : OverrideValueName, scale);
                if (FAILED(result))
                {
                    return result;
                }

                auto& value = isDefault ? state.Values.Default : state.Values.Override;
                value = scale ? StoredValue{ ValueState::Valid, *scale } : StoredValue{};
                g_scale.store(state.Values.EffectiveScale(), std::memory_order_relaxed);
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
            auto const defaultResult = ReadValue(ToolsKeyPath, DefaultValueName, state.Values.Default);
            auto const overrideResult = ReadValue(state.ToolKeyPath, OverrideValueName, state.Values.Override);
            g_scale.store(state.Values.EffectiveScale(), std::memory_order_relaxed);
            return FAILED(defaultResult) ? defaultResult : overrideResult;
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

    ValueDisplayScale Scale() noexcept
    {
        return g_scale.load(std::memory_order_relaxed);
    }

    _Use_decl_annotations_
    HRESULT SetDefault(std::optional<ValueDisplayScale> scale) noexcept
    {
        return ChangeValue(true, scale);
    }

    _Use_decl_annotations_
    HRESULT SetOverride(std::optional<ValueDisplayScale> scale) noexcept
    {
        return ChangeValue(false, scale);
    }
}
