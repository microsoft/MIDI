// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "SequencerLayout.h"
#include "DockManager.h"

namespace winrt::midisequencer::implementation
{
    struct ShellLayoutApplyReceipt
    {
        std::weak_ptr<docking::ui::DockManager> Manager;
        docking::DockTransitionKind Kind{ docking::DockTransitionKind::Apply };
        docking::DockTransition const* Transition{ nullptr };
        std::optional<docking::DockTransitionOutcome> Outcome{};
        seq::CommandResult Result{};
        bool Invalid{ false };
    };

    _Use_decl_annotations_
    seq::CommandResult MainWindow::ApplyShellLayout(docking::Layout const& layout, std::vector<std::wstring>& warnings) noexcept
    {
        return RunShellLayoutTransition(layout, warnings, docking::DockTransitionKind::Apply);
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::RunShellLayoutTransition(docking::Layout const& layout,
        std::vector<std::wstring>& warnings, docking::DockTransitionKind kind) noexcept
    {
        warnings.clear();
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            auto const document = m_document.Id();
            if (m_closing || m_shellLayoutFinalized) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (!manager) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            THROW_HR_IF(E_INVALIDARG, kind != docking::DockTransitionKind::Start && kind != docking::DockTransitionKind::Apply);
            THROW_HR_IF(E_ILLEGAL_METHOD_CALL, kind == docking::DockTransitionKind::Start && m_shellStarted);
            if (m_shellLayoutApply)
            {
                return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Another pane layout application is in progress.");
            }

            auto initial = seq::MakeStoredSequencerLayout(layout);
            try
            {
                // A layout saved after a floating window holding the toolbar or the arrangement was
                // closed doesn't have them. They come back before the layout is used, with no undo step.
                auto repaired = initial;
                seq::RestoreRequiredSequencerPanes(repaired);
                initial = std::move(repaired);
            }
            catch (...)
            {
                // Starting with the layout as it was is better than not starting.
                LOG_CAUGHT_EXCEPTION();
                MIDIAPP_LOG_WARNING(L"The toolbar or the arrangement could not be put back in the pane layout.");
            }
            auto receipt = std::make_shared<ShellLayoutApplyReceipt>();
            receipt->Manager = m_dockManager;
            receipt->Kind = kind;
            ShellTransitionOperation operation{ *this };
            m_shellLayoutApply = receipt;
            auto restore = wil::scope_exit([&]() noexcept
            {
                if (m_shellLayoutApply == receipt) { m_shellLayoutApply.reset(); }
            });
            RegisterShellLayoutSlots(initial);
            if (m_closing || m_shellLayoutFinalized) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (manager != m_dockManager.get()) { return seq::CommandCanceled(seq::CanceledReason::Superseded); }
            if (m_document.Id() != document) { return seq::CommandStale(seq::StaleReason::DocumentChanged); }

            std::vector<std::wstring> moved{};
            if (kind == docking::DockTransitionKind::Start) { manager->Start(std::move(initial)); }
            else { moved = manager->ApplyLayout(std::move(initial)); }
            if (m_closing || m_shellLayoutFinalized) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (manager != m_dockManager.get() || m_shellLayoutApply != receipt)
            {
                return seq::CommandCanceled(seq::CanceledReason::Superseded);
            }
            if (m_document.Id() != document) { return seq::CommandStale(seq::StaleReason::DocumentChanged); }
            if (!m_shellTransitionResult.IsDone()) { return m_shellTransitionResult; }
            if (receipt->Invalid || !receipt->Transition || receipt->Outcome != docking::DockTransitionOutcome::Completed)
            {
                return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"The pane layout application did not complete.");
            }
            if (!receipt->Result.IsDone()) { return receipt->Result; }
            if (kind == docking::DockTransitionKind::Apply)
            {
                auto saved = SaveShellLayout();
                if (!saved.IsDone()) { return saved; }
            }
            warnings = std::move(moved);
            return seq::CommandDone();
        }
        catch (...)
        {
            // A failure after transitionFinished(Completed) still makes this operation fail.
            LOG_CAUGHT_EXCEPTION();
            return seq::CommandResult{ .Status = seq::CommandStatus::Failed };
        }
    }

    _Use_decl_annotations_
    void MainWindow::BeginShellLayoutApplyTransition(docking::DockTransition const& transition)
    {
        auto const receipt = m_shellLayoutApply;
        if (!receipt || transition.kind != receipt->Kind) { return; }
        if (!IsShellManager(receipt->Manager) || receipt->Transition)
        {
            receipt->Invalid = true;
            winrt::throw_hresult(E_ILLEGAL_METHOD_CALL);
        }
        receipt->Transition = &transition;
    }

    _Use_decl_annotations_
    void MainWindow::FinishShellLayoutApplyTransition(docking::DockTransition const& transition,
        docking::DockTransitionOutcome outcome) noexcept
    {
        auto const receipt = m_shellLayoutApply;
        if (!receipt || transition.kind != receipt->Kind) { return; }
        if (!IsShellManager(receipt->Manager) || receipt->Transition != &transition || receipt->Outcome)
        {
            receipt->Invalid = true;
            return;
        }
        try
        {
            receipt->Result = m_shellTransitionResult;
            receipt->Outcome = outcome;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            receipt->Invalid = true;
        }
    }
}
