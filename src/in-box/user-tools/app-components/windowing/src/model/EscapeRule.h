// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Who gets an Esc press in a docking window. Several things use Esc, and only the first one that
// applies gets it, so an Esc meant for a menu or a text box never puts a filled window back.

#pragma once

#include <sal.h>

namespace docking
{
    enum class EscapeOwner
    {
        Switcher,     // the Ctrl+Tab switcher closes
        KeyboardMove, // a keyboard move is canceled
        Drag,         // a torn-off drag is canceled
        Popup,        // a menu, flyout, or dialog box closes
        SlideOut,     // a slid-out collapsed pane slides away
        Editor,       // a text box, rich edit box, or open or editable combo box has focus
        PaneContent,  // the focused pane's content says it uses Esc now
        LeaveFill,    // the window one pane fills gets its other panes back
        Nobody,
    };

    struct EscapeState
    {
        bool switcher = false;
        bool keyboardMove = false;
        bool dragging = false;
        bool popupOpen = false;
        bool slidOut = false;
        bool editorFocused = false;
        bool paneUsesEscape = false;
        bool windowFilled = false;
        bool modifiers = false; // Ctrl, Alt, Shift, or Win is held
    };

    EscapeOwner WhoGetsEscape(_In_ EscapeState const& state);
}
