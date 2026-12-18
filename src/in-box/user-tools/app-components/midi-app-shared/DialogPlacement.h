// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <winrt/Microsoft.UI.h>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Interop.h>

// Where a dialog made in code opens, and how it's set up there, the same way in every tool.
namespace midiapp
{
    // Puts a dialog on a window: that window's XamlRoot, WinUI's current dialog style and the
    // window's own theme. A torn-off window can show a different theme from the main one, and a
    // dialog takes its theme from where it's told to, not from the window it opens over.
    inline void PlaceDialog(
        _In_ winrt::Microsoft::UI::Xaml::Controls::ContentDialog const& dialog,
        _In_opt_ winrt::Microsoft::UI::Xaml::XamlRoot const& root)
    {
        dialog.XamlRoot(root);

        if (auto const style = winrt::Microsoft::UI::Xaml::Application::Current().Resources().TryLookup(
                winrt::box_value(L"DefaultContentDialogStyle")))
        {
            dialog.Style(style.try_as<winrt::Microsoft::UI::Xaml::Style>());
        }

        if (root != nullptr)
        {
            if (auto const content = root.Content().try_as<winrt::Microsoft::UI::Xaml::FrameworkElement>())
            {
                dialog.RequestedTheme(content.ActualTheme());
            }
        }
    }

    // The window a question should open over: the tool's own window that's in the foreground,
    // which may be a pane torn off into a window of its own, or else the main window. hostRoots
    // maps each of the docking library's windows to the root of its content.
    template <typename HostRoots>
    winrt::Microsoft::UI::Xaml::XamlRoot ForegroundXamlRoot(
        _In_opt_ winrt::Microsoft::UI::Xaml::XamlRoot const& main,
        _In_ HostRoots const& hostRoots)
    {
        auto const foreground = ::GetForegroundWindow();

        if (foreground == nullptr)
        {
            return main;
        }

        for (auto const& [id, weak] : hostRoots)
        {
            auto const root = weak.get();

            if (root == nullptr || root.XamlRoot() == nullptr || root.XamlRoot() == main)
            {
                continue;
            }

            auto const xamlRoot = root.XamlRoot();

            if (winrt::Microsoft::UI::GetWindowFromWindowId(xamlRoot.ContentIslandEnvironment().AppWindowId()) == foreground)
            {
                return xamlRoot;
            }
        }

        return main;
    }
}
