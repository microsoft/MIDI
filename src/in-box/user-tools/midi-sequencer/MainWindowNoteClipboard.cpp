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
#include "ClipEditorWidgets.h"

#include "ChordClipboard.h"
#include "ClipboardAccess.h"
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

    bool ClipEditorController::RollHasFocus() const noexcept
    {
        try
        {
            return m_editorCanvas != nullptr && input::FocusManager::GetFocusedElement(EditorContent().XamlRoot()) == m_editorCanvas;
        }
        catch (...)
        {
            return false;
        }
    }

    // An open notes clip in the roll, which a paste can change.
    bool ClipEditorController::RollTakesPaste() const noexcept
    {
        try
        {
            if (EditorShowsPattern() || !m_roll.HasClip())
            {
                return false;
            }

            auto const clip = seq::FindClip(App().m_doc, ClipId());
            return clip != nullptr && clip->Kind == seq::ClipKind::Notes;
        }
        catch (...)
        {
            return false;
        }
    }

    // The playhead when it's in view, or the first grid line in view.
    int64_t ClipEditorController::RollPasteTick() const noexcept
    {
        auto const span = m_roll.Span();
        auto const from = span.ScrollTick;
        auto const to = span.ScrollTick + m_roll.NotesWidth() / std::max(1e-9, span.PixelsPerTick);
        auto const playhead = m_roll.Playhead();

        if (playhead >= 0 && static_cast<double>(playhead) >= from && static_cast<double>(playhead) <= to)
        {
            return playhead;
        }

        auto const grid = std::max<int64_t>(1, App().SnapGrid());
        return std::max<int64_t>(0, static_cast<int64_t>(std::ceil(from / static_cast<double>(grid))) * grid);
    }

    _Use_decl_annotations_
    bool MainWindow::OnClipboardKey(winrt::Windows::System::VirtualKey key) noexcept
    {
        try
        {
            using winrt::Windows::System::VirtualKey;

            // The pattern editor copies and pastes its lane's steps itself, on its own key down.
            // Note lanes and event lanes each have their own copy.
            if (EditorShowsPattern() && RollHasFocus())
            {
                auto const laneCopied = m_pattern.HasEventSelection() ? m_patternEventLaneClipboard.has_value() : m_patternLaneClipboard.has_value();

                if (key != VirtualKey::V || laneCopied)
                {
                    return false;
                }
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
    winrt::fire_and_forget MainWindow::CopySelectedNotesAsync(bool cut, seq::CommandCompletion complete,
        std::optional<seq::CommandContext> captured)
    {
        auto strong = get_strong();
        bool published{ false };

        try
        {
            auto command = captured ? std::move(*captured) : CaptureEditCommandContext(CaptureApplicationCommandContext());
            auto applicable = CheckEditCommandContext(command, true, false);
            if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }
            auto const clip = seq::FindClip(m_doc, command.Editor->ClipId);
            auto const& selection = command.Editing->Notes;

            if (clip == nullptr || !command.Editing->HasSelections || selection.empty() ||
                (cut && clip->Kind != seq::ClipKind::Notes))
            {
                complete(seq::CommandNotAvailable(seq::EditSelectionMessageKey));
                co_return;
            }

            // Keep the captured occurrence, even if another tab or placement is now selected.
            // Unplaced copies still use tick zero rather than the song cursor.
            auto const clipStart = command.Editor->Placement == seq::NoPlacementId ? 0 : command.Editing->ClipSongTick;
            auto const first = std::min_element(selection.begin(), selection.end(), [](seq::Note const& a, seq::Note const& b) { return a.Tick < b.Tick; })->Tick;
            auto const songTick = clipStart + first;

            seq::NoteCopyContext context{};

            if (auto const track = seq::FindTrack(m_doc, command.Editor->TrackId); track != nullptr)
            {
                context.Group = track->Destination.Group;
                context.Channel = track->Destination.Channel;
            }

            context.BeatsPerMinute = m_doc.Tempo.empty() ? 120.0 : seq::TempoMap{ m_doc.Tempo }.BeatsPerMinuteAtTick(songTick);
            context.Meter = m_doc.Meter.empty() ? seq::MeterChange{} : seq::MeterAtTick(m_doc.Meter, songTick);
            context.Name = clip->Name;

            auto copied = seq::CopyNotes(selection, context);
            auto const count = copied.Notes.size();

            transfer::DataPackage package{};
            package.RequestedOperation(cut ? transfer::DataPackageOperation::Move : transfer::DataPackageOperation::Copy);
            package.SetData(seq::NoteClipboardFormat::ClipFile, co_await StreamOfAsync(copied.ClipFile));
            applicable = CheckEditCommandContext(command, true, false);
            if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }

            if (!copied.StandardMidiFile.empty())
            {
                package.SetData(seq::NoteClipboardFormat::StandardMidiFile, co_await StreamOfAsync(std::move(copied.StandardMidiFile)));
                applicable = CheckEditCommandContext(command, true, false);
                if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }
            }

            package.SetText(copied.Text);

            if (m_closing)
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                co_return;
            }

            published = co_await seq::clipboard::PublishAsync(std::move(package));
            auto result = seq::FinishClipboardCommand(published, cut, [&]()
            {
                auto current = CheckEditCommandContext(command, true, false);
                if (current.IsDone() && cut && GestureActive())
                {
                    return seq::CommandNotAvailable(seq::GestureMessageKey);
                }
                return current;
            }, [&]()
            {
                m_copiedNotes = std::move(copied.Notes);
                m_copiedClipFile = std::move(copied.ClipFile);
                if (cut)
                {
                    return ApplyRollEdit(seq::RollEdit{ std::wstring{ res::GetString(L"UndoCutNotes") }, selection, {} }, command);
                }
                return seq::CommandDone();
            });
            if (!result.IsDone())
            {
                ShowMessage(res::GetString(result.MessageKey));
                complete(std::move(result));
                co_return;
            }
            ShowMessage(cut ? res::FormatString(L"NotesCutFormat", count) : res::FormatString(L"NotesCopiedFormat", count));
            complete(std::move(result));
            co_return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to copy the notes.")
        auto failure = seq::ClipboardCommandFailed(published, cut);
        ShowMessage(res::GetString(failure.MessageKey));
        complete(std::move(failure));
    }

    // ---------------------------------------------------------------- paste

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::PasteNotesAsync(std::optional<int64_t> clipTick,
        seq::CommandCompletion complete, std::optional<seq::CommandContext> captured, seq::PasteFormat format)
    {
        auto strong = get_strong();

        try
        {
            auto const context = captured ? std::move(*captured) : CaptureEditCommandContext(CaptureApplicationCommandContext());
            auto applicable = CheckEditCommandContext(context, clipTick.has_value(), true);
            if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }
            if (clipTick && (!context.Editor || !context.Editing->NotesEditable))
            {
                complete(seq::CommandStale(seq::StaleReason::ObjectGone));
                co_return;
            }
            auto const content = transfer::Clipboard::GetContent();

            if (!ClipboardMayHaveNotes(content))
            {
                ShowMessage(res::GetString(L"PasteNoNotes"));
                complete(seq::CommandNotAvailable(L"PasteNoNotes"));
                co_return;
            }

            seq::PastedNotes pasted{};
            auto fromText{ false };
            auto const automatic = format == seq::PasteFormat::Automatic;
            std::optional<std::wstring> messageText{};
            auto const copiedNotes = m_copiedNotes;
            auto const copiedClipFile = m_copiedClipFile;

            // The richest form first.
            if ((automatic || format == seq::PasteFormat::ClipFile) && content.Contains(seq::NoteClipboardFormat::ClipFile))
            {
                auto data = co_await content.GetDataAsync(seq::NoteClipboardFormat::ClipFile);
                applicable = CheckEditCommandContext(context, clipTick.has_value(), true);
                if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }
                auto const buffer = co_await seq::clipboard::ReadBytesAsync(std::move(data), static_cast<uint32_t>(seq::MaximumNoteClipboardBytes));
                applicable = CheckEditCommandContext(context, clipTick.has_value(), true);
                if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }
                auto const bytes = seq::clipboard::BytesOf(buffer);
                pasted = buffer == nullptr ? seq::PastedNotes{ seq::PastedNotesStatus::TooLarge } : seq::ReadNotesClipFile(bytes);

                // This app's own copy: its notes still have Chance and Strum offset.
                if (pasted.HasNotes() && !copiedNotes.empty() && bytes == copiedClipFile)
                {
                    pasted.Notes = copiedNotes;
                }

                // Chords copied from the Key and chords row go back there, not into a clip.
                if (!pasted.HasNotes() && seq::ReadChordsClipFile(bytes).HasChords())
                {
                    ShowMessage(res::GetString(L"PasteChordsNotNotes"));
                    complete(seq::CommandNotAvailable(L"PasteChordsNotNotes"));
                    co_return;
                }
            }

            if ((automatic || format == seq::PasteFormat::StandardMidiFile) &&
                !pasted.HasNotes() && content.Contains(seq::NoteClipboardFormat::StandardMidiFile))
            {
                auto data = co_await content.GetDataAsync(seq::NoteClipboardFormat::StandardMidiFile);
                applicable = CheckEditCommandContext(context, clipTick.has_value(), true);
                if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }
                auto const buffer = co_await seq::clipboard::ReadBytesAsync(std::move(data), static_cast<uint32_t>(seq::MaximumNoteClipboardBytes));
                applicable = CheckEditCommandContext(context, clipTick.has_value(), true);
                if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }
                auto const smf = buffer == nullptr ? seq::PastedNotes{ seq::PastedNotesStatus::TooLarge } :
                    seq::ReadNotesStandardMidiFile(seq::clipboard::BytesOf(buffer));

                if (smf.HasNotes() || pasted.Status != seq::PastedNotesStatus::TooLarge)
                {
                    pasted = smf;
                }
            }

            if ((automatic || format == seq::PasteFormat::Messages || format == seq::PasteFormat::Hooktheory) &&
                !pasted.HasNotes() && pasted.Status != seq::PastedNotesStatus::TooLarge && content.Contains(transfer::StandardDataFormats::Text()))
            {
                auto const text = co_await content.GetTextAsync();
                applicable = CheckEditCommandContext(context, clipTick.has_value(), true);
                if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }

                // Hooktheory's JSON text wins over the other kinds of text (MainWindowHooktheory.cpp).
                if (automatic || format == seq::PasteFormat::Hooktheory)
                {
                    seq::CommandResult result{};
                    auto const handled = PasteHooktheoryText(std::wstring_view{ text }, clipTick,
                        clipTick ? context.Editing->ClipSongTick + *clipTick : context.Editing->SongTick, &result, context);
                    if (handled || !result.IsDone()) { complete(std::move(result)); co_return; }
                    if (format == seq::PasteFormat::Hooktheory)
                    {
                        complete(seq::CommandNotAvailable(seq::PasteFormatMessageKey));
                        co_return;
                    }
                }
                messageText = std::wstring{ text };

                // Text is MIDI Monitor's kind of paste. Outside the roll, the paste messages
                // dialog lays it out, as it always has.
                if (!clipTick.has_value())
                {
                    PasteMessagesAsync(complete, context, std::move(messageText));
                    co_return;
                }

                pasted = seq::ReadNotesText(std::wstring_view{ text },
                    std::max<int64_t>(context.Editing->GridTicks, seq::TicksPerQuarterNote / 4));
                fromText = true;
            }

            if (m_closing)
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                co_return;
            }

            if (pasted.Status == seq::PastedNotesStatus::TooLarge)
            {
                ShowMessage(res::GetString(L"PasteNotesTooLarge"));
                complete(seq::CommandNotAvailable(L"PasteNotesTooLarge"));
                co_return;
            }

            if (!pasted.HasNotes())
            {
                // Text with messages that aren't notes: the paste messages dialog takes it.
                if (fromText)
                {
                    PasteMessagesAsync(complete, context, std::move(messageText));
                }
                else
                {
                    ShowMessage(res::GetString(L"PasteNoNotes"));
                    complete(seq::CommandNotAvailable(L"PasteNoNotes"));
                }

                co_return;
            }

            auto const count = pasted.Notes.size();

            auto result = clipTick ? PasteNotesIntoRoll(std::move(pasted.Notes), *clipTick, context) :
                PasteNotesAsNewClip(std::move(pasted.Notes), pasted.Length, context);

            if (result.IsDone() && (pasted.SkippedNotes > 0 || pasted.Truncated))
            {
                ShowMessage(res::FormatString(L"PastedNotesSkippedFormat", count, pasted.SkippedNotes));
            }
            complete(std::move(result));
            co_return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to paste notes.")
        complete(seq::CommandFailed(seq::ClipboardFailedMessageKey, L"Pasting the notes threw."));
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::PasteNotesIntoRoll(std::vector<seq::Note> notes, int64_t clipTick,
        std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            if (context)
            {
                auto applicable = CheckEditCommandContext(*context, true, false);
                if (!applicable.IsDone()) { return applicable; }
            }
            auto const clipId = context ? context->Editor->ClipId : m_editorClipId;
            auto const clip = seq::FindClip(m_doc, clipId);

            if (clip == nullptr || clip->Kind != seq::ClipKind::Notes)
            {
                return seq::CommandStale(seq::StaleReason::ObjectGone);
            }

            auto placed = seq::PlacePastedNotes(notes, std::max<int64_t>(0, clipTick));

            if (placed.empty())
            {
                return seq::CommandDone();
            }

            if (clip->Notes.size() + placed.size() > seq::SequenceLimits{}.MaximumNotesPerClip)
            {
                ShowMessage(res::GetString(L"PasteNotesTooLarge"));
                return seq::CommandNotAvailable(L"PasteNotesTooLarge");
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

            changes.push_back(seq::MakeNoteChange(clipId, {}, placed));

            auto const name = std::wstring{ res::GetString(L"UndoPasteNotes") };
            m_undo.ApplyAndCommit(m_doc, name, std::move(changes));
            if (ShowRefusedEdit())
            {
                return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"Pasting the notes was refused.");
            }

            DocumentChanged();

            SelectEditedNotes(clipId, std::move(placed), context ? context->Editing.get() : nullptr);
            ShowMessage(res::FormatString(L"NotesPastedFormat", notes.size()));
            return seq::CommandDone(name);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to paste the notes into the clip.")
        return seq::CommandFailed(seq::ClipboardFailedMessageKey, L"Pasting notes into the clip threw.");
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::PasteNotesAsNewClip(std::vector<seq::Note> notes, int64_t length,
        std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            if (context)
            {
                auto applicable = CheckEditCommandContext(*context, false, false);
                if (!applicable.IsDone()) { return applicable; }
            }
            auto const target = seq::FindTrack(m_doc, context ? context->Editing->TrackId : m_selectedTrackId);

            if (target == nullptr || target->IsFolder)
            {
                ShowMessage(res::GetString(L"PasteNoTrack"));
                return seq::CommandNotAvailable(L"PasteNoTrack");
            }

            auto const trackId = target->Id;
            auto const trackName = target->Name;
            auto const start = std::max<int64_t>(0, context ? context->Editing->SongTick : m_position);
            auto const objects = seq::CaptureCommandObjectIds(m_doc);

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

            size_t selectedPlacement{ SIZE_MAX };
            for (size_t i = 0; i < track->Timeline.size(); ++i)
            {
                if (track->Timeline[i].ClipId == clipId)
                {
                    selectedPlacement = i;
                    break;
                }
            }

            changes.push_back(TracksChange(before));

            auto const name = std::wstring{ res::GetString(L"UndoPasteNotes") };
            if (!Commit(name, std::move(changes)))
            {
                return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"Pasting a new notes clip was refused.");
            }
            seq::ClipRef const selected{ trackId, selectedPlacement };
            SetClipSelection({ selected }, selected);
            FollowSelectionInInspector();
            OpenClipInEditor(clipId, trackId);
            ShowMessage(res::FormatString(L"NotesPastedAsClipFormat", notes.size(), trackName));
            return seq::CommandDoneWithAdditions(name, objects, m_doc);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to paste the notes as a clip.")
        return seq::CommandFailed(seq::ClipboardFailedMessageKey, L"Pasting a new notes clip threw.");
    }

    // ---------------------------------------------------------------- menus

    _Use_decl_annotations_
    void ClipEditorController::AppendNoteClipboardItems(collections::IVector<controls::MenuFlyoutItemBase> const& items, std::optional<int64_t> clipTick)
    {
        auto const weak = WeakEditor();
        auto captured = CaptureContext();
        captured.Focus = seq::FocusedPart::ClipEditor;
        if (clipTick)
        {
            auto edit = std::make_shared<seq::EditCommandContext>(*captured.Editing);
            edit->ClipTick = *clipTick;
            captured.Editing = std::move(edit);
        }
        auto const hasSelection = !captured.Editing->Notes.empty() && captured.Editor.has_value();
        auto const editable = RollTakesPaste();

        auto canPaste{ false };

        try
        {
            canPaste = editable && ClipboardMayHaveNotes(transfer::Clipboard::GetContent());
        }
        catch (...)
        {
        }

        auto const add = [&](wchar_t const* key, std::wstring id, wchar_t const* glyph, bool enabled)
        {
            controls::MenuFlyoutItem item{};
            item.Text(res::GetString(key));
            if (m_owner) { automation::AutomationProperties::SetAutomationId(item, winrt::hstring{ id + L"@pane.clipEditor:" + ClipId() }); }
            auto const shortcuts = App().m_commandRegistry.Effective(id);
            if (!shortcuts.empty()) { item.KeyboardAcceleratorTextOverride(commandkit::DisplayText(shortcuts.front())); }
            item.IsEnabled(enabled);

            controls::FontIcon icon{};
            icon.Glyph(glyph);
            item.Icon(icon);

            item.Click([weak, captured, id = std::move(id)](auto&&, auto&&)
            {
                try
                {
                    if (auto strong = weak.get())
                    {
                        if (id == L"edit.paste")
                        {
                            strong->App().PrepareClipboardCommandContextAsync(captured, [weak, id](seq::CommandContext ready)
                            {
                                if (auto view = weak.get()) { view->App().InvokeApplicationCommandInContext(id, commandkit::Source::Menu, std::move(ready)); }
                            });
                        }
                        else
                        {
                            strong->App().InvokeApplicationCommandInContext(id, commandkit::Source::Menu, captured);
                        }
                    }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            });

            items.Append(item);
        };

        add(L"NoteMenuCut", L"edit.cut", L"\uE8C6", hasSelection && editable);
        add(L"NoteMenuCopy", L"edit.copy", L"\uE8C8", hasSelection);
        add(L"NoteMenuPaste", L"edit.paste", L"\uE77F", canPaste);
    }

    _Use_decl_annotations_
    void ClipEditorController::OnNoteEditMenuOpening(foundation::IInspectable const& sender, foundation::IInspectable const&)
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
