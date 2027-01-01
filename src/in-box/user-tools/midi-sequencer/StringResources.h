// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The strings code is shared by every tool. See midi-app-shared\MidiAppStrings.h.

#include "MidiAppStrings.h"

namespace themeengine { struct ThemeDefinition; }

namespace midisequencer
{
    winrt::hstring StyleDescription(_In_ themeengine::ThemeDefinition const& style);

    namespace resources = ::midiapp::resources;
}
