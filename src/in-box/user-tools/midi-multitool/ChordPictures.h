// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Small pictures of a chord: a chord box, the way a chord chart draws a shape on the neck (low
// string on the left, the nut at the top, an x over a string that isn't played and an o over an
// open one), and a short keyboard with the chord's keys lit.

#include "StringInstruments.h"

namespace midimultitool::ui
{
    // The shape as a chord box, about 96 by 120. name is read by screen readers.
    xaml::FrameworkElement MakeChordBox(
        _In_ ::midiapp::StringTuningInfo const& tuning,
        _In_ ::midiapp::Voicing const& voicing,
        _In_ winrt::hstring const& name);

    // Two octaves of keys from the C below the lowest note, with these notes lit and the lowest
    // one in the bass color. About 168 by 44.
    xaml::FrameworkElement MakeMiniKeyboard(_In_ std::vector<uint8_t> const& notes, _In_ winrt::hstring const& name);

    // "x32010": the frets low string first, as guitarists write a shape in a line of text.
    std::wstring ShapeText(_In_ ::midiapp::Voicing const& voicing);
}
