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
        Drag,         // a drag that moves a window is canceled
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

    // How a drag that moves a window ends. The manager itself moves a torn-off window, and a
    // floating window that a drag moves whole (by its only tab, its whole group or a grip such as
    // Settings'), so it knows when Esc ends the drag. Windows' own move loop (a title bar drag)
    // says Esc only by putting the window back where it started.
    enum class DragEnd
    {
        Drop,           // docks on the guide under the pointer, or stays floating where it is
        PutTornOffBack, // Esc: the torn-off panes go back where they were
        PutWindowBack,  // Esc: the window the manager moved whole goes back where it was
        AlreadyBack,    // Esc in Windows' move loop: Windows has put the window back
    };

    struct DragEndState
    {
        bool movedByManager = false;     // the manager moved the window, not Windows' move loop
        bool escape = false;             // the manager's drag: Esc ended it
        bool tornOff = false;            // the drag made the window
        bool backWhereItStarted = false; // Windows' move loop: the window ended where it started
        bool pointerMoved = false;       // Windows' move loop: the pointer moved meanwhile
    };

    DragEnd HowDragEnds(_In_ DragEndState const& state);
}
