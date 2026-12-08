// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>

#include "NamedChoice.h"
#include "EndpointChoice.h"

// Shared code for the items in a picker: a ComboBox, a ListView, a RadioButtons group, and
// any other list a person chooses from.
//
// Every item is a NamedChoice or an EndpointChoice object. Never add a boxed string as an
// item. WinUI finds an item in its list by comparing values, and two boxed strings with the
// same text are equal, so when two entries share a name (two devices with the same name, a
// track name used twice) the list can't tell them apart. A screen reader or any other UI
// Automation client that walks such a list goes round it forever, and the app stops
// responding. Objects compare by identity, so every entry stays distinct, and they carry the
// value, id or image the code needs alongside the text a person sees.
//
// With no ItemTemplate, WinUI shows, searches and names a choice by its DisplayName. For an
// endpoint list with images, call ShowEndpointImages.
namespace midiapp
{
    inline winrt::MidiAppShared::NamedChoice MakeChoice(
        _In_ std::wstring_view displayName,
        _In_ int32_t value)
    {
        return winrt::make<winrt::MidiAppShared::implementation::NamedChoice>(winrt::hstring{ displayName }, value);
    }

    inline winrt::MidiAppShared::NamedChoice MakeKeyedChoice(
        _In_ std::wstring_view displayName,
        _In_ std::wstring_view key,
        _In_ int32_t value)
    {
        return winrt::make<winrt::MidiAppShared::implementation::NamedChoice>(winrt::hstring{ displayName }, value, winrt::hstring{ key });
    }

    // An endpoint choice always carries its endpoint device id. An entry that isn't an endpoint
    // ("None", "Any device") is a NamedChoice.
    inline winrt::MidiAppShared::EndpointChoice MakeEndpointChoice(
        _In_ std::wstring_view displayName,
        _In_ std::wstring_view endpointDeviceId,
        _In_ std::wstring_view imagePath = {})
    {
        WINRT_ASSERT(!endpointDeviceId.empty());

        return winrt::make<winrt::MidiAppShared::implementation::EndpointChoice>(winrt::hstring{ displayName }, winrt::hstring{ endpointDeviceId }, winrt::hstring{ imagePath });
    }

    // Appends a choice whose value is its position, so it matches SelectedIndex.
    inline winrt::MidiAppShared::NamedChoice AppendChoice(
        _In_ winrt::Windows::Foundation::Collections::IVector<winrt::Windows::Foundation::IInspectable> const& items,
        _In_ std::wstring_view displayName)
    {
        auto choice = MakeChoice(displayName, static_cast<int32_t>(items.Size()));
        items.Append(choice);
        return choice;
    }

    inline winrt::MidiAppShared::NamedChoice AppendChoice(
        _In_ winrt::Windows::Foundation::Collections::IVector<winrt::Windows::Foundation::IInspectable> const& items,
        _In_ std::wstring_view displayName,
        _In_ int32_t value)
    {
        auto choice = MakeChoice(displayName, value);
        items.Append(choice);
        return choice;
    }

    // Appends a choice that carries a text id. Its value is its position.
    inline winrt::MidiAppShared::NamedChoice AppendKeyedChoice(
        _In_ winrt::Windows::Foundation::Collections::IVector<winrt::Windows::Foundation::IInspectable> const& items,
        _In_ std::wstring_view displayName,
        _In_ std::wstring_view key)
    {
        auto choice = MakeKeyedChoice(displayName, key, static_cast<int32_t>(items.Size()));
        items.Append(choice);
        return choice;
    }

    inline winrt::MidiAppShared::EndpointChoice AppendEndpointChoice(
        _In_ winrt::Windows::Foundation::Collections::IVector<winrt::Windows::Foundation::IInspectable> const& items,
        _In_ std::wstring_view displayName,
        _In_ std::wstring_view endpointDeviceId,
        _In_ std::wstring_view imagePath = {})
    {
        auto choice = MakeEndpointChoice(displayName, endpointDeviceId, imagePath);
        items.Append(choice);
        return choice;
    }

    // For a saved device that may not be here now, such as a device in a layout or a patch. With
    // an endpoint device id it is an EndpointChoice. A device saved by name only and not plugged
    // in has no id, so it isn't an endpoint yet: it is a NamedChoice keyed by fallbackKey.
    inline winrt::Windows::Foundation::IInspectable AppendEndpointOrNamedChoice(
        _In_ winrt::Windows::Foundation::Collections::IVector<winrt::Windows::Foundation::IInspectable> const& items,
        _In_ std::wstring_view displayName,
        _In_ std::wstring_view endpointDeviceId,
        _In_ std::wstring_view imagePath,
        _In_ std::wstring_view fallbackKey)
    {
        if (!endpointDeviceId.empty())
        {
            return AppendEndpointChoice(items, displayName, endpointDeviceId, imagePath);
        }

        return AppendKeyedChoice(items, displayName, fallbackKey);
    }

    inline winrt::hstring ChoiceDisplayName(_In_ winrt::Windows::Foundation::IInspectable const& item)
    {
        if (auto const named = item.try_as<winrt::MidiAppShared::NamedChoice>())
        {
            return named.DisplayName();
        }

        if (auto const endpoint = item.try_as<winrt::MidiAppShared::EndpointChoice>())
        {
            return endpoint.DisplayName();
        }

        return winrt::unbox_value_or<winrt::hstring>(item, winrt::hstring{});
    }

    inline int32_t ChoiceValue(
        _In_ winrt::Windows::Foundation::IInspectable const& item,
        _In_ int32_t fallback)
    {
        if (auto const named = item.try_as<winrt::MidiAppShared::NamedChoice>())
        {
            return named.Value();
        }

        return fallback;
    }

    // The text id of a choice: a NamedChoice's Key, or an EndpointChoice's endpoint device id.
    inline winrt::hstring ChoiceKey(_In_ winrt::Windows::Foundation::IInspectable const& item)
    {
        if (auto const named = item.try_as<winrt::MidiAppShared::NamedChoice>())
        {
            return named.Key();
        }

        if (auto const endpoint = item.try_as<winrt::MidiAppShared::EndpointChoice>())
        {
            return endpoint.EndpointDeviceId();
        }

        return {};
    }

    inline bool ChoiceEndpointIdsMatch(
        _In_ std::wstring_view left,
        _In_ std::wstring_view right) noexcept
    {
        if (left.size() > static_cast<size_t>(INT_MAX) || right.size() > static_cast<size_t>(INT_MAX))
        {
            return false;
        }

        return ::CompareStringOrdinal(left.data(), static_cast<int>(left.size()), right.data(), static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
    }

    inline int32_t FindChoiceByValue(
        _In_ winrt::Windows::Foundation::Collections::IVector<winrt::Windows::Foundation::IInspectable> const& items,
        _In_ int32_t value)
    {
        for (uint32_t i = 0; i < items.Size(); ++i)
        {
            if (auto const named = items.GetAt(i).try_as<winrt::MidiAppShared::NamedChoice>(); named && named.Value() == value)
            {
                return static_cast<int32_t>(i);
            }
        }

        return -1;
    }

    // Endpoint device ids compare without regard to case; other keys compare exactly.
    inline int32_t FindChoiceByKey(
        _In_ winrt::Windows::Foundation::Collections::IVector<winrt::Windows::Foundation::IInspectable> const& items,
        _In_ std::wstring_view key)
    {
        for (uint32_t i = 0; i < items.Size(); ++i)
        {
            auto const item = items.GetAt(i);

            if (auto const named = item.try_as<winrt::MidiAppShared::NamedChoice>(); named && std::wstring_view{ named.Key() } == key)
            {
                return static_cast<int32_t>(i);
            }

            if (auto const endpoint = item.try_as<winrt::MidiAppShared::EndpointChoice>(); endpoint && ChoiceEndpointIdsMatch(endpoint.EndpointDeviceId(), key))
            {
                return static_cast<int32_t>(i);
            }
        }

        return -1;
    }

    // The readers and selectors below take any list with Items, SelectedItem and SelectedIndex:
    // a ComboBox or ListView, and also RadioButtons, which isn't a Selector.
    template <typename TBox>
    int32_t SelectedChoiceValue(
        _In_ TBox const& box,
        _In_ int32_t fallback)
    {
        return ChoiceValue(box.SelectedItem(), fallback);
    }

    template <typename TBox>
    winrt::hstring SelectedChoiceKey(_In_ TBox const& box)
    {
        return ChoiceKey(box.SelectedItem());
    }

    template <typename TBox>
    winrt::hstring SelectedChoiceDisplayName(_In_ TBox const& box)
    {
        return ChoiceDisplayName(box.SelectedItem());
    }

    // Selects the choice with this value. Returns false, and leaves the selection alone, when
    // there isn't one.
    template <typename TBox>
    bool SelectChoiceByValue(
        _In_ TBox const& box,
        _In_ int32_t value)
    {
        auto const index = FindChoiceByValue(box.Items(), value);

        if (index < 0)
        {
            return false;
        }

        box.SelectedIndex(index);
        return true;
    }

    template <typename TBox>
    bool SelectChoiceByKey(
        _In_ TBox const& box,
        _In_ std::wstring_view key)
    {
        auto const index = FindChoiceByKey(box.Items(), key);

        if (index < 0)
        {
            return false;
        }

        box.SelectedIndex(index);
        return true;
    }

    // Shows each EndpointChoice with its image beside its name, as the endpoint pickers in the
    // XAML pages do. Call it on the UI thread: a template belongs to the thread that made it.
    inline void ShowEndpointImages(_In_ winrt::Microsoft::UI::Xaml::Controls::ItemsControl const& list)
    {
        // The accessible name has to be on the template root, or a screen reader announces
        // nothing for the item.
        static constexpr wchar_t templateXaml[] =
            L"<DataTemplate xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\">"
            L"<Grid ColumnSpacing=\"8\" Margin=\"0,2,0,2\" AutomationProperties.Name=\"{Binding DisplayName}\">"
            L"<Grid.ColumnDefinitions><ColumnDefinition Width=\"Auto\" /><ColumnDefinition Width=\"*\" /></Grid.ColumnDefinitions>"
            L"<Image Grid.Column=\"0\" Width=\"20\" Height=\"20\" VerticalAlignment=\"Center\" Source=\"{Binding ImageSource}\" Visibility=\"{Binding ImageVisibility}\" />"
            L"<TextBlock Grid.Column=\"1\" VerticalAlignment=\"Center\" TextTrimming=\"CharacterEllipsis\" Text=\"{Binding DisplayName}\" />"
            L"</Grid>"
            L"</DataTemplate>";

        list.ItemTemplate(winrt::Microsoft::UI::Xaml::Markup::XamlReader::Load(templateXaml).as<winrt::Microsoft::UI::Xaml::DataTemplate>());
    }
}
