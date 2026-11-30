// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// A neck to play notes on: a row for each string, top string first as in tab, and a column for
// each fret from the open string up. Each place is a toggle button, so it works with the
// keyboard and a screen reader; one note a string, as on a real instrument. Violin, viola and
// cello have no frets drawn, but their places are still a semitone apart.

#include "StringInstruments.h"

namespace midimultitool::ui
{
    class FretboardView
    {
    public:
        static constexpr int32_t Frets = 15;

        // changed gets the fret of each string, top first, -1 where nothing is played
        FretboardView(_In_ winrt::hstring const& name, _In_ std::function<void()> const& changed);
        FretboardView(FretboardView const&) = delete;
        FretboardView& operator=(FretboardView const&) = delete;

        xaml::FrameworkElement Root() const noexcept { return m_root; }

        // Draws the neck again for another instrument or capo. Clears the notes.
        void SetTuning(_In_ ::midiapp::StringTuningInfo const& tuning, _In_ int32_t capo, _In_ uint8_t middleCOctave);

        // Shows a shape, without calling changed.
        void Show(_In_ ::midiapp::Voicing const& voicing);
        void Clear();

        ::midiapp::Voicing Current() const noexcept { return m_current; }

    private:
        void Build();
        void Toggle(_In_ size_t string, _In_ int32_t fret, _In_ bool on);
        void Refresh();

        controls::Grid m_root{ nullptr };
        controls::Canvas m_lines{ nullptr };
        controls::Grid m_places{ nullptr };
        std::vector<std::vector<controls::Primitives::ToggleButton>> m_buttons{};

        ::midiapp::StringTuningInfo m_tuning{};
        int32_t m_capo{ 0 };
        uint8_t m_middleC{ 3 };
        ::midiapp::Voicing m_current{};
        winrt::hstring m_name{};
        std::function<void()> m_changed{};
        bool m_updating{ false };
    };
}
