// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The MIDI-CI Profile Builder in a window of its own, over MIDI Explorer's window. MIDI Explorer
// doesn't use the windowing library, so this is a plain second window with the same title bar,
// theme and backdrop as the main one. Closing it only hides it, so a draft lasts until MIDI
// Explorer closes.

#include "MidiCiProfileBuilderPane.h"

#include <memory>

namespace midiexplorer
{
    class ProfileBuilderWindow : public std::enable_shared_from_this<ProfileBuilderWindow>
    {
    public:
        ProfileBuilderWindow() = default;
        ~ProfileBuilderWindow() noexcept;

        ProfileBuilderWindow(ProfileBuilderWindow const&) = delete;
        ProfileBuilderWindow& operator=(ProfileBuilderWindow const&) = delete;

        // Makes the window the first time, centered over its owner, and brings it forward every
        // time. The host is used only the first time. False when the window can't be made.
        bool Show(
            _In_ HWND owner,
            _In_ winrt::hstring const& title,
            _In_ midiapp::ci::builder::BuilderHost host) noexcept;

        // Closes the window for good, when MIDI Explorer closes.
        void Close() noexcept;

        // The theme, backdrop or Always on top setting changed.
        void ApplyAppearance() noexcept;

        // Null until the window has been made, and after it closes.
        HWND WindowHandle() const noexcept;

        // An empty handle until the window has been made.
        midiapp::ci::builder::BuilderPane const& Pane() const noexcept { return m_pane; }

    private:
        bool Create(_In_ HWND owner, _In_ winrt::hstring const& title, _In_ midiapp::ci::builder::BuilderHost host);
        void InitializeChrome() noexcept;
        void PlaceOver(_In_ HWND owner) noexcept;
        void BringForward() noexcept;
        void OnClosing(_In_ winrt::Microsoft::UI::Windowing::AppWindowClosingEventArgs const& args) noexcept;
        void OnClosed() noexcept;

        winrt::Microsoft::UI::Xaml::Window m_window{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Grid m_root{ nullptr };
        winrt::Microsoft::UI::Windowing::AppWindow m_appWindow{ nullptr };

        // AppWindow has no weak reference for auto_revoke, so its token is kept.
        winrt::event_token m_closingToken{};

        // The chrome's handlers point at it, so it stays inside this object, which doesn't move.
        midiapp::WindowChrome m_chrome{};

        midiapp::ci::builder::BuilderPane m_pane{};
        bool m_chromeReady{ false };
        bool m_closing{ false };
    };
}
