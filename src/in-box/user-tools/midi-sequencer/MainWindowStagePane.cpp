// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"

namespace winrt::midisequencer::implementation
{
    namespace
    {
        namespace windowing = winrt::Microsoft::UI::Windowing;
        constexpr wchar_t StagePaneId[] = L"pane.stage";
        constexpr wchar_t FullScreenSetting[] = L"StageFullScreen";

        seq::CommandResult PresentationFailed() noexcept
        {
            try { return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Stage presentation failed."); }
            catch (...) { return seq::CommandResult{ .Status = seq::CommandStatus::Failed }; }
        }
    }

    struct StagePanePresentation
    {
        bool ResumeFullScreen{ seq::AppSettings::Current().ReadNamedValue(FullScreenSetting, 0) != 0 };
        bool Changing{};
        winrt::weak_ref<xaml::Window> FullScreenHost{};
        windowing::AppWindowPresenter PreviousPresenter{ nullptr };
        midiapp::WindowPlacementInfo NormalBounds{};

        void Remember(_In_ bool fullScreen) noexcept
        {
            ResumeFullScreen = fullScreen;
            seq::AppSettings::Current().WriteNamedValue(FullScreenSetting, fullScreen ? 1 : 0);
        }
    };

    bool MainWindow::StagePresentationOwnsBounds() const noexcept
    {
        return m_stagePresentation && (m_stagePresentation->Changing || m_stagePresentation->PreviousPresenter != nullptr);
    }

    xaml::FrameworkElement MainWindow::CreateStagePane()
    {
        if (!m_stage) { BuildStageView(); }
        auto const legacy = RootGrid();
        uint32_t index{};
        if (legacy.Children().IndexOf(m_stage, index))
        {
            legacy.Children().RemoveAt(index);
        }
        if (m_stage.Parent() || media::VisualTreeHelper::GetParent(m_stage))
        {
            throw winrt::hresult_illegal_method_call();
        }
        if (!m_stagePresentation) { m_stagePresentation = std::make_shared<StagePanePresentation>(); }
        controls::Grid::SetRow(m_stage, 0);
        controls::Grid::SetRowSpan(m_stage, 1);
        controls::Canvas::SetZIndex(m_stage, 0);
        automation::AutomationProperties::SetAutomationId(m_stage, L"StagePane");
        m_stage.TabFocusNavigation(input::KeyboardNavigationMode::Local);
        m_stage.Visibility(xaml::Visibility::Visible);
        return m_stage;
    }

    _Use_decl_annotations_
    void MainWindow::SetStagePaneShown(bool show) noexcept
    {
        try
        {
            bool const opening = show && !m_stageShown;
            m_stageShown = show;
            if (!show) { ReleaseStageControls(); }
            if (!m_stage) { return; }
            m_stage.Visibility(show ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            if (opening)
            {
                m_stageNowScene = -1;
                UpdateStageView(true);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the Stage pane.")
    }

    void MainWindow::ReleaseStageControls() noexcept
    {
        try
        {
            // Latches, remote controls and the transport are independent sources.
            ReleaseEffects(seq::EffectSource::Stage);
            for (auto const& view : m_intensityViews)
            {
                if (view.Stage && view.Slider) { view.Slider.ReleasePointerCaptures(); }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to release the Stage controls.")
    }

    void MainWindow::FocusStagePane() noexcept
    {
        try
        {
            if (!m_stageShown || !m_stage || !m_stage.IsLoaded()) { return; }
            auto const root = m_stage.XamlRoot();
            if (!root) { return; }
            // A filled host initially focuses Leave, the first tab stop, before the shell calls us.
            auto const focused = input::FocusManager::GetFocusedElement(root);
            for (auto node = focused.try_as<xaml::DependencyObject>(); node; node = media::VisualTreeHelper::GetParent(node))
            {
                if (node == m_stageLeave) { break; }
                if (node == m_stage) { return; }
            }
            auto const scene = m_stageNowScene >= 0 && static_cast<size_t>(m_stageNowScene) < m_stagePads.size() ?
                static_cast<size_t>(m_stageNowScene) : 0;
            auto const button = scene < m_stagePads.size() ? m_stagePads[scene].Button : m_stageLeave;
            button.Focus(xaml::FocusState::Programmatic);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to focus the Stage pane.")
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::RunStageF11(bool stageFocused) noexcept
    {
        try
        {
            if (!ShellPanesReady()) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            if (!stageFocused || !IsShellPaneOpen(StagePaneId))
            {
                // Open also focuses. RestoreStagePresentation is the shell's post-open hook.
                return OpenShellPane(StagePaneId);
            }
            auto const state = m_stagePresentation;
            if (!state || state->Changing) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            if (state->PreviousPresenter) { return PrepareStageHostChange(false); }

            state->Changing = true;
            auto const guard = wil::scope_exit([&]() noexcept { state->Changing = false; });
            ReleaseStageControls();
            auto const floated = FloatShellPane(StagePaneId);
            if (!floated.IsDone()) { return floated; }
            auto const host = ShellPaneWindow(StagePaneId);
            if (!host || host.AppWindow().Id() == AppWindow().Id())
            {
                return seq::CommandNotAvailable(L"ShellHostUnavailable");
            }

            auto const window = host.AppWindow();
            auto const previous = window.Presenter();
            auto const normal = midiapp::WindowChrome::CapturePlacement(host);
            if (!previous || previous.Kind() != windowing::AppWindowPresenterKind::Overlapped ||
                !normal.Valid || normal.Width <= 0 || normal.Height <= 0)
            {
                return seq::CommandNotAvailable(L"ShellHostUnavailable");
            }

            auto const weak = winrt::make_weak(host);
            window.SetPresenter(windowing::AppWindowPresenterKind::FullScreen);
            state->FullScreenHost = weak;
            state->PreviousPresenter = previous;
            state->NormalBounds = normal;
            state->Remember(true);
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the Stage presentation.")
        return PresentationFailed();
    }

    seq::CommandResult MainWindow::RestoreStagePresentation() noexcept
    {
        try
        {
            auto const state = m_stagePresentation;
            // The layout has already put Stage on its remembered monitor (or a visible fallback).
            // FloatShellPane can itself rebuild the layout, so don't reenter that change.
            if (state && state->ResumeFullScreen && !state->Changing)
            {
                if (!IsShellPaneOpen(StagePaneId)) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
                if (state->PreviousPresenter)
                {
                    if (auto const old = state->FullScreenHost.get())
                    {
                        // A live full-screen window must be normalized before it loses this pane.
                        return old == ShellPaneWindow(StagePaneId) ? seq::CommandDone() : seq::CommandStale(seq::StaleReason::ObjectGone);
                    }
                    // A destroyed host cannot be normalized. Its presenter doesn't belong to the replacement.
                    state->PreviousPresenter = nullptr;
                }
                return RunStageF11(true);
            }
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to restore the saved Stage presentation.")
        return PresentationFailed();
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::PrepareStageHostChange(bool rememberFullScreen) noexcept
    {
        try
        {
            ReleaseStageControls();
            auto const state = m_stagePresentation;
            if (!state) { return seq::CommandDone(); }
            if (!state->PreviousPresenter)
            {
                if (!rememberFullScreen && !state->Changing && state->ResumeFullScreen) { state->Remember(false); }
                return seq::CommandDone();
            }
            if (state->Changing) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            state->Changing = true;
            auto const guard = wil::scope_exit([&]() noexcept { state->Changing = false; });
            auto const host = state->FullScreenHost.get();
            if (!host)
            {
                state->PreviousPresenter = nullptr;
                state->Remember(rememberFullScreen);
                return seq::CommandStale(seq::StaleReason::ObjectGone);
            }
            if (host != ShellPaneWindow(StagePaneId))
            {
                return seq::CommandStale(seq::StaleReason::ObjectGone);
            }

            // Restore the actual normal presenter (including its pin and resizing options).
            // The shell captures normal, monitor-relative layout bounds only after this hook.
            host.AppWindow().SetPresenter(state->PreviousPresenter);
            auto const& bounds = state->NormalBounds;
            midiapp::WindowChrome::RestorePlacement(host, bounds, bounds.Width, bounds.Height);
            state->PreviousPresenter = nullptr;
            state->FullScreenHost = {};
            state->Remember(rememberFullScreen);
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to restore the normal Stage window.")
        return PresentationFailed();
    }

    seq::CommandResult MainWindow::RunStageEscape() noexcept
    {
        try
        {
            if (!ShellPanesReady() || !IsShellPaneOpen(StagePaneId)) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            if (m_stagePresentation && m_stagePresentation->PreviousPresenter) { return PrepareStageHostChange(false); }
            return HideShellPane(StagePaneId);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to leave the Stage pane.")
        return PresentationFailed();
    }
}
