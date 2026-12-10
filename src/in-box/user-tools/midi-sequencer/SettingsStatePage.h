// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "SettingsView.h"

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace midisequencer
{
    struct SettingsStatePageHost
    {
        // Adds the page's controls to panel. The page calls saved after it keeps a change, so it
        // isn't drawn again for its own change. What Build returns lives until the page is drawn
        // again: the page's controls hold only weak references to it.
        std::function<std::shared_ptr<void>(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& panel, std::function<void()> saved)> Build;

        // Everything the page shows that can change while it's open, as one string: the devices
        // that are here, what the sequence uses, the PC's choices and the colors it draws with.
        std::function<std::wstring()> Shows;
    };

    // A Settings page the main window draws from its own state rather than from settings rows:
    // Studio setup, and Clock and sync. It's drawn again when what it shows changes, after the
    // event that changed it. UI thread only.
    class SettingsStatePage final : public settingskit::ui::CustomTab, public std::enable_shared_from_this<SettingsStatePage>
    {
    public:
        SettingsStatePage(_Inout_ settingskit::ui::SettingsPage& page, _In_ SettingsStatePageHost host);

        void Build() override;
        bool ShowsResetTab() const override { return false; }

        // What the page shows may have changed. Looks after the event being handled, once for a
        // burst of calls, and draws the page again when it did. A page that isn't on screen looks
        // when it's shown again.
        void CheckLater() noexcept;

    private:
        void Check();
        void Saved() noexcept;

        std::weak_ptr<settingskit::ui::SettingsPage> m_page;
        SettingsStatePageHost m_host;
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_panel{ nullptr };
        std::shared_ptr<void> m_built{};
        std::wstring m_shown{};
        uint64_t m_generation{ 0 };
        bool m_checkQueued{ false };
    };
}
