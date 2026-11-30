// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The circle of fifths as a wheel: the twelve major keys round the outside, their relative minors
// inside, the chosen key lit, and the keys next to it (its IV and V, and its relative) lit more
// softly. Click a key, or use the arrow keys: left and right go round the circle, up chooses the
// major ring and down the minor one.

#include "ChordTheory.h"

namespace midimultitool::ui
{
    class FifthsWheel
    {
    public:
        static constexpr double Size = 440.0;

        FifthsWheel(_In_ winrt::hstring const& name, _In_ std::function<void(::midiapp::MusicKey const&)> const& changed);
        FifthsWheel(FifthsWheel const&) = delete;
        FifthsWheel& operator=(FifthsWheel const&) = delete;

        xaml::FrameworkElement Root() const noexcept { return m_host; }

        // The key's place on the wheel; a mode or other scale goes to the major or minor key it
        // sounds like. Doesn't call the handler.
        void Select(_In_ ::midiapp::MusicKey const& key);
        ::midiapp::MusicKey Selected() const noexcept;

        // After the theme changes.
        void Paint();

    private:
        void Choose(_In_ int32_t position, _In_ bool minor);

        controls::ContentControl m_host{ nullptr };
        controls::Canvas m_canvas{ nullptr };
        std::array<xaml::Shapes::Path, 12> m_major{};
        std::array<xaml::Shapes::Path, 12> m_minor{};
        std::array<controls::TextBlock, 12> m_majorText{};
        std::array<controls::TextBlock, 12> m_majorSignature{};
        std::array<controls::TextBlock, 12> m_minorText{};
        controls::TextBlock m_centerName{ nullptr };
        controls::TextBlock m_centerDetail{ nullptr };

        // where on the circle, 0 at the top for C, going clockwise by fifths
        int32_t m_position{ 0 };
        bool m_minorRing{ false };
        std::function<void(::midiapp::MusicKey const&)> m_changed{};
    };
}
