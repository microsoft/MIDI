// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What scripts and MCP clients read from this window: which patch it has open, what it holds, and
// whether the customer is busy in it. Only plain counts and names: never a file path, a device
// handle, or the patch file itself.

#include "pch.h"
#include "MainWindow.xaml.h"

namespace patchbay = ::midipatchbay;

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        bool IsTypingBox(_In_ foundation::IInspectable const& focused)
        {
            return focused != nullptr && (
                focused.try_as<controls::TextBox>() != nullptr ||
                focused.try_as<controls::NumberBox>() != nullptr ||
                focused.try_as<controls::AutoSuggestBox>() != nullptr ||
                focused.try_as<controls::RichEditBox>() != nullptr ||
                focused.try_as<controls::PasswordBox>() != nullptr);
        }

        bool HasOpenDialog(_In_ xaml::XamlRoot const& root)
        {
            for (auto const& popup : media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root))
            {
                if (popup.Child().try_as<controls::ContentDialog>() != nullptr)
                {
                    return true;
                }
            }

            return false;
        }
    }

    std::wstring MainWindow::AutomationTarget() noexcept
    {
        try
        {
            if (m_closing || CurrentPatch() == nullptr)
            {
                return {};
            }

            return m_patchKey;
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to tell which patch a request is for.");
            return {};
        }
    }

    patchbay::automation::WindowActivity MainWindow::AutomationActivity() noexcept
    {
        // When the window can't be read, it's treated as busy, so nothing edits it.
        patchbay::automation::WindowActivity busy{ .Typing = true, .DialogOpen = true };

        try
        {
            if (m_closing || Content() == nullptr || Content().XamlRoot() == nullptr)
            {
                return busy;
            }

            patchbay::automation::WindowActivity activity{};

            // The main window, and each pane torn off into a window of its own.
            std::vector<xaml::XamlRoot> roots{ Content().XamlRoot() };

            for (auto const* paneId : { patchbay::StepsPaneId, patchbay::EndpointsPaneId, patchbay::PatchPaneId,
                patchbay::InspectorPaneId, patchbay::MemoriesPaneId, patchbay::TracePaneId,
                patchbay::ScriptPaneId, patchbay::ProfileBuilderPaneId })
            {
                auto const root = DialogRootFor(paneId);

                if (root != nullptr && std::find(roots.begin(), roots.end(), root) == roots.end())
                {
                    roots.push_back(root);
                }
            }

            for (auto const& root : roots)
            {
                activity.Typing = activity.Typing || IsTypingBox(xaml::Input::FocusManager::GetFocusedElement(root));
                activity.DialogOpen = activity.DialogOpen || HasOpenDialog(root);
            }

            // No one types into a minimized window, even if a box in it kept the focus. An open
            // dialog box still waits for the customer, so it still counts.
            if (auto const handle = m_chrome.WindowHandle(); handle != nullptr && ::IsIconic(handle))
            {
                activity.Typing = false;
            }

            return activity;
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to tell whether the window is busy.");
            return busy;
        }
    }

    patchbay::automation::PatchInspection MainWindow::InspectPatch() noexcept
    {
        try
        {
            auto const target = AutomationTarget();
            auto const* patch = CurrentPatch();

            if (target.empty() || patch == nullptr)
            {
                return {};
            }

            auto selected = static_cast<int64_t>(m_canvas.SelectedNodeIds().size());

            if (m_canvas.SelectionKind() == patchbay::CanvasSelectionKind::Connection &&
                !m_canvas.SelectedConnectionId().empty())
            {
                ++selected;
            }

            return patchbay::automation::PatchInspection{
                .Target = target,
                .Name = patch->Name,
                .EndpointCount = static_cast<int64_t>(patch->Endpoints.size()),
                .StepCount = static_cast<int64_t>(patch->Blocks.size()),
                .LinkCount = static_cast<int64_t>(patch->Connections.size()),
                .LoopCount = static_cast<int64_t>(Analysis().Loops.size()),
                .SelectedCount = selected,
                .Routing = patchbay::PatchLibrary::Current().IsRouting(m_patchKey),
                .StartAutomatically = !patch->FilePath.empty() && patch->ActivateAtStartup,
                .WaitForSendComplete = patch->WaitForSendComplete,
                .CanUndo = !m_undoStates.empty(),
                .CanRedo = !m_redoStates.empty() };
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to read the patch for a request.");
            return {};
        }
    }

    void MainWindow::BringForward() noexcept
    {
        try
        {
            if (m_closing)
            {
                return;
            }

            if (auto const handle = m_chrome.WindowHandle(); handle != nullptr && ::IsIconic(handle))
            {
                ::ShowWindow(handle, SW_RESTORE);
            }

            Activate();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to bring the patch window forward.")
    }

    xaml::XamlRoot MainWindow::AutomationDialogRoot() noexcept
    {
        try
        {
            if (!m_closing && Content() != nullptr)
            {
                return Content().XamlRoot();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to find where to ask about an MCP client.")

        return nullptr;
    }

    xaml::ElementTheme MainWindow::AutomationDialogTheme() noexcept
    {
        try
        {
            if (auto const root = Content().try_as<xaml::FrameworkElement>())
            {
                return root.ActualTheme();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read the window's theme.")

        return xaml::ElementTheme::Default;
    }
}
