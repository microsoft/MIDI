// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Help > About: what the app is, and the third-party notices built into it.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "StringResources.h"
#include "resource.h"
#include "AboutDialog.h"

using namespace winrt::Microsoft::UI::Xaml;

namespace resources = ::midipatchbay::resources;

namespace winrt::midipatchbay::implementation
{
    winrt::fire_and_forget MainWindow::ShowAboutAsync()
    {
        auto strong = get_strong();

        try
        {
            auto const root = AskingRoot();

            // One at a time: the command does nothing while it's open.
            if (m_closing || root == nullptr || m_aboutDialog != nullptr)
            {
                co_return;
            }

            ::midiapp::AboutDialogText words{};
            words.Title = resources::GetString(L"AboutTitle");
            words.Body = resources::GetString(L"AboutBody");
            words.NoticesHeading = resources::GetString(L"AboutNoticesHeading");
            words.CloseButton = resources::GetString(L"AboutCloseButton");
            words.NoticesUnavailable = [](std::wstring const& code) { return resources::FormatString(L"AboutNoticesUnavailable", code); };

            auto dialog = ::midiapp::MakeAboutDialog(root, words, IDR_THIRD_PARTY_NOTICES);

            m_aboutDialog = dialog;
            auto forget = wil::scope_exit([this]() noexcept { m_aboutDialog = nullptr; });

            co_await dialog.ShowAsync();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show information about the app.")
    }
}
