// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "StringResources.h"

#include <future>
#include <shobjidl.h>
#include <thread>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Interop.h>

namespace winrt::midisequencer::implementation
{
    namespace
    {
        namespace res = ::midisequencer::resources;

        // Keep the existing timeout for shares that no longer answer.
        bool FolderIsThere(_In_ std::wstring const& folder) noexcept
        {
            try
            {
                if (folder.empty()) { return false; }
                auto const drive = folder.size() >= 2 && folder[1] == L':' ? folder.substr(0, 2) + L"\\" : std::wstring{};
                auto const network = folder.starts_with(L"\\\\") || (!drive.empty() && ::GetDriveTypeW(drive.c_str()) == DRIVE_REMOTE);
                if (!network)
                {
                    std::error_code error{};
                    auto const there = std::filesystem::is_directory(folder, error);
                    if (error) { MIDIAPP_LOG_WARNING(L"The file dialog's starting folder is unavailable."); }
                    return there;
                }

                auto const answer = std::make_shared<std::promise<bool>>();
                auto there = answer->get_future();
                std::thread([answer, folder]() noexcept
                {
                    try
                    {
                        std::error_code error{};
                        auto const found = std::filesystem::is_directory(folder, error);
                        if (error) { MIDIAPP_LOG_WARNING(L"The file dialog's network folder is unavailable."); }
                        answer->set_value(found);
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to check the file dialog's network folder.")
                }).detach();

                if (there.wait_for(std::chrono::milliseconds{ 1500 }) != std::future_status::ready)
                {
                    MIDIAPP_LOG_WARNING(L"The file dialog's network folder check timed out.");
                    return false;
                }
                return there.get();
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to check the file dialog's starting folder.")
            return false;
        }
    }

    _Use_decl_annotations_
    void MainWindow::ReportShellDialogResult(seq::CommandResult& result, std::source_location source) noexcept
    {
        if (result.IsDone()) { return; }
        try
        {
            seq::TraceOperation(L"shell.dialog", L"reportResult", source);
            MIDIAPP_LOG_INFO(seq::DescribeForLog(L"shell.dialog", result).c_str());
            auto const canceled = result.Status == seq::CommandStatus::Canceled &&
                (result.WhyCanceled == seq::CanceledReason::Person || result.WhyCanceled == seq::CanceledReason::Closing);
            if (!m_closing && !canceled && !result.MessageShown)
            {
                ShowMessage(res::GetString(result.MessageKey.empty() ? seq::UnexpectedFailureMessageKey : result.MessageKey));
                result.MessageShown = true;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to report a dialog result.")
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::ShowFileDialogInRoot(
        xaml::XamlRoot const& root, bool save, std::wstring const& defaultName,
        std::vector<std::pair<std::wstring, std::wstring>> const& filters,
        std::wstring& selectedPath, bool folders, std::wstring const& startFolder) noexcept
    {
        selectedPath.clear();
        seq::CommandResult result{ .Status = seq::CommandStatus::Failed };
        try
        {
            auto const strong = get_strong();
            seq::CommandContext context{};
            context.ShellTarget = m_shellCommandTargets.Capture(root);
            auto const run = [&]() -> seq::CommandResult
            {
                if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
                if (!IsShellCommandTargetCurrent(context, root)) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
                auto const owner = winrt::Microsoft::UI::GetWindowFromWindowId(root.ContentIslandEnvironment().AppWindowId());
                if (!owner || !IsWindow(owner)) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }

                wil::com_ptr<IFileDialog> dialog{};
                if (save)
                {
                    dialog = wil::CoCreateInstance<IFileSaveDialog>(CLSID_FileSaveDialog, CLSCTX_INPROC_SERVER).query<IFileDialog>();
                }
                else
                {
                    dialog = wil::CoCreateInstance<IFileOpenDialog>(CLSID_FileOpenDialog, CLSCTX_INPROC_SERVER).query<IFileDialog>();
                }

                FILEOPENDIALOGOPTIONS options{};
                THROW_IF_FAILED(dialog->GetOptions(&options));
                options |= FOS_FORCEFILESYSTEM;
                if (folders) { options |= FOS_PICKFOLDERS; }
                THROW_IF_FAILED(dialog->SetOptions(options));
                std::vector<COMDLG_FILTERSPEC> specs{};
                for (auto const& [name, pattern] : filters) { specs.push_back({ name.c_str(), pattern.c_str() }); }
                if (!specs.empty())
                {
                    THROW_IF_FAILED(dialog->SetFileTypes(static_cast<UINT>(specs.size()), specs.data()));
                    THROW_IF_FAILED(dialog->SetFileTypeIndex(1));
                }
                if (save && !defaultName.empty())
                {
                    THROW_IF_FAILED(dialog->SetFileName(defaultName.c_str()));
                    auto const extension = std::filesystem::path{ defaultName }.extension().wstring();
                    if (extension.size() > 1) { THROW_IF_FAILED(dialog->SetDefaultExtension(extension.c_str() + 1)); }
                }

                auto folder = startFolder.empty() ? seq::AppSettings::Current().LastFolder() : startFolder;
                if (!FolderIsThere(folder))
                {
                    folder = DocumentsFolder(L"MIDI Sequences");
                }
                if (!folder.empty())
                {
                    wil::com_ptr<IShellItem> start{};
                    auto const folderResult = ::SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&start));
                    LOG_IF_FAILED(folderResult);
                    if (SUCCEEDED(folderResult))
                    {
                        LOG_IF_FAILED(dialog->SetFolder(start.get()));
                    }
                }

                auto const host = root.Content().try_as<xaml::FrameworkElement>();
                if (!host) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
                auto const originUnloaded = std::make_shared<bool>(false);
                auto hostUnloaded = host.Unloaded(winrt::auto_revoke, [dialog, originUnloaded](auto&&, auto&&) noexcept
                {
                    *originUnloaded = true;
                    try { LOG_IF_FAILED(dialog->Close(HRESULT_FROM_WIN32(ERROR_CANCELLED))); }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to dismiss the file dialog after its host unloaded.")
                });
                if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
                if (*originUnloaded || !IsShellCommandTargetCurrent(context, root))
                {
                    return seq::CommandStale(seq::StaleReason::ObjectGone);
                }

                auto const shown = dialog->Show(owner);
                hostUnloaded.revoke();
                if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
                if (*originUnloaded) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
                if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED)) { return seq::CommandCanceled(seq::CanceledReason::Person); }
                THROW_IF_FAILED(shown);
                if (!IsShellCommandTargetCurrent(context, root)) { return seq::CommandStale(seq::StaleReason::ObjectGone); }

                wil::com_ptr<IShellItem> item{};
                THROW_IF_FAILED(dialog->GetResult(&item));
                THROW_HR_IF(E_UNEXPECTED, !item);
                wil::unique_cotaskmem_string path{};
                THROW_IF_FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path));
                THROW_HR_IF(E_UNEXPECTED, !path);
                if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
                if (!IsShellCommandTargetCurrent(context, root)) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
                selectedPath = path.get();
                return seq::CommandDone();
            };
            result = run();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            try { result = seq::CommandFailed(L"CommandFailedFileDialog", L"The native file dialog threw."); }
            MIDIAPP_CATCH_AND_LOG(L"Unable to create the file dialog failure result.")
        }
        if (!result.IsDone()) { selectedPath.clear(); }
        ReportShellDialogResult(result);
        return result;
    }

    _Use_decl_annotations_
    void MainWindow::ShowTextPromptInRoot(
        xaml::XamlRoot root, winrt::hstring const& title, winrt::hstring const& initial,
        std::function<void(std::wstring const&)> done)
    {
        [](winrt::com_ptr<MainWindow> strong, xaml::XamlRoot root, winrt::hstring title,
            winrt::hstring initial, std::function<void(std::wstring const&)> done) -> winrt::fire_and_forget
        {
            try
            {
                auto const song = strong->m_document.Id();
                seq::CommandContext context{};
                context.ShellTarget = strong->m_shellCommandTargets.Capture(root);
                if (!strong->IsShellCommandTargetCurrent(context, root))
                {
                    auto result = strong->m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                        seq::CommandNotAvailable(L"ShellHostUnavailable");
                    strong->ReportShellDialogResult(result);
                    co_return;
                }

                controls::TextBox box{};
                box.Text(initial);
                box.SelectAll();
                box.MinWidth(280);
                automation::AutomationProperties::SetName(box, title);
                controls::ContentDialog dialog{};
                dialog.XamlRoot(root);
                dialog.Title(winrt::box_value(title));
                dialog.Content(box);
                dialog.PrimaryButtonText(res::GetString(L"DialogOk"));
                dialog.CloseButtonText(res::GetString(L"DialogCancel"));
                dialog.DefaultButton(controls::ContentDialogButton::Primary);
                dialog.RequestedTheme(root.Content().as<xaml::FrameworkElement>().ActualTheme());
                auto const accepted = std::make_shared<bool>(false);
                box.KeyDown([accepted, weak = winrt::make_weak(dialog)](auto const&, input::KeyRoutedEventArgs const& args) noexcept
                {
                    try
                    {
                        if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
                        {
                            if (auto const shown = weak.get())
                            {
                                args.Handled(true);
                                *accepted = true;
                                shown.Hide();
                            }
                        }
                    }
                    catch (...)
                    {
                        *accepted = false;
                        LOG_CAUGHT_EXCEPTION();
                    }
                });
                xaml::FrameworkElement::Unloaded_revoker hostUnloaded{};
                if (auto const host = root.Content().try_as<xaml::FrameworkElement>())
                {
                    hostUnloaded = host.Unloaded(winrt::auto_revoke, [weakDialog = winrt::make_weak(dialog)](auto&&, auto&&) noexcept
                    {
                        try
                        {
                            if (auto const shown = weakDialog.get()) { shown.Hide(); }
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to dismiss the text prompt after its host unloaded.")
                    });
                }
                auto const answer = co_await dialog.ShowAsync();
                hostUnloaded.revoke();
                if (answer != controls::ContentDialogResult::Primary && !*accepted) { co_return; }
                if (!strong->IsShellCommandTargetCurrent(context, root))
                {
                    auto result = strong->m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                        seq::CommandStale(seq::StaleReason::ObjectGone);
                    strong->ReportShellDialogResult(result);
                    co_return;
                }

                std::wstring text{ box.Text() };
                auto const first = text.find_first_not_of(L" \t");
                auto const last = text.find_last_not_of(L" \t");
                text = first == std::wstring::npos ? std::wstring{} : text.substr(first, last - first + 1);
                if (done && strong->StillApplies(L"app.promptText", seq::EditPreconditions{ .Document = song }))
                {
                    done(text);
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                try
                {
                    auto result = seq::CommandFailed(L"CommandFailedTextPrompt", L"The text prompt threw.");
                    strong->ReportShellDialogResult(result);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to report the text prompt failure.")
            }
        }(get_strong(), std::move(root), title, initial, std::move(done));
    }
}
