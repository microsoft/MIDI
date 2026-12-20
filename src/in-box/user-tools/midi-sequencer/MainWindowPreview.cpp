// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Preview tool (#1377). In the clip editor, Preview joins Select, Draw and Erase (P): pressing
// and dragging plays every note of the clip sounding at the pointer's time, on the track's
// destination, and never changes the clip. On the track view's ruler, Ctrl+drag does the same for
// every track that can be heard (not Alt, which drags the playhead off the grid). Moving to another
// time stops the notes no longer under the pointer and starts the new ones. Letting go, losing the
// pointer, changing tools, closing or changing the clip, and closing the window stop every note a
// preview started (seq::PreviewVoices keeps the list).
//
// Also Play notes when selecting or moving them, a setting on the piano roll's view strip: a
// click on a note plays it briefly, and dragging it to another pitch plays each new pitch.
//
// Like clicking the piano keys, previews play whether or not the sequence is playing.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double TicksPerFourFourBar = static_cast<double>(seq::TicksPerQuarterNote * 4);

        // How long a note heard while selecting or moving it sounds.
        constexpr uint64_t HeardNoteMilliseconds = 250;
    }

    _Use_decl_annotations_
    void ClipEditorController::OnEditorPreviewClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        UseRollTool(seq::RollTool::Preview);
    }

    _Use_decl_annotations_
    void MainWindow::SendPreviewVoice(seq::PreviewVoice const& voice, bool on) noexcept
    {
        try
        {
            seq::Note value{};
            value.Number = voice.Number;
            value.Channel = static_cast<uint8_t>(std::max<int8_t>(0, voice.Destination.Channel) & 0x0F);
            value.Velocity = voice.Velocity;
            value.ReleaseVelocity = 0x8000;

            uint32_t words[2]{};

            if (on)
            {
                seq::BuildNoteOn(value, voice.Destination.Group, words);
            }
            else
            {
                seq::BuildNoteOff(value, voice.Destination.Group, words);
            }

            SendNow(voice.Destination, words, 2);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play a previewed note.")
    }

    // ---------------------------------------------------------------- the clip editor

    _Use_decl_annotations_
    void ClipEditorController::StartEditorPreview(foundation::Point position) noexcept
    {
        m_editorPreviewing = true;
        MoveEditorPreview(position);
    }

    _Use_decl_annotations_
    void ClipEditorController::MoveEditorPreview(foundation::Point position) noexcept
    {
        auto const send = [this](seq::PreviewVoice const& voice, bool on) { App().SendPreviewVoice(voice, on); };

        try
        {
            if (!m_editorPreviewing)
            {
                return;
            }

            auto const clip = seq::FindClip(App().m_doc, ClipId());
            auto const track = EditorTrack();
            std::vector<seq::PreviewVoice> voices{};

            if (clip != nullptr && track != nullptr && !track->Destination.Endpoint.IsEmpty() && m_roll.HasClip())
            {
                auto const tick = static_cast<int64_t>(std::floor(m_roll.TickAtX(position.X)));
                seq::AddVoices(track->Destination, seq::NotesSoundingInClip(*clip, tick), seq::MaximumClipPreviewNotes, voices);
            }

            m_editorPreview.Play(voices, seq::MaximumClipPreviewNotes, send);
        }
        catch (...)
        {
            // Whatever went wrong, nothing is left sounding.
            m_editorPreview.StopAll(send);
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to preview the notes under the pointer.");
        }
    }

    void ClipEditorController::StopEditorPreview() noexcept
    {
        m_editorPreviewing = false;
        m_editorPreview.StopAll([this](seq::PreviewVoice const& voice, bool on) { App().SendPreviewVoice(voice, on); });
    }

    // ---------------------------------------------------------------- the track view's ruler

    _Use_decl_annotations_
    void MainWindow::StartSongPreview(double x) noexcept
    {
        m_songPreviewing = true;
        MoveSongPreview(x);
    }

    _Use_decl_annotations_
    void MainWindow::MoveSongPreview(double x) noexcept
    {
        auto const send = [this](seq::PreviewVoice const& voice, bool on) { SendPreviewVoice(voice, on); };

        try
        {
            if (!m_songPreviewing)
            {
                return;
            }

            auto const tick = std::max<int64_t>(0, static_cast<int64_t>((x + m_scrollX) / (m_barWidth / TicksPerFourFourBar)));
            m_songPreview.Play(seq::SongVoicesAt(m_doc, tick, seq::MaximumSongPreviewNotes), seq::MaximumSongPreviewNotes, send);
        }
        catch (...)
        {
            m_songPreview.StopAll(send);
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to preview the notes under the pointer.");
        }
    }

    void MainWindow::StopSongPreview() noexcept
    {
        m_songPreviewing = false;
        m_songPreview.StopAll([this](seq::PreviewVoice const& voice, bool on) { SendPreviewVoice(voice, on); });
    }

    void MainWindow::StopAllPreviews() noexcept
    {
        StopEditorPreview();
        for (auto const& pane : m_editorPanes) { pane->StopEditorPreview(); }
        StopSongPreview();
        StopChordsPreview();
    }

    // ---------------------------------------------------------------- hearing notes as they're picked

    void ClipEditorController::HearHeldNote() noexcept
    {
        try
        {
            if (!seq::AppSettings::Current().HearRollNotes())
            {
                return;
            }

            auto const held = m_roll.HeldNote();

            if (!held.has_value() || (m_heardNote.has_value() && *m_heardNote == held->Number))
            {
                return;
            }

            m_heardNote = held->Number;

            auto const track = EditorTrack();

            if (track == nullptr || track->Destination.Endpoint.IsEmpty())
            {
                return;
            }

            auto value = *held;
            value.Velocity = std::max<uint16_t>(value.Velocity, 1);
            value.ReleaseVelocity = 0x8000;

            uint32_t on[2]{};
            uint32_t off[2]{};
            seq::BuildNoteOn(value, track->Destination.Group, on);
            seq::BuildNoteOff(value, track->Destination.Group, off);

            App().SendNow(track->Destination, on, 2);

            // The note off goes now as well, for the service to send a moment later, so nothing
            // here has to remember the note or keep a timer (as Hear steps does).
            auto const later = midi2::MidiClock::Now() + midi2::MidiClock::TimestampFrequency() * HeardNoteMilliseconds / 1000;
            App().SendNow(track->Destination, off, 2, later);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play a note.")
    }

    _Use_decl_annotations_
    void ClipEditorController::AddHearNotesToggle(controls::StackPanel const& strip, xaml::Style const& toggleStyle)
    {
        primitives::ToggleButton hear{};
        hear.Style(toggleStyle);
        hear.Content(winrt::box_value(res::GetString(L"RollHearNotesText")));
        hear.IsChecked(seq::AppSettings::Current().HearRollNotes());
        automation::AutomationProperties::SetName(hear, res::GetString(L"RollHearNotesName"));
        controls::ToolTipService::SetToolTip(hear, winrt::box_value(res::GetString(L"RollHearNotesTip")));
        hear.Click([](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                if (auto const toggle = sender.try_as<primitives::ToggleButton>())
                {
                    seq::AppSettings::Current().HearRollNotes(toggle.IsChecked() != nullptr && toggle.IsChecked().GetBoolean());
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change whether notes are heard as they're picked.")
        });
        strip.Children().Append(hear);
    }
}
