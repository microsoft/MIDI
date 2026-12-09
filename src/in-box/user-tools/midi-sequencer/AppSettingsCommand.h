// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "AppCommandBindings.h"
#include "AppearanceSettings.h"
#include "SettingsStore.h"

namespace midisequencer
{
    inline constexpr wchar_t SettingsUnavailableMessageKey[]{ L"CommandNotAvailableSettings" };

    // The adapter owns history and persistence. The store only notifies the Settings views.
    CommandResult RunSettingsCommand(
        _Inout_ AppearanceSettingsAdapter& adapter,
        _Inout_ settingskit::Store& store,
        _In_ ApplicationCommandRequest const& request);
}
