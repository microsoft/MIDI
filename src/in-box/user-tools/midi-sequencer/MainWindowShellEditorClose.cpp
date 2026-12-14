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
    void MainWindow::RequestCloseClipEditorPane(xaml::FrameworkElement const& content) noexcept
    {
        try
        {
            auto const owner = get_strong();
            if (m_closing) { return; }
            auto const close = m_requestClipEditorPaneClose;
            if (!content || !close)
            {
                MIDIAPP_LOG_WARNING(L"No shell host is available for this clip editor close request.");
                ShowMessage(::midisequencer::resources::GetString(L"ShellHostUnavailable"));
                return;
            }
            close(content);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            try
            {
                if (!m_closing) { ShowMessage(::midisequencer::resources::GetString(seq::UnexpectedFailureMessageKey)); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report a clip editor close failure.")
        }
    }
}
