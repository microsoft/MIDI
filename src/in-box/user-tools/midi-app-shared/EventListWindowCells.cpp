// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Typing a value in its row of the event list (EventListOptions::EditInRows). A box is put over
// one cell of one row's container. The list is virtualized, so the box only lives as long as the
// row is on screen: scrolling it away, or a new set of rows, saves what was typed (or drops it,
// when the rows changed under it) and takes the box away. A value is handed to the app with the
// snapshot its row came from, so it can never land on a different event.

#include "pch.h"
#include "EventListWindow.h"

#include <format>

namespace midiapp
{
    namespace
    {
        namespace ui = ::winrt::Microsoft::UI::Xaml;
        namespace uic = ::winrt::Microsoft::UI::Xaml::Controls;
        namespace uii = ::winrt::Microsoft::UI::Xaml::Input;
        namespace uim = ::winrt::Microsoft::UI::Xaml::Media;
        namespace uia = ::winrt::Microsoft::UI::Xaml::Automation;
        namespace wf = ::winrt::Windows::Foundation;

        // The row template's children, as laid out in EventListWindow.cpp.
        constexpr uint32_t CellCount = 8;
        constexpr uint32_t CellMarker = 0;

        // How far Tab looks for the next row with a value to type in.
        constexpr size_t CellSearchRows = 200;

        // A row that isn't on screen yet gets this many goes at showing up.
        constexpr uint32_t PendingCellAttempts = 10;

        uint32_t CellOf(_In_ EventListColumn column) noexcept
        {
            switch (column)
            {
            case EventListColumn::Time:     return 1;
            case EventListColumn::Group:    return 3;
            case EventListColumn::Channel:  return 4;
            case EventListColumn::Details:  return 6;
            case EventListColumn::Length:   return 7;
            default:                        return UINT32_MAX;
            }
        }

        EventListColumn ColumnOfCell(_In_ int32_t cell) noexcept
        {
            switch (cell)
            {
            case 1:  return EventListColumn::Time;
            case 3:  return EventListColumn::Group;
            case 4:  return EventListColumn::Channel;
            case 6:  return EventListColumn::Details;
            case 7:  return EventListColumn::Length;
            default: return EventListColumn::None;
            }
        }

        std::vector<EventListCell> CellsOf(_In_ std::vector<EventListEditField> const& fields)
        {
            std::vector<EventListCell> cells{};
            cells.reserve(fields.size());

            for (auto const& field : fields)
            {
                cells.push_back(EventListCell{ field.Id, field.Column });
            }

            return cells;
        }

        std::wstring CellName(_In_ winrt::hstring const& format, _In_ winrt::hstring const& name, _In_ size_t row)
        {
            try
            {
                auto const number = row + 1;
                return std::vformat(std::wstring_view{ format }, std::make_wformat_args(name, number));
            }
            catch (...)
            {
                return std::wstring{ name };
            }
        }

        bool IsInside(_In_ ui::DependencyObject current, _In_ ui::DependencyObject const& target)
        {
            while (current != nullptr && target != nullptr)
            {
                if (current == target)
                {
                    return true;
                }

                current = uim::VisualTreeHelper::GetParent(current);
            }

            return false;
        }
    }

    bool EventListWindow::EditsInRows() const noexcept
    {
        return m_options.EditInRows && m_callbacks.EditFields && m_callbacks.ApplyEdit;
    }

    _Use_decl_annotations_
    std::vector<EventListEditField> EventListWindow::RowCells(EventListRow const& row) const
    {
        std::vector<EventListEditField> cells{};

        if (!EditsInRows())
        {
            return cells;
        }

        for (auto& field : m_callbacks.EditFields(row).Fields)
        {
            if (CellOf(field.Column) != UINT32_MAX)
            {
                cells.push_back(std::move(field));
            }
        }

        return cells;
    }

    _Use_decl_annotations_
    size_t EventListWindow::FilteredIndexOf(uint32_t rowIndex) const noexcept
    {
        if (m_filtered == nullptr || m_filteredFor != m_snapshot.get())
        {
            return SIZE_MAX;
        }

        auto const found = std::lower_bound(m_filtered->begin(), m_filtered->end(), rowIndex);

        if (found == m_filtered->end() || *found != rowIndex)
        {
            return SIZE_MAX;
        }

        return static_cast<size_t>(std::distance(m_filtered->begin(), found));
    }

    _Use_decl_annotations_
    bool EventListWindow::RequestCell(size_t filteredIndex, uint32_t fieldId, EventListColumn column, bool anyCell) noexcept
    {
        try
        {
            auto const row = RowAt(filteredIndex);

            if (row == nullptr)
            {
                return false;
            }

            auto const cells = RowCells(*row);
            auto const pick = PickEventListCell(CellsOf(cells), fieldId, column, anyCell);

            if (pick == SIZE_MAX)
            {
                return false;
            }

            auto const rowIndex = (*m_filtered)[filteredIndex];
            m_pendingCell = PendingCell{ rowIndex, cells[pick].Id, false, 0 };

            if (m_list.SelectedIndex() != static_cast<int32_t>(filteredIndex) || SelectedCount() != 1)
            {
                m_list.SelectedIndex(static_cast<int32_t>(filteredIndex));
            }

            m_list.ScrollIntoView(winrt::box_value(rowIndex));
            TryPendingCell();

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return false;
    }

    _Use_decl_annotations_
    void EventListWindow::RequestRowFocus(size_t filteredIndex) noexcept
    {
        try
        {
            if (RowAt(filteredIndex) == nullptr)
            {
                m_list.Focus(ui::FocusState::Keyboard);
                return;
            }

            auto const rowIndex = (*m_filtered)[filteredIndex];

            if (m_list.SelectedIndex() != static_cast<int32_t>(filteredIndex) || SelectedCount() != 1)
            {
                m_list.SelectedIndex(static_cast<int32_t>(filteredIndex));
            }

            m_pendingCell = PendingCell{ rowIndex, 0, true, 0 };
            m_list.ScrollIntoView(winrt::box_value(rowIndex));
            TryPendingCell();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void EventListWindow::TryPendingCell() noexcept
    {
        try
        {
            if (!m_pendingCell.has_value() || m_closing || !m_root.IsLoaded())
            {
                return;
            }

            auto& pending = m_pendingCell.value();
            auto const filteredIndex = FilteredIndexOf(pending.RowIndex);

            if (filteredIndex == SIZE_MAX)
            {
                m_pendingCell.reset();
                return;
            }

            auto const container = m_list.ContainerFromIndex(static_cast<int32_t>(filteredIndex)).try_as<uic::ListViewItem>();
            auto ready = container != nullptr && container.ContentTemplateRoot() != nullptr;

            if (ready)
            {
                auto const done = pending;

                if (done.FocusOnly)
                {
                    m_pendingCell.reset();
                    container.Focus(ui::FocusState::Keyboard);
                    return;
                }

                ready = false;

                if (auto const row = RowAt(filteredIndex))
                {
                    for (auto const& field : RowCells(*row))
                    {
                        if (field.Id == done.FieldId)
                        {
                            ready = OpenCellEditor(container, filteredIndex, field);
                            break;
                        }
                    }
                }

                if (ready)
                {
                    m_pendingCell.reset();
                    return;
                }
            }

            // The row isn't on screen yet. Try again once the list has laid it out.
            if (!m_pendingCell.has_value() || ++m_pendingCell->Attempts > PendingCellAttempts)
            {
                m_pendingCell.reset();
                return;
            }

            auto const weak = weak_from_this();

            if (!m_root.DispatcherQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weak]()
            {
                if (auto const self = weak.lock())
                {
                    self->TryPendingCell();
                }
            }))
            {
                m_pendingCell.reset();
            }
        }
        catch (...)
        {
            m_pendingCell.reset();
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool EventListWindow::OpenCellEditor(uic::ListViewItem const& container, size_t filteredIndex, EventListEditField const& field) noexcept
    {
        try
        {
            CloseCellEditor();

            auto const root = container.ContentTemplateRoot().try_as<uic::Grid>();
            auto const cell = CellOf(field.Column);
            auto const row = RowAt(filteredIndex);

            if (root == nullptr || row == nullptr || cell == UINT32_MAX || root.Children().Size() < CellCount)
            {
                return false;
            }

            auto const hidden = root.Children().GetAt(cell);
            auto const name = field.Name.empty() ? field.Label : field.Name;

            uic::TextBox box{};
            box.Text(field.Value);
            box.FontSize(12);
            box.FontFamily(uim::FontFamily{ L"Consolas" });
            box.MinHeight(0);
            box.MinWidth(0);
            box.Height(24);
            box.Padding(ui::Thickness{ 6, 2, 6, 2 });
            box.VerticalAlignment(ui::VerticalAlignment::Center);
            box.IsSpellCheckEnabled(false);
            uia::AutomationProperties::SetName(box, winrt::hstring{ CellName(m_strings.CellNameFormat, name, filteredIndex) });
            uia::AutomationProperties::SetHelpText(box, field.Label);
            uic::ToolTipService::SetToolTip(box, winrt::box_value(field.Label));

            // The frame turns red when what's typed can't be used.
            uic::Border frame{};
            frame.Child(box);
            frame.CornerRadius(ui::CornerRadius{ 4, 4, 4, 4 });
            frame.BorderThickness(ui::Thickness{ 0, 0, 0, 0 });
            frame.VerticalAlignment(ui::VerticalAlignment::Center);

            ui::FrameworkElement editor = frame;

            // The details hold several values, so the one being typed says which it is.
            if (field.Column == EventListColumn::Details)
            {
                uic::TextBlock label{};
                label.Text(name);
                label.FontSize(12);
                label.VerticalAlignment(ui::VerticalAlignment::Center);

                if (m_quietBrushSource != nullptr)
                {
                    label.Foreground(m_quietBrushSource.Background());
                }

                // The box's own name says it already.
                uia::AutomationProperties::SetAccessibilityView(label, uia::Peers::AccessibilityView::Raw);

                frame.MinWidth(80);

                uic::StackPanel panel{};
                panel.Orientation(uic::Orientation::Horizontal);
                panel.Spacing(6);
                panel.VerticalAlignment(ui::VerticalAlignment::Center);
                panel.Children().Append(label);
                panel.Children().Append(frame);
                editor = panel;
            }

            uic::Grid::SetColumn(editor, static_cast<int32_t>(cell));
            hidden.Visibility(ui::Visibility::Collapsed);
            root.Children().Append(editor);

            auto const id = ++m_cellIds;
            auto const weak = weak_from_this();

            box.LostFocus([weak, id](auto&&, auto&&)
            {
                if (auto const self = weak.lock())
                {
                    self->OnCellLostFocus(id);
                }
            });

            box.TextChanged([weak, id](auto&&, auto&&)
            {
                auto const self = weak.lock();

                if (self == nullptr || !self->m_cell.has_value() || self->m_cell->Id != id)
                {
                    return;
                }

                try
                {
                    auto& open = self->m_cell.value();
                    open.Frame.BorderThickness(ui::Thickness{ 0, 0, 0, 0 });
                    uia::AutomationProperties::SetHelpText(open.Box, open.Field.Label);
                    uic::ToolTipService::SetToolTip(open.Box, winrt::box_value(open.Field.Label));
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            });

            box.Loaded([weak, id](auto&&, auto&&)
            {
                auto const self = weak.lock();

                if (self == nullptr || !self->m_cell.has_value() || self->m_cell->Id != id)
                {
                    return;
                }

                try
                {
                    self->m_cell->Box.Focus(ui::FocusState::Keyboard);
                    self->m_cell->Box.SelectAll();
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            });

            CellEditor open{};
            open.Id = id;
            open.RowIndex = (*m_filtered)[filteredIndex];
            open.FilteredIndex = filteredIndex;
            open.Row = *row;
            open.Field = field;
            open.Cell = cell;
            open.Container = container;
            open.Root = root;
            open.Editor = editor;
            open.Frame = frame;
            open.Box = box;
            open.Hidden = hidden;
            m_cell = std::move(open);

            m_lastCellField = field.Id;
            m_lastCellColumn = field.Column;

            // Not loaded yet the first time; Loaded does it then.
            box.Focus(ui::FocusState::Keyboard);
            box.SelectAll();

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return false;
    }

    void EventListWindow::CloseCellEditor() noexcept
    {
        if (!m_cell.has_value())
        {
            return;
        }

        // Gone first, so the box losing focus as it's taken away does nothing.
        auto const cell = std::move(m_cell.value());
        m_cell.reset();

        try
        {
            if (cell.Hidden != nullptr)
            {
                cell.Hidden.Visibility(ui::Visibility::Visible);
            }

            if (cell.Root != nullptr && cell.Editor != nullptr)
            {
                uint32_t index{ 0 };

                if (cell.Root.Children().IndexOf(cell.Editor, index))
                {
                    cell.Root.Children().RemoveAt(index);
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void EventListWindow::QueueCellCommit(CellMove move, bool quiet) noexcept
    {
        try
        {
            if (!m_cell.has_value() || m_cell->CommitQueued || !IsOpen())
            {
                return;
            }

            auto& cell = m_cell.value();

            CellCommit commit{};
            commit.Id = cell.Id;
            commit.Snapshot = m_snapshot;
            commit.RowIndex = cell.RowIndex;
            commit.Row = cell.Row;
            commit.Field = cell.Field;
            commit.Text = std::wstring{ cell.Box.Text() };
            commit.Move = move;
            commit.Quiet = quiet;

            // Later, out of the key, focus or scrolling event: saving puts new rows in the list.
            auto const weak = weak_from_this();

            cell.CommitQueued = true;
            ++m_queuedCellCommits;

            if (!m_root.DispatcherQueue().TryEnqueue([weak, commit = std::move(commit)]() mutable
            {
                if (auto const self = weak.lock())
                {
                    self->RunCellCommit(std::move(commit));
                }
            }))
            {
                cell.CommitQueued = false;
                --m_queuedCellCommits;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool EventListWindow::RunCellCommit(CellCommit commit, bool finishOnly) noexcept
    {
        try
        {
            if (m_queuedCellCommits > 0)
            {
                --m_queuedCellCommits;
            }

            if (m_closing)
            {
                return false;
            }

            auto const isOpen = [this, id = commit.Id]() { return m_cell.has_value() && m_cell->Id == id; };

            // Its box is gone, such as scrolled away: still save it, but leave the list alone.
            if (!isOpen())
            {
                commit.Quiet = true;
            }
            else
            {
                m_cell->CommitQueued = false;

                if (commit.Quiet)
                {
                    CloseCellEditor();
                }
            }

            auto const changed = commit.Text != std::wstring_view{ commit.Field.Value };

            // The rows changed under it, so its row may be a different event now.
            if (commit.Snapshot != m_snapshot || !m_callbacks.ApplyEdit)
            {
                if (isOpen())
                {
                    CloseCellEditor();
                }

                if (changed)
                {
                    ShowMessage(m_strings.EditStale);
                }

                return !changed;
            }

            if (!changed)
            {
                auto const filteredIndex = FilteredIndexOf(commit.RowIndex);

                if (isOpen())
                {
                    CloseCellEditor();
                }

                if (!finishOnly && !commit.Quiet && filteredIndex != SIZE_MAX)
                {
                    ShowMessage({});

                    if (commit.Move == CellMove::None)
                    {
                        RequestRowFocus(filteredIndex);
                    }
                    else
                    {
                        MoveCell(filteredIndex, commit.Field, commit.Move);
                    }
                }

                return true;
            }

            auto const scroller = ListScroller();
            auto const offset = scroller != nullptr ? scroller.VerticalOffset() : 0.0;

            std::wstring problem{};

            m_committingCell = true;

            try
            {
                problem = m_callbacks.ApplyEdit(commit.Row, { EventListFieldValue{ commit.Field.Id, commit.Text } });
            }
            catch (...)
            {
                m_committingCell = false;
                throw;
            }

            m_committingCell = false;

            auto const replaced = commit.Snapshot != m_snapshot;

            if (!problem.empty())
            {
                ShowMessage(winrt::hstring{ problem });

                // Keeps the box open, with what was typed, to fix or Esc.
                if (!replaced && !commit.Quiet && isOpen())
                {
                    ShowCellProblem(winrt::hstring{ problem });
                    return false;
                }

                CloseCellEditor();

                if (replaced)
                {
                    ShowViewAfterCommit(offset, SIZE_MAX);
                }

                return false;
            }

            ShowMessage({});
            CloseCellEditor();

            // The app picked the event it changed, wherever it is now.
            auto const selected = m_list.SelectedIndex();
            auto const target = selected >= 0 && RowAt(static_cast<size_t>(selected)) != nullptr ? static_cast<size_t>(selected) : SIZE_MAX;

            if (replaced)
            {
                ShowViewAfterCommit(offset, commit.Quiet ? SIZE_MAX : target);
            }

            if (finishOnly || commit.Quiet)
            {
                return true;
            }

            if (target == SIZE_MAX)
            {
                m_list.Focus(ui::FocusState::Keyboard);
                return true;
            }

            if (commit.Move == CellMove::None)
            {
                RequestRowFocus(target);
            }
            else
            {
                MoveCell(target, commit.Field, commit.Move);
            }
            return true;
        }
        catch (...)
        {
            m_committingCell = false;
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void EventListWindow::MoveCell(size_t filteredIndex, EventListEditField const& field, CellMove move) noexcept
    {
        try
        {
            auto const size = m_filtered != nullptr ? m_filtered->size() : 0;

            if (move == CellMove::Next || move == CellMove::Previous)
            {
                auto const forward = move == CellMove::Next;

                if (auto const row = RowAt(filteredIndex))
                {
                    auto const cells = RowCells(*row);
                    auto const step = StepEventListCell(CellsOf(cells), field.Id, forward);

                    if (step != SIZE_MAX && RequestCell(filteredIndex, cells[step].Id, cells[step].Column, false))
                    {
                        return;
                    }
                }

                // On to the next row that has a value to type in.
                for (size_t distance = 1; distance <= CellSearchRows; ++distance)
                {
                    if (forward ? filteredIndex + distance >= size : distance > filteredIndex)
                    {
                        break;
                    }

                    auto const candidate = forward ? filteredIndex + distance : filteredIndex - distance;
                    auto const row = RowAt(candidate);

                    if (row == nullptr)
                    {
                        break;
                    }

                    auto const cells = RowCells(*row);

                    if (!cells.empty())
                    {
                        auto const& pick = forward ? cells.front() : cells.back();

                        if (RequestCell(candidate, pick.Id, pick.Column, false))
                        {
                            return;
                        }
                    }
                }

                RequestRowFocus(filteredIndex);
                return;
            }

            auto const up = move == CellMove::Up;

            if (up ? filteredIndex == 0 : filteredIndex + 1 >= size)
            {
                RequestRowFocus(filteredIndex);
                return;
            }

            auto const next = up ? filteredIndex - 1 : filteredIndex + 1;

            // The same value in the next row, or just the row when it has no such value.
            if (!RequestCell(next, field.Id, field.Column, false))
            {
                RequestRowFocus(next);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void EventListWindow::ShowViewAfterCommit(double offset, size_t keepFiltered) noexcept
    {
        try
        {
            auto const scroller = ListScroller();

            if (scroller == nullptr)
            {
                return;
            }

            // The new rows are laid out before the list is placed over them.
            m_list.UpdateLayout();

            auto target = offset;

            // Where it was, unless the event moved out of view; then to it.
            if (keepFiltered != SIZE_MAX && m_rowHeight > 0)
            {
                auto const top = static_cast<double>(keepFiltered) * m_rowHeight;
                auto const viewport = scroller.ViewportHeight();

                if (top < offset || top + m_rowHeight > offset + viewport)
                {
                    target = (std::max)(0.0, top - viewport / 3.0);
                }
            }

            scroller.ChangeView(nullptr, wf::IReference<double>{ target }, nullptr, true);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void EventListWindow::ShowCellProblem(winrt::hstring const& problem) noexcept
    {
        try
        {
            if (!m_cell.has_value())
            {
                return;
            }

            auto& cell = m_cell.value();

            if (m_errorBrushSource != nullptr)
            {
                cell.Frame.BorderBrush(m_errorBrushSource.Background());
            }

            cell.Frame.BorderThickness(ui::Thickness{ 2, 2, 2, 2 });
            uia::AutomationProperties::SetHelpText(cell.Box, problem);
            uic::ToolTipService::SetToolTip(cell.Box, winrt::box_value(problem));

            cell.Box.Focus(ui::FocusState::Keyboard);
            cell.Box.SelectAll();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void EventListWindow::OnCellKey(uii::KeyRoutedEventArgs const& args) noexcept
    {
        try
        {
            using winrt::Windows::System::VirtualKey;

            if (!m_cell.has_value())
            {
                return;
            }

            auto const shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;

            switch (args.Key())
            {
            case VirtualKey::Enter:
                QueueCellCommit(CellMove::None, false);
                args.Handled(true);
                break;

            case VirtualKey::Escape:
            {
                // What was there stays.
                auto const filteredIndex = m_cell->FilteredIndex;
                CloseCellEditor();
                ShowMessage({});
                RequestRowFocus(filteredIndex);
                args.Handled(true);
                break;
            }

            case VirtualKey::Tab:
                QueueCellCommit(shift ? CellMove::Previous : CellMove::Next, false);
                args.Handled(true);
                break;

            case VirtualKey::Up:
                QueueCellCommit(CellMove::Up, false);
                args.Handled(true);
                break;

            case VirtualKey::Down:
                QueueCellCommit(CellMove::Down, false);
                args.Handled(true);
                break;

            // The list would move its selection away from the row being typed in.
            case VirtualKey::PageUp:
            case VirtualKey::PageDown:
                args.Handled(true);
                break;

            default:
                break;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void EventListWindow::OnCellLostFocus(uint64_t id) noexcept
    {
        try
        {
            if (!m_cell.has_value() || m_cell->Id != id || m_cell->CommitQueued || m_committingCell || m_root == nullptr)
            {
                return;
            }

            // Focus in a pop-up, such as the box's own menu, or nowhere, isn't leaving the box.
            auto const focused = uii::FocusManager::GetFocusedElement(m_root.XamlRoot()).try_as<ui::DependencyObject>();

            if (focused == nullptr || IsInside(focused, m_cell->Box) || !IsInside(focused, m_root))
            {
                return;
            }

            QueueCellCommit(CellMove::None, true);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void EventListWindow::OnContainerChanging(uic::ContainerContentChangingEventArgs const& args) noexcept
    {
        try
        {
            auto const container = args.ItemContainer();

            if (container == nullptr)
            {
                return;
            }

            if (m_cell.has_value() && m_cell->Container == container)
            {
                auto const item = winrt::unbox_value_or<uint32_t>(args.Item(), UINT32_MAX);

                // The row being typed in scrolled away and its container is used for another.
                if (args.InRecycleQueue() || item != m_cell->RowIndex)
                {
                    QueueCellCommit(CellMove::None, true);
                    CloseCellEditor();
                }

                return;
            }

            // A container that once held a box gets its cells back.
            auto const root = container.ContentTemplateRoot().try_as<uic::Grid>();

            if (root == nullptr || root.Children().Size() <= CellCount)
            {
                return;
            }

            while (root.Children().Size() > CellCount)
            {
                root.Children().RemoveAtEnd();
            }

            for (uint32_t i = 0; i < CellCount; ++i)
            {
                if (i != CellMarker)
                {
                    root.Children().GetAt(i).Visibility(ui::Visibility::Visible);
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void EventListWindow::CheckCellInView() noexcept
    {
        try
        {
            if (!m_cell.has_value() || m_cell->CommitQueued)
            {
                return;
            }

            auto const scroller = ListScroller();
            auto const container = m_cell->Container;

            if (scroller == nullptr || container == nullptr)
            {
                return;
            }

            auto const top = container.TransformToVisual(scroller).TransformPoint(wf::Point{ 0, 0 }).Y;
            auto const height = static_cast<float>(container.ActualHeight());
            auto const viewport = static_cast<float>(scroller.ViewportHeight());

            if (top + height <= 0 || top >= viewport)
            {
                QueueCellCommit(CellMove::None, true);
                CloseCellEditor();
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool EventListWindow::IsInsideCellEditor(wf::IInspectable const& source) const
    {
        if (!m_cell.has_value() || source == nullptr)
        {
            return false;
        }

        return IsInside(source.try_as<ui::DependencyObject>(), m_cell->Editor);
    }

    _Use_decl_annotations_
    std::optional<std::pair<size_t, EventListColumn>> EventListWindow::CellAt(wf::IInspectable const& source) const
    {
        if (!source || !m_list) { return std::nullopt; }
        uic::ListViewItem container{ nullptr };
        for (auto current = source.try_as<ui::DependencyObject>(); current && current != m_list; current = uim::VisualTreeHelper::GetParent(current))
        {
            if (container = current.try_as<uic::ListViewItem>(); container) { break; }
        }
        if (!container) { return std::nullopt; }
        auto const root = container.ContentTemplateRoot().try_as<ui::DependencyObject>();
        ui::FrameworkElement cell{ nullptr };
        for (auto current = source.try_as<ui::DependencyObject>(); current && current != container; current = uim::VisualTreeHelper::GetParent(current))
        {
            if (uim::VisualTreeHelper::GetParent(current) == root)
            {
                cell = current.try_as<ui::FrameworkElement>();
                break;
            }
        }
        if (!cell) { return std::nullopt; }
        auto const column = ColumnOfCell(uic::Grid::GetColumn(cell));
        auto const index = m_list.IndexFromContainer(container);
        if (index < 0) { return std::nullopt; }
        return std::pair{ static_cast<size_t>(index), column };
    }

    _Use_decl_annotations_
    EventListInputActions EventListWindow::InputActions(wf::IInspectable const& source) const noexcept
    {
        try
        {
            if (!IsOpen() || m_queuedCellCommits > 0) { return {}; }
            if (m_cell)
            {
                if (!IsInsideCellEditor(source) || m_cell->CommitQueued || m_committingCell) { return {}; }
                EventListInputActions result{};
                result.CellEditor = true;
                auto const root = m_cell->Box.XamlRoot();
                result.CellEditorFocused = root &&
                    IsInside(uii::FocusManager::GetFocusedElement(root).try_as<ui::DependencyObject>(), m_cell->Box);
                return result;
            }
            auto const at = CellAt(source);
            if (!at) { return {}; }
            auto const snapshot = m_snapshot;
            auto const filtered = m_filtered;
            auto const row = RowAt(at->first);
            if (!row) { return {}; }
            auto const cells = RowCells(*row);
            if (!IsOpen() || snapshot != m_snapshot || filtered != m_filtered) { return {}; }
            EventListInputActions result{};
            result.Row = true;
            result.Selected = m_list.SelectedIndex() >= 0 && at->first == static_cast<size_t>(m_list.SelectedIndex());
            result.EditCell = at->second != EventListColumn::None && PickEventListCell(CellsOf(cells), 0, at->second, false) != SIZE_MAX;
            result.EditRow = !cells.empty() && SelectedCount() == 1;
            result.Jump = static_cast<bool>(m_callbacks.Jump);
            result.Delete = !cells.empty() && static_cast<bool>(m_callbacks.DeleteRows);
            return result;
        }
        catch (...) { LOG_CAUGHT_EXCEPTION(); return {}; }
    }

    _Use_decl_annotations_
    bool EventListWindow::StartCellEditAt(wf::IInspectable const& source) noexcept
    {
        try
        {
            if (!EditsInRows() || source == nullptr)
            {
                return false;
            }

            // A value still being saved puts new rows in the list: wait for it.
            if (m_queuedCellCommits > 0)
            {
                return true;
            }

            auto const at = CellAt(source);
            if (!at || at->second == EventListColumn::None) { return false; }
            CloseCellEditor();
            return RequestCell(at->first, 0, at->second, false);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return false;
    }

    bool EventListWindow::StartCellEditFromKey() noexcept
    {
        try
        {
            if (SelectedCount() != 1)
            {
                return false;
            }

            if (m_queuedCellCommits > 0)
            {
                return true;
            }

            auto const selected = m_list.SelectedIndex();

            if (selected < 0)
            {
                return false;
            }

            // The value typed last, when this row has it, so going down a column is quick.
            CloseCellEditor();
            return RequestCell(static_cast<size_t>(selected), m_lastCellField, m_lastCellColumn, true);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return false;
    }
}
