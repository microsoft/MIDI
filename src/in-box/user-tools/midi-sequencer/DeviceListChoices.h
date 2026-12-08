// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The items in a device list (MainWindow::FillEndpointCombo), and what a chosen one means. Each
// device that's here is an EndpointChoice with its endpoint device id. None, first, and a saved
// device that isn't here, last, aren't endpoints, so they're NamedChoice items with these values.
// The saved one is keyed by its saved name.

#include "SequenceModel.h"

namespace midisequencer
{
    inline constexpr int32_t NoEndpointChoice{ 0 };
    inline constexpr int32_t SavedEndpointChoice{ 1 };

    inline bool IsSavedEndpointChoice(_In_ winrt::Windows::Foundation::IInspectable const& item)
    {
        auto const named = item.try_as<winrt::MidiAppShared::NamedChoice>();
        return named != nullptr && named.Value() == SavedEndpointChoice;
    }

    // The endpoint a device list's item means: the device, the saved endpoint for the entry that
    // stands for it, or nothing for None.
    inline EndpointRef EndpointFromChoice(
        _In_ winrt::Windows::Foundation::IInspectable const& item,
        _In_ EndpointRef const& saved)
    {
        if (auto const endpoint = item.try_as<winrt::MidiAppShared::EndpointChoice>(); endpoint != nullptr)
        {
            return EndpointRef{ std::wstring{ endpoint.DisplayName() }, std::wstring{ endpoint.EndpointDeviceId() } };
        }

        return IsSavedEndpointChoice(item) ? saved : EndpointRef{};
    }
}
