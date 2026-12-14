// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "DockManager.h"
#include "StringResources.h"

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // The toolbar's grip, beside its control rows, in epx.
        constexpr double ToolbarGripWidth = 18;
    }

    // The main window's title bar (DockOptions::mainTitleContent): the menus, then Undo and Redo.
    // The buttons are the ones in MainWindow.xaml, so UpdateUndoButtons still enables them, dims
    // them when there's nothing to undo or redo, and names the step in their tooltips.
    xaml::UIElement MainWindow::CreateShellTitleContent()
    {
        controls::StackPanel content;
        content.Orientation(controls::Orientation::Horizontal);
        content.Spacing(4);
        content.Children().Append(CreateShellMenu());

        auto const history = TitleHistoryButtons();
        if (auto const parent = history.Parent().try_as<controls::Panel>())
        {
            uint32_t index{};
            if (parent.Children().IndexOf(history, index)) { parent.Children().RemoveAt(index); }
        }
        // As tall as the menu items, which stop 1 epx above the title bar's bottom border.
        history.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, 1));
        history.VerticalAlignment(xaml::VerticalAlignment::Stretch);
        history.Visibility(xaml::Visibility::Visible);
        content.Children().Append(history);
        return content;
    }

    xaml::UIElement MainWindow::CreateShellSettingsButton()
    {
        controls::Button button;
        button.Style(xaml::Application::Current().Resources().Lookup(winrt::box_value(L"DockIconButton")).as<xaml::Style>());
        button.Width(32);
        button.Height(28);
        controls::FontIcon glyph;
        glyph.Glyph(L"\uE713");
        glyph.FontSize(14);
        button.Content(glyph);
        auto const name = ::midisequencer::resources::GetString(L"ShellSettingsButtonName");
        automation::AutomationProperties::SetName(button, name);
        automation::AutomationProperties::SetAutomationId(button, L"SettingsTitleButton");
        controls::ToolTipService::SetToolTip(button, winrt::box_value(name));
        button.Click([weak = get_weak(), expected = std::weak_ptr{ m_dockManager }](auto&&, auto&&) noexcept
        {
            try
            {
                if (auto window = weak.get(); window && !window->m_closing && window->IsShellManager(expected))
                {
                    if (!window->ShowShellSettings().IsDone() && !window->m_closing)
                    {
                        window->ShowMessage(::midisequencer::resources::GetString(L"ShellHostUnavailable"));
                    }
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show Settings from the title bar.")
        });
        return button;
    }

    xaml::UIElement MainWindow::CreateShellToolbarHost()
    {
        if (!m_transportRow) { SetUpShellToolbarRows(); }
        controls::Grid host;
        // A floating window gives the toolbar its whole height. Keep the rows, and the grip that
        // spans them, at the top instead of stretching the grip down the window.
        host.VerticalAlignment(xaml::VerticalAlignment::Top);
        controls::ColumnDefinition handleColumn;
        handleColumn.Width(xaml::GridLengthHelper::Auto());
        host.ColumnDefinitions().Append(handleColumn);
        host.ColumnDefinitions().Append(controls::ColumnDefinition{});

        controls::Grid handle;
        handle.Width(ToolbarGripWidth);
        handle.Background(media::SolidColorBrush{ winrt::Microsoft::UI::Colors::Transparent() });
        handle.IsTabStop(true);
        handle.UseSystemFocusVisuals(true);
        automation::AutomationProperties::SetAutomationId(handle, L"ToolbarDragHandle");
        automation::AutomationProperties::SetName(handle, ::midisequencer::resources::GetString(L"ShellToolbarGripName"));
        controls::ToolTipService::SetToolTip(handle, winrt::box_value(::midisequencer::resources::GetString(L"ShellToolbarGripTip")));
        controls::FontIcon glyph;
        glyph.Glyph(L"\uE784");
        glyph.FontSize(12);
        glyph.IsHitTestVisible(false);
        handle.Children().Append(glyph);

        auto const current = [weak = get_weak(), expected = std::weak_ptr{ m_dockManager }]()
        {
            auto window = weak.get();
            if (!window || window->m_closing || !window->IsShellManager(expected)) { return winrt::com_ptr<MainWindow>{}; }
            return window;
        };
        handle.PointerPressed([current](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args) noexcept
        {
            try
            {
                if (auto window = current())
                {
                    window->m_dockManager->OnTabPointerPressed(L"bar.toolbar", sender.as<xaml::UIElement>(), args);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to start moving the toolbar.")
        });
        handle.PointerMoved([current](auto const&, input::PointerRoutedEventArgs const& args) noexcept
        {
            try
            {
                if (auto window = current()) { window->m_dockManager->OnTabPointerMoved(args); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to move the toolbar.")
        });
        handle.PointerReleased([current](auto const&, input::PointerRoutedEventArgs const& args) noexcept
        {
            try
            {
                if (auto window = current()) { window->m_dockManager->OnTabPointerReleased(args); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to finish moving the toolbar.")
        });
        handle.ContextRequested([current](xaml::UIElement const& sender, input::ContextRequestedEventArgs const& args) noexcept
        {
            try
            {
                if (auto window = current())
                {
                    // A right-click opens the menu at the pointer; Shift+F10 opens it at the toolbar.
                    foundation::Point point{};
                    std::optional<foundation::Point> at;
                    if (args.TryGetPosition(sender, point)) { at = point; }
                    window->m_dockManager->ShowPaneMenu(L"bar.toolbar", false, sender, at);
                    args.Handled(true);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to open the toolbar menu.")
        });
        host.Children().Append(handle);
        controls::Grid::SetColumn(TransportBar(), 1);
        host.Children().Append(TransportBar());
        return host;
    }

    std::optional<foundation::Size> MainWindow::ShellToolbarFloatSize()
    {
        if (m_closing || !m_transportRow) { return std::nullopt; }
        auto const row = m_transportRow->OneRowSize();
        if (!(row.Width > 0) || !(row.Height > 0)) { return std::nullopt; }
        // The grip, then the transport bar with every control group on one row inside its border and padding.
        auto const bar = TransportBar();
        auto const padding = bar.Padding();
        auto const border = bar.BorderThickness();
        auto const width = ToolbarGripWidth + border.Left + padding.Left + row.Width + padding.Right + border.Right;
        auto const height = std::max(bar.MinHeight(), border.Top + padding.Top + row.Height + padding.Bottom + border.Bottom);
        return foundation::Size{ static_cast<float>(std::ceil(width)), static_cast<float>(std::ceil(height)) };
    }

    void MainWindow::SetUpShellToolbarRows()
    {
        auto elements = seq::TakeControlChildren(TransportLeft());
        auto const right = seq::TakeControlChildren(TransportRight());
        elements.insert(elements.end(), right.begin(), right.end());
        auto const spacing = TransportLeft().Spacing();
        auto const group = [&](xaml::FrameworkElement const& first, xaml::FrameworkElement const& last)
        {
            m_transportGroups.push_back(seq::GroupControls(elements, first, last, spacing));
        };
        group(GoToStartButton(), PerformanceToggle());
        group(LoopToggle(), MetronomeMenuButton());
        group(LiveTransposeToggle(), LiveTransposeMenuButton());
        group(TransportSeparator1(), PositionDisplay());
        group(TempoDisplay(), SpeedButton());
        group(TransportSeparator2(), LaunchCombo());
        group(SnapLabel(), SnapCombo());

        auto const bar = TransportBar();
        uint32_t index{};
        THROW_HR_IF(E_UNEXPECTED, !bar.Children().IndexOf(TransportLeft(), index));
        bar.Children().RemoveAt(index);
        THROW_HR_IF(E_UNEXPECTED, !bar.Children().IndexOf(TransportRight(), index));
        bar.Children().RemoveAt(index);
        bar.ColumnDefinitions().Clear();
        auto const weak = get_weak();
        m_transportRow = std::make_unique<seq::SequencerControlRow>(bar, std::move(elements), spacing, [weak]()
        {
            if (auto window = weak.get()) { window->QueueShellToolbarRows(); }
        }, true);
        bar.Loaded([weak](auto const&, auto const&) noexcept
        {
            if (auto window = weak.get()) { window->QueueShellToolbarRows(true); }
        });
    }

    _Use_decl_annotations_
    void MainWindow::QueueShellToolbarRows(bool force) noexcept
    {
        try
        {
            if (m_closing || !m_transportRow || m_transportFitting) { return; }
            m_transportFitForce = m_transportFitForce || force;
            if (std::exchange(m_transportFitQueued, true)) { return; }
            auto reset = wil::scope_exit([&]() noexcept { m_transportFitQueued = false; });
            THROW_HR_IF(RO_E_CLOSED, !DispatcherQueue().TryEnqueue(
                winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                [weak = get_weak(), expected = std::weak_ptr{ m_dockManager }]() noexcept
            {
                try
                {
                    auto window = weak.get();
                    if (!window) { return; }
                    window->m_transportFitQueued = false;
                    if (window->m_closing || !window->IsShellManager(expected)) { return; }
                    auto const bar = window->TransportBar();
                    auto const padding = bar.Padding();
                    auto const width = bar.ActualWidth() - padding.Left - padding.Right;
                    if (!bar.IsLoaded() || width <= 0) { return; }
                    window->m_transportFitting = true;
                    auto finish = wil::scope_exit([&]() noexcept { window->m_transportFitting = false; });
                    auto const forceLayout = std::exchange(window->m_transportFitForce, false);
                    seq::PreserveControlFocus(bar, window->ShellPaneWindow(L"bar.toolbar"), [&]()
                    {
                        auto const spacing = window->TransportLeft().Spacing();
                        for (auto const& group : window->m_transportGroups) { group.Spacing(spacing); }
                        window->m_transportRow->SetSpacing(spacing);
                        window->m_transportRow->Arrange(width, forceLayout);
                    });
                    window->m_traceToolbarPlateFrame = true;
                    window->m_transportPlates.Refresh();
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to arrange the toolbar's control groups.")
            }));
            reset.release();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to queue the toolbar's control groups.")
    }
}
