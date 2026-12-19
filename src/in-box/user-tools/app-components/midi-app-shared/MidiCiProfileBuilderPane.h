// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The MIDI-CI Profile Builder's pane, built in code so every tool can host the same one. MIDI
// Patchbay shows it as a docking pane and MIDI Explorer in a window of its own. The host
// supplies the instruments to pick from, a way to listen to one, a way to send it one message,
// and, in Patchbay, a preview and an Apply action.
//
// Its words come from the host's own Resources.resw, by the keys that start CiBuilder.

#include "MidiCiProfileBuilder.h"

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace midiapp::ci::builder
{
    struct BuilderEndpoint
    {
        std::wstring Name{};

        // Empty for a device saved in a patch that isn't connected now. Learn and Try a value
        // need one.
        std::wstring EndpointDeviceId{};
        std::wstring ImagePath{};

        // The host's own key for the instrument. Patchbay uses the patch's endpoint node id;
        // Explorer uses the endpoint device id.
        std::wstring Key{};

        // The endpoint speaks the MIDI 2.0 protocol, so Try a value sends a 32-bit value.
        bool Midi2{ false };
    };

    struct ApplyOutcome
    {
        bool Succeeded{ false };
        std::wstring Message{};
    };

    // Every callback runs on the UI thread. Any of the optional ones can be left empty.
    struct BuilderHost
    {
        // The window that owns the open and save dialogs.
        std::function<HWND()> WindowHandle{};

        // The instruments to pick from.
        std::function<std::vector<BuilderEndpoint>()> Endpoints{};

        // Starts passing what the instrument sends to BuilderPane::Feed, on the UI thread. false
        // when it can't listen.
        std::function<bool(BuilderEndpoint const&)> StartLearn{};
        std::function<void()> StopLearn{};

        // Sends one message to the instrument, for Try a value.
        std::function<bool(BuilderEndpoint const&, std::vector<uint32_t> const&)> SendOnce{};

        // The host can turn the claim off when another program is picked and back on for the
        // checked one. Patchbay can when its managed proxy works. Change it later with
        // BuilderPane::SetCanPauseClaim.
        bool CanPauseClaim{ false };

        // Where Open and Save start.
        std::function<std::wstring()> DefaultFolder{};

        // Optional. The .midici file the instrument's routes use now for the group (0-15), or
        // empty.
        std::function<std::wstring(BuilderEndpoint const&, uint8_t)> CurrentFile{};

        // Optional. The routes in place for the instrument and group now, so a file that holds
        // only the numbers apps see opens with the instrument's own numbers too.
        std::function<bool(BuilderEndpoint const&, uint8_t, DirectionPlan&, DirectionPlan&)> CurrentRoutes{};

        // Optional. What Apply would change, one line each.
        std::function<std::vector<std::wstring>(BuilderEndpoint const&, ApplyPlan const&)> Preview{};

        // Optional. Puts the plan into effect.
        std::function<ApplyOutcome(BuilderEndpoint const&, ApplyPlan const&)> Apply{};
    };

    struct BuilderState;

    // A handle to one pane. Copies share the pane. Call everything on the UI thread.
    class BuilderPane
    {
    public:
        BuilderPane() noexcept = default;

        // Never throws. An empty handle when the pane can't be built.
        static BuilderPane Create(_In_ BuilderHost host) noexcept;

        explicit operator bool() const noexcept { return m_state != nullptr; }

        winrt::Microsoft::UI::Xaml::FrameworkElement Root() const noexcept;

        // Whole Universal MIDI Packets from the instrument being learned.
        void Feed(_In_ std::span<uint32_t const> words) const noexcept;

        // The host's instruments changed.
        void RefreshEndpoints() const noexcept;

        // Picks the instrument with this host key.
        void SelectEndpoint(_In_ std::wstring_view key) const noexcept;

        // Picks the group, counted from 0.
        void SelectGroup(_In_ uint8_t group) const noexcept;

        // The draft has changes that haven't been saved or applied.
        bool HasUnsavedWork() const noexcept;

        // Opens a .midici file into the draft.
        void OpenFile(_In_ std::wstring const& path) const noexcept;

        // Stops listening, for example when the pane closes.
        void StopLearning() const noexcept;

        // The host said it would listen, and then couldn't.
        void CouldNotListen() const noexcept;

        // The host learned whether it can turn the claim off when another program is picked,
        // for example once a managed proxy is known to work or known not to.
        void SetCanPauseClaim(_In_ bool canPause) const noexcept;

    private:
        explicit BuilderPane(_In_ std::shared_ptr<BuilderState> state) noexcept : m_state{ std::move(state) } {}

        std::shared_ptr<BuilderState> m_state{};
    };
}
