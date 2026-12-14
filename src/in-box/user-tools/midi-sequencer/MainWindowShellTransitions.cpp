// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "DockManager.h"

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    MainWindow::ShellTransitionOperation::ShellTransitionOperation(MainWindow& owner) noexcept :
        Owner(owner),
        Previous(std::move(owner.m_shellTransitionResult)),
        Collecting(std::exchange(owner.m_collectShellTransitionResults, true))
    {
        Owner.m_shellTransitionResult = {};
    }

    MainWindow::ShellTransitionOperation::~ShellTransitionOperation() noexcept
    {
        // A nested operation keeps the first failure of its caller, or contributes its own.
        if (!Collecting || !Previous.IsDone() || Owner.m_shellTransitionResult.IsDone())
        {
            Owner.m_shellTransitionResult = std::move(Previous);
        }
        Owner.m_collectShellTransitionResults = Collecting;
    }

    _Use_decl_annotations_
    void MainWindow::RecordShellTransitionResult(seq::CommandResult result) noexcept
    {
        if (!m_collectShellTransitionResults || m_shellTransitionResult.IsDone())
        {
            m_shellTransitionResult = std::move(result);
        }
    }

    _Use_decl_annotations_
    void MainWindow::ConfigureShellTransitions(docking::ui::DockOptions& options)
    {
        THROW_HR_IF(E_UNEXPECTED, options.mayTransition || options.transitionFinished || options.normalPlacement);
        auto const weak = get_weak();
        options.mayTransition = [weak](docking::DockTransition const& transition) noexcept
        {
            auto const window = weak.get();
            if (!window) { return false; }
            try
            {
                window->BeginShellLayoutApplyTransition(transition);
                auto result = window->PrepareShellTransition(transition);
                window->ReportShellDialogResult(result);
                window->RecordShellTransitionResult(result);
                return result.IsDone();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                window->RecordShellTransitionResult(seq::CommandResult{ .Status = seq::CommandStatus::Failed });
                window->ReportShellEditorFailure();
                return false;
            }
        };
        options.transitionFinished = [weak](auto const& transition, auto outcome) noexcept
        {
            if (auto window = weak.get())
            {
                window->FinishShellTransition(transition, outcome);
                window->FinishShellLayoutApplyTransition(transition, outcome);
            }
        };
        options.normalPlacement = [weak](docking::WindowId id, docking::Placement const&) -> std::optional<docking::Placement>
        {
            auto const window = weak.get();
            if (!window || !window->StagePresentationOwnsBounds()) { return std::nullopt; }
            auto const manager = window->m_dockManager.get();
            if (!manager) { return std::nullopt; }
            auto const place = manager->Current().Find(L"pane.stage");
            auto const host = place && place->window == id ? manager->Current().Window(id) : nullptr;
            if (host && host->placement.bounds.width > 0 && host->placement.bounds.height > 0) { return host->placement; }
            return std::nullopt;
        };
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::PrepareShellTransition(docking::DockTransition const& transition)
    {
        auto const owner = get_strong();
        auto const manager = m_dockManager.get();
        auto const document = m_document.Id();
        auto const navigation = m_editorNavigation;
        auto const current = [&]()
        {
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (!manager || m_dockManager.get() != manager) { return seq::CommandCanceled(seq::CanceledReason::Superseded); }
            if (m_document.Id() != document) { return seq::CommandStale(seq::StaleReason::DocumentChanged); }
            return navigation == m_editorNavigation ? seq::CommandDone() : seq::CommandCanceled(seq::CanceledReason::Superseded);
        };
        auto result = current();
        if (!result.IsDone()) { return result; }
        for (auto const& pane : transition.panes)
        {
            if (pane.pane.starts_with(L"pane.clipEditor:"))
            {
                result = FinishShellClipEditor(pane.pane, transition);
            }
            else if (pane.pane == L"pane.eventList" && !TryFinishEventListEdits())
            {
                result = seq::CommandNotAvailable(L"CommandNotAvailablePendingEventList");
            }
            else if (pane.pane == L"pane.mixer" && !TryFinishMixerEdits())
            {
                result = seq::CommandNotAvailable(L"CommandNotAvailablePendingMixerOffset");
            }
            else if (pane.pane == L"settings:appearance.style" && m_sequencerSettingsPages)
            {
                result = m_sequencerSettingsPages->FinishColorEdit(true);
            }
            if (!result.IsDone()) { return result; }
            result = current();
            if (!result.IsDone()) { return result; }
        }

        auto const stage = transition.before.Find(L"pane.stage");
        auto const movingStage = stage &&
            (std::find(transition.hostsRemoved.begin(), transition.hostsRemoved.end(), stage->window) != transition.hostsRemoved.end() ||
                std::find(transition.hostsPlaced.begin(), transition.hostsPlaced.end(), stage->window) != transition.hostsPlaced.end());
        if (auto const pane = transition.Find(L"pane.stage"); movingStage || (pane && (pane->HostChanges() || pane->Leaves())))
        {
            result = PrepareStageHostChange(true);
            if (!result.IsDone()) { return result; }
        }
        if (transition.Find(L"pane.stage")) { ReleaseStageControls(); }
        if (transition.Find(L"pane.mixer")) { ReleaseMixerControls(); }
        return current();
    }

    _Use_decl_annotations_
    void MainWindow::FinishShellTransition(docking::DockTransition const& transition, docking::DockTransitionOutcome outcome) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            if (m_closing || !manager) { return; }
            if (outcome != docking::DockTransitionOutcome::Completed)
            {
                auto result = seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"The pane transition did not complete.");
                ReportShellDialogResult(result);
                RecordShellTransitionResult(std::move(result));
            }
            if (outcome == docking::DockTransitionOutcome::RolledBack) { return; }
            QueueRequiredShellPanes();
            FinishShellClipEditorTransition(transition, outcome);
            if (m_closing || manager != m_dockManager.get()) { return; }
            SetMixerPaneShown(docking::IsPaneShown(manager->Current(), manager->SlidOutPane(), L"pane.mixer"));
            if (m_closing || manager != m_dockManager.get()) { return; }
            auto const stageShown = docking::IsPaneShown(manager->Current(), manager->SlidOutPane(), L"pane.stage");
            SetStagePaneShown(stageShown);
            if (m_closing || manager != m_dockManager.get() || !stageShown) { return; }
            auto const registration = manager->Registration(L"pane.stage");
            THROW_HR_IF(E_UNEXPECTED, !registration);
            THROW_HR_IF(E_UNEXPECTED, !DispatcherQueue().TryEnqueue(
                winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                [weak = get_weak(), expected = std::weak_ptr{ m_dockManager }, registration]() noexcept
                {
                    auto const window = weak.get();
                    if (!window || window->m_closing || !window->IsShellManager(expected)) { return; }
                    auto const manager = window->m_dockManager.get();
                    try
                    {
                        auto const current = manager->Registration(registration.id);
                        if (current.registration != registration.registration || current.opening != registration.opening ||
                            !docking::IsPaneShown(manager->Current(), manager->SlidOutPane(), registration.id)) { return; }
                        auto result = window->RestoreStagePresentation();
                        window->ReportShellDialogResult(result);
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                        window->ReportShellEditorFailure();
                    }
                }));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            RecordShellTransitionResult(seq::CommandResult{ .Status = seq::CommandStatus::Failed });
            ReportShellEditorFailure();
        }
    }
}
