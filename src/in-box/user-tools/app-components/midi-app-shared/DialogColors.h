// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "PopupBackdrop.h"

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.UI.ViewManagement.h>

namespace midiapp
{
    // Dialogs in the window's colors. A ContentDialog opens in a layer of its own, outside the
    // window's content, so the window's fill never reaches it, and WinUI fills it with its own
    // gray. This puts the dialog's two fills, the dialog itself and the strip with its buttons, in
    // the app's resources, worked out the way the pop-ups are (PopupBackdrop.h), so a dialog shows
    // the color the customer picked in Appearance, and matches the menus and lists.
    //
    // They're for the theme the window shows, and change with it. A dialog takes its text from the
    // window's theme but looks its fills up in the app's, so fills kept in the app's theme
    // dictionaries came out light under light text in a dark window. The strip with the buttons is
    // a shade deeper than the rest, as WinUI's is. High contrast keeps WinUI's own colors. Over Mica
    // or Acrylic the picked color counts in full, unlike for the pop-ups beside the window, because
    // Mica shows the pick as the window's color and a dialog sits right on it.
    //
    // Call it once the window's chrome is set up, whenever the window's theme changes, and after
    // the theme, backdrop or color is applied again. It reads the window's color from the last
    // WindowChrome apply, so that has to come first. A dialog that's open changes with it.
    namespace details
    {
        inline constexpr wchar_t DialogSurfaceKey[]{ L"ContentDialogTopOverlay" };
        inline constexpr wchar_t DialogButtonStripKey[]{ L"ContentDialogBackground" };

        inline void SetDialogBrush(
            _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& resources,
            _In_ wchar_t const* key,
            winrt::Windows::UI::Color color)
        {
            namespace xaml = winrt::Microsoft::UI::Xaml;

            auto const boxed = winrt::box_value(key);

            if (auto const brush = resources.TryLookup(boxed).try_as<xaml::Media::SolidColorBrush>(); brush != nullptr && resources.HasKey(boxed))
            {
                brush.Color(color);
            }
            else
            {
                resources.Insert(boxed, xaml::Media::SolidColorBrush{ color });
            }
        }
    }

    // The root is the window's root element, which says which theme the dialogs are drawn in.
    inline void ColorDialogs(_In_ winrt::Microsoft::UI::Xaml::FrameworkElement const& root) noexcept
    {
        try
        {
            namespace xaml = winrt::Microsoft::UI::Xaml;

            auto const resources = xaml::Application::Current().Resources();

            if (winrt::Windows::UI::ViewManagement::AccessibilitySettings{}.HighContrast())
            {
                for (auto const key : { details::DialogSurfaceKey, details::DialogButtonStripKey })
                {
                    if (resources.HasKey(winrt::box_value(key)))
                    {
                        resources.Remove(winrt::box_value(key));
                    }
                }

                return;
            }

            auto const dark = root.ActualTheme() == xaml::ElementTheme::Dark;
            auto const surface = details::MenuColorOver(details::WindowColor(dark, true), dark);
            auto const strip = details::Mix(surface, winrt::Windows::UI::Color{ 255, 0, 0, 0 }, dark ? 0.18 : 0.035);

            details::SetDialogBrush(resources, details::DialogSurfaceKey, surface);
            details::SetDialogBrush(resources, details::DialogButtonStripKey, strip);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }
}
