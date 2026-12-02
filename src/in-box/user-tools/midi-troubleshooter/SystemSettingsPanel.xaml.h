// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "SystemSettingsPanel.g.h"

#include "../mididiag/mididiag_system_checks.h"

namespace winrt::miditroubleshooter::implementation
{
    struct SystemSettingsPanel : SystemSettingsPanelT<SystemSettingsPanel>
    {
        SystemSettingsPanel();

        // What the Overview shows: each problem and each setting to review, already in words.
        struct Summary
        {
            struct Item
            {
                ::mididiag::checks::Severity Level{ ::mididiag::checks::Severity::Info };
                winrt::hstring Text{};
            };

            std::vector<Item> Items{};
        };

        // What the page needs from the window it's in.
        struct Host
        {
            // after every check, on the UI thread
            std::function<void(Summary const&)> Checked{};
        };

        void Initialize(_In_ Host host) noexcept;

        // Runs the checks in the background and fills the page. The Overview starts it when the
        // app opens, and Refresh starts it again.
        void Refresh() noexcept;

        // the window is closing
        void Shutdown() noexcept;

        void OnRefreshClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // the text for one finding, in the customer's language
        static winrt::hstring FindingText(_In_ ::mididiag::checks::Finding const& finding) noexcept;

    private:
        winrt::fire_and_forget RefreshAsync() noexcept;

        void ShowFindings(_In_ std::vector<::mididiag::checks::Finding> const& findings) noexcept;
        void ShowPower(_In_ ::mididiag::checks::PowerSettings const& power) noexcept;

        Host m_host{};
        bool m_initialized{ false };
        bool m_busy{ false };
        bool m_closing{ false };
    };
}

namespace winrt::miditroubleshooter::factory_implementation
{
    struct SystemSettingsPanel : SystemSettingsPanelT<SystemSettingsPanel, implementation::SystemSettingsPanel>
    {
    };
}
