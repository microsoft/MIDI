// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// types outside the consuming app's root namespace get namespace qualified generated headers
#include "MidiAppShared.EndpointChoice.g.h"
#include "ChoiceProperty.h"

namespace winrt::MidiAppShared::implementation
{
    struct EndpointChoice : EndpointChoiceT<EndpointChoice, winrt::Microsoft::UI::Xaml::Data::ICustomPropertyProvider>
    {
        EndpointChoice() = default;

        EndpointChoice(
            _In_ winrt::hstring const& displayName,
            _In_ winrt::hstring const& endpointDeviceId,
            _In_ winrt::hstring const& imagePath) :
            m_displayName(displayName),
            m_endpointDeviceId(endpointDeviceId),
            m_imagePath(imagePath)
        {
        }

        winrt::hstring DisplayName() const noexcept { return m_displayName; }
        winrt::hstring EndpointDeviceId() const noexcept { return m_endpointDeviceId; }
        winrt::hstring ImagePath() const noexcept { return m_imagePath; }

        // built on first use: the stored value is a file path, which will not bind to Image.Source.
        // Decoded at twice the size a list shows it, so it stays sharp up to 200% scaling.
        winrt::Microsoft::UI::Xaml::Media::ImageSource ImageSource() const noexcept
        {
            if (m_imageSource == nullptr && !m_imagePath.empty())
            {
                try
                {
                    constexpr int32_t pixels{ 48 };
                    constexpr std::wstring_view svg{ L".svg" };
                    winrt::Windows::Foundation::Uri const uri{ L"file:///" + m_imagePath };
                    std::wstring_view const path{ m_imagePath };

                    // BitmapImage can't draw SVG, and the transports' default images are SVG.
                    if (path.size() >= svg.size() &&
                        ::CompareStringOrdinal(path.data() + path.size() - svg.size(), static_cast<int>(svg.size()), svg.data(), static_cast<int>(svg.size()), TRUE) == CSTR_EQUAL)
                    {
                        winrt::Microsoft::UI::Xaml::Media::Imaging::SvgImageSource image{};

                        image.RasterizePixelHeight(pixels);
                        image.UriSource(uri);

                        m_imageSource = image;
                    }
                    else
                    {
                        winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage bitmap{};

                        bitmap.DecodePixelHeight(pixels);
                        bitmap.UriSource(uri);

                        m_imageSource = bitmap;
                    }
                }
                catch (...)
                {
                }
            }

            return m_imageSource;
        }

        winrt::Microsoft::UI::Xaml::Visibility ImageVisibility() const noexcept
        {
            return m_imagePath.empty()
                ? winrt::Microsoft::UI::Xaml::Visibility::Collapsed
                : winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        // ICustomPropertyProvider, so WinUI can show, search and name the choice, and so a
        // template loaded at run time can {Binding} to it. See ChoiceProperty.h.
        winrt::Microsoft::UI::Xaml::Data::ICustomProperty GetCustomProperty(_In_ winrt::hstring const& name) const
        {
            using winrt::Windows::Foundation::IInspectable;

            if (name == L"DisplayName")
            {
                return ::midiapp::MakeChoiceProperty<winrt::hstring>(name, [](IInspectable const& target) -> IInspectable
                    {
                        return winrt::box_value(target.as<winrt::MidiAppShared::EndpointChoice>().DisplayName());
                    });
            }

            if (name == L"EndpointDeviceId")
            {
                return ::midiapp::MakeChoiceProperty<winrt::hstring>(name, [](IInspectable const& target) -> IInspectable
                    {
                        return winrt::box_value(target.as<winrt::MidiAppShared::EndpointChoice>().EndpointDeviceId());
                    });
            }

            if (name == L"ImageSource")
            {
                return ::midiapp::MakeChoiceProperty<winrt::Microsoft::UI::Xaml::Media::ImageSource>(name, [](IInspectable const& target) -> IInspectable
                    {
                        return target.as<winrt::MidiAppShared::EndpointChoice>().ImageSource();
                    });
            }

            if (name == L"ImageVisibility")
            {
                return ::midiapp::MakeChoiceProperty<winrt::Microsoft::UI::Xaml::Visibility>(name, [](IInspectable const& target) -> IInspectable
                    {
                        return winrt::box_value(target.as<winrt::MidiAppShared::EndpointChoice>().ImageVisibility());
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
            return winrt::xaml_typename<winrt::MidiAppShared::EndpointChoice>();
        }

    private:
        winrt::hstring m_displayName{};
        winrt::hstring m_endpointDeviceId{};
        winrt::hstring m_imagePath{};
        mutable winrt::Microsoft::UI::Xaml::Media::ImageSource m_imageSource{ nullptr };
    };
}

namespace winrt::MidiAppShared::factory_implementation
{
    struct EndpointChoice : EndpointChoiceT<EndpointChoice, implementation::EndpointChoice>
    {
    };
}
