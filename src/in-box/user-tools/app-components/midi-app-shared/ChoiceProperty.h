// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Windows.UI.Xaml.Interop.h>

// The choice types are compiled into each app and have no XAML metadata of their own, so a
// {Binding} made at run time, and WinUI's own text for an item with no template, can't read
// them by reflection. They describe themselves through ICustomPropertyProvider instead: WinUI
// asks it for an item's text when it draws the item, when someone types to jump to an item,
// and when it names the item for a screen reader. See ChoiceList.h.
namespace midiapp
{
    // One read-only property of a choice, for {Binding}.
    struct ChoiceProperty : winrt::implements<ChoiceProperty, winrt::Microsoft::UI::Xaml::Data::ICustomProperty>
    {
        using Reader = winrt::Windows::Foundation::IInspectable(*)(winrt::Windows::Foundation::IInspectable const&);

        ChoiceProperty(
            _In_ winrt::hstring const& name,
            _In_ winrt::Windows::UI::Xaml::Interop::TypeName const& type,
            _In_ Reader reader) :
            m_name(name),
            m_type(type),
            m_reader(reader)
        {
        }

        winrt::Windows::UI::Xaml::Interop::TypeName Type() const noexcept { return m_type; }
        winrt::hstring Name() const noexcept { return m_name; }
        bool CanRead() const noexcept { return true; }
        bool CanWrite() const noexcept { return false; }

        winrt::Windows::Foundation::IInspectable GetValue(_In_ winrt::Windows::Foundation::IInspectable const& target) const
        {
            return m_reader(target);
        }

        void SetValue(_In_ winrt::Windows::Foundation::IInspectable const&, _In_ winrt::Windows::Foundation::IInspectable const&) const
        {
            throw winrt::hresult_not_implemented();
        }

        winrt::Windows::Foundation::IInspectable GetIndexedValue(_In_ winrt::Windows::Foundation::IInspectable const&, _In_ winrt::Windows::Foundation::IInspectable const&) const
        {
            throw winrt::hresult_not_implemented();
        }

        void SetIndexedValue(_In_ winrt::Windows::Foundation::IInspectable const&, _In_ winrt::Windows::Foundation::IInspectable const&, _In_ winrt::Windows::Foundation::IInspectable const&) const
        {
            throw winrt::hresult_not_implemented();
        }

    private:
        winrt::hstring m_name{};
        winrt::Windows::UI::Xaml::Interop::TypeName m_type{};
        Reader m_reader{ nullptr };
    };

    template <typename TValue>
    winrt::Microsoft::UI::Xaml::Data::ICustomProperty MakeChoiceProperty(
        _In_ winrt::hstring const& name,
        _In_ ChoiceProperty::Reader reader)
    {
        return winrt::make<ChoiceProperty>(name, winrt::xaml_typename<TValue>(), reader);
    }
}
