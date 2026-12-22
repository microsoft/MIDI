// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Several chords at once on the Key and chords row, and chords on the clipboard (design section
// 42).
//
// - A click picks one chord, Shift+click a range from the chord picked first, Ctrl+click adds or
//   removes one, and a drag along empty space picks every chord it touches. With chords picked,
//   Left and Right pick the chord before or after, Shift+Left and Shift+Right add it, and Escape
//   lets go. Delete takes them all out, and dragging one moves them all. Each is one undo step.
// - Ctrl+A picks every chord, and Ctrl+C, Ctrl+X and Ctrl+V are for the row once it was clicked
//   last (MainWindowNoteClipboard.cpp decides). Its right-click menu has Cut, Copy and Paste here.
// - Copy puts a MIDI 2.0 Clip File of Set Chord Name messages and the chord names as text on the
//   Windows clipboard (ChordClipboard.h). Ctrl+V pastes at the playhead, Paste here where the menu
//   opened, on the Snap grid. Pasted chords replace those in the time they cover and are picked.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "ChordClipboard.h"
#include "ClipboardAccess.h"
#include "Harmony.h"
#include "NoteClipboard.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        namespace transfer = ::winrt::Windows::ApplicationModel::DataTransfer;
        namespace streams = ::winrt::Windows::Storage::Streams;
        using winrt::Windows::System::VirtualKey;
        using winrt::Windows::System::VirtualKeyModifiers;

        constexpr double TicksPerFourFourBar = static_cast<double>(seq::TicksPerQuarterNote * 4);

        bool KeyIsDown(VirtualKey key) noexcept
        {
            try
            {
                auto const state = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(key);
                return (state & winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) == winrt::Windows::UI::Core::CoreVirtualKeyStates::Down;
            }
            catch (...)
            {
                return false;
            }
        }

        bool Has(VirtualKeyModifiers modifiers, VirtualKeyModifiers flag) noexcept
        {
            return (modifiers & flag) == flag;
        }

        bool ClipboardMayHaveChords(transfer::DataPackageView const& content)
        {
            return content != nullptr && (content.Contains(seq::NoteClipboardFormat::ClipFile) ||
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

    // ---------------------------------------------------------------- the selection

    std::vector<size_t> MainWindow::SelectedChordIndices() const
    {
        if (!m_doc.Harmony || m_selectedChord >= m_doc.Harmony->Chords.size())
        {
            return {};
        }

        auto const& chords = m_doc.Harmony->Chords;

        if (m_chordSelectionTicks.empty() || chords[m_selectedChord].Tick != m_chordSelectionAnchorTick)
        {
            return { m_selectedChord };
        }

        std::vector<size_t> indices{};

        for (size_t i = 0; i < chords.size(); ++i)
        {
            if (i == m_selectedChord || std::binary_search(m_chordSelectionTicks.begin(), m_chordSelectionTicks.end(), chords[i].Tick))
            {
                indices.push_back(i);
            }
        }

        return indices;
    }

    _Use_decl_annotations_
    bool MainWindow::IsChordSelected(size_t index) const
    {
        auto const selected = SelectedChordIndices();
        return std::binary_search(selected.begin(), selected.end(), index);
    }

    _Use_decl_annotations_
    void MainWindow::SetChordSelection(std::vector<size_t> const& indices, size_t primary) noexcept
    {
        try
        {
            ClearChordSelection();

            if (!m_doc.Harmony)
            {
                return;
            }

            auto const& chords = m_doc.Harmony->Chords;

            for (auto const index : indices)
            {
                if (index < chords.size())
                {
                    m_chordSelectionTicks.push_back(chords[index].Tick);

                    if (m_selectedChord == SIZE_MAX || index == primary)
                    {
                        m_selectedChord = index;
                    }
                }
            }

            if (m_selectedChord == SIZE_MAX)
            {
                return;
            }

            std::sort(m_chordSelectionTicks.begin(), m_chordSelectionTicks.end());
            m_chordSelectionAnchorTick = chords[m_selectedChord].Tick;
            m_selectedKey = SIZE_MAX;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to pick chords.")
    }

    void MainWindow::ClearChordSelection() noexcept
    {
        m_selectedChord = SIZE_MAX;
        m_chordSelectionTicks.clear();
        m_chordSelectionAnchorTick = -1;
    }

    _Use_decl_annotations_
    void MainWindow::SelectChordForMenu(size_t index)
    {
        // A right click in the selection keeps it, so the menu works on all of it.
        if (!IsChordSelected(index))
        {
            ClearChordSelection();
            m_selectedChord = index;
        }

        m_selectedKey = SIZE_MAX;
    }

    // ---------------------------------------------------------------- the mouse

    _Use_decl_annotations_
    bool MainWindow::OnChordRowPressed(bool pinned, HarmonyHit const& hit, foundation::Point position, input::PointerRoutedEventArgs const& args)
    {
        m_harmonyRowActive = true;

        // The row is drawn on a canvas that can't take focus, so the timeline's takes the keys.
        try
        {
            if (m_scrollLaneCanvas != nullptr)
            {
                m_scrollLaneCanvas.Focus(xaml::FocusState::Pointer);
            }
        }
        catch (...)
        {
        }

        if (!m_doc.Harmony || hit.KeyBand)
        {
            return false;
        }

        auto const modifiers = args.KeyModifiers();
        auto const shift = Has(modifiers, VirtualKeyModifiers::Shift);
        auto const control = Has(modifiers, VirtualKeyModifiers::Control);

        if (hit.Index != SIZE_MAX && (shift || control))
        {
            auto selection = SelectedChordIndices();
            auto const anchor = m_selectedChord;

            if (shift && anchor != SIZE_MAX)
            {
                // From the chord picked first, with Ctrl added to what's picked already.
                std::vector<size_t> range{};

                for (auto i = std::min(anchor, hit.Index); i <= std::max(anchor, hit.Index); ++i)
                {
                    range.push_back(i);
                }

                if (control)
                {
                    range.insert(range.end(), selection.begin(), selection.end());
                }

                SetChordSelection(range, anchor);
            }
            else if (control && std::binary_search(selection.begin(), selection.end(), hit.Index))
            {
                selection.erase(std::find(selection.begin(), selection.end(), hit.Index));
                SetChordSelection(selection, anchor);
            }
            else
            {
                selection.push_back(hit.Index);
                SetChordSelection(selection, anchor != SIZE_MAX ? anchor : hit.Index);
            }

            return true;
        }

        if (hit.Index == SIZE_MAX)
        {
            // Empty space under the keys: a drag along it picks the chords it touches.
            ClearChordSelection();
            m_selectedKey = SIZE_MAX;

            auto const tick = std::max<int64_t>(0, static_cast<int64_t>(std::llround((static_cast<double>(position.X) + m_scrollX) * TicksPerFourFourBar / std::max(1e-9, m_barWidth))));

            HarmonyDrag drag{};
            drag.Kind = HarmonyDragKind::SweepChords;
            drag.Pinned = pinned;
            drag.StartX = position.X;
            drag.SweepFrom = tick;
            drag.SweepTo = tick;
            if (hit.OnAddChord && modifiers == VirtualKeyModifiers::None)
            {
                drag.AddChordPointer = args.Pointer().PointerId();
            }
            m_harmonyDrag = std::move(drag);

            (pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas).CapturePointer(args.Pointer());
            return true;
        }

        return false;
    }

    _Use_decl_annotations_
    std::vector<size_t> MainWindow::ChordDragGroup(HarmonyHit const& hit)
    {
        if (!hit.KeyBand && hit.Index != SIZE_MAX && !hit.OnRightEdge)
        {
            auto selected = SelectedChordIndices();

            if (selected.size() > 1 && std::binary_search(selected.begin(), selected.end(), hit.Index))
            {
                return selected;
            }
        }

        // Anything else picks one chord, or a key.
        m_chordSelectionTicks.clear();
        return {};
    }

    _Use_decl_annotations_
    void MainWindow::DragChordRow(HarmonyDrag& drag, int64_t ticks, int64_t grid)
    {
        if (!m_doc.Harmony)
        {
            return;
        }

        auto& harmony = *m_doc.Harmony;

        if (drag.Kind == HarmonyDragKind::SweepChords)
        {
            drag.SweepTo = std::max<int64_t>(0, drag.SweepFrom + ticks);
            auto const touched = seq::ChordsTouching(harmony, drag.SweepFrom, drag.SweepTo);

            if (touched.empty())
            {
                ClearChordSelection();
            }
            else
            {
                SetChordSelection(touched, touched.front());
            }

            return;
        }

        if (!drag.Before || drag.Group.empty())
        {
            return;
        }

        auto const& before = drag.Before->Chords;

        if (drag.Group.back() >= before.size() || drag.Group.back() >= harmony.Chords.size())
        {
            return;
        }

        // The chord under the pointer lands on the grid; the rest keep their places around it.
        auto const delta = std::max(
            std::max<int64_t>(0, seq::SnapTick(drag.OriginalTick + ticks, grid)) - drag.OriginalTick,
            -before[drag.Group.front()].Tick);

        drag.GroupTicks = delta;

        for (auto const index : drag.Group)
        {
            harmony.Chords[index].Tick = before[index].Tick + delta;
        }

        SetChordSelection(drag.Group, drag.Index);
    }

    _Use_decl_annotations_
    bool MainWindow::FinishChordRowDrag(HarmonyDrag& drag)
    {
        if (drag.Kind == HarmonyDragKind::SweepChords)
        {
            InvalidateArrange();
            return true;
        }

        if (drag.Kind != HarmonyDragKind::MoveChord || drag.Group.empty())
        {
            return false;
        }

        try
        {
            if (!drag.Moved || !drag.Before || !m_doc.Harmony || drag.GroupTicks == 0)
            {
                if (drag.Before && drag.Moved)
                {
                    m_doc.Harmony = drag.Before;
                    SetChordSelection(drag.Group, drag.Index);
                }
                else if (!drag.Moved)
                {
                    // A click without a drag picks just that chord.
                    ClearChordSelection();
                    m_selectedChord = drag.Index;
                }

                InvalidateArrange();
                return true;
            }

            auto const position = static_cast<size_t>(std::find(drag.Group.begin(), drag.Group.end(), drag.Index) - drag.Group.begin());

            auto after = *drag.Before;
            auto const moved = seq::MoveChords(after, drag.Group, drag.GroupTicks);
            seq::NormalizeHarmony(after);

            seq::ChangeList changes{};
            changes.push_back(seq::MakeHarmonyChange(std::move(drag.Before), after));
            m_doc.Harmony = std::move(after);
            SetChordSelection(moved, position < moved.size() ? moved[position] : SIZE_MAX);
            Commit(std::wstring{ res::GetString(L"UndoMoveChords") }, std::move(changes));
            InvalidateArrange();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to move the chords.")

        return true;
    }

    // ---------------------------------------------------------------- the keyboard

    bool MainWindow::ChordRowTakesClipboard() const noexcept
    {
        try
        {
            return m_harmonyRowActive && m_doc.Harmony && !m_doc.Harmony->Hidden && m_scrollLaneCanvas != nullptr &&
                input::FocusManager::GetFocusedElement(Content().XamlRoot()) == m_scrollLaneCanvas;
        }
        catch (...)
        {
            return false;
        }
    }

    _Use_decl_annotations_
    bool MainWindow::OnChordClipboardKey(VirtualKey key) noexcept
    {
        try
        {
            if (key == VirtualKey::V)
            {
                PasteChordsAsync(m_position);
                return true;
            }

            if (key == VirtualKey::C || key == VirtualKey::X)
            {
                if (SelectedChordIndices().empty())
                {
                    ShowMessage(res::GetString(L"ChordsNoneSelected"));
                }
                else
                {
                    CopySelectedChordsAsync(key == VirtualKey::X);
                }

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

    _Use_decl_annotations_
    bool MainWindow::OnChordRowKey(VirtualKey key) noexcept
    {
        try
        {
            if (!m_harmonyRowActive || !m_doc.Harmony ||
                (key != VirtualKey::Left && key != VirtualKey::Right && key != VirtualKey::Escape && key != VirtualKey::Enter))
            {
                return false;
            }

            // Enter opens the Chords window on the one chord selected, or the Key window on the one
            // key change.
            if (key == VirtualKey::Enter)
            {
                auto const chords = SelectedChordIndices().size();

                if (chords == 1 || (chords == 0 && m_selectedKey < m_doc.Harmony->Keys.size()))
                {
                    if (chords == 1) { OpenChordsPane(); }
                    else { OpenKeyPane(); }

                    return true;
                }

                return false;
            }

            auto selected = SelectedChordIndices();

            if (selected.empty())
            {
                return false;
            }

            if (key == VirtualKey::Escape)
            {
                ClearChordSelection();
                InvalidateArrange();
                return true;
            }

            auto const& chords = m_doc.Harmony->Chords;
            auto const right = key == VirtualKey::Right;
            auto next = right ? selected.back() + 1 : (selected.front() > 0 ? selected.front() - 1 : SIZE_MAX);

            if (next >= chords.size())
            {
                return true;
            }

            if (KeyIsDown(VirtualKey::Shift))
            {
                selected.push_back(next);
                SetChordSelection(selected, m_selectedChord);
            }
            else
            {
                SetChordSelection({ next }, next);
            }

            auto const x = static_cast<double>(chords[next].Tick) * (m_barWidth / TicksPerFourFourBar) - m_scrollX;

            if (x < 0 || x > LaneWidth() - 24.0)
            {
                ScrollToTick(chords[next].Tick);
            }

            ShowMessage(res::FormatString(L"ChordSelectionFormat",
                seq::ChordName(chords[next], seq::KeyAt(*m_doc.Harmony, chords[next].Tick)),
                SelectedChordIndices().size()));
            InvalidateArrange();
            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    // ---------------------------------------------------------------- delete, cut, copy

    // Ctrl+A on the row, once it was clicked last (MainWindowKeyboard.cpp).
    _Use_decl_annotations_
    seq::CommandResult MainWindow::SelectAllChords(std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            if (context)
            {
                auto applicable = CheckEditCommandContext(*context, false, false);
                if (!applicable.IsDone()) { return applicable; }
            }
            if (!m_doc.Harmony)
            {
                return seq::CommandNotAvailable(seq::EditTargetMessageKey);
            }

            std::vector<size_t> all(m_doc.Harmony->Chords.size());

            for (size_t i = 0; i < all.size(); ++i)
            {
                all[i] = i;
            }

            auto const selected = context ? (context->Editing->Chords.empty() ? size_t{ 0 } : context->Editing->Chords.front()) : m_selectedChord;
            SetChordSelection(all, selected < all.size() ? selected : 0);
            ShowMessage(res::FormatString(L"ChordsAllSelectedFormat", all.size()));
            InvalidateArrange();
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to pick every chord.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Selecting all chords threw.");
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::DeleteSelectedChords(std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            if (context)
            {
                auto applicable = CheckEditCommandContext(*context, false, false);
                if (!applicable.IsDone()) { return applicable; }
            }
            auto const selected = context ? context->Editing->Chords : SelectedChordIndices();

            if (selected.empty())
            {
                return seq::CommandDone();
            }
            if (!m_doc.Harmony || std::any_of(selected.begin(), selected.end(),
                [&](size_t index) { return index >= m_doc.Harmony->Chords.size(); }))
            {
                return seq::CommandStale(seq::StaleReason::ObjectGone);
            }

            ClearChordSelection();
            return EditHarmony(res::GetString(L"UndoDeleteChords"), [&selected](seq::HarmonyTrack& harmony)
            {
                seq::DeleteChords(harmony, selected);
            }, context);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to delete the chords.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Deleting the chords threw.");
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::CopySelectedChordsAsync(bool cut, seq::CommandCompletion complete,
        std::optional<seq::CommandContext> captured)
    {
        auto strong = get_strong();
        bool published{ false };

        try
        {
            auto command = captured ? std::move(*captured) : CaptureEditCommandContext(CaptureApplicationCommandContext());
            auto applicable = CheckEditCommandContext(command, false, false);
            if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }
            auto const& selected = command.Editing->Chords;

            if (!m_doc.Harmony || !command.Editing->HasSelections || selected.empty())
            {
                complete(seq::CommandNotAvailable(seq::EditSelectionMessageKey));
                co_return;
            }
            if (std::any_of(selected.begin(), selected.end(), [&](size_t index) { return index >= m_doc.Harmony->Chords.size(); }))
            {
                complete(seq::CommandStale(seq::StaleReason::ObjectGone));
                co_return;
            }

            auto const start = m_doc.Harmony->Chords[selected.front()].Tick;

            seq::ChordCopyContext context{};
            context.BeatsPerMinute = m_doc.Tempo.empty() ? 120.0 : seq::TempoMap{ m_doc.Tempo }.BeatsPerMinuteAtTick(start);
            context.Meter = m_doc.Meter.empty() ? seq::MeterChange{} : seq::MeterAtTick(m_doc.Meter, start);
            context.Spelling = seq::CurrentNoteSpelling();

            auto copied = seq::CopyChords(*m_doc.Harmony, selected, context);
            auto const count = copied.Chords.size();

            transfer::DataPackage package{};
            package.RequestedOperation(cut ? transfer::DataPackageOperation::Move : transfer::DataPackageOperation::Copy);
            package.SetData(seq::NoteClipboardFormat::ClipFile, co_await StreamOfAsync(std::move(copied.ClipFile)));
            applicable = CheckEditCommandContext(command, false, false);
            if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }
            package.SetText(copied.Text);

            if (m_closing)
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                co_return;
            }

            published = co_await seq::clipboard::PublishAsync(std::move(package));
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
                if (cut)
                {
                    ClearChordSelection();
                    return EditHarmony(res::GetString(L"UndoCutChords"), [&selected](seq::HarmonyTrack& harmony)
                    {
                        seq::DeleteChords(harmony, selected);
                    }, command);
                }
                return seq::CommandDone();
            });
            if (!result.IsDone())
            {
                ShowMessage(res::GetString(result.MessageKey));
                complete(std::move(result));
                co_return;
            }
            ShowMessage(res::FormatString(cut ? L"ChordsCutFormat" : L"ChordsCopiedFormat", count));
            complete(std::move(result));
            co_return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to copy the chords.")
        auto failure = seq::ClipboardCommandFailed(published, cut);
        ShowMessage(res::GetString(failure.MessageKey));
        complete(std::move(failure));
    }

    // ---------------------------------------------------------------- paste

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::PasteChordsAsync(int64_t tick, seq::CommandCompletion complete,
        std::optional<seq::CommandContext> captured, seq::PasteFormat format)
    {
        auto strong = get_strong();

        try
        {
            auto const context = captured ? std::move(*captured) : CaptureEditCommandContext(CaptureApplicationCommandContext());
            auto applicable = CheckEditCommandContext(context, false, true);
            if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }
            auto const at = std::max<int64_t>(0, tick);
            auto const bar = seq::TicksPerBar(m_doc.Meter.empty() ? seq::MeterChange{} : seq::MeterAtTick(m_doc.Meter, at));
            auto const content = transfer::Clipboard::GetContent();

            if (!ClipboardMayHaveChords(content))
            {
                ShowMessage(res::GetString(L"PasteNoChords"));
                complete(seq::CommandNotAvailable(L"PasteNoChords"));
                co_return;
            }

            seq::PastedChords pasted{};

            if (content.Contains(seq::NoteClipboardFormat::ClipFile))
            {
                auto data = co_await content.GetDataAsync(seq::NoteClipboardFormat::ClipFile);
                applicable = CheckEditCommandContext(context, false, true);
                if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }
                auto const buffer = co_await seq::clipboard::ReadBytesAsync(std::move(data), static_cast<uint32_t>(seq::MaximumChordClipboardBytes));
                applicable = CheckEditCommandContext(context, false, true);
                if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }

                if (buffer == nullptr)
                {
                    pasted.Status = seq::PastedChordsStatus::TooLarge;
                }
                else if (buffer.Length() > 0)
                {
                    pasted = seq::ReadChordsClipFile(std::span<uint8_t const>{ buffer.data(), buffer.Length() });
                }
            }

            if (format != seq::PasteFormat::ClipFile && !pasted.HasChords() &&
                pasted.Status != seq::PastedChordsStatus::TooLarge && content.Contains(transfer::StandardDataFormats::Text()))
            {
                auto const text = co_await content.GetTextAsync();
                applicable = CheckEditCommandContext(context, false, true);
                if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }

                // Hooktheory's JSON text wins over chord names (MainWindowHooktheory.cpp). The
                // position is in the song that was open when the paste started.
                if (format == seq::PasteFormat::Automatic)
                {
                    seq::CommandResult result{};
                    auto const handled = PasteHooktheoryText(std::wstring_view{ text }, std::nullopt, at, &result, context);
                    if (handled || !result.IsDone()) { complete(std::move(result)); co_return; }
                }

                auto fromText = seq::ReadChordsText(std::wstring_view{ text }, bar);

                if (fromText.HasChords() || fromText.Status == seq::PastedChordsStatus::TooLarge)
                {
                    pasted = std::move(fromText);
                }
            }

            applicable = CheckEditCommandContext(context, false, true);
            if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }

            if (pasted.Status == seq::PastedChordsStatus::TooLarge)
            {
                ShowMessage(res::GetString(L"PasteChordsTooLarge"));
                complete(seq::CommandNotAvailable(L"PasteChordsTooLarge"));
                co_return;
            }

            if (!pasted.HasChords())
            {
                ShowMessage(res::GetString(L"PasteNoChords"));
                complete(seq::CommandNotAvailable(L"PasteNoChords"));
                co_return;
            }

            // The row may have been hidden while the clipboard was read.
            if (!m_doc.Harmony || m_doc.Harmony->Hidden)
            {
                complete(seq::CommandStale(seq::StaleReason::ObjectGone));
                co_return;
            }

            std::vector<size_t> placed{};

            auto result = EditHarmony(res::GetString(L"UndoPasteChords"), [&](seq::HarmonyTrack& harmony)
            {
                placed = seq::PasteChords(harmony, pasted.Chords, pasted.Length, at);
            }, context);
            if (!result.IsDone()) { complete(std::move(result)); co_return; }

            SetChordSelection(placed, placed.empty() ? SIZE_MAX : placed.front());
            m_harmonyRowActive = true;
            InvalidateArrange();

            if (pasted.SkippedChords > 0 || pasted.ApproximatedChords > 0 || pasted.Truncated)
            {
                ShowMessage(res::FormatString(L"ChordsPastedSkippedFormat", placed.size(), pasted.SkippedChords, pasted.ApproximatedChords));
            }
            else
            {
                ShowMessage(res::FormatString(L"ChordsPastedFormat", placed.size()));
            }
            complete(std::move(result));
            co_return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to paste chords.")
        complete(seq::CommandFailed(seq::ClipboardFailedMessageKey, L"Pasting the chords threw."));
    }

    // ---------------------------------------------------------------- the menu

    _Use_decl_annotations_
    void MainWindow::AddChordClipboardMenuItems(controls::MenuFlyout const& menu, int64_t tick)
    {
        auto const weak = get_weak();
        auto const hasSelection = !SelectedChordIndices().empty();
        auto const at = std::max<int64_t>(0, seq::SnapTick(tick, SnapGrid()));

        auto canPaste{ false };

        try
        {
            canPaste = ClipboardMayHaveChords(transfer::Clipboard::GetContent());
        }
        catch (...)
        {
        }

        auto const add = [&](wchar_t const* key, wchar_t const* keysKey, wchar_t const* glyph, bool enabled, std::function<void(MainWindow&)> action)
        {
            controls::MenuFlyoutItem item{};
            item.Text(res::GetString(key));

            if (keysKey != nullptr)
            {
                item.KeyboardAcceleratorTextOverride(res::GetString(keysKey));
            }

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

            menu.Items().Append(item);
        };

        add(L"NoteMenuCut", L"NoteMenuCutKeys", L"\uE8C6", hasSelection, [](MainWindow& window) { window.CopySelectedChordsAsync(true); });
        add(L"NoteMenuCopy", L"NoteMenuCopyKeys", L"\uE8C8", hasSelection, [](MainWindow& window) { window.CopySelectedChordsAsync(false); });
        add(L"MenuPasteChordsHere", nullptr, L"\uE77F", canPaste, [at](MainWindow& window) { window.PasteChordsAsync(at); });
        menu.Items().Append(controls::MenuFlyoutSeparator{});
    }
}
