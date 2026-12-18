// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Help > About: what the app is, and the third-party notices built into it.

#include "pch.h"
#include "EditorWindow.xaml.h"

#include "StringResources.h"
#include "AboutDialog.h"
#include "resource.h"

namespace resources = ::midiglass::resources;

namespace winrt::midiglass::implementation
{
    winrt::fire_and_forget EditorWindow::ShowAboutAsync()
    {
        auto strong = get_strong();

        try
        {
            auto const root = AskingRoot();

            // One dialog at a time: a second ContentDialog on the same window fails to open.
            if (m_closing || m_openDialog != nullptr || root == nullptr)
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

            m_openDialog = dialog.ShowAsync();
            co_await m_openDialog;
            m_openDialog = nullptr;
        }
        catch (...)
        {
            m_openDialog = nullptr;
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to show information about the app.");
        }
    }
}
