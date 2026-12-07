// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Show as played (December 4): a notes clip that follows the song's key plays its notes moved to
// fit the key where they play. The piano roll outlines each moved note where it really plays, for
// the placement the editor shows (EditorPlacement), and for a looping clip the pass the playhead
// is in. The notes come from seq::PlayedNumbers, which calls the same AsPlayed as playback, so
// the picture can't disagree with what's heard. They're worked out again only when the sequence,
// the clip, its placement or the pass changes.

#include "pch.h"
#include "MiddleC.h"
#include "MainWindow.xaml.h"

#include "HarmonyFollow.h"
#include "NoteSpelling.h"
#include "SequenceMerge.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        bool SamePlayed(std::optional<seq::PianoRoll::PlayedNote> const& a, std::optional<seq::PianoRoll::PlayedNote> const& b) noexcept
        {
            if (a.has_value() != b.has_value())
            {
                return false;
            }

            return !a.has_value() || (a->Tick == b->Tick && a->Length == b->Length && a->Written == b->Written && a->Number == b->Number);
        }

        // The note's name spelled in the key where it plays, with the octave the roll uses (C3 = 60).
        std::wstring PlayedName(seq::Sequence const& sequence, uint8_t number, int64_t songTick)
        {
            auto const key = seq::SongKeyAt(sequence, songTick);
            return seq::SpellPitchClass(static_cast<uint8_t>(number % 12), key.has_value() ? &*key : nullptr) + std::to_wstring(midiapp::middlec::NoteOctave(number));
        }

        int64_t PlayedBar(seq::Sequence const& sequence, int64_t songTick)
        {
            static std::vector<seq::MeterChange> const fallback{ seq::MeterChange{} };
            return seq::BarPositionAtTick(sequence.Meter.empty() ? fallback : sequence.Meter, songTick).Bar;
        }
    }

    void MainWindow::UpdatePlayedNotes() noexcept
    {
        try
        {
            auto const clip = m_editorClipId.empty() ? nullptr : seq::FindClip(m_doc, m_editorClipId);
            auto const follows = clip != nullptr && clip->Kind == seq::ClipKind::Notes && seq::ClipFollowsKey(*clip);
            auto const on = seq::AppSettings::Current().ShowAsPlayed();

            auto const visibility = follows ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;

            if (EditorAsPlayedToggle().Visibility() != visibility)
            {
                EditorAsPlayedToggle().Visibility(visibility);
            }

            if (follows && EditorAsPlayedToggle().IsChecked().GetBoolean() != on)
            {
                EditorAsPlayedToggle().IsChecked(on);
            }

            auto const where = follows && on ? EditorPlacement() : std::nullopt;
            int64_t length{ 0 };
            uint64_t pass{ 0 };

            if (where.has_value())
            {
                length = seq::PlacementLength(m_doc, *where);
                pass = seq::ShownPlacementPass(*clip, where->Tick, length, m_position);
            }

            auto key = !where.has_value() ? std::wstring{} :
                std::to_wstring(m_version) + L"|" + m_editorClipId + L"|" + m_editorTrackId + L"|" + std::to_wstring(where->Tick) + L"|" +
                std::to_wstring(length) + L"|" + std::to_wstring(pass);

            if (key == m_playedKey)
            {
                return;
            }

            auto const hadNotes = !m_playedKey.empty();
            m_playedKey = std::move(key);
            m_playedNotes.clear();
            m_playedHover.reset();
            m_playedSeveral = false;
            m_roll.SetPlayedLabel(std::nullopt, {});

            if (where.has_value())
            {
                m_playedPassStart = where->Tick + static_cast<int64_t>(pass) * clip->Length;
                auto const numbers = seq::PlayedNumbers(m_doc, *clip, m_playedPassStart);

                for (size_t i = 0; i < numbers.size() && i < clip->Notes.size(); ++i)
                {
                    auto const& note = clip->Notes[i];

                    if (numbers[i] != note.Number)
                    {
                        m_playedNotes.push_back(seq::PianoRoll::PlayedNote{ note.Tick, note.Length, note.Number, numbers[i] });
                    }
                }

                // The bar goes in the label when the clip plays in more than one place.
                size_t placements{ 0 };

                seq::ForEachTrack(m_doc, [&](seq::Track const& track, size_t)
                {
                    for (auto const& placement : track.Timeline)
                    {
                        if (placement.ClipId == clip->Id)
                        {
                            ++placements;
                        }
                    }

                    return placements < 2;
                });

                m_playedSeveral = placements > 1 || (clip->Loop && length > clip->Length);
            }

            m_roll.SetPlayed(m_playedNotes);

            // The inspector says how a selected note plays, so it follows a new pass while playing.
            if (hadNotes && m_roll.Selection().size() == 1)
            {
                DispatcherQueue().TryEnqueue([weak = get_weak()]()
                {
                    if (auto s = weak.get())
                    {
                        s->UpdateNoteInspector();
                    }
                });
            }
        }
        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to work out how the notes play.")
    }

    _Use_decl_annotations_
    std::optional<std::wstring> MainWindow::PlaysAsText(seq::Note const& note) noexcept
    {
        try
        {
            UpdatePlayedNotes();

            for (auto const& played : m_playedNotes)
            {
                if (played.Tick == note.Tick && played.Length == note.Length && played.Written == note.Number)
                {
                    auto const songTick = m_playedPassStart + played.Tick;
                    auto const name = PlayedName(m_doc, played.Number, songTick);
                    auto const bar = PlayedBar(m_doc, songTick);
                    return std::wstring{ res::FormatString(L"NotePlaysAtFormat", name, bar) };
                }
            }
        }
        catch (...)
        {
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    void MainWindow::UpdatePlayedHover(foundation::Point point) noexcept
    {
        try
        {
            auto const hit = m_roll.HasClip() ? m_roll.PlayedNoteAt(point) : std::nullopt;

            if (SamePlayed(hit, m_playedHover))
            {
                return;
            }

            m_playedHover = hit;

            if (!hit.has_value())
            {
                m_roll.SetPlayedLabel(std::nullopt, {});
            }
            else
            {
                auto const songTick = m_playedPassStart + hit->Tick;
                auto const name = PlayedName(m_doc, hit->Number, songTick);
                auto const bar = PlayedBar(m_doc, songTick);

                // Which placement, by the bar it plays in, when the clip plays in more than one.
                m_roll.SetPlayedLabel(hit, m_playedSeveral ? res::FormatString(L"RollPlaysAsAtFormat", name, bar) : res::FormatString(L"RollPlaysAsFormat", name));
            }

            if (m_editorCanvas != nullptr)
            {
                m_editorCanvas.Invalidate();
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnEditorAsPlayedClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const checked = EditorAsPlayedToggle().IsChecked();
            seq::AppSettings::Current().ShowAsPlayed(checked != nullptr && checked.GetBoolean());
            m_playedKey = L"-";
            UpdatePlayedNotes();
            UpdateNoteInspector();
            InvalidateEditor();
        }
        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to show or hide the notes as played.")
    }
}
