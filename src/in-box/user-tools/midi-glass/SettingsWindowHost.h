// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Settings window: one for the whole app, a window of its own like Windows MIDI Sequencer's.
// midiapp::ToolSettingsWindow is the window; this gives it Glass's rows, commands and keys, and
// hands each change to the library and the layout editors through App.

#pragma once

#include <filesystem>

#include "ToolSettingsWindow.h"

namespace midiglass
{
    // The customer's keyboard shortcuts: %LOCALAPPDATA%\Microsoft\MIDI Glass\Keyboard shortcuts.json.
    // Empty when that folder can't be found.
    std::filesystem::path ShortcutsFile();

    class SettingsWindowHost final : public ::midiapp::ToolSettingsWindow
    {
    public:
        SettingsWindowHost();
    };
}
