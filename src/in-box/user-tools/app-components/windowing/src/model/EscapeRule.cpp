// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "EscapeRule.h"

namespace docking
{
    _Use_decl_annotations_
    EscapeOwner WhoGetsEscape(EscapeState const& state)
    {
        // The switcher and a keyboard move take every key while they're up, with Ctrl held or not.
        if (state.switcher)
        {
            return EscapeOwner::Switcher;
        }

        if (state.keyboardMove)
        {
            return EscapeOwner::KeyboardMove;
        }

        if (state.dragging)
        {
            return EscapeOwner::Drag;
        }

        if (state.popupOpen)
        {
            return EscapeOwner::Popup;
        }

        if (state.modifiers)
        {
            return EscapeOwner::Nobody;
        }

        if (state.slidOut)
        {
            return EscapeOwner::SlideOut;
        }

        if (state.editorFocused)
        {
            return EscapeOwner::Editor;
        }

        if (state.paneUsesEscape)
        {
            return EscapeOwner::PaneContent;
        }

        return state.windowFilled ? EscapeOwner::LeaveFill : EscapeOwner::Nobody;
    }
}
