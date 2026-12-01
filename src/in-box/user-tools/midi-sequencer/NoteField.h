// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The note field (comp 11, part B): one control for every note number in the sequencer. It shows
// the name and the number, "E2 52" or "Side stick 37" on a drum field, takes either typed, steps a
// semitone with Up and Down and an octave with Page Up and Page Down, has a keyboard button that
// opens a two-octave keyboard (or a drum list on a drum field), and Listen, which takes the next
// key played on the track's source. MainWindow::MakeNoteField builds it (MainWindowNoteField.cpp);
// the text and the parsing are in NoteFieldText.h.

#include <sal.h>

#include <cstdint>
#include <functional>

#include "ThemePalette.h"

namespace winrt::midisequencer::implementation
{
    struct NoteFieldSpec
    {
        // What the field is for, such as "Mute key". It's the field's name for a screen reader,
        // and the header above it when Header is on.
        winrt::hstring Label{};
        bool Header{ false };

        uint8_t Value{ 60 };

        // Drum names, and the drum list in place of the keyboard.
        bool Drums{ false };

        bool Enabled{ true };
        double Width{ 150 };

        // Takes the focus when it's shown, as in a flyout of its own.
        bool FocusFirst{ false };

        // Each change the person makes, once. The caller makes it one undo step.
        std::function<void(uint8_t)> Changed{};

        // When the text box gets the focus, for a panel that marks the row being worked on.
        std::function<void()> Focused{};
    };

    // Piano keys from first to last, filling width by height, the lit ones in the accent color and
    // the cursor outlined, with each C named. The picker and the Transpose card draw with it.
    void DrawPianoKeys(
        _In_ canvas::CanvasDrawingSession const& ds,
        _In_ ::midisequencer::Palette const& colors,
        _In_ uint8_t first,
        _In_ uint8_t last,
        _In_ float width,
        _In_ float height,
        _In_ std::function<bool(int32_t)> const& lit,
        _In_ int32_t cursor);
}
