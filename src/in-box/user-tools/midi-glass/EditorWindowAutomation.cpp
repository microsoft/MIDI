// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What scripts and MCP clients read from this editor: which layout it has open, what that layout
// holds, and whether the customer is busy in it. Only plain counts and names: never a file path,
// a device id, or the layout file itself.

#include "pch.h"
#include "EditorWindow.xaml.h"

#include "App.xaml.h"

namespace assist = ::midiglass::assist;

namespace winrt::midiglass::implementation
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

    std::wstring EditorWindow::AutomationTarget() noexcept
    {
        try
        {
            if (m_closing || !m_loaded || m_filePath.empty())
            {
                return {};
            }

            return App::LayoutIdFor(m_filePath);
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to tell which layout a request is for.");
            return {};
        }
    }

    assist::WindowActivity EditorWindow::AutomationActivity() noexcept
    {
        // When the editor can't be read, it's treated as busy, so nothing edits it.
        assist::WindowActivity busy{ .Typing = true, .DialogOpen = true };

        try
        {
            if (m_closing || Content() == nullptr || Content().XamlRoot() == nullptr)
            {
                return busy;
            }

            assist::WindowActivity activity{};

            // The editor, and each window its panes were torn off into.
            std::vector<xaml::XamlRoot> roots{ Content().XamlRoot() };

            for (auto const& [id, weakRoot] : m_hostRoots)
            {
                if (auto const grid = weakRoot.get())
                {
                    auto const root = grid.XamlRoot();

                    if (root != nullptr && std::find(roots.begin(), roots.end(), root) == roots.end())
                    {
                        roots.push_back(root);
                    }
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
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to tell whether the editor is busy.");
            return busy;
        }
    }

    assist::LayoutInspection EditorWindow::InspectLayout() noexcept
    {
        try
        {
            auto const target = AutomationTarget();

            if (target.empty())
            {
                return {};
            }

            auto const& document = m_editor.Document();

            int64_t controls{};

            for (auto const& page : document.Pages)
            {
                controls += static_cast<int64_t>(page.Controls.size());
            }

            std::vector<std::wstring> devices{};
            devices.reserve(document.Devices.size());

            for (auto const& device : document.Devices)
            {
                devices.push_back(device.Name);
            }

            return assist::LayoutInspection{
                .Target = target,
                .Name = document.Name,
                .PageCount = static_cast<int64_t>(document.Pages.size()),
                .ControlCount = controls,
                .SelectedCount = static_cast<int64_t>(m_editor.Selection().size()),
                .Devices = std::move(devices),
                .Running = App::IsLayoutRunning(m_filePath),
                .TryMode = m_tryMode,
                .CanUndo = m_editor.CanUndo(),
                .CanRedo = m_editor.CanRedo() };
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to read the layout for a request.");
            return {};
        }
    }

    void EditorWindow::BringForward() noexcept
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
        MIDIAPP_CATCH_AND_LOG(L"Unable to bring the editor forward.")
    }

    xaml::XamlRoot EditorWindow::AutomationDialogRoot() noexcept
    {
        try
        {
            if (!m_closing)
            {
                return AskingRoot();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to find where to ask about an MCP client.")

        return nullptr;
    }

    xaml::ElementTheme EditorWindow::AutomationDialogTheme() noexcept
    {
        try
        {
            if (auto const root = Content().try_as<xaml::FrameworkElement>())
            {
                return root.ActualTheme();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read the editor's theme.")

        return xaml::ElementTheme::Default;
    }
}
