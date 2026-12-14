// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Keep played notes in the key (design section 78, idea 11 of section 66.3). The rules are in
// KeepPlayedNotes.h; this is the window's part.
//
// - Track setup's Recording section has "Keep played notes in": Off, The key or The chord. It's
//   saved with the track, and changing it is an undo step.
// - Notes played on the track's source are moved before echo, recording, Capture and the
//   track's held-keys arpeggiator (OnSourceMessage and FeedArpeggiators). Keys taken by the
//   transpose source or a live controller never get this far.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "ChoiceList.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    void MainWindow::FillKeepNotesChoices(seq::KeepNotesIn selected)
    {
        auto const combo = KeepNotesCombo();
        auto const items = combo.Items();

        if (items.Size() != 3)
        {
            items.Clear();
            midiapp::AppendChoice(items, res::GetString(L"KeepNotesOff"), static_cast<int32_t>(seq::KeepNotesIn::Off));
            midiapp::AppendChoice(items, res::GetString(L"KeepNotesKey"), static_cast<int32_t>(seq::KeepNotesIn::Key));
            midiapp::AppendChoice(items, res::GetString(L"KeepNotesChord"), static_cast<int32_t>(seq::KeepNotesIn::Chord));
        }

        if (!midiapp::SelectChoiceByValue(combo, static_cast<int32_t>(selected)))
        {
            midiapp::SelectChoiceByValue(combo, static_cast<int32_t>(seq::KeepNotesIn::Off));
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnKeepNotesChanged(foundation::IInspectable const&, controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_inspectorUpdating || m_inspectorTrackId.empty())
            {
                return;
            }

            auto const value = midiapp::SelectedChoiceValue(KeepNotesCombo(), -1);

            if (value < static_cast<int32_t>(seq::KeepNotesIn::Off) || value > static_cast<int32_t>(seq::KeepNotesIn::Chord))
            {
                return;
            }

            auto const keep = static_cast<seq::KeepNotesIn>(value);
            auto const id = m_inspectorTrackId;
            auto const track = seq::FindTrack(m_doc, id);

            if (track == nullptr || track->IsFolder || track->Source.KeepNotes == keep)
            {
                return;
            }

            // Keys held now keep the note they went to until they're let go.
            EditTracks(std::wstring{ res::GetString(L"UndoKeepNotes") }, [&](seq::Sequence& doc)
            {
                if (auto t = seq::FindTrack(doc, id); t != nullptr)
                {
                    t->Source.KeepNotes = keep;
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change which notes the track keeps played notes in.")
    }

    void MainWindow::UpdateKeepingNotes() noexcept
    {
        try
        {
            auto keeping{ false };

            seq::ForEachTrack(m_doc, [&keeping](seq::Track const& track, size_t)
            {
                keeping = !track.IsFolder && track.Source.KeepNotes != seq::KeepNotesIn::Off;
                return !keeping;
            });

            m_keepingNotes = keeping;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update which tracks keep played notes in the key.")
    }

    _Use_decl_annotations_
    std::optional<seq::PlayedHarmony> MainWindow::PlayedHarmonyFor(uint64_t timestamp, uint32_t const* words, uint8_t wordCount) const noexcept
    {
        try
        {
            if (!m_keepingNotes || m_engine == nullptr || words == nullptr || wordCount == 0)
            {
                return std::nullopt;
            }

            auto const type = words[0] >> 28;
            auto const status = (words[0] >> 20) & 0x0F;

            // A note off goes where its note on went, so only these need the key and chord.
            auto const asks = type == 0x2
                ? (status == 0x9 && (words[0] & 0x7F) != 0) || status == 0xA
                : type == 0x4 && wordCount >= 2 && (status == 0x0 || status == 0x1 || status == 0x6 || status == 0x9 || status == 0xA || status == 0xF);

            if (!asks)
            {
                return std::nullopt;
            }

            return m_engine->PlayedHarmonyAt(timestamp);
        }
        catch (...)
        {
            return std::nullopt;
        }
    }
}
