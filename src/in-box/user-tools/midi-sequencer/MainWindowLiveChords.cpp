// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Chords from the keyboard (design section 69): what the Key and chords row header says while a
// chord played on the transpose keyboard replaces the row's, and going back to the row. The keys
// reach the engine through the transpose source (MainWindowTransposeSource.cpp); LiveChords.h
// names the chord, and the engine plays it (PlaybackEngine's SetLiveChord).

#include "pch.h"
#include "MainWindow.xaml.h"

#include "LiveChords.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    void MainWindow::UpdateLiveChordShown() noexcept
    {
        try
        {
            auto const playing = m_engine != nullptr && m_engine->IsPlaying();
            auto const chord = m_engine != nullptr ? m_engine->LiveChord() : std::nullopt;

            if (chord == m_shownLiveChord && playing == m_shownLiveChordPlaying)
            {
                return;
            }

            // The Add chord block isn't available while the Chords window follows playback.
            if (playing != m_shownLiveChordPlaying && m_pinnedLaneCanvas) { m_pinnedLaneCanvas.Invalidate(); }
            m_shownLiveChord = chord;
            m_shownLiveChordPlaying = playing;
            RebuildHeaders();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the chord from the keyboard.")
    }

    void MainWindow::BackToRowChords() noexcept
    {
        try
        {
            if (m_engine != nullptr)
            {
                m_engine->SetLiveChord(0, std::nullopt, true);
            }

            UpdateLiveChordShown();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to go back to the Key and chords row.")
    }

    winrt::hstring MainWindow::LiveChordHeaderText() const
    {
        if (!m_shownLiveChord.has_value())
        {
            return {};
        }

        auto const name = seq::KeyboardChordName(m_doc, *m_shownLiveChord, m_position);

        // While stopped, it's the chord the next Play starts with.
        return res::FormatString(m_shownLiveChordPlaying ? L"KeyAndChordsPlayingFromKeyboardFormat" : L"KeyAndChordsWaitingFromKeyboardFormat", name);
    }
}
