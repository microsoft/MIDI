// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"
#include "DockManager.h"

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // A control the template doesn't put where this layout expects stays ungrouped, so the
        // editor still opens. The mismatch is logged and traced.
        void GroupRange(_Inout_ std::vector<xaml::FrameworkElement>& elements,
            _In_ xaml::FrameworkElement const& first, _In_ xaml::FrameworkElement const& last, _In_ double spacing)
        {
            auto const begin = std::find(elements.begin(), elements.end(), first);
            auto const end = std::find(elements.begin(), elements.end(), last);
            if (!first || !last || begin == elements.end() || end == elements.end() || end < begin)
            {
                seq::TraceOperationFailure(L"clip.editor.layout", L"group", LOG_HR(E_UNEXPECTED));
                return;
            }
            seq::GroupControls(elements, first, last, spacing);
        }

        void GroupLabel(_Inout_ std::vector<xaml::FrameworkElement>& elements,
            _In_ xaml::FrameworkElement const& control)
        {
            auto const found = std::find(elements.begin(), elements.end(), control);
            if (found == elements.begin() || found == elements.end() || !(found - 1)->try_as<controls::TextBlock>())
            {
                seq::TraceOperationFailure(L"clip.editor.layout", L"groupLabel", LOG_HR(E_UNEXPECTED));
                return;
            }
            seq::GroupControls(elements, *(found - 1), control, 8);
        }

        double DesiredHeight(_In_ xaml::FrameworkElement const& element, _In_ double width)
        {
            element.Measure(foundation::Size{ static_cast<float>(width), std::numeric_limits<float>::infinity() });
            return element.DesiredSize().Height;
        }
    }

    void ClipEditorController::InitializeControlRows()
    {
        auto& ui = Widgets();
        auto const weak = WeakEditor();
        auto const changed = [weak]()
        {
            if (auto view = weak.get()) { view->QueueControlRows(); }
        };
        auto header = seq::TakeControlChildren(ui.EditorHeaderLeft);
        auto right = seq::TakeControlChildren(ui.EditorHeaderRight);
        if (!header.empty()) { GroupRange(header, header.front(), ui.EditorClipName, 8); }
        GroupLabel(right, ui.ValuesAsCombo);
        header.insert(header.end(), right.begin(), right.end());
        ui.EditorHeader.Children().Clear();
        ui.EditorHeader.ColumnDefinitions().Clear();

        auto const addNested = [&](controls::StackPanel const& panel, bool tools)
        {
            auto groups = seq::TakeControlChildren(panel);
            if (panel == ui.PatternTools)
            {
                GroupLabel(groups, ui.PatternStepsBox);
                GroupLabel(groups, ui.PatternStepSizeCombo);
                GroupLabel(groups, ui.PatternSwingBox);
            }
            else if (panel == ui.GeneratorTools)
            {
                GroupLabel(groups, ui.GeneratorTypeButton);
                GroupLabel(groups, ui.GeneratorBarsBox);
                GroupLabel(groups, ui.GeneratorStepSizeCombo);
            }
            else if (panel == ui.GeneratorSeedTools)
            {
                // By name: Parent() can be null before the pane's content is in a window.
                GroupRange(groups, ui.GeneratorEachPassText, ui.GeneratorPassToggles, 8);
            }
            panel.Orientation(controls::Orientation::Vertical);
            panel.Spacing(0);
            m_controlRows.push_back({ panel,
                std::make_unique<seq::SequencerControlRow>(panel, std::move(groups), 8, changed), tools });
        };
        for (auto const& panel : { ui.NotesTools, ui.PatternTools, ui.GeneratorTools, ui.GeneratorSeedTools, ui.PatternActions })
        {
            addNested(panel, false);
        }
        addNested(ui.PatternToolbarItems, true);
        m_controlRows.push_back({ ui.EditorHeader,
            std::make_unique<seq::SequencerControlRow>(ui.EditorHeader, std::move(header), 8, changed, true), false });

        std::vector<xaml::FrameworkElement> noteGroups;
        for (auto const& child : seq::TakeControlChildren(ui.NoteToolbar))
        {
            if (auto const strip = child.try_as<controls::StackPanel>())
            {
                auto groups = seq::TakeControlChildren(strip);
                noteGroups.insert(noteGroups.end(), groups.begin(), groups.end());
            }
            else { noteGroups.push_back(child); }
        }
        GroupRange(noteGroups, ui.NoteToolsSeparator, ui.NoteEditButton, 6);
        ui.NoteToolbar.ColumnDefinitions().Clear();
        m_controlRows.push_back({ ui.NoteToolbar,
            std::make_unique<seq::SequencerControlRow>(ui.NoteToolbar, std::move(noteGroups), 6, changed), true });

        Root().Loaded([weak](auto const&, auto const&) noexcept
        {
            if (auto view = weak.get()) { view->QueueControlRows(true); }
        });
        m_scrollbarSizeChanged = m_editorAcrossBar.SizeChanged(winrt::auto_revoke, [weak](auto const&, auto const&) noexcept
        {
            if (auto view = weak.get()) { view->QueueControlRows(); }
        });
        auto const resume = [weak]()
        {
            if (auto view = weak.get(); view && view->m_controlRowsDeferred) { view->QueueControlRows(); }
        };
        m_controlRowsPointerReleased = winrt::box_value(input::PointerEventHandler([resume](auto const&, auto const&) noexcept { resume(); }));
        m_controlRowsKeyReleased = winrt::box_value(input::KeyEventHandler([resume](auto const&, auto const&) noexcept { resume(); }));
        Root().AddHandler(xaml::UIElement::PointerReleasedEvent(), m_controlRowsPointerReleased, true);
        Root().AddHandler(xaml::UIElement::PointerCaptureLostEvent(), m_controlRowsPointerReleased, true);
        Root().AddHandler(xaml::UIElement::KeyUpEvent(), m_controlRowsKeyReleased, true);
    }

    _Use_decl_annotations_
    void ClipEditorController::AppendControlGroup(controls::StackPanel const& host, xaml::FrameworkElement const& control)
    {
        auto const found = std::find_if(m_controlRows.begin(), m_controlRows.end(),
            [&](auto const& row) { return row.Host == host; });
        if (found != m_controlRows.end()) { found->Row->Add(control); }
        else { host.Children().Append(control); }
    }

    _Use_decl_annotations_
    void ClipEditorController::QueueControlRows(bool force) noexcept
    {
        try
        {
            if (!m_owner || m_retired || m_controlRows.empty() || m_controlRowsArranging) { return; }
            m_controlRowsForce = m_controlRowsForce || force;
            if (std::exchange(m_controlRowsQueued, true)) { return; }
            auto reset = wil::scope_exit([&]() noexcept { m_controlRowsQueued = false; });
            THROW_HR_IF(RO_E_CLOSED, !EditorQueue().TryEnqueue(
                winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weak = WeakEditor()]() noexcept
            {
                try
                {
                    if (auto view = weak.get())
                    {
                        view->m_controlRowsQueued = false;
                        view->ArrangeControlRows(std::exchange(view->m_controlRowsForce, false));
                    }
                }
                catch (...)
                {
                    seq::TraceOperationFailure(L"clip.editor.layout", L"arrange", LOG_CAUGHT_EXCEPTION());
                    if (auto view = weak.get()) { view->App().ReportShellEditorFailure(); }
                }
            }));
            reset.release();
        }
        catch (...)
        {
            seq::TraceOperationFailure(L"clip.editor.layout", L"enqueue", LOG_CAUGHT_EXCEPTION());
            App().ReportShellEditorFailure();
        }
    }

    _Use_decl_annotations_
    void ClipEditorController::ArrangeControlRows(bool force)
    {
        if (HasFocusedField() || InGesture())
        {
            m_controlRowsDeferred = true;
            m_controlRowsForce = m_controlRowsForce || force;
            return;
        }
        m_controlRowsDeferred = false;
        auto& ui = Widgets();
        if (ui.EditorHeader.ActualWidth() > 0) { m_controlHeaderWidth = ui.EditorHeader.ActualWidth(); }
        if (ui.EditorBody.ActualWidth() > 0)
        {
            m_controlToolsWidth = ui.EditorBody.ActualWidth() - ui.EditorInspectorColumn.ActualWidth();
        }
        if (m_controlHeaderWidth <= 0 || m_controlToolsWidth <= 0) { return; }
        m_controlRowsArranging = true;
        auto finish = wil::scope_exit([&]() noexcept { m_controlRowsArranging = false; });
        seq::PreserveControlFocus(Root(), App().ShellPaneWindow(L"pane.clipEditor:" + ClipId()), [&]()
        {
            for (auto const& row : m_controlRows)
            {
                auto const padding = row.Tools ? ui.NoteToolbar.Padding() : ui.EditorHeader.Padding();
                auto const width = (row.Tools ? m_controlToolsWidth : m_controlHeaderWidth) - padding.Left - padding.Right;
                row.Row->Arrange(std::max(1.0, width), force);
            }
        });
        auto const header = DesiredHeight(ui.EditorHeader, m_controlHeaderWidth);
        auto const tools = std::max(DesiredHeight(ui.NoteToolbar, m_controlToolsWidth),
            DesiredHeight(ui.PatternToolbar, m_controlToolsWidth));
        auto const scrollbar = DesiredHeight(m_editorAcrossBar, m_controlToolsWidth);
        // The smallest usable canvas: the 22-DIP ruler, the 55-DIP velocity lane, the empty 26-DIP
        // automation/add row and what's left for the note roll. The default layout gives the
        // editor more than this.
        auto const root = Root().XamlRoot();
        auto const scale = root ? root.RasterizationScale() : 1.0;
        auto const pixelStep = themeengine::WholePixelStep(scale);
        auto const canvas = std::ceil(146.0 / pixelStep) * pixelStep;
        auto const rounded = [scale](double height) { return std::ceil(height * scale) / scale; };
        auto const minimum = rounded(header) + rounded(tools) + canvas + rounded(scrollbar);
        THROW_HR_IF(E_UNEXPECTED, !std::isfinite(minimum) || minimum < 146);
        if (std::abs(minimum - m_contentMinHeight) > 0.5)
        {
            m_contentMinHeight = minimum;
            if (auto const manager = App().m_dockManager)
            {
                manager->ContentMinimumChanged(L"pane.clipEditor:" + ClipId());
            }
        }
        m_editorPlates.Refresh();
        m_noteToolPlates.Refresh();
    }
}
