// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The colored pictures beside the pages in the left menu, drawn the way Windows Settings draws
// its own. Each one is an SVG with a few colors picked for the light or dark theme. In high
// contrast the menu keeps the one-color icons from MainWindow.xaml instead, because those follow
// the system colors.

namespace midimultitool::ui
{
    enum class NavIcon
    {
        Midi2Group,
        Midi2Values,
        Translate,
        NotesGroup,
        Pitch,
        Chords,
        Fifths,
        ChordChart,
        Strings,
        TimeGroup,
        Tempo,
        Timecode,
        WindowsTime,
        History,
    };

    class NavIcons
    {
    public:
        // Remembers the item's icon from the XAML as its high contrast icon.
        void Add(_In_ controls::NavigationViewItem const& item, _In_ NavIcon icon);

        // Puts the colored icons on the items, or the one-color ones in high contrast. The scale
        // is the window's rasterization scale, so the pictures are drawn at the size they show.
        void Apply(_In_ xaml::ElementTheme theme, _In_ double scale);

        static bool IsHighContrast() noexcept;

    private:
        struct Entry
        {
            controls::NavigationViewItem Item{ nullptr };
            controls::IconElement HighContrastIcon{ nullptr };
            NavIcon Icon{};
        };

        std::vector<Entry> m_entries{};
    };
}
