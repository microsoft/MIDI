// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// types outside the consuming app's root namespace get namespace qualified generated headers
#include "MidiAppShared.NamedChoice.g.h"
#include "ChoiceProperty.h"

namespace winrt::MidiAppShared::implementation
{
    struct NamedChoice : NamedChoiceT<NamedChoice, winrt::Microsoft::UI::Xaml::Data::ICustomPropertyProvider>
    {
        NamedChoice() = default;

        NamedChoice(
            _In_ winrt::hstring const& displayName,
            _In_ int32_t value) :
            m_displayName(displayName),
            m_value(value)
        {
        }

        NamedChoice(
            _In_ winrt::hstring const& displayName,
            _In_ int32_t value,
            _In_ winrt::hstring const& key) :
            m_displayName(displayName),
            m_key(key),
            m_value(value)
        {
        }

        winrt::hstring DisplayName() const noexcept { return m_displayName; }
        int32_t Value() const noexcept { return m_value; }
        winrt::hstring Key() const noexcept { return m_key; }

        // ICustomPropertyProvider, so WinUI can show, search and name the choice. See ChoiceProperty.h.
        winrt::Microsoft::UI::Xaml::Data::ICustomProperty GetCustomProperty(_In_ winrt::hstring const& name) const
        {
            using winrt::Windows::Foundation::IInspectable;

            if (name == L"DisplayName")
            {
                return ::midiapp::MakeChoiceProperty<winrt::hstring>(name, [](IInspectable const& target) -> IInspectable
                    {
                        return winrt::box_value(target.as<winrt::MidiAppShared::NamedChoice>().DisplayName());
                    });
            }

            if (name == L"Value")
            {
                return ::midiapp::MakeChoiceProperty<int32_t>(name, [](IInspectable const& target) -> IInspectable
                    {
                        return winrt::box_value(target.as<winrt::MidiAppShared::NamedChoice>().Value());
                    });
            }

            return nullptr;
        }

        winrt::Microsoft::UI::Xaml::Data::ICustomProperty GetIndexedProperty(
            _In_ winrt::hstring const&,
            _In_ winrt::Windows::UI::Xaml::Interop::TypeName const&) const noexcept
        {
            return nullptr;
        }

        winrt::hstring GetStringRepresentation() const noexcept { return m_displayName; }

        winrt::Windows::UI::Xaml::Interop::TypeName Type() const noexcept
        {
            return winrt::xaml_typename<winrt::MidiAppShared::NamedChoice>();
        }

    private:
        winrt::hstring m_displayName{};
        winrt::hstring m_key{};
        int32_t m_value{ 0 };
    };
}

namespace winrt::MidiAppShared::factory_implementation
{
    struct NamedChoice : NamedChoiceT<NamedChoice, implementation::NamedChoice>
    {
    };
}
