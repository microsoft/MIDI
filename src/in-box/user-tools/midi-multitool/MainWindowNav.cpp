// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The colored pictures beside the pages in the left menu.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "NavIconPictures.h"

namespace pictures = ::midiapp::navpictures;

namespace winrt::midimultitool::implementation
{
    void MainWindow::SetUpNavIcons() noexcept
    {
        try
        {
            m_navIcons.Add(NavGroupMidi2(), pictures::Midi2Group);
            m_navIcons.Add(NavMidi2(), pictures::Midi2Values);
            m_navIcons.Add(NavUmpFields(), pictures::UmpFields);
            m_navIcons.Add(NavTranslate(), pictures::Translate);
            m_navIcons.Add(NavGroupNotes(), pictures::NotesGroup);
            m_navIcons.Add(NavPitch(), pictures::Pitch);
            m_navIcons.Add(NavChords(), pictures::Chords);
            m_navIcons.Add(NavFifths(), pictures::Fifths);
            m_navIcons.Add(NavChordChart(), pictures::ChordChart);
            m_navIcons.Add(NavStrings(), pictures::Strings);
            m_navIcons.Add(NavGroupTime(), pictures::TimeGroup);
            m_navIcons.Add(NavTempo(), pictures::Tempo);
            m_navIcons.Add(NavTimecode(), pictures::Timecode);
            m_navIcons.Add(NavWindowsTime(), pictures::WindowsTime);
            m_navIcons.Add(NavHistory(), pictures::History);

            m_navIcons.Start(RootGrid());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set up the menu pictures.")
    }
}
