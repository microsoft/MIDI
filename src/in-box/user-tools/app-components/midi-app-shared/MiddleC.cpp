// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Plain C++/WinRT with no pch and no WIL, so the unit tests and pch-free layers (Windows MIDI
// Glass's document layer) can use it. A project marks it NotUsing.

#include <windows.h>

#include <winrt/Windows.Devices.Midi2.Utilities.Messages.h>

#include "MiddleC.h"

#include <atomic>
#include <cwchar>
#include <format>
#include <memory>
#include <mutex>

namespace midiapp::middlec
{
    namespace
    {
        namespace midi2msg = ::winrt::Windows::Devices::Midi2::Utilities::Messages;

        struct KeyCloser
        {
            void operator()(HKEY key) const noexcept
            {
                ::RegCloseKey(key);
            }
        };

        using UniqueKey = std::unique_ptr<std::remove_pointer_t<HKEY>, KeyCloser>;

        // longest text kept from a value that isn't a number, so a huge string can't fill the panel
        constexpr size_t MaximumFoundLength = 32;

        struct State
        {
            std::mutex Lock{};
            Settings Values{};
            std::wstring ToolKeyPath{};
        };

        State& Shared() noexcept
        {
            static State state{};
            return state;
        }

        std::atomic<uint8_t> g_octave{ FallbackApiDefault };

        // false when the API isn't there, or gives a different answer from the one it documents,
        // as builds before Preview 15 did for anything but C3
        std::atomic<bool> g_apiAgrees{ true };

        int32_t FloorDivide(int32_t value, int32_t by) noexcept
        {
            return value >= 0 ? value / by : -((by - 1 - value) / by);
        }

        // The documented API result, for notes outside 0 to 127 and when the API can't be used.
        int32_t ComputedOctave(int32_t note, uint8_t middleCOctave) noexcept
        {
            return FloorDivide(note, 12) - (5 - static_cast<int32_t>(middleCOctave));
        }

        int32_t ApiOctave(int32_t note, uint8_t middleCOctave) noexcept
        {
            if (note < 0 || note > 127 || !g_apiAgrees.load(std::memory_order_relaxed))
            {
                return ComputedOctave(note, middleCOctave);
            }

            try
            {
                return midi2msg::MidiMessageHelper::GetNoteOctaveFromNoteIndex(static_cast<uint8_t>(note), middleCOctave);
            }
            catch (...)
            {
                g_apiAgrees.store(false, std::memory_order_relaxed);
                return ComputedOctave(note, middleCOctave);
            }
        }

        uint8_t ReadApiDefault() noexcept
        {
            try
            {
                auto const octave = midi2msg::MidiMessageHelper::GetNoteOctaveFromNoteIndex(60);

                if (IsValidChoice(static_cast<uint32_t>(octave)))
                {
                    return static_cast<uint8_t>(octave);
                }
            }
            catch (...)
            {
            }

            return FallbackApiDefault;
        }

        // Checks the API against what it documents for every octave the tools offer.
        bool ApiAgrees() noexcept
        {
            try
            {
                for (auto octave = LowestChoice; octave <= HighestChoice; ++octave)
                {
                    if (midi2msg::MidiMessageHelper::GetNoteOctaveFromNoteIndex(60, octave) != octave ||
                        midi2msg::MidiMessageHelper::GetNoteOctaveFromNoteIndex(0, octave) != ComputedOctave(0, octave))
                    {
                        return false;
                    }
                }

                return true;
            }
            catch (...)
            {
                return false;
            }
        }

        StoredValue ReadValue(std::wstring const& keyPath, wchar_t const* valueName) noexcept
        {
            StoredValue result{};

            try
            {
                HKEY raw{ nullptr };

                if (::RegOpenKeyExW(HKEY_CURRENT_USER, keyPath.c_str(), 0, KEY_QUERY_VALUE, &raw) != ERROR_SUCCESS)
                {
                    return result;
                }

                UniqueKey key{ raw };

                DWORD type{ 0 };
                DWORD size{ 0 };

                if (::RegQueryValueExW(key.get(), valueName, nullptr, &type, nullptr, &size) != ERROR_SUCCESS)
                {
                    return result;
                }

                result.State = ValueState::Invalid;

                if (type == REG_DWORD && size == sizeof(DWORD))
                {
                    DWORD value{ 0 };

                    if (::RegQueryValueExW(key.get(), valueName, nullptr, &type, reinterpret_cast<BYTE*>(&value), &size) == ERROR_SUCCESS)
                    {
                        if (IsValidChoice(value))
                        {
                            result.State = ValueState::Valid;
                            result.Octave = static_cast<uint8_t>(value);
                        }
                        else
                        {
                            result.Found = std::to_wstring(value);
                        }
                    }
                }
                else if ((type == REG_SZ || type == REG_EXPAND_SZ) && size > 0)
                {
                    std::wstring text(size / sizeof(wchar_t) + 1, L'\0');

                    if (::RegQueryValueExW(key.get(), valueName, nullptr, &type, reinterpret_cast<BYTE*>(text.data()), &size) == ERROR_SUCCESS)
                    {
                        text.resize(wcsnlen(text.c_str(), text.size()));

                        if (text.size() > MaximumFoundLength)
                        {
                            text.resize(MaximumFoundLength);
                            text += L"\u2026";
                        }

                        result.Found = std::format(L"\"{}\"", text);
                    }
                }
            }
            catch (...)
            {
                result = {};
            }

            return result;
        }

        bool WriteValue(std::wstring const& keyPath, wchar_t const* valueName, std::optional<uint8_t> octave) noexcept
        {
            if (keyPath.empty())
            {
                return false;
            }

            if (!octave.has_value())
            {
                auto const deleted = ::RegDeleteKeyValueW(HKEY_CURRENT_USER, keyPath.c_str(), valueName);
                return deleted == ERROR_SUCCESS || deleted == ERROR_FILE_NOT_FOUND;
            }

            if (!IsValidChoice(*octave))
            {
                return false;
            }

            HKEY raw{ nullptr };

            if (::RegCreateKeyExW(HKEY_CURRENT_USER, keyPath.c_str(), 0, nullptr,
                REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &raw, nullptr) != ERROR_SUCCESS)
            {
                return false;
            }

            UniqueKey key{ raw };

            DWORD const value{ *octave };

            return ::RegSetValueExW(key.get(), valueName, 0, REG_DWORD, reinterpret_cast<BYTE const*>(&value), sizeof(value)) == ERROR_SUCCESS;
        }

        void Publish(Settings const& values) noexcept
        {
            g_octave.store(values.EffectiveOctave(), std::memory_order_relaxed);
        }
    }

    _Use_decl_annotations_
    void Initialize(std::wstring_view toolKeyPath) noexcept
    {
        try
        {
            g_apiAgrees.store(ApiAgrees(), std::memory_order_relaxed);

            auto& state = Shared();
            std::scoped_lock lock{ state.Lock };

            state.ToolKeyPath = std::wstring{ toolKeyPath };
            state.Values.ApiDefault = ReadApiDefault();
            state.Values.Default = ReadValue(ToolsKeyPath, DefaultValueName);
            state.Values.Override = ReadValue(state.ToolKeyPath, OverrideValueName);

            Publish(state.Values);
        }
        catch (...)
        {
            g_octave.store(FallbackApiDefault, std::memory_order_relaxed);
        }
    }

    Settings Current() noexcept
    {
        try
        {
            auto& state = Shared();
            std::scoped_lock lock{ state.Lock };

            return state.Values;
        }
        catch (...)
        {
            return Settings{};
        }
    }

    uint8_t Octave() noexcept
    {
        return g_octave.load(std::memory_order_relaxed);
    }

    _Use_decl_annotations_
    bool SetDefault(std::optional<uint8_t> octave) noexcept
    {
        try
        {
            if (!WriteValue(ToolsKeyPath, DefaultValueName, octave))
            {
                return false;
            }

            auto& state = Shared();
            std::scoped_lock lock{ state.Lock };

            state.Values.Default = octave.has_value() ? StoredValue{ ValueState::Valid, *octave, {} } : StoredValue{};
            Publish(state.Values);

            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    _Use_decl_annotations_
    bool SetOverride(std::optional<uint8_t> octave) noexcept
    {
        try
        {
            auto& state = Shared();
            std::scoped_lock lock{ state.Lock };

            if (!WriteValue(state.ToolKeyPath, OverrideValueName, octave))
            {
                return false;
            }

            state.Values.Override = octave.has_value() ? StoredValue{ ValueState::Valid, *octave, {} } : StoredValue{};
            Publish(state.Values);

            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    _Use_decl_annotations_
    int32_t NoteOctave(int32_t note) noexcept
    {
        return ApiOctave(note, Octave());
    }

    _Use_decl_annotations_
    int32_t NoteOctave(int32_t note, uint8_t middleCOctave) noexcept
    {
        return ApiOctave(note, IsValidChoice(middleCOctave) ? middleCOctave : FallbackApiDefault);
    }

    int32_t LowestOctave() noexcept
    {
        return NoteOctave(0);
    }

    _Use_decl_annotations_
    int32_t FirstNoteOfOctave(int32_t octave) noexcept
    {
        return (octave - LowestOctave()) * 12;
    }
}
