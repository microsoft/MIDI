// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Small pictures of a chord: a chord box, the way a chord chart draws a shape on the neck (low
// string on the left, the nut at the top, an x over a string that isn't played and an o over an
// open one), and a short keyboard with the chord's keys lit. And of a key: a treble staff with
// its key signature. Windows MIDI Multitool and Windows MIDI Sequencer both draw chords and keys
// with these, so they look the same in both.

#include <functional>
#include <string>
#include <vector>

#include "StringInstruments.h"

namespace midiapp
{
    // A brush from the app's theme by its key, such as TextFillColorPrimaryBrush. Each app passes
    // its own, so the pictures follow the theme the customer picked for that app.
    using BrushByKey = std::function<winrt::Microsoft::UI::Xaml::Media::Brush(wchar_t const*)>;

    // The shape as a chord box, about 96 by 120. name is read by screen readers.
    winrt::Microsoft::UI::Xaml::FrameworkElement MakeChordBox(
        _In_ StringTuningInfo const& tuning,
        _In_ Voicing const& voicing,
        _In_ winrt::hstring const& name,
        _In_ BrushByKey const& brush);

    // Two octaves of keys from the C below the lowest note, with these notes lit and the lowest
    // one in the bass color. About 168 by 44.
    winrt::Microsoft::UI::Xaml::FrameworkElement MakeMiniKeyboard(
        _In_ std::vector<uint8_t> const& notes,
        _In_ winrt::hstring const& name,
        _In_ BrushByKey const& brush);

    // A treble staff with a key signature: sharps when accidentals is above 0 and flats when it's
    // below, up to 7 either way, in the order and on the lines and spaces music uses. Every key
    // gets the same size, about 90 by 55, so a row of them lines up. name is read by screen
    // readers. The clef is Segoe UI Symbol's, which every Windows has.
    winrt::Microsoft::UI::Xaml::FrameworkElement MakeKeySignatureStaff(
        _In_ int32_t accidentals,
        _In_ winrt::hstring const& name,
        _In_ BrushByKey const& brush);

    // "x32010": the frets low string first, as guitarists write a shape in a line of text.
    std::wstring ShapeText(_In_ Voicing const& voicing);
}
