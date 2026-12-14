// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Several clips selected on the timeline (#1375). Ctrl+click adds or removes a clip, Shift+click
// selects from the selected clip to the one clicked, a box dragged over empty space selects the
// clips it touches, and Ctrl+A selects them all. Dragging one of them moves them all, Ctrl+drag
// copies them, and Delete, Duplicate, Cut, Copy, Paste and Alt+Left or Alt+Right work on all of
// them, each as one undo step. The work itself is ClipSelection.h, which the unit tests cover.
//
// Copied clips stay in the app. A paste places the same clips again, linked like Ctrl+drag makes
// them, and brings back any that a cut took out of the sequence.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        using winrt::Windows::System::VirtualKey;

        constexpr double TicksPerFourFourBar = 3840.0;

        // How far a press has to move before it draws a box rather than being a click.
        constexpr double BoxThreshold = 4.0;

        // Alt+Left and Alt+Right with Snap off: a sixteenth note.
        constexpr int64_t NudgeWithoutSnap = seq::TicksPerQuarterNote / 4;

        seq::Clip CopyOfClip(seq::Clip const& clip)
        {
            auto copy = clip;
            copy.Settings = clip.Settings != nullptr ? json::JsonObject::Parse(clip.Settings.Stringify()) : nullptr;
            copy.Unknown = clip.Unknown != nullptr ? json::JsonObject::Parse(clip.Unknown.Stringify()) : nullptr;
            return copy;
        }
    }

    // ---------------------------------------------------------------- what's selected

    std::vector<seq::ClipRow> MainWindow::ClipRows() const
    {
        std::vector<seq::ClipRow> rows{};

        for (auto const* row : KeyboardRows(false))
        {
            rows.push_back(seq::ClipRow{ row->TrackId, row->Kind == seq::ArrangeRowKind::Track });
        }

        return rows;
    }

    std::vector<seq::ClipRef> MainWindow::SelectedClips() const
    {
        return m_selection.Clips(m_doc);
    }

    _Use_decl_annotations_
    void MainWindow::SetClipSelection(std::vector<seq::ClipRef> const& clips, seq::ClipRef const& primary) noexcept
    {
        try
        {
            if (!seq::IsValidClipRef(m_doc, primary))
            {
                return;
            }

            if (m_selectedTrackId != primary.TrackId)
            {
                SelectTrack(primary.TrackId);
            }

            m_selectedPlacement = primary.Placement;
            m_morePlacements.clear();

            for (auto const& clip : clips)
            {
                if (!(clip == primary) && seq::IsValidClipRef(m_doc, clip) &&
                    std::find(m_morePlacements.begin(), m_morePlacements.end(), clip) == m_morePlacements.end())
                {
                    m_morePlacements.push_back(clip);
                }
            }

            m_moreAnchor = primary.Placement;
            m_moreTrackId = primary.TrackId;
            InvalidateArrange();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to select clips.")
    }

    _Use_decl_annotations_
    void MainWindow::SelectClipRange(std::wstring const& trackId, size_t placement) noexcept
    {
        try
        {
            seq::ClipRef const anchor{ m_selectedTrackId, m_selectedPlacement };
            seq::ClipRef const clicked{ trackId, placement };
            auto const range = seq::ClipsBetween(m_doc, ClipRows(), anchor, clicked);

            if (range.empty())
            {
                return;
            }

            SetClipSelection(range, seq::IsValidClipRef(m_doc, anchor) ? anchor : clicked);
            AnnounceKeyboardCursor(false);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to select a range of clips.")
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::SelectAllClips(std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            std::vector<seq::ClipRef> selected{};
            if (context)
            {
                auto applicable = CheckEditCommandContext(*context, false, false);
                if (!applicable.IsDone()) { return applicable; }
                auto const stale = seq::ResolveEditPlacements(m_doc, m_document.Id(), *context, selected);
                if (stale != seq::StaleReason::None) { return seq::CommandStale(stale); }
            }
            auto const all = seq::AllClips(m_doc, context ? context->Editing->Rows : ClipRows());

            if (all.empty())
            {
                AnnounceKeyboardCursor(false);
                return seq::CommandDone();
            }

            auto const current = context ? (selected.empty() ? seq::ClipRef{} : selected.front()) :
                seq::ClipRef{ m_selectedTrackId, m_selectedPlacement };
            auto const keep = std::find(all.begin(), all.end(), current) != all.end();
            SetClipSelection(all, keep ? current : all.front());
            AnnounceKeyboardCursor(false);
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to select every clip.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Selecting all clips threw.");
    }

    void MainWindow::ClearClipSelection() noexcept
    {
        m_selectedPlacement = SIZE_MAX;
        m_morePlacements.clear();
        m_keyboardClipTick = -1;
        InvalidateArrange();
    }

    _Use_decl_annotations_
    void MainWindow::RestoreClipSelection(seq::RememberedSelection const& remembered) noexcept
    {
        try
        {
            auto const restored = seq::AppSelection::Resolve(remembered, m_document.Id(), m_doc);

            if (restored.Main)
            {
                SetClipSelection(restored.Clips, *restored.Main);
            }

            // Said like any other change to what's selected (contracts.md section 4.1).
            if (restored.Dropped == 1)
            {
                ShowMessage(res::GetString(L"SelectionClipGone"));
            }
            else if (restored.Dropped > 1)
            {
                ShowMessage(res::FormatString(L"SelectionClipsGoneFormat", restored.Dropped));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to select the clips again.")
    }

    // ---------------------------------------------------------------- edits to several clips

    _Use_decl_annotations_
    bool MainWindow::CommitClipChange(std::wstring const& undoName, std::vector<seq::Track> before, std::vector<seq::ClipRef> const& selected, seq::ChangeList extra) noexcept
    {
        try
        {
            auto changes = std::move(extra);
            changes.push_back(TracksChange(std::move(before)));

            for (auto& clip : seq::RemoveUnusedClips(m_doc))
            {
                changes.push_back(seq::MakeClipPresenceChange(std::move(clip), false));
            }

            if (!m_editorClipId.empty() && seq::FindClip(m_doc, m_editorClipId) == nullptr)
            {
                CloseEditor();
            }

            // The indexes may have moved, so nothing is selected while the change goes through.
            m_selectedPlacement = SIZE_MAX;
            m_morePlacements.clear();
            if (!Commit(undoName, std::move(changes)))
            {
                return false;
            }

            if (!selected.empty())
            {
                SetClipSelection(selected, selected.front());
            }

            InvalidateArrange();
            return true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the clips.")
        return false;
    }

    _Use_decl_annotations_
    void MainWindow::NudgeSelectedClips(bool later) noexcept
    {
        try
        {
            auto const selected = SelectedClips();
            auto const rows = ClipRows();
            auto const grid = SnapGrid() > 0 ? SnapGrid() : NudgeWithoutSnap;
            auto const shift = seq::FitClipShift(m_doc, rows, selected, seq::ClipShift{ later ? grid : -grid, 0 });

            if (!shift.has_value() || shift->Ticks == 0)
            {
                AnnounceKeyboardCursor(false);
                return;
            }

            auto before = TracksBeforeEdit();
            auto const moved = seq::ShiftClips(m_doc, rows, selected, *shift, false);

            if (moved.empty())
            {
                return;
            }

            CommitClipChange(std::wstring{ res::GetString(selected.size() > 1 ? L"UndoNudgeClips" : L"UndoNudgeClip") }, std::move(before), moved);

            if (auto const track = seq::FindTrack(m_doc, m_selectedTrackId); track != nullptr && m_selectedPlacement < track->Timeline.size())
            {
                auto const tick = track->Timeline[m_selectedPlacement].Tick;
                auto const x = static_cast<double>(tick) * (m_barWidth / TicksPerFourFourBar) - m_scrollX;

                if (x < 0 || x > LaneWidth() - 24.0)
                {
                    ScrollToTick(tick);
                }
            }

            AnnounceKeyboardCursor(false);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to nudge clips.")
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::DeleteSelectedClips(std::wstring const& undoName,
        std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            std::vector<seq::ClipRef> selected{};
            if (context)
            {
                auto applicable = CheckEditCommandContext(*context, false, false);
                if (!applicable.IsDone()) { return applicable; }
                auto const stale = seq::ResolveEditPlacements(m_doc, m_document.Id(), *context, selected);
                if (stale != seq::StaleReason::None) { return seq::CommandStale(stale); }
            }
            else { selected = SelectedClips(); }

            if (selected.empty())
            {
                return seq::CommandDone();
            }

            auto before = TracksBeforeEdit();
            seq::RemoveClips(m_doc, selected);
            if (!CommitClipChange(undoName, std::move(before), {}))
            {
                return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"Deleting the clips was refused.");
            }
            return seq::CommandDone(undoName);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to delete clips.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Deleting the clips threw.");
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::DuplicateSelectedClips(std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            std::vector<seq::ClipRef> selected{};
            if (context)
            {
                auto applicable = CheckEditCommandContext(*context, false, false);
                if (!applicable.IsDone()) { return applicable; }
                auto const stale = seq::ResolveEditPlacements(m_doc, m_document.Id(), *context, selected);
                if (stale != seq::StaleReason::None) { return seq::CommandStale(stale); }
            }
            else { selected = SelectedClips(); }
            auto const objects = seq::CaptureCommandObjectIds(m_doc);
            auto before = TracksBeforeEdit();
            auto const copies = seq::DuplicateClips(m_doc, context ? context->Editing->Rows : ClipRows(), selected);

            if (copies.empty())
            {
                return seq::CommandDone();
            }

            auto const name = std::wstring{ res::GetString(L"UndoDuplicateClips") };
            if (!CommitClipChange(name, std::move(before), copies))
            {
                return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"Duplicating the clips was refused.");
            }
            return seq::CommandDoneWithAdditions(name, objects, m_doc);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to duplicate clips.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Duplicating the clips threw.");
    }

    // ---------------------------------------------------------------- cut, copy and paste

    _Use_decl_annotations_
    bool MainWindow::TimelineTakesClipboard(VirtualKey key) const noexcept
    {
        try
        {
            auto const focused = input::FocusManager::GetFocusedElement(Content().XamlRoot());

            if (focused == nullptr || (focused != m_scrollLaneCanvas && focused != m_pinnedLaneCanvas))
            {
                return false;
            }

            if (key == VirtualKey::C || key == VirtualKey::X)
            {
                return !SelectedClips().empty();
            }

            // Only while nothing newer was put on the clipboard, here or in another app.
            return key == VirtualKey::V && !m_copiedClips.empty() && ::GetClipboardSequenceNumber() == m_copiedClipsSequence;
        }
        catch (...)
        {
            return false;
        }
    }

    _Use_decl_annotations_
    bool MainWindow::OnClipClipboardKey(VirtualKey key) noexcept
    {
        if (key == VirtualKey::V)
        {
            PasteCopiedClips();
            return true;
        }
        CopySelectedClips(key == VirtualKey::X);
        return true;
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::CopySelectedClips(bool cut, std::optional<seq::CommandContext> context) noexcept
    {
        bool published{ false };
        try
        {
            auto command = context ? std::move(*context) : CaptureEditCommandContext(CaptureApplicationCommandContext());
            std::vector<seq::ClipRef> selected{};
            auto applicable = CheckEditCommandContext(command, false, false);
            if (!applicable.IsDone()) { return applicable; }
            auto const stale = seq::ResolveEditPlacements(m_doc, m_document.Id(), command, selected);
            if (stale != seq::StaleReason::None) { return seq::CommandStale(stale); }

            auto copied = seq::CopyClips(m_doc, command.Editing->Rows, selected);

            if (copied.empty())
            {
                return seq::CommandNotAvailable(seq::EditSelectionMessageKey);
            }

            std::vector<seq::Clip> bodies{};

            for (auto const& clip : copied)
            {
                auto const found = seq::FindClip(m_doc, clip.Placed.ClipId);

                if (found != nullptr && std::none_of(bodies.begin(), bodies.end(), [&](seq::Clip const& body) { return body.Id == found->Id; }))
                {
                    bodies.push_back(CopyOfClip(*found));
                }
            }

            auto const count = static_cast<uint32_t>(copied.size());
            // Placement copies stay inside the app. Stage every allocation before publishing.
            m_copiedClips = std::move(copied);
            m_copiedClipBodies = std::move(bodies);
            m_copiedClipsSequence = ::GetClipboardSequenceNumber();
            ++m_copiedClipsRevision;
            published = true;

            auto result = seq::FinishClipboardCommand(published, cut, [&]()
            {
                auto current = CheckEditCommandContext(command, false, false);
                if (current.IsDone() && cut && GestureActive())
                {
                    return seq::CommandNotAvailable(seq::GestureMessageKey);
                }
                return current;
            }, [&]()
            {
                return cut ? DeleteSelectedClips(std::wstring{ res::GetString(count > 1 ? L"UndoCutClips" : L"UndoCutClip") }, command) :
                    seq::CommandDone();
            });
            if (!result.IsDone())
            {
                ShowMessage(res::GetString(result.MessageKey));
                return result;
            }

            ShowMessage(count > 1 ? res::FormatString(cut ? L"ClipsCutFormat" : L"ClipsCopiedFormat", count)
                : res::GetString(cut ? L"ClipCut" : L"ClipCopied"));
            return result;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to copy the clips.")
        auto failure = seq::ClipboardCommandFailed(published, cut);
        ShowMessage(res::GetString(failure.MessageKey));
        return failure;
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::PasteCopiedClips(std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            if (context)
            {
                auto applicable = CheckEditCommandContext(*context, false, true);
                if (!applicable.IsDone()) { return applicable; }
                if (context->Editing->ClipCopyRevision != m_copiedClipsRevision ||
                    context->Editing->ClipboardSequence != m_copiedClipsSequence)
                {
                    return seq::CommandNotAvailable(seq::ClipboardChangedMessageKey);
                }
            }
            auto const rows = context ? context->Editing->Rows : ClipRows();
            auto const row = seq::RowOfTrack(rows, context ? context->Editing->TrackId : m_selectedTrackId);

            if (!row.has_value())
            {
                ShowMessage(res::GetString(L"ClipsPasteNoTrack"));
                return seq::CommandNotAvailable(L"ClipsPasteNoTrack");
            }

            auto const objects = seq::CaptureCommandObjectIds(m_doc);
            auto before = TracksBeforeEdit();
            auto const pasted = seq::PasteClips(m_doc, rows, *row, context ? context->Editing->SongTick : m_position, m_copiedClips);

            if (!pasted.has_value())
            {
                ShowMessage(res::GetString(L"ClipsPasteNoRoom"));
                return seq::CommandNotAvailable(L"ClipsPasteNoRoom");
            }

            // Clips a cut took out of the sequence come back with their placements.
            seq::ChangeList added{};

            for (auto const& body : m_copiedClipBodies)
            {
                if (seq::FindClip(m_doc, body.Id) == nullptr)
                {
                    auto copy = CopyOfClip(body);
                    added.push_back(seq::MakeClipPresenceChange(copy, true));
                    m_doc.Clips.push_back(std::move(copy));
                }
            }

            auto const name = std::wstring{ res::GetString(pasted->size() > 1 ? L"UndoPasteClips" : L"UndoPasteClip") };
            if (!CommitClipChange(name, std::move(before), *pasted, std::move(added)))
            {
                return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"Pasting the clips was refused.");
            }
            AnnounceKeyboardCursor(false);
            return seq::CommandDoneWithAdditions(name, objects, m_doc);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to paste clips.")
        return seq::CommandFailed(seq::ClipboardFailedMessageKey, L"Pasting the clips threw.");
    }

    // ---------------------------------------------------------------- dragging several clips

    void MainWindow::FitClipDragGroup() noexcept
    {
        try
        {
            auto& drag = m_clipDrag;
            auto& view = drag.View;
            drag.GroupViews.clear();

            if (drag.Group.empty() || drag.FromLauncher || view.ToTrackId.empty())
            {
                return;
            }

            // Several clips can't go into one launcher slot.
            if (view.ToTick < 0)
            {
                view.ToTrackId.clear();
                view.ToSlot = SIZE_MAX;
                return;
            }

            auto const rows = ClipRows();
            auto const from = seq::RowOfTrack(rows, drag.FromTrackId);
            auto const to = seq::RowOfTrack(rows, view.ToTrackId);
            auto const source = seq::FindTrack(m_doc, drag.FromTrackId);

            if (!from.has_value() || !to.has_value() || source == nullptr || drag.FromPlacement >= source->Timeline.size())
            {
                view.ToTrackId.clear();
                view.ToTick = -1;
                return;
            }

            auto const fromTick = source->Timeline[drag.FromPlacement].Tick;
            auto all = drag.Group;
            all.insert(all.begin(), seq::ClipRef{ drag.FromTrackId, drag.FromPlacement });

            auto const wanted = seq::ClipShift{ view.ToTick - fromTick, static_cast<int64_t>(*to) - static_cast<int64_t>(*from) };
            auto const shift = seq::FitClipShift(m_doc, rows, all, wanted);

            // One would land on a folder: none of them go.
            if (!shift.has_value())
            {
                view.ToTrackId.clear();
                view.ToTick = -1;
                return;
            }

            view.ToTick = fromTick + shift->Ticks;
            view.ToTrackId = rows[static_cast<size_t>(static_cast<int64_t>(*from) + shift->Rows)].TrackId;

            for (auto const& other : drag.Group)
            {
                auto const track = seq::FindTrack(m_doc, other.TrackId);
                auto const row = seq::RowOfTrack(rows, other.TrackId);

                if (track == nullptr || !row.has_value() || other.Placement >= track->Timeline.size())
                {
                    continue;
                }

                auto const& placement = track->Timeline[other.Placement];

                seq::ClipDragView ghost{};
                ghost.ClipId = placement.ClipId;
                ghost.Copy = view.Copy;
                ghost.FromTrackId = other.TrackId;
                ghost.FromPlacement = other.Placement;
                ghost.ToTrackId = rows[static_cast<size_t>(static_cast<int64_t>(*row) + shift->Rows)].TrackId;
                ghost.ToTick = placement.Tick + shift->Ticks;
                ghost.Length = placement.Length;
                drag.GroupViews.push_back(std::move(ghost));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show where the clips would go.")
    }

    _Use_decl_annotations_
    bool MainWindow::DropClipDragGroup(ClipDrag const& drag) noexcept
    {
        try
        {
            if (drag.Group.empty() || drag.FromLauncher)
            {
                return false;
            }

            auto const& view = drag.View;
            auto const rows = ClipRows();
            auto const from = seq::RowOfTrack(rows, drag.FromTrackId);
            auto const to = seq::RowOfTrack(rows, view.ToTrackId);
            auto const source = seq::FindTrack(m_doc, drag.FromTrackId);

            if (view.ToTick < 0 || !from.has_value() || !to.has_value() || source == nullptr || drag.FromPlacement >= source->Timeline.size())
            {
                return true;
            }

            seq::ClipShift const shift{ view.ToTick - source->Timeline[drag.FromPlacement].Tick, static_cast<int64_t>(*to) - static_cast<int64_t>(*from) };

            // Where they already were: nothing to do.
            if (shift == seq::ClipShift{} && !view.Copy)
            {
                return true;
            }

            // The one dragged first, so it stays the one the inspector follows.
            auto all = drag.Group;
            all.insert(all.begin(), seq::ClipRef{ drag.FromTrackId, drag.FromPlacement });

            auto before = TracksBeforeEdit();
            auto const placed = seq::ShiftClips(m_doc, rows, all, shift, view.Copy);

            if (!placed.empty())
            {
                CommitClipChange(std::wstring{ res::GetString(view.Copy ? L"UndoCopyClips" : L"UndoMoveClips") }, std::move(before), placed);
            }

            return true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to move clips.")
        return true;
    }

    _Use_decl_annotations_
    bool MainWindow::FinishClipClick(ClipDrag const& drag) noexcept
    {
        try
        {
            if (drag.FromLauncher)
            {
                return false;
            }

            if (drag.ToggleOnClick)
            {
                TogglePlacementInSelection(drag.FromTrackId, drag.FromPlacement);
                return true;
            }

            if (drag.RangeOnClick)
            {
                SelectClipRange(drag.FromTrackId, drag.FromPlacement);
                return true;
            }

            if (drag.CollapseOnClick)
            {
                seq::ClipRef const clicked{ drag.FromTrackId, drag.FromPlacement };
                SetClipSelection({ clicked }, clicked);
                return true;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to pick clips.")
        return false;
    }

    // ---------------------------------------------------------------- the keyboard

    _Use_decl_annotations_
    void MainWindow::MoveKeyboardClipRow(bool down) noexcept
    {
        try
        {
            auto const rows = KeyboardRows(false);

            if (rows.empty())
            {
                return;
            }

            auto const current = std::find_if(rows.begin(), rows.end(), [this](seq::ArrangeRow const* row) { return row->TrackId == m_selectedTrackId; });
            auto index = current == rows.end() ? size_t{ 0 } : static_cast<size_t>(current - rows.begin());

            if (current != rows.end())
            {
                index = down ? std::min(index + 1, rows.size() - 1) : (index > 0 ? index - 1 : 0);
            }

            // From the selected clip, or from where the last one was when tracks without clips
            // were passed on the way.
            auto reference = m_keyboardClipTick;

            if (auto const track = seq::FindTrack(m_doc, m_selectedTrackId); track != nullptr && !track->IsFolder && m_selectedPlacement < track->Timeline.size())
            {
                reference = track->Timeline[m_selectedPlacement].Tick;
            }

            auto const& row = *rows[index];
            SelectTrack(row.TrackId);
            m_selectedPlacement = SIZE_MAX;
            m_morePlacements.clear();
            m_keyboardClipTick = reference;

            auto const track = seq::FindTrack(m_doc, row.TrackId);

            if (reference >= 0 && track != nullptr && !track->IsFolder)
            {
                if (auto const nearest = seq::NearestClip(m_doc, *track, reference); nearest.has_value())
                {
                    m_selectedPlacement = *nearest;

                    auto const tick = track->Timeline[*nearest].Tick;
                    auto const x = static_cast<double>(tick) * (m_barWidth / TicksPerFourFourBar) - m_scrollX;

                    if (x < 0 || x > LaneWidth() - 24.0)
                    {
                        ScrollToTick(tick);
                    }
                }
            }

            ShowRowForKeyboard(row);
            AnnounceKeyboardCursor(false);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to move to another track.")
    }

    // ---------------------------------------------------------------- the box

    _Use_decl_annotations_
    void MainWindow::BeginClipBox(bool pinned, foundation::Point point, bool add) noexcept
    {
        try
        {
            ClipBox box{};
            m_keyboardClipTick = -1;
            box.Pressed = true;
            box.Pinned = pinned;
            box.Add = add;
            box.Start = foundation::Point{ static_cast<float>(point.X + m_scrollX), static_cast<float>(point.Y + (pinned ? 0.0 : m_scrollY)) };
            box.End = box.Start;

            if (add)
            {
                box.Before = SelectedClips();
                box.BeforePrimary = seq::ClipRef{ m_selectedTrackId, m_selectedPlacement };
            }

            m_clipBox = std::move(box);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start a selection box.")
    }

    _Use_decl_annotations_
    bool MainWindow::UpdateClipBox(bool pinned, input::PointerRoutedEventArgs const& args) noexcept
    {
        try
        {
            auto const canvas = pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas;
            auto const current = args.GetCurrentPoint(canvas);

            // Let go somewhere the timeline didn't hear about: no box.
            if (!current.Properties().IsLeftButtonPressed())
            {
                m_clipBox = ClipBox{};
                InvalidateArrange();
                return false;
            }

            auto const position = current.Position();
            foundation::Point const at{ static_cast<float>(position.X + m_scrollX), static_cast<float>(position.Y + (pinned ? 0.0 : m_scrollY)) };

            if (!m_clipBox.Active)
            {
                auto const dx = static_cast<double>(at.X) - static_cast<double>(m_clipBox.Start.X);
                auto const dy = static_cast<double>(at.Y) - static_cast<double>(m_clipBox.Start.Y);

                if (std::hypot(dx, dy) < BoxThreshold)
                {
                    return false;
                }

                m_clipBox.Active = true;
                canvas.CapturePointer(args.Pointer());
            }

            m_clipBox.End = at;

            auto const top = std::min(m_clipBox.Start.Y, at.Y);
            auto const bottom = std::max(m_clipBox.Start.Y, at.Y);
            auto const pixelsPerTick = m_barWidth / TicksPerFourFourBar;
            auto const fromTick = std::max<int64_t>(0, static_cast<int64_t>(std::floor(std::min(m_clipBox.Start.X, at.X) / pixelsPerTick)));
            auto const toTick = std::max<int64_t>(0, static_cast<int64_t>(std::floor(std::max(m_clipBox.Start.X, at.X) / pixelsPerTick)));

            // The tracks the box reaches, in the area it was started in.
            std::vector<seq::ClipRow> touched{};

            for (auto const& row : pinned ? m_layout.Pinned : m_layout.Scrolling)
            {
                if ((row.Kind == seq::ArrangeRowKind::Track || row.Kind == seq::ArrangeRowKind::Folder) && row.Top < bottom && row.Top + row.Height > top)
                {
                    touched.push_back(seq::ClipRow{ row.TrackId, row.Kind == seq::ArrangeRowKind::Track });
                }
            }

            auto selected = m_clipBox.Before;
            auto const boxed = touched.empty() ? std::vector<seq::ClipRef>{} : seq::ClipsInBox(m_doc, touched, 0, touched.size() - 1, fromTick, toTick);

            for (auto const& clip : boxed)
            {
                if (std::find(selected.begin(), selected.end(), clip) == selected.end())
                {
                    selected.push_back(clip);
                }
            }

            if (selected.empty())
            {
                m_selectedPlacement = SIZE_MAX;
                m_morePlacements.clear();
            }
            else
            {
                auto const keep = std::find(selected.begin(), selected.end(), m_clipBox.BeforePrimary) != selected.end();
                SetClipSelection(selected, keep ? m_clipBox.BeforePrimary : selected.front());
            }

            InvalidateArrange();
            args.Handled(true);
            return true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to draw a selection box.")
        return false;
    }

    bool MainWindow::FinishClipBox() noexcept
    {
        try
        {
            auto const box = std::move(m_clipBox);
            m_clipBox = ClipBox{};
            InvalidateArrange();

            if (box.Active)
            {
                AnnounceKeyboardCursor(false);
            }

            return box.Active;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish a selection box.")
        return false;
    }

    _Use_decl_annotations_
    void MainWindow::DrawClipBox(canvas::CanvasDrawingSession const& ds, bool pinned)
    {
        if (!m_clipBox.Active || m_clipBox.Pinned != pinned)
        {
            return;
        }

        auto const offsetY = pinned ? 0.0 : m_scrollY;
        auto const left = static_cast<float>(std::min(m_clipBox.Start.X, m_clipBox.End.X) - m_scrollX);
        auto const right = static_cast<float>(std::max(m_clipBox.Start.X, m_clipBox.End.X) - m_scrollX);
        auto const top = static_cast<float>(std::min(m_clipBox.Start.Y, m_clipBox.End.Y) - offsetY);
        auto const bottom = static_cast<float>(std::max(m_clipBox.Start.Y, m_clipBox.End.Y) - offsetY);
        foundation::Rect const area{ left, top, std::max(1.0f, right - left), std::max(1.0f, bottom - top) };

        ds.FillRectangle(area, seq::WithAlpha(m_palette.SelectionStroke, 0.15));
        ds.DrawRectangle(area, m_palette.SelectionStroke, 1.0f);
    }
}
