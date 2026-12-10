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
    // What a page's controls are, while it's built.
    class SettingsStateContent
    {
    public:
        virtual ~SettingsStateContent() = default;

        // The page is about to be drawn again for a change made somewhere else. Keeps what's been
        // chosen or typed and not kept yet, and returns what can't be kept, such as a choice with
        // a problem, for the new controls to show. Called after the event that made the change,
        // while the controls are still on screen.
        virtual std::shared_ptr<void> Settle() = 0;

        // Whether Settle would keep something: a choice waiting to be kept, or text typed and
        // not entered. Only looks, so Edit > Undo and Redo can ask whenever they're shown.
        virtual bool HasUnkept() const = 0;
    };

    struct SettingsStatePageHost
    {
        // Adds the page's controls to panel, showing draft if there is one: what the last
        // build's Settle returned. The page calls saved after it keeps a change, so it isn't
        // drawn again for its own change. What Build returns lives until the page is drawn again:
        // the page's controls hold only weak references to it.
        std::function<std::shared_ptr<SettingsStateContent>(
            winrt::Microsoft::UI::Xaml::Controls::StackPanel const& panel,
            std::shared_ptr<void> const& draft,
            std::function<void()> saved)> Build;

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

        // Keeps what's been chosen or typed and not kept yet, without drawing the page again:
        // before Undo or Redo, so what they take back is the newest change.
        void Settle() noexcept;

        // Whether Settle would keep something. Changes nothing.
        bool HasUnkept() const noexcept;

    private:
        void Check();
        void Saved() noexcept;

        std::weak_ptr<settingskit::ui::SettingsPage> m_page;
        SettingsStatePageHost m_host;
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_panel{ nullptr };
        std::shared_ptr<SettingsStateContent> m_built{};

        // What the last build's Settle returned, for the next build.
        std::shared_ptr<void> m_draft{};
        std::wstring m_shown{};
        uint64_t m_generation{ 0 };
        bool m_checkQueued{ false };
    };
}
