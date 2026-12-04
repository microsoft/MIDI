// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The colored pictures beside the pages in the left menu. They're drawn again when the theme,
// high contrast or the display scale changes.

#include "pch.h"
#include "MainWindow.xaml.h"

namespace ui = ::midimultitool::ui;

namespace winrt::midimultitool::implementation
{
    void MainWindow::SetUpNavIcons() noexcept
    {
        try
        {
            m_navIcons.Add(NavGroupMidi2(), ui::NavIcon::Midi2Group);
            m_navIcons.Add(NavMidi2(), ui::NavIcon::Midi2Values);
            m_navIcons.Add(NavTranslate(), ui::NavIcon::Translate);
            m_navIcons.Add(NavGroupNotes(), ui::NavIcon::NotesGroup);
            m_navIcons.Add(NavPitch(), ui::NavIcon::Pitch);
            m_navIcons.Add(NavChords(), ui::NavIcon::Chords);
            m_navIcons.Add(NavFifths(), ui::NavIcon::Fifths);
            m_navIcons.Add(NavChordChart(), ui::NavIcon::ChordChart);
            m_navIcons.Add(NavStrings(), ui::NavIcon::Strings);
            m_navIcons.Add(NavGroupTime(), ui::NavIcon::TimeGroup);
            m_navIcons.Add(NavTempo(), ui::NavIcon::Tempo);
            m_navIcons.Add(NavTimecode(), ui::NavIcon::Timecode);
            m_navIcons.Add(NavWindowsTime(), ui::NavIcon::WindowsTime);
            m_navIcons.Add(NavHistory(), ui::NavIcon::History);

            ApplyNavIcons();

            // moving to a display with another scale
            RootGrid().XamlRoot().Changed([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        if (strong->RootGrid().XamlRoot() &&
                            strong->RootGrid().XamlRoot().RasterizationScale() != strong->m_navIconScale)
                        {
                            strong->ApplyNavIcons();
                        }
                    }
                });

            // Turning high contrast on or off doesn't always change the light or dark theme, so
            // it's watched by itself. The event comes on another thread.
            m_accessibility = winrt::Windows::UI::ViewManagement::AccessibilitySettings{};
            m_highContrastToken = m_accessibility.HighContrastChanged([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        strong->m_dispatcherQueue.TryEnqueue([weak]()
                            {
                                if (auto strong = weak.get())
                                {
                                    strong->ApplyNavIcons();
                                }
                            });
                    }
                });
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to set up the menu pictures.")
    }

    void MainWindow::ApplyNavIcons() noexcept
    {
        try
        {
            auto const root = RootGrid().XamlRoot();
            m_navIconScale = root ? root.RasterizationScale() : 1.0;
            m_navIcons.Apply(RootGrid().ActualTheme(), m_navIconScale);
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to draw the menu pictures.")
    }
}
