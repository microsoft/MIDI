// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Ghost notes (October 22, Pete): with "Other tracks" on, the piano roll shows what the other
// tracks that would be heard play while the edited clip plays on the timeline, faintly and in
// each track's color, behind the clip's own notes. Only the timeline: a clip that's only in the
// launcher has no one place in time to compare with.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "SequenceMerge.h"

namespace winrt::midisequencer::implementation
{
    std::optional<seq::Placement> MainWindow::EditorPlacement() const noexcept
    {
        if (auto const tab = m_clipEditors.Find(m_document.Id(), m_editorClipId))
        {
            if (auto const placed = tab->PlaybackPlacement(m_doc)) { return *placed; }
        }
        return std::nullopt;
    }

    void MainWindow::UpdateGhostNotes() noexcept
    {
        try
        {
            auto const on = seq::AppSettings::Current().GhostNotes();

            if (EditorGhostToggle().IsChecked().GetBoolean() != on)
            {
                EditorGhostToggle().IsChecked(on);
            }

            auto const where = EditorPlacement();

            // The roll counts bars and follows meter changes from where the clip sits in the song.
            m_roll.SetSongStart(where.has_value() ? where->Tick : 0);

            auto const placed = on ? where : std::nullopt;

            auto key = !placed.has_value() ? std::wstring{} :
                std::to_wstring(m_version) + L"|" + m_editorClipId + L"|" + m_editorTrackId + L"|" + std::to_wstring(placed->Tick) + L"|" +
                std::to_wstring(seq::PlacementLength(m_doc, *placed));

            if (key == m_ghostKey)
            {
                return;
            }

            m_ghostKey = std::move(key);

            std::vector<seq::PianoRoll::Ghost> ghosts{};

            if (placed.has_value())
            {
                auto const from = placed->Tick;
                auto const to = from + seq::PlacementLength(m_doc, *placed);

                for (auto const& other : seq::NotesOtherTracksPlay(m_doc, m_editorTrackId, from, to))
                {
                    auto const tint = seq::FromRgb(other.Color);

                    for (auto const& note : other.Notes)
                    {
                        ghosts.push_back(seq::PianoRoll::Ghost{ note.Tick, note.Length, note.Number, tint });
                    }
                }
            }

            m_roll.SetGhosts(std::move(ghosts));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to find the other tracks' notes.")
    }

    _Use_decl_annotations_
    void MainWindow::OnEditorGhostClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            seq::AppSettings::Current().GhostNotes(EditorGhostToggle().IsChecked().GetBoolean());
            m_ghostKey = L"-";
            InvalidateEditor();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show or hide the other tracks' notes.")
    }
}
