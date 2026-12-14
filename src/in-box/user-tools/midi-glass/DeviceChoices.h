// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "ChoiceList.h"
#include "EndpointCatalog.h"
#include "LayoutModel.h"

namespace midiglass
{
    // Appends a device from the layout's device table to a picker. The entry shows the
    // device's name in the layout, which is what controls refer to it by.
    //
    // A device that is plugged in is an EndpointChoice with its live endpoint device id and
    // picture. One that isn't plugged in keeps the id the layout saved for it. A device the
    // layout matches by name only, and that isn't plugged in, has no id, so it is a NamedChoice
    // keyed by its layout name.
    inline winrt::Windows::Foundation::IInspectable AppendDeviceChoice(
        _In_ winrt::Windows::Foundation::Collections::IVector<winrt::Windows::Foundation::IInspectable> const& items,
        _In_ glass::DeviceEntry const& device)
    {
        // the same lookup the editor's device list uses, so the two agree on what is here
        auto const live = midiapp::EndpointCatalog::Current().Resolve(
            device.Match, device.MatchMode, device.Match.TransportSuppliedEndpointName);

        if (live.has_value())
        {
            return ::midiapp::AppendEndpointOrNamedChoice(items, device.Name, live->EndpointDeviceId, live->ImagePath, device.Name);
        }

        return ::midiapp::AppendEndpointOrNamedChoice(items, device.Name, device.Match.EndpointDeviceId, {}, device.Name);
    }
}
