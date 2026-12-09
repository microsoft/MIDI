// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Cut, copy and paste of notes (design section 41; issue #1351).
//
// - Ctrl+C, Ctrl+X and Ctrl+V, the Edit menu over the roll, and Cut, Copy and Paste at the top of
//   the roll's right-click menu. Ctrl+drag on a selected note copies it (PianoRoll.cpp).
// - Copy puts the selected notes on the Windows clipboard three ways (NoteClipboard.h): a MIDI 2.0
//   Clip File, a Standard MIDI File and UMP word text.
// - Ctrl+V goes, in order, to the pattern editor's copied steps (MainWindowPatternDynamics.cpp),
//   then into the open notes clip when the roll has focus, then the Key and chords row when it
//   was clicked last (MainWindowChordClipboard.cpp), then a new notes clip on the selected
//   track at the playhead. Text with no notes in it, and any text pasted outside the roll, opens
//   the paste messages dialog as before (MainWindowImport.cpp).
// - Hooktheory's JSON text is checked before any other text, and pastes as a melody, chords and
//   keys (MainWindowHooktheory.cpp, design section 43).
// - Paste in the roll lands at the playhead when it's in view, at the start of the view when it
//   isn't, or where the menu was opened. The pasted notes are selected. Each is one undo step.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "ChordClipboard.h"
#include "NoteClipboard.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        namespace transfer = ::winrt::Windows::ApplicationModel::DataTransfer;
        namespace streams = ::winrt::Windows::Storage::Streams;

        bool ClipboardMayHaveNotes(transfer::DataPackageView const& content)
        {
            return content != nullptr && (content.Contains(seq::NoteClipboardFormat::ClipFile) ||
                content.Contains(seq::NoteClipboardFormat::StandardMidiFile) ||
                content.Contains(transfer::StandardDataFormats::Text()));
        }

        // The bytes of a format another app put on the clipboard: a stream from DataPackage, or
        // the memory a Win32 app gave SetClipboardData, which Windows hands over as a stream.
        // Empty when it can't be read; tooLarge when it's over the limit, without reading it.
        foundation::IAsyncOperation<streams::IBuffer> ReadClipboardBytesAsync(foundation::IInspectable data)
        {
            streams::IRandomAccessStream stream{ nullptr };

            if (auto const direct = data.try_as<streams::IRandomAccessStream>())
            {
                stream = direct;
            }
            else if (auto const reference = data.try_as<streams::IRandomAccessStreamReference>())
            {
                stream = co_await reference.OpenReadAsync();
            }
            else if (auto const buffer = data.try_as<streams::IBuffer>())
            {
                co_return buffer;
            }

            if (stream == nullptr)
            {
                co_return streams::Buffer{ uint32_t{ 0 } };
            }

            if (stream.Size() > seq::MaximumNoteClipboardBytes)
            {
                co_return nullptr;
            }

            auto const size = static_cast<uint32_t>(stream.Size());
            streams::Buffer buffer{ size };
            co_return co_await stream.GetInputStreamAt(0).ReadAsync(buffer, size, streams::InputStreamOptions::None);
        }

        std::vector<uint8_t> BytesOf(streams::IBuffer const& buffer)
        {
            if (buffer == nullptr || buffer.Length() == 0)
            {
                return {};
            }

            return std::vector<uint8_t>(buffer.data(), buffer.data() + buffer.Length());
        }

        foundation::IAsyncOperation<streams::IRandomAccessStream> StreamOfAsync(std::vector<uint8_t> bytes)
        {
            streams::InMemoryRandomAccessStream stream{};
            streams::DataWriter writer{ stream.GetOutputStreamAt(0) };
            writer.WriteBytes(bytes);
            co_await writer.StoreAsync();
            co_await writer.FlushAsync();
            writer.DetachStream();
            stream.Seek(0);
            co_return stream;
        }
    }

    // ---------------------------------------------------------------- where keys and pastes go

    bool MainWindow::RollHasFocus() const noexcept
    {
        try
        {
            return m_editorCanvas != nullptr && input::FocusManager::GetFocusedElement(Content().XamlRoot()) == m_editorCanvas;
        }
        catch (...)
        {
            return false;
        }
    }

    // An open notes clip in the roll, which a paste can change.
    bool MainWindow::RollTakesPaste() const noexcept
    {
        try
        {
            if (EditorShowsPattern() || !m_roll.HasClip())
            {
                return false;
            }

            auto const clip = seq::FindClip(m_doc, m_editorClipId);
            return clip != nullptr && clip->Kind == seq::ClipKind::Notes;
        }
        catch (...)
        {
            return false;
        }
    }

    // The playhead when it's in view, or the first grid line in view.
    int64_t MainWindow::RollPasteTick() const noexcept
    {
        auto const span = m_roll.Span();
        auto const from = span.ScrollTick;
        auto const to = span.ScrollTick + m_roll.NotesWidth() / std::max(1e-9, span.PixelsPerTick);
        auto const playhead = m_roll.Playhead();

        if (playhead >= 0 && static_cast<double>(playhead) >= from && static_cast<double>(playhead) <= to)
        {
            return playhead;
        }

        auto const grid = std::max<int64_t>(1, SnapGrid());
        return std::max<int64_t>(0, static_cast<int64_t>(std::ceil(from / static_cast<double>(grid))) * grid);
    }

    _Use_decl_annotations_
    bool MainWindow::OnClipboardKey(winrt::Windows::System::VirtualKey key) noexcept
    {
        try
        {
            using winrt::Windows::System::VirtualKey;

            // The pattern editor copies and pastes its lane's steps itself, on its own key down.
            if (EditorShowsPattern() && RollHasFocus() && (key != VirtualKey::V || m_patternLaneClipboard.has_value()))
            {
                return false;
            }

            // The Key and chords row, when it was clicked last (MainWindowChordClipboard.cpp).
            if (ChordRowTakesClipboard())
            {
                return OnChordClipboardKey(key);
            }

            // Clips on the timeline, when it has the focus (MainWindowClipSelection.cpp, #1375).
            if (TimelineTakesClipboard(key))
            {
                return OnClipClipboardKey(key);
            }

            if (key == VirtualKey::C || key == VirtualKey::X)
            {
                if (EditorShowsPattern() || m_roll.Selection().empty() || m_editorClipId.empty() || (key == VirtualKey::X && !RollTakesPaste()))
                {
                    return false;
                }

                CopySelectedNotesAsync(key == VirtualKey::X);
                return true;
            }

            if (key == VirtualKey::V)
            {
                PasteNotesAsync(RollTakesPaste() && RollHasFocus() ? std::optional<int64_t>{ RollPasteTick() } : std::nullopt);
                return true;
            }

            return false;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    // ---------------------------------------------------------------- copy and cut

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::CopySelectedNotesAsync(bool cut)
    {
        auto strong = get_strong();

        try
        {
            auto const clip = seq::FindClip(m_doc, m_editorClipId);
            auto const selection = m_roll.Selection();

            if (clip == nullptr || selection.empty())
            {
                co_return;
            }

            // The tempo and meter where the copy starts, from where the clip plays on its track.
            int64_t clipStart{ 0 };

            if (auto const track = EditorTrack(); track != nullptr)
            {
                for (auto const& placement : track->Timeline)
                {
                    if (placement.ClipId == clip->Id)
                    {
                        clipStart = placement.Tick;
                        break;
                    }
                }
            }

            auto const first = std::min_element(selection.begin(), selection.end(), [](seq::Note const& a, seq::Note const& b) { return a.Tick < b.Tick; })->Tick;
            auto const songTick = clipStart + first;

            seq::NoteCopyContext context{};

            if (auto const track = EditorTrack(); track != nullptr)
            {
                context.Group = track->Destination.Group;
                context.Channel = track->Destination.Channel;
            }

            context.BeatsPerMinute = m_doc.Tempo.empty() ? 120.0 : seq::TempoMap{ m_doc.Tempo }.BeatsPerMinuteAtTick(songTick);
            context.Meter = m_doc.Meter.empty() ? seq::MeterChange{} : seq::MeterAtTick(m_doc.Meter, songTick);
            context.Name = clip->Name;

            auto copied = seq::CopyNotes(selection, context);
            auto const count = copied.Notes.size();

            m_copiedNotes = std::move(copied.Notes);
            m_copiedClipFile = copied.ClipFile;

            // Cut takes the notes out now, as one undo step, while the clipboard fills.
            if (cut && RollTakesPaste())
            {
                auto edit = m_roll.DeleteSelection();

                if (edit.has_value())
                {
                    edit->Name = std::wstring{ res::GetString(L"UndoCutNotes") };
                    ApplyRollEdit(std::move(edit));
                }
            }

            transfer::DataPackage package{};
            package.RequestedOperation(cut ? transfer::DataPackageOperation::Move : transfer::DataPackageOperation::Copy);
            package.SetData(seq::NoteClipboardFormat::ClipFile, co_await StreamOfAsync(std::move(copied.ClipFile)));

            if (!copied.StandardMidiFile.empty())
            {
                package.SetData(seq::NoteClipboardFormat::StandardMidiFile, co_await StreamOfAsync(std::move(copied.StandardMidiFile)));
            }

            package.SetText(copied.Text);

            if (m_closing)
            {
                co_return;
            }

            transfer::Clipboard::SetContent(package);

            // So the notes stay on the clipboard after the app closes. Right after SetContent,
            // something else (clipboard history, for one) can have the clipboard open, so Flush
            // gets a few tries. Without it the notes are still there while this app runs.
            winrt::apartment_context ui{};

            for (int attempt = 0; attempt < 4; ++attempt)
            {
                try
                {
                    transfer::Clipboard::Flush();
                    break;
                }
                catch (...)
                {
                }

                co_await winrt::resume_after(std::chrono::milliseconds{ 50 });
                co_await ui;

                if (m_closing)
                {
                    co_return;
                }
            }

            ShowMessage(cut ? res::FormatString(L"NotesCutFormat", count) : res::FormatString(L"NotesCopiedFormat", count));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to copy the notes.")
    }

    // ---------------------------------------------------------------- paste

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::PasteNotesAsync(std::optional<int64_t> clipTick)
    {
        auto strong = get_strong();

        try
        {
            auto const content = transfer::Clipboard::GetContent();

            if (!ClipboardMayHaveNotes(content))
            {
                ShowMessage(res::GetString(L"PasteNoNotes"));
                co_return;
            }

            seq::PastedNotes pasted{};
            auto fromText{ false };

            // The richest form first.
            if (content.Contains(seq::NoteClipboardFormat::ClipFile))
            {
                auto const buffer = co_await ReadClipboardBytesAsync(co_await content.GetDataAsync(seq::NoteClipboardFormat::ClipFile));
                auto const bytes = BytesOf(buffer);
                pasted = buffer == nullptr ? seq::PastedNotes{ seq::PastedNotesStatus::TooLarge } : seq::ReadNotesClipFile(bytes);

                // This app's own copy: its notes still have Chance and Strum offset.
                if (pasted.HasNotes() && !m_copiedNotes.empty() && bytes == m_copiedClipFile)
                {
                    pasted.Notes = m_copiedNotes;
                }

                // Chords copied from the Key and chords row go back there, not into a clip.
                if (!pasted.HasNotes() && seq::ReadChordsClipFile(bytes).HasChords())
                {
                    ShowMessage(res::GetString(L"PasteChordsNotNotes"));
                    co_return;
                }
            }

            if (!pasted.HasNotes() && content.Contains(seq::NoteClipboardFormat::StandardMidiFile))
            {
                auto const buffer = co_await ReadClipboardBytesAsync(co_await content.GetDataAsync(seq::NoteClipboardFormat::StandardMidiFile));
                auto const smf = buffer == nullptr ? seq::PastedNotes{ seq::PastedNotesStatus::TooLarge } : seq::ReadNotesStandardMidiFile(BytesOf(buffer));

                if (smf.HasNotes() || pasted.Status != seq::PastedNotesStatus::TooLarge)
                {
                    pasted = smf;
                }
            }

            if (!pasted.HasNotes() && pasted.Status != seq::PastedNotesStatus::TooLarge && content.Contains(transfer::StandardDataFormats::Text()))
            {
                auto const text = co_await content.GetTextAsync();

                // Hooktheory's JSON text wins over the other kinds of text (MainWindowHooktheory.cpp).
                if (m_closing || PasteHooktheoryText(std::wstring_view{ text }, clipTick, clipTick.has_value() ? EditorClipSongTick() + *clipTick : m_position))
                {
                    co_return;
                }

                // Text is MIDI Monitor's kind of paste. Outside the roll, the paste messages
                // dialog lays it out, as it always has.
                if (!clipTick.has_value())
                {
                    PasteMessagesAsync();
                    co_return;
                }

                pasted = seq::ReadNotesText(std::wstring_view{ text }, std::max<int64_t>(SnapGrid(), seq::TicksPerQuarterNote / 4));
                fromText = true;
            }

            if (m_closing)
            {
                co_return;
            }

            if (pasted.Status == seq::PastedNotesStatus::TooLarge)
            {
                ShowMessage(res::GetString(L"PasteNotesTooLarge"));
                co_return;
            }

            if (!pasted.HasNotes())
            {
                // Text with messages that aren't notes: the paste messages dialog takes it.
                if (fromText)
                {
                    PasteMessagesAsync();
                }
                else
                {
                    ShowMessage(res::GetString(L"PasteNoNotes"));
                }

                co_return;
            }

            auto const count = pasted.Notes.size();

            // The clip may have closed while the clipboard was read.
            if (clipTick.has_value() && RollTakesPaste())
            {
                PasteNotesIntoRoll(std::move(pasted.Notes), *clipTick);
            }
            else
            {
                PasteNotesAsNewClip(std::move(pasted.Notes), pasted.Length);
            }

            if (pasted.SkippedNotes > 0 || pasted.Truncated)
            {
                ShowMessage(res::FormatString(L"PastedNotesSkippedFormat", count, pasted.SkippedNotes));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to paste notes.")
    }

    _Use_decl_annotations_
    void MainWindow::PasteNotesIntoRoll(std::vector<seq::Note> notes, int64_t clipTick) noexcept
    {
        try
        {
            auto const clip = seq::FindClip(m_doc, m_editorClipId);

            if (clip == nullptr)
            {
                return;
            }

            auto placed = seq::PlacePastedNotes(notes, std::max<int64_t>(0, clipTick));

            if (placed.empty())
            {
                return;
            }

            if (clip->Notes.size() + placed.size() > seq::SequenceLimits{}.MaximumNotesPerClip)
            {
                ShowMessage(res::GetString(L"PasteNotesTooLarge"));
                return;
            }

            if (m_readOnly)
            {
                ShowMessage(res::GetString(L"ReadOnlyEdit"));
            }

            seq::ChangeList changes{};

            // A clip grows to whole bars to hold notes pasted past its end, in the same step.
            int64_t end{ 0 };

            for (auto const& note : placed)
            {
                end = std::max(end, note.Tick + note.Length);
            }

            if (end > clip->Length)
            {
                auto const bar = std::max<int64_t>(1, seq::TicksPerBar(m_doc.Meter.empty() ? seq::MeterChange{} : m_doc.Meter.front()));
                auto longer = *clip;
                longer.Length = std::min<int64_t>((end + bar - 1) / bar * bar, seq::SequenceLimits{}.MaximumTick);
                changes.push_back(seq::MakeClipSettingsChange(*clip, longer));
            }

            changes.push_back(seq::MakeNoteChange(m_editorClipId, {}, placed));

            m_undo.ApplyAndCommit(m_doc, std::wstring{ res::GetString(L"UndoPasteNotes") }, std::move(changes));
            if (ShowRefusedEdit())
            {
                return;
            }

            DocumentChanged();

            m_roll.SetSelection(std::move(placed));
            UpdateNoteInspector();
            InvalidateEditor();
            ShowMessage(res::FormatString(L"NotesPastedFormat", notes.size()));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to paste the notes into the clip.")
    }

    _Use_decl_annotations_
    void MainWindow::PasteNotesAsNewClip(std::vector<seq::Note> notes, int64_t length) noexcept
    {
        try
        {
            auto const target = seq::FindTrack(m_doc, m_selectedTrackId);

            if (target == nullptr || target->IsFolder)
            {
                ShowMessage(res::GetString(L"PasteNoTrack"));
                return;
            }

            auto const trackId = target->Id;
            auto const trackName = target->Name;
            auto const start = std::max<int64_t>(0, m_position);

            // Whole bars, at least one, so it loops in time with the song.
            auto const bar = std::max<int64_t>(1, seq::TicksPerBar(m_doc.Meter.empty() ? seq::MeterChange{} : seq::MeterAtTick(m_doc.Meter, start)));
            auto const clipLength = std::clamp<int64_t>((std::max<int64_t>(1, length) + bar - 1) / bar * bar, bar, seq::SequenceLimits{}.MaximumTick);

            auto clip = seq::MakeNotesClip(NextClipName(L"PastedClipName"), clipLength);
            clip.Origin = seq::ClipOrigin::Imported;
            clip.OriginDetail = std::wstring{ res::GetString(L"PastedNotesOriginDetail") };
            clip.Color = std::nullopt;
            clip.Notes = seq::PlacePastedNotes(notes, 0);

            auto const clipId = clip.Id;
            auto const before = TracksBeforeEdit();

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipPresenceChange(clip, true));
            m_doc.Clips.push_back(std::move(clip));

            auto track = seq::FindTrack(m_doc, trackId);
            track->Timeline.push_back(seq::Placement{ clipId, start, 0 });
            std::stable_sort(track->Timeline.begin(), track->Timeline.end(), [](seq::Placement const& a, seq::Placement const& b) { return a.Tick < b.Tick; });

            for (size_t i = 0; i < track->Timeline.size(); ++i)
            {
                if (track->Timeline[i].ClipId == clipId)
                {
                    m_selectedPlacement = i;
                    break;
                }
            }

            changes.push_back(TracksChange(before));

            if (!Commit(std::wstring{ res::GetString(L"UndoPasteNotes") }, std::move(changes)))
            {
                return;
            }
            FollowSelectionInInspector();
            OpenClipInEditor(clipId, trackId);
            ShowMessage(res::FormatString(L"NotesPastedAsClipFormat", notes.size(), trackName));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to paste the notes as a clip.")
    }

    // ---------------------------------------------------------------- menus

    _Use_decl_annotations_
    void MainWindow::AppendNoteClipboardItems(collections::IVector<controls::MenuFlyoutItemBase> const& items, std::optional<int64_t> clipTick)
    {
        auto const weak = get_weak();
        auto const hasSelection = !m_roll.Selection().empty() && !m_editorClipId.empty();
        auto const editable = RollTakesPaste();

        auto canPaste{ false };

        try
        {
            canPaste = editable && ClipboardMayHaveNotes(transfer::Clipboard::GetContent());
        }
        catch (...)
        {
        }

        auto const add = [&](wchar_t const* key, wchar_t const* keysKey, wchar_t const* glyph, bool enabled, std::function<void(MainWindow&)> action)
        {
            controls::MenuFlyoutItem item{};
            item.Text(res::GetString(key));
            item.KeyboardAcceleratorTextOverride(res::GetString(keysKey));
            item.IsEnabled(enabled);

            controls::FontIcon icon{};
            icon.Glyph(glyph);
            item.Icon(icon);

            item.Click([weak, action](auto&&, auto&&)
            {
                try
                {
                    if (auto strong = weak.get())
                    {
                        action(*strong);
                    }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            });

            items.Append(item);
        };

        add(L"NoteMenuCut", L"NoteMenuCutKeys", L"\uE8C6", hasSelection && editable, [](MainWindow& window) { window.CopySelectedNotesAsync(true); });
        add(L"NoteMenuCopy", L"NoteMenuCopyKeys", L"\uE8C8", hasSelection, [](MainWindow& window) { window.CopySelectedNotesAsync(false); });
        add(L"NoteMenuPaste", L"NoteMenuPasteKeys", L"\uE77F", canPaste, [clipTick](MainWindow& window)
        {
            window.PasteNotesAsync(clipTick.has_value() ? clipTick : std::optional<int64_t>{ window.RollPasteTick() });
        });
    }

    _Use_decl_annotations_
    void MainWindow::OnNoteEditMenuOpening(foundation::IInspectable const& sender, foundation::IInspectable const&)
    {
        try
        {
            // Built each time, so what's turned off matches the selection and the clipboard now.
            auto const menu = sender.as<controls::MenuFlyout>();
            menu.Items().Clear();
            AppendNoteClipboardItems(menu.Items(), std::nullopt);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the Edit menu.")
    }
}
