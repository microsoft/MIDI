// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "StringResources.h"

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    void MainWindow::RequestWindowClose(seq::CommandCompletion complete) noexcept
    {
        try
        {
            if (m_closing)
            {
                if (complete) { complete(seq::CommandCanceled(seq::CanceledReason::Closing)); }
                return;
            }

            if (complete)
            {
                m_pendingWindowCloseCompletions.push_back(complete);
            }

            if (ReadyToClose())
            {
                m_closeConfirmed = true;
                CloseApprovedWindow();
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ReportWindowCloseFailure();
            try
            {
                complete(seq::CommandFailed(L"CommandFailedClose", L"Requesting window close failed."));
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report a rejected close request.")
        }
    }

    _Use_decl_annotations_
    void MainWindow::CompleteWindowCloseRequest(seq::CommandResult result) noexcept
    {
        if (result.Status != seq::CommandStatus::Done)
        {
            m_closeConfirmed = false;
            m_closeRequested = false;
            m_shellCloseApproval.reset();
        }

        auto requests = std::exchange(m_pendingWindowCloseCompletions, {});
        for (auto const& complete : requests)
        {
            try
            {
                complete(result);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report a window close result.")
        }
    }

    void MainWindow::ReportWindowCloseFailure() noexcept
    {
        try
        {
            CompleteWindowCloseRequest(seq::CommandFailed(L"CommandFailedClose", L"Closing the window failed."));
            ShowMessage(::midisequencer::resources::GetString(L"CommandFailedClose"));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to report a window close failure.")
    }
}
