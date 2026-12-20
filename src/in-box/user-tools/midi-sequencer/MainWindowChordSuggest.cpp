// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Help picking chords: Suggest, on the Key and chords row's header and in the Chords window's
// Progressions view, and Fill, which puts a progression on the row. The music theory is in
// HarmonySuggest.cpp and the shared ChordSuggest.cpp, which the tests cover.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "Harmony.h"
#include "HarmonySuggest.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    winrt::hstring MainWindow::KeyDisplayName(seq::KeyChange const& key)
    {
        auto const& scales = KeyScaleNames();
        auto const scaleIndex = static_cast<size_t>(key.Scale);

        return winrt::hstring{ seq::SpellKeyRoot(key.Root, key.Scale) + L" " +
            std::wstring{ scaleIndex < scales.size() ? scales[scaleIndex] : winrt::hstring{} } };
    }

    int64_t MainWindow::SuggestStartTick() const noexcept
    {
        if (m_doc.Harmony && m_selectedChord < m_doc.Harmony->Chords.size())
        {
            return m_doc.Harmony->Chords[m_selectedChord].Tick;
        }

        return m_position;
    }

    _Use_decl_annotations_
    void MainWindow::SuggestChords(int64_t from) noexcept
    {
        try
        {
            if (!m_doc.Harmony)
            {
                return;
            }

            if (m_doc.Harmony->Keys.empty())
            {
                ShowMessage(res::GetString(L"SuggestNeedsKeyMessage"));
                return;
            }

            auto const fill = seq::SuggestChordsToFill(*m_doc.Harmony, m_doc.Meter, from);

            if (fill.empty())
            {
                ShowMessage(res::GetString(L"SuggestNoRoomMessage"));
                return;
            }

            auto const lastTick = fill.back().Tick;

            EditHarmony(res::GetString(L"UndoSuggestChords"), [&fill](seq::HarmonyTrack& harmony)
            {
                for (auto const& chord : fill)
                {
                    seq::PlaceChord(harmony, chord);
                }
            });

            // Select the last one, so Suggest again carries on from there.
            if (m_doc.Harmony)
            {
                for (size_t i = 0; i < m_doc.Harmony->Chords.size(); ++i)
                {
                    if (m_doc.Harmony->Chords[i].Tick == lastTick)
                    {
                        m_selectedChord = i;
                        m_selectedKey = SIZE_MAX;
                    }
                }
            }

            InvalidateArrange();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to suggest chords.")
    }

    _Use_decl_annotations_
    void MainWindow::FillProgression(int64_t tick, size_t progression, size_t rate) noexcept
    {
        try
        {
            if (!m_doc.Harmony || progression >= seq::ProgressionCount || rate > static_cast<size_t>(seq::ProgressionRate::OnePerTwoBars))
            {
                return;
            }

            auto const key = seq::KeyAt(*m_doc.Harmony, tick);

            if (key == nullptr)
            {
                ShowMessage(res::GetString(L"SuggestNeedsKeyMessage"));
                return;
            }

            auto const chords = seq::LayOutProgression(
                static_cast<seq::ProgressionId>(progression), *key, m_doc.Meter, tick, static_cast<seq::ProgressionRate>(rate));

            EditHarmony(res::GetString(L"UndoFillProgression"), [&chords](seq::HarmonyTrack& harmony)
            {
                for (auto const& chord : chords)
                {
                    seq::PlaceChord(harmony, chord);
                }
            });

            m_lastProgression = progression;
            m_lastProgressionRate = rate;
            m_selectedChord = SIZE_MAX;
            m_selectedKey = SIZE_MAX;
            InvalidateArrange();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to fill a progression.")
    }
}
