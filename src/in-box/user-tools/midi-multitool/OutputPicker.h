// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Where Play sends: a MIDI device, a group, a channel and how hard. Every picker shows the same
// saved choice, so picking a device in one picks it for every Play button in the app.

#include "MidiOutput.h"

namespace midimultitool::ui
{
    class OutputPicker
    {
    public:
        // changed is called after the customer picks something, so the shown messages can follow.
        // With forInput, it's only a device to listen to, with a first choice of not listening.
        OutputPicker(_In_ std::shared_ptr<MidiOutput> const& output, _In_ std::function<void()> const& changed, _In_ bool forInput = false);
        OutputPicker(OutputPicker const&) = delete;
        OutputPicker& operator=(OutputPicker const&) = delete;

        xaml::FrameworkElement Root() const noexcept { return m_root; }

        // Shows the saved choice again, after another picker changed it.
        void Sync();

    private:
        void FillDevices();

        std::shared_ptr<MidiOutput> m_output{};
        std::shared_ptr<std::function<void()>> m_listener{};
        std::function<void()> m_changed{};

        xaml::FrameworkElement m_root{ nullptr };
        controls::ComboBox m_device{ nullptr };
        controls::ComboBox m_group{ nullptr };
        controls::ComboBox m_channel{ nullptr };
        controls::NumberBox m_velocity{ nullptr };

        // the endpoint ids and names behind the device list's items, in order
        std::vector<std::wstring> m_deviceIds{};
        std::vector<winrt::hstring> m_deviceNames{};
        bool m_updating{ false };
        bool m_forInput{ false };
    };
}
