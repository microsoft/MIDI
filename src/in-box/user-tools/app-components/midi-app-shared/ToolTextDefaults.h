// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "Appearance.h"

namespace midiapp
{
    // Pane text, and the inputs in panes and dialogs, one size under the windowing library's 14,
    // so values fit compact fields. Help text is one size smaller again (HelpText.h).
    constexpr double ToolPaneTextSize{ 13 };

    // The text defaults every in-box tool built on the windowing library shares, so MIDI Glass,
    // MIDI Patchbay and MIDI Sequencer stay the same. Call once at start-up, before any window opens.
    // A size the user picks in Settings still wins.
    inline void UseToolTextDefaults()
    {
        docking::SetAppFontDefault(docking::FontPlace::PaneText, { L"", ToolPaneTextSize });
    }
}